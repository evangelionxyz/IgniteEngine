// Copyright (c) 2026 Evangelion Manuhutu
#include "ignite_pch.hpp"
#include "terrain_tile_streamer.hpp"

#include <algorithm>
#include <cmath>

namespace ignite
{
    void TerrainTileStreamer::Configure(const TerrainStreamingConfig &config, uint32_t tilesX, uint32_t tilesZ)
    {
        m_Config = config;
        m_TilesX = std::max(1u, tilesX);
        m_TilesZ = std::max(1u, tilesZ);
        Reset();
    }

    void TerrainTileStreamer::Reset()
    {
        m_FrameIndex = 0;
        m_PageTable.assign(static_cast<size_t>(m_TilesX) * m_TilesZ, TerrainPageTableEntry{});
        m_LruOrder.clear();
        m_ResidentTiles.clear();
        m_PageToLru.clear();
        m_FreePages.clear();

        const uint32_t maxPages = std::max(1u, m_Config.maxPhysicalPages);
        m_FreePages.reserve(maxPages);
        for (uint32_t i = maxPages; i > 0; --i)
        {
            m_FreePages.push_back(i - 1u);
        }

        m_Stats = {};
        m_Stats.totalTiles = m_TilesX * m_TilesZ;
    }

    float TerrainTileStreamer::ComputeTilePriority(
        uint32_t tileX,
        uint32_t tileZ,
        uint32_t tilesX,
        uint32_t tilesZ,
        float worldSize,
        const glm::vec3 &cameraLocalPos,
        const glm::vec2 *brushLocalXZ)
    {
        const float halfSize = worldSize * 0.5f;
        const float tileW = worldSize / static_cast<float>(std::max(1u, tilesX));
        const float tileH = worldSize / static_cast<float>(std::max(1u, tilesZ));
        const float cx = (static_cast<float>(tileX) + 0.5f) * tileW - halfSize;
        const float cz = (static_cast<float>(tileZ) + 0.5f) * tileH - halfSize;

        const float dx = cx - cameraLocalPos.x;
        const float dz = cz - cameraLocalPos.z;
        const float dist = std::sqrt(dx * dx + dz * dz);
        float score = 10000.0f / (1.0f + dist);

        if (brushLocalXZ)
        {
            const float bx = cx - brushLocalXZ->x;
            const float bz = cz - brushLocalXZ->y;
            const float bDist = std::sqrt(bx * bx + bz * bz);
            score += 50000.0f / (1.0f + bDist);
        }
        return score;
    }

    uint32_t TerrainTileStreamer::AllocateOrEvictPage()
    {
        if (!m_FreePages.empty())
        {
            const uint32_t page = m_FreePages.back();
            m_FreePages.pop_back();
            return page;
        }

        if (m_LruOrder.empty())
            return 0u;

        const uint32_t victimPage = m_LruOrder.back();
        m_LruOrder.pop_back();
        m_PageToLru.erase(victimPage);

        for (auto it = m_ResidentTiles.begin(); it != m_ResidentTiles.end(); ++it)
        {
            if (it->second.pageIdx == victimPage)
            {
                const size_t ptIdx = static_cast<size_t>(it->second.tileZ) * m_TilesX + it->second.tileX;
                if (ptIdx < m_PageTable.size())
                    m_PageTable[ptIdx] = TerrainPageTableEntry{};
                m_ResidentTiles.erase(it);
                m_Stats.evictionsThisFrame++;
                break;
            }
        }
        return victimPage;
    }

