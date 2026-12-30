// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_TRAIL_RENDERER_HPP
#define IGN_TRAIL_RENDERER_HPP

#include "ignite/core/base.hpp"
#include "ignite/core/uuid.hpp"
#include "ignite/scene/component.hpp"

#include <glm/glm.hpp>
#include <unordered_map>
#include <vector>
#include <cstdint>

namespace ignite
{
    struct TrailPoint
    {
        glm::vec3 position = glm::vec3(0.0f);
        glm::vec3 up = glm::vec3(0.0f, 1.0f, 0.0f);
        float age = 0.0f;
        float maxLifetime = 0.35f;
    };

    struct TrailVertex
    {
        glm::vec3 position = glm::vec3(0.0f);
        glm::vec2 uv = glm::vec2(0.0f);
        glm::vec4 color = glm::vec4(1.0f);
    };

    class IGN_API TrailRenderer
    {
    public:
        static TrailRenderer &Get();

        void UpdateEntityTrail(
            UUID entityId,
            const glm::vec3 &worldPos,
            const glm::vec3 &worldUp,
            const TrailRendererComponent &comp,
            float deltaTime);

        void ClearTrail(UUID entityId);
        void ClearAll();

        const std::vector<TrailPoint> *GetTrailPoints(UUID entityId) const;
        size_t GetActiveTrailCount() const;

        // Pure CPU geometry builder (usable in headless tests)
        static void BuildRibbonGeometry(
            const std::vector<TrailPoint> &points,
            const glm::vec3 &cameraPos,
            const TrailRendererComponent &comp,
            std::vector<TrailVertex> &outVertices,
            std::vector<uint32_t> &outIndices);

    private:
        TrailRenderer() = default;
        std::unordered_map<UUID, std::vector<TrailPoint>> m_Trails;
    };
}

#endif
