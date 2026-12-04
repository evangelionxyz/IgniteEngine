// Copyright (c) 2026 Evangelion Manuhutu
#include "ignite_pch.hpp"
#include "terrain_foliage.hpp"

#include <algorithm>
#include <cmath>

namespace ignite
{
    namespace
    {
        uint32_t HashU32(uint32_t x)
        {
            x ^= x >> 16;
            x *= 0x7feb352du;
            x ^= x >> 15;
            x *= 0x846ca68bu;
            x ^= x >> 16;
            return x;
        }

        float HashFloat01(uint32_t seed)
        {
            return static_cast<float>(HashU32(seed) & 0x00FFFFFFu) / static_cast<float>(0x01000000u);
        }

        float ClusterNoise2D(float x, float z)
        {
            const float ix = std::floor(x);
            const float iz = std::floor(z);
            const float fx = x - ix;
            const float fz = z - iz;
            const float ux = fx * fx * (3.0f - 2.0f * fx);
            const float uz = fz * fz * (3.0f - 2.0f * fz);

            auto h = [](float px, float pz) -> float
            {
                const float d = px * 127.1f + pz * 311.7f;
                const float s = std::sin(d) * 43758.5453123f;
                return s - std::floor(s);
            };
            return glm::mix(glm::mix(h(ix, iz), h(ix + 1.0f, iz), ux),
                            glm::mix(h(ix, iz + 1.0f), h(ix + 1.0f, iz + 1.0f), ux), uz);
        }
    }

    void TerrainFoliageSystem::PackFoliageTypeGPU(const FoliageType &src, FoliageTypeGPU &dst)
    {
        dst.windParams = glm::vec4(src.windStrength, src.windSpeed, src.windGustScale, src.terrainColorBlend);
        dst.subsurfaceTint = src.subsurfaceTint;
        dst.scatterParams = glm::vec4(src.densityPerSqMeter, src.minScale, src.maxScale, src.maxDrawDistance);
        dst.filterParams = glm::vec4(src.minSlopeDeg, src.maxSlopeDeg, src.minHeightNorm, src.maxHeightNorm);
        dst.maskAndFlags = glm::uvec4(
            src.allowedSplatMask,
            static_cast<uint32_t>(src.scatterMode),
            src.castShadows ? 1u : 0u,
            0u);
    }

    void TerrainFoliageSystem::GenerateChunkFoliageCPU(
        const TerrainData &data,
        const TerrainChunk &chunk,
        const FoliageType &type,
        uint32_t typeIndex,
        float autoRuleBlend,
        std::vector<FoliageInstanceGPU> &outInstances,
        uint32_t maxInstances)
    {
        if (type.scatterMode != FoliageScatterMode::ProceduralDense || data.resolution < 2 || data.worldSize <= 0.0f)
            return;
        if (type.densityPerSqMeter <= 0.0f)
            return;

        const float halfSize = data.worldSize * 0.5f;
        const float cellSize = data.worldSize / static_cast<float>(data.resolution - 1u);
        const float minX = static_cast<float>(chunk.startX) * cellSize - halfSize;
        const float maxX = static_cast<float>(chunk.endX) * cellSize - halfSize;
        const float minZ = static_cast<float>(chunk.startZ) * cellSize - halfSize;
        const float maxZ = static_cast<float>(chunk.endZ) * cellSize - halfSize;

        const float chunkW = std::max(0.01f, maxX - minX);
        const float chunkD = std::max(0.01f, maxZ - minZ);
        const float spacing = 1.0f / std::sqrt(std::max(0.01f, type.densityPerSqMeter));
        const uint32_t nx = std::max(1u, static_cast<uint32_t>(std::floor(chunkW / spacing)));
        const uint32_t nz = std::max(1u, static_cast<uint32_t>(std::floor(chunkD / spacing)));

        const uint32_t splatRes = data.splatResolution > 0 ? data.splatResolution : data.resolution;

        for (uint32_t gz = 0; gz < nz; ++gz)
        {
            for (uint32_t gx = 0; gx < nx; ++gx)
            {
                if (outInstances.size() >= maxInstances)
                    return;

                const uint32_t seed = HashU32((chunk.gridX * 73856093u) ^ (chunk.gridZ * 19349663u) ^
                                              (gx * 83492791u) ^ (gz * 2971215073u) ^ (typeIndex * 2654435761u));
                const float jx = HashFloat01(seed + 1u);
                const float jz = HashFloat01(seed + 2u);

                const float lx = minX + (static_cast<float>(gx) + jx) * (chunkW / static_cast<float>(nx));
                const float lz = minZ + (static_cast<float>(gz) + jz) * (chunkD / static_cast<float>(nz));

                const float u = std::clamp((lx + halfSize) / data.worldSize, 0.0f, 1.0f);
                const float v = std::clamp((lz + halfSize) / data.worldSize, 0.0f, 1.0f);

                // Check painted foliage mask density
                if (splatRes >= 2 && !data.foliageMask.empty())
                {
                    const uint32_t fx = std::min(static_cast<uint32_t>(u * static_cast<float>(splatRes - 1u) + 0.5f), splatRes - 1u);
                    const uint32_t fz = std::min(static_cast<uint32_t>(v * static_cast<float>(splatRes - 1u) + 0.5f), splatRes - 1u);
                    const float maskProb = static_cast<float>(data.GetFoliageMask(fx, fz)) / 255.0f;
                    if (HashFloat01(seed + 3u) > maskProb)
                        continue;
                }

                // Height & slope filter
                const float ly = data.SampleHeight(lx, lz);
                const float hNorm = (data.maxHeight > 1e-5f) ? std::clamp(ly / data.maxHeight, 0.0f, 1.0f) : 0.0f;
                if (hNorm < type.minHeightNorm || hNorm > type.maxHeightNorm)
                    continue;

                const glm::vec3 normal = data.SampleNormal(lx, lz);
                const float slopeDeg = glm::degrees(std::acos(std::clamp(normal.y, 0.0f, 1.0f)));
                if (slopeDeg < type.minSlopeDeg || slopeDeg > type.maxSlopeDeg)
                    continue;

                // Splat layer weight filter
                if (type.allowedSplatMask != 0u)
                {
                    float weights[kMaxTerrainLayers] = {};
                    TerrainMaterialUtils::EvaluateLayerWeightsCPU(data, lx, lz, autoRuleBlend, weights);
                    float allowedWeight = 0.0f;
                    for (uint32_t l = 0; l < kMaxTerrainLayers; ++l)
                    {
                        if ((type.allowedSplatMask & (1u << l)) != 0u)
                            allowedWeight += weights[l];
                    }
                    if (allowedWeight < type.minSplatWeight)
                        continue;
                }

                // Cluster noise filter for natural flower/fern patches
                if (type.clusterThreshold > 0.0f)
                {
                    const float cNoise = ClusterNoise2D(lx * type.clusterNoiseScale, lz * type.clusterNoiseScale);
                    if (cNoise < type.clusterThreshold)
                        continue;
                }

                const float scale = glm::mix(type.minScale, type.maxScale, HashFloat01(seed + 4u));
                const float yaw = type.randomYaw ? (HashFloat01(seed + 5u) * glm::two_pi<float>()) : 0.0f;
                const float pitch = glm::radians((HashFloat01(seed + 6u) * 2.0f - 1.0f) * type.randomPitchDeg);

                FoliageInstanceGPU inst;
                inst.posAndScale = glm::vec4(lx, ly, lz, scale);
                inst.rotYawTiltFade = glm::vec4(yaw, pitch, 1.0f, static_cast<float>(typeIndex));
                inst.terrainUVAndTint = glm::vec4(u, v, normal.y, HashFloat01(seed + 7u) * glm::two_pi<float>());
                outInstances.push_back(inst);
            }
        }
    }

