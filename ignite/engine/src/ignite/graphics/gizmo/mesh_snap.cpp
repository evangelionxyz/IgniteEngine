// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"
#include "mesh_snap.hpp"

#include "ignite/asset/asset_manager.hpp"
#include "ignite/core/command.hpp"
#include "ignite/graphics/objects/mesh.hpp"
#include "ignite/scene/component_property_command.hpp"
#include "ignite/scene/entity.hpp"
#include "ignite/scene/scene.hpp"
#include "ignite/scene/scene_manager.hpp"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtx/norm.hpp>
#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <unordered_set>

namespace ignite
{
    namespace
    {
        constexpr size_t kMaxSnapVertices = 8192;
        constexpr size_t kMaxSnapEdges = 16384;

        glm::vec3 SafeNormSnap(const glm::vec3 &v, const glm::vec3 &fb)
        {
            const float l2 = glm::dot(v, v);
            return l2 > 1e-10f ? (v * glm::inversesqrt(l2)) : fb;
        }

        glm::mat4 MakeSegMatrix(const glm::vec3 &a, const glm::vec3 &b, float radius)
        {
            const glm::vec3 d = b - a;
            const float len = glm::length(d);
            if (len <= 1e-5f)
                return glm::translate(glm::mat4(1.0f), a) * glm::scale(glm::mat4(1.0f), glm::vec3(radius, 1e-5f, radius));
            const glm::vec3 y = d / len;
            const glm::vec3 ref = (std::abs(y.y) < 0.99f) ? glm::vec3(0, 1, 0) : glm::vec3(1, 0, 0);
            const glm::vec3 x = SafeNormSnap(glm::cross(ref, y), glm::vec3(1, 0, 0));
            const glm::vec3 z = SafeNormSnap(glm::cross(x, y), glm::vec3(0, 0, 1));
            glm::mat4 m(1.0f);
            m[0] = glm::vec4(x * radius, 0.0f);
            m[1] = glm::vec4(y * len, 0.0f);
            m[2] = glm::vec4(z * radius, 0.0f);
            m[3] = glm::vec4(a, 1.0f);
            return m;
        }

        void EmitMarker(GizmoDrawList &dl, const glm::vec3 &pos, float size, GizmoMeshType type, const glm::vec4 &col)
        {
            GizmoPrimitiveInstance inst;
            inst.meshType = type;
            inst.worldMatrix = glm::translate(glm::mat4(1.0f), pos) * glm::scale(glm::mat4(1.0f), glm::vec3(size));
            inst.color = col;
            inst.hoverFactor = 1.0f;
            inst.shadingMode = 1;
            inst.translucent = false;
            dl.opaqueInstances.push_back(inst);
        }

        void EmitSeg(GizmoDrawList &dl, const glm::vec3 &a, const glm::vec3 &b, float radius, const glm::vec4 &col)
        {
            if (glm::distance2(a, b) <= 1e-8f)
                return;
            GizmoPrimitiveInstance inst;
            inst.meshType = GizmoMeshType::Cylinder;
            inst.worldMatrix = MakeSegMatrix(a, b, radius);
            inst.color = col;
            inst.hoverFactor = 0.8f;
            inst.shadingMode = 1;
            inst.translucent = (col.a < 0.99f);
            if (inst.translucent)
                dl.translucentInstances.push_back(inst);
            else
                dl.opaqueInstances.push_back(inst);
        }

        float ClosestPointOnSegment2D(const glm::vec2 &p, const glm::vec2 &a, const glm::vec2 &b, float &outT)
        {
            const glm::vec2 ab = b - a;
            const float lenSq = glm::dot(ab, ab);
            if (lenSq <= 1e-6f)
            {
                outT = 0.0f;
                return glm::distance(p, a);
            }
            outT = glm::clamp(glm::dot(p - a, ab) / lenSq, 0.0f, 1.0f);
            return glm::distance(p, a + ab * outT);
        }

