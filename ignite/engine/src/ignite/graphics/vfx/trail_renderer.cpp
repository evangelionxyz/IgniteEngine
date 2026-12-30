// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"
#include "trail_renderer.hpp"

#include <algorithm>
#include <cmath>

namespace ignite
{
    TrailRenderer &TrailRenderer::Get()
    {
        static TrailRenderer s_Instance;
        return s_Instance;
    }

    void TrailRenderer::UpdateEntityTrail(
        UUID entityId,
        const glm::vec3 &worldPos,
        const glm::vec3 &worldUp,
        const TrailRendererComponent &comp,
        float deltaTime)
    {
        auto &pts = m_Trails[entityId];

        // Age existing points and remove expired ones
        for (auto &p : pts)
            p.age += std::max(0.0f, deltaTime);

        pts.erase(
            std::remove_if(pts.begin(), pts.end(), [](const TrailPoint &p)
            {
                return p.age >= p.maxLifetime;
            }),
            pts.end());

        if (comp.emitting && comp.lifetime > 0.0f)
        {
            bool addPoint = pts.empty();
            if (!addPoint)
            {
                const float dist = glm::length(worldPos - pts.back().position);
                if (dist >= std::max(0.001f, comp.minVertexDistance))
                    addPoint = true;
                else
                    pts.back().position = worldPos;
            }

            if (addPoint)
            {
                TrailPoint np;
                np.position = worldPos;
                np.up = glm::length(worldUp) > 1e-4f ? glm::normalize(worldUp) : glm::vec3(0.0f, 1.0f, 0.0f);
                np.age = 0.0f;
                np.maxLifetime = comp.lifetime;
                pts.push_back(np);

                const size_t maxPts = std::max<size_t>(2, comp.maxPoints);
                if (pts.size() > maxPts)
                    pts.erase(pts.begin(), pts.begin() + static_cast<ptrdiff_t>(pts.size() - maxPts));
            }
        }

        if (pts.empty())
            m_Trails.erase(entityId);
    }

    void TrailRenderer::ClearTrail(UUID entityId)
    {
        m_Trails.erase(entityId);
    }

    void TrailRenderer::ClearAll()
    {
        m_Trails.clear();
    }

    const std::vector<TrailPoint> *TrailRenderer::GetTrailPoints(UUID entityId) const
    {
        auto it = m_Trails.find(entityId);
        return it != m_Trails.end() ? &it->second : nullptr;
    }

    size_t TrailRenderer::GetActiveTrailCount() const
    {
        return m_Trails.size();
    }

    void TrailRenderer::BuildRibbonGeometry(
        const std::vector<TrailPoint> &points,
        const glm::vec3 &cameraPos,
        const TrailRendererComponent &comp,
        std::vector<TrailVertex> &outVertices,
        std::vector<uint32_t> &outIndices)
    {
        outVertices.clear();
        outIndices.clear();
        if (points.size() < 2)
            return;

        const size_t n = points.size();
        outVertices.reserve(n * 2);
        outIndices.reserve((n - 1) * 6);

        for (size_t i = 0; i < n; ++i)
        {
            const TrailPoint &pt = points[i];
            const float t = pt.maxLifetime > 1e-5f ? std::clamp(pt.age / pt.maxLifetime, 0.0f, 1.0f) : 1.0f;

            glm::vec3 tangent;
            if (i == 0)
                tangent = points[1].position - points[0].position;
            else if (i == n - 1)
                tangent = points[n - 1].position - points[n - 2].position;
            else
                tangent = points[i + 1].position - points[i - 1].position;

            if (glm::length(tangent) < 1e-5f)
                tangent = glm::vec3(1.0f, 0.0f, 0.0f);
            else
                tangent = glm::normalize(tangent);

            glm::vec3 toCam = cameraPos - pt.position;
            if (glm::length(toCam) < 1e-5f)
                toCam = glm::vec3(0.0f, 0.0f, 1.0f);
            else
                toCam = glm::normalize(toCam);

            glm::vec3 side = glm::cross(tangent, toCam);
            if (glm::length(side) < 1e-4f)
                side = pt.up;
            else
                side = glm::normalize(side);

            const float halfWidth = 0.5f * (comp.startWidth + (comp.endWidth - comp.startWidth) * t);
            const glm::vec4 col = comp.startColor + (comp.endColor - comp.startColor) * t;

            TrailVertex v0;
            v0.position = pt.position + side * halfWidth;
            v0.uv = glm::vec2(t, 0.0f);
            v0.color = col;

            TrailVertex v1;
            v1.position = pt.position - side * halfWidth;
            v1.uv = glm::vec2(t, 1.0f);
            v1.color = col;

            outVertices.push_back(v0);
            outVertices.push_back(v1);

            if (i + 1 < n)
            {
                const uint32_t base = static_cast<uint32_t>(i * 2);
                outIndices.push_back(base + 0);
                outIndices.push_back(base + 1);
                outIndices.push_back(base + 2);
                outIndices.push_back(base + 2);
                outIndices.push_back(base + 1);
                outIndices.push_back(base + 3);
            }
        }
    }
}
