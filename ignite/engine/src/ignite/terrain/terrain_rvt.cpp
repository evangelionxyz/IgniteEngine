// Copyright (c) 2026 Evangelion Manuhutu
#include "ignite_pch.hpp"
#include "terrain_rvt.hpp"
#include "ignite/core/device/device_manager.hpp"

#include <algorithm>
#include <cmath>

namespace ignite
{
    void TerrainRVTCache::Init(const TerrainRVTConfig &config)
    {
        m_Config = config;
        Reset();

        auto *dm = DeviceManager::GetInstance();
        if (dm && dm->GetDevice())
        {
            const uint32_t atlasRes = m_Config.pageSize * m_Config.pagesPerSide;
            TextureCreateInfo atlasInfo;
            atlasInfo.width = atlasRes;
            atlasInfo.height = atlasRes;
            atlasInfo.format = nri::Format::RGBA8_UNORM;
            atlasInfo.isUAV = true;
            atlasInfo.bindless = true;
            atlasInfo.samplerLinearFiltering = true;
            m_AlbedoRoughnessAtlas = Texture::Create(atlasInfo, "TerrainRVT_AlbedoRoughness");
            m_NormalAOAtlas = Texture::Create(atlasInfo, "TerrainRVT_NormalAO");

            TextureCreateInfo ptInfo;
            ptInfo.width = m_Config.virtualPagesPerSide;
            ptInfo.height = m_Config.virtualPagesPerSide;
            ptInfo.format = nri::Format::RGBA8_UNORM;
            ptInfo.bindless = true;
            ptInfo.samplerLinearFiltering = false;
            m_PageTableTexture = Texture::Create(ptInfo, "TerrainRVT_PageTable");
        }
    }

    void TerrainRVTCache::Reset()
    {
        const uint32_t vCount = m_Config.virtualPagesPerSide * m_Config.virtualPagesPerSide;
        m_PageTableCPU.assign(static_cast<size_t>(vCount) * 4u, 0u);
        m_DirtyFlags.assign(vCount, 1u);
        m_Resident.clear();
        m_LruOrder.clear();
        m_FreePhysPages.clear();
        const uint32_t pCount = m_Config.pagesPerSide * m_Config.pagesPerSide;
        for (uint32_t i = pCount; i > 0; --i)
        {
            m_FreePhysPages.push_back(i - 1u);
        }
        m_Stats = {};
    }

    void TerrainRVTCache::InvalidateRect(const TerrainDirtyRect &rect, uint32_t terrainResolution)
    {
        if (!rect.valid || terrainResolution < 2)
            return;

        const uint32_t vSide = m_Config.virtualPagesPerSide;
        const uint32_t vx0 = std::min((rect.minX * vSide) / terrainResolution, vSide - 1u);
        const uint32_t vx1 = std::min((rect.maxX * vSide) / terrainResolution, vSide - 1u);
        const uint32_t vz0 = std::min((rect.minZ * vSide) / terrainResolution, vSide - 1u);
        const uint32_t vz1 = std::min((rect.maxZ * vSide) / terrainResolution, vSide - 1u);

        for (uint32_t vz = vz0; vz <= vz1; ++vz)
        {
            for (uint32_t vx = vx0; vx <= vx1; ++vx)
            {
                const size_t idx = static_cast<size_t>(vz) * vSide + vx;
                if (idx < m_DirtyFlags.size())
                    m_DirtyFlags[idx] = 1u;
                auto it = m_Resident.find(MakeKey(vx, vz));
                if (it != m_Resident.end())
                    it->second.dirty = true;
            }
        }
    }

    void TerrainRVTCache::InvalidateAll()
    {
        std::fill(m_DirtyFlags.begin(), m_DirtyFlags.end(), 1u);
        for (auto &[k, slot] : m_Resident)
        {
            (void)k;
            slot.dirty = true;
        }
    }

