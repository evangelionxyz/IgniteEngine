// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"

#include "surface_cache_allocator.hpp"

#include <algorithm>
#include <limits>

namespace ignite
{
    SurfaceCachePageAllocator::SurfaceCachePageAllocator(uint32_t atlasSize, uint32_t minTileSize, uint32_t maxTileSize)
        : m_AtlasSize(std::max(atlasSize, 128u))
        , m_MinTileSize(std::max(minTileSize, 16u))
        , m_MaxTileSize(std::max(maxTileSize, std::max(minTileSize, 16u)))
    {
        Reset(m_AtlasSize);
    }

    void SurfaceCachePageAllocator::Reset(uint32_t atlasSize)
    {
        if (atlasSize >= m_MaxTileSize)
        {
            m_AtlasSize = atlasSize;
        }

        m_Nodes.clear();
        m_RootNodes.clear();
        m_PagesByKey.clear();
        m_AllocatedTexels = 0u;

        const uint32_t blocksPerAxis = std::max(1u, m_AtlasSize / m_MaxTileSize);
        m_RootNodes.reserve(static_cast<size_t>(blocksPerAxis) * blocksPerAxis);
        for (uint32_t by = 0; by < blocksPerAxis; ++by)
        {
            for (uint32_t bx = 0; bx < blocksPerAxis; ++bx)
            {
                const int32_t idx = static_cast<int32_t>(m_Nodes.size());
                QuadNode root{};
                root.x = bx * m_MaxTileSize;
                root.y = by * m_MaxTileSize;
                root.size = m_MaxTileSize;
                root.parent = -1;
                root.state = NodeState::Free;
                m_Nodes.push_back(root);
                m_RootNodes.push_back(idx);
            }
        }
    }

    uint32_t SurfaceCachePageAllocator::NormalizeTileSize(uint32_t desired) const
    {
        if (desired <= m_MinTileSize) return m_MinTileSize;
        if (desired >= m_MaxTileSize) return m_MaxTileSize;
        uint32_t s = m_MinTileSize;
        while (s < desired && s * 2u <= m_MaxTileSize)
        {
            s *= 2u;
        }
        return s;
    }

    int32_t SurfaceCachePageAllocator::FindFreeNodeRecursive(int32_t nodeIdx, uint32_t targetSize)
    {
        const QuadNode &node = m_Nodes[static_cast<size_t>(nodeIdx)];
        if (node.state == NodeState::Occupied || node.size < targetSize)
            return -1;

        if (node.state == NodeState::Free)
        {
            if (node.size == targetSize)
                return nodeIdx;
            return -1; // Prefer exact free fits before splitting
        }

        for (int i = 0; i < 4; ++i)
        {
            const int32_t child = node.children[i];
            if (child >= 0)
            {
                const int32_t found = FindFreeNodeRecursive(child, targetSize);
                if (found >= 0)
                    return found;
            }
        }
        return -1;
    }

    int32_t SurfaceCachePageAllocator::SplitAndDescend(int32_t nodeIdx, uint32_t targetSize)
    {
        QuadNode &node = m_Nodes[static_cast<size_t>(nodeIdx)];
        if (node.state == NodeState::Occupied || node.size < targetSize)
            return -1;

        if (node.state == NodeState::Free && node.size == targetSize)
            return nodeIdx;

        if (node.state == NodeState::Free && node.size > targetSize)
        {
            const uint32_t half = node.size / 2u;
            const uint32_t baseX = node.x;
            const uint32_t baseY = node.y;
            const int32_t parentIdx = nodeIdx;

            // Ensure children exist (may be recycled after coalescing)
            if (m_Nodes[static_cast<size_t>(parentIdx)].children[0] < 0)
            {
                const int32_t firstChild = static_cast<int32_t>(m_Nodes.size());
                for (int i = 0; i < 4; ++i)
                {
                    QuadNode child{};
                    child.x = baseX + ((i & 1) ? half : 0u);
                    child.y = baseY + ((i & 2) ? half : 0u);
                    child.size = half;
                    child.parent = parentIdx;
                    child.state = NodeState::Free;
                    m_Nodes.push_back(child);
                }
                for (int i = 0; i < 4; ++i)
                {
                    m_Nodes[static_cast<size_t>(parentIdx)].children[i] = firstChild + i;
                }
            }
            m_Nodes[static_cast<size_t>(parentIdx)].state = NodeState::Split;
            return SplitAndDescend(m_Nodes[static_cast<size_t>(parentIdx)].children[0], targetSize);
        }

        if (node.state == NodeState::Split)
        {
            // Try descending into an already-split branch first, then any free child
            for (int pass = 0; pass < 2; ++pass)
            {
                for (int i = 0; i < 4; ++i)
                {
                    const int32_t childIdx = m_Nodes[static_cast<size_t>(nodeIdx)].children[i];
                    if (childIdx < 0)
                        continue;
                    const NodeState cs = m_Nodes[static_cast<size_t>(childIdx)].state;
                    if ((pass == 0 && cs == NodeState::Split) || (pass == 1 && cs == NodeState::Free))
                    {
                        const int32_t found = SplitAndDescend(childIdx, targetSize);
                        if (found >= 0)
                            return found;
                    }
                }
            }
        }
        return -1;
    }

