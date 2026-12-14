#include "ignite_pch.hpp"
#include "terrain.hpp"
#include "ignite/core/logger.hpp"
#include "ignite/asset/asset_manager.hpp"
#include "ignite/graphics/texture.hpp"
#include "ignite/serializer/binary_serializer.hpp"
#include <stb_image.h>
#include <stb_image_write.h>
#include <glm/glm.hpp>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <limits>

namespace ignite
{
    void TerrainData::InitFlat(uint32_t res, float size, float maxH)
    {
        resolution = std::clamp(res, 2u, 4096u);
        worldSize = size;
        maxHeight = maxH;
        heightmap.assign(static_cast<size_t>(resolution) * static_cast<size_t>(resolution), 0.0f);
        InitSplatAndMasks(resolution);
        if (layers.empty())
        {
            InitDefaultLayers();
        }
        MarkHeightDirty(0, 0, resolution - 1, resolution - 1);
        dirty = true;
    }

    void TerrainData::InitSplatAndMasks(uint32_t splatRes)
    {
        splatResolution = splatRes > 0 ? std::clamp(splatRes, 2u, 4096u) : std::clamp(resolution, 2u, 4096u);
        const size_t texelCount = static_cast<size_t>(splatResolution) * static_cast<size_t>(splatResolution);
        splatMap0.assign(texelCount * 4u, 0u);
        splatMap1.assign(texelCount * 4u, 0u);
        for (size_t i = 0; i < texelCount; ++i)
        {
            splatMap0[i * 4u + 0u] = 255u;
        }
        foliageMask.assign(texelCount, 255u);
        holeMask.assign(static_cast<size_t>(resolution) * static_cast<size_t>(resolution), 0u);
        MarkSplatDirty(0, 0, splatResolution - 1, splatResolution - 1);
        MarkFoliageDirty(0, 0, splatResolution - 1, splatResolution - 1);
    }

    void TerrainData::InitDefaultLayers()
    {
        layers.clear();
        layers.resize(4);

        // Layer 0: Grass on flat / gentle slopes
        layers[0].name = "Grass";
        layers[0].tint = glm::vec4(0.28f, 0.48f, 0.16f, 1.0f);
        layers[0].uvScale = 16.0f;
        layers[0].triplanarThreshold = 0.55f;
        layers[0].rule.minSlopeDeg = 0.0f;
        layers[0].rule.maxSlopeDeg = 32.0f;
        layers[0].rule.slopeBlendDeg = 8.0f;
        layers[0].rule.minHeightNorm = 0.08f;
        layers[0].rule.maxHeightNorm = 0.82f;
        layers[0].rule.heightBlend = 0.08f;
        layers[0].rule.ruleWeight = 1.0f;
        layers[0].rule.priority = 1.0f;

        // Layer 1: Cliff Rock on steep slopes
        layers[1].name = "Rock";
        layers[1].tint = glm::vec4(0.38f, 0.36f, 0.34f, 1.0f);
        layers[1].uvScale = 8.0f;
        layers[1].triplanarThreshold = 0.90f;
        layers[1].rule.minSlopeDeg = 26.0f;
        layers[1].rule.maxSlopeDeg = 90.0f;
        layers[1].rule.slopeBlendDeg = 8.0f;
        layers[1].rule.minHeightNorm = 0.0f;
        layers[1].rule.maxHeightNorm = 1.0f;
        layers[1].rule.heightBlend = 0.05f;
        layers[1].rule.ruleWeight = 1.0f;
        layers[1].rule.priority = 2.0f;

        // Layer 2: Sand / Shore at low elevation
        layers[2].name = "Sand";
        layers[2].tint = glm::vec4(0.72f, 0.65f, 0.48f, 1.0f);
        layers[2].uvScale = 14.0f;
        layers[2].triplanarThreshold = 0.45f;
        layers[2].rule.minSlopeDeg = 0.0f;
        layers[2].rule.maxSlopeDeg = 40.0f;
        layers[2].rule.slopeBlendDeg = 10.0f;
        layers[2].rule.minHeightNorm = 0.0f;
        layers[2].rule.maxHeightNorm = 0.14f;
        layers[2].rule.heightBlend = 0.06f;
        layers[2].rule.ruleWeight = 0.95f;
        layers[2].rule.priority = 1.5f;

        // Layer 3: Snow on high peaks
        layers[3].name = "Snow";
        layers[3].tint = glm::vec4(0.92f, 0.95f, 0.98f, 1.0f);
        layers[3].uvScale = 12.0f;
        layers[3].triplanarThreshold = 0.60f;
        layers[3].rule.minSlopeDeg = 0.0f;
        layers[3].rule.maxSlopeDeg = 48.0f;
        layers[3].rule.slopeBlendDeg = 10.0f;
        layers[3].rule.minHeightNorm = 0.76f;
        layers[3].rule.maxHeightNorm = 1.0f;
        layers[3].rule.heightBlend = 0.08f;
        layers[3].rule.ruleWeight = 1.0f;
        layers[3].rule.priority = 2.5f;
    }

