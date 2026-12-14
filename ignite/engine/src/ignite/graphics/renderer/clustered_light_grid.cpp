// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"
#include "clustered_light_grid.hpp"

#include <algorithm>
#include <cmath>

namespace ignite
{
    static glm::vec3 ScreenToViewPos(const glm::mat4 &invProj, const glm::vec2 &screenPos, const glm::vec2 &screenSize, float ndcZ)
    {
        const glm::vec2 uv = screenPos / glm::max(screenSize, glm::vec2(1.0f));
        const glm::vec4 clip(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f, ndcZ, 1.0f);
        const glm::vec4 view = invProj * clip;
        const float w = std::abs(view.w) > 1e-6f ? view.w : 1e-6f;
        return glm::vec3(view) / w;
    }

    static glm::vec3 LineIntersectZ(const glm::vec3 &a, const glm::vec3 &b, float zDist)
    {
        const glm::vec3 ab = b - a;
        const float denom = std::abs(ab.z) > 1e-6f ? ab.z : 1e-6f;
        return a + ((zDist - a.z) / denom) * ab;
    }

    static float SqDistPointAABB(const glm::vec3 &p, const glm::vec3 &bMin, const glm::vec3 &bMax)
    {
        const glm::vec3 clamped = glm::clamp(p, bMin, bMax);
        const glm::vec3 d = p - clamped;
        return glm::dot(d, d);
    }

    void ClusteredLightGrid::BuildClusterBounds(const glm::mat4 &inverseProjection, uint32_t screenWidth, uint32_t screenHeight, float nearZ, float farZ)
    {
        m_ClusterAABBs.resize(kTotalClusters);

        const glm::vec2 screenSize(static_cast<float>(std::max(1u, screenWidth)), static_cast<float>(std::max(1u, screenHeight)));
        const glm::vec2 tileSize = screenSize / glm::vec2(static_cast<float>(kGridX), static_cast<float>(kGridY));
        const float safeNear = std::max(nearZ, 0.001f);
        const float safeFar = std::max(farZ, safeNear + 0.1f);
        const float zRatio = safeFar / safeNear;

        for (uint32_t z = 0; z < kGridZ; ++z)
        {
            const float sliceNear = -safeNear * std::pow(zRatio, static_cast<float>(z) / static_cast<float>(kGridZ));
            const float sliceFar  = -safeNear * std::pow(zRatio, static_cast<float>(z + 1) / static_cast<float>(kGridZ));

            for (uint32_t y = 0; y < kGridY; ++y)
            {
                for (uint32_t x = 0; x < kGridX; ++x)
                {
                    const glm::vec2 minScr(static_cast<float>(x) * tileSize.x, static_cast<float>(y) * tileSize.y);
                    const glm::vec2 maxScr(static_cast<float>(x + 1) * tileSize.x, static_cast<float>(y + 1) * tileSize.y);

                    const glm::vec3 minVS = ScreenToViewPos(inverseProjection, minScr, screenSize, 1.0f);
                    const glm::vec3 maxVS = ScreenToViewPos(inverseProjection, maxScr, screenSize, 1.0f);

                    const glm::vec3 eye(0.0f);
                    const glm::vec3 p0 = LineIntersectZ(eye, minVS, sliceNear);
                    const glm::vec3 p1 = LineIntersectZ(eye, minVS, sliceFar);
                    const glm::vec3 p2 = LineIntersectZ(eye, maxVS, sliceNear);
                    const glm::vec3 p3 = LineIntersectZ(eye, maxVS, sliceFar);

                    const glm::vec3 bMin = glm::min(glm::min(p0, p1), glm::min(p2, p3));
                    const glm::vec3 bMax = glm::max(glm::max(p0, p1), glm::max(p2, p3));

                    const uint32_t idx = x + y * kGridX + z * (kGridX * kGridY);
                    m_ClusterAABBs[idx].minBounds = glm::vec4(bMin, 0.0f);
                    m_ClusterAABBs[idx].maxBounds = glm::vec4(bMax, 0.0f);
                }
            }
        }
    }

    void ClusteredLightGrid::CullLights(
        const glm::mat4 &viewMatrix,
        const std::vector<ClusteredPointLight> &pointLights,
        const std::vector<ClusteredSpotLight> &spotLights)
    {
        if (m_ClusterAABBs.size() != kTotalClusters)
            return;

        m_Slices.assign(kTotalClusters, ClusterLightSlice{});
        m_LightIndexList.clear();

        const size_t numPoints = std::min<size_t>(pointLights.size(), kMaxClusteredPointLights);
        const size_t numSpots  = std::min<size_t>(spotLights.size(), kMaxClusteredSpotLights);

        std::vector<glm::vec4> pointVS(numPoints);
        for (size_t i = 0; i < numPoints; ++i)
        {
            const glm::vec3 p = glm::vec3(viewMatrix * glm::vec4(glm::vec3(pointLights[i].positionRange), 1.0f));
            pointVS[i] = glm::vec4(p, pointLights[i].positionRange.w);
        }

        std::vector<glm::vec4> spotVS(numSpots);
        for (size_t i = 0; i < numSpots; ++i)
        {
            const glm::vec3 p = glm::vec3(viewMatrix * glm::vec4(glm::vec3(spotLights[i].positionRange), 1.0f));
            spotVS[i] = glm::vec4(p, spotLights[i].positionRange.w);
        }

        for (uint32_t c = 0; c < kTotalClusters; ++c)
        {
            const glm::vec3 bMin = glm::vec3(m_ClusterAABBs[c].minBounds);
            const glm::vec3 bMax = glm::vec3(m_ClusterAABBs[c].maxBounds);

            ClusterLightSlice slice;
            slice.offset = static_cast<uint32_t>(m_LightIndexList.size());

            for (size_t i = 0; i < numPoints && slice.pointCount < kMaxLightsPerCluster; ++i)
            {
                const float r = pointVS[i].w;
                if (SqDistPointAABB(glm::vec3(pointVS[i]), bMin, bMax) <= r * r)
                {
                    m_LightIndexList.push_back(static_cast<uint32_t>(i));
                    ++slice.pointCount;
                }
            }

            for (size_t j = 0; j < numSpots && slice.spotCount < kMaxLightsPerCluster; ++j)
            {
                const float r = spotVS[j].w;
                if (SqDistPointAABB(glm::vec3(spotVS[j]), bMin, bMax) <= r * r)
                {
                    m_LightIndexList.push_back(static_cast<uint32_t>(j));
                    ++slice.spotCount;
                }
            }

            m_Slices[c] = slice;
        }
    }

    uint32_t ClusteredLightGrid::ComputeClusterIndex(const glm::vec2 &uv, float linearViewDepth, float nearZ, float farZ) const
    {
        const uint32_t cx = std::min(kGridX - 1, static_cast<uint32_t>(std::max(0.0f, uv.x * static_cast<float>(kGridX))));
        const uint32_t cy = std::min(kGridY - 1, static_cast<uint32_t>(std::max(0.0f, uv.y * static_cast<float>(kGridY))));
        const float safeNear = std::max(nearZ, 0.001f);
        const float safeFar = std::max(farZ, safeNear + 0.1f);
        const float d = std::clamp(linearViewDepth, safeNear, safeFar);
        const float sliceNorm = std::log(d / safeNear) / std::log(safeFar / safeNear);
        const uint32_t cz = std::min(kGridZ - 1, static_cast<uint32_t>(std::max(0.0f, sliceNorm * static_cast<float>(kGridZ))));
        return cx + cy * kGridX + cz * (kGridX * kGridY);
    }
}