    int32_t SurfaceCachePageAllocator::FindOrSplitFreeNode(uint32_t targetSize)
    {
        // Pass 1: exact free node fit (preserves intact larger blocks)
        for (int32_t root : m_RootNodes)
        {
            const int32_t exact = FindFreeNodeRecursive(root, targetSize);
            if (exact >= 0)
                return exact;
        }

        // Pass 2: split an already-split block before cracking a fresh root block
        for (int32_t root : m_RootNodes)
        {
            if (m_Nodes[static_cast<size_t>(root)].state == NodeState::Split)
            {
                const int32_t found = SplitAndDescend(root, targetSize);
                if (found >= 0)
                    return found;
            }
        }

        // Pass 3: crack a fresh free root block
        for (int32_t root : m_RootNodes)
        {
            if (m_Nodes[static_cast<size_t>(root)].state == NodeState::Free)
            {
                const int32_t found = SplitAndDescend(root, targetSize);
                if (found >= 0)
                    return found;
            }
        }
        return -1;
    }

    void SurfaceCachePageAllocator::TryCoalesceUp(int32_t nodeIdx)
    {
        int32_t cur = nodeIdx;
        while (cur >= 0)
        {
            QuadNode &node = m_Nodes[static_cast<size_t>(cur)];
            if (node.state != NodeState::Split)
            {
                cur = node.parent;
                continue;
            }

            bool allFree = true;
            for (int i = 0; i < 4; ++i)
            {
                const int32_t c = node.children[i];
                if (c < 0 || m_Nodes[static_cast<size_t>(c)].state != NodeState::Free)
                {
                    allFree = false;
                    break;
                }
            }

            if (!allFree)
                break;

            node.state = NodeState::Free;
            cur = node.parent;
        }
    }

    bool SurfaceCachePageAllocator::EvictLRUToFit(uint32_t targetSize, uint64_t currentFrame)
    {
        // Repeatedly evict the oldest unlocked page until a node of targetSize becomes available
        const size_t maxAttempts = m_PagesByKey.size() + 1u;
        for (size_t attempt = 0; attempt < maxAttempts; ++attempt)
        {
            uint64_t victimKey = 0;
            uint64_t oldestFrame = std::numeric_limits<uint64_t>::max();
            bool found = false;

            for (const auto &[key, entry] : m_PagesByKey)
            {
                if (entry.lockedThisFrame || entry.page.lastUsedFrame >= currentFrame)
                    continue;
                if (!found || entry.page.lastUsedFrame < oldestFrame)
                {
                    oldestFrame = entry.page.lastUsedFrame;
                    victimKey = key;
                    found = true;
                }
            }

            if (!found)
                return false;

            Free(victimKey);
            if (FindOrSplitFreeNode(targetSize) >= 0)
                return true;
        }
        return false;
    }

