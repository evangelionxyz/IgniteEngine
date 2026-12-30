// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_DECAL_POOL_HPP
#define IGN_DECAL_POOL_HPP

#include "ignite/core/base.hpp"
#include "ignite/core/uuid.hpp"
#include "ignite/core/asset_types.hpp"

#include <glm/glm.hpp>
#include <deque>
#include <cstdint>

namespace ignite
{
    class Scene;

    class IGN_API DecalPool
    {
    public:
        static DecalPool &Get();

        void SetMaxDecals(size_t maxCount) { m_MaxDecals = maxCount > 0 ? maxCount : 1; }
        size_t GetMaxDecals() const { return m_MaxDecals; }
        size_t GetActiveCount() const { return m_Ring.size(); }

        UUID SpawnDecal(
            Scene *scene,
            const glm::vec3 &position,
            const glm::vec3 &normal,
            const glm::vec3 &extents,
            AssetHandle albedoTexture = AssetHandle(0),
            const glm::vec4 &tint = glm::vec4(1.0f),
            float lifetime = 15.0f,
            float fadeOutDuration = 1.0f);

        void Update(Scene *scene, float deltaTime);
        void Clear(Scene *scene);

    private:
        DecalPool() = default;
        size_t m_MaxDecals = 64;
        std::deque<UUID> m_Ring;
    };
}

#endif
