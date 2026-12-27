// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_GRAPHICS_COMPONENT_GIZMO_HPP
#define IGN_GRAPHICS_COMPONENT_GIZMO_HPP

#include "gizmo.hpp"
#include "ignite/scene/component.hpp"
#include "ignite/physics/2d/physics_2d_component.hpp"

#include <string>
#include <vector>

namespace ignite
{
    class Scene;
    class Entity;

    class IGN_API ComponentGizmo
    {
    public:
        ComponentGizmo() = default;

        void SetInfo(const GizmoInfo &info);

        /// Evaluates, hit-tests, drags, and appends Blender-style Camera frustum/FOV/ortho,
        /// toggleable Physics Collider bound handles, and Spot/Point/Directional light handles
        /// directly into `inOutDrawList`. Updates `inOutOverlay` when manipulating.
        bool Manipulate(Scene *scene, Entity entity, GizmoDrawList &inOutDrawList, Gizmo::GizmoOverlayInfo &inOutOverlay);

        bool IsHovered() const { return m_HoveredHandleId >= 0; }
        bool IsManipulating() const { return m_IsManipulating; }
        void ResetInteraction();

    private:
        enum class ActiveKind : int
        {
            None = 0,
            Camera,
            SpotLight,
            PointLight,
            PointLight2D,
            DirectionalLight,
            BoxCollider,
            PlaneCollider,
            SphereCollider,
            CapsuleCollider,
            CharacterController,
            BoxCollider2D,
            CircleCollider2D
        };

        struct HandleItem
        {
            int id = -1;
            ActiveKind kind = ActiveKind::None;
            glm::vec3 worldPos = glm::vec3(0.0f);
            glm::vec3 axis = glm::vec3(1.0f, 0.0f, 0.0f); // drag direction or radial axis
            glm::vec3 altAxis = glm::vec3(0.0f, 1.0f, 0.0f);
            glm::vec4 color = glm::vec4(1.0f);
            GizmoMeshType meshType = GizmoMeshType::Cube;
            float pxSize = 7.0f;
            int subParam = 0; // axis index, corner sign, inner/outer flag, etc.
            int sign = 1;
        };

        void ResolveInputState();
        Ray ComputeMouseRay(const glm::vec2 &screenPos) const;
        float ComputeWorldPerPixel(const glm::vec3 &worldPos) const;
        bool ProjectToScreen(const glm::vec3 &worldPos, glm::vec2 &outScreen) const;
        int PickHandle(const std::vector<HandleItem> &handles) const;
        void EmitHandlePrimitives(const std::vector<HandleItem> &handles, GizmoDrawList &drawList) const;
        void CommitUndo(Scene *scene, Entity entity);

        GizmoInfo m_Info;
        bool m_PrevMouseDown = false;
        bool m_IsManipulating = false;
        int m_HoveredHandleId = -1;
        int m_ActiveHandleId = -1;
        ActiveKind m_ActiveKind = ActiveKind::None;
        int m_ActiveSubParam = 0;
        int m_ActiveSign = 1;
        glm::vec3 m_DragAxis = glm::vec3(1.0f, 0.0f, 0.0f);
        glm::vec3 m_DragStartHit = glm::vec3(0.0f);
        glm::vec3 m_DragStartOrigin = glm::vec3(0.0f);
        float m_DragStartAxisParam = 0.0f;
        float m_DragStartDist = 1.0f;
        ignite::UUID m_ActiveEntityUUID = ignite::UUID(0);

        // Snapshots for undo/redo & delta readouts
        CameraComponent m_StartCamera;
        SpotLightComponent m_StartSpotLight;
        PointLightComponent m_StartPointLight;
        PointLight2DComponent m_StartPointLight2D;
        TransformComponent m_StartTransform;
        BoxColliderComponent m_StartBox;
        PlaneColliderComponent m_StartPlane;
        SphereColliderComponent m_StartSphere;
        CapsuleColliderComponent m_StartCapsule;
        CharacterControllerComponent m_StartCharacter;
        BoxCollider2DComponent m_StartBox2D;
        CircleCollider2DComponent m_StartCircle2D;
    };
}

#endif
