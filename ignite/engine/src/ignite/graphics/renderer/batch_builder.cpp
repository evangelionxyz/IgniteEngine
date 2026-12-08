// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"
#include "batch_builder.hpp"

#include <algorithm>

namespace ignite
{
    void BatchBuilder::Clear()
    {
        m_Map.clear();
        m_Batches.clear();
    }

    void BatchBuilder::Submit(const BatchKey &key, nri::Buffer *vertexBuffer, nri::Buffer *indexBuffer,
        const Ref<BindingSet> &meshBindingSet, const Ref<BindingSet> &materialBindingSet, const Ref<GraphicsPipeline> &pipeline,
        uint32_t indexCount, uint32_t objectIndex, uint32_t vertexStride, float distSq, const AABB *worldAABB)
    {
        const AABB defaultAABB = AABB::FromMinMax(glm::vec3(-1e6f), glm::vec3(1e6f));
        const AABB resolvedAABB = worldAABB ? *worldAABB : defaultAABB;

        auto it = m_Map.find(key);
        if (it == m_Map.end())
        {
            DrawBatch batch;
            batch.vertexBuffer = vertexBuffer;
            batch.indexBuffer = indexBuffer;
            batch.meshBindingSet = meshBindingSet;
            batch.materialBindingSet = materialBindingSet;
            batch.pipeline = pipeline;
            batch.vertexStride = vertexStride;
            batch.indexCount = indexCount;
            batch.sortDistSq = distSq;
            batch.objectIndices.push_back(objectIndex);
            batch.instanceAABBs.push_back(resolvedAABB);
            m_Map.emplace(key, std::move(batch));
        }
        else
        {
            it->second.sortDistSq = std::min(it->second.sortDistSq, distSq);
            it->second.objectIndices.push_back(objectIndex);
            it->second.instanceAABBs.push_back(resolvedAABB);
        }
    }

    void BatchBuilder::Finalize(bool sortFrontToBack)
    {
        m_Batches.clear();
        m_Batches.reserve(m_Map.size());

        for (auto &[key, batch] : m_Map)
        {
            m_Batches.push_back(std::move(batch));
        }

        if (sortFrontToBack)
        {
            std::sort(m_Batches.begin(), m_Batches.end(), [](const DrawBatch &a, const DrawBatch &b)
            {
                if (a.sortDistSq != b.sortDistSq)
                    return a.sortDistSq < b.sortDistSq;
                const nri::Pipeline *pa = a.pipeline ? a.pipeline->GetHandle() : nullptr;
                const nri::Pipeline *pb = b.pipeline ? b.pipeline->GetHandle() : nullptr;
                return pa < pb;
            });
            return;
        }

        // Optional: sort by pipeline to minimize state changes
        std::sort(m_Batches.begin(), m_Batches.end(), [](const DrawBatch &a, const DrawBatch &b)
        {
            const nri::Pipeline *pa = a.pipeline ? a.pipeline->GetHandle() : nullptr;
            const nri::Pipeline *pb = b.pipeline ? b.pipeline->GetHandle() : nullptr;
            return pa < pb;
        });
    }

}