    bool SurfaceCachePageAllocator::Allocate(uint64_t cardKey, uint32_t desiredTileSize, uint64_t frameIndex, SurfaceCachePage &outPage)
    {
        outPage = {};
        if (auto it = m_PagesByKey.find(cardKey); it != m_PagesByKey.end())
        {
            it->second.page.lastUsedFrame = frameIndex;
            outPage = it->second.page;
            return true;
        }

        const uint32_t tileSize = NormalizeTileSize(desiredTileSize);
        int32_t nodeIdx = FindOrSplitFreeNode(tileSize);
        if (nodeIdx < 0)
        {
            if (!EvictLRUToFit(tileSize, frameIndex))
                return false;
            nodeIdx = FindOrSplitFreeNode(tileSize);
            if (nodeIdx < 0)
                return false;
        }

        QuadNode &node = m_Nodes[static_cast<size_t>(nodeIdx)];
        node.state = NodeState::Occupied;
        node.cardKey = cardKey;

        SurfaceCachePage page{};
        page.cardKey = cardKey;
        page.tileX = node.x;
        page.tileY = node.y;
        page.tileSize = node.size;
        page.sizeTier = TileSizeToTier(node.size);
        page.lastUsedFrame = frameIndex;
        page.valid = true;

        m_AllocatedTexels += static_cast<uint64_t>(node.size) * node.size;
        m_PagesByKey.emplace(cardKey, AllocationEntry{ page, nodeIdx, true, false });
        outPage = page;
        return true;
    }

    bool SurfaceCachePageAllocator::Touch(uint64_t cardKey, uint64_t frameIndex)
    {
        if (auto it = m_PagesByKey.find(cardKey); it != m_PagesByKey.end())
        {
            it->second.page.lastUsedFrame = frameIndex;
            return true;
        }
        return false;
    }

    bool SurfaceCachePageAllocator::Free(uint64_t cardKey)
    {
        auto it = m_PagesByKey.find(cardKey);
        if (it == m_PagesByKey.end())
            return false;

        const int32_t nodeIdx = it->second.nodeIndex;
        if (nodeIdx >= 0 && static_cast<size_t>(nodeIdx) < m_Nodes.size())
        {
            QuadNode &node = m_Nodes[static_cast<size_t>(nodeIdx)];
            if (node.state == NodeState::Occupied)
            {
                m_AllocatedTexels -= static_cast<uint64_t>(node.size) * node.size;
            }
            node.state = NodeState::Free;
            node.cardKey = 0;
            TryCoalesceUp(node.parent);
        }

        m_PagesByKey.erase(it);
        return true;
    }

    const SurfaceCachePage *SurfaceCachePageAllocator::Find(uint64_t cardKey) const
    {
        if (auto it = m_PagesByKey.find(cardKey); it != m_PagesByKey.end())
            return &it->second.page;
        return nullptr;
    }

    void SurfaceCachePageAllocator::UpdateAllocations(
        const std::vector<CardAllocationRequest> &requests,
        uint64_t frameIndex,
        uint32_t maxCapturesPerFrame,
        std::vector<CardCaptureTask> &outCaptureQueue)
    {
        outCaptureQueue.clear();

        for (auto &[_, entry] : m_PagesByKey)
        {
            entry.lockedThisFrame = false;
        }

        // Sort highest priority first (terrain cards stay pinned first)
        std::vector<const CardAllocationRequest *> sorted;
        sorted.reserve(requests.size());
        for (const auto &r : requests)
            sorted.push_back(&r);

        std::sort(sorted.begin(), sorted.end(), [](const CardAllocationRequest *a, const CardAllocationRequest *b)
        {
            if (a->isTerrain != b->isTerrain)
                return a->isTerrain;
            return a->priority > b->priority;
        });

        for (const CardAllocationRequest *req : sorted)
        {
            const uint32_t desired = NormalizeTileSize(req->desiredTileSize);
            auto it = m_PagesByKey.find(req->cardKey);

            if (it != m_PagesByKey.end())
            {
                it->second.page.lastUsedFrame = frameIndex;
                it->second.lockedThisFrame = true;
                if (req->forceDirty)
                    it->second.dirty = true;

                // Hysteresis: reallocate only when size tier jumps by >=2x and frame budget allows
                if (it->second.page.tileSize != desired && outCaptureQueue.size() < maxCapturesPerFrame)
                {
                    Free(req->cardKey);
                    SurfaceCachePage newPage{};
                    if (Allocate(req->cardKey, desired, frameIndex, newPage))
                    {
                        auto newIt = m_PagesByKey.find(req->cardKey);
                        if (newIt != m_PagesByKey.end())
                        {
                            newIt->second.lockedThisFrame = true;
                            newIt->second.dirty = false;
                        }
                        outCaptureQueue.push_back({
                            req->cardKey, req->instanceIndex, req->cardIndex,
                            newPage.tileX, newPage.tileY, newPage.tileSize, req->isTerrain
                        });
                        continue;
                    }
                }
                else if (it->second.dirty && outCaptureQueue.size() < maxCapturesPerFrame)
                {
                    it->second.dirty = false;
                    outCaptureQueue.push_back({
                        req->cardKey, req->instanceIndex, req->cardIndex,
                        it->second.page.tileX, it->second.page.tileY, it->second.page.tileSize, req->isTerrain
                    });
                }
            }
            else
            {
                // Allocate new page even if capture budget is hit (dirty=true until captured)
                SurfaceCachePage page{};
                if (Allocate(req->cardKey, desired, frameIndex, page))
                {
                    auto newIt = m_PagesByKey.find(req->cardKey);
                    if (newIt != m_PagesByKey.end())
                    {
                        newIt->second.lockedThisFrame = true;
                        if (outCaptureQueue.size() < maxCapturesPerFrame)
                        {
                            newIt->second.dirty = false;
                            outCaptureQueue.push_back({
                                req->cardKey, req->instanceIndex, req->cardIndex,
                                page.tileX, page.tileY, page.tileSize, req->isTerrain
                            });
                        }
                    }
                }
            }
        }
    }