    float TerrainData::GetHeight(uint32_t x, uint32_t z) const
    {
        if (x >= resolution || z >= resolution || heightmap.empty())
        {
            return 0.0f;
        }
        return heightmap[static_cast<size_t>(z) * resolution + x];
    }

    void TerrainData::SetHeight(uint32_t x, uint32_t z, float val)
    {
        if (x >= resolution || z >= resolution || heightmap.empty())
        {
            return;
        }
        heightmap[static_cast<size_t>(z) * resolution + x] = std::clamp(val, 0.0f, 1.0f);
        MarkHeightDirty(x, z, x, z);
        dirty = true;
    }

    uint8_t TerrainData::GetSplatWeight(uint32_t x, uint32_t z, uint32_t layerIndex) const
    {
        if (layerIndex >= kMaxTerrainLayers || x >= splatResolution || z >= splatResolution)
            return 0u;

        const size_t idx = (static_cast<size_t>(z) * splatResolution + x) * 4u + (layerIndex & 3u);
        if (layerIndex < 4u)
            return idx < splatMap0.size() ? splatMap0[idx] : 0u;
        return idx < splatMap1.size() ? splatMap1[idx] : 0u;
    }

    void TerrainData::SetSplatWeight(uint32_t x, uint32_t z, uint32_t layerIndex, uint8_t weight)
    {
        if (layerIndex >= kMaxTerrainLayers || x >= splatResolution || z >= splatResolution)
            return;

        if (splatMap0.empty() || splatMap1.empty())
            InitSplatAndMasks(splatResolution > 0 ? splatResolution : resolution);

        const size_t idx = (static_cast<size_t>(z) * splatResolution + x) * 4u + (layerIndex & 3u);
        if (layerIndex < 4u)
            splatMap0[idx] = weight;
        else
            splatMap1[idx] = weight;

        MarkSplatDirty(x, z, x, z);
        dirty = true;
    }