        template<typename MeshT>
        void ExtractMeshSnapGeometry(const Ref<MeshT> &mesh, std::vector<glm::vec3> &outVerts, std::vector<std::pair<uint32_t, uint32_t>> &outEdges)
        {
            if (!mesh)
                return;

            std::unordered_set<uint64_t> edgeSet;
            for (const auto &mi : mesh->GetMeshInstances())
            {
                if (!mi || !mi->GetPrimitive())
                    continue;
                const auto &verts = mi->GetPrimitive()->vertices;
                const auto &indices = mi->GetPrimitive()->indices;
                if (verts.empty())
                    continue;

                const uint32_t baseOffset = static_cast<uint32_t>(outVerts.size());
                const size_t stride = (verts.size() > kMaxSnapVertices) ? std::max<size_t>(1, verts.size() / kMaxSnapVertices) : 1;

                if (stride == 1 && outVerts.size() + verts.size() <= kMaxSnapVertices * 2)
                {
                    for (const auto &v : verts)
                        outVerts.push_back(glm::vec3(mi->global * glm::vec4(v.position, 1.0f)));

                    if (outEdges.size() < kMaxSnapEdges)
                    {
                        for (size_t i = 0; i + 2 < indices.size() && outEdges.size() < kMaxSnapEdges; i += 3)
                        {
                            const uint32_t tri[3] = {
                                baseOffset + indices[i + 0],
                                baseOffset + indices[i + 1],
                                baseOffset + indices[i + 2]
                            };
                            for (int e = 0; e < 3; ++e)
                            {
                                uint32_t a = tri[e];
                                uint32_t b = tri[(e + 1) % 3];
                                if (a >= outVerts.size() || b >= outVerts.size() || a == b)
                                    continue;
                                if (a > b) std::swap(a, b);
                                const uint64_t key = (static_cast<uint64_t>(a) << 32) | static_cast<uint64_t>(b);
                                if (edgeSet.insert(key).second)
                                    outEdges.emplace_back(a, b);
                            }
                        }
                    }
                }
                else
                {
                    for (size_t i = 0; i < verts.size() && outVerts.size() < kMaxSnapVertices; i += stride)
                        outVerts.push_back(glm::vec3(mi->global * glm::vec4(verts[i].position, 1.0f)));
                }
            }
        }
    }

    void MeshSnapTool::SetInfo(const GizmoInfo &info)
    {
        m_Info = info;
    }

    void MeshSnapTool::ResetInteraction()
    {
        m_IsDragging = false;
        m_HasHoveredSource = false;
        m_PrevMouseDown = false;
        m_ActiveEntityUUID = ignite::UUID(0);
        m_LastTarget = {};
    }