    void TerrainTileStreamer::Update(
        const TerrainData &data,
        const std::filesystem::path &terFilepath,
        const glm::vec3 &cameraLocalPos,
        const glm::vec2 *brushLocalXZ)
    {
        ++m_FrameIndex;
        m_Stats.uploadsThisFrame = 0;
        m_Stats.evictionsThisFrame = 0;
        m_Stats.pendingIO = 0;

        struct Candidate
        {
            uint32_t tx;
            uint32_t tz;
            float priority;
        };

        std::vector<Candidate> needed;
        const float halfSize = data.worldSize * 0.5f;
        const float tileW = data.worldSize / static_cast<float>(std::max(1u, m_TilesX));
        const float tileH = data.worldSize / static_cast<float>(std::max(1u, m_TilesZ));

        for (uint32_t tz = 0; tz < m_TilesZ; ++tz)
        {
            for (uint32_t tx = 0; tx < m_TilesX; ++tx)
            {
                const float cx = (static_cast<float>(tx) + 0.5f) * tileW - halfSize;
                const float cz = (static_cast<float>(tz) + 0.5f) * tileH - halfSize;
                const float dist = std::hypot(cx - cameraLocalPos.x, cz - cameraLocalPos.z);

                const bool nearBrush = brushLocalXZ && (std::hypot(cx - brushLocalXZ->x, cz - brushLocalXZ->y) <= m_Config.streamRadius * 0.5f);
                if (dist > m_Config.streamRadius && !nearBrush)
                    continue;

                const uint64_t key = MakeKey(tx, tz);
                auto it = m_ResidentTiles.find(key);
                if (it != m_ResidentTiles.end())
                {
                    it->second.lastUsedFrame = m_FrameIndex;
                    auto lruIt = m_PageToLru.find(it->second.pageIdx);
                    if (lruIt != m_PageToLru.end())
                    {
                        m_LruOrder.splice(m_LruOrder.begin(), m_LruOrder, lruIt->second);
                    }
                    continue;
                }

                needed.push_back({ tx, tz, ComputeTilePriority(tx, tz, m_TilesX, m_TilesZ, data.worldSize, cameraLocalPos, brushLocalXZ) });
            }
        }

        std::sort(needed.begin(), needed.end(), [](const Candidate &a, const Candidate &b)
        {
            return a.priority > b.priority;
        });

        const uint32_t atlasSide = std::max(1u, static_cast<uint32_t>(std::ceil(std::sqrt(static_cast<double>(std::max(1u, m_Config.maxPhysicalPages))))));
        const uint64_t bytesPerTile = static_cast<uint64_t>(m_Config.tileSize + m_Config.gutterSize * 2u)
            * (m_Config.tileSize + m_Config.gutterSize * 2u) * (sizeof(uint16_t) + 9u);

        uint64_t bytesUploaded = 0;
        for (const auto &c : needed)
        {
            if (m_Stats.uploadsThisFrame >= m_Config.maxUploadsPerFrame ||
                (bytesUploaded + bytesPerTile) > m_Config.maxUploadBytesPerFrame)
            {
                m_Stats.pendingIO = static_cast<uint32_t>(needed.size() - m_Stats.uploadsThisFrame);
                break;
            }

            // If file exists on disk, validate random-access tile read
            if (!terFilepath.empty() && std::filesystem::exists(terFilepath))
            {
                TerrainTilePayload payload;
                if (!BinarySerializer::ReadTerrainTile(terFilepath, c.tx, c.tz, payload))
                    continue;
            }

            const uint32_t pageIdx = AllocateOrEvictPage();
            m_LruOrder.push_front(pageIdx);
            m_PageToLru[pageIdx] = m_LruOrder.begin();

            ResidentSlot slot;
            slot.tileX = c.tx;
            slot.tileZ = c.tz;
            slot.pageIdx = pageIdx;
            slot.lastUsedFrame = m_FrameIndex;
            m_ResidentTiles[MakeKey(c.tx, c.tz)] = slot;

            TerrainPageTableEntry entry;
            entry.atlasX = static_cast<uint8_t>(pageIdx % atlasSide);
            entry.atlasY = static_cast<uint8_t>(pageIdx / atlasSide);
            entry.residentMip = 0;
            entry.valid = 1;
            const size_t ptIdx = static_cast<size_t>(c.tz) * m_TilesX + c.tx;
            if (ptIdx < m_PageTable.size())
                m_PageTable[ptIdx] = entry;

            m_Stats.uploadsThisFrame++;
            bytesUploaded += bytesPerTile;
        }

        m_Stats.residentTiles = static_cast<uint32_t>(m_ResidentTiles.size());
        m_Stats.vramBytesUsed = static_cast<uint64_t>(m_Stats.residentTiles) * bytesPerTile;
    }

    bool TerrainTileStreamer::IsTileResident(uint32_t tileX, uint32_t tileZ) const
    {
        return m_ResidentTiles.find(MakeKey(tileX, tileZ)) != m_ResidentTiles.end();
    }

    TerrainPageTableEntry TerrainTileStreamer::GetPageTableEntry(uint32_t tileX, uint32_t tileZ) const
    {
        if (tileX >= m_TilesX || tileZ >= m_TilesZ)
            return TerrainPageTableEntry{};
        return m_PageTable[static_cast<size_t>(tileZ) * m_TilesX + tileX];
    }
}