    void TerrainData::NormalizeSplatAt(uint32_t x, uint32_t z, int pinnedLayer)
    {
        if (x >= splatResolution || z >= splatResolution || splatMap0.empty() || splatMap1.empty())
            return;

        const size_t base = (static_cast<size_t>(z) * splatResolution + x) * 4u;
        float w[kMaxTerrainLayers] = {};
        for (uint32_t i = 0; i < 4; ++i)
        {
            w[i] = static_cast<float>(splatMap0[base + i]);
            w[i + 4] = static_cast<float>(splatMap1[base + i]);
        }

        if (pinnedLayer >= 0 && pinnedLayer < static_cast<int>(kMaxTerrainLayers))
        {
            const float pinnedVal = std::clamp(w[pinnedLayer], 0.0f, 255.0f);
            const float remainingTarget = 255.0f - pinnedVal;
            float otherSum = 0.0f;
            for (uint32_t i = 0; i < kMaxTerrainLayers; ++i)
            {
                if (static_cast<int>(i) != pinnedLayer)
                    otherSum += w[i];
            }
            if (otherSum > 1e-4f)
            {
                const float scale = remainingTarget / otherSum;
                for (uint32_t i = 0; i < kMaxTerrainLayers; ++i)
                {
                    if (static_cast<int>(i) != pinnedLayer)
                        w[i] *= scale;
                }
            }
            else
            {
                for (uint32_t i = 0; i < kMaxTerrainLayers; ++i)
                {
                    if (static_cast<int>(i) != pinnedLayer)
                        w[i] = 0.0f;
                }
                if (remainingTarget > 0.0f)
                {
                    const uint32_t fallback = (pinnedLayer == 0) ? 1u : 0u;
                    w[fallback] = remainingTarget;
                }
            }
            w[pinnedLayer] = pinnedVal;
        }
        else
        {
            float sum = 0.0f;
            for (float v : w) sum += v;
            if (sum > 1e-4f)
            {
                const float scale = 255.0f / sum;
                for (float &v : w) v *= scale;
            }
            else
            {
                w[0] = 255.0f;
            }
        }

        uint32_t intSum = 0;
        uint32_t maxIdx = 0;
        uint32_t maxVal = 0;
        uint8_t out[kMaxTerrainLayers] = {};
        for (uint32_t i = 0; i < kMaxTerrainLayers; ++i)
        {
            const uint32_t val = static_cast<uint32_t>(std::clamp(std::lround(w[i]), 0l, 255l));
            out[i] = static_cast<uint8_t>(val);
            intSum += val;
            if (val >= maxVal)
            {
                maxVal = val;
                maxIdx = i;
            }
        }
        if (intSum != 255u)
        {
            const int diff = 255 - static_cast<int>(intSum);
            out[maxIdx] = static_cast<uint8_t>(std::clamp(static_cast<int>(out[maxIdx]) + diff, 0, 255));
        }

        for (uint32_t i = 0; i < 4; ++i)
        {
            splatMap0[base + i] = out[i];
            splatMap1[base + i] = out[i + 4];
        }
    }

    uint8_t TerrainData::GetFoliageMask(uint32_t x, uint32_t z) const
    {
        if (x >= splatResolution || z >= splatResolution || foliageMask.empty())
            return 255u;
        return foliageMask[static_cast<size_t>(z) * splatResolution + x];
    }

    void TerrainData::SetFoliageMask(uint32_t x, uint32_t z, uint8_t val)
    {
        if (x >= splatResolution || z >= splatResolution)
            return;
        if (foliageMask.empty())
            InitSplatAndMasks(splatResolution > 0 ? splatResolution : resolution);
        foliageMask[static_cast<size_t>(z) * splatResolution + x] = val;
        MarkFoliageDirty(x, z, x, z);
        dirty = true;
    }

    bool TerrainData::IsHole(uint32_t x, uint32_t z) const
    {
        if (x >= resolution || z >= resolution || holeMask.empty())
            return false;
        return holeMask[static_cast<size_t>(z) * resolution + x] != 0u;
    }

    void TerrainData::SetHole(uint32_t x, uint32_t z, bool isHole)
    {
        if (x >= resolution || z >= resolution)
            return;
        if (holeMask.size() != static_cast<size_t>(resolution) * resolution)
            holeMask.assign(static_cast<size_t>(resolution) * resolution, 0u);
        holeMask[static_cast<size_t>(z) * resolution + x] = isHole ? 1u : 0u;
        dirty = true;
    }

