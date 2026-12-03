// Copyright (c) 2026 Evangelion Manuhutu
#pragma once
#ifndef IGN_TERRAIN_CULLING_HPP
#define IGN_TERRAIN_CULLING_HPP

#include "ignite/core/base.hpp"
#include "ignite/math/aabb.hpp"
#include "ignite/math/frustum.hpp"
#include "ignite/terrain/terrain.hpp"

#include <glm/glm.hpp>
#include <vector>

namespace ignite
{
    struct TerrainCullingStats
    {
        uint32_t totalChunks = 0;
        uint32_t frustumCulled = 0;
        uint32_t distanceCulled = 0;
        uint32_t horizonCulled = 0;
        uint32_t hizCulled = 0;
        uint32_t visibleChunks = 0;
    };

    enum class TerrainCullResult : uint8_t
    {
        Visible = 0,
        DistanceCulled,
        FrustumCulled,
        HorizonCulled,
        HiZCulled
    };

    struct TerrainHiZDepthBufferCPU
    {
        uint32_t width = 0;
        uint32_t height = 0;
        std::vector<float> maxDepth; // standard Z [0, 1]

        float SampleMaxRect(float minU, float minV, float maxU, float maxV) const;
    };

    class IGN_API TerrainCulling
    {
    public:
        static bool IsHorizonVisible(
            const AABB &worldBounds,
            const glm::vec3 &worldNormalConeAxis,
            float normalConeSinAngle,
            const glm::vec3 &cameraPos);

        static bool IsHiZVisibleCPU(
            const AABB &worldBounds,
            const glm::mat4 &prevViewProj,
            const TerrainHiZDepthBufferCPU &hiz,
            float bias = 0.0005f);

        static TerrainCullResult TestChunkVisibility(
            const TerrainChunk &chunk,
            const glm::mat4 &worldTransform,
            const Frustum &frustum,
            const glm::vec3 &cameraPos,
            float maxVisibleDistance,
            bool enableFrustum,
            bool enableHorizon,
            bool enableHiZ,
            const glm::mat4 *prevViewProj = nullptr,
            const TerrainHiZDepthBufferCPU *hiz = nullptr);
    };
}

#endif
