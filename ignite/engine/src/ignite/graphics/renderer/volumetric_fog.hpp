// Copyright (c) 2026 Evangelion Manuhutu
#pragma once
#ifndef IGN_VOLUMETRIC_FOG_HPP
#define IGN_VOLUMETRIC_FOG_HPP

#include "ignite/core/base.hpp"
#include "ignite/scene/component.hpp"

#include <glm/glm.hpp>
#include <cstdint>

namespace ignite
{
    struct VolumetricFog_GPUData
    {
        glm::mat4 invViewProj = glm::mat4(1.0f);
        glm::mat4 prevViewProj = glm::mat4(1.0f);
        glm::vec4 cameraPosMaxDist = glm::vec4(0.0f, 0.0f, 0.0f, 120.0f);
        glm::vec4 sunDirIntensity = glm::vec4(0.0f, -1.0f, 0.0f, 1.0f);
        glm::vec4 sunColorShafts = glm::vec4(1.0f, 0.96f, 0.90f, 1.0f);
        glm::vec4 fogAlbedoDensity = glm::vec4(0.85f, 0.90f, 1.0f, 0.02f);
        glm::vec4 mediaParams = glm::vec4(0.75f, 0.15f, 0.55f, 0.15f); // x=scattering, y=absorption, z=anisotropy, w=heightFalloff
        glm::vec4 gridAndTemporal = glm::vec4(160.0f, 90.0f, 64.0f, 0.85f); // xyz=dims, w=temporalBlend
        glm::vec4 depthParams = glm::vec4(0.1f, 120.0f, 0.0f, 0.0f); // x=nearZ, y=maxDist, z=heightOffset, w=frameIndex
    };

    class IGN_API VolumetricFogSystem
    {
    public:
        static constexpr uint32_t kFroxelWidth = 160;
        static constexpr uint32_t kFroxelHeight = 90;
        static constexpr uint32_t kFroxelDepth = 64;

        // Henyey-Greenstein phase function (analytical check / CPU reference)
        static float HenyeyGreenstein(float cosTheta, float g);

        // Exponential depth slice mapping [0, kFroxelDepth] -> world distance [nearZ, maxDist]
        static float SliceToLinearDepth(uint32_t slice, float nearZ, float maxDist);
        static float LinearDepthToSliceUV(float linearDepth, float nearZ, float maxDist);

        // Pack WorldEnvironment::VolumetricFogSettings into GPU uniform payload
        static VolumetricFog_GPUData BuildGPUData(
            const WorldEnvironment::VolumetricFogSettings &settings,
            const glm::mat4 &invViewProj,
            const glm::mat4 &prevViewProj,
            const glm::vec3 &cameraPos,
            const glm::vec3 &sunDir,
            const glm::vec3 &sunColor,
            float sunIntensity,
            float nearZ,
            uint32_t frameIndex);
    };
}

#endif