    bool TerrainData::ImportRaw16(const std::filesystem::path &filepath, uint32_t res)
    {
        if (res < 2 || res > 4096)
            return false;
        std::ifstream inFile(filepath, std::ios::binary);
        if (!inFile.is_open())
            return false;

        const size_t count = static_cast<size_t>(res) * res;
        std::vector<uint16_t> raw(count);
        inFile.read(reinterpret_cast<char *>(raw.data()), static_cast<std::streamsize>(count * sizeof(uint16_t)));
        if (inFile.gcount() != static_cast<std::streamsize>(count * sizeof(uint16_t)))
            return false;

        resolution = res;
        heightmap.resize(count);
        for (size_t i = 0; i < count; ++i)
        {
            heightmap[i] = static_cast<float>(raw[i]) / 65535.0f;
        }
        InitSplatAndMasks(resolution);
        if (layers.empty())
            InitDefaultLayers();
        MarkHeightDirty(0, 0, resolution - 1u, resolution - 1u);
        dirty = true;
        return true;
    }

    bool TerrainData::ExportRaw16(const std::filesystem::path &filepath) const
    {
        if (heightmap.empty() || resolution < 2)
            return false;
        std::ofstream of(filepath, std::ios::binary | std::ios::trunc);
        if (!of.is_open())
            return false;

        std::vector<uint16_t> raw(heightmap.size());
        for (size_t i = 0; i < heightmap.size(); ++i)
        {
            raw[i] = static_cast<uint16_t>(std::clamp(heightmap[i], 0.0f, 1.0f) * 65535.0f + 0.5f);
        }
        of.write(reinterpret_cast<const char *>(raw.data()), static_cast<std::streamsize>(raw.size() * sizeof(uint16_t)));
        return of.good();
    }

    bool TerrainData::ExportSplatPNG(const std::filesystem::path &filepath, uint32_t mapIndex) const
    {
        if (splatResolution < 2)
            return false;
        const auto &src = (mapIndex == 0u) ? splatMap0 : splatMap1;
        if (src.size() != static_cast<size_t>(splatResolution) * splatResolution * 4u)
            return false;
        return stbi_write_png(
            filepath.generic_string().c_str(),
            static_cast<int>(splatResolution),
            static_cast<int>(splatResolution),
            4,
            src.data(),
            static_cast<int>(splatResolution * 4u)) == 1;
    }

    uint32_t TerrainData::GetTileCountX() const
    {
        const uint32_t ts = std::max(1u, tileSize);
        return (std::max(1u, resolution) + ts - 1u) / ts;
    }

    uint32_t TerrainData::GetTileCountZ() const
    {
        const uint32_t ts = std::max(1u, tileSize);
        return (std::max(1u, resolution) + ts - 1u) / ts;
    }

    static void MarkTilesInRect(std::vector<uint8_t> &tiles, uint32_t tilesX, uint32_t tilesZ, uint32_t tileSize, uint32_t minX, uint32_t minZ, uint32_t maxX, uint32_t maxZ)
    {
        const size_t total = static_cast<size_t>(tilesX) * static_cast<size_t>(tilesZ);
        if (tiles.size() != total)
            tiles.assign(total, 0u);

        const uint32_t tx0 = std::min(minX / tileSize, tilesX - 1u);
        const uint32_t tx1 = std::min(maxX / tileSize, tilesX - 1u);
        const uint32_t tz0 = std::min(minZ / tileSize, tilesZ - 1u);
        const uint32_t tz1 = std::min(maxZ / tileSize, tilesZ - 1u);
        for (uint32_t tz = tz0; tz <= tz1; ++tz)
        {
            for (uint32_t tx = tx0; tx <= tx1; ++tx)
            {
                tiles[static_cast<size_t>(tz) * tilesX + tx] = 1u;
            }
        }
    }

    void TerrainData::MarkHeightDirty(uint32_t minX, uint32_t minZ, uint32_t maxX, uint32_t maxZ)
    {
        if (resolution == 0) return;
        minX = std::min(minX, resolution - 1u);
        maxX = std::min(maxX, resolution - 1u);
        minZ = std::min(minZ, resolution - 1u);
        maxZ = std::min(maxZ, resolution - 1u);
        dirtyHeightRect.Expand(minX, minZ, maxX, maxZ);
        MarkTilesInRect(dirtyHeightTiles, GetTileCountX(), GetTileCountZ(), std::max(1u, tileSize), minX, minZ, maxX, maxZ);
    }

