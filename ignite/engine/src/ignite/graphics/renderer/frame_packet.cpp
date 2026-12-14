// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"
#include "frame_packet.hpp"

#include "ignite/core/worker_manager.hpp"
#include "ignite/math/frustum.hpp"

#include <algorithm>
#include <future>

namespace ignite
{
    void FramePacket::CullAABBsParallel(const Frustum &frustum, const std::vector<AABB> &aabbs, std::vector<uint8_t> &outVisible, uint32_t minParallelCount)
    {
        const size_t count = aabbs.size();
        outVisible.resize(count);
        if (count == 0)
            return;

        if (count < static_cast<size_t>(minParallelCount))
        {
            frustum.IsAABBVisibleBatch(aabbs.data(), count, outVisible.data());
            return;
        }

        ThreadPool &pool = WorkerManager::Get().GetGeneralPool();
        const size_t workerCount = std::max<size_t>(1u, pool.GetThreadCount());
        const size_t chunkCount = std::min<size_t>(workerCount, std::max<size_t>(1u, count / 128u));
        if (chunkCount <= 1u)
        {
            frustum.IsAABBVisibleBatch(aabbs.data(), count, outVisible.data());
            return;
        }

        const size_t chunkSize = (count + chunkCount - 1u) / chunkCount;
        std::vector<std::future<void>> futures;
        futures.reserve(chunkCount);

        for (size_t c = 0; c < chunkCount; ++c)
        {
            const size_t start = c * chunkSize;
            if (start >= count)
                break;
            const size_t len = std::min(chunkSize, count - start);
            futures.push_back(pool.Enqueue(std::function<void()>([&frustum, &aabbs, &outVisible, start, len]()
            {
                frustum.IsAABBVisibleBatch(aabbs.data() + start, len, outVisible.data() + start);
            })));
        }

        for (auto &f : futures)
        {
            f.get();
        }
    }
}