    void TerrainRVTCache::Update(const TerrainData &data, const glm::vec3 &cameraLocalPos)
    {
        m_Stats.pagesBakedThisFrame = 0;
        const uint32_t vSide = m_Config.virtualPagesPerSide;
        const float halfSize = data.worldSize * 0.5f;
        const float pageWorld = data.worldSize / static_cast<float>(std::max(1u, vSide));

        struct BakeReq
        {
            uint32_t vx;
            uint32_t vz;
            float dist;
        };
        std::vector<BakeReq> requests;
        for (uint32_t vz = 0; vz < vSide; ++vz)
        {
            for (uint32_t vx = 0; vx < vSide; ++vx)
            {
                const size_t idx = static_cast<size_t>(vz) * vSide + vx;
                if (idx < m_DirtyFlags.size() && m_DirtyFlags[idx])
                {
                    const float cx = (static_cast<float>(vx) + 0.5f) * pageWorld - halfSize;
                    const float cz = (static_cast<float>(vz) + 0.5f) * pageWorld - halfSize;
                    requests.push_back({ vx, vz, std::hypot(cx - cameraLocalPos.x, cz - cameraLocalPos.z) });
                }
            }
        }

        m_Stats.dirtyPagesPending = static_cast<uint32_t>(requests.size());
        std::sort(requests.begin(), requests.end(), [](const BakeReq &a, const BakeReq &b) { return a.dist < b.dist; });

        for (const auto &req : requests)
        {
            if (m_Stats.pagesBakedThisFrame >= m_Config.maxPagesBakedPerFrame)
                break;

            const uint64_t key = MakeKey(req.vx, req.vz);
            uint32_t physIdx = 0;
            auto it = m_Resident.find(key);
            if (it != m_Resident.end())
            {
                physIdx = it->second.physIdx;
                it->second.dirty = false;
            }
            else
            {
                if (!m_FreePhysPages.empty())
                {
                    physIdx = m_FreePhysPages.back();
                    m_FreePhysPages.pop_back();
                }
                else if (!m_LruOrder.empty())
                {
                    physIdx = m_LruOrder.back();
                    m_LruOrder.pop_back();
                    for (auto vit = m_Resident.begin(); vit != m_Resident.end(); ++vit)
                    {
                        if (vit->second.physIdx == physIdx)
                        {
                            const size_t oldIdx = static_cast<size_t>(vit->second.vz) * vSide + vit->second.vx;
                            if (oldIdx * 4u + 3u < m_PageTableCPU.size())
                                m_PageTableCPU[oldIdx * 4u + 2u] = 0u;
                            m_Resident.erase(vit);
                            break;
                        }
                    }
                }
                m_LruOrder.push_front(physIdx);
                m_Resident[key] = RVTPageSlot{ req.vx, req.vz, physIdx, false };
            }

            const size_t ptBase = (static_cast<size_t>(req.vz) * vSide + req.vx) * 4u;
            m_PageTableCPU[ptBase + 0u] = static_cast<uint8_t>(physIdx % m_Config.pagesPerSide);
            m_PageTableCPU[ptBase + 1u] = static_cast<uint8_t>(physIdx / m_Config.pagesPerSide);
            m_PageTableCPU[ptBase + 2u] = 255u;
            m_PageTableCPU[ptBase + 3u] = 255u;

            m_DirtyFlags[static_cast<size_t>(req.vz) * vSide + req.vx] = 0u;
            m_Stats.pagesBakedThisFrame++;
        }

        if (m_Stats.pagesBakedThisFrame > 0 && m_PageTableTexture)
        {
            m_PageTableTexture->UploadRawData(m_PageTableCPU.data(), vSide * 4u, vSide * vSide * 4u);
        }

        m_Stats.residentPages = static_cast<uint32_t>(m_Resident.size());
        const uint32_t atlasRes = m_Config.pageSize * m_Config.pagesPerSide;
        m_Stats.vramBytesUsed = static_cast<uint64_t>(atlasRes) * atlasRes * 8ull;
    }
}