    void TerrainData::MarkSplatDirty(uint32_t minX, uint32_t minZ, uint32_t maxX, uint32_t maxZ)
    {
        if (splatResolution == 0) return;
        minX = std::min(minX, splatResolution - 1u);
        maxX = std::min(maxX, splatResolution - 1u);
        minZ = std::min(minZ, splatResolution - 1u);
        maxZ = std::min(maxZ, splatResolution - 1u);
        dirtySplatRect.Expand(minX, minZ, maxX, maxZ);
        MarkTilesInRect(dirtySplatTiles, GetTileCountX(), GetTileCountZ(), std::max(1u, tileSize), minX, minZ, maxX, maxZ);
    }

    void TerrainData::MarkFoliageDirty(uint32_t minX, uint32_t minZ, uint32_t maxX, uint32_t maxZ)
    {
        if (splatResolution == 0) return;
        minX = std::min(minX, splatResolution - 1u);
        maxX = std::min(maxX, splatResolution - 1u);
        minZ = std::min(minZ, splatResolution - 1u);
        maxZ = std::min(maxZ, splatResolution - 1u);
        dirtyFoliageRect.Expand(minX, minZ, maxX, maxZ);
        MarkTilesInRect(dirtyFoliageTiles, GetTileCountX(), GetTileCountZ(), std::max(1u, tileSize), minX, minZ, maxX, maxZ);
    }

    void TerrainData::ClearDirtyFlags()
    {
        dirtyHeightRect.Reset();
        dirtySplatRect.Reset();
        dirtyFoliageRect.Reset();
        std::fill(dirtyHeightTiles.begin(), dirtyHeightTiles.end(), 0u);
        std::fill(dirtySplatTiles.begin(), dirtySplatTiles.end(), 0u);
        std::fill(dirtyFoliageTiles.begin(), dirtyFoliageTiles.end(), 0u);
    }

    bool TerrainData::LoadHeightmap(const std::string &filepath)
    {
        int width = 0;
        int height = 0;
        int channels = 0;

        if (stbi_is_16_bit(filepath.c_str()))
        {
            uint16_t *pixels = stbi_load_16(filepath.c_str(), &width, &height, &channels, 1);
            if (!pixels)
            {
                LOG_ERROR("[TerrainData] Failed to load 16-bit heightmap: {}", filepath);
                return false;
            }

            resolution = static_cast<uint32_t>(width);
            heightmap.resize(static_cast<size_t>(width) * static_cast<size_t>(height));
            for (int i = 0; i < width * height; ++i)
            {
                heightmap[i] = static_cast<float>(pixels[i]) / 65535.0f;
            }
            stbi_image_free(pixels);
        }
        else
        {
            uint8_t *pixels = stbi_load(filepath.c_str(), &width, &height, &channels, 1);
            if (!pixels)
            {
                LOG_ERROR("[TerrainData] Failed to load heightmap: {}", filepath);
                return false;
            }

            resolution = static_cast<uint32_t>(width);
            heightmap.resize(static_cast<size_t>(width) * static_cast<size_t>(height));
            for (int i = 0; i < width * height; ++i)
            {
                heightmap[i] = static_cast<float>(pixels[i]) / 255.0f;
            }
            stbi_image_free(pixels);
        }

        InitSplatAndMasks(resolution);
        if (layers.empty())
            InitDefaultLayers();
        MarkHeightDirty(0, 0, resolution - 1, resolution - 1);
        dirty = true;
        LOG_INFO("[TerrainData] Loaded heightmap ({}, {}) from {}", width, height, filepath);
        return true;
    }

