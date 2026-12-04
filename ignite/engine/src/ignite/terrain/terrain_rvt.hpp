// Copyright (c) 2026 Evangelion Manuhutu
#pragma once
#ifndef IGN_TERRAIN_RVT_HPP
#define IGN_TERRAIN_RVT_HPP

#include "ignite/core/base.hpp"
#include "ignite/terrain/terrain.hpp"
#include "ignite/graphics/texture.hpp"

#include <list>
#include <unordered_map>
#include <vector>

namespace ignite
{
    struct TerrainRVTConfig
    {
        uint32_t pageSize = 256;
        uint32_t pagesPerSide = 8; // 8x8 = 64 physical pages (2048x2048 atlas)
        uint32_t virtualPagesPerSide = 16;
        uint32_t maxPagesBakedPerFrame = 4;
    };

    struct TerrainRVTStats
    {
        uint32_t residentPages = 0;
        uint32_t dirtyPagesPending = 0;
        uint32_t pagesBakedThisFrame = 0;
        uint64_t vramBytesUsed = 0;
    };

    class IGN_API TerrainRVTCache
    {
    public:
        TerrainRVTCache() = default;
        ~TerrainRVTCache() = default;

        void Init(const TerrainRVTConfig &config = {});
        void Reset();
        void InvalidateRect(const TerrainDirtyRect &rect, uint32_t terrainResolution);
        void InvalidateAll();

        void Update(const TerrainData &data, const glm::vec3 &cameraLocalPos);

        Ref<Texture> GetAlbedoRoughnessAtlas() const { return m_AlbedoRoughnessAtlas; }
        Ref<Texture> GetNormalAOAtlas() const { return m_NormalAOAtlas; }
        Ref<Texture> GetPageTableTexture() const { return m_PageTableTexture; }
        const TerrainRVTConfig &GetConfig() const { return m_Config; }
        const TerrainRVTStats &GetStats() const { return m_Stats; }

    private:
        struct RVTPageSlot
        {
            uint32_t vx = 0;
            uint32_t vz = 0;
            uint32_t physIdx = 0;
            bool dirty = true;
        };

        uint64_t MakeKey(uint32_t vx, uint32_t vz) const { return (static_cast<uint64_t>(vz) << 32) | vx; }

        TerrainRVTConfig m_Config;
        TerrainRVTStats m_Stats;
        std::vector<uint8_t> m_PageTableCPU; // RGBA8: R=physX, G=physY, B=valid(255/0), A=0
        std::vector<uint8_t> m_DirtyFlags;
        std::unordered_map<uint64_t, RVTPageSlot> m_Resident;
        std::list<uint32_t> m_LruOrder;
        std::vector<uint32_t> m_FreePhysPages;

        Ref<Texture> m_AlbedoRoughnessAtlas;
        Ref<Texture> m_NormalAOAtlas;
        Ref<Texture> m_PageTableTexture;
    };
}

#endif
