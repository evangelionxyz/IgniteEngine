// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"
#include "volumetric_fog.hpp"

#include <algorithm>
#include <cmath>

namespace ignite
{
    float VolumetricFogSystem::HenyeyGreenstein(float cosTheta, float g)
    {
        const float gc = std::clamp(g, -0.95f, 0.95f);
        const float g2 = gc * gc;
        const float denom = std::max(1e-4f, 1.0f + g2 - 2.0f * gc * cosTheta);
        return (1.0f - g2) / (4.0f * 3.14159265f * std::pow(denom, 1.5f));
    }

    float VolumetricFogSystem::SliceToLinearDepth(uint32_t slice, float nearZ, float maxDist)
    {
        const float safeNear = std::max(nearZ, 0.05f);
        const float safeFar = std::max(maxDist, safeNear + 1.0f);
        const float t = static_cast<float>(std::min(slice, kFroxelDepth)) / static_cast<float>(kFroxelDepth);
        return safeNear * std::pow(safeFar / safeNear, t);
    }

    float VolumetricFogSystem::LinearDepthToSliceUV(float linearDepth, float nearZ, float maxDist)
    {
        const float safeNear = std::max(nearZ, 0.05f);
        const float safeFar = std::max(maxDist, safeNear + 1.0f);
        const float d = std::clamp(linearDepth, safeNear, safeFar);
        return std::log(d / safeNear) / std::log(safeFar / safeNear);
    }

    VolumetricFog_GPUData VolumetricFogSystem::BuildGPUData(
        const WorldEnvironment::VolumetricFogSettings &settings,
        const glm::mat4 &invViewProj,
        const glm::mat4 &prevViewProj,
        const glm::vec3 &cameraPos,
        const glm::vec3 &sunDir,
        const glm::vec3 &sunColor,
        float sunIntensity,
        float nearZ,
        uint32_t frameIndex)
    {
        VolumetricFog_GPUData gpu;
        gpu.invViewProj = invViewProj;
        gpu.prevViewProj = prevViewProj;
        gpu.cameraPosMaxDist = glm::vec4(cameraPos, std::max(10.0f, settings.maxDistance));
        const glm::vec3 normSun = glm::length(sunDir) > 1e-4f ? glm::normalize(sunDir) : glm::vec3(0.0f, -1.0f, 0.0f);
        gpu.sunDirIntensity = glm::vec4(normSun, std::max(0.0f, sunIntensity));
        gpu.sunColorShafts = glm::vec4(sunColor, std::max(0.0f, settings.lightShaftIntensity));
        gpu.fogAlbedoDensity = glm::vec4(settings.albedo, std::max(0.0f, settings.density));
        gpu.mediaParams = glm::vec4(
            std::max(0.0f, settings.scattering),
            std::max(0.0f, settings.absorption),
            std::clamp(settings.anisotropy, -0.9f, 0.9f),
            std::max(0.0f, settings.heightFalloff));
        gpu.gridAndTemporal = glm::vec4(
            static_cast<float>(kFroxelWidth),
            static_cast<float>(kFroxelHeight),
            static_cast<float>(kFroxelDepth),
            std::clamp(settings.temporalBlend, 0.0f, 0.98f));
        gpu.depthParams = glm::vec4(std::max(0.05f, nearZ), std::max(10.0f, settings.maxDistance), settings.heightOffset, static_cast<float>(frameIndex % 64u));
        return gpu;
    }
}