    void SurfaceCachePageAllocator::ComputeTileUVRect(const SurfaceCachePage &page, glm::vec2 &outUVMin, glm::vec2 &outUVSize) const
    {
        const float invAtlas = 1.0f / static_cast<float>(std::max(m_AtlasSize, 1u));
        // Inset by 0.5 texel on each side so bilinear sampling never bleeds across buddy tiles
        outUVMin = glm::vec2(
            (static_cast<float>(page.tileX) + 0.5f) * invAtlas,
            (static_cast<float>(page.tileY) + 0.5f) * invAtlas);
        outUVSize = glm::vec2(
            std::max(static_cast<float>(page.tileSize) - 1.0f, 1.0f) * invAtlas,
            std::max(static_cast<float>(page.tileSize) - 1.0f, 1.0f) * invAtlas);
    }

    bool SurfaceCachePageAllocator::ValidateIntegrity() const
    {
        uint64_t treeTexels = 0u;
        uint32_t occupiedCount = 0u;
        std::vector<SurfaceCachePage> occupied;

        std::vector<int32_t> stack = m_RootNodes;
        while (!stack.empty())
        {
            const int32_t idx = stack.back();
            stack.pop_back();
            const QuadNode &n = m_Nodes[static_cast<size_t>(idx)];
            if (n.state == NodeState::Occupied)
            {
                treeTexels += static_cast<uint64_t>(n.size) * n.size;
                ++occupiedCount;
                occupied.push_back({ n.cardKey, n.x, n.y, n.size, TileSizeToTier(n.size), 0, true });
                auto it = m_PagesByKey.find(n.cardKey);
                if (it == m_PagesByKey.end() || it->second.nodeIndex != idx)
                    return false;
            }
            else if (n.state == NodeState::Split)
            {
                for (int i = 0; i < 4; ++i)
                {
                    if (n.children[i] < 0)
                        return false;
                    stack.push_back(n.children[i]);
                }
            }
        }

        if (treeTexels != m_AllocatedTexels || occupiedCount != m_PagesByKey.size())
            return false;

        for (size_t i = 0; i < occupied.size(); ++i)
        {
            for (size_t j = i + 1; j < occupied.size(); ++j)
            {
                const auto &a = occupied[i];
                const auto &b = occupied[j];
                const bool overlapX = a.tileX < (b.tileX + b.tileSize) && (a.tileX + a.tileSize) > b.tileX;
                const bool overlapY = a.tileY < (b.tileY + b.tileSize) && (a.tileY + a.tileSize) > b.tileY;
                if (overlapX && overlapY)
                    return false;
            }
        }
        return true;
    }
}