    float TerrainData::SampleHeight(float worldX, float worldZ) const
    {
        if (resolution < 2 || worldSize <= 0.0f || heightmap.empty())
        {
            return 0.0f;
        }

        float halfSize = worldSize * 0.5f;
        float normX = (worldX + halfSize) / worldSize;
        float normZ = (worldZ + halfSize) / worldSize;

        normX = glm::clamp(normX, 0.0f, 1.0f);
        normZ = glm::clamp(normZ, 0.0f, 1.0f);

        float gridX = normX * static_cast<float>(resolution - 1);
        float gridZ = normZ * static_cast<float>(resolution - 1);

        uint32_t x0 = static_cast<uint32_t>(gridX);
        uint32_t z0 = static_cast<uint32_t>(gridZ);
        uint32_t x1 = std::min(x0 + 1, resolution - 1);
        uint32_t z1 = std::min(z0 + 1, resolution - 1);

        float tx = gridX - static_cast<float>(x0);
        float tz = gridZ - static_cast<float>(z0);

        float h00 = GetHeight(x0, z0);
        float h10 = GetHeight(x1, z0);
        float h01 = GetHeight(x0, z1);
        float h11 = GetHeight(x1, z1);

        float h0 = glm::mix(h00, h10, tx);
        float h1 = glm::mix(h01, h11, tx);

        return glm::mix(h0, h1, tz) * maxHeight;
    }

    glm::vec3 TerrainData::SampleNormal(float worldX, float worldZ) const
    {
        float delta = worldSize / static_cast<float>(std::max(1u, resolution - 1));
        float hL = SampleHeight(worldX - delta, worldZ);
        float hR = SampleHeight(worldX + delta, worldZ);
        float hD = SampleHeight(worldX, worldZ - delta);
        float hU = SampleHeight(worldX, worldZ + delta);

        glm::vec3 n(hL - hR, 2.0f * delta, hD - hU);
        return glm::normalize(n);
    }

