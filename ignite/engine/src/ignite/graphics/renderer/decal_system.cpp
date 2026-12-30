// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"
#include "decal_system.hpp"
#include "ignite/scene/scene.hpp"
#include "ignite/scene/component.hpp"
#include "ignite/asset/asset_manager.hpp"
#include "ignite/graphics/texture.hpp"

#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>

namespace ignite
{
    std::vector<Decal_GPUData> DecalSystem::GatherDecals(Scene *scene, AssetManager *assetManager)
    {
        std::vector<Decal_GPUData> decals;
        if (!scene || !scene->registry)
            return decals;

        AssetManager *am = assetManager ? assetManager : AssetManager::GetInstance();
        auto view = scene->registry->view<TransformComponent, DecalComponent>();
        for (entt::entity e : view)
        {
            const auto &tr = view.get<TransformComponent>(e);
            const auto &dc = view.get<DecalComponent>(e);
            if (!dc.visible || dc.opacity <= 0.001f)
                continue;

            float effectiveOpacity = glm::clamp(dc.opacity, 0.0f, 1.0f);
            if (dc.lifetime > 0.0f)
            {
                const float remaining = dc.lifetime - dc.runtimeAge;
                if (remaining <= 0.0f)
                    continue;
                if (dc.fadeOutDuration > 0.001f && remaining < dc.fadeOutDuration)
                    effectiveOpacity *= glm::clamp(remaining / dc.fadeOutDuration, 0.0f, 1.0f);
            }
            if (effectiveOpacity <= 0.001f)
                continue;

            const glm::vec3 safeExtents = glm::max(glm::abs(dc.boxExtents), glm::vec3(0.01f));
            const glm::mat4 worldMat = tr.world.GetMatrix() * glm::scale(glm::mat4(1.0f), safeExtents);

            Decal_GPUData gpu;
            gpu.worldMatrix = worldMat;
            gpu.invWorldMatrix = glm::inverse(worldMat);
            gpu.tint = dc.tint;
            gpu.params = glm::vec4(
                effectiveOpacity,
                glm::clamp(dc.angleFadeThreshold, 0.0f, 1.0f),
                dc.roughnessOverride,
                dc.metallicOverride);
            gpu.sortPriority = dc.sortPriority;

            auto resolveBindless = [&](AssetHandle h) -> uint32_t
            {
                if (!am || h == AssetHandle(0))
                    return 0u;
                if (Ref<Texture> tex = am->GetAsset<Texture>(h))
                    return tex->GetBindlessIndex();
                return 0u;
            };

            gpu.textureIndices = glm::uvec4(
                resolveBindless(dc.albedoTexture),
                resolveBindless(dc.normalTexture),
                resolveBindless(dc.roughnessTexture),
                0u);

            decals.push_back(gpu);
            if (decals.size() >= kMaxDecalsPerFrame)
                break;
        }

        std::stable_sort(decals.begin(), decals.end(), [](const Decal_GPUData &a, const Decal_GPUData &b)
        {
            return a.sortPriority < b.sortPriority;
        });

        return decals;
    }

    bool DecalSystem::ProjectPointToDecalUV(const Decal_GPUData &decal, const glm::vec3 &worldPos, glm::vec2 &outUV)
    {
        const glm::vec3 local = glm::vec3(decal.invWorldMatrix * glm::vec4(worldPos, 1.0f));
        if (std::abs(local.x) > 0.5f || std::abs(local.y) > 0.5f || std::abs(local.z) > 0.5f)
            return false;
        outUV = glm::vec2(local.x + 0.5f, 0.5f - local.z);
        return true;
    }
}
