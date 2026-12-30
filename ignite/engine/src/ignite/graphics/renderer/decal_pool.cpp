// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"
#include "decal_pool.hpp"

#include "ignite/scene/scene.hpp"
#include "ignite/scene/scene_manager.hpp"
#include "ignite/scene/entity.hpp"
#include "ignite/scene/component.hpp"

#define GLM_ENABLE_EXPERIMENTAL
#include <glm/gtc/quaternion.hpp>
#include <glm/gtx/quaternion.hpp>
#include <algorithm>

namespace ignite
{
    DecalPool &DecalPool::Get()
    {
        static DecalPool s_Instance;
        return s_Instance;
    }

    UUID DecalPool::SpawnDecal(
        Scene *scene,
        const glm::vec3 &position,
        const glm::vec3 &normal,
        const glm::vec3 &extents,
        AssetHandle albedoTexture,
        const glm::vec4 &tint,
        float lifetime,
        float fadeOutDuration)
    {
        if (!scene || !scene->registry)
            return UUID(0);

        // Evict oldest decal if ring buffer is full
        while (m_Ring.size() >= m_MaxDecals)
        {
            const UUID oldestId = m_Ring.front();
            m_Ring.pop_front();
            SceneManager::DestroyEntity(scene, oldestId);
        }

        Entity decalEntity = SceneManager::CreateEntity(scene, "PooledDecal", EntityType_Node);
        if (!decalEntity)
            return UUID(0);

        auto &tr = decalEntity.GetComponent<TransformComponent>();
        tr.local.translation = position;
        glm::vec3 n = glm::length(normal) > 1e-4f ? glm::normalize(normal) : glm::vec3(0.0f, 1.0f, 0.0f);
        glm::quat q = glm::rotation(glm::vec3(0.0f, 1.0f, 0.0f), n);
        tr.local.rotation = glm::eulerAngles(q);
        tr.local.scale = glm::vec3(1.0f);
        tr.world.translation = position;
        tr.world.rotation = tr.local.rotation;
        tr.world.scale = glm::vec3(1.0f);
        tr.dirty = true;

        auto &dc = decalEntity.AddComponent<DecalComponent>();
        dc.albedoTexture = albedoTexture;
        dc.tint = tint;
        dc.boxExtents = extents;
        dc.lifetime = std::max(0.0f, lifetime);
        dc.fadeOutDuration = std::max(0.0f, fadeOutDuration);
        dc.runtimeAge = 0.0f;
        dc.opacity = 1.0f;
        dc.visible = true;

        const UUID id = decalEntity.GetUUID();
        m_Ring.push_back(id);
        return id;
    }

    void DecalPool::Update(Scene *scene, float deltaTime)
    {
        if (!scene || !scene->registry || deltaTime <= 0.0f)
            return;

        std::vector<UUID> toDestroy;
        auto view = scene->registry->view<IDComponent, DecalComponent>();
        for (entt::entity e : view)
        {
            auto [idComp, dc] = view.get<IDComponent, DecalComponent>(e);
            if (dc.lifetime <= 0.0f)
                continue;

            dc.runtimeAge += deltaTime;
            if (dc.runtimeAge >= dc.lifetime)
            {
                toDestroy.push_back(idComp.uuid);
            }
        }

        for (UUID uid : toDestroy)
        {
            SceneManager::DestroyEntity(scene, uid);
            m_Ring.erase(std::remove(m_Ring.begin(), m_Ring.end(), uid), m_Ring.end());
        }
    }

    void DecalPool::Clear(Scene *scene)
    {
        if (scene && scene->registry)
        {
            for (UUID uid : m_Ring)
                SceneManager::DestroyEntity(scene, uid);
        }
        m_Ring.clear();
    }
}