    void MeshSnapTool::ResolveInputState()
    {
        if (!m_Info.hasExplicitInput && ImGui::GetCurrentContext() != nullptr)
        {
            const ImGuiIO &io = ImGui::GetIO();
            m_Info.mousePos = glm::vec2(io.MousePos.x, io.MousePos.y);
            m_Info.mouseDown = ImGui::IsMouseDown(ImGuiMouseButton_Left);
            m_Info.mouseClicked = ImGui::IsMouseClicked(ImGuiMouseButton_Left);
            m_Info.mouseReleased = ImGui::IsMouseReleased(ImGuiMouseButton_Left);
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

    bool MeshSnapTool::ProjectToScreen(const glm::vec3 &worldPos, glm::vec2 &outScreen) const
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

    float MeshSnapTool::ComputeWorldPerPixel(const glm::vec3 &worldPos) const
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

    MeshSnapTool::CachedMeshGeom MeshSnapTool::BuildFallbackBoxGeometry(const AABB &aabb)
    {
        CachedMeshGeom geom;
        const glm::vec3 mn = aabb.min;
        const glm::vec3 mx = aabb.max;
        geom.vertices = {
            { mn.x, mn.y, mn.z }, { mx.x, mn.y, mn.z }, { mx.x, mx.y, mn.z }, { mn.x, mx.y, mn.z },
            { mn.x, mn.y, mx.z }, { mx.x, mn.y, mx.z }, { mx.x, mx.y, mx.z }, { mn.x, mx.y, mx.z }
        };
        geom.edges = {
            {0,1},{1,2},{2,3},{3,0},
            {4,5},{5,6},{6,7},{7,4},
            {0,4},{1,5},{2,6},{3,7}
        };
        geom.sourceVertexCount = 8;
        return geom;
    }

    const MeshSnapTool::CachedMeshGeom &MeshSnapTool::GetOrBuildGeometry(Entity entity, const AABB &fallbackLocalAABB)
    {
        uint64_t cacheKey = static_cast<uint64_t>(entity.GetUUID());
        AssetManager *am = AssetManager::GetInstance();
        if (am && entity.HasComponent<StaticMeshComponent>())
            cacheKey = static_cast<uint64_t>(entity.GetComponent<StaticMeshComponent>().handle) ^ 0x100000000ULL;
        else if (am && entity.HasComponent<SkeletalMeshComponent>())
            cacheKey = static_cast<uint64_t>(entity.GetComponent<SkeletalMeshComponent>().handle) ^ 0x200000000ULL;

        auto it = m_MeshCache.find(cacheKey);
        if (it != m_MeshCache.end() && !it->second.vertices.empty())
            return it->second;

        CachedMeshGeom geom;
        if (am && entity.HasComponent<StaticMeshComponent>())
        {
            const auto &smc = entity.GetComponent<StaticMeshComponent>();
            if (smc.handle != AssetHandle(0))
            {
                if (Ref<StaticMesh> mesh = am->GetAsset<StaticMesh>(smc.handle))
                    ExtractMeshSnapGeometry(mesh, geom.vertices, geom.edges);
            }
        }
        else if (am && entity.HasComponent<SkeletalMeshComponent>())
        {
            const auto &skc = entity.GetComponent<SkeletalMeshComponent>();
            if (skc.handle != AssetHandle(0))
            {
                if (Ref<SkeletalMesh> mesh = am->GetAsset<SkeletalMesh>(skc.handle))
                    ExtractMeshSnapGeometry(mesh, geom.vertices, geom.edges);
            }
        }

        if (geom.vertices.empty())
        {
            AABB box = (glm::length(fallbackLocalAABB.GetSize()) > 1e-4f)
                ? fallbackLocalAABB
                : AABB(glm::vec3(0.0f), glm::vec3(1.0f));
            geom = BuildFallbackBoxGeometry(box);
        }
        else
        {
            geom.sourceVertexCount = geom.vertices.size();
        }

        return m_MeshCache.emplace(cacheKey, std::move(geom)).first->second;
    }

    MeshSnapTool::SnapCandidate MeshSnapTool::FindNearestOnEntity(Entity entity, const glm::vec2 &cursorPx, float maxVertexPx, float maxEdgePx, const AABB &fallbackLocalAABB)
    {
        SnapCandidate best;
        if (!entity.IsValid() || !entity.HasComponent<TransformComponent>())
            return best;

        const glm::mat4 worldMat = entity.GetComponent<TransformComponent>().world.GetMatrix();
        const CachedMeshGeom &geom = GetOrBuildGeometry(entity, fallbackLocalAABB);

        // Vertices take slight priority over edges for crisp corner snapping
        float bestVertDist = maxVertexPx;
        for (const glm::vec3 &lv : geom.vertices)
        {
            const glm::vec3 wv = glm::vec3(worldMat * glm::vec4(lv, 1.0f));
            glm::vec2 sp;
            if (!ProjectToScreen(wv, sp))
                continue;
            const float d = glm::distance(cursorPx, sp);
            if (d < bestVertDist)
            {
                bestVertDist = d;
                best.valid = true;
                best.isEdge = false;
                best.localPoint = lv;
                best.worldPoint = wv;
                best.screenDist = d;
                best.entityUUID = entity.GetUUID();
                best.entityName = entity.GetName();
            }
        }

        if (best.valid && best.screenDist <= maxVertexPx * 0.72f)
            return best;

        float bestEdgeDist = maxEdgePx;
        for (const auto &[ia, ib] : geom.edges)
        {
            const glm::vec3 wa = glm::vec3(worldMat * glm::vec4(geom.vertices[ia], 1.0f));
            const glm::vec3 wb = glm::vec3(worldMat * glm::vec4(geom.vertices[ib], 1.0f));
            glm::vec2 sa, sb;
            if (!ProjectToScreen(wa, sa) || !ProjectToScreen(wb, sb))
                continue;
            float t = 0.0f;
            const float d = ClosestPointOnSegment2D(cursorPx, sa, sb, t);
            // Snap slightly magnetically to edge midpoint when close to 0.5
            if (std::abs(t - 0.5f) < 0.08f)
                t = 0.5f;
            if (d < bestEdgeDist && (!best.valid || d + 2.0f < best.screenDist))
            {
                bestEdgeDist = d;
                best.valid = true;
                best.isEdge = true;
                best.localPoint = glm::mix(geom.vertices[ia], geom.vertices[ib], t);
                best.worldPoint = glm::mix(wa, wb, t);
                best.edgeWorldA = wa;
                best.edgeWorldB = wb;
                best.screenDist = d;
                best.entityUUID = entity.GetUUID();
                best.entityName = entity.GetName();
            }
        }
        return best;
    }

    bool MeshSnapTool::Manipulate(Scene *scene, Entity selectedEntity, GizmoDrawList &inOutDrawList, Gizmo::GizmoOverlayInfo &inOutOverlay)
    {
        if (!IsEnabled() || !scene || !selectedEntity.IsValid() || !selectedEntity.HasComponent<TransformComponent>())
        {
            if (m_IsDragging)
                ResetInteraction();
            m_HasHoveredSource = false;
            return false;
        }

        ResolveInputState();
        const glm::vec4 kSourceCol(0.18f, 0.90f, 1.0f, 1.0f);
        const glm::vec4 kTargetCol(0.25f, 1.0f, 0.45f, 1.0f);
        const glm::vec4 kGuideCol(1.0f, 0.85f, 0.15f, 0.95f);

        auto getFallbackAABB = [](Entity e) -> AABB
        {
            if (e.HasComponent<StaticMeshComponent>())
            {
                const auto &s = e.GetComponent<StaticMeshComponent>();
                if (glm::length(s.worldAABB.GetSize()) > 1e-4f)
                {
                    const glm::mat4 inv = glm::inverse(e.GetComponent<TransformComponent>().world.GetMatrix());
                    return s.worldAABB.Transform(inv);
                }
            }
            return AABB(glm::vec3(0.0f), glm::vec3(1.0f));
        };

        auto &tr = selectedEntity.GetComponent<TransformComponent>();

        if (!m_IsDragging)
        {
            SnapCandidate src = FindNearestOnEntity(selectedEntity, m_Info.mousePos, 22.0f, 16.0f, getFallbackAABB(selectedEntity));
            m_HasHoveredSource = src.valid;
            if (src.valid)
            {
                const float wpp = ComputeWorldPerPixel(src.worldPoint);
                if (src.isEdge)
                    EmitSeg(inOutDrawList, src.edgeWorldA, src.edgeWorldB, std::max(wpp * 2.0f, 0.006f), kSourceCol);
                EmitMarker(inOutDrawList, src.worldPoint, std::max(wpp * 7.5f, 0.02f),
                    src.isEdge ? GizmoMeshType::Octahedron : GizmoMeshType::Cube, kSourceCol);

                if (m_Info.mouseClicked)
                {
                    m_IsDragging = true;
                    m_ActiveEntityUUID = selectedEntity.GetUUID();
                    m_SourceLocalPoint = src.localPoint;
                    m_SourceIsEdge = src.isEdge;
                    m_DragStartSourceWorld = src.worldPoint;
                    m_DragStartTransform = tr;
                    m_LastTarget = {};
                }
            }
            m_PrevMouseDown = m_Info.mouseDown;
            return m_IsDragging;
        }

        // Release -> commit undo
        if (!m_Info.mouseDown || m_Info.mouseReleased || selectedEntity.GetUUID() != m_ActiveEntityUUID)
        {
            if (scene && selectedEntity.IsValid())
            {
                CommandManager::AddCommand(CreateScope<ComponentPropertyCommand<TransformComponent>>(
                    scene, selectedEntity.GetUUID(), m_DragStartTransform, tr));
            }
            ResetInteraction();
            return false;
        }

        // Find best target vertex/edge across OTHER visible scene entities
        SnapCandidate bestTarget;
        bestTarget.screenDist = 1e9f;

        auto isSelfOrChild = [&](Entity candidate) -> bool
        {
            ignite::UUID cur = candidate.GetUUID();
            for (int depth = 0; depth < 64 && cur != ignite::UUID(0); ++depth)
            {
                if (cur == selectedEntity.GetUUID())
                    return true;
                Entity ce = SceneManager::GetEntity(scene, cur);
                if (!ce.IsValid()) break;
                cur = ce.GetParentUUID();
            }
            return false;
        };

        auto testCandidate = [&](entt::entity e)
        {
            Entity candidate(e, scene);
            if (!candidate.IsValid() || !candidate.HasComponent<TransformComponent>() || isSelfOrChild(candidate))
                return;
            if (const auto *rc = scene->registry->try_get<RenderingComponent>(e); rc && !rc->visible)
                return;
            if (const auto *id = scene->registry->try_get<IDComponent>(e); id && id->IsInType(EntityType_Folder))
                return;

            // Broadphase via world AABB screen projection when available
            if (const auto *smc = scene->registry->try_get<StaticMeshComponent>(e))
            {
                if (glm::length(smc->worldAABB.GetSize()) > 1e-4f)
                {
                    glm::vec2 mn(1e9f), mx(-1e9f);
                    bool anyProj = false;
                    for (int c = 0; c < 8; ++c)
                    {
                        const glm::vec3 pt(
                            (c & 1) ? smc->worldAABB.max.x : smc->worldAABB.min.x,
                            (c & 2) ? smc->worldAABB.max.y : smc->worldAABB.min.y,
                            (c & 4) ? smc->worldAABB.max.z : smc->worldAABB.min.z);
                        glm::vec2 sp;
                        if (ProjectToScreen(pt, sp))
                        {
                            mn = glm::min(mn, sp);
                            mx = glm::max(mx, sp);
                            anyProj = true;
                        }
                    }
                    if (anyProj)
                    {
                        const float pad = 40.0f;
                        if (m_Info.mousePos.x < mn.x - pad || m_Info.mousePos.x > mx.x + pad
                            || m_Info.mousePos.y < mn.y - pad || m_Info.mousePos.y > mx.y + pad)
                            return;
                    }
                }
            }

            SnapCandidate cand = FindNearestOnEntity(candidate, m_Info.mousePos, 28.0f, 22.0f, getFallbackAABB(candidate));
            if (cand.valid && cand.screenDist < bestTarget.screenDist)
                bestTarget = cand;
        };

        for (entt::entity e : scene->registry->view<TransformComponent, StaticMeshComponent>())
            testCandidate(e);
        for (entt::entity e : scene->registry->view<TransformComponent, SkeletalMeshComponent>())
            testCandidate(e);

        const glm::vec3 curSourceWorld = glm::vec3(tr.world.GetMatrix() * glm::vec4(m_SourceLocalPoint, 1.0f));
        glm::vec3 snappedSourceWorld = curSourceWorld;

        if (bestTarget.valid)
        {
            const glm::vec3 worldDelta = bestTarget.worldPoint - curSourceWorld;
            glm::vec3 localDelta = worldDelta;
            if (const ignite::UUID pid = selectedEntity.GetParentUUID(); pid != ignite::UUID(0))
            {
                if (Entity pe = SceneManager::GetEntity(scene, pid); pe.IsValid() && pe.HasComponent<TransformComponent>())
                {
                    const glm::mat4 invParent = glm::inverse(pe.GetComponent<TransformComponent>().world.GetMatrix());
                    localDelta = glm::vec3(invParent * glm::vec4(worldDelta, 0.0f));
                }
            }
            tr.local.translation += localDelta;
            tr.world.translation += worldDelta;
            tr.dirty = true;
            snappedSourceWorld = bestTarget.worldPoint;
            m_LastTarget = bestTarget;
        }

        const float wpp = ComputeWorldPerPixel(snappedSourceWorld);
        EmitMarker(inOutDrawList, m_DragStartSourceWorld, std::max(wpp * 5.0f, 0.015f), GizmoMeshType::Sphere, glm::vec4(0.8f, 0.85f, 0.92f, 0.7f));
        EmitSeg(inOutDrawList, m_DragStartSourceWorld, snappedSourceWorld, std::max(wpp * 1.4f, 0.004f), kGuideCol);
        EmitMarker(inOutDrawList, snappedSourceWorld, std::max(wpp * 8.0f, 0.022f),
            m_SourceIsEdge ? GizmoMeshType::Octahedron : GizmoMeshType::Cube, kSourceCol);

        if (bestTarget.valid)
        {
            if (bestTarget.isEdge)
                EmitSeg(inOutDrawList, bestTarget.edgeWorldA, bestTarget.edgeWorldB, std::max(wpp * 2.2f, 0.006f), kTargetCol);
            EmitMarker(inOutDrawList, bestTarget.worldPoint, std::max(wpp * 9.0f, 0.025f),
                bestTarget.isEdge ? GizmoMeshType::Octahedron : GizmoMeshType::Sphere, kTargetCol);
        }

        const glm::vec3 totalDelta = snappedSourceWorld - m_DragStartSourceWorld;
        char buf[128];
        std::snprintf(buf, sizeof(buf), "d(%.2f, %.2f, %.2f)  %.2fm", totalDelta.x, totalDelta.y, totalDelta.z, glm::length(totalDelta));
        inOutOverlay.Clear();
        inOutOverlay.active = true;
        inOutOverlay.primaryAnchorScreen = m_Info.mousePos;
        inOutOverlay.currentPosition = snappedSourceWorld;
        inOutOverlay.translationDelta = totalDelta;
        inOutOverlay.worldTranslationDelta = totalDelta;
        inOutOverlay.translationDistance = glm::length(totalDelta);
        inOutOverlay.accentColor = bestTarget.valid ? kTargetCol : kSourceCol;
        inOutOverlay.titleText = (bestTarget.valid ? (bestTarget.isEdge ? "Edge Snap" : "Vertex Snap") : "Mesh Snap");
        inOutOverlay.primaryText = buf;
        inOutOverlay.secondaryText = bestTarget.valid ? ("Target: " + bestTarget.entityName) : "Hover target mesh vertex or edge";

        m_PrevMouseDown = m_Info.mouseDown;
        return true;
    }
}
