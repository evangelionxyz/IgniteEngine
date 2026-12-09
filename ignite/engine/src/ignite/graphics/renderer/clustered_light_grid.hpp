// Copyright (c) 2026 Evangelion Manuhutu
#pragma once
#ifndef IGN_CLUSTERED_LIGHT_GRID_HPP
#define IGN_CLUSTERED_LIGHT_GRID_HPP

#include "ignite/core/base.hpp"

#include <glm/glm.hpp>
#include <cstdint>
#include <vector>

namespace ignite
{
    struct ClusterAABB
    {
        glm::vec4 minBounds = glm::vec4(0.0f);
        glm::vec4 maxBounds = glm::vec4(0.0f);
    };

    struct ClusteredPointLight
    {
        glm::vec4 positionRange = glm::vec4(0.0f);  // xyz = worldPos, w = range
        glm::vec4 colorIntensity = glm::vec4(1.0f); // rgb = color, w = intensity
    };

    struct ClusteredSpotLight
    {
        glm::vec4 positionRange = glm::vec4(0.0f);  // xyz = worldPos, w = range
        glm::vec4 directionOuter = glm::vec4(0.0f); // xyz = worldDir, w = cosOuter
        glm::vec4 colorIntensity = glm::vec4(1.0f);
    };

    struct ClusterLightSlice
    {
        uint32_t offset = 0;
        uint32_t pointCount = 0;
        uint32_t spotCount = 0;
        uint32_t pad = 0;
    };

    // 16x9x24 = 3,456 3D Froxel Clustered Lighting Grid (supports 256 point + 128 spot lights)
    class IGN_API ClusteredLightGrid
    {
    public:
        static constexpr uint32_t kGridX = 16;
        static constexpr uint32_t kGridY = 9;
        static constexpr uint32_t kGridZ = 24;
        static constexpr uint32_t kTotalClusters = kGridX * kGridY * kGridZ;
        static constexpr uint32_t kMaxClusteredPointLights = 256;
        static constexpr uint32_t kMaxClusteredSpotLights = 128;
        static constexpr uint32_t kMaxLightsPerCluster = 64;

        void BuildClusterBounds(const glm::mat4 &inverseProjection, uint32_t screenWidth, uint32_t screenHeight, float nearZ, float farZ);
        void CullLights(const glm::mat4 &viewMatrix,
            const std::vector<ClusteredPointLight> &pointLights,
            const std::vector<ClusteredSpotLight> &spotLights);

        uint32_t ComputeClusterIndex(const glm::vec2 &uv, float linearViewDepth, float nearZ, float farZ) const;

        const std::vector<ClusterAABB> &GetClusterAABBs() const { return m_ClusterAABBs; }
        const std::vector<ClusterLightSlice> &GetClusterSlices() const { return m_Slices; }
        const std::vector<uint32_t> &GetLightIndexList() const { return m_LightIndexList; }

    private:
        std::vector<ClusterAABB> m_ClusterAABBs;
        std::vector<ClusterLightSlice> m_Slices;
        std::vector<uint32_t> m_LightIndexList;
    };
}

#endif
