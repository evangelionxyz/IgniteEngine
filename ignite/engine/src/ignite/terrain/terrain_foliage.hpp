// Copyright (c) 2026 Evangelion Manuhutu
#pragma once
#ifndef IGN_TERRAIN_FOLIAGE_HPP
#define IGN_TERRAIN_FOLIAGE_HPP

#include "ignite/core/base.hpp"
#include "ignite/terrain/terrain.hpp"
#include "ignite/terrain/terrain_material.hpp"

#include <glm/glm.hpp>
#include <vector>

namespace ignite
{
    struct alignas(16) FoliageInstanceGPU
    {
        glm::vec4 posAndScale = glm::vec4(0.0f);       // xyz = local/world pos, w = uniform scale
        glm::vec4 rotYawTiltFade = glm::vec4(0.0f);    // x = yaw, y = pitch, z = fade [0..1], w = typeIdx (as float)
        glm::vec4 terrainUVAndTint = glm::vec4(0.0f);  // xy = terrainUV, z = normalAlignY, w = windPhase
    };

    struct alignas(16) FoliageTypeGPU
    {
        glm::vec4 windParams = glm::vec4(0.35f, 1.6f, 0.05f, 0.45f); // strength, speed, gustScale, terrainColorBlend
        glm::vec4 subsurfaceTint = glm::vec4(0.45f, 0.72f, 0.18f, 1.0f);
        glm::vec4 scatterParams = glm::vec4(4.0f, 0.8f, 1.3f, 150.0f); // density, minScale, maxScale, maxDrawDist
        glm::vec4 filterParams = glm::vec4(0.0f, 35.0f, 0.0f, 1.0f);   // minSlopeDeg, maxSlopeDeg, minH, maxH
        glm::uvec4 maskAndFlags = glm::uvec4(1u, 0u, 0u, 0u);          // allowedSplatMask, mode, castShadow, pad
    };

    class IGN_API TerrainFoliageSystem
    {
    public:
        static void PackFoliageTypeGPU(const FoliageType &src, FoliageTypeGPU &dst);

        static void GenerateChunkFoliageCPU(
            const TerrainData &data,
            const TerrainChunk &chunk,
            const FoliageType &type,
            uint32_t typeIndex,
            float autoRuleBlend,
            std::vector<FoliageInstanceGPU> &outInstances,
            uint32_t maxInstances = 65536u);

        static void CollectSparseFoliageInBounds(
            const TerrainData &data,
            const AABB &localBounds,
            uint32_t typeIndex,
            std::vector<FoliageInstanceGPU> &outInstances);

        static bool TryAddSparseInstance(
            TerrainData &data,
            glm::vec2 localXZ,
            uint32_t typeIndex,
            float minSpacing,
            float minScale,
            float maxScale);
    };
}

#endif