    bool TerrainData::RaycastHeightfield(const Ray &localRay, float maxDist, RaycastHit &outHit) const
    {
        if (resolution < 2 || worldSize <= 0.0f || heightmap.empty() || maxDist <= 0.0f)
            return false;

        const glm::vec3 dir = glm::normalize(localRay.direction);
        const float halfSize = worldSize * 0.5f;
        const glm::vec3 boxMin(-halfSize, -1.0f, -halfSize);
        const glm::vec3 boxMax(halfSize, maxHeight + 1.0f, halfSize);

        float tMin = 0.0f;
        float tMax = maxDist;
        for (int axis = 0; axis < 3; ++axis)
        {
            if (std::abs(dir[axis]) < 1e-7f)
            {
                if (localRay.origin[axis] < boxMin[axis] || localRay.origin[axis] > boxMax[axis])
                    return false;
            }
            else
            {
                const float invD = 1.0f / dir[axis];
                float t0 = (boxMin[axis] - localRay.origin[axis]) * invD;
                float t1 = (boxMax[axis] - localRay.origin[axis]) * invD;
                if (t0 > t1) std::swap(t0, t1);
                tMin = std::max(tMin, t0);
                tMax = std::min(tMax, t1);
                if (tMin > tMax)
                    return false;
            }
        }

        const float cellSize = worldSize / static_cast<float>(resolution - 1u);
        const float step = std::max(0.05f, cellSize * 0.5f);

        auto isSampleHole = [&](float x, float z) -> bool
        {
            if (holeMask.size() != static_cast<size_t>(resolution) * resolution)
                return false;
            const float u = (x + halfSize) / worldSize;
            const float v = (z + halfSize) / worldSize;
            if (u < 0.0f || u > 1.0f || v < 0.0f || v > 1.0f)
                return false;
            const uint32_t gx = std::min(resolution - 2u, static_cast<uint32_t>(u * static_cast<float>(resolution - 1u)));
            const uint32_t gz = std::min(resolution - 2u, static_cast<uint32_t>(v * static_cast<float>(resolution - 1u)));
            return IsHole(gx, gz) || IsHole(gx + 1u, gz) || IsHole(gx, gz + 1u) || IsHole(gx + 1u, gz + 1u);
        };

        float prevT = tMin;
        glm::vec3 prevP = localRay.origin + dir * prevT;
        float prevDiff = prevP.y - SampleHeight(prevP.x, prevP.z);

        // Ray already starts below terrain surface
        if (prevDiff <= 0.0f && prevT == 0.0f && !isSampleHole(prevP.x, prevP.z))
        {
            outHit.fraction = 0.0f;
            outHit.hitPoint = glm::vec3(prevP.x, SampleHeight(prevP.x, prevP.z), prevP.z);
            outHit.hitNormal = SampleNormal(prevP.x, prevP.z);
            return true;
        }

        for (float t = tMin + step; t <= tMax + step; t += step)
        {
            const float clampedT = std::min(t, tMax);
            const glm::vec3 p = localRay.origin + dir * clampedT;
            const float terrainY = SampleHeight(p.x, p.z);
            const float diff = p.y - terrainY;

            if (diff <= 0.0f && prevDiff >= 0.0f)
            {
                // Binary search refinement
                float lo = prevT;
                float hi = clampedT;
                for (int iter = 0; iter < 8; ++iter)
                {
                    const float mid = 0.5f * (lo + hi);
                    const glm::vec3 mp = localRay.origin + dir * mid;
                    const float mDiff = mp.y - SampleHeight(mp.x, mp.z);
                    if (mDiff > 0.0f)
                        lo = mid;
                    else
                        hi = mid;
                }

                const float hitT = 0.5f * (lo + hi);
                glm::vec3 hitP = localRay.origin + dir * hitT;
                if (!isSampleHole(hitP.x, hitP.z))
                {
                    hitP.y = SampleHeight(hitP.x, hitP.z);

                    outHit.fraction = std::clamp(hitT / maxDist, 0.0f, 1.0f);
                    outHit.hitPoint = hitP;
                    outHit.hitNormal = SampleNormal(hitP.x, hitP.z);
                    return true;
                }
            }

            prevT = clampedT;
            prevDiff = diff;
            if (clampedT >= tMax)
                break;
        }

        return false;
    }