    void TerrainFoliageSystem::CollectSparseFoliageInBounds(
        const TerrainData &data,
        const AABB &localBounds,
        uint32_t typeIndex,
        std::vector<FoliageInstanceGPU> &outInstances)
    {
        const float halfSize = data.worldSize * 0.5f;
        for (const auto &sp : data.sparseFoliage)
        {
            if (sp.typeIndex != typeIndex)
                continue;
            if (sp.localPos.x < localBounds.min.x || sp.localPos.x > localBounds.max.x ||
                sp.localPos.z < localBounds.min.z || sp.localPos.z > localBounds.max.z)
                continue;

            const float u = data.worldSize > 0.0f ? std::clamp((sp.localPos.x + halfSize) / data.worldSize, 0.0f, 1.0f) : 0.0f;
            const float v = data.worldSize > 0.0f ? std::clamp((sp.localPos.z + halfSize) / data.worldSize, 0.0f, 1.0f) : 0.0f;

            FoliageInstanceGPU inst;
            inst.posAndScale = glm::vec4(sp.localPos, sp.scale);
            inst.rotYawTiltFade = glm::vec4(sp.yaw, 0.0f, 1.0f, static_cast<float>(typeIndex));
            inst.terrainUVAndTint = glm::vec4(u, v, 1.0f, 0.0f);
            outInstances.push_back(inst);
        }
    }

    bool TerrainFoliageSystem::TryAddSparseInstance(
        TerrainData &data,
        glm::vec2 localXZ,
        uint32_t typeIndex,
        float minSpacing,
        float minScale,
        float maxScale)
    {
        const float minSp2 = minSpacing * minSpacing;
        for (const auto &inst : data.sparseFoliage)
        {
            if (inst.typeIndex != typeIndex)
                continue;
            const float dx = inst.localPos.x - localXZ.x;
            const float dz = inst.localPos.z - localXZ.y;
            if (dx * dx + dz * dz < minSp2)
                return false;
        }

        FoliageSparseInstance sp;
        sp.localPos = glm::vec3(localXZ.x, data.SampleHeight(localXZ.x, localXZ.y), localXZ.y);
        sp.typeIndex = typeIndex;
        sp.seed = static_cast<uint32_t>(data.sparseFoliage.size() * 2654435761u + 17u);
        sp.yaw = HashFloat01(sp.seed + 1u) * glm::two_pi<float>();
        sp.scale = glm::mix(minScale, maxScale, HashFloat01(sp.seed + 2u));
        data.sparseFoliage.push_back(sp);
        data.dirty = true;
        return true;
    }
}
