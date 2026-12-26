// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_SURFACE_CACHE_ALLOCATOR_HPP
#define IGN_SURFACE_CACHE_ALLOCATOR_HPP

#include "ignite/core/base.hpp"
#include "ignite/graphics/gi/scgi_types.hpp"

#include <cstdint>
#include <unordered_map>
#include <vector>

namespace ignite
{
    struct SurfaceCachePage
    {
        uint64_t cardKey = 0;
        uint32_t tileX = 0;
        uint32_t tileY = 0;
        uint32_t tileSize = 0;
        uint32_t sizeTier = 0; // 0 = 32, 1 = 64, 2 = 128
        uint64_t lastUsedFrame = 0;
        bool valid = false;
    };

    struct CardAllocationRequest
    {
        uint64_t cardKey = 0;
        uint32_t instanceIndex = kSCGIInvalidIndex;
        uint32_t cardIndex = kSCGIInvalidIndex;
        float priority = 0.0f;          // Higher = allocated first (projected area / dist)
        uint32_t desiredTileSize = 64u; // 32, 64, or 128
        bool forceDirty = false;
        bool isTerrain = false;
    };

    struct CardCaptureTask
    {
        uint64_t cardKey = 0;
        uint32_t instanceIndex = kSCGIInvalidIndex;
        uint32_t cardIndex = kSCGIInvalidIndex;
        uint32_t tileX = 0;
        uint32_t tileY = 0;
        uint32_t tileSize = 64u;
        bool isTerrain = false;
    };

    // Pure CPU buddy / quadtree page allocator managing 32x32, 64x64, and 128x128 tiles
    // inside a square power-of-two Surface Cache Atlas (default 2048x2048).
    class IGN_API SurfaceCachePageAllocator
    {
    public:
        explicit SurfaceCachePageAllocator(uint32_t atlasSize = 2048u, uint32_t minTileSize = 32u, uint32_t maxTileSize = 128u);

        void Reset(uint32_t atlasSize = 0u);

        bool Allocate(uint64_t cardKey, uint32_t desiredTileSize, uint64_t frameIndex, SurfaceCachePage &outPage);
        bool Touch(uint64_t cardKey, uint64_t frameIndex);
        bool Free(uint64_t cardKey);
        const SurfaceCachePage *Find(uint64_t cardKey) const;

        // Prioritizes requests, updates residency with hysteresis, evicts LRU pages when full,
        // and outputs up to maxCapturesPerFrame newly allocated or dirtied capture tasks.
        void UpdateAllocations(
            const std::vector<CardAllocationRequest> &requests,
            uint64_t frameIndex,
            uint32_t maxCapturesPerFrame,
            std::vector<CardCaptureTask> &outCaptureQueue);

        // Computes half-texel-safe normalized UV rect for a tile inside the atlas.
        void ComputeTileUVRect(const SurfaceCachePage &page, glm::vec2 &outUVMin, glm::vec2 &outUVSize) const;

        uint32_t GetAtlasSize() const { return m_AtlasSize; }
        uint32_t GetMinTileSize() const { return m_MinTileSize; }
        uint32_t GetMaxTileSize() const { return m_MaxTileSize; }
        uint32_t GetAllocatedPageCount() const { return static_cast<uint32_t>(m_PagesByKey.size()); }
        uint64_t GetAllocatedTexels() const { return m_AllocatedTexels; }
        uint64_t GetTotalTexels() const { return static_cast<uint64_t>(m_AtlasSize) * m_AtlasSize; }

        // Verification helper for unit tests: returns true iff tree accounting matches live pages
        // and no two live pages overlap.
        bool ValidateIntegrity() const;

    private:
        enum class NodeState : uint8_t
        {
            Free = 0,
            Split = 1,
            Occupied = 2
        };

        struct QuadNode
        {
            uint32_t x = 0;
            uint32_t y = 0;
            uint32_t size = 0;
            int32_t parent = -1;
            int32_t children[4] = { -1, -1, -1, -1 };
            NodeState state = NodeState::Free;
            uint64_t cardKey = 0;
        };

        struct AllocationEntry
        {
            SurfaceCachePage page;
            int32_t nodeIndex = -1;
            bool dirty = true;
            bool lockedThisFrame = false;
        };

        uint32_t NormalizeTileSize(uint32_t desired) const;
        int32_t FindOrSplitFreeNode(uint32_t targetSize);
        int32_t FindFreeNodeRecursive(int32_t nodeIdx, uint32_t targetSize);
        int32_t SplitAndDescend(int32_t nodeIdx, uint32_t targetSize);
        void TryCoalesceUp(int32_t nodeIdx);
        bool EvictLRUToFit(uint32_t targetSize, uint64_t currentFrame);

        uint32_t m_AtlasSize = 2048u;
        uint32_t m_MinTileSize = 32u;
        uint32_t m_MaxTileSize = 128u;
        uint64_t m_AllocatedTexels = 0u;

        std::vector<QuadNode> m_Nodes;
        std::vector<int32_t> m_RootNodes;
        std::unordered_map<uint64_t, AllocationEntry> m_PagesByKey;
    };
}

#endif
