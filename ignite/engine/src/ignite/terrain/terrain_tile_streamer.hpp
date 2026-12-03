// Copyright (c) 2026 Evangelion Manuhutu
#pragma once
#ifndef IGN_TERRAIN_TILE_STREAMER_HPP
#define IGN_TERRAIN_TILE_STREAMER_HPP

#include "ignite/core/base.hpp"
#include "ignite/terrain/terrain.hpp"
#include "ignite/serializer/binary_serializer.hpp"
#include "ignite/graphics/texture.hpp"

#include <deque>
#include <filesystem>
#include <list>
#include <unordered_map>
#include <vector>

namespace ignite
{
    struct TerrainStreamingConfig
    {
        uint32_t maxPhysicalPages = 256;       // e.g. 16x16 pages in atlas
        uint32_t maxUploadsPerFrame = 4;
        uint64_t maxUploadBytesPerFrame = 4 * 1024 * 1024;
        uint32_t tileSize = 64;
        uint32_t gutterSize = 2;
        float streamRadius = 600.0f;
    };

    struct TerrainStreamingStats
    {
        uint32_t residentTiles = 0;
        uint32_t totalTiles = 0;
        uint32_t pendingIO = 0;
        uint32_t uploadsThisFrame = 0;
        uint32_t evictionsThisFrame = 0;
        uint64_t vramBytesUsed = 0;
    };

    struct TerrainPageTableEntry
    {
        uint8_t atlasX = 0;
        uint8_t atlasY = 0;
        uint8_t residentMip = 0;
        uint8_t valid = 0;
    };

    class IGN_API TerrainTileStreamer
    {
    public:
        TerrainTileStreamer() = default;
        ~TerrainTileStreamer() = default;

        void Configure(const TerrainStreamingConfig &config, uint32_t tilesX, uint32_t tilesZ);
        void Reset();

        void Update(
            const TerrainData &data,
            const std::filesystem::path &terFilepath,
            const glm::vec3 &cameraLocalPos,
            const glm::vec2 *brushLocalXZ = nullptr);

        bool IsTileResident(uint32_t tileX, uint32_t tileZ) const;
        TerrainPageTableEntry GetPageTableEntry(uint32_t tileX, uint32_t tileZ) const;
        const std::vector<TerrainPageTableEntry> &GetPageTable() const { return m_PageTable; }
        const TerrainStreamingStats &GetStats() const { return m_Stats; }

        static float ComputeTilePriority(
            uint32_t tileX,
            uint32_t tileZ,
            uint32_t tilesX,
            uint32_t tilesZ,
            float worldSize,
            const glm::vec3 &cameraLocalPos,
            const glm::vec2 *brushLocalXZ);

    private:
        struct ResidentSlot
        {
            uint32_t tileX = 0;
            uint32_t tileZ = 0;
            uint32_t pageIdx = 0;
            uint64_t lastUsedFrame = 0;
        };

        uint64_t MakeKey(uint32_t tx, uint32_t tz) const { return (static_cast<uint64_t>(tz) << 32) | tx; }
        uint32_t AllocateOrEvictPage();

        TerrainStreamingConfig m_Config;
        uint32_t m_TilesX = 1;
        uint32_t m_TilesZ = 1;
        uint64_t m_FrameIndex = 0;

        std::vector<TerrainPageTableEntry> m_PageTable;
        std::list<uint32_t> m_LruOrder; // front = MRU, back = LRU
        std::unordered_map<uint64_t, ResidentSlot> m_ResidentTiles;
        std::unordered_map<uint32_t, std::list<uint32_t>::iterator> m_PageToLru;
        std::vector<uint32_t> m_FreePages;
        TerrainStreamingStats m_Stats;
    };
}

#endif