    void TerrainData::ComputeChunkMetrics(
        uint32_t startX, uint32_t endX,
        uint32_t startZ, uint32_t endZ,
        AABB &outBounds,
        glm::vec3 &outNormalConeAxis,
        float &outNormalConeSinAngle,
        std::array<float, kMaxTerrainLods> &outLodErrors) const
    {
        const uint32_t res = std::max(2u, resolution);
        const float step = worldSize / static_cast<float>(res - 1u);
        const float halfSize = worldSize * 0.5f;

        glm::vec3 minPos(std::numeric_limits<float>::max());
        glm::vec3 maxPos(std::numeric_limits<float>::lowest());
        glm::vec3 avgNormal(0.0f);
        std::vector<glm::vec3> normals;
        const uint32_t cx = endX - startX + 1u;
        const uint32_t cz = endZ - startZ + 1u;
        normals.reserve(static_cast<size_t>(cx) * static_cast<size_t>(cz));

        for (uint32_t z = startZ; z <= endZ; ++z)
        {
            for (uint32_t x = startX; x <= endX; ++x)
            {
                const float px = static_cast<float>(x) * step - halfSize;
                const float pz = static_cast<float>(z) * step - halfSize;
                const float py = GetHeight(x, z) * maxHeight;

                minPos = glm::min(minPos, glm::vec3(px, py, pz));
                maxPos = glm::max(maxPos, glm::vec3(px, py, pz));

                const float hL = GetHeight(x > 0 ? x - 1 : x, z);
                const float hR = GetHeight(x < res - 1 ? x + 1 : x, z);
                const float hD = GetHeight(x, z > 0 ? z - 1 : z);
                const float hU = GetHeight(x, z < res - 1 ? z + 1 : z);
                const glm::vec3 n = glm::normalize(glm::vec3((hL - hR) * maxHeight, 2.0f * step, (hD - hU) * maxHeight));
                normals.push_back(n);
                avgNormal += n;
            }
        }

        outBounds.min = minPos;
        outBounds.max = maxPos;

        const float avgLen = glm::length(avgNormal);
        outNormalConeAxis = avgLen > 1e-5f ? (avgNormal / avgLen) : glm::vec3(0.0f, 1.0f, 0.0f);

        float minDot = 1.0f;
        for (const glm::vec3 &n : normals)
        {
            minDot = std::min(minDot, glm::dot(outNormalConeAxis, n));
        }
        // Cone half-angle alpha satisfies cos(alpha) = minDot; sin(alpha) = sqrt(1 - minDot^2).
        // If normals span > 90 deg (minDot <= 0), clamp sinAngle = 1.0f (never horizon-cull).
        if (minDot <= 0.0f)
        {
            outNormalConeSinAngle = 1.0f;
        }
        else
        {
            outNormalConeSinAngle = std::sqrt(std::max(0.0f, 1.0f - minDot * minDot));
        }

        outLodErrors[0] = 0.0f;
        for (uint32_t lod = 1; lod < kMaxTerrainLods; ++lod)
        {
            const uint32_t stride = 1u << lod;
            float maxErr = 0.0f;
            for (uint32_t z = startZ; z <= endZ; ++z)
            {
                const uint32_t lz = z - startZ;
                const uint32_t z0 = startZ + std::min((lz / stride) * stride, cz - 1u);
                const uint32_t z1 = startZ + std::min(((lz / stride) + 1u) * stride, cz - 1u);
                const float tz = (z1 > z0) ? static_cast<float>(z - z0) / static_cast<float>(z1 - z0) : 0.0f;

                for (uint32_t x = startX; x <= endX; ++x)
                {
                    const uint32_t lx = x - startX;
                    const uint32_t x0 = startX + std::min((lx / stride) * stride, cx - 1u);
                    const uint32_t x1 = startX + std::min(((lx / stride) + 1u) * stride, cx - 1u);
                    const float tx = (x1 > x0) ? static_cast<float>(x - x0) / static_cast<float>(x1 - x0) : 0.0f;

                    const float h00 = GetHeight(x0, z0);
                    const float h10 = GetHeight(x1, z0);
                    const float h01 = GetHeight(x0, z1);
                    const float h11 = GetHeight(x1, z1);
                    const float interp = glm::mix(glm::mix(h00, h10, tx), glm::mix(h01, h11, tx), tz);
                    const float actual = GetHeight(x, z);
                    maxErr = std::max(maxErr, std::abs(actual - interp) * maxHeight);
                }
            }
            outLodErrors[lod] = maxErr;
        }
    }

    bool TerrainData::LoadFromTexture(AssetHandle textureHandle)
    {
        heightmapTextureHandle = textureHandle;
        if (textureHandle == AssetHandle(0))
            return false;

        Ref<Texture> tex = AssetManager::GetInstance()->GetAssetImmediate<Texture>(textureHandle);
        if (!tex)
            return false;

        const auto &filepath = tex->GetFilepath();
        if (filepath.empty() || !std::filesystem::exists(filepath))
            return false;

        return LoadHeightmap(filepath.generic_string());
    }

    bool TerrainData::Serialize(const std::filesystem::path &filepath)
    {
        BinarySerializer::SerializeTerrain(this, filepath);
        SetReadyFlag(true);
        SetDirtyFlag(false);
        return true;
    }

    Ref<TerrainData> TerrainData::Deserialize(const std::filesystem::path &filepath)
    {
        Ref<TerrainData> data = BinarySerializer::DeserializeTerrain(filepath);
        if (data)
        {
            data->SetReadyFlag(true);
            data->SetDirtyFlag(false);
        }
        return data;
    }
}
