// Copyright (c) 2026 Evangelion Manuhutu
#pragma once
#ifndef IGN_DECAL_SYSTEM_HPP
#define IGN_DECAL_SYSTEM_HPP

#include "ignite/core/base.hpp"
#include "ignite/core/types.hpp"

#include <glm/glm.hpp>
#include <cstdint>
#include <vector>

namespace ignite
{
    class Scene;
    class AssetManager;

    struct Decal_GPUData
    {
        glm::mat4 worldMatrix = glm::mat4(1.0f);
        glm::mat4 invWorldMatrix = glm::mat4(1.0f);
        glm::vec4 tint = glm::vec4(1.0f);
        glm::vec4 params = glm::vec4(1.0f, 0.25f, -1.0f, -1.0f); // x=opacity, y=angleFade, z=roughnessOverride, w=metallicOverride
        glm::uvec4 textureIndices = glm::uvec4(0u);              // x=albedoBindless, y=normalBindless, z=roughnessBindless, w=0
        int32_t sortPriority = 0;
        int32_t _pad[3] = { 0, 0, 0 };
    };

    class IGN_API DecalSystem
    {
    public:
        static constexpr uint32_t kMaxDecalsPerFrame = 256;

        // Gather visible DecalComponents from scene, sort by sortPriority, and pack OBB GPU data
        static std::vector<Decal_GPUData> GatherDecals(Scene *scene, AssetManager *assetManager = nullptr);

        // CPU helper to test whether a world-space point falls inside a decal's unit OBB [-0.5, 0.5]^3
        static bool ProjectPointToDecalUV(const Decal_GPUData &decal, const glm::vec3 &worldPos, glm::vec2 &outUV);
    };
}

#endif
