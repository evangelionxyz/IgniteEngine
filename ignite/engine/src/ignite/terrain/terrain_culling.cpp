// Copyright (c) 2026 Evangelion Manuhutu
#include "ignite_pch.hpp"
#include "terrain_culling.hpp"

#include <algorithm>
#include <cmath>

namespace ignite
{
    float TerrainHiZDepthBufferCPU::SampleMaxRect(float minU, float minV, float maxU, float maxV) const
    {
        if (width == 0 || height == 0 || maxDepth.empty())
            return 1.0f;

        const uint32_t x0 = std::min(static_cast<uint32_t>(std::clamp(minU, 0.0f, 1.0f) * static_cast<float>(width - 1u)), width - 1u);
        const uint32_t x1 = std::min(static_cast<uint32_t>(std::clamp(maxU, 0.0f, 1.0f) * static_cast<float>(width - 1u)), width - 1u);
        const uint32_t y0 = std::min(static_cast<uint32_t>(std::clamp(minV, 0.0f, 1.0f) * static_cast<float>(height - 1u)), height - 1u);
        const uint32_t y1 = std::min(static_cast<uint32_t>(std::clamp(maxV, 0.0f, 1.0f) * static_cast<float>(height - 1u)), height - 1u);

        float maxZ = 0.0f;
        for (uint32_t y = y0; y <= y1; ++y)
        {
            for (uint32_t x = x0; x <= x1; ++x)
            {
                maxZ = std::max(maxZ, maxDepth[static_cast<size_t>(y) * width + x]);
            }
        }
        return maxZ;
    }

    bool TerrainCulling::IsHorizonVisible(
        const AABB &worldBounds,
        const glm::vec3 &worldNormalConeAxis,
        float normalConeSinAngle,
        const glm::vec3 &cameraPos)
    {
        if (normalConeSinAngle >= 0.999f)
            return true;

        // Keep visible whenever camera is inside or within 1m of chunk AABB
        if (cameraPos.x >= worldBounds.min.x - 1.0f && cameraPos.x <= worldBounds.max.x + 1.0f &&
            cameraPos.y >= worldBounds.min.y - 1.0f && cameraPos.y <= worldBounds.max.y + 1.0f &&
            cameraPos.z >= worldBounds.min.z - 1.0f && cameraPos.z <= worldBounds.max.z + 1.0f)
        {
            return true;
        }

        const glm::vec3 center = worldBounds.GetCenter();
        const glm::vec3 toCam = glm::normalize(cameraPos - center);
        return glm::dot(toCam, glm::normalize(worldNormalConeAxis)) >= -normalConeSinAngle;
    }

    bool TerrainCulling::IsHiZVisibleCPU(
        const AABB &worldBounds,
        const glm::mat4 &prevViewProj,
        const TerrainHiZDepthBufferCPU &hiz,
        float bias)
    {
        if (hiz.width == 0 || hiz.height == 0 || hiz.maxDepth.empty())
            return true;

        glm::vec2 minNDC(1.0f);
        glm::vec2 maxNDC(-1.0f);
        float minDepth = 1.0f;

        for (int c = 0; c < 8; ++c)
        {
            const glm::vec3 corner(
                (c & 1) ? worldBounds.max.x : worldBounds.min.x,
                (c & 2) ? worldBounds.max.y : worldBounds.min.y,
                (c & 4) ? worldBounds.max.z : worldBounds.min.z);
            const glm::vec4 clip = prevViewProj * glm::vec4(corner, 1.0f);
            if (clip.w <= 1e-4f)
                return true; // Straddles near plane -> conservatively visible
            const glm::vec3 ndc = glm::vec3(clip) / clip.w;
            minNDC = glm::min(minNDC, glm::vec2(ndc.x, ndc.y));
            maxNDC = glm::max(maxNDC, glm::vec2(ndc.x, ndc.y));
            minDepth = std::min(minDepth, ndc.z);
        }

        const float minU = std::clamp(minNDC.x * 0.5f + 0.5f, 0.0f, 1.0f);
        const float maxU = std::clamp(maxNDC.x * 0.5f + 0.5f, 0.0f, 1.0f);
        const float minV = std::clamp(0.5f - maxNDC.y * 0.5f, 0.0f, 1.0f);
        const float maxV = std::clamp(0.5f - minNDC.y * 0.5f, 0.0f, 1.0f);

        const float maxOccluderZ = hiz.SampleMaxRect(minU, minV, maxU, maxV);
        return minDepth <= (maxOccluderZ + bias);
    }

    TerrainCullResult TerrainCulling::TestChunkVisibility(
        const TerrainChunk &chunk,
        const glm::mat4 &worldTransform,
        const Frustum &frustum,
        const glm::vec3 &cameraPos,
        float maxVisibleDistance,
        bool enableFrustum,
        bool enableHorizon,
        bool enableHiZ,
        const glm::mat4 *prevViewProj,
        const TerrainHiZDepthBufferCPU *hiz)
    {
        const AABB worldBounds = chunk.bounds.Transform(worldTransform);

        if (maxVisibleDistance > 0.0f)
        {
            const glm::vec3 closest = glm::clamp(cameraPos, worldBounds.min, worldBounds.max);
            if (glm::length(cameraPos - closest) > maxVisibleDistance)
                return TerrainCullResult::DistanceCulled;
        }

        if (enableFrustum && !frustum.IsAABBVisible(worldBounds))
            return TerrainCullResult::FrustumCulled;

        if (enableHorizon)
        {
            const glm::mat3 normalMat = glm::transpose(glm::inverse(glm::mat3(worldTransform)));
            const glm::vec3 worldAxis = glm::normalize(normalMat * chunk.normalConeAxis);
            if (!IsHorizonVisible(worldBounds, worldAxis, chunk.normalConeSinAngle, cameraPos))
                return TerrainCullResult::HorizonCulled;
        }

        if (enableHiZ && prevViewProj && hiz)
        {
            if (!IsHiZVisibleCPU(worldBounds, *prevViewProj, *hiz))
                return TerrainCullResult::HiZCulled;
        }

        return TerrainCullResult::Visible;
    }
}
