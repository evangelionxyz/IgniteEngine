// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_GRAPHICS_MESH_SNAP_HPP
#define IGN_GRAPHICS_MESH_SNAP_HPP

#include "gizmo.hpp"
#include "ignite/scene/component.hpp"

#include <unordered_map>
#include <utility>
#include <vector>

namespace ignite
{
    class Scene;
    class Entity;

    class IGN_API MeshSnapTool
    {
    public:
        MeshSnapTool() = default;

        void SetInfo(const GizmoInfo &info);
        void SetEnabled(bool enabled) { m_ToggleEnabled = enabled; if (!enabled && !m_TempKeyHeld) ResetInteraction(); }
        bool IsEnabled() const { return m_ToggleEnabled || m_TempKeyHeld; }
        void SetTempKeyHeld(bool held) { m_TempKeyHeld = held; if (!held && !m_ToggleEnabled) ResetInteraction(); }
        bool IsTempKeyHeld() const { return m_TempKeyHeld; }
        bool IsToggleEnabled() const { return m_ToggleEnabled; }

        bool IsHovered() const { return m_HasHoveredSource; }
        bool IsManipulating() const { return m_IsDragging; }
        void ResetInteraction();

        /// Runs hover picking (source vertex/edge on selected entity) or drag snapping
        /// (source point onto target vertex/edge of other visible entities).
        /// Appends visual highlights and guide lines to `inOutDrawList` and updates `inOutOverlay`.
        bool Manipulate(Scene *scene, Entity selectedEntity, GizmoDrawList &inOutDrawList, Gizmo::GizmoOverlayInfo &inOutOverlay);

        void ClearCache() { m_MeshCache.clear(); }

        struct SnapCandidate
        {
            bool valid = false;
            bool isEdge = false;
            glm::vec3 localPoint = glm::vec3(0.0f);
            glm::vec3 worldPoint = glm::vec3(0.0f);
            glm::vec3 edgeWorldA = glm::vec3(0.0f);
            glm::vec3 edgeWorldB = glm::vec3(0.0f);
            float screenDist = 1e9f;
            ignite::UUID entityUUID = ignite::UUID(0);
            std::string entityName;
        };

    private:
        struct CachedMeshGeom
        {
            std::vector<glm::vec3> vertices;
            std::vector<std::pair<uint32_t, uint32_t>> edges;
            size_t sourceVertexCount = 0;
        };

        const CachedMeshGeom &GetOrBuildGeometry(Entity entity, const AABB &fallbackLocalAABB);
        static CachedMeshGeom BuildFallbackBoxGeometry(const AABB &aabb);
        void ResolveInputState();
        bool ProjectToScreen(const glm::vec3 &worldPos, glm::vec2 &outScreen) const;
        float ComputeWorldPerPixel(const glm::vec3 &worldPos) const;
        SnapCandidate FindNearestOnEntity(Entity entity, const glm::vec2 &cursorPx, float maxVertexPx, float maxEdgePx, const AABB &fallbackLocalAABB);

        GizmoInfo m_Info;
        bool m_ToggleEnabled = false;
        bool m_TempKeyHeld = false;
        bool m_PrevMouseDown = false;
        bool m_IsDragging = false;
        bool m_HasHoveredSource = false;

        ignite::UUID m_ActiveEntityUUID = ignite::UUID(0);
        glm::vec3 m_SourceLocalPoint = glm::vec3(0.0f);
        bool m_SourceIsEdge = false;
        glm::vec3 m_DragStartSourceWorld = glm::vec3(0.0f);
        TransformComponent m_DragStartTransform;
        SnapCandidate m_LastTarget;

        std::unordered_map<uint64_t, CachedMeshGeom> m_MeshCache;
    };
}

#endif
