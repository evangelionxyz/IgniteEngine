// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"
#include "component_gizmo.hpp"

#include "ignite/core/command.hpp"
#include "ignite/scene/component_property_command.hpp"
#include "ignite/scene/entity.hpp"
#include "ignite/scene/scene.hpp"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtx/norm.hpp>
#include <glm/gtx/quaternion.hpp>
#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace ignite
{
    namespace
    {
        glm::vec3 SafeNorm(const glm::vec3 &v, const glm::vec3 &fallback)
        {
            const float l2 = glm::dot(v, v);
            return l2 > 1e-10f ? (v * glm::inversesqrt(l2)) : fallback;
        }

        void BuildFrame(const glm::vec3 &yAxis, glm::vec3 &ox, glm::vec3 &oy, glm::vec3 &oz)
        {
            oy = SafeNorm(yAxis, glm::vec3(0.0f, 1.0f, 0.0f));
            const glm::vec3 ref = (std::abs(oy.y) < 0.99f) ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(1.0f, 0.0f, 0.0f);
            ox = SafeNorm(glm::cross(ref, oy), glm::vec3(1.0f, 0.0f, 0.0f));
            oz = SafeNorm(glm::cross(ox, oy), glm::vec3(0.0f, 0.0f, 1.0f));
        }

        glm::mat4 MakeSegMat(const glm::vec3 &a, const glm::vec3 &b, float radius)
        {
            const glm::vec3 d = b - a;
            const float len = glm::length(d);
            if (len <= 1e-5f)
                return glm::translate(glm::mat4(1.0f), a) * glm::scale(glm::mat4(1.0f), glm::vec3(radius, 1e-5f, radius));
            glm::vec3 x, y, z;
            BuildFrame(d / len, x, y, z);
            glm::mat4 m(1.0f);
            m[0] = glm::vec4(x * radius, 0.0f);
            m[1] = glm::vec4(y * len, 0.0f);
            m[2] = glm::vec4(z * radius, 0.0f);
            m[3] = glm::vec4(a, 1.0f);
            return m;
        }

        void EmitLine(GizmoDrawList &dl, const glm::vec3 &a, const glm::vec3 &b, const glm::vec4 &col, float radius)
        {
            if (glm::distance2(a, b) <= 1e-8f)
                return;
            GizmoPrimitiveInstance inst;
            inst.meshType = GizmoMeshType::Cylinder;
            inst.worldMatrix = MakeSegMat(a, b, radius);
            inst.color = col;
            inst.shadingMode = 1;
            inst.translucent = col.a < 0.99f;
            if (inst.translucent)
                dl.translucentInstances.push_back(inst);
            else
                dl.opaqueInstances.push_back(inst);
        }

        void EmitCircle(GizmoDrawList &dl, const glm::vec3 &center, const glm::vec3 &axisU, const glm::vec3 &axisV, float radius, int segs, const glm::vec4 &col, float lineRad)
        {
            constexpr float kTwoPi = 6.28318530718f;
            for (int i = 0; i < segs; ++i)
            {
                const float t0 = (static_cast<float>(i) / static_cast<float>(segs)) * kTwoPi;
                const float t1 = (static_cast<float>(i + 1) / static_cast<float>(segs)) * kTwoPi;
                EmitLine(dl,
                    center + (axisU * std::cos(t0) + axisV * std::sin(t0)) * radius,
                    center + (axisU * std::cos(t1) + axisV * std::sin(t1)) * radius,
                    col, lineRad);
            }
        }

        void EmitTri(GizmoDrawList &dl, const glm::vec3 &a, const glm::vec3 &b, const glm::vec3 &c, const glm::vec3 &n, const glm::vec4 &col)
        {
            GizmoVertex va{ a, n, col, 0.0f, 1 };
            GizmoVertex vb{ b, n, col, 0.0f, 1 };
            GizmoVertex vc{ c, n, col, 0.0f, 1 };
            dl.dynamicTranslucentTriangles.push_back(va);
            dl.dynamicTranslucentTriangles.push_back(vb);
            dl.dynamicTranslucentTriangles.push_back(vc);
        }

        float RayAxisParam(const Ray &ray, const glm::vec3 &axisOrigin, const glm::vec3 &axisDir)
        {
            const glm::vec3 w0 = axisOrigin - ray.origin;
            const float a = glm::dot(axisDir, axisDir);
            const float b = glm::dot(axisDir, ray.direction);
            const float c = glm::dot(ray.direction, ray.direction);
            const float d = glm::dot(axisDir, w0);
            const float e = glm::dot(ray.direction, w0);
            const float denom = a * c - b * b;
            if (std::abs(denom) < 1e-6f)
                return 0.0f;
            return (b * e - c * d) / denom;
        }

        bool RayPlaneHit(const Ray &ray, const glm::vec3 &planePt, const glm::vec3 &planeNormal, glm::vec3 &outHit)
        {
            const float denom = glm::dot(planeNormal, ray.direction);
            if (std::abs(denom) < 1e-5f)
                return false;
            const float t = glm::dot(planePt - ray.origin, planeNormal) / denom;
            if (t < 0.0f)
                return false;
            outHit = ray.origin + ray.direction * t;
            return true;
        }

        std::string Fmt(float v, int dec = 2)
        {
            char buf[64];
            std::snprintf(buf, sizeof(buf), "%.*f", dec, (std::abs(v) < 1e-4f ? 0.0f : v));
            return buf;
        }

        float SnapVal(float v, float step, bool enabled)
        {
            if (!enabled || step <= 1e-5f)
                return v;
            return std::round(v / step) * step;
        }
    }

    void ComponentGizmo::SetInfo(const GizmoInfo &info)
    {
        m_Info = info;
    }

    void ComponentGizmo::ResetInteraction()
    {
        m_IsManipulating = false;
        m_HoveredHandleId = -1;
        m_ActiveHandleId = -1;
        m_ActiveKind = ActiveKind::None;
        m_PrevMouseDown = false;
        m_ActiveEntityUUID = ignite::UUID(0);
    }

    void ComponentGizmo::ResolveInputState()
    {
        if (!m_Info.hasExplicitInput && ImGui::GetCurrentContext() != nullptr)
        {
            const ImGuiIO &io = ImGui::GetIO();
            m_Info.mousePos = glm::vec2(io.MousePos.x, io.MousePos.y);
            m_Info.mouseDown = ImGui::IsMouseDown(ImGuiMouseButton_Left);
            m_Info.mouseClicked = ImGui::IsMouseClicked(ImGuiMouseButton_Left);
            m_Info.mouseReleased = ImGui::IsMouseReleased(ImGuiMouseButton_Left);
            m_Info.shiftDown = io.KeyShift;
            m_Info.ctrlDown = io.KeyCtrl;
            m_Info.altDown = io.KeyAlt;
            m_Info.viewportHovered = m_Info.viewRect.Contains(m_Info.mousePos);
        }
        else
        {
            if (!m_Info.mouseClicked && m_Info.mouseDown && !m_PrevMouseDown)
                m_Info.mouseClicked = true;
            if (!m_Info.mouseReleased && !m_Info.mouseDown && m_PrevMouseDown)
                m_Info.mouseReleased = true;
        }
    }

    Ray ComponentGizmo::ComputeMouseRay(const glm::vec2 &screenPos) const
    {
        const glm::vec2 vpSize = glm::max(m_Info.viewRect.GetSize(), glm::vec2(1.0f));
        const float ndcX = ((screenPos.x - m_Info.viewRect.min.x) / vpSize.x) * 2.0f - 1.0f;
        const float ndcY = 1.0f - ((screenPos.y - m_Info.viewRect.min.y) / vpSize.y) * 2.0f;
        const glm::mat4 invVP = glm::inverse(m_Info.cameraProjection * m_Info.cameraView);
        glm::vec4 nearW = invVP * glm::vec4(ndcX, ndcY, 0.0f, 1.0f);
        glm::vec4 farW = invVP * glm::vec4(ndcX, ndcY, 1.0f, 1.0f);
        if (std::abs(nearW.w) > 1e-6f) nearW /= nearW.w;
        if (std::abs(farW.w) > 1e-6f) farW /= farW.w;
        const glm::mat4 invView = glm::inverse(m_Info.cameraView);
        Ray ray;
        ray.origin = (m_Info.cameraType == ProjectionType::Orthographic) ? glm::vec3(nearW) : glm::vec3(invView[3]);
        ray.direction = SafeNorm(glm::vec3(farW - nearW), SafeNorm(-glm::vec3(invView[2]), glm::vec3(0, 0, -1)));
        return ray;
    }

    float ComponentGizmo::ComputeWorldPerPixel(const glm::vec3 &worldPos) const
    {
        const float vpH = std::max(m_Info.viewRect.GetSize().y, 1.0f);
        float clipW = 1.0f;
        if (m_Info.cameraType != ProjectionType::Orthographic)
        {
            const glm::vec4 clip = m_Info.cameraProjection * m_Info.cameraView * glm::vec4(worldPos, 1.0f);
            clipW = std::max(clip.w, 0.05f);
        }
        const float projY = std::max(std::abs(m_Info.cameraProjection[1][1]), 1e-4f);
        return (2.0f * clipW) / (projY * vpH);
    }

    bool ComponentGizmo::ProjectToScreen(const glm::vec3 &worldPos, glm::vec2 &outScreen) const
    {
        const glm::vec4 clip = m_Info.cameraProjection * m_Info.cameraView * glm::vec4(worldPos, 1.0f);
        if (clip.w <= 1e-4f)
            return false;
        const glm::vec3 ndc = glm::vec3(clip) / clip.w;
        if (ndc.z < 0.0f || ndc.z > 1.0f)
            return false;
        const glm::vec2 sz = m_Info.viewRect.GetSize();
        outScreen.x = m_Info.viewRect.min.x + (ndc.x * 0.5f + 0.5f) * sz.x;
        outScreen.y = m_Info.viewRect.min.y + (1.0f - (ndc.y * 0.5f + 0.5f)) * sz.y;
        return true;
    }

    int ComponentGizmo::PickHandle(const std::vector<HandleItem> &handles) const
    {
        if (!m_Info.viewportHovered)
            return -1;
        float bestDistSq = 15.0f * 15.0f;
        int bestId = -1;
        for (const auto &h : handles)
        {
            glm::vec2 sp;
            if (!ProjectToScreen(h.worldPos, sp))
                continue;
            const float dSq = glm::distance2(m_Info.mousePos, sp);
            const float hitR = std::max(h.pxSize + 6.0f, 13.0f);
            if (dSq <= hitR * hitR && dSq < bestDistSq)
            {
                bestDistSq = dSq;
                bestId = h.id;
            }
        }
        return bestId;
    }

    void ComponentGizmo::EmitHandlePrimitives(const std::vector<HandleItem> &handles, GizmoDrawList &drawList) const
    {
        const int activeId = m_IsManipulating ? m_ActiveHandleId : m_HoveredHandleId;
        const glm::vec4 kHoverCol(1.0f, 0.88f, 0.16f, 1.0f);
        for (const auto &h : handles)
        {
            const bool hi = (h.id == activeId);
            const float wpp = ComputeWorldPerPixel(h.worldPos);
            const float sz = std::max(wpp * (hi ? h.pxSize * 1.35f : h.pxSize), 0.01f);
            GizmoPrimitiveInstance inst;
            inst.meshType = h.meshType;
            inst.worldMatrix = glm::translate(glm::mat4(1.0f), h.worldPos) * glm::scale(glm::mat4(1.0f), glm::vec3(sz));
            inst.color = hi ? kHoverCol : h.color;
            inst.hoverFactor = hi ? 1.0f : 0.0f;
            inst.shadingMode = 0;
            inst.translucent = false;
            drawList.opaqueInstances.push_back(inst);
        }
    }

    void ComponentGizmo::CommitUndo(Scene *scene, Entity entity)
    {
        if (!scene || !entity.IsValid())
            return;
        switch (m_ActiveKind)
        {
        case ActiveKind::Camera:
            if (entity.HasComponent<CameraComponent>())
                CommandManager::AddCommand(CreateScope<ComponentPropertyCommand<CameraComponent>>(scene, entity.GetUUID(), m_StartCamera, entity.GetComponent<CameraComponent>()));
            break;
        case ActiveKind::SpotLight:
            if (entity.HasComponent<SpotLightComponent>())
                CommandManager::AddCommand(CreateScope<ComponentPropertyCommand<SpotLightComponent>>(scene, entity.GetUUID(), m_StartSpotLight, entity.GetComponent<SpotLightComponent>()));
            break;
        case ActiveKind::PointLight:
            if (entity.HasComponent<PointLightComponent>())
                CommandManager::AddCommand(CreateScope<ComponentPropertyCommand<PointLightComponent>>(scene, entity.GetUUID(), m_StartPointLight, entity.GetComponent<PointLightComponent>()));
            break;
        case ActiveKind::PointLight2D:
            if (entity.HasComponent<PointLight2DComponent>())
                CommandManager::AddCommand(CreateScope<ComponentPropertyCommand<PointLight2DComponent>>(scene, entity.GetUUID(), m_StartPointLight2D, entity.GetComponent<PointLight2DComponent>()));
            break;
        case ActiveKind::DirectionalLight:
            if (entity.HasComponent<TransformComponent>())
                CommandManager::AddCommand(CreateScope<ComponentPropertyCommand<TransformComponent>>(scene, entity.GetUUID(), m_StartTransform, entity.GetComponent<TransformComponent>()));
            break;
        case ActiveKind::BoxCollider:
            if (entity.HasComponent<BoxColliderComponent>())
                CommandManager::AddCommand(CreateScope<ComponentPropertyCommand<BoxColliderComponent>>(scene, entity.GetUUID(), m_StartBox, entity.GetComponent<BoxColliderComponent>()));
            break;
        case ActiveKind::PlaneCollider:
            if (entity.HasComponent<PlaneColliderComponent>())
                CommandManager::AddCommand(CreateScope<ComponentPropertyCommand<PlaneColliderComponent>>(scene, entity.GetUUID(), m_StartPlane, entity.GetComponent<PlaneColliderComponent>()));
            break;
        case ActiveKind::SphereCollider:
            if (entity.HasComponent<SphereColliderComponent>())
                CommandManager::AddCommand(CreateScope<ComponentPropertyCommand<SphereColliderComponent>>(scene, entity.GetUUID(), m_StartSphere, entity.GetComponent<SphereColliderComponent>()));
            break;
        case ActiveKind::CapsuleCollider:
            if (entity.HasComponent<CapsuleColliderComponent>())
                CommandManager::AddCommand(CreateScope<ComponentPropertyCommand<CapsuleColliderComponent>>(scene, entity.GetUUID(), m_StartCapsule, entity.GetComponent<CapsuleColliderComponent>()));
            break;
        case ActiveKind::CharacterController:
            if (entity.HasComponent<CharacterControllerComponent>())
                CommandManager::AddCommand(CreateScope<ComponentPropertyCommand<CharacterControllerComponent>>(scene, entity.GetUUID(), m_StartCharacter, entity.GetComponent<CharacterControllerComponent>()));
            break;
        case ActiveKind::BoxCollider2D:
            if (entity.HasComponent<BoxCollider2DComponent>())
                CommandManager::AddCommand(CreateScope<ComponentPropertyCommand<BoxCollider2DComponent>>(scene, entity.GetUUID(), m_StartBox2D, entity.GetComponent<BoxCollider2DComponent>()));
            break;
        case ActiveKind::CircleCollider2D:
            if (entity.HasComponent<CircleCollider2DComponent>())
                CommandManager::AddCommand(CreateScope<ComponentPropertyCommand<CircleCollider2DComponent>>(scene, entity.GetUUID(), m_StartCircle2D, entity.GetComponent<CircleCollider2DComponent>()));
            break;
        default:
            break;
        }
    }

    bool ComponentGizmo::Manipulate(Scene *scene, Entity entity, GizmoDrawList &inOutDrawList, Gizmo::GizmoOverlayInfo &inOutOverlay)
    {
        ResolveInputState();
        if (!scene || !entity.IsValid() || !entity.HasComponent<TransformComponent>())
        {
            if (m_IsManipulating)
                ResetInteraction();
            return false;
        }

        if (m_IsManipulating && entity.GetUUID() != m_ActiveEntityUUID)
            ResetInteraction();

        auto &tr = entity.GetComponent<TransformComponent>();
        const glm::vec3 origin = tr.world.translation;
        const glm::quat rot = tr.world.rotation;
        const glm::vec3 scale = tr.world.scale;
        const glm::vec3 axisX = SafeNorm(rot * glm::vec3(1, 0, 0), glm::vec3(1, 0, 0));
        const glm::vec3 axisY = SafeNorm(rot * glm::vec3(0, 1, 0), glm::vec3(0, 1, 0));
        const glm::vec3 axisZ = SafeNorm(rot * glm::vec3(0, 0, 1), glm::vec3(0, 0, 1));
        const float wppOrigin = ComputeWorldPerPixel(origin);
        const float lineRad = std::max(wppOrigin * 1.15f, 0.004f);

        std::vector<HandleItem> handles;
        int nextId = 1;

        // 1. Camera frustum (Blender-like Perspective FOV / Orthographic Size + UP triangle)
        if (entity.HasComponent<CameraComponent>())
        {
            const auto &cc = entity.GetComponent<CameraComponent>();
            const glm::vec3 camFwd = -axisZ; // SceneCamera looks down local -Z
            float aspect = cc.camera.GetAspectRatioValue();
            if (aspect <= 0.01f)
            {
                const glm::uvec2 vp = cc.camera.GetViewportSize();
                aspect = (vp.x > 0 && vp.y > 0) ? (static_cast<float>(vp.x) / static_cast<float>(vp.y)) : (16.0f / 9.0f);
            }
            const float frustumDist = std::clamp(std::max(cc.camera.nearPlane + 1.2f, 2.8f), 1.5f, std::min(cc.camera.farPlane, 8.0f));
            const glm::vec4 camCol = cc.primary ? glm::vec4(1.0f, 0.78f, 0.20f, 0.96f) : glm::vec4(0.86f, 0.90f, 0.98f, 0.85f);
            const glm::vec4 triCol = cc.primary ? glm::vec4(1.0f, 0.74f, 0.14f, 0.65f) : glm::vec4(0.75f, 0.80f, 0.90f, 0.25f);

            const bool isOrtho = (cc.camera.projectionType == ProjectionType::Orthographic);
            const float halfH = isOrtho
                ? std::max(cc.camera.orthoSize * 0.5f, 0.05f)
                : frustumDist * std::tan(glm::radians(glm::clamp(cc.camera.fov, 5.0f, 170.0f)) * 0.5f);
            const float halfW = halfH * aspect;

            const glm::vec3 fCenter = origin + camFwd * frustumDist;
            const glm::vec3 c0 = fCenter - axisX * halfW - axisY * halfH;
            const glm::vec3 c1 = fCenter + axisX * halfW - axisY * halfH;
            const glm::vec3 c2 = fCenter + axisX * halfW + axisY * halfH;
            const glm::vec3 c3 = fCenter - axisX * halfW + axisY * halfH;

            if (isOrtho)
            {
                const glm::vec3 n0 = origin - axisX * halfW - axisY * halfH;
                const glm::vec3 n1 = origin + axisX * halfW - axisY * halfH;
                const glm::vec3 n2 = origin + axisX * halfW + axisY * halfH;
                const glm::vec3 n3 = origin - axisX * halfW + axisY * halfH;
                EmitLine(inOutDrawList, n0, n1, camCol, lineRad);
                EmitLine(inOutDrawList, n1, n2, camCol, lineRad);
                EmitLine(inOutDrawList, n2, n3, camCol, lineRad);
                EmitLine(inOutDrawList, n3, n0, camCol, lineRad);
                EmitLine(inOutDrawList, n0, c0, camCol, lineRad);
                EmitLine(inOutDrawList, n1, c1, camCol, lineRad);
                EmitLine(inOutDrawList, n2, c2, camCol, lineRad);
                EmitLine(inOutDrawList, n3, c3, camCol, lineRad);
            }
            else
            {
                EmitLine(inOutDrawList, origin, c0, camCol, lineRad);
                EmitLine(inOutDrawList, origin, c1, camCol, lineRad);
                EmitLine(inOutDrawList, origin, c2, camCol, lineRad);
                EmitLine(inOutDrawList, origin, c3, camCol, lineRad);
            }

            EmitLine(inOutDrawList, c0, c1, camCol, lineRad * 1.15f);
            EmitLine(inOutDrawList, c1, c2, camCol, lineRad * 1.15f);
            EmitLine(inOutDrawList, c2, c3, camCol, lineRad * 1.15f);
            EmitLine(inOutDrawList, c3, c0, camCol, lineRad * 1.15f);

            // Blender UP orientation triangle above the top edge
            const float triBase = halfW * 0.48f;
            const float triGap = halfH * 0.14f;
            const float triH = halfH * 0.36f;
            const glm::vec3 tLeft = fCenter + axisY * (halfH + triGap) - axisX * triBase;
            const glm::vec3 tRight = fCenter + axisY * (halfH + triGap) + axisX * triBase;
            const glm::vec3 tTop = fCenter + axisY * (halfH + triGap + triH);
            EmitLine(inOutDrawList, tLeft, tRight, camCol, lineRad);
            EmitLine(inOutDrawList, tRight, tTop, camCol, lineRad);
            EmitLine(inOutDrawList, tTop, tLeft, camCol, lineRad);
            EmitTri(inOutDrawList, tLeft, tRight, tTop, camFwd, triCol);

            // Interactive frustum handles: 4 edges (subParam=0..1 H/V) + 4 corners + focal center
            handles.push_back({ nextId++, ActiveKind::Camera, fCenter + axisX * halfW, axisX, axisY, camCol, GizmoMeshType::Cube, 6.8f, 0, 1 });
            handles.push_back({ nextId++, ActiveKind::Camera, fCenter - axisX * halfW, -axisX, axisY, camCol, GizmoMeshType::Cube, 6.8f, 0, -1 });
            handles.push_back({ nextId++, ActiveKind::Camera, fCenter + axisY * halfH, axisY, axisX, camCol, GizmoMeshType::Cube, 6.8f, 1, 1 });
            handles.push_back({ nextId++, ActiveKind::Camera, fCenter - axisY * halfH, -axisY, axisX, camCol, GizmoMeshType::Cube, 6.8f, 1, -1 });
            handles.push_back({ nextId++, ActiveKind::Camera, fCenter, camFwd, axisY, glm::vec4(0.35f, 0.85f, 1.0f, 1.0f), GizmoMeshType::Cone, 7.2f, 2, 1 });
        }

        // 2. Lights
        if (entity.HasComponent<SpotLightComponent>())
        {
            const auto &sl = entity.GetComponent<SpotLightComponent>();
            const glm::vec3 fwd = axisZ; // Verified in scene_renderer.cpp line 2292
            const float range = std::max(sl.range, 0.2f);
            const float outerAngle = glm::clamp(sl.outerConeAngle, 1.0f, 89.0f);
            const float innerAngle = glm::clamp(sl.innerConeAngle, 0.5f, outerAngle);
            const float vizDist = range;
            const float outerR = vizDist * std::tan(glm::radians(outerAngle));
            const float innerDist = vizDist * 0.75f;
            const float innerR = innerDist * std::tan(glm::radians(innerAngle));
            const glm::vec4 col = glm::vec4(glm::clamp(glm::vec3(sl.color), 0.35f, 1.0f), 0.92f);
            const glm::vec4 innerCol = glm::vec4(glm::mix(glm::vec3(col), glm::vec3(1.0f), 0.45f), 0.78f);

            const glm::vec3 tip = origin + fwd * vizDist;
            const glm::vec3 innerCenter = origin + fwd * innerDist;
            EmitLine(inOutDrawList, origin, tip, glm::vec4(col.r, col.g, col.b, 0.45f), lineRad * 0.85f);
            EmitCircle(inOutDrawList, tip, axisX, axisY, outerR, 32, col, lineRad);
            EmitCircle(inOutDrawList, innerCenter, axisX, axisY, innerR, 24, innerCol, lineRad * 0.8f);
            for (const glm::vec3 d : { axisX, -axisX, axisY, -axisY })
            {
                EmitLine(inOutDrawList, origin, tip + d * outerR, col, lineRad * 0.9f);
                handles.push_back({ nextId++, ActiveKind::SpotLight, tip + d * outerR, d, fwd, col, GizmoMeshType::Cube, 6.2f, 1, 1 });
                handles.push_back({ nextId++, ActiveKind::SpotLight, innerCenter + d * innerR, d, fwd, innerCol, GizmoMeshType::Octahedron, 5.5f, 2, 1 });
            }
            handles.push_back({ nextId++, ActiveKind::SpotLight, tip, fwd, axisY, glm::vec4(1.0f, 0.92f, 0.35f, 1.0f), GizmoMeshType::Sphere, 7.2f, 0, 1 });
        }

        if (entity.HasComponent<PointLightComponent>())
        {
            const auto &pl = entity.GetComponent<PointLightComponent>();
            const float r = std::max(pl.range, 0.1f);
            const glm::vec4 col = glm::vec4(glm::clamp(glm::vec3(pl.color), 0.35f, 1.0f), 0.88f);
            EmitCircle(inOutDrawList, origin, axisX, axisY, r, 32, col, lineRad * 0.9f);
            EmitCircle(inOutDrawList, origin, axisX, axisZ, r, 32, col, lineRad * 0.9f);
            EmitCircle(inOutDrawList, origin, axisY, axisZ, r, 32, col, lineRad * 0.9f);
            for (const glm::vec3 d : { axisX, -axisX, axisY, -axisY, axisZ, -axisZ })
                handles.push_back({ nextId++, ActiveKind::PointLight, origin + d * r, d, axisY, col, GizmoMeshType::Sphere, 6.0f, 0, 1 });
        }

        if (entity.HasComponent<PointLight2DComponent>())
        {
            const auto &pl = entity.GetComponent<PointLight2DComponent>();
            const float r = std::max(pl.radius, 0.1f);
            const glm::vec4 col = glm::vec4(glm::clamp(glm::vec3(pl.color), 0.35f, 1.0f), 0.88f);
            EmitCircle(inOutDrawList, origin, axisX, axisY, r, 32, col, lineRad * 0.9f);
            for (const glm::vec3 d : { axisX, -axisX, axisY, -axisY })
                handles.push_back({ nextId++, ActiveKind::PointLight2D, origin + d * r, d, axisZ, col, GizmoMeshType::Sphere, 6.0f, 0, 1 });
        }

        if (entity.HasComponent<DirectionalLightComponent>())
        {
            const auto &dl = entity.GetComponent<DirectionalLightComponent>();
            const glm::vec3 fwd = axisZ; // Verified in scene_renderer.cpp line 2340
            const float sunR = std::max(wppOrigin * 26.0f, 0.45f);
            const float rayLen = sunR * 2.8f;
            const glm::vec4 col = glm::vec4(glm::clamp(glm::vec3(dl.color), 0.4f, 1.0f), 0.92f);
            EmitCircle(inOutDrawList, origin, axisX, axisY, sunR, 24, col, lineRad);
            for (int k = 0; k < 6; ++k)
            {
                const float ang = static_cast<float>(k) * (6.2831853f / 6.0f);
                const glm::vec3 off = (axisX * std::cos(ang) + axisY * std::sin(ang)) * (sunR * 0.72f);
                EmitLine(inOutDrawList, origin + off, origin + off + fwd * rayLen, col, lineRad * 0.8f);
            }
            EmitLine(inOutDrawList, origin, origin + fwd * (rayLen * 1.2f), col, lineRad * 1.2f);
            handles.push_back({ nextId++, ActiveKind::DirectionalLight, origin + fwd * (rayLen * 1.2f), fwd, axisY, glm::vec4(1.0f, 0.90f, 0.25f, 1.0f), GizmoMeshType::Cone, 7.6f, 0, 1 });
        }

        // 3. Component-toggled Physics Colliders (ONLY active when collider.editBounds == true!)
        const glm::vec4 colCol(0.18f, 0.98f, 0.65f, 1.0f);
        if (entity.HasComponent<BoxColliderComponent>() && entity.GetComponent<BoxColliderComponent>().editBounds)
        {
            const auto &bc = entity.GetComponent<BoxColliderComponent>();
            const glm::vec3 cW = origin + rot * (bc.center * scale);
            const glm::vec3 halfW = glm::max(glm::abs(bc.scale * scale), glm::vec3(0.02f));
            const glm::vec3 axes[3] = { axisX, axisY, axisZ };
            for (int k = 0; k < 3; ++k)
            {
                handles.push_back({ nextId++, ActiveKind::BoxCollider, cW + axes[k] * halfW[k], axes[k], axes[(k + 1) % 3], colCol, GizmoMeshType::Cube, 6.8f, k, 1 });
                handles.push_back({ nextId++, ActiveKind::BoxCollider, cW - axes[k] * halfW[k], -axes[k], axes[(k + 1) % 3], colCol, GizmoMeshType::Cube, 6.8f, k, -1 });
            }
        }
        if (entity.HasComponent<PlaneColliderComponent>() && entity.GetComponent<PlaneColliderComponent>().editBounds)
        {
            const auto &pc = entity.GetComponent<PlaneColliderComponent>();
            const glm::vec3 cW = origin + rot * (pc.center * scale);
            const glm::vec3 halfW = glm::max(glm::abs(pc.scale * scale) * 0.5f, glm::vec3(0.02f));
            handles.push_back({ nextId++, ActiveKind::PlaneCollider, cW + axisX * halfW.x, axisX, axisY, colCol, GizmoMeshType::Cube, 6.8f, 0, 1 });
            handles.push_back({ nextId++, ActiveKind::PlaneCollider, cW - axisX * halfW.x, -axisX, axisY, colCol, GizmoMeshType::Cube, 6.8f, 0, -1 });
            handles.push_back({ nextId++, ActiveKind::PlaneCollider, cW + axisZ * halfW.z, axisZ, axisY, colCol, GizmoMeshType::Cube, 6.8f, 2, 1 });
            handles.push_back({ nextId++, ActiveKind::PlaneCollider, cW - axisZ * halfW.z, -axisZ, axisY, colCol, GizmoMeshType::Cube, 6.8f, 2, -1 });
        }
        if (entity.HasComponent<SphereColliderComponent>() && entity.GetComponent<SphereColliderComponent>().editBounds)
        {
            const auto &sc = entity.GetComponent<SphereColliderComponent>();
            const glm::vec3 cW = origin + rot * (sc.center * scale);
            const float rW = std::max(sc.radius * glm::compMax(glm::abs(scale)), 0.02f);
            for (const glm::vec3 d : { axisX, -axisX, axisY, -axisY, axisZ, -axisZ })
                handles.push_back({ nextId++, ActiveKind::SphereCollider, cW + d * rW, d, axisY, colCol, GizmoMeshType::Sphere, 6.4f, 0, 1 });
        }
        if (entity.HasComponent<CapsuleColliderComponent>() && entity.GetComponent<CapsuleColliderComponent>().editBounds)
        {
            const auto &cc = entity.GetComponent<CapsuleColliderComponent>();
            const float maxS = std::max(glm::compMax(glm::abs(scale)), 1e-4f);
            const glm::vec3 cW = origin + rot * (cc.center * scale);
            const float rW = std::max(cc.radius * maxS, 0.02f);
            const float halfH = std::max(cc.height * 0.5f * maxS, rW);
            handles.push_back({ nextId++, ActiveKind::CapsuleCollider, cW + axisY * halfH, axisY, axisX, colCol, GizmoMeshType::Cube, 6.8f, 0, 1 });
            handles.push_back({ nextId++, ActiveKind::CapsuleCollider, cW - axisY * halfH, -axisY, axisX, colCol, GizmoMeshType::Cube, 6.8f, 0, -1 });
            for (const glm::vec3 d : { axisX, -axisX, axisZ, -axisZ })
                handles.push_back({ nextId++, ActiveKind::CapsuleCollider, cW + d * rW, d, axisY, colCol, GizmoMeshType::Sphere, 6.0f, 1, 1 });
        }
        if (entity.HasComponent<CharacterControllerComponent>() && entity.GetComponent<CharacterControllerComponent>().editBounds)
        {
            const auto &cc = entity.GetComponent<CharacterControllerComponent>();
            const float maxS = std::max(glm::compMax(glm::abs(scale)), 1e-4f);
            const glm::vec3 cW = origin + rot * (cc.center * scale);
            const float rW = std::max(cc.radius * maxS, 0.02f);
            const float halfH = std::max(cc.height * 0.5f * maxS, rW);
            handles.push_back({ nextId++, ActiveKind::CharacterController, cW + axisY * halfH, axisY, axisX, colCol, GizmoMeshType::Cube, 6.8f, 0, 1 });
            handles.push_back({ nextId++, ActiveKind::CharacterController, cW - axisY * halfH, -axisY, axisX, colCol, GizmoMeshType::Cube, 6.8f, 0, -1 });
            for (const glm::vec3 d : { axisX, -axisX, axisZ, -axisZ })
                handles.push_back({ nextId++, ActiveKind::CharacterController, cW + d * rW, d, axisY, colCol, GizmoMeshType::Sphere, 6.0f, 1, 1 });
        }
        if (entity.HasComponent<BoxCollider2DComponent>() && entity.GetComponent<BoxCollider2DComponent>().editBounds)
        {
            const auto &b2 = entity.GetComponent<BoxCollider2DComponent>();
            const glm::vec3 cW = origin + rot * glm::vec3(b2.offset * glm::vec2(scale), 0.0f);
            const glm::vec2 halfW = glm::max(glm::abs(b2.size * glm::vec2(scale)), glm::vec2(0.02f));
            handles.push_back({ nextId++, ActiveKind::BoxCollider2D, cW + axisX * halfW.x, axisX, axisZ, colCol, GizmoMeshType::Cube, 6.8f, 0, 1 });
            handles.push_back({ nextId++, ActiveKind::BoxCollider2D, cW - axisX * halfW.x, -axisX, axisZ, colCol, GizmoMeshType::Cube, 6.8f, 0, -1 });
            handles.push_back({ nextId++, ActiveKind::BoxCollider2D, cW + axisY * halfW.y, axisY, axisZ, colCol, GizmoMeshType::Cube, 6.8f, 1, 1 });
            handles.push_back({ nextId++, ActiveKind::BoxCollider2D, cW - axisY * halfW.y, -axisY, axisZ, colCol, GizmoMeshType::Cube, 6.8f, 1, -1 });
        }
        if (entity.HasComponent<CircleCollider2DComponent>() && entity.GetComponent<CircleCollider2DComponent>().editBounds)
        {
            const auto &c2 = entity.GetComponent<CircleCollider2DComponent>();
            const glm::vec3 cW = origin + rot * glm::vec3(c2.center * glm::vec2(scale), 0.0f);
            const float rW = std::max(c2.radius * std::max(std::abs(scale.x), std::abs(scale.y)), 0.02f);
            for (const glm::vec3 d : { axisX, -axisX, axisY, -axisY })
                handles.push_back({ nextId++, ActiveKind::CircleCollider2D, cW + d * rW, d, axisZ, colCol, GizmoMeshType::Sphere, 6.0f, 0, 1 });
        }

        if (handles.empty())
        {
            if (m_IsManipulating)
                ResetInteraction();
            m_HoveredHandleId = -1;
            m_PrevMouseDown = m_Info.mouseDown;
            return false;
        }

        const Ray ray = ComputeMouseRay(m_Info.mousePos);

        if (!m_IsManipulating)
        {
            m_HoveredHandleId = PickHandle(handles);
            if (m_HoveredHandleId >= 0 && m_Info.mouseClicked && !m_Info.altDown)
            {
                const auto it = std::find_if(handles.begin(), handles.end(), [&](const HandleItem &h) { return h.id == m_HoveredHandleId; });
                if (it != handles.end())
                {
                    m_IsManipulating = true;
                    m_ActiveHandleId = it->id;
                    m_ActiveKind = it->kind;
                    m_ActiveSubParam = it->subParam;
                    m_ActiveSign = it->sign;
                    m_DragAxis = it->axis;
                    m_DragStartOrigin = origin;
                    m_DragStartHit = it->worldPos;
                    m_DragStartAxisParam = RayAxisParam(ray, it->worldPos, it->axis);
                    m_DragStartDist = glm::length(it->worldPos - origin);
                    m_ActiveEntityUUID = entity.GetUUID();

                    if (entity.HasComponent<CameraComponent>()) m_StartCamera = entity.GetComponent<CameraComponent>();
                    if (entity.HasComponent<SpotLightComponent>()) m_StartSpotLight = entity.GetComponent<SpotLightComponent>();
                    if (entity.HasComponent<PointLightComponent>()) m_StartPointLight = entity.GetComponent<PointLightComponent>();
                    if (entity.HasComponent<PointLight2DComponent>()) m_StartPointLight2D = entity.GetComponent<PointLight2DComponent>();
                    m_StartTransform = tr;
                    if (entity.HasComponent<BoxColliderComponent>()) m_StartBox = entity.GetComponent<BoxColliderComponent>();
                    if (entity.HasComponent<PlaneColliderComponent>()) m_StartPlane = entity.GetComponent<PlaneColliderComponent>();
                    if (entity.HasComponent<SphereColliderComponent>()) m_StartSphere = entity.GetComponent<SphereColliderComponent>();
                    if (entity.HasComponent<CapsuleColliderComponent>()) m_StartCapsule = entity.GetComponent<CapsuleColliderComponent>();
                    if (entity.HasComponent<CharacterControllerComponent>()) m_StartCharacter = entity.GetComponent<CharacterControllerComponent>();
                    if (entity.HasComponent<BoxCollider2DComponent>()) m_StartBox2D = entity.GetComponent<BoxCollider2DComponent>();
                    if (entity.HasComponent<CircleCollider2DComponent>()) m_StartCircle2D = entity.GetComponent<CircleCollider2DComponent>();
                }
            }
        }
        else if (!m_Info.mouseDown || m_Info.mouseReleased)
        {
            CommitUndo(scene, entity);
            ResetInteraction();
        }
        else
        {
            const float curParam = RayAxisParam(ray, m_DragStartHit, m_DragAxis);
            const float delta = curParam - m_DragStartAxisParam;
            const bool snap = m_Info.ctrlDown || m_Info.isSnapping;

            inOutOverlay.Clear();
            inOutOverlay.active = true;
            inOutOverlay.snapping = snap;
            inOutOverlay.symmetric = m_Info.altDown;
            inOutOverlay.primaryAnchorScreen = m_Info.mousePos;
            inOutOverlay.currentPosition = origin;
            inOutOverlay.accentColor = glm::vec4(1.0f, 0.78f, 0.22f, 1.0f);

            switch (m_ActiveKind)
            {
            case ActiveKind::Camera:
                if (entity.HasComponent<CameraComponent>())
                {
                    auto &cc = entity.GetComponent<CameraComponent>();
                    const float frustumDist = std::clamp(std::max(m_StartCamera.camera.nearPlane + 1.2f, 2.8f), 1.5f, std::min(m_StartCamera.camera.farPlane, 8.0f));
                    float aspect = m_StartCamera.camera.GetAspectRatioValue();
                    if (aspect <= 0.01f)
                    {
                        const glm::uvec2 vp = m_StartCamera.camera.GetViewportSize();
                        aspect = (vp.x > 0 && vp.y > 0) ? (static_cast<float>(vp.x) / static_cast<float>(vp.y)) : (16.0f / 9.0f);
                    }
                    if (cc.camera.projectionType == ProjectionType::Orthographic)
                    {
                        float startHalf = std::max(m_StartCamera.camera.orthoSize * 0.5f, 0.05f);
                        float dHalf = (m_ActiveSubParam == 0) ? (delta / std::max(aspect, 0.1f)) : (m_ActiveSubParam == 1 ? delta : -delta * 0.5f);
                        float nextSize = SnapVal(std::clamp((startHalf + dHalf) * 2.0f, 0.1f, 500.0f), 0.25f, snap);
                        cc.camera.orthoSize = nextSize;
                        inOutOverlay.titleText = "Camera Orthographic";
                        inOutOverlay.primaryText = "Ortho Size: " + Fmt(nextSize, 2) + "m";
                        inOutOverlay.secondaryText = "dSize: " + Fmt(nextSize - m_StartCamera.camera.orthoSize, 2) + "m";
                    }
                    else
                    {
                        if (m_ActiveSubParam == 2 && m_Info.shiftDown)
                        {
                            cc.camera.farPlane = std::clamp(m_StartCamera.camera.farPlane + delta * 10.0f, cc.camera.nearPlane + 1.0f, 20000.0f);
                            inOutOverlay.titleText = "Camera Far Clip";
                            inOutOverlay.primaryText = "Far: " + Fmt(cc.camera.farPlane, 1) + "m";
                        }
                        else if (m_ActiveSubParam == 2 && m_Info.altDown)
                        {
                            cc.camera.nearPlane = std::clamp(m_StartCamera.camera.nearPlane + delta * 0.25f, 0.001f, cc.camera.farPlane - 0.5f);
                            inOutOverlay.titleText = "Camera Near Clip";
                            inOutOverlay.primaryText = "Near: " + Fmt(cc.camera.nearPlane, 3) + "m";
                        }
                        else
                        {
                            const float startHalfH = frustumDist * std::tan(glm::radians(glm::clamp(m_StartCamera.camera.fov, 5.0f, 170.0f)) * 0.5f);
                            const float dHalfH = (m_ActiveSubParam == 0) ? (delta / std::max(aspect, 0.1f)) : (m_ActiveSubParam == 1 ? delta : -delta * 0.65f);
                            const float nextHalfH = std::max(0.05f, startHalfH + dHalfH);
                            const float nextFov = SnapVal(std::clamp(glm::degrees(2.0f * std::atan(nextHalfH / frustumDist)), 5.0f, 170.0f), 1.0f, snap);
                            cc.camera.fov = nextFov;
                            inOutOverlay.titleText = "Camera Perspective";
                            inOutOverlay.primaryText = "FOV: " + Fmt(nextFov, 1) + " deg";
                            inOutOverlay.secondaryText = "dFOV: " + Fmt(nextFov - m_StartCamera.camera.fov, 1) + " deg | Near " + Fmt(cc.camera.nearPlane, 2) + " | Far " + Fmt(cc.camera.farPlane, 0);
                        }
                    }
                    const glm::uvec2 vp = cc.camera.GetViewportSize();
                    cc.camera.UpdateProjection(vp.x > 0 ? vp.x : 1280, vp.y > 0 ? vp.y : 720);
                    cc.dirty = true;
                }
                break;

            case ActiveKind::SpotLight:
                if (entity.HasComponent<SpotLightComponent>())
                {
                    auto &sl = entity.GetComponent<SpotLightComponent>();
                    const float vizDist = std::max(m_StartSpotLight.range, 0.2f);
                    if (m_ActiveSubParam == 0)
                    {
                        sl.range = SnapVal(std::clamp(m_StartSpotLight.range + delta, 0.2f, 500.0f), 0.25f, snap);
                        inOutOverlay.titleText = "Spot Light Range";
                        inOutOverlay.primaryText = "Range: " + Fmt(sl.range, 2) + "m";
                        inOutOverlay.secondaryText = "dRange: " + Fmt(sl.range - m_StartSpotLight.range, 2) + "m";
                    }
                    else if (m_ActiveSubParam == 1)
                    {
                        const float startR = vizDist * std::tan(glm::radians(glm::clamp(m_StartSpotLight.outerConeAngle, 1.0f, 89.0f)));
                        const float nextR = std::max(0.05f, startR + delta);
                        sl.outerConeAngle = SnapVal(std::clamp(glm::degrees(std::atan(nextR / vizDist)), std::max(sl.innerConeAngle, 1.0f), 89.0f), 1.0f, snap);
                        inOutOverlay.titleText = "Spot Light Outer Cone";
                        inOutOverlay.primaryText = "Outer: " + Fmt(sl.outerConeAngle, 1) + " deg";
                        inOutOverlay.secondaryText = "Inner: " + Fmt(sl.innerConeAngle, 1) + " | Range: " + Fmt(sl.range, 1) + "m";
                    }
                    else
                    {
                        const float innerDist = vizDist * 0.75f;
                        const float startR = innerDist * std::tan(glm::radians(glm::clamp(m_StartSpotLight.innerConeAngle, 0.5f, m_StartSpotLight.outerConeAngle)));
                        const float nextR = std::max(0.01f, startR + delta);
                        sl.innerConeAngle = SnapVal(std::clamp(glm::degrees(std::atan(nextR / innerDist)), 0.5f, sl.outerConeAngle), 1.0f, snap);
                        inOutOverlay.titleText = "Spot Light Inner Cone";
                        inOutOverlay.primaryText = "Inner: " + Fmt(sl.innerConeAngle, 1) + " deg";
                        inOutOverlay.secondaryText = "Outer: " + Fmt(sl.outerConeAngle, 1) + " | Range: " + Fmt(sl.range, 1) + "m";
                    }
                }
                break;

            case ActiveKind::PointLight:
                if (entity.HasComponent<PointLightComponent>())
                {
                    auto &pl = entity.GetComponent<PointLightComponent>();
                    pl.range = SnapVal(std::clamp(m_StartPointLight.range + delta, 0.1f, 500.0f), 0.25f, snap);
                    inOutOverlay.titleText = "Point Light Range";
                    inOutOverlay.primaryText = "Range: " + Fmt(pl.range, 2) + "m";
                    inOutOverlay.secondaryText = "dRange: " + Fmt(pl.range - m_StartPointLight.range, 2) + "m";
                }
                break;

            case ActiveKind::PointLight2D:
                if (entity.HasComponent<PointLight2DComponent>())
                {
                    auto &pl = entity.GetComponent<PointLight2DComponent>();
                    pl.radius = SnapVal(std::clamp(m_StartPointLight2D.radius + delta, 0.1f, 200.0f), 0.25f, snap);
                    inOutOverlay.titleText = "Point Light 2D";
                    inOutOverlay.primaryText = "Radius: " + Fmt(pl.radius, 2) + "m";
                }
                break;

            case ActiveKind::DirectionalLight:
            {
                glm::vec3 hitPt = m_DragStartHit;
                const glm::vec3 camLook = SafeNorm(-glm::vec3(glm::inverse(m_Info.cameraView)[2]), glm::vec3(0, 0, -1));
                if (RayPlaneHit(ray, m_DragStartHit, -camLook, hitPt))
                {
                    const glm::vec3 desiredFwd = SafeNorm(hitPt - origin, axisZ);
                    const glm::vec3 upRef = (std::abs(desiredFwd.y) > 0.98f) ? glm::vec3(0, 0, 1) : glm::vec3(0, 1, 0);
                    const glm::vec3 right = SafeNorm(glm::cross(upRef, desiredFwd), glm::vec3(1, 0, 0));
                    const glm::vec3 up = glm::cross(desiredFwd, right);
                    glm::quat worldRot = glm::quat_cast(glm::mat3(right, up, desiredFwd));
                    glm::quat parentRot(1.0f, 0.0f, 0.0f, 0.0f);
                    if (const ignite::UUID pid = entity.GetParentUUID(); pid != ignite::UUID(0))
                    {
                        if (Entity pe = SceneManager::GetEntity(scene, pid); pe.IsValid() && pe.HasComponent<TransformComponent>())
                            parentRot = pe.GetComponent<TransformComponent>().world.rotation;
                    }
                    tr.local.rotation = glm::normalize(glm::inverse(parentRot) * worldRot);
                    tr.dirty = true;
                    const glm::vec3 euler = glm::degrees(glm::eulerAngles(tr.local.rotation));
                    inOutOverlay.titleText = "Directional Light Aim";
                    inOutOverlay.primaryText = "Pitch " + Fmt(euler.x, 1) + "  Yaw " + Fmt(euler.y, 1);
                }
                break;
            }

            case ActiveKind::BoxCollider:
                if (entity.HasComponent<BoxColliderComponent>())
                {
                    auto &bc = entity.GetComponent<BoxColliderComponent>();
                    const int k = m_ActiveSubParam;
                    const float ws = std::max(std::abs(scale[k]), 1e-4f);
                    const float localDelta = delta / ws;
                    if (m_Info.altDown)
                    {
                        bc.scale[k] = std::max(0.05f, SnapVal(m_StartBox.scale[k] + localDelta, 0.05f, snap));
                    }
                    else
                    {
                        const float dHalf = std::max(0.05f - m_StartBox.scale[k], localDelta * 0.5f);
                        bc.scale[k] = std::max(0.05f, m_StartBox.scale[k] + dHalf);
                        bc.center[k] = m_StartBox.center[k] + static_cast<float>(m_ActiveSign) * dHalf;
                    }
                    bc.dirty = true;
                    inOutOverlay.accentColor = glm::vec4(0.18f, 0.98f, 0.65f, 1.0f);
                    inOutOverlay.titleText = "Box Collider Bounds";
                    inOutOverlay.primaryText = "Half (" + Fmt(bc.scale.x, 2) + ", " + Fmt(bc.scale.y, 2) + ", " + Fmt(bc.scale.z, 2) + ")";
                    inOutOverlay.secondaryText = "Center (" + Fmt(bc.center.x, 2) + ", " + Fmt(bc.center.y, 2) + ", " + Fmt(bc.center.z, 2) + ")";
                }
                break;

            case ActiveKind::PlaneCollider:
                if (entity.HasComponent<PlaneColliderComponent>())
                {
                    auto &pc = entity.GetComponent<PlaneColliderComponent>();
                    const int k = m_ActiveSubParam;
                    const float ws = std::max(std::abs(scale[k]), 1e-4f);
                    const float localDelta = delta / ws;
                    if (m_Info.altDown)
                        pc.scale[k] = std::max(0.1f, m_StartPlane.scale[k] + localDelta * 2.0f);
                    else
                    {
                        const float nextS = std::max(0.1f, m_StartPlane.scale[k] + localDelta);
                        const float diff = nextS - m_StartPlane.scale[k];
                        pc.scale[k] = nextS;
                        pc.center[k] = m_StartPlane.center[k] + static_cast<float>(m_ActiveSign) * diff * 0.5f;
                    }
                    pc.dirty = true;
                    inOutOverlay.accentColor = glm::vec4(0.18f, 0.98f, 0.65f, 1.0f);
                    inOutOverlay.titleText = "Plane Collider Bounds";
                    inOutOverlay.primaryText = "Size (" + Fmt(pc.scale.x, 2) + ", " + Fmt(pc.scale.z, 2) + ")";
                }
                break;

            case ActiveKind::SphereCollider:
                if (entity.HasComponent<SphereColliderComponent>())
                {
                    auto &sc = entity.GetComponent<SphereColliderComponent>();
                    const float maxS = std::max(glm::compMax(glm::abs(scale)), 1e-4f);
                    sc.radius = std::max(0.05f, SnapVal(m_StartSphere.radius + delta / maxS, 0.05f, snap));
                    sc.dirty = true;
                    inOutOverlay.accentColor = glm::vec4(0.18f, 0.98f, 0.65f, 1.0f);
                    inOutOverlay.titleText = "Sphere Collider Bounds";
                    inOutOverlay.primaryText = "Radius: " + Fmt(sc.radius, 2) + "m";
                }
                break;

            case ActiveKind::CapsuleCollider:
                if (entity.HasComponent<CapsuleColliderComponent>())
                {
                    auto &cc = entity.GetComponent<CapsuleColliderComponent>();
                    const float maxS = std::max(glm::compMax(glm::abs(scale)), 1e-4f);
                    if (m_ActiveSubParam == 0)
                    {
                        const float dLocal = delta / maxS;
                        if (m_Info.altDown)
                            cc.height = std::max(cc.radius * 2.0f + 0.01f, m_StartCapsule.height + dLocal * 2.0f);
                        else
                        {
                            const float nextH = std::max(cc.radius * 2.0f + 0.01f, m_StartCapsule.height + dLocal);
                            cc.center.y = m_StartCapsule.center.y + static_cast<float>(m_ActiveSign) * (nextH - m_StartCapsule.height) * 0.5f;
                            cc.height = nextH;
                        }
                    }
                    else
                    {
                        cc.radius = std::max(0.05f, m_StartCapsule.radius + delta / maxS);
                        cc.height = std::max(cc.height, cc.radius * 2.0f + 0.01f);
                    }
                    cc.dirty = true;
                    inOutOverlay.accentColor = glm::vec4(0.18f, 0.98f, 0.65f, 1.0f);
                    inOutOverlay.titleText = "Capsule Collider Bounds";
                    inOutOverlay.primaryText = "R: " + Fmt(cc.radius, 2) + "m  H: " + Fmt(cc.height, 2) + "m";
                }
                break;

            case ActiveKind::CharacterController:
                if (entity.HasComponent<CharacterControllerComponent>())
                {
                    auto &cc = entity.GetComponent<CharacterControllerComponent>();
                    const float maxS = std::max(glm::compMax(glm::abs(scale)), 1e-4f);
                    if (m_ActiveSubParam == 0)
                    {
                        const float dLocal = delta / maxS;
                        const float nextH = std::max(cc.radius * 2.0f + 0.01f, m_StartCharacter.height + (m_Info.altDown ? dLocal * 2.0f : dLocal));
                        if (!m_Info.altDown)
                            cc.center.y = m_StartCharacter.center.y + static_cast<float>(m_ActiveSign) * (nextH - m_StartCharacter.height) * 0.5f;
                        cc.height = nextH;
                    }
                    else
                    {
                        cc.radius = std::max(0.05f, m_StartCharacter.radius + delta / maxS);
                        cc.height = std::max(cc.height, cc.radius * 2.0f + 0.01f);
                    }
                    cc.dirty = true;
                    inOutOverlay.accentColor = glm::vec4(0.18f, 0.98f, 0.65f, 1.0f);
                    inOutOverlay.titleText = "Character Controller Bounds";
                    inOutOverlay.primaryText = "R: " + Fmt(cc.radius, 2) + "m  H: " + Fmt(cc.height, 2) + "m";
                }
                break;

            case ActiveKind::BoxCollider2D:
                if (entity.HasComponent<BoxCollider2DComponent>())
                {
                    auto &b2 = entity.GetComponent<BoxCollider2DComponent>();
                    const int k = m_ActiveSubParam;
                    const float ws = std::max(std::abs(scale[k]), 1e-4f);
                    const float localDelta = delta / ws;
                    if (m_Info.altDown)
                        b2.size[k] = std::max(0.05f, m_StartBox2D.size[k] + localDelta);
                    else
                    {
                        const float dHalf = std::max(0.05f - m_StartBox2D.size[k], localDelta * 0.5f);
                        b2.size[k] = std::max(0.05f, m_StartBox2D.size[k] + dHalf);
                        b2.offset[k] = m_StartBox2D.offset[k] + static_cast<float>(m_ActiveSign) * dHalf;
                    }
                    b2.dirty = true;
                    inOutOverlay.accentColor = glm::vec4(0.18f, 0.98f, 0.65f, 1.0f);
                    inOutOverlay.titleText = "Box Collider 2D Bounds";
                    inOutOverlay.primaryText = "Half (" + Fmt(b2.size.x, 2) + ", " + Fmt(b2.size.y, 2) + ")";
                }
                break;

            case ActiveKind::CircleCollider2D:
                if (entity.HasComponent<CircleCollider2DComponent>())
                {
                    auto &c2 = entity.GetComponent<CircleCollider2DComponent>();
                    const float maxS = std::max(std::max(std::abs(scale.x), std::abs(scale.y)), 1e-4f);
                    c2.radius = std::max(0.05f, m_StartCircle2D.radius + delta / maxS);
                    c2.dirty = true;
                    inOutOverlay.accentColor = glm::vec4(0.18f, 0.98f, 0.65f, 1.0f);
                    inOutOverlay.titleText = "Circle Collider 2D Bounds";
                    inOutOverlay.primaryText = "Radius: " + Fmt(c2.radius, 2) + "m";
                }
                break;

            default:
                break;
            }
        }

        EmitHandlePrimitives(handles, inOutDrawList);
        m_PrevMouseDown = m_Info.mouseDown;
        return m_IsManipulating;
    }
}
