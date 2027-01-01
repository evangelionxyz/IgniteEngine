// Copyright (c) 2026 Evangelion Manuhutu

#include "editor_host_layer.h"

#include "ignite/core/input/mouse_event.hpp"
#include "ignite/core/input/key_event.hpp"
#include "ignite/core/input/input_system.hpp"
#include "ignite/core/input/enhanced_input.hpp"
#include "ignite/graphics/vfx/vfx_effect.hpp"
#include "ignite/core/device/device_manager.hpp"
#include "ignite/core/agent_controller.hpp"
#include "ignite/core/application.hpp"
#include "ignite/graphics/window.hpp"
#include "ignite/imgui/imgui_layer.hpp"
#include "ignite/graphics/renderer.hpp"
#include "ignite/scene/entity.hpp"
#include "ignite/scene/scene.hpp"
#include "ignite/graphics/renderer/scene_renderer.hpp"
#include "ignite/scene/scene_manager.hpp"
#include "ignite/asset/asset_worker.hpp"
#include "ignite/asset/asset_manager.hpp"
#include "ignite/graphics/objects/mesh.hpp"
#include "ignite/serializer/scene_serializer.hpp"
#include "ignite/project/project.hpp"
#include "ignite/scene/prefab.hpp"
#include "ignite/core/command.hpp"
#include "ignite/scene/component_property_command.hpp"
#include "ignite/graphics/ui/game_ui_system.hpp"
#include "ignite/graphics/thumbnail_generator.hpp"
#include "ignite/graphics/texture.hpp"
#include "ignite/graphics/bindless_system.hpp"
#include "ignite/graphics/gpu_upload_sync.hpp"
#include "ignite/serializer/binary_serializer.hpp"
#include "ignite/graphics/renderer/asset_scene_renderer.hpp"
#include "ignite/graphics/objects/material.hpp"
#include "ignite/graphics/objects/material_2d.hpp"
#include "ignite/graphics/shader.hpp"
#include "ignite/terrain/terrain.hpp"
#include "ignite/scripting/scriptable_object.hpp"
#include "ignite/scripting/script_engine.hpp"
#include "ignite/scripting/script_class.hpp"
#include "ignite/scripting/csharp_script.hpp"
#include "ignite/scripting/lua/lua_script.hpp"
#include "ignite/scene/sprite_sheet.hpp"
#include "ignite/animation/animation_2d.hpp"
#include "ignite/animation/animator/animator_controller_2d.hpp"
#include "ignite/animation/animator/animator_controller.hpp"
#include "ignite/animation/skeleton.hpp"
#include "ignite/animation/skeletal_animation.hpp"
#include "ignite/animation/animation_montage.hpp"
#include "ignite/animation/blend_space.hpp"
#include "ignite/graphics/ui/game_ui_system.hpp"
#include "ignite/graphics/ui/rmlui_preview_session.hpp"
#include "ignite/graphics/ui/widget_canvas.hpp"
#include "ignite/graphics/ui/widget_renderer.hpp"
#include "ignite/net/network_manager.hpp"
#include "ignite/scripting/lua/lua.hpp"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>

#ifndef IMGUI_DEFINE_MATH_OPERATORS
    #define IMGUI_DEFINE_MATH_OPERATORS
#endif

#include <imgui.h>
#include <imgui_internal.h>
#include <glm/glm.hpp>

#include <atomic>
#include <chrono>
#include <cmath>
#include <algorithm>
#include <SDL3/SDL_keyboard.h>
#include <nlohmann/json.hpp>
#include <stb_image_write.h>

namespace ignite
{
    namespace
    {
        std::atomic<uint64_t> s_HostSceneRevision{ 1 };
        bool TryGetHostEntityLocalBounds(Entity entity, AABB &outLocal)
        {
            if (!entity.IsValid())
                return false;

            bool any = false;
            glm::vec3 mn(std::numeric_limits<float>::max());
            glm::vec3 mx(std::numeric_limits<float>::lowest());
            auto expand = [&](const AABB &b)
            {
                mn = glm::min(mn, b.min);
                mx = glm::max(mx, b.max);
                any = true;
            };

            AssetManager *am = AssetManager::GetInstance();
            if (entity.HasComponent<StaticMeshComponent>() && am)
            {
                const auto &smc = entity.GetComponent<StaticMeshComponent>();
                if (smc.handle != AssetHandle(0))
                {
                    if (Ref<StaticMesh> mesh = am->GetAsset<StaticMesh>(smc.handle))
                    {
                        const AABB &aabb = (glm::length(mesh->localAABB.GetSize()) > 1e-4f)
                            ? mesh->localAABB
                            : mesh->CalculateLocalAABB();
                        if (glm::length(aabb.GetSize()) > 1e-4f)
                            expand(aabb);
                    }
                }
            }
            if (entity.HasComponent<SkeletalMeshComponent>() && am)
            {
                const auto &skc = entity.GetComponent<SkeletalMeshComponent>();
                if (skc.handle != AssetHandle(0))
                {
                    if (Ref<SkeletalMesh> mesh = am->GetAsset<SkeletalMesh>(skc.handle))
                    {
                        const AABB &aabb = (glm::length(mesh->localAABB.GetSize()) > 1e-4f)
                            ? mesh->localAABB
                            : mesh->CalculateLocalAABB();
                        if (glm::length(aabb.GetSize()) > 1e-4f)
                            expand(aabb);
                    }
                }
            }
            if (entity.HasComponent<BoxColliderComponent>())
            {
                const auto &bc = entity.GetComponent<BoxColliderComponent>();
                const glm::vec3 half = glm::abs(bc.scale) * 0.5f;
                expand(AABB::FromMinMax(bc.center - half, bc.center + half));
            }
            if (entity.HasComponent<SphereColliderComponent>())
            {
                const auto &sc = entity.GetComponent<SphereColliderComponent>();
                const glm::vec3 ext(std::abs(sc.radius));
                expand(AABB::FromMinMax(sc.center - ext, sc.center + ext));
            }
            if (entity.HasComponent<CapsuleColliderComponent>())
            {
                const auto &cc = entity.GetComponent<CapsuleColliderComponent>();
                const float r = std::abs(cc.radius);
                const float h = std::max(std::abs(cc.height) * 0.5f, r);
                const glm::vec3 ext(r, h, r);
                expand(AABB::FromMinMax(cc.center - ext, cc.center + ext));
            }
            if (entity.HasComponent<Sprite2DComponent>() || entity.HasComponent<Circle2DComponent>() || entity.HasComponent<TextComponent>())
            {
                expand(AABB::FromMinMax(glm::vec3(-0.5f, -0.5f, 0.0f), glm::vec3(0.5f, 0.5f, 0.0f)));
            }

            if (!any)
                return false;

            outLocal = AABB::FromMinMax(mn, mx);
            return true;
        }

        AABB ComputeHostEntityBounds(Entity entity)
        {
            AABB local;
            if (TryGetHostEntityLocalBounds(entity, local))
                return local;
            return AABB(glm::vec3(0.0f), glm::vec3(1.0f));
        }

        void AccumulateEntityWorldBounds(Scene *scene, Entity entity, glm::vec3 &outMin, glm::vec3 &outMax, bool &outHasBounds, int depth = 0)
        {
            if (!scene || !entity.IsValid() || depth > 64 || !entity.HasComponent<TransformComponent>())
                return;

            const glm::mat4 world = entity.GetComponent<TransformComponent>().world.GetMatrix();
            AABB local;
            if (TryGetHostEntityLocalBounds(entity, local))
            {
                for (int corner = 0; corner < 8; ++corner)
                {
                    const glm::vec3 c(
                        (corner & 1) ? local.max.x : local.min.x,
                        (corner & 2) ? local.max.y : local.min.y,
                        (corner & 4) ? local.max.z : local.min.z);
                    const glm::vec3 w = glm::vec3(world * glm::vec4(c, 1.0f));
                    outMin = glm::min(outMin, w);
                    outMax = glm::max(outMax, w);
                    outHasBounds = true;
                }
            }

            if (entity.HasComponent<TerrainComponent>())
            {
                const auto &tc = entity.GetComponent<TerrainComponent>();
                for (const auto &chunk : tc.chunks)
                {
                    if (!chunk.primitive || !chunk.primitive->vertexBuffer || !chunk.primitive->indexBuffer)
                        continue;
                    auto [cmin, cmax] = chunk.bounds.Transform(world);
                    outMin = glm::min(outMin, cmin);
                    outMax = glm::max(outMax, cmax);
                    outHasBounds = true;
                }
            }

            if (entity.HasComponent<IDComponent>())
            {
                const auto &idComp = entity.GetComponent<IDComponent>();
                for (const UUID childId : idComp.children)
                {
                    auto it = scene->entities.find(childId);
                    if (it != scene->entities.end())
                    {
                        AccumulateEntityWorldBounds(scene, Entity(it->second, scene), outMin, outMax, outHasBounds, depth + 1);
                    }
                }
            }
        }

        // World-space bounding sphere of an entity and its hierarchy, derived from local AABBs
        // transformed into world space (not just the entity position).
        bool ComputeHostEntityWorldSphere(Scene *scene, Entity entity, glm::vec3 &outCenter, float &outRadius)
        {
            if (!entity.IsValid() || !entity.HasComponent<TransformComponent>())
                return false;

            const auto &tr = entity.GetComponent<TransformComponent>();
            outCenter = tr.world.translation;
            outRadius = 1.0f;

            glm::vec3 mn(std::numeric_limits<float>::max());
            glm::vec3 mx(std::numeric_limits<float>::lowest());
            bool hasBounds = false;
            AccumulateEntityWorldBounds(scene, entity, mn, mx, hasBounds, 0);
            if (!hasBounds)
                return true;

            outCenter = (mn + mx) * 0.5f;
            outRadius = glm::max(glm::length(mx - mn) * 0.5f, 0.05f);
            return true;
        }

        void ComputeHostSharedGizmo(const std::unordered_map<UUID, Entity> &selectedEntities, glm::vec3 &outPivot, AABB &outBounds)
        {
            outPivot = glm::vec3(0.0f);
            if (selectedEntities.empty())
            {
                outBounds = AABB(glm::vec3(0.0f), glm::vec3(1.0f));
                return;
            }
            for (Entity entity : selectedEntities | std::views::values)
                outPivot += entity.GetTransform().world.translation;
            outPivot /= static_cast<float>(selectedEntities.size());

            glm::vec3 boundsMin(std::numeric_limits<float>::max());
            glm::vec3 boundsMax(std::numeric_limits<float>::lowest());
            bool anyValid = false;
            for (Entity entity : selectedEntities | std::views::values)
            {
                const AABB localBounds = ComputeHostEntityBounds(entity);
                const glm::mat4 worldMat = entity.GetTransform().world.GetMatrix();
                for (int corner = 0; corner < 8; ++corner)
                {
                    const glm::vec3 c(
                        (corner & 1) ? localBounds.max.x : localBounds.min.x,
                        (corner & 2) ? localBounds.max.y : localBounds.min.y,
                        (corner & 4) ? localBounds.max.z : localBounds.min.z);
                    const glm::vec3 rel = glm::vec3(worldMat * glm::vec4(c, 1.0f)) - outPivot;
                    boundsMin = glm::min(boundsMin, rel);
                    boundsMax = glm::max(boundsMax, rel);
                    anyValid = true;
                }
            }
            if (!anyValid || glm::any(glm::lessThanEqual(boundsMax - boundsMin, glm::vec3(1e-4f))))
                outBounds = AABB(glm::vec3(0.0f), glm::vec3(1.0f));
            else
                outBounds = AABB::FromMinMax(boundsMin, boundsMax);
        }
    }

    EditorHostLayer::EditorHostLayer(uint32_t width, uint32_t height)
        : Layer("EditorHostLayer")
        , m_Width(width)
        , m_Height(height)
        , m_CameraWidth(std::max(1u, width))
        , m_CameraHeight(std::max(1u, height))
        , m_EditorCamera("Embedded Viewport Camera")
    {
        m_EditorCamera.SetTarget(glm::vec3(0.0f));
        m_EditorCamera.SetDistance(24.0f);
        m_EditorCamera.yaw = glm::radians(45.0f);
        m_EditorCamera.pitch = glm::radians(25.0f);
        m_EditorCamera.farPlane = 1000.0f;
        m_EditorCamera.UpdateSphericalPosition();
        m_EditorCamera.UpdateView();
        m_EditorCamera.UpdateProjection(m_CameraWidth, m_CameraHeight);
        // Fly is the default navigation mode; hold Alt + drag to orbit the selection.
        m_EditorCamera.SetNavigationMode(EditorCamera::NavigationMode::Fly);
        m_Gizmo.SetOperation(GizmoOperation::NONE);

        if (auto *imguiLayer = Application::GetInstance()->GetImGuiLayer())
        {
            imguiLayer->SetBlock(false);
        }
    }

    void EditorHostLayer::OnAttach()
    {
        m_SceneRenderer = CreateRef<SceneRenderer>();
        AgentController::Get().StartServer("editor_rs");

        if (auto *am = AssetManager::GetInstance())
        {
            m_GCRootProviderToken = am->RegisterGCRootProvider([this](std::unordered_set<AssetHandle> &outRoots)
            {
                if (m_CurrentSceneHandle != AssetHandle(0))
                    outRoots.insert(m_CurrentSceneHandle);
                if (m_EditingPrefabHandle != AssetHandle(0))
                    outRoots.insert(m_EditingPrefabHandle);
                if (m_MainSceneBeforeIsolation)
                {
                    if (m_MainSceneBeforeIsolation->handle != AssetHandle(0))
                        outRoots.insert(m_MainSceneBeforeIsolation->handle);
                    const auto mainHandles = m_MainSceneBeforeIsolation->CollectReferencedAssetHandles();
                    outRoots.insert(mainHandles.begin(), mainHandles.end());
                }
                for (const auto &[_, ed] : m_HostedAssetEditors)
                {
                    if (ed.handle != AssetHandle(0))
                        outRoots.insert(ed.handle);
                    if (ed.previewLastAnimatorHandle != AssetHandle(0))
                        outRoots.insert(ed.previewLastAnimatorHandle);
                    if (ed.previewSkeletalMeshHandle != AssetHandle(0))
                        outRoots.insert(ed.previewSkeletalMeshHandle);
                }
            });
        }
    }

    void EditorHostLayer::OnDetach()
    {
        AgentController::Get().Shutdown();
        m_PhysicsGrab = {};
        m_ComponentGizmo.ResetInteraction();
        m_MeshSnapTool.ResetInteraction();
        if (m_EditorScene && m_EditorScene->IsRunning())
            m_EditorScene->OnStop();
        if (m_ActiveScene && m_ActiveScene->IsRunning())
            m_ActiveScene->OnStop();

        if (m_SceneRenderer)
            m_SceneRenderer->SetActiveScene(nullptr);

        m_SelectedEntities.clear();
        if (auto *dm = DeviceManager::GetInstance())
        {
            for (const auto &[_, ed] : m_HostedAssetEditors)
            {
                if (ed.auxSurfaceId != 0)
                    dm->DestroyAuxSharedSurface(ed.auxSurfaceId);
            }
        }
        m_HostedAssetEditors.clear();
        m_UiStudioSession.reset();
        m_UiStudioActive = false;
        if (auto *dm = DeviceManager::GetInstance())
            dm->DestroyAuxSharedSurface(2);
        m_EditingPrefab.reset();
        m_MainSceneBeforeIsolation.reset();
        m_ActiveScene.reset();
        m_EditorScene.reset();
        m_SceneRenderer.reset();

        if (auto *am = AssetManager::GetInstance())
        {
            if (m_GCRootProviderToken != 0)
            {
                am->UnregisterGCRootProvider(m_GCRootProviderToken);
                m_GCRootProviderToken = 0;
            }
            am->Reset();
        }

        m_ActiveProject.reset();
        Project::CloseActive();
    }

    uint64_t EditorHostLayer::GetSceneRevision()
    {
        return s_HostSceneRevision.load(std::memory_order_relaxed);
    }

    void EditorHostLayer::BumpSceneRevision()
    {
        s_HostSceneRevision.fetch_add(1, std::memory_order_relaxed);
    }

    void EditorHostLayer::Resize(uint32_t width, uint32_t height)
    {
        const uint32_t clampedW = std::max(1u, width);
        const uint32_t clampedH = std::max(1u, height);
        m_CameraWidth = clampedW;
        m_CameraHeight = clampedH;
        m_EditorCamera.UpdateProjection(m_CameraWidth, m_CameraHeight);
        if (m_Width == clampedW && m_Height == clampedH)
            return;

        m_Width = clampedW;
        m_Height = clampedH;
        m_ResizePending = true;
        m_ResizeStableFrames = 0;
    }

    void EditorHostLayer::ResizeCamera(uint32_t width, uint32_t height)
    {
        const uint32_t clampedW = std::max(1u, width);
        const uint32_t clampedH = std::max(1u, height);
        if (m_CameraWidth == clampedW && m_CameraHeight == clampedH)
            return;

        m_CameraWidth = clampedW;
        m_CameraHeight = clampedH;
        m_EditorCamera.UpdateProjection(m_CameraWidth, m_CameraHeight);
    }

    void EditorHostLayer::SetEditorViewportActive(bool active)
    {
        m_EditorViewportActive = active;
    }

    void EditorHostLayer::SetAssetEditorActive(uint64_t handle, bool active)
    {
        if (auto it = m_HostedAssetEditors.find(handle); it != m_HostedAssetEditors.end())
        {
            it->second.active = active;
        }
    }

    void EditorHostLayer::SetGameViewportActive(bool active)
    {
        // Keep aux surface 1 alive across dock tab switches so toggling between
        // Viewport and Game avoids GPU surface destroy/recreate churn and flicker.
        m_GameViewportActive = active;
    }

    void EditorHostLayer::ResizeGameViewport(uint32_t width, uint32_t height)
    {
        // Clamped
        m_GameWidth = std::max(32u, width);
        m_GameHeight = std::max(32u, height);
        m_GameCameraWidth = m_GameWidth;
        m_GameCameraHeight = m_GameHeight;
        m_EditorPlayCamera.UpdateProjection(m_GameCameraWidth, m_GameCameraHeight);
    }

    void EditorHostLayer::ResizeGameViewportCamera(uint32_t width, uint32_t height)
    {
        const uint32_t clampedW = std::max(32u, width);
        const uint32_t clampedH = std::max(32u, height);
        if (m_GameCameraWidth == clampedW && m_GameCameraHeight == clampedH)
            return;

        m_GameCameraWidth = clampedW;
        m_GameCameraHeight = clampedH;
        m_EditorPlayCamera.UpdateProjection(m_GameCameraWidth, m_GameCameraHeight);
    }

    void EditorHostLayer::OnUpdate(float deltaTime)
    {
        if (auto *am = AssetManager::GetInstance())
        {
            am->OnUpdate(deltaTime);
        }

        // Update Scene
        if (Ref<Scene> activeScene = GetActiveScene())
        {
            constexpr float kFixedStep = 1.0f / 60.0f;
            constexpr int kMaxSubsteps = 8;

            switch (activeScene->GetState())
            {
                case ESceneState::Simulate:
                case ESceneState::Play:
                {
                    if (!activeScene->IsGameplayPaused())
                    {
                        const float clampedDt = std::min(deltaTime, 0.1f) * activeScene->GetTimeScale();
                        m_FixedUpdateAccumulator += clampedDt;
                        int substeps = 0;
                        while (m_FixedUpdateAccumulator >= kFixedStep && substeps < kMaxSubsteps)
                        {
                            activeScene->OnFixedUpdateRuntimeSimulate();
                            m_FixedUpdateAccumulator -= kFixedStep;
                            ++substeps;
                        }
                        if (substeps == kMaxSubsteps)
                            m_FixedUpdateAccumulator = 0.0f;
                    }
                    activeScene->OnUpdateRuntimeSimulate(deltaTime);
                    break;
                }
                case ESceneState::Paused:
                {
                    if (activeScene->HasPendingStepFrame())
                    {
                        activeScene->OnFixedUpdateRuntimeSimulate(true);
                        activeScene->OnUpdateRuntimeSimulate(kFixedStep);
                    }
                    break;
                }
                case ESceneState::Stop:
                {
                    activeScene->OnFixedUpdateEdit();
                    activeScene->OnUpdateEdit(deltaTime);
                    break;
                }
            }

            m_EditorCamera.UpdateMouseState();

            auto *imguiLayer = Application::GetInstance()->GetImGuiLayer();
            const bool blockMouse = imguiLayer ? imguiLayer->WantCaptureMouse() : false;
            const bool blockKeyboard = imguiLayer ? imguiLayer->WantCaptureKeyboard() : false;
            const bool gameplayFocused = activeScene->IsRunning() && !m_PieEjected && InputSystem::IsGameplayInputEnabled();
            const bool gizmoEnabled = !gameplayFocused && m_GizmoOperation != GizmoOperation::NONE && !m_SelectedEntities.empty();
            const bool isGizmoManipulating = gizmoEnabled && (m_Gizmo.IsManipulating() || m_IsGizmoManipulating);

            // Camera navigation: RMB look/orbit, MMB pan, or Fly + Alt + LMB orbit around selected entity.
            // Navigation is suppressed while Game Viewport holds gameplay focus.
            const bool altDown = InputSystem::IsModifierPressed(KeyMod::LeftAlt) || InputSystem::IsModifierPressed(KeyMod::RightAlt);
            const bool wantsNavigate = !gameplayFocused && (m_EditorCamera.mouse.rightButtonDown
                || m_EditorCamera.mouse.middleButtonDown
                || (m_EditorCamera.GetNavigationMode() == EditorCamera::NavigationMode::Fly && altDown && m_EditorCamera.mouse.leftButtonDown));
            if (!m_IsCameraNavigating)
            {
                if (wantsNavigate && !blockMouse && !isGizmoManipulating)
                {
                    m_IsCameraNavigating = true;
                }
            }
            else
            {
                if (!wantsNavigate || isGizmoManipulating)
                {
                    m_IsCameraNavigating = false;
                }
            }

            if (!gameplayFocused && (!blockMouse || m_IsCameraNavigating) && !isGizmoManipulating)
            {
                switch (m_EditorCamera.GetNavigationMode())
                {
                case EditorCamera::NavigationMode::Fly:
                    if (!blockKeyboard)
                        m_EditorCamera.HandleFly(deltaTime);
                    {
                        glm::vec3 orbitPivot(0.0f);
                        float orbitRadius = 1.0f;
                        bool hasOrbitPivot = false;
                        if (Entity sel = GetSelectedEntity(); sel.IsValid())
                            hasOrbitPivot = ComputeHostEntityWorldSphere(m_ActiveScene.get(), sel, orbitPivot, orbitRadius);
                        m_EditorCamera.HandleFlyAltOrbit(deltaTime, orbitPivot, hasOrbitPivot);
                    }
                    m_EditorCamera.HandlePan(deltaTime);
                    m_EditorCamera.HandleZoom(deltaTime);
                    break;
                case EditorCamera::NavigationMode::Mode2D:
                    m_EditorCamera.HandlePan(deltaTime);
                    m_EditorCamera.HandleZoom(deltaTime);
                    break;
                case EditorCamera::NavigationMode::Orbit:
                default:
                    m_EditorCamera.HandleOrbit(deltaTime);
                    m_EditorCamera.HandlePan(deltaTime);
                    m_EditorCamera.HandleZoom(deltaTime);
                    break;
                }
            }

            if (!isGizmoManipulating)
            {
                m_EditorCamera.ApplyInertia(deltaTime);
            }
            m_EditorCamera.UpdateCameraPosition(deltaTime);
            m_EditorCamera.UpdateView();

            if (!imguiLayer)
            {
                UpdatePhysicsGrab(deltaTime);
                UpdateHostGizmo();
            }

            // Pump hardened auto-connect AgentController on the main thread
            {
                AgentExecutionContext actx;
                actx.scene = activeScene.get();
                actx.project = m_ActiveProject.get();
                actx.sceneRenderer = m_SceneRenderer.get();
                actx.giBaker = &m_GIBaker;
                actx.camera = &m_EditorCamera;
                actx.onSceneReplaced = [this](const Ref<Scene> &newScene) { SetActiveScene(newScene); };
                actx.onPlay = [this]() { ScenePlay(); };
                actx.onStop = [this]() { SceneStop(); };
                actx.onSimulate = [this]() { SceneSimulate(); };
                actx.onOpenProject = [this](const std::string &projPath) -> bool
                {
                    if (projPath.empty()) return false;
                    return Ignite_Project_Open(projPath.c_str());
                };
                actx.onSelectEntities = [this](const std::vector<uint64_t> &ids, bool additive)
                {
                    if (ids.empty()) { SyncClearSelection(); return; }
                    if (!additive)
                    {
                        SyncSelectedEntities(ids.data(), static_cast<uint32_t>(ids.size()));
                    }
                    else
                    {
                        for (uint64_t id : ids)
                            AddEntityToSelectionFromViewport(UUID(id));
                    }
                };
                actx.onGetSelection = [this]() -> std::vector<uint64_t>
                {
                    std::vector<uint64_t> out;
                    out.reserve(m_SelectedEntities.size());
                    for (const auto &[uuid, _] : m_SelectedEntities)
                        out.push_back(static_cast<uint64_t>(uuid));
                    return out;
                };
                actx.onPickEntity = [this](float x, float y, bool dbl, bool shift) -> uint64_t
                {
                    float px = x, py = y;
                    if (x <= 0.0f && y <= 0.0f)
                    {
                        px = (-x) * static_cast<float>(std::max(1u, m_Width));
                        py = (-y) * static_cast<float>(std::max(1u, m_Height));
                    }
                    return static_cast<uint64_t>(PickEntity(px, py, std::max(1u, m_Width), std::max(1u, m_Height), dbl, shift));
                };
                actx.onSetGizmo = [this](int op, int mode, int snap, int vsnap)
                {
                    if (op != -999) SetGizmoOperation(op);
                    if (mode >= 0) SetGizmoMode(mode);
                    if (snap >= 0) SetSnapEnabled(snap != 0);
                    if (vsnap >= 0) SetVertexSnapEnabled(vsnap != 0);
                };
                actx.onGetGizmoOverlay = [this]() -> nlohmann::ordered_json
                {
                    const auto &o = m_ActiveOverlayInfo;
                    return {
                        { "active", o.active },
                        { "operation", static_cast<int>(o.operation) },
                        { "mode", static_cast<int>(o.mode) },
                        { "snapping", o.snapping },
                        { "title", o.titleText },
                        { "primary", o.primaryText },
                        { "secondary", o.secondaryText },
                        { "translation_delta", { o.translationDelta[0], o.translationDelta[1], o.translationDelta[2] } },
                        { "rotation_angle_deg", o.rotationAngleDeg },
                        { "scale_factors", { o.scaleFactors[0], o.scaleFactors[1], o.scaleFactors[2] } }
                    };
                };
                actx.onFocusSelected = [this]() { FocusSelectedEntity(); };
                actx.onSetViewPreset = [this](int preset) { SetCameraViewPreset(preset); };
                actx.onSimulateViewportInput = [this](const nlohmann::ordered_json &cmd) -> bool
                {
                    auto *sys = InputSystem::GetActiveSystem();
                    if (!sys) return false;
                    if (cmd.contains("x") && cmd.contains("y"))
                    {
                        float x = cmd.value("x", 0.0f);
                        float y = cmd.value("y", 0.0f);
                        if (cmd.value("normalized", false))
                        {
                            x *= static_cast<float>(std::max(1u, m_Width));
                            y *= static_cast<float>(std::max(1u, m_Height));
                        }
                        sys->SetMousePosition(static_cast<int>(x), static_cast<int>(y));
                    }
                    if (cmd.contains("mouse_down"))
                    {
                        const std::string btn = cmd.value("button", "left");
                        MouseCode mc = (btn == "right") ? Mouse::ButtonRight : (btn == "middle" ? Mouse::ButtonMiddle : Mouse::ButtonLeft);
                        sys->SetMouseButton(mc, cmd["mouse_down"].get<bool>());
                    }
                    if (cmd.contains("wheel_y"))
                    {
                        m_EditorCamera.mouse.scroll.y += static_cast<int>(std::round(cmd["wheel_y"].get<float>()));
                    }
                    if (cmd.contains("vertex_snap_key"))
                        SetVertexSnapTempKey(cmd["vertex_snap_key"].get<bool>());
                    return true;
                };
                actx.onAssetPreviewCommand = [this](const nlohmann::ordered_json &cmd) -> nlohmann::ordered_json
                {
                    nlohmann::ordered_json r;
                    const std::string a = cmd.value("command", "");
                    r["command"] = a;
                    r["ok"] = false;
                    uint64_t handle = cmd.value("handle", uint64_t(0));
                    if (handle == 0 && cmd.contains("path") && cmd["path"].is_string())
                    {
                        if (auto *am = AssetManager::GetInstance())
                            handle = static_cast<uint64_t>(am->GetAssetHandle(std::filesystem::path(cmd["path"].get<std::string>())));
                    }
                    if (a == "open_asset_editor")
                    {
                        r["ok"] = OpenAssetEditor(handle);
                        r["data"] = { { "handle", handle } };
                        return r;
                    }
                    if (a == "close_asset_editor")
                    {
                        r["ok"] = CloseAssetEditor(handle, cmd.value("save", false));
                        return r;
                    }
                    auto it = m_HostedAssetEditors.find(handle);
                    if (it == m_HostedAssetEditors.end())
                    {
                        if (m_HostedAssetEditors.empty()) { r["error"] = "No asset editor open"; return r; }
                        it = m_HostedAssetEditors.begin();
                    }
                    HostedAssetEditor &ed = it->second;
                    if (a == "get_asset_preview_info")
                    {
                        const auto bounds = ed.previewRenderer ? ed.previewRenderer->ComputePreviewBounds(ed.previewCamera.fov) : ed.previewBounds;
                        r["ok"] = true;
                        r["data"] = {
                            { "handle", static_cast<uint64_t>(ed.handle) },
                            { "distance", ed.previewCamera.GetDistance() },
                            { "near_plane", ed.previewCamera.nearPlane },
                            { "far_plane", ed.previewCamera.farPlane },
                            { "bounds_valid", bounds.valid },
                            { "min_distance", bounds.minDistance },
                            { "max_distance", bounds.maxDistance },
                            { "default_distance", bounds.defaultDistance },
                            { "radius", bounds.radius },
                            { "size", { bounds.size.x, bounds.size.y, bounds.size.z } },
                            { "center", { bounds.center.x, bounds.center.y, bounds.center.z } }
                        };
                        return r;
                    }
                    if (a == "set_asset_preview_camera")
                    {
                        const auto bounds = ed.previewRenderer ? ed.previewRenderer->ComputePreviewBounds(ed.previewCamera.fov) : ed.previewBounds;
                        ed.previewBounds = bounds;
                        if (cmd.contains("distance"))
                        {
                            const float d = glm::clamp(cmd["distance"].get<float>(), bounds.minDistance, bounds.maxDistance);
                            ed.previewCamera.SetDistance(d);
                            ed.previewCamera.nearPlane = glm::clamp(d * 0.05f, 0.0005f, 0.1f);
                            ed.previewCamera.farPlane = glm::max(bounds.farPlane, d * 4.0f);
                        }
                        if (cmd.contains("yaw")) ed.previewCamera.yaw = glm::radians(cmd["yaw"].get<float>());
                        if (cmd.contains("pitch")) ed.previewCamera.pitch = glm::radians(glm::clamp(cmd["pitch"].get<float>(), -85.0f, 85.0f));
                        ed.previewCamera.UpdateSphericalPosition();
                        ed.previewCamera.UpdateView();
                        ed.previewCamera.UpdateProjection(std::max(64u, ed.previewWidth), std::max(64u, ed.previewHeight));
                        r["ok"] = true;
                        r["data"] = { { "distance", ed.previewCamera.GetDistance() }, { "near_plane", ed.previewCamera.nearPlane } };
                        return r;
                    }
                    if (a == "capture_asset_preview_screenshot")
                    {
                        std::filesystem::path outPath = cmd.value("path", "asset_preview.png");
                        auto *dm = DeviceManager::GetInstance();
                        Ref<RenderTarget> compRT = (dm && ed.auxSurfaceId != 0) ? dm->GetAuxSharedSurfaceRenderTarget(ed.auxSurfaceId) : nullptr;
                        Ref<Texture> tex = compRT ? compRT->GetColorAttachment(0) : nullptr;
                        std::vector<uint8_t> bytes;
                        uint32_t rowPitch = 0, slicePitch = 0;
                        if (tex && Texture::ReadbackTextureSubresource(tex, 0, 0, bytes, rowPitch, slicePitch))
                        {
                            std::error_code ec;
                            if (outPath.has_parent_path()) std::filesystem::create_directories(outPath.parent_path(), ec);
                            const int w = tex->GetWidth(), h = tex->GetHeight();
                            std::vector<uint8_t> tight(static_cast<size_t>(w) * h * 4u);
                            for (int y = 0; y < h; ++y)
                                std::memcpy(tight.data() + static_cast<size_t>(y) * w * 4u, bytes.data() + static_cast<size_t>(y) * rowPitch, static_cast<size_t>(w) * 4u);
                            r["ok"] = stbi_write_png(outPath.string().c_str(), w, h, 4, tight.data(), w * 4) != 0;
                            r["data"] = { { "path", outPath.generic_string() }, { "width", w }, { "height", h } };
                        }
                        else
                        {
                            r["error"] = "Failed to readback asset preview surface";
                        }
                        return r;
                    }
                    r["error"] = "Unsupported asset preview command";
                    return r;
                };
                actx.onCaptureViewportScreenshot = [this](const std::filesystem::path &outPath) -> bool
                {
                    return CaptureEditorViewportScreenshot(outPath);
                };
                actx.onGetEditorStatus = [this]() -> nlohmann::ordered_json
                {
                    return {
                        { "viewport_width", m_Width },
                        { "viewport_height", m_Height },
                        { "gizmo_operation", static_cast<int>(m_GizmoOperation) },
                        { "gizmo_mode", static_cast<int>(m_Gizmo.GetMode()) },
                        { "vertex_snap", m_MeshSnapTool.IsEnabled() },
                        { "physics_grab_active", m_PhysicsGrab.active },
                        { "show_world_icons", m_SceneRenderer ? m_SceneRenderer->sceneRenderSettings.showWorldIcons : false },
                        { "selection_count", m_SelectedEntities.size() }
                    };
                };
                AgentController::Get().Update(deltaTime, actx);
            }

            if (m_GIBaker.IsBaking())
            {
                m_GIBaker.StepBake(16);
                if (!m_GIBaker.IsBaking() && m_GIBaker.DidFinishSuccessfully() && m_SceneRenderer)
                {
                    if (auto vol = m_SceneRenderer->GetIrradianceVolume())
                    {
                        vol->UploadFromData(m_GIBaker.GetLastBakedData());
                    }
                    activeScene->SetDirtyFlag(true);
                    BumpSceneRevision();
                }
            }
        }

        // Advance hosted asset editor animation previews & bone transforms
        auto evaluateClipLocalPose = [&](const Ref<SkeletalAnimation> &anim, const Ref<Skeleton> &skel, float ticks, AssetManager *assetMgr, std::vector<Transform> &outLocal)
        {
            const size_t n = skel->joints.size();
            outLocal.resize(n);
            for (size_t i = 0; i < n; ++i)
                outLocal[i] = skel->joints[i].defaultTransform;
            if (!anim)
                return;

            Ref<Skeleton> srcSkel;
            if (assetMgr && anim->GetSkeletonHandle() != AssetHandle(0) && anim->GetSkeletonHandle() != skel->handle)
                srcSkel = assetMgr->GetAsset<Skeleton>(anim->GetSkeletonHandle());

            const auto chMap = anim->BuildJointChannelMap(*skel, srcSkel.get());
            for (size_t i = 0; i < n; ++i)
            {
                if (chMap[i] != nullptr)
                {
                    outLocal[i] = chMap[i]->Calculate(ticks, skel->joints[i].defaultTransform);
                }
            }
        };

        auto computeFinalTransformsLocal = [&](const Ref<Skeleton> &skel, const std::vector<Transform> &localPoses, std::vector<glm::mat4> &outFinal)
        {
            const size_t n = skel->joints.size();
            outFinal.assign(n, glm::mat4(1.0f));
            if (n == 0)
                return;
            std::vector<glm::mat4> globalMats(n, glm::mat4(1.0f));
            std::vector<uint8_t> fkState(n, 0);
            std::function<void(size_t)> calc = [&](size_t i)
            {
                if (fkState[i] != 0)
                    return;
                fkState[i] = 1;
                const glm::mat4 lMat = localPoses[i].GetMatrix();
                const int32_t pId = skel->joints[i].parentJointId;
                if (pId >= 0 && static_cast<size_t>(pId) < n && pId != static_cast<int32_t>(i))
                {
                    calc(static_cast<size_t>(pId));
                    globalMats[i] = globalMats[static_cast<size_t>(pId)] * lMat;
                }
                else
                {
                    globalMats[i] = lMat;
                }
                fkState[i] = 2;
            };
            for (size_t i = 0; i < n; ++i)
                calc(i);
            for (size_t i = 0; i < n; ++i)
                outFinal[i] = globalMats[i] * skel->joints[i].inverseBindPose;
        };

        auto blendLocalPoses = [](const std::vector<Transform> &a, const std::vector<Transform> &b, float alpha, std::vector<Transform> &out)
        {
            const size_t n = std::min(a.size(), b.size());
            out.resize(n);
            const float w = std::clamp(alpha, 0.0f, 1.0f);
            for (size_t i = 0; i < n; ++i)
            {
                glm::quat qB = b[i].rotation;
                if (glm::dot(a[i].rotation, qB) < 0.0f)
                    qB = -qB;
                out[i].translation = glm::mix(a[i].translation, b[i].translation, w);
                out[i].rotation = glm::normalize(glm::slerp(a[i].rotation, qB, w));
                out[i].scale = glm::mix(a[i].scale, b[i].scale, w);
            }
        };

        auto resolvePreviewSkeleton = [&](const HostedAssetEditor &editor, const Ref<SkeletalAnimation> &anim, AssetManager *assetMgr) -> Ref<Skeleton>
        {
            if (!assetMgr)
                return nullptr;
            if (editor.previewRenderer && editor.previewRenderer->GetPreviewSkeletalMesh())
            {
                const AssetHandle meshSkelH = editor.previewRenderer->GetPreviewSkeletalMesh()->GetSkeletonHandle();
                if (meshSkelH != AssetHandle(0))
                {
                    if (auto sk = assetMgr->GetAsset<Skeleton>(meshSkelH))
                        return sk;
                }
            }
            if (anim && anim->GetSkeletonHandle() != AssetHandle(0))
                return assetMgr->GetAsset<Skeleton>(anim->GetSkeletonHandle());
            return nullptr;
        };

        auto evaluateStateClip = [&](const Ref<AnimatorController> &ac, const std::string &stateName, const Ref<Skeleton> &skel, float timeSec, AssetManager *assetMgr, std::vector<Transform> &outLocal) -> float
        {
            const size_t n = skel->joints.size();
            outLocal.resize(n);
            for (size_t i = 0; i < n; ++i)
                outLocal[i] = skel->joints[i].defaultTransform;
            const AnimState *st = ac ? ac->FindState(stateName) : nullptr;
            if (!st || st->GetMotionHandle() == AssetHandle(0) || !assetMgr)
                return 0.0f;

            if (st->GetMotionType() == AnimState::MotionType::SkeletalAnimation)
            {
                if (auto anim = assetMgr->GetAsset<SkeletalAnimation>(st->GetMotionHandle()))
                {
                    const float tps = anim->GetTicksPerSecond();
                    const float durSec = anim->GetDurationSeconds();
                    const float localSec = (durSec > 1e-5f) ? std::fmod(std::max(0.0f, timeSec), durSec) : 0.0f;
                    evaluateClipLocalPose(anim, skel, localSec * tps, assetMgr, outLocal);
                    return durSec;
                }
            }
            else if (auto bs = assetMgr->GetAsset<BlendSpace>(st->GetMotionHandle()))
            {
                const AnimParam *px = ac->GetParam(bs->axisXName);
                const AnimParam *py = ac->GetParam(bs->axisYName);
                const glm::vec2 raw(
                    px && px->type == AnimParam::Type::Float ? px->floatVal : 0.0f,
                    py && py->type == AnimParam::Type::Float ? py->floatVal : 0.0f);
                const auto weights = bs->Evaluate(raw);
                std::vector<Transform> accum(n);
                std::vector<glm::vec3> tSum(n, glm::vec3(0.0f)), sSum(n, glm::vec3(0.0f));
                std::vector<glm::quat> qSum(n, glm::quat(0.0f, 0.0f, 0.0f, 0.0f));
                std::vector<glm::quat> qRef(n);
                std::vector<bool> hasRef(n, false);
                float totalW = 0.0f;
                float weightedDur = 0.0f;
                for (const auto &bw : weights)
                {
                    if (bw.weight <= 1e-5f) continue;
                    auto anim = assetMgr->GetAsset<SkeletalAnimation>(bw.GetAnimationAssetHandle());
                    if (!anim) continue;
                    const float tps = anim->GetTicksPerSecond();
                    const float durSec = anim->GetDurationSeconds();
                    weightedDur += durSec * bw.weight;
                    const float localSec = (durSec > 1e-5f) ? std::fmod(std::max(0.0f, timeSec), durSec) : 0.0f;
                    std::vector<Transform> tmp;
                    evaluateClipLocalPose(anim, skel, localSec * tps, assetMgr, tmp);
                    for (size_t i = 0; i < n; ++i)
                    {
                        glm::quat q = tmp[i].rotation;
                        if (hasRef[i] && glm::dot(qRef[i], q) < 0.0f) q = -q;
                        else if (!hasRef[i]) { qRef[i] = q; hasRef[i] = true; }
                        tSum[i] += tmp[i].translation * bw.weight;
                        sSum[i] += tmp[i].scale * bw.weight;
                        qSum[i].w += q.w * bw.weight;
                        qSum[i].x += q.x * bw.weight;
                        qSum[i].y += q.y * bw.weight;
                        qSum[i].z += q.z * bw.weight;
                    }
                    totalW += bw.weight;
                }
                if (totalW > 1e-5f)
                {
                    for (size_t i = 0; i < n; ++i)
                    {
                        outLocal[i].translation = tSum[i] / totalW;
                        outLocal[i].scale = sSum[i] / totalW;
                        outLocal[i].rotation = (glm::length(qSum[i]) > 1e-6f) ? glm::normalize(qSum[i]) : skel->joints[i].defaultTransform.rotation;
                    }
                    return weightedDur / totalW;
                }
            }
            return 0.0f;
        };

        AssetManager *am = AssetManager::GetInstance();
        for (auto &[_, ed] : m_HostedAssetEditors)
        {
            if (ed.type == AssetType::SkeletalAnimation && ed.asset)
            {
                auto anim = ed.asset->As<SkeletalAnimation>();
                if (anim && anim->duration >= 0.0f)
                {
                    const float tps = anim->GetTicksPerSecond();
                    const float durSec = anim->GetDurationSeconds();
                    if (ed.animPlaying && durSec > 0.0f)
                    {
                        ed.animTime += deltaTime * ed.animSpeed;
                        if (ed.animTime > durSec)
                        {
                            ed.animTime = ed.animLoop ? std::fmod(ed.animTime, durSec) : durSec;
                            if (!ed.animLoop) ed.animPlaying = false;
                        }
                    }
                    if (ed.previewRenderer && ed.previewRenderer->GetPreviewSkeletalMesh())
                    {
                        if (auto skel = resolvePreviewSkeleton(ed, anim, am))
                        {
                            const float ticks = durSec > 0.0f ? (std::clamp(ed.animTime, 0.0f, durSec) * tps) : 0.0f;
                            std::vector<Transform> localPoses;
                            std::vector<glm::mat4> finalMats;
                            evaluateClipLocalPose(anim, skel, ticks, am, localPoses);
                            computeFinalTransformsLocal(skel, localPoses, finalMats);
                            ed.previewRenderer->SetBoneTransforms(finalMats);
                        }
                    }
                }
            }
            else if (ed.type == AssetType::AnimationMontage && ed.asset)
            {
                auto mnt = ed.asset->As<AnimationMontage>();
                if (mnt && am && mnt->GetAnimationHandle() != AssetHandle(0))
                {
                    if (auto anim = am->GetAsset<SkeletalAnimation>(mnt->GetAnimationHandle()))
                    {
                        const float tps = anim->GetTicksPerSecond();
                        const float durSec = anim->GetDurationSeconds();
                        if (ed.animPlaying && durSec > 0.0f)
                        {
                            ed.animTime += deltaTime * ed.animSpeed;
                            if (ed.animTime > durSec)
                            {
                                ed.animTime = ed.animLoop ? std::fmod(ed.animTime, durSec) : durSec;
                                if (!ed.animLoop) ed.animPlaying = false;
                            }
                        }
                        if (ed.previewRenderer)
                        {
                            if (auto skel = resolvePreviewSkeleton(ed, anim, am))
                            {
                                const float ticks = durSec > 0.0f ? (std::clamp(ed.animTime, 0.0f, durSec) * tps) : 0.0f;
                                std::vector<Transform> localPoses;
                                std::vector<glm::mat4> finalMats;
                                evaluateClipLocalPose(anim, skel, ticks, am, localPoses);
                                computeFinalTransformsLocal(skel, localPoses, finalMats);
                                ed.previewRenderer->SetBoneTransforms(finalMats);
                            }
                        }
                    }
                }
            }
            else if (ed.type == AssetType::SkeletalMesh && ed.asset && ed.previewRenderer)
            {
                auto skm = ed.asset->As<SkeletalMesh>();
                const AssetHandle animH = skm ? skm->GetAnimatorHandle() : AssetHandle(0);
                if (animH != ed.previewLastAnimatorHandle)
                {
                    ed.previewAnimRuntime = {};
                    ed.previewLastAnimatorHandle = animH;
                }
                if (ed.animPlaying && animH != AssetHandle(0) && am)
                {
                    if (auto ac = am->GetAsset<AnimatorController>(animH))
                    {
                        const AssetHandle savedSkel = ac->GetSkeletonHandle();
                        const bool tempBindSkel = (savedSkel == AssetHandle(0) && skm->GetSkeletonHandle() != AssetHandle(0));
                        if (tempBindSkel)
                            ac->SetSkeletonHandle(skm->GetSkeletonHandle());
                        const bool ok = ac->UpdateSkeleton(deltaTime * ed.animSpeed, ed.previewAnimRuntime, am);
                        if (tempBindSkel)
                            ac->SetSkeletonHandle(savedSkel);
                        if (ok)
                            ed.previewRenderer->SetBoneTransforms(ed.previewAnimRuntime.finalTransforms);
                    }
                }
                else
                {
                    ed.previewRenderer->SetBoneTransforms({});
                }
            }
            else if (ed.type == AssetType::AnimatorController && ed.asset && ed.previewRenderer && am)
            {
                auto ac = ed.asset->As<AnimatorController>();
                if (ac)
                {
                    auto previewMesh = ed.previewRenderer->GetPreviewSkeletalMesh();
                    const AssetHandle meshSkelH = previewMesh ? previewMesh->GetSkeletonHandle() : AssetHandle(0);
                    const AssetHandle savedSkelH = ac->GetSkeletonHandle();
                    const AssetHandle effectiveSkelH = (savedSkelH != AssetHandle(0)) ? savedSkelH : meshSkelH;
                    Ref<Skeleton> skel = (effectiveSkelH != AssetHandle(0)) ? am->GetAsset<Skeleton>(effectiveSkelH) : nullptr;

                    // Temporarily apply non-dirtying preview parameter overrides.
                    std::unordered_map<std::string, AnimParam> savedParams;
                    for (const auto &[pname, pval] : ed.previewParamOverrides)
                    {
                        if (auto it = ac->params.find(pname); it != ac->params.end())
                        {
                            savedParams.emplace(pname, it->second);
                            it->second.floatVal = pval.floatVal;
                            it->second.intVal = pval.intVal;
                            it->second.boolVal = pval.boolVal;
                            it->second.strVal = pval.strVal;
                        }
                    }

                    const float stepDt = ed.animPlaying ? (deltaTime * ed.animSpeed) : 0.0f;

                    if (!ed.previewOverrideState.empty() && skel)
                    {
                        // Ctrl+Hover State preview
                        ed.animTime += stepDt;
                        std::vector<Transform> localPoses;
                        std::vector<glm::mat4> finalMats;
                        const float dur = evaluateStateClip(ac, ed.previewOverrideState, skel, ed.animTime, am, localPoses);
                        computeFinalTransformsLocal(skel, localPoses, finalMats);
                        ed.previewRenderer->SetBoneTransforms(finalMats);
                        ed.previewAnimRuntime.currentStateName = ed.previewOverrideState;
                        ed.previewAnimRuntime.isTransitioning = false;
                        ed.previewAnimRuntime.stateNormalized = (dur > 1e-5f) ? std::fmod(std::max(0.0f, ed.animTime), dur) / dur : 0.0f;
                    }
                    else if (ed.previewOverrideTransitionIdx >= 0 && ed.previewOverrideTransitionIdx < static_cast<int>(ac->transitions.size()) && skel)
                    {
                        // Ctrl+Hover Transition cross-fade demo
                        const AnimTransition &tr = ac->transitions[static_cast<size_t>(ed.previewOverrideTransitionIdx)];
                        const float holdPre = 0.55f;
                        const float blendDur = std::max(tr.transitionDuration, 0.08f);
                        const float holdPost = 0.75f;
                        const float cycle = holdPre + blendDur + holdPost;
                        ed.previewTransitionTimer = std::fmod(ed.previewTransitionTimer + stepDt, cycle);
                        if (ed.previewTransitionTimer < 0.0f) ed.previewTransitionTimer += cycle;

                        const std::string fromName = tr.fromState.empty() ? ac->defaultState : tr.fromState;
                        std::vector<Transform> poseA, poseB, blended;
                        std::vector<glm::mat4> finalMats;
                        evaluateStateClip(ac, fromName, skel, ed.previewTransitionTimer, am, poseA);
                        evaluateStateClip(ac, tr.toState, skel, std::max(0.0f, ed.previewTransitionTimer - holdPre), am, poseB);
                        const float alpha = std::clamp((ed.previewTransitionTimer - holdPre) / blendDur, 0.0f, 1.0f);
                        blendLocalPoses(poseA, poseB, alpha, blended);
                        computeFinalTransformsLocal(skel, blended, finalMats);
                        ed.previewRenderer->SetBoneTransforms(finalMats);
                        ed.previewAnimRuntime.currentStateName = fromName;
                        ed.previewAnimRuntime.isTransitioning = (alpha > 0.0f && alpha < 1.0f);
                        ed.previewAnimRuntime.transitionTargetState = tr.toState;
                        ed.previewAnimRuntime.transitionElapsed = std::clamp(ed.previewTransitionTimer - holdPre, 0.0f, blendDur);
                        ed.previewAnimRuntime.transitionDuration = blendDur;
                    }
                    else if (effectiveSkelH != AssetHandle(0))
                    {
                        // Live logic evaluation from defaultState
                        const bool tempBindSkel = (savedSkelH == AssetHandle(0) && effectiveSkelH != AssetHandle(0));
                        if (tempBindSkel)
                            ac->SetSkeletonHandle(effectiveSkelH);
                        const bool ok = ac->UpdateSkeleton(stepDt, ed.previewAnimRuntime, am);
                        if (tempBindSkel)
                            ac->SetSkeletonHandle(savedSkelH);
                        if (ok)
                            ed.previewRenderer->SetBoneTransforms(ed.previewAnimRuntime.finalTransforms);
                        else
                            ed.previewRenderer->SetBoneTransforms({});
                    }

                    // Restore original controller param defaults so asset stays clean.
                    for (auto &[pname, orig] : savedParams)
                    {
                        ac->params[pname] = orig;
                    }
                }
            }
            else if (ed.type == AssetType::Animation2D && ed.asset && ed.animPlaying)
            {
                auto anim2d = ed.asset->As<Animation2D>();
                if (anim2d)
                {
                    anim2d->loop = ed.animLoop;
                    anim2d->OnUpdate(deltaTime * ed.animSpeed);
                }
            }
        }
    }

    void EditorHostLayer::OnRender(RenderTarget *mainFramebuffer)
    {
        m_RenderedToBackBuffer = false;
        Ref<Scene> activeScene = GetActiveScene();
        if (!m_SceneRenderer || !activeScene)
            return;

        ICamera *cameraToUse = &m_EditorCamera;
        const bool drawDebug = true;
        const bool renderEditorVP = m_EditorViewportActive;
        const bool renderGameVP = m_GameViewportActive && m_UseGameCamera;
        FrameContext *frameContext = Renderer::GetCurrentFrameContext();

        if (renderEditorVP || renderGameVP)
        {
            m_SceneRenderer->SetActiveScene(activeScene);
            m_SceneRenderer->BeginFrame();
        }

        if (renderEditorVP)
        {
            const float currentRenderScale = glm::clamp(m_SceneRenderer->sceneRenderSettings.renderScale, 0.25f, 1.0f);
            const bool needsInitialRT = (m_LastAppliedRTWidth == 0 || m_LastAppliedRTHeight == 0 || !m_SceneRenderer->GetRenderTarget(cameraToUse));
            const bool sizeChanged = (m_LastAppliedRTWidth != m_Width || m_LastAppliedRTHeight != m_Height || m_LastAppliedRenderScale != currentRenderScale);
            // NativeEmbeddedApp::ResizeEmbedded resizes Application's shared backbuffer synchronously,
            // so resize SceneRenderer's framebuffer on the exact same frame to avoid black-bar mismatches.
            if (needsInitialRT || sizeChanged || m_ResizePending)
            {
                m_SceneRenderer->ResizeFramebuffer(cameraToUse, m_Width, m_Height);
                m_LastAppliedRTWidth = m_Width;
                m_LastAppliedRTHeight = m_Height;
                m_LastAppliedRenderScale = currentRenderScale;
                m_ResizePending = false;
                m_ResizeStableFrames = 0;
            }
            m_SceneRenderer->SetViewportDpiScale(m_ViewportDpiScale);
            m_SceneRenderer->SetCameraDpiScale(cameraToUse, m_ViewportDpiScale);

            if (!activeScene->IsPlaying() || activeScene->GetState() == ESceneState::Simulate || m_PieEjected)
            {
                if (!m_CombinedGizmoDrawList.Empty())
                    m_SceneRenderer->SetGizmoDrawList(m_CombinedGizmoDrawList);
                else
                    m_SceneRenderer->ClearGizmoDrawList();
                if (m_ActiveOverlayInfo.active)
                    m_SceneRenderer->SetGizmoOverlayInfo(m_ActiveOverlayInfo);
                else
                    m_SceneRenderer->ClearGizmoOverlayInfo();
            }
            else
            {
                m_SceneRenderer->ClearGizmoDrawList();
                m_SceneRenderer->ClearGizmoOverlayInfo();
            }

            m_SceneRenderer->Render(cameraToUse, frameContext, drawDebug, mainFramebuffer);
            m_RenderedToBackBuffer = (mainFramebuffer != nullptr);
        }

        // Render independent Game Viewport offscreen target (aux surface id = 1) using Scene Primary Camera
        if (renderGameVP)
        {
            if (Entity primaryCam = activeScene->GetPrimaryCamera(); primaryCam.IsValid() && primaryCam.HasComponent<CameraComponent>())
            {
                if (auto *dm = DeviceManager::GetInstance())
                {
                    if (dm->CreateOrResizeAuxSharedSurface(1, m_GameWidth, m_GameHeight))
                    {
                        if (Ref<RenderTarget> gameRT = dm->GetAuxSharedSurfaceRenderTarget(1))
                        {
                            auto &cc = primaryCam.GetComponent<CameraComponent>();
                            m_EditorPlayCamera.projectionType = cc.camera.projectionType;
                            m_EditorPlayCamera.fov = cc.camera.fov;
                            m_EditorPlayCamera.nearPlane = cc.camera.nearPlane;
                            m_EditorPlayCamera.farPlane = cc.camera.farPlane;
                            m_EditorPlayCamera.orthoSize = cc.camera.orthoSize;
                            m_EditorPlayCamera.position = cc.camera.position;
                            m_EditorPlayCamera.SetView(cc.camera.GetView());
                            m_EditorPlayCamera.UpdateProjection(m_GameCameraWidth, m_GameCameraHeight);

                            if (m_LastAppliedGameRTWidth != m_GameWidth || m_LastAppliedGameRTHeight != m_GameHeight || !m_SceneRenderer->GetRenderTarget(&m_EditorPlayCamera))
                            {
                                m_SceneRenderer->ResizeFramebuffer(&m_EditorPlayCamera, m_GameWidth, m_GameHeight);
                                m_LastAppliedGameRTWidth = m_GameWidth;
                                m_LastAppliedGameRTHeight = m_GameHeight;
                            }
                            m_SceneRenderer->SetCameraDpiScale(&m_EditorPlayCamera, m_GameViewportDpiScale);
                            m_SceneRenderer->ClearGizmoDrawList();
                            m_SceneRenderer->Render(&m_EditorPlayCamera, frameContext, false, gameRT.get());
                        }
                    }
                }
            }
        }

        if (frameContext)
        {
            // Render hosted M8/M9 Asset Editor 3D/Widget previews into their auxiliary shared surfaces
            if (auto *dm = DeviceManager::GetInstance())
            {
                for (auto &[_, ed] : m_HostedAssetEditors)
                {
                    if (!ed.active || !ed.previewRenderer || ed.auxSurfaceId == 0)
                        continue;

                    const uint32_t pw = std::max(64u, ed.previewWidth);
                    const uint32_t ph = std::max(64u, ed.previewHeight);
                    if (!ed.sceneRT || !ed.uiRT || ed.sceneRT->GetWidth() != pw || ed.sceneRT->GetHeight() != ph)
                    {
                        RenderTargetCreateInfo rtInfo = {};
                        rtInfo.width = pw;
                        rtInfo.height = ph;
                        rtInfo.attachments = {
                            FramebufferAttachments{ "[HostAsset Depth]", nri::Format::D32_SFLOAT_S8_UINT, nri::Layout::DEPTH_STENCIL_ATTACHMENT },
                            FramebufferAttachments{ "[HostAsset Color]", nri::Format::RGBA8_UNORM, nri::Layout::COLOR_ATTACHMENT },
                            FramebufferAttachments{ "[HostAsset ID]", nri::Format::R32_UINT, nri::Layout::COLOR_ATTACHMENT }
                        };
                        ed.sceneRT = RenderTarget::Create(rtInfo, "[HostAsset Scene RT]");
                        ed.uiRT = RenderTarget::Create(rtInfo, "[HostAsset UI RT]");
                    }
                    if (!dm->CreateOrResizeAuxSharedSurface(ed.auxSurfaceId, pw, ph))
                        continue;
                    if (Ref<RenderTarget> compRT = dm->GetAuxSharedSurfaceRenderTarget(ed.auxSurfaceId))
                    {
                        ed.previewCamera.UpdateProjection(pw, ph);
                        ed.previewRenderer->BeginFrame();
                        ed.previewRenderer->ClearGizmoDrawList();
                        ed.previewRenderer->Render(&ed.previewCamera, frameContext, ed.sceneRT, ed.uiRT, compRT);
                    }
                }
            }
            // Render isolated RmlUi Live Studio preview into aux shared surface id = 2
            if (m_UiStudioActive && m_UiStudioSession)
            {
                if (auto *dm = DeviceManager::GetInstance())
                {
                    const auto &st = m_UiStudioSession->GetSettings();
                    const uint32_t sw = std::max(64u, st.width);
                    const uint32_t sh = std::max(64u, st.height);
                    if (dm->CreateOrResizeAuxSharedSurface(2, sw, sh))
                    {
                        if (Ref<RenderTarget> studioRT = dm->GetAuxSharedSurfaceRenderTarget(2))
                        {
                            m_UiStudioSession->Render(studioRT.get());
                        }
                    }
                }
            }
            ThumbnailGenerator::Get().ProcessFrame(frameContext);
        }

        // Capture a Scene asset thumbnail from the editor viewport after opening/saving a scene
        if (renderEditorVP && m_PendingSceneThumbnailCapture
            && m_ActiveProject && activeScene
            && !activeScene->IsPlaying()
            && !m_IsInPrefabIsolationMode
            && m_CurrentSceneHandle != AssetHandle(0)
            && !m_CurrentSceneFilepath.empty())
        {
            const auto loadProg = activeScene->GetAssetLoadProgress();
            if (loadProg.allReady && ++m_SceneThumbnailWaitFrames >= 10)
            {
                auto target = m_SceneRenderer->GetRenderTarget(cameraToUse);
                RenderTarget *captureRT = mainFramebuffer ? mainFramebuffer : (target ? target->compositeRT.get() : nullptr);
                auto sceneTexture = captureRT ? captureRT->GetColorAttachment(0) : nullptr;
                auto *dm = DeviceManager::GetInstance();
                if (sceneTexture && sceneTexture->GetHandle() && sceneTexture->GetWidth() > 0 && sceneTexture->GetHeight() > 0
                    && dm && dm->GetDevice() && dm->GetGraphicsQueue())
                {
                    const auto &nri = dm->GetCoreInterface();
                    nri::Device *device = dm->GetDevice();
                    nri::Queue *graphicsQueue = dm->GetGraphicsQueue();
                    const nri::DeviceDesc &deviceDesc = nri.GetDeviceDesc(*device);
                    const nri::TextureDesc &texDesc = nri.GetTextureDesc(*sceneTexture->GetHandle());

                    const uint32_t srcW = static_cast<uint32_t>(sceneTexture->GetWidth());
                    const uint32_t srcH = static_cast<uint32_t>(sceneTexture->GetHeight());
                    const uint32_t rowAlign = std::max(1u, deviceDesc.memoryAlignment.uploadBufferTextureRow);
                    const uint32_t sliceAlign = std::max(1u, deviceDesc.memoryAlignment.uploadBufferTextureSlice);
                    const uint32_t alignedRowPitch = ((srcW * 4u + rowAlign - 1u) / rowAlign) * rowAlign;
                    const uint32_t slicePitch = ((alignedRowPitch * srcH + sliceAlign - 1u) / sliceAlign) * sliceAlign;

                    nri::Buffer *readbackBuf = nullptr;
                    nri::CommandAllocator *allocator = nullptr;
                    nri::CommandBuffer *cmd = nullptr;
                    nri::Fence *fence = nullptr;

                    nri::BufferDesc bufDesc{};
                    bufDesc.size = static_cast<uint64_t>(slicePitch);
                    bufDesc.usage = nri::BufferUsageBits::NONE;

                    nri::FenceDesc fenceDesc{};
                    fenceDesc.initialValue = 0;

                    bool captured = false;
                    std::vector<uint8_t> rawPixels;

                    if (nri.CreateCommittedBuffer(*device, nri::MemoryLocation::HOST_READBACK, 1.0f, bufDesc, readbackBuf) == nri::Result::SUCCESS && readbackBuf
                        && nri.CreateCommandAllocator(*graphicsQueue, allocator) == nri::Result::SUCCESS && allocator
                        && nri.CreateCommandBuffer(*allocator, cmd) == nri::Result::SUCCESS && cmd
                        && nri.CreateFence(*device, fenceDesc, fence) == nri::Result::SUCCESS && fence
                        && nri.BeginCommandBuffer(*cmd, BindlessSystem::GetDescriptorPool()) == nri::Result::SUCCESS)
                    {
                        const nri::AccessLayoutStage prevState{
                            sceneTexture->GetCurrentAccess(),
                            sceneTexture->GetCurrentLayout(),
                            sceneTexture->GetCurrentStages()
                        };
                        const nri::AccessLayoutStage restoreState = (prevState.layout == nri::Layout::UNDEFINED)
                            ? nri::AccessLayoutStage{ nri::AccessBits::COLOR_ATTACHMENT, nri::Layout::COLOR_ATTACHMENT, nri::StageBits::COLOR_ATTACHMENT }
                            : prevState;

                        nri::TextureBarrierDesc preBarrier{};
                        preBarrier.texture = sceneTexture->GetHandle();
                        preBarrier.before = prevState;
                        preBarrier.after = { nri::AccessBits::COPY_SOURCE, nri::Layout::COPY_SOURCE, nri::StageBits::COPY };
                        preBarrier.mipOffset = 0;
                        preBarrier.mipNum = 1;
                        preBarrier.layerOffset = 0;
                        preBarrier.layerNum = 1;
                        preBarrier.planes = nri::PlaneBits::ALL;

                        nri::BarrierDesc barrierDesc{};
                        barrierDesc.textures = &preBarrier;
                        barrierDesc.textureNum = 1;
                        nri.CmdBarrier(*cmd, barrierDesc);

                        nri::TextureDataLayoutDesc dstLayout{};
                        dstLayout.offset = 0;
                        dstLayout.rowPitch = alignedRowPitch;
                        dstLayout.slicePitch = slicePitch;

                        nri::TextureRegionDesc srcRegion{};
                        srcRegion.x = 0;
                        srcRegion.y = 0;
                        srcRegion.z = 0;
                        srcRegion.width = static_cast<nri::Dim_t>(srcW);
                        srcRegion.height = static_cast<nri::Dim_t>(srcH);
                        srcRegion.depth = 1;
                        srcRegion.mipOffset = 0;
                        srcRegion.layerOffset = 0;
                        srcRegion.planes = nri::PlaneBits::ALL;

                        nri.CmdReadbackTextureToBuffer(*cmd, *readbackBuf, dstLayout, *sceneTexture->GetHandle(), srcRegion);

                        nri::TextureBarrierDesc postBarrier{};
                        postBarrier.texture = sceneTexture->GetHandle();
                        postBarrier.before = preBarrier.after;
                        postBarrier.after = restoreState;
                        postBarrier.mipOffset = 0;
                        postBarrier.mipNum = 1;
                        postBarrier.layerOffset = 0;
                        postBarrier.layerNum = 1;
                        postBarrier.planes = nri::PlaneBits::ALL;

                        barrierDesc.textures = &postBarrier;
                        nri.CmdBarrier(*cmd, barrierDesc);
                        sceneTexture->SetCurrentState(restoreState.layout, restoreState.access, restoreState.stages);

                        if (nri.EndCommandBuffer(*cmd) == nri::Result::SUCCESS)
                        {
                            nri::FenceSubmitDesc signalFence{};
                            signalFence.fence = fence;
                            signalFence.value = 1;
                            signalFence.stages = nri::StageBits::COPY;

                            nri::QueueSubmitDesc submitDesc{};
                            submitDesc.commandBuffers = &cmd;
                            submitDesc.commandBufferNum = 1;
                            submitDesc.signalFences = &signalFence;
                            submitDesc.signalFenceNum = 1;

                            nri::Result submitRes = nri::Result::FAILURE;
                            {
                                std::lock_guard<std::mutex> lock(GPUUploadSync::GetQueueMutex());
                                submitRes = nri.QueueSubmit(*graphicsQueue, submitDesc);
                            }

                            if (submitRes == nri::Result::SUCCESS)
                            {
                                nri.Wait(*fence, 1);
                                if (const auto *mapped = static_cast<const uint8_t *>(nri.MapBuffer(*readbackBuf, 0, static_cast<uint64_t>(slicePitch))))
                                {
                                    rawPixels.resize(static_cast<size_t>(srcW) * srcH * 4u);
                                    const bool isBGRA = (texDesc.format == nri::Format::BGRA8_UNORM || texDesc.format == nri::Format::BGRA8_SRGB);
                                    for (uint32_t row = 0; row < srcH; ++row)
                                    {
                                        const uint8_t *srcRow = mapped + static_cast<size_t>(row) * alignedRowPitch;
                                        uint8_t *dstRow = rawPixels.data() + static_cast<size_t>(row) * srcW * 4u;
                                        if (isBGRA)
                                        {
                                            for (uint32_t col = 0; col < srcW; ++col)
                                            {
                                                dstRow[col * 4u + 0u] = srcRow[col * 4u + 2u];
                                                dstRow[col * 4u + 1u] = srcRow[col * 4u + 1u];
                                                dstRow[col * 4u + 2u] = srcRow[col * 4u + 0u];
                                                dstRow[col * 4u + 3u] = 255u;
                                            }
                                        }
                                        else
                                        {
                                            for (uint32_t col = 0; col < srcW; ++col)
                                            {
                                                dstRow[col * 4u + 0u] = srcRow[col * 4u + 0u];
                                                dstRow[col * 4u + 1u] = srcRow[col * 4u + 1u];
                                                dstRow[col * 4u + 2u] = srcRow[col * 4u + 2u];
                                                dstRow[col * 4u + 3u] = 255u;
                                            }
                                        }
                                    }
                                    nri.UnmapBuffer(*readbackBuf);
                                    captured = true;
                                }
                            }
                        }
                    }

                    if (fence) nri.DestroyFence(fence);
                    if (cmd) nri.DestroyCommandBuffer(cmd);
                    if (allocator) nri.DestroyCommandAllocator(allocator);
                    if (readbackBuf) nri.DestroyBuffer(readbackBuf);

                    if (captured)
                    {
                        m_PendingSceneThumbnailCapture = false;

                        std::filesystem::path fullScenePath = m_CurrentSceneFilepath.is_absolute()
                            ? m_CurrentSceneFilepath
                            : m_ActiveProject->GetProjectFilepath(m_CurrentSceneFilepath);
                        fullScenePath = fullScenePath.lexically_normal();

                        const AssetHandle sceneHandle = m_CurrentSceneHandle;
                        const std::filesystem::path cachePath = ThumbnailGenerator::GetCacheFilepath(
                            m_ActiveProject.get(), sceneHandle, fullScenePath);

                        AssetWorker::SubmitBackgroundJob([rawPixels = std::move(rawPixels), srcW, srcH, fullScenePath, cachePath, sceneHandle]() mutable
                        {
                            constexpr uint32_t kThumbSize = 256u;
                            std::vector<uint8_t> thumbPixels(static_cast<size_t>(kThumbSize) * kThumbSize * 4u);
                            const uint32_t side = std::min(srcW, srcH);
                            const uint32_t offX = (srcW - side) / 2u;
                            const uint32_t offY = (srcH - side) / 2u;
                            std::vector<uint8_t> cropPixels(static_cast<size_t>(side) * side * 4u);
                            for (uint32_t row = 0; row < side; ++row)
                            {
                                const uint8_t *srcRow = rawPixels.data() + ((static_cast<size_t>(offY + row) * srcW + offX) * 4u);
                                std::memcpy(cropPixels.data() + static_cast<size_t>(row) * side * 4u, srcRow, static_cast<size_t>(side) * 4u);
                            }
                            texture_utils::DownSample(
                                cropPixels.data(), thumbPixels.data(),
                                static_cast<int>(side), static_cast<int>(side),
                                static_cast<int>(kThumbSize), static_cast<int>(kThumbSize), 4);

                            ThumbnailBinaryData binData{};
                            binData.width = kThumbSize;
                            binData.height = kThumbSize;
                            binData.channels = 4;
                            binData.sourceTimestamp = ThumbnailGenerator::GetFileTimestamp(fullScenePath);
                            binData.assetHandle = static_cast<uint64_t>(sceneHandle);
                            binData.pixels = std::move(thumbPixels);
                            (void)BinarySerializer::SerializeThumbnail(binData, cachePath);
                        });
                    }
                }
            }
        }
    }

    void EditorHostLayer::OnGuiRender()
    {
        if (m_ActiveScene)
        {
            DrawGizmo();
        }
    }

    void EditorHostLayer::SetActiveScene(const Ref<Scene> &scene)
    {
        if (m_ActiveScene == scene)
            return;

        if (!scene)
        {
            if (m_SceneRenderer)
                m_SceneRenderer->SetActiveScene(nullptr);
            if (auto project = Project::GetActive())
                project->SetActiveScene(nullptr);
            GameUISystem::SetSceneContext(nullptr);
            m_ActiveScene.reset();
            BumpSceneRevision();
            SanitizeSelection();
            return;
        }

        // Update active scene
        if (auto project = Project::GetActive())
        {
            scene->PreloadReferencedAssets();
        }

        // Clear references in all systems before changing active scene
        m_SceneRenderer->SetActiveScene(nullptr); // null will clear
        // Reset editor camera post-processing/lens so artistic settings (Bloom, DOF, Vignette)
        // never leak from a previously opened scene into a scene without a primary camera.
        m_EditorCamera.postProcessing = PostProcessing{};
        m_EditorCamera.lens = CameraLens{};
        if (auto project = Project::GetActive())
        {
            project->SetActiveScene(scene);
        }

        // Set new scene
        m_ActiveScene = scene;

        // Update all systems with new scene
        m_SceneRenderer->SetActiveScene(scene);
        GameUISystem::SetSceneContext(scene.get());
        BumpSceneRevision();

        // Re-validate or clear entity handles belonging to any previous scene
        SanitizeSelection();
    }

    bool EditorHostLayer::SceneNew()
    {
        SceneStop();

        m_CurrentSceneFilepath.clear();
        m_CurrentSceneHandle = AssetHandle(0);

        if (auto *cmdMgr = Application::GetCommandManager())
            cmdMgr->ClearSceneHistory();

        // Clear active scene first to release references in renderer
        SetActiveScene(nullptr);

        // Reset scenes - this should trigger destructor
        m_EditorScene.reset();
        m_ActiveScene.reset();

        // Hard purge unused assets (assets not referenced by anything else)
        if (m_ActiveProject)
        {
            AssetManager::GetInstance()->PurgeUnusedAssetsImmediate();

            // Create new editor scene
            m_EditorScene = Scene::Create(m_ActiveProject.get());
            m_EditorScene->handle = AssetHandle();

            // Set as active scene
            SetActiveScene(m_EditorScene);
            return true;
        }

        LOG_ASSERT(m_ActiveProject, "Invalid project!");
        LOG_ASSERT(m_ActiveScene, "Failed to create new scene!");

        return false;
    }

    bool EditorHostLayer::SceneOpen(const std::filesystem::path &filepath)
    {
        if (filepath.empty())
        {
            LOG_ERROR("[EditorHostLayer] Cannot open scene: filepath is empty");
            return false;
        }
        if (filepath.extension() != ".ixscene" && filepath.extension() != ".IXSCENE")
        {
            std::string ext = filepath.extension().string();
            std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (ext != ".ixscene")
            {
                LOG_ERROR("[EditorHostLayer] Invalid scene extension '{}': expected .ixscene", filepath.generic_string());
                return false;
            }
        }
        std::error_code ec;
        if (!std::filesystem::exists(filepath, ec) || !std::filesystem::is_regular_file(filepath, ec))
        {
            LOG_ERROR("[EditorHostLayer] Scene file does not exist: {}", filepath.generic_string());
            return false;
        }

        const AssetHandle sceneHandle = AssetManager::GetInstance()->GetAssetHandle(filepath);
        if (m_CurrentSceneHandle == sceneHandle && m_CurrentSceneHandle != AssetHandle(0))
        {
            LOG_WARN("Dismiss opening current scene {0}", filepath.generic_string());
            return false;
        }

        // Do NOT overwrite m_CurrentSceneHandle until async deserialization succeeds.
        // Submit heavy I/O work to asset worker
        AssetWorker::SubmitJob([this, filepath, sceneHandle]()
        {
            AssetWorker::ReportStatus(std::format("Loading scene {}...", filepath.filename().string()), 0.25f);

            // Precompile any missing or stale shaders off the UI thread so opening a scene never freezes GPUI.
            Shader::PrecompileAllShaders([](size_t done, size_t total, const std::string &name)
            {
                const float ratio = total > 0 ? (0.25f + 0.45f * (static_cast<float>(done) / static_cast<float>(total))) : 0.7f;
                const std::string label = done < total
                    ? std::format("Compiling shaders ({}/{}) {}...", done + 1, total, name)
                    : std::string("Loading scene...");
                AssetWorker::ReportStatus(label, ratio);
            });

            AssetWorker::ReportStatus(std::format("Loading scene {}...", filepath.filename().string()), 0.75f);

            // Load scene on worker thread (I/O happens here)
            Ref<Scene> loadedScene = SceneSerializer::Deserialize(filepath, m_ActiveProject.get());
            if (loadedScene)
            {
                loadedScene->handle = sceneHandle;

                // Submit UI update back to main thread
                Application::SubmitToMainThread([this, loadedScene, filepath, sceneHandle]() mutable
                {
                    // Stop scene
                    if (m_EditorScene)
                        m_EditorScene->OnStop();

                    if (m_ActiveScene)
                        m_ActiveScene->OnStop();

                    // Clear active scene references
                    SetActiveScene(nullptr);

                    if (auto *cmdMgr = Application::GetCommandManager())
                        cmdMgr->ClearSceneHistory();

                    // Reset old scene
                    m_EditorScene.reset();
                    m_ActiveScene.reset();

                    // Copy and activate new scene BEFORE HardPurge so shared assets stay resident
                    m_EditorScene = SceneManager::Copy(loadedScene);
                    m_EditorScene->handle = sceneHandle;
                    m_EditorScene->SetDirtyFlag(false);

                    SetActiveScene(m_EditorScene);

                    loadedScene.reset();

                    m_CurrentSceneFilepath = filepath;
                    m_CurrentSceneHandle = sceneHandle;

                    if (m_ActiveProject)
                    {
                        AssetManager::GetInstance()->PurgeUnusedAssetsImmediate();
                    }
                    AgentController::Get().UpdateSessionMetadata(
                        m_CurrentProjectFilepath.generic_string(),
                        filepath.generic_string());

                    m_PendingSceneThumbnailCapture = true;
                    m_SceneThumbnailWaitFrames = 0;

                    AssetWorker::ReportStatus("Ready", 0.0f);
                });
            }
            else
            {
                LOG_ERROR("[EditorHostLayer] Failed to load scene: {}", filepath.generic_string());
                AssetWorker::ReportStatus("Ready", 0.0f);
            }
        });

        return true;
    }

    bool EditorHostLayer::SceneSave()
    {
        // Save Prefab Scene
        if (m_IsInPrefabIsolationMode)
        {
            if (m_EditingPrefab && m_EditingPrefabHandle != AssetHandle(0))
            {
                const auto &filepath = AssetManager::GetInstance()->GetFilepath(m_EditingPrefabHandle);
                const auto absPath = m_ActiveProject ? m_ActiveProject->GetProjectFilepath(filepath) : filepath;
                if (!absPath.empty())
                {
                    if (AssetManager *am = AssetManager::GetInstance())
                        am->SuppressWatchPath(absPath);
                    if (m_EditingPrefab->Serialize(absPath))
                    {
                        if (auto scene = m_EditingPrefab->GetPrefabScene())
                            scene->SetDirtyFlag(false);
                        if (m_ActiveProject)
                            ThumbnailGenerator::Get().InvalidateThumbnail(m_ActiveProject.get(), m_EditingPrefabHandle, absPath);
                        SceneManager::SyncAllPrefabInstancesAcrossProject(
                            m_ActiveProject.get(),
                            m_EditingPrefabHandle,
                            { m_MainSceneBeforeIsolation.get(), m_EditorScene.get() },
                            m_EditingPrefab);
                        SignalBus::Emit(AssetChangeSignal{ m_EditingPrefabHandle, AssetType::Prefab });
                        BumpSceneRevision();
                        return true;
                    }
                }
            }

            return false;
        }

        // Main Scene:
        // 1. Save current scene if the Current Scene Handle is the same with the current scene
        Ref<Scene> currentScene = m_EditorScene ? m_EditorScene : m_ActiveScene;
        const AssetHandle activeSceneHandle = currentScene ? currentScene->handle : AssetHandle(0);

        if (m_CurrentSceneHandle != AssetHandle(0)
            && m_CurrentSceneHandle == activeSceneHandle
            && !m_CurrentSceneFilepath.empty())
        {
            return SceneSave(m_CurrentSceneFilepath);
        }

        // 2. Open a File Save Dialog to save current scene if the Current Scene Handle is different (not saved yet to disk)
        return false;
    }

    bool EditorHostLayer::SceneSave(const std::filesystem::path &filepath)
    {
        if (filepath.empty())
        {
            LOG_ERROR("[EditorHostLayer] Cannot save scene: filepath is empty");
            return false;
        }

        std::filesystem::path path = filepath;
        std::string lowerExt = path.extension().string();
        std::transform(lowerExt.begin(), lowerExt.end(), lowerExt.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (lowerExt != ".ixscene")
        {
            path += ".ixscene";
        }

        Ref<Scene> sceneToSave = m_EditorScene ? m_EditorScene : m_ActiveScene;
        if (!sceneToSave)
        {
            LOG_ERROR("[EditorHostLayer] Cannot save scene: no active scene");
            return false;
        }

        if (!m_ActiveProject)
        {
            m_ActiveProject = Project::GetActive();
        }

        if (!m_ActiveProject)
        {
            LOG_ERROR("[EditorHostLayer] Cannot save scene: no active project");
            return false;
        }

        SceneSerializer serializer(sceneToSave, m_ActiveProject.get());
        if (!serializer.Serialize(path))
        {
            LOG_ERROR("[EditorHostLayer] Failed to serialize scene to: {}", path.generic_string());
            return false;
        }

        if (sceneToSave->handle == AssetHandle(0))
        {
            sceneToSave->handle = AssetHandle();
        }

        if (AssetManager *am = AssetManager::GetInstance())
        {
            AssetHandle existingHandle = am->GetAssetHandle(path);
            if (existingHandle != AssetHandle(0))
            {
                sceneToSave->handle = existingHandle;
            }
            else
            {
                const auto relPath = m_ActiveProject->GetProjectRelativeFilepath(path);
                AssetMetaData meta(relPath, AssetType::Scene);
                am->AssignMetaData(sceneToSave->handle, meta);
            }
        }

        if (m_EditorScene)
        {
            m_EditorScene->handle = sceneToSave->handle;
            m_EditorScene->SetDirtyFlag(false);
        }
        if (m_ActiveScene)
        {
            m_ActiveScene->handle = sceneToSave->handle;
            m_ActiveScene->SetDirtyFlag(false);
        }

        m_CurrentSceneFilepath = path;
        m_CurrentSceneHandle = sceneToSave->handle;
        m_PendingSceneThumbnailCapture = true;
        m_SceneThumbnailWaitFrames = 0;

        LOG_INFO("[EditorHostLayer] Scene saved successfully: {}", path.generic_string());
        return true;
    }

    AssetHandle EditorHostLayer::GetActiveSceneHandle() const
    {
        Ref<Scene> currentScene = m_EditorScene ? m_EditorScene : m_ActiveScene;
        return currentScene ? currentScene->handle : AssetHandle(0);
    }

    bool EditorHostLayer::IsCurrentSceneSaved() const
    {
        Ref<Scene> currentScene = m_EditorScene ? m_EditorScene : m_ActiveScene;
        const AssetHandle activeSceneHandle = currentScene ? currentScene->handle : AssetHandle(0);
        return m_CurrentSceneHandle != AssetHandle(0)
            && m_CurrentSceneHandle == activeSceneHandle
            && !m_CurrentSceneFilepath.empty();
    }

    void EditorHostLayer::ScenePlay()
    {
        SceneStop();
        if (!m_EditorScene)
        {
            LOG_WARN("[EditorHostLayer] Cannot play: m_EditorScene is null");
            return;
        }
        m_FixedUpdateAccumulator = 0.0f;
        m_PieEjected = false;
        Ref<Scene> playScene = SceneManager::Copy(m_EditorScene);
        if (playScene)
        {
            SetActiveScene(playScene);
            m_ActiveScene->OnStart(ESceneState::Play);
            InputSystem::SetCursorMode(CursorMode::Disabled);
        }
    }

    void EditorHostLayer::SceneSimulate()
    {
        SceneStop();
        if (!m_EditorScene)
        {
            LOG_WARN("[EditorHostLayer] Cannot simulate: m_EditorScene is null");
            return;
        }
        m_FixedUpdateAccumulator = 0.0f;
        m_PieEjected = false;
        Ref<Scene> simScene = SceneManager::Copy(m_EditorScene);
        if (simScene)
        {
            SetActiveScene(simScene);
            m_ActiveScene->OnStart(ESceneState::Simulate);
        }
    }

    void EditorHostLayer::SceneStop()
    {
        lua::ClearUIEventRefs();
        GameUISystem::ClearAllDataModels();
        InputSystem::ResetCursorState();
        m_FixedUpdateAccumulator = 0.0f;
        m_PieEjected = false;

        if (m_EditorScene)
            m_EditorScene->OnStop();

        if (m_ActiveScene)
            m_ActiveScene->OnStop();

        SetActiveScene(m_EditorScene);
    }

    void EditorHostLayer::ScenePause()
    {
        m_FixedUpdateAccumulator = 0.0f;
        if (m_ActiveScene)
        {
            m_ActiveScene->Pause();
        }
    }

    void EditorHostLayer::SceneStepFrame(int frames)
    {
        if (m_ActiveScene)
        {
            m_ActiveScene->StepFrame(frames);
        }
    }

    void EditorHostLayer::SetPieEjected(bool ejected)
    {
        if (!m_ActiveScene || (!m_ActiveScene->IsPlaying() && !m_ActiveScene->IsPaused()))
        {
            m_PieEjected = false;
            return;
        }

        if (m_PieEjected == ejected)
            return;

        m_PieEjected = ejected;
        if (m_PieEjected)
        {
            if (Entity primaryCam = m_ActiveScene->GetPrimaryCamera(); primaryCam.IsValid())
            {
                const auto &tr = primaryCam.GetTransform();
                m_EditorCamera.position = tr.world.translation;
                const glm::vec3 euler = glm::eulerAngles(tr.world.rotation);
                m_EditorCamera.pitch = euler.x;
                m_EditorCamera.yaw = euler.y;
                m_EditorCamera.UpdateView();
            }
            InputSystem::SetGameplayInputEnabled(false);
            InputSystem::SetCursorMode(CursorMode::Normal);
        }
        else if (m_ActiveScene->IsPlaying())
        {
            InputSystem::SetCursorMode(CursorMode::Disabled);
        }
    }

    int EditorHostLayer::SceneGetState()
    {
        if (m_ActiveScene)
        {
            return static_cast<int>(m_ActiveScene->GetState());
        }

        return static_cast<int>(ESceneState::Stop);
    }

    Ref<Scene> EditorHostLayer::GetActiveScene()
    {
        return m_ActiveScene;
    }

    void EditorHostLayer::OnEvent(Event &e)
    {
        if (m_ActiveScene && m_ActiveScene->IsRunning() && InputSystem::IsGameplayInputEnabled())
            return;

        EventDispatcher dispatcher(e);

        // =============================
        // Keyboard Event
        // =============================
        dispatcher.Dispatch<KeyPressedEvent>([this](KeyPressedEvent &event)
        {
            auto *imguiLayer = Application::GetInstance()->GetImGuiLayer();
            if (imguiLayer && imguiLayer->WantCaptureKeyboard())
                return false;

            const bool control = InputSystem::IsModifierPressed(KeyMod::Control);
            const bool shift = InputSystem::IsModifierPressed(KeyMod::LeftShift) || InputSystem::IsModifierPressed(KeyMod::RightShift);
            const bool alt = InputSystem::IsModifierPressed(KeyMod::LeftAlt) || InputSystem::IsModifierPressed(KeyMod::RightAlt);

            m_MultiSelect = shift;

            if (event.GetRepeatCount() == 0 && !control && !shift && !alt && !m_EditorCamera.mouse.rightButtonDown && !m_EditorCamera.mouse.middleButtonDown)
            {
                switch (event.GetKeyCode())
                {
                case Key::Space:
                    CycleGizmoOperation();
                    return true;
                case Key::Escape:
                    SetGizmoOperation(static_cast<int>(GizmoOperation::NONE));
                    return true;
                case Key::Q:
                    SetGizmoOperation(static_cast<int>(GizmoOperation::BOUND_SIZING_2D));
                    return true;
                case Key::B:
                    SetGizmoOperation(static_cast<int>(GizmoOperation::BOUND_SIZING_3D));
                    return true;
                case Key::T:
                    SetGizmoOperation(static_cast<int>(GizmoOperation::TRANSLATE));
                    return true;
                case Key::R:
                    SetGizmoOperation(static_cast<int>(GizmoOperation::ROTATE));
                    return true;
                case Key::E:
                    SetGizmoOperation(static_cast<int>(GizmoOperation::SCALE));
                    return true;
                default:
                    break;
                }
            }

            switch (event.GetKeyCode())
            {
            case Key::F:
            {
                FocusSelectedEntity();
                break;
            }
            }
            return false;
        });

        // =============================
        // Mouse Scrolled Event
        // =============================
        dispatcher.Dispatch<MouseScrolledEvent>([this, &e](MouseScrolledEvent &event)
        {
            if (e.GetSource() != EventSource::Viewport && e.GetSource() != EventSource::Editor)
                return false;

            auto *imguiLayer = Application::GetInstance()->GetImGuiLayer();
            if (imguiLayer && imguiLayer->WantCaptureMouse())
                return false;

            if (m_PhysicsGrab.active)
            {
                m_PhysicsGrab.grabDistance = glm::clamp(m_PhysicsGrab.grabDistance + event.GetYOffset() * std::max(m_PhysicsGrab.grabDistance * 0.15f, 0.25f), 0.5f, 100.0f);
                return true;
            }

            if (m_GizmoOperation != GizmoOperation::NONE && (m_Gizmo.IsManipulating() || m_IsGizmoManipulating))
                return false;

            auto roundScroll = [](float v) -> int {
                if (std::abs(v) <= 0.001f)
                    return 0;
                int rounded = static_cast<int>(std::round(v));
                if (rounded == 0)
                    rounded = (v > 0.0f) ? 1 : -1;
                return rounded;
            };
            m_EditorCamera.mouse.scroll.x += roundScroll(event.GetXOffset());
            m_EditorCamera.mouse.scroll.y += roundScroll(event.GetYOffset());
            return false;
        });

        // =============================
        // Mouse Button Event
        // =============================
        dispatcher.Dispatch<MouseButtonPressedEvent>([this, &e](MouseButtonPressedEvent &event)
        {
            if (auto *dm = DeviceManager::GetInstance(); dm && dm->IsOffscreen())
                return false;

            if (e.GetSource() != EventSource::Viewport)
                return false;

            // In embedded mode the Rust host performs modifier-aware selection.
            // Injected mouse events still flow through this layer for camera and gizmo input.
            if (m_ExternalSelectionManaged)
                return false;

            if (event.GetButton() == Mouse::ButtonLeft)
            {
                auto scene = GetActiveScene();

                // Picking is disabled while playing scene unless PIE camera is ejected
                if (!scene || (SceneGetState() == static_cast<int>(ESceneState::Play) && !m_PieEjected))
                    return false;

                auto *imguiLayer = Application::GetInstance()->GetImGuiLayer();
                if (imguiLayer && imguiLayer->WantCaptureMouse())
                    return false;

                if (m_IsGizmoManipulating || m_IsGizmoBeingUse)
                    return false;

                // Don't pick if right or middle mouse button is pressed (orbit/pan)
                if (InputSystem::IsMouseButtonPressed(Mouse::ButtonRight) || InputSystem::IsMouseButtonPressed(Mouse::ButtonMiddle))
                    return false;

                // Alt + LMB drag orbits the selection in Fly mode; never pick in that case.
                if ((SDL_GetModState() & SDL_KMOD_ALT) != 0 || InputSystem::IsModifierPressed(KeyMod::LeftAlt)
                    || InputSystem::IsModifierPressed(KeyMod::RightAlt))
                    return false;

                const glm::ivec2 mousePos = InputSystem::GetMousePosition();
                if (mousePos.x < 0 || mousePos.y < 0 || mousePos.x >= static_cast<int>(m_Width) || mousePos.y >= static_cast<int>(m_Height))
                    return false;

                const auto now = std::chrono::steady_clock::now();
                const float elapsedMs = std::chrono::duration<float, std::milli>(now - m_LastClickTime).count();
                const float clickDist = glm::distance(glm::vec2(mousePos), glm::vec2(m_LastClickPos));
                const bool isDoubleClick = (elapsedMs < 350.0f) && (clickDist < 5.0f);
                m_LastClickTime = now;
                m_LastClickPos = mousePos;

                // Read SDL's live modifier state as well as the cached input state. The
                // viewport is hosted in a native child window, so a key event can be
                // delivered through a different focus path than the mouse event.
                const SDL_Keymod liveModifiers = SDL_GetModState();
                m_MultiSelect = (liveModifiers & SDL_KMOD_SHIFT) != 0 || InputSystem::IsModifierPressed(KeyMod::Shift);

                const uint64_t pickedUuid = static_cast<uint64_t>(PickEntity(static_cast<float>(mousePos.x), static_cast<float>(mousePos.y),
                    m_Width, m_Height, isDoubleClick, m_MultiSelect));

                Entity pickedEntity = (pickedUuid != 0xFFFFFFFFu && pickedUuid != 0)
                    ? SceneManager::GetEntity(scene.get(), UUID(pickedUuid))
                    : Entity{};

                if (!m_MultiSelect)
                {
                    // A plain click on the selected entity toggles it off. Clicking
                    // empty space also clears the complete selection.
                    if (pickedEntity.IsValid() && IsEntitySelected(pickedEntity.GetUUID()))
                        ClearSelectionFromViewport();
                    else
                        SelectSingleEntityFromViewport(
                            pickedEntity.IsValid()
                            ? pickedEntity.GetUUID()
                            : UUID(0)
                        );
                }
                else if (pickedEntity.IsValid())
                {
                    // Shift/Ctrl both use the same toggle behavior in the viewport:
                    // add an unselected entity and remove an already selected one.
                    if (IsEntitySelected(pickedEntity.GetUUID()))
                        DeselectEntityFromViewport(pickedEntity.GetUUID());
                    else
                        AddEntityToSelectionFromViewport(pickedEntity.GetUUID());
                }
            }

            return false;
        });
    }

    UUID EditorHostLayer::PickEntity(float mouseX, float mouseY, uint32_t viewportWidth, uint32_t viewportHeight, bool isDoubleClick, bool isShiftDown)
    {
        auto *imguiLayer = Application::GetInstance()->GetImGuiLayer();
        if (imguiLayer && imguiLayer->WantCaptureMouse())
            return UUID(0);

        if (m_GizmoOperation != GizmoOperation::NONE && (m_Gizmo.IsManipulating() || m_Gizmo.IsHovered() || m_IsGizmoBeingUse))
            return UUID(0);

        Ref<Scene> scene = GetActiveScene();
        if (!scene || !scene->registry || !m_SceneRenderer)
            return UUID(0);

        auto target = m_SceneRenderer->GetRenderTarget(&m_EditorCamera);
        if (!target || !target->sceneRT)
            return UUID(0);

        // Check world-space editor icons first (cameras, lights, volumes) so clicking them is always reliable
        if (!scene->IsPlaying() && m_SceneRenderer && m_SceneRenderer->sceneRenderSettings.showWorldIcons)
        {
            const UUID iconHit = SceneRenderer::PickWorldIcon(scene.get(), &m_EditorCamera, mouseX, mouseY, viewportWidth, viewportHeight);
            if (iconHit != UUID(0))
                return iconHit;
        }

        Ref<Texture> objectIdTexture = (target->msaaSampleCount > 1 && target->objectIdResolveRT)
            ? target->objectIdResolveRT->GetColorAttachment(0)
            : target->sceneRT->GetColorAttachment(1);

        if (!objectIdTexture || !objectIdTexture->GetHandle() || objectIdTexture->GetCreateInfo().sampleCount > 1)
            return UUID(0);

        const int texWidth = objectIdTexture->GetWidth();
        const int texHeight = objectIdTexture->GetHeight();

        if (viewportWidth == 0 || viewportHeight == 0 || texWidth <= 0 || texHeight <= 0)
            return UUID(0);

        const int pixelX = std::clamp(static_cast<int>((mouseX / static_cast<float>(viewportWidth)) * static_cast<float>(texWidth)), 0, texWidth - 1);
        const int pixelY = std::clamp(static_cast<int>((mouseY / static_cast<float>(viewportHeight)) * static_cast<float>(texHeight)), 0, texHeight - 1);

        auto *dm = DeviceManager::GetInstance();
        nri::Device *device = dm ? dm->GetDevice() : nullptr;
        if (!device || !dm)
            return UUID(0);

        nri::Queue *graphicsQueue = dm->GetGraphicsQueue();
        if (!graphicsQueue)
            return UUID(0);

        uint32_t pickedObjectId = 0xFFFFFFFFu;
        nri::ReadbackTextureToHostMemoryDesc readbackDesc{};
        readbackDesc.srcTexture = objectIdTexture->GetHandle();
        readbackDesc.dstData = &pickedObjectId;
        readbackDesc.srcRegion = { (nri::Dim_t)pixelX, (nri::Dim_t)pixelY, 0, 1, 1, 1, 0, 0 };
        readbackDesc.dstRowPitch = sizeof(uint32_t);

        dm->WaitForIdle();
        {
            auto &queueMutex = GPUUploadSync::GetQueueMutex();
            std::lock_guard<std::mutex> lock(queueMutex);
            dm->GetCoreInterface().ReadbackTextureToHostMemory(*graphicsQueue, &readbackDesc, 1);
        }

        if (pickedObjectId == 0xFFFFFFFFu)
        {
            return UUID(0);
        }

        Entity pickedEntity = {};
        scene->registry->view<IDComponent>().each([&](const entt::entity e, const auto &id)
        {
            if (pickedEntity.IsValid())
                return;

            const auto objectId = static_cast<uint32_t>(static_cast<uint64_t>(id.uuid));
            if (objectId == pickedObjectId && !id.IsInType(EntityType_Folder))
            {
                pickedEntity = Entity{ e, scene.get() };
            }
        });

        if (!pickedEntity.IsValid())
            return UUID(0);

        Entity targetSelection = pickedEntity;

        // Single click: prefer selecting the direct parent group first.
        // Double click: select the exact clicked entity.
        if (!isDoubleClick && !isShiftDown)
        {
            const auto parent = pickedEntity.GetParentUUID();
            if (parent != UUID(0))
            {
                if (Entity parentEntity = SceneManager::GetEntity(scene.get(), parent); parentEntity.IsValid())
                {
                    // If the parent is already selected, subsequent click selects the clicked child
                    if (IsEntitySelected(parentEntity.GetUUID()))
                    {
                        targetSelection = pickedEntity;
                    }
                    else
                    {
                        targetSelection = parentEntity;
                    }
                }
            }
        }

        return targetSelection.GetUUID();
    }

    bool EditorHostLayer::IsEntitySelected(UUID uuid) const
    {
        return m_SelectedEntities.find(uuid) != m_SelectedEntities.end();
    }

    void EditorHostLayer::SanitizeSelection()
    {
        if (m_SelectedEntities.empty())
            return;

        Scene *activePtr = m_ActiveScene.get();
        bool changed = false;
        std::vector<UUID> toRebind;
        for (auto it = m_SelectedEntities.begin(); it != m_SelectedEntities.end();)
        {
            const UUID uuid = it->first;
            const Entity &ent = it->second;
            // Validate scene pointer before IsValid() so a destroyed Play/Simulate scene is never dereferenced.
            if (!activePtr || ent.GetScene() != activePtr || !ent.IsValid())
            {
                it = m_SelectedEntities.erase(it);
                if (activePtr)
                    toRebind.push_back(uuid);
                changed = true;
            }
            else
            {
                ++it;
            }
        }

        if (activePtr && !toRebind.empty())
        {
            for (UUID uuid : toRebind)
            {
                Entity rebound = SceneManager::GetEntity(activePtr, uuid);
                if (rebound.IsValid())
                    m_SelectedEntities[uuid] = rebound;
            }
        }

        if (changed && !m_SelectedEntities.contains(m_PrimarySelectedEntity))
            m_PrimarySelectedEntity = m_SelectedEntities.empty() ? UUID(0) : m_SelectedEntities.begin()->first;

        if (changed && m_SceneRenderer)
        {
            m_SceneRenderer->ClearSelectedEntities();
            for (const auto &[_, ent] : m_SelectedEntities)
            {
                if (ent.IsValid())
                    m_SceneRenderer->SetSelectedEntity(ent);
            }
        }

        if (changed && m_SelectedEntities.empty())
        {
            m_IsGizmoManipulating = false;
            m_IsGizmoBeingUse = false;
            m_Gizmo.ClearDrawList();
            m_Gizmo.ResetInteraction();
            m_Gizmo.SetOperation(GizmoOperation::NONE);
            m_ComponentGizmo.ResetInteraction();
            m_MeshSnapTool.ResetInteraction();
            m_CombinedGizmoDrawList.Clear();
            m_ActiveOverlayInfo.Clear();
        }
    }

    Entity EditorHostLayer::ApplySingleSelection(Entity entity)
    {
        if (!entity.IsValid())
        {
            SyncClearSelection();
            return Entity{};
        }

        // This API is also used by the hierarchy-to-native synchronization.
        // It must be idempotent; viewport click toggling is handled explicitly
        // in OnEvent before calling the explicit viewport toggle methods.
        m_PrimarySelectedEntity = entity.GetUUID();
        if (m_SelectedEntities.size() == 1 && IsEntitySelected(entity.GetUUID()))
        {
            ApplyGizmoOperation();
            return entity;
        }

        if (entity.IsValid())
        {
            m_SelectedEntities.clear();
            if (m_SceneRenderer)
                m_SceneRenderer->ClearSelectedEntities();

            m_SelectedEntities[entity.GetUUID()] = entity;
            m_PrimarySelectedEntity = entity.GetUUID();
            if (m_SceneRenderer)
                m_SceneRenderer->SetSelectedEntity(entity);
        }

        ApplyGizmoOperation();

        return entity;
    }

    void EditorHostLayer::SelectSingleEntityFromViewport(UUID uuid)
    {
        Ref<Scene> scene = GetActiveScene();
        if (!scene)
            return;

        Entity entity = ApplySingleSelection(SceneManager::GetEntity(scene.get(), uuid));
        if (m_EntitySelectedCallback)
        {
            m_EntitySelectedCallback(
                entity.IsValid() ? static_cast<uint64_t>(entity.GetUUID()) : 0,
                false
            );
        }
    }

    void EditorHostLayer::SyncSingleSelection(UUID uuid)
    {
        Ref<Scene> scene = GetActiveScene();
        if (scene)
            ApplySingleSelection(SceneManager::GetEntity(scene.get(), uuid));
    }

    void EditorHostLayer::AddEntityToSelectionFromViewport(UUID uuid)
    {
        Ref<Scene> scene = GetActiveScene();
        if (!scene)
            return;

        Entity entity = SceneManager::GetEntity(scene.get(), uuid);
        if (!entity.IsValid())
            return;

        m_SelectedEntities[uuid] = entity;
        m_PrimarySelectedEntity = uuid;
        if (m_SceneRenderer)
            m_SceneRenderer->SetSelectedEntity(entity);

        ApplyGizmoOperation();

        if (m_EntitySelectedCallback)
            m_EntitySelectedCallback(static_cast<uint64_t>(uuid), true);
    }

    void EditorHostLayer::DeselectEntityFromViewport(UUID uuid)
    {
        auto it = m_SelectedEntities.find(uuid);
        if (it != m_SelectedEntities.end())
        {
            if (m_SceneRenderer)
                m_SceneRenderer->UnselectEntity(it->second);
            m_SelectedEntities.erase(it);
            if (m_PrimarySelectedEntity == uuid)
                m_PrimarySelectedEntity = m_SelectedEntities.empty() ? UUID(0) : m_SelectedEntities.begin()->first;

            // Any explicit deselection returns to the safe picking mode.
            SetGizmoOperation(static_cast<int>(GizmoOperation::NONE));

            if (m_EntitySelectedCallback)
                m_EntitySelectedCallback(static_cast<uint64_t>(uuid), true);
        }
    }

    void EditorHostLayer::ClearSelectionFromViewport()
    {
        m_SelectedEntities.clear();
        m_PrimarySelectedEntity = UUID(0);
        m_IsGizmoManipulating = false;
        m_IsGizmoBeingUse = false;

        // Clear GIZMO Operation and notify the host toolbar.
        SetGizmoOperation(static_cast<int>(GizmoOperation::NONE));

        if (m_SceneRenderer)
            m_SceneRenderer->ClearSelectedEntities();

        if (m_EntitySelectedCallback)
            m_EntitySelectedCallback(0, false);
    }

    void EditorHostLayer::SyncClearSelection()
    {
        m_SelectedEntities.clear();
        m_PrimarySelectedEntity = UUID(0);
        m_IsGizmoManipulating = false;
        m_IsGizmoBeingUse = false;

        // Managed synchronization must not change the user's active tool (m_GizmoOperation).
        // Clear the active gizmo draw list and interaction so nothing renders when empty.
        m_Gizmo.ClearDrawList();
        m_Gizmo.ResetInteraction();
        m_Gizmo.SetOperation(GizmoOperation::NONE);
        m_ComponentGizmo.ResetInteraction();
        m_MeshSnapTool.ResetInteraction();
        m_CombinedGizmoDrawList.Clear();
        m_ActiveOverlayInfo.Clear();

        if (m_SceneRenderer)
            m_SceneRenderer->ClearSelectedEntities();
    }

    void EditorHostLayer::SyncSelectedEntities(const uint64_t *uuids, uint32_t count)
    {
        m_SelectedEntities.clear();
        m_PrimarySelectedEntity = UUID(0);
        if (m_SceneRenderer)
            m_SceneRenderer->ClearSelectedEntities();

        if (!uuids || count == 0)
        {
            m_Gizmo.SetOperation(GizmoOperation::NONE);
            return;
        }

        Ref<Scene> scene = GetActiveScene();
        if (!scene)
        {
            m_Gizmo.SetOperation(GizmoOperation::NONE);
            return;
        }

        for (uint32_t i = 0; i < count; ++i)
        {
            UUID uuid(uuids[i]);
            Entity entity = SceneManager::GetEntity(scene.get(), uuid);
            if (entity.IsValid())
            {
                m_SelectedEntities[uuid] = entity;
                m_PrimarySelectedEntity = uuid;
                if (m_SceneRenderer)
                    m_SceneRenderer->SetSelectedEntity(entity);
            }
        }

        if (m_SelectedEntities.empty())
        {
            m_Gizmo.SetOperation(GizmoOperation::NONE);
        }
        else
        {
            ApplyGizmoOperation();
        }
    }

    uint32_t EditorHostLayer::GetSelectedEntities(uint64_t *outUuids, uint32_t maxCount) const
    {
        if (!outUuids || maxCount == 0)
            return static_cast<uint32_t>(m_SelectedEntities.size());

        uint32_t count = 0;
        for (const auto &[uuid, entity] : m_SelectedEntities)
        {
            if (count >= maxCount)
                break;
            outUuids[count++] = static_cast<uint64_t>(uuid);
        }
        return count;
    }

    uint32_t EditorHostLayer::GetSelectedEntityCount() const
    {
        return static_cast<uint32_t>(m_SelectedEntities.size());
    }

    bool EditorHostLayer::ProjectSave()
    {
        // Automatically save current scene
        return Project::SaveActive();
    }

    bool EditorHostLayer::ProjectClose()
    {
        if (!m_ActiveProject && !Project::GetActive())
            return false;

        if (m_GIBaker.IsBaking())
            m_GIBaker.CancelBake();

        m_PhysicsGrab = {};
        m_ComponentGizmo.ResetInteraction();
        m_MeshSnapTool.ResetInteraction();

        // Stop scene before releasing resources
        if (m_EditorScene)
            m_EditorScene->OnStop();

        if (m_ActiveScene)
            m_ActiveScene->OnStop();

        // Do NOT force-save dirty assets here — the editor UI prompts the user explicitly.

        // Clear root handles FIRST so nothing keeps old project assets pinned
        m_CurrentSceneHandle = AssetHandle(0);
        m_EditingPrefabHandle = AssetHandle(0);

        m_SelectedEntities.clear();
        if (auto *dm = DeviceManager::GetInstance())
        {
            for (const auto &[_, ed] : m_HostedAssetEditors)
            {
                if (ed.auxSurfaceId != 0)
                    dm->DestroyAuxSharedSurface(ed.auxSurfaceId);
            }
        }
        m_HostedAssetEditors.clear();
        m_UiStudioSession.reset();
        m_UiStudioActive = false;
        if (auto *dm = DeviceManager::GetInstance())
            dm->DestroyAuxSharedSurface(2);
        m_EditingPrefab.reset();
        m_MainSceneBeforeIsolation.reset();

        if (auto *cmdMgr = Application::GetCommandManager())
            cmdMgr->ClearAll();
        ThumbnailGenerator::Get().Shutdown();

        SetActiveScene(nullptr);
        if (auto *nm = NetworkManager::GetInstance())
            nm->SetActiveScene(nullptr);

        m_EditorScene.reset();
        m_ActiveScene.reset();

        if (m_SceneRenderer)
            m_SceneRenderer->ReleaseProjectResources();

        if (auto *am = AssetManager::GetInstance())
            am->Reset();

        // Reset everything
        m_ActiveProject.reset();
        Project::CloseActive();

        m_CurrentProjectFilepath.clear();
        m_CurrentSceneFilepath.clear();
        m_IsInPrefabIsolationMode = false;
        m_PendingSceneThumbnailCapture = false;
        m_SceneThumbnailWaitFrames = 0;
        if (m_SceneRenderer)
            m_SceneRenderer->SetPrefabIsolationMode(false);

        return true;
    }

    void EditorHostLayer::OnOpenProject()
    {
        // TODO: Reload project files

        // Get Project default scene (use immediate load for synchronous path)
        m_ActiveProject = Project::GetActive();
        LOG_ASSERT(m_ActiveProject, "Invalid active project!");
        if (!m_ActiveProject)
        {
            return;
        }

        AssetHandle defaultSceneHandle = m_ActiveProject->GetInfo().defaultSceneHandle;
        if (defaultSceneHandle != AssetHandle(0))
        {
            const auto &[assetFilepath, assetType] = AssetManager::GetInstance()->GetMetaData(defaultSceneHandle);
            const std::filesystem::path scenePath = assetFilepath.empty()
                ? std::filesystem::path{}
                : m_ActiveProject->GetProjectFilepath(assetFilepath);
            Ref<Scene> activeScene = scenePath.empty()
                ? nullptr
                : SceneSerializer::Deserialize(scenePath, m_ActiveProject.get());
            if (activeScene)
            {
                m_EditorScene = activeScene;
                m_EditorScene->handle = defaultSceneHandle;
                m_EditorScene->SetDirtyFlag(false);
                SetActiveScene(m_EditorScene);

                m_CurrentSceneFilepath = scenePath;
                m_CurrentSceneHandle = defaultSceneHandle;
            }
            else
            {
                // Create a default scene if load failed
                SceneNew();
            }
        }
        else
        {
            // Create a default scene
            SceneNew();
        }

        LoadGameSettings();
    }

    void EditorHostLayer::OnOpenProjectWithScene(
        const Ref<Project> &project,
        const Ref<Scene> &preloadedScene,
        const std::filesystem::path &scenePath,
        AssetHandle sceneHandle)
    {
        m_ActiveProject = project ? project : Project::GetActive();
        if (!m_ActiveProject)
            return;

        if (preloadedScene)
        {
            Ref<Scene> srcScene = preloadedScene;
            m_EditorScene = SceneManager::Copy(srcScene);
            m_EditorScene->handle = sceneHandle;
            m_EditorScene->SetDirtyFlag(false);
            SetActiveScene(m_EditorScene);
            m_CurrentSceneFilepath = scenePath;
            m_CurrentSceneHandle = sceneHandle;
        }
        else
        {
            SceneNew();
        }

        LoadGameSettings();
        BumpSceneRevision();
    }

    bool EditorHostLayer::LoadGameSettings()
    {
        if (!m_ActiveProject || !m_SceneRenderer)
            return false;

        const std::filesystem::path gameSettingsPath = m_ActiveProject->GetDirectory() / "GameSettings.ign";
        if (!std::filesystem::exists(gameSettingsPath))
            return false;

        const bool loaded = m_SceneRenderer->sceneRenderSettings.DeserializeFromFile(gameSettingsPath);
        if (loaded)
        {
            m_SceneRenderer->sceneRenderSettings.SyncToScene(m_ActiveScene.get(), &m_EditorCamera);
            m_ResizePending = true;
            m_ResizeStableFrames = 6;
        }
        return loaded;
    }

    bool EditorHostLayer::SaveGameSettings()
    {
        if (!m_ActiveProject || !m_SceneRenderer)
            return false;

        const std::filesystem::path gameSettingsPath = m_ActiveProject->GetDirectory() / "GameSettings.ign";
        m_SceneRenderer->sceneRenderSettings.SerializeToFile(gameSettingsPath);
        return true;
    }

    void EditorHostLayer::DrawGizmo()
    {
        if (!m_ActiveScene)
            return;

        UpdateHostGizmo();
    }

    void EditorHostLayer::UpdateHostGizmo()
    {
        if (!m_ActiveScene)
            return;

        SanitizeSelection();

        const float vpW = static_cast<float>(std::max(1u, m_Width));
        const float vpH = static_cast<float>(std::max(1u, m_Height));

        auto view = m_EditorCamera.GetView();
        auto &projection = m_EditorCamera.GetProjection();

        // Setup gizmo
        GizmoInfo gizmoInfo;
        gizmoInfo.cameraView = view;
        gizmoInfo.cameraProjection = projection;
        gizmoInfo.cameraPosition = m_EditorCamera.position;
        gizmoInfo.cameraForward = m_EditorCamera.GetForwardDirection();
        gizmoInfo.cameraType = m_EditorCamera.projectionType;
        gizmoInfo.viewRect = Rect({ 0, 0 }, { vpW, vpH });

        const glm::ivec2 mousePos = InputSystem::GetMousePosition();
        gizmoInfo.mousePos = glm::vec2(static_cast<float>(mousePos.x), static_cast<float>(mousePos.y));
        gizmoInfo.mouseDown = InputSystem::IsMouseButtonPressed(Mouse::ButtonLeft);
        const bool flyAltOrbiting = (m_EditorCamera.GetNavigationMode() == EditorCamera::NavigationMode::Fly)
            && (InputSystem::IsModifierPressed(KeyMod::LeftAlt) || InputSystem::IsModifierPressed(KeyMod::RightAlt));
        gizmoInfo.viewportHovered = !m_IsCameraNavigating && !flyAltOrbiting && gizmoInfo.viewRect.Contains(gizmoInfo.mousePos);
        gizmoInfo.shiftDown = InputSystem::IsModifierPressed(KeyMod::Shift);
        gizmoInfo.ctrlDown = InputSystem::IsModifierPressed(KeyMod::Control);
        gizmoInfo.altDown = InputSystem::IsModifierPressed(KeyMod::LeftAlt) || InputSystem::IsModifierPressed(KeyMod::RightAlt);
        gizmoInfo.hasExplicitInput = true;

        gizmoInfo.isSnapping = m_SnapEnabled;

        switch (m_GizmoOperation)
        {
            case GizmoOperation::TRANSLATE: gizmoInfo.snapValue = m_SnapValues[0]; break;
            case GizmoOperation::ROTATE:    gizmoInfo.snapValue = m_SnapValues[1]; break;
            case GizmoOperation::SCALE:
            case GizmoOperation::BOUND_SIZING_2D:
            case GizmoOperation::BOUND_SIZING_3D:
                gizmoInfo.snapValue = m_SnapValues[2];
                break;
            default:                        gizmoInfo.snapValue = m_SnapValues[0]; break;
        }

        m_Gizmo.SetInfo(gizmoInfo);

        const bool gizmoEnabled = m_GizmoOperation != GizmoOperation::NONE && !m_SelectedEntities.empty() && !m_MeshSnapTool.IsEnabled();

        static std::unordered_map<UUID, TransformComponent> initialTransforms;
        static glm::vec3 initialPivot(0.0f);
        static AABB initialSharedBounds(glm::vec3(0.0f), glm::vec3(1.0f));

        const bool isPlayOrSimulate = (m_ActiveScene->GetState() == ESceneState::Play && !m_PieEjected) || m_ActiveScene->GetState() == ESceneState::Simulate;
        const bool wasManipulating = m_IsGizmoManipulating;

        if (!wasManipulating && gizmoEnabled)
        {
            initialTransforms.clear();
            for (const auto &[uuid, entity] : m_SelectedEntities)
            {
                initialTransforms[uuid] = entity.GetTransform();
            }
            if (m_SelectedEntities.size() > 1)
            {
                ComputeHostSharedGizmo(m_SelectedEntities, initialPivot, initialSharedBounds);
            }
        }

        bool isManipulatingNow = false;

        if (gizmoEnabled && m_SelectedEntities.size() > 1)
        {
            glm::mat4 gizmoTransform = glm::translate(glm::mat4(1.0f), initialPivot);
            glm::mat4 manipulatedTransform = gizmoTransform;

            isManipulatingNow = m_Gizmo.Manipulate(manipulatedTransform, initialSharedBounds);
            m_IsGizmoManipulating = isManipulatingNow;
            m_IsGizmoBeingUse = isManipulatingNow || m_Gizmo.IsHovered();

            if (isManipulatingNow)
            {
                const glm::mat4 gizmoDelta = glm::inverse(gizmoTransform) * manipulatedTransform;

                glm::vec3 deltaTranslation, deltaScale, deltaRotation;
                Math::DecomposeTransformEuler(gizmoDelta, deltaTranslation, deltaRotation, deltaScale);
                const GizmoOperation op = m_Gizmo.GetOperation();
                const bool applyScale = (op == GizmoOperation::SCALE || op == GizmoOperation::BOUND_SIZING_2D || op == GizmoOperation::BOUND_SIZING_3D);

                const glm::mat4 toPivot = glm::translate(glm::mat4(1.0f), -initialPivot);
                const glm::mat4 fromPivot = glm::translate(glm::mat4(1.0f), initialPivot);
                const glm::mat4 noScaleDelta = Math::RemoveScale(gizmoDelta);

                for (auto &[uuid, entity] : m_SelectedEntities)
                {
                    auto itInit = initialTransforms.find(uuid);
                    if (itInit == initialTransforms.end())
                        continue;

                    auto &tr = entity.GetTransform();
                    const auto &initialTransform = itInit->second;
                    const glm::mat4 initialWorldMatrix = initialTransform.world.GetMatrix();

                    const glm::vec3 newWorldPos = glm::vec3(fromPivot * gizmoDelta * toPivot * glm::vec4(initialTransform.world.translation, 1.0f));
                    glm::mat4 newWorldMatrix = fromPivot * noScaleDelta * toPivot * initialWorldMatrix;
                    newWorldMatrix[3] = glm::vec4(newWorldPos, 1.0f);

                    glm::vec3 newTranslation, newRotationEuler, newScale;
                    Math::DecomposeTransformEuler(newWorldMatrix, newTranslation, newRotationEuler, newScale);

                    if (entity.GetParentUUID() != UUID(0))
                    {
                        Entity parent = SceneManager::GetEntity(m_ActiveScene.get(), entity.GetParentUUID());
                        const auto &parentTr = parent.GetTransform();
                        const glm::mat4 parentWorld = parentTr.world.GetMatrix();
                        const glm::mat4 localMatrix = glm::inverse(parentWorld) * newWorldMatrix;

                        glm::vec3 localTranslation, localEuler, localScale;
                        Math::DecomposeTransformEuler(localMatrix, localTranslation, localEuler, localScale);
                        tr.local.translation = localTranslation;
                        tr.local.rotation = glm::quat(localEuler);
                        tr.local.scale = applyScale ? (initialTransform.local.scale * deltaScale) : initialTransform.local.scale;
                    }
                    else
                    {
                        tr.local.translation = newTranslation;
                        tr.local.rotation = glm::quat(newRotationEuler);
                        tr.local.scale = applyScale ? (initialTransform.local.scale * deltaScale) : initialTransform.local.scale;
                    }

                    tr.dirty = true;

                    if (isPlayOrSimulate)
                    {
                        Application::SubmitToMainThread([scene = m_ActiveScene.get(), entity, translation = tr.local.translation, rotation = tr.local.rotation]() mutable {
                            if (entity.IsValid())
                            {
                                if (entity.HasComponent<RigidbodyComponent>())
                                {
                                    auto &rb = entity.GetComponent<RigidbodyComponent>();
                                    rb.isGizmoDragging = true;
                                    if (auto dynActor = rb.dynamicActor.lock())
                                    {
                                        dynActor->SetPosition(translation, true);
                                        dynActor->SetRotation(rotation, true);
                                        dynActor->SetLinearVelocity(glm::vec3(0.0f));
                                        dynActor->SetAngularVelocity(glm::vec3(0.0f));
                                    }
                                    else if (auto statActor = rb.staticActor.lock())
                                    {
                                        statActor->SetPosition(translation, true);
                                        statActor->SetRotation(rotation, true);
                                    }
                                }
                                if (entity.HasComponent<Rigidbody2DComponent>())
                                {
                                    auto &rb2D = entity.GetComponent<Rigidbody2DComponent>();
                                    rb2D.isGizmoDragging = true;
                                    if (scene->GetPhysics2D() && scene->GetPhysics2D()->IsValidBody(rb2D.bodyId))
                                    {
                                        scene->GetPhysics2D()->SetPosition(rb2D.bodyId, translation);
                                        scene->GetPhysics2D()->SetRotation(rb2D.bodyId, glm::eulerAngles(rotation).z);
                                        scene->GetPhysics2D()->SetLinearVelocity(rb2D.bodyId, glm::vec2(0.0f));
                                        scene->GetPhysics2D()->SetAngularVelocity(rb2D.bodyId, 0.0f);
                                        scene->GetPhysics2D()->SetAwake(rb2D.bodyId, true);
                                    }
                                }
                            }
                            });
                    }
                }
                m_ActiveScene->UpdateTransforms(0.0f);
            }

            // Commit commands when the multi-entity gizmo is released
            if (!isManipulatingNow && wasManipulating)
            {
                if (isPlayOrSimulate)
                {
                    for (auto &[uuid, entity] : m_SelectedEntities)
                    {
                        Application::SubmitToMainThread([scene = m_ActiveScene.get(), entity]() mutable {
                            if (entity.IsValid())
                            {
                                if (entity.HasComponent<RigidbodyComponent>())
                                    entity.GetComponent<RigidbodyComponent>().isGizmoDragging = false;
                                if (entity.HasComponent<Rigidbody2DComponent>())
                                    entity.GetComponent<Rigidbody2DComponent>().isGizmoDragging = false;
                            }
                            });
                    }
                }

                std::vector<ComponentPropertyBatchCommand<TransformComponent>::Entry> entries;
                for (auto &[uuid, entity] : m_SelectedEntities)
                {
                    if (auto it = initialTransforms.find(uuid); it != initialTransforms.end())
                    {
                        entries.push_back({ uuid, it->second, entity.GetTransform() });
                    }
                }

                if (!entries.empty())
                {
                    CommandManager::AddCommand(CreateScope<ComponentPropertyBatchCommand<TransformComponent>>(m_ActiveScene.get(), std::move(entries)));
                    if (m_ActiveScene)
                        m_ActiveScene->SetDirtyFlag(true);
                    BumpSceneRevision();
                }
            }
        }
        else if (gizmoEnabled && GetSelectedEntity().IsValid())
        {
            Entity entity = GetSelectedEntity();
            auto &tr = entity.GetTransform();
            glm::mat4 transformMatrix = tr.world.GetMatrix();
            const AABB localBounds = ComputeHostEntityBounds(entity);

            isManipulatingNow = m_Gizmo.Manipulate(transformMatrix, localBounds);
            m_IsGizmoManipulating = isManipulatingNow;
            m_IsGizmoBeingUse = isManipulatingNow || m_Gizmo.IsHovered();

            if (isManipulatingNow)
            {
                const glm::vec3 preservedLocalScale = tr.local.scale;
                glm::vec3 translation, rotation, scale;
                Math::DecomposeTransformEuler(transformMatrix, translation, rotation, scale);
                const GizmoOperation op = m_Gizmo.GetOperation();
                const bool applyScale = (op == GizmoOperation::SCALE || op == GizmoOperation::BOUND_SIZING_2D || op == GizmoOperation::BOUND_SIZING_3D);

                if (entity.GetParentUUID() != UUID(0))
                {
                    Entity parent = SceneManager::GetEntity(m_ActiveScene.get(), entity.GetParentUUID());
                    const auto &parentTr = parent.GetTransform();
                    const glm::mat4 parentWorld = parentTr.world.GetMatrix();
                    const glm::mat4 localMatrix = glm::inverse(parentWorld) * transformMatrix;

                    glm::vec3 localTranslation, localEuler, localScale;
                    Math::DecomposeTransformEuler(localMatrix, localTranslation, localEuler, localScale);
                    tr.local.translation = localTranslation;
                    tr.local.rotation = glm::quat(localEuler);
                    tr.local.scale = applyScale ? localScale : preservedLocalScale;
                }
                else
                {
                    tr.local.translation = translation;
                    tr.local.rotation = glm::quat(rotation);
                    tr.local.scale = applyScale ? scale : preservedLocalScale;
                }
                tr.dirty = true;
                m_ActiveScene->UpdateTransforms(0.0f);

                // check if the entity has rigidbody and update its position and rotation in the physics engine
                if (isPlayOrSimulate)
                {
                    Application::SubmitToMainThread([scene = m_ActiveScene.get(), entity, translation = tr.local.translation, rotation = tr.local.rotation]() mutable {
                        if (entity.IsValid())
                        {
                            if (entity.HasComponent<RigidbodyComponent>())
                            {
                                auto &rb = entity.GetComponent<RigidbodyComponent>();
                                rb.isGizmoDragging = true;
                                if (auto dynActor = rb.dynamicActor.lock())
                                {
                                    dynActor->SetPosition(translation, true);
                                    dynActor->SetRotation(rotation, true);
                                    dynActor->SetLinearVelocity(glm::vec3(0.0f));
                                    dynActor->SetAngularVelocity(glm::vec3(0.0f));
                                }
                                else if (auto statActor = rb.staticActor.lock())
                                {
                                    statActor->SetPosition(translation, true);
                                    statActor->SetRotation(rotation, true);
                                }
                            }
                            if (entity.HasComponent<Rigidbody2DComponent>())
                            {
                                auto &rb2D = entity.GetComponent<Rigidbody2DComponent>();
                                rb2D.isGizmoDragging = true;
                                if (scene->GetPhysics2D() && scene->GetPhysics2D()->IsValidBody(rb2D.bodyId))
                                {
                                    scene->GetPhysics2D()->SetPosition(rb2D.bodyId, translation);
                                    scene->GetPhysics2D()->SetRotation(rb2D.bodyId, glm::eulerAngles(rotation).z);
                                    scene->GetPhysics2D()->SetLinearVelocity(rb2D.bodyId, glm::vec2(0.0f));
                                    scene->GetPhysics2D()->SetAngularVelocity(rb2D.bodyId, 0.0f);
                                    scene->GetPhysics2D()->SetAwake(rb2D.bodyId, true);
                                }
                            }
                        }
                        });
                }
            }

            // Commit a single command when the gizmo is released (single entity)
            if (!isManipulatingNow && wasManipulating)
            {
                if (isPlayOrSimulate)
                {
                    Application::SubmitToMainThread([scene = m_ActiveScene.get(), entity]() mutable {
                        if (entity.IsValid())
                        {
                            if (entity.HasComponent<RigidbodyComponent>())
                                entity.GetComponent<RigidbodyComponent>().isGizmoDragging = false;
                            if (entity.HasComponent<Rigidbody2DComponent>())
                                entity.GetComponent<Rigidbody2DComponent>().isGizmoDragging = false;
                        }
                        });
                }

                if (auto it = initialTransforms.find(entity.GetUUID()); it != initialTransforms.end())
                {
                    CommandManager::AddCommand(CreateScope<ComponentPropertyCommand<TransformComponent>>(m_ActiveScene.get(), entity.GetUUID(), it->second, entity.GetTransform()));
                    if (m_ActiveScene)
                        m_ActiveScene->SetDirtyFlag(true);
                    BumpSceneRevision();
                }
            }

        }
        else
        {
            m_IsGizmoManipulating = false;
            m_IsGizmoBeingUse = false;
            m_Gizmo.ClearDrawList();
            m_Gizmo.ResetInteraction();
        }

        // Compose unified draw list & overlay across TRS Gizmo, ComponentGizmo (Camera/Lights/Colliders),
        // MeshSnapTool (V-Snap), and Simulate-mode Physics Grab tether.
        m_CombinedGizmoDrawList.Clear();
        m_ActiveOverlayInfo.Clear();

        if (gizmoEnabled && !m_Gizmo.GetDrawList().Empty())
        {
            const auto &src = m_Gizmo.GetDrawList();
            m_CombinedGizmoDrawList.opaqueInstances.insert(m_CombinedGizmoDrawList.opaqueInstances.end(), src.opaqueInstances.begin(), src.opaqueInstances.end());
            m_CombinedGizmoDrawList.translucentInstances.insert(m_CombinedGizmoDrawList.translucentInstances.end(), src.translucentInstances.begin(), src.translucentInstances.end());
            m_CombinedGizmoDrawList.dynamicOpaqueTriangles.insert(m_CombinedGizmoDrawList.dynamicOpaqueTriangles.end(), src.dynamicOpaqueTriangles.begin(), src.dynamicOpaqueTriangles.end());
            m_CombinedGizmoDrawList.dynamicTranslucentTriangles.insert(m_CombinedGizmoDrawList.dynamicTranslucentTriangles.end(), src.dynamicTranslucentTriangles.begin(), src.dynamicTranslucentTriangles.end());
        }
        if (gizmoEnabled && m_Gizmo.GetOverlayInfo().active)
        {
            m_ActiveOverlayInfo = m_Gizmo.GetOverlayInfo();
        }

        // Component gizmos (Camera frustum/FOV/ortho, toggleable Collider bounds, Spot/Point/Directional lights)
        if (!isPlayOrSimulate && m_SelectedEntities.size() == 1 && !m_IsGizmoManipulating)
        {
            if (Entity sel = GetSelectedEntity(); sel.IsValid())
            {
                m_ComponentGizmo.SetInfo(gizmoInfo);
                if (m_ComponentGizmo.Manipulate(m_ActiveScene.get(), sel, m_CombinedGizmoDrawList, m_ActiveOverlayInfo))
                {
                    m_IsGizmoManipulating = true;
                    m_IsGizmoBeingUse = true;
                }
                else if (m_ComponentGizmo.IsHovered())
                {
                    m_IsGizmoBeingUse = true;
                }
            }
        }

        // Precision Mesh Vertex / Edge Snap (hold V or toggle V-Snap)
        if (!isPlayOrSimulate && m_SelectedEntities.size() == 1 && !m_ComponentGizmo.IsManipulating() && !m_Gizmo.IsManipulating())
        {
            if (Entity sel = GetSelectedEntity(); sel.IsValid())
            {
                m_MeshSnapTool.SetInfo(gizmoInfo);
                if (m_MeshSnapTool.Manipulate(m_ActiveScene.get(), sel, m_CombinedGizmoDrawList, m_ActiveOverlayInfo))
                {
                    m_IsGizmoManipulating = true;
                    m_IsGizmoBeingUse = true;
                }
                else if (m_MeshSnapTool.IsHovered())
                {
                    m_IsGizmoBeingUse = true;
                }
            }
        }

        // Physics grab spring tether visual in Simulate mode (Editor Viewport only)
        if (m_PhysicsGrab.active)
        {
            const glm::vec3 a = m_PhysicsGrab.currentGrabWorldPoint;
            const glm::vec3 b = m_PhysicsGrab.targetWorldPoint;
            const glm::vec3 delta = b - a;
            const float len = glm::length(delta);
            const glm::vec4 col(1.0f, 0.56f, 0.14f, 0.95f);

            GizmoPrimitiveInstance s0;
            s0.meshType = GizmoMeshType::Sphere;
            s0.worldMatrix = glm::translate(glm::mat4(1.0f), a) * glm::scale(glm::mat4(1.0f), glm::vec3(0.08f));
            s0.color = col;
            s0.shadingMode = 1;
            m_CombinedGizmoDrawList.opaqueInstances.push_back(s0);

            GizmoPrimitiveInstance s1 = s0;
            s1.worldMatrix = glm::translate(glm::mat4(1.0f), b) * glm::scale(glm::mat4(1.0f), glm::vec3(0.06f));
            s1.color = glm::vec4(0.25f, 0.95f, 1.0f, 0.95f);
            m_CombinedGizmoDrawList.opaqueInstances.push_back(s1);

            if (len > 1e-4f)
            {
                const glm::vec3 y = delta / len;
                const glm::vec3 ref = (std::abs(y.y) < 0.99f) ? glm::vec3(0, 1, 0) : glm::vec3(1, 0, 0);
                const glm::vec3 x = glm::normalize(glm::cross(ref, y));
                const glm::vec3 z = glm::normalize(glm::cross(x, y));
                glm::mat4 seg(1.0f);
                seg[0] = glm::vec4(x * 0.025f, 0.0f);
                seg[1] = glm::vec4(y * len, 0.0f);
                seg[2] = glm::vec4(z * 0.025f, 0.0f);
                seg[3] = glm::vec4(a, 1.0f);
                GizmoPrimitiveInstance tether;
                tether.meshType = GizmoMeshType::Cylinder;
                tether.worldMatrix = seg;
                tether.color = col;
                tether.shadingMode = 1;
                m_CombinedGizmoDrawList.opaqueInstances.push_back(tether);
            }

            m_ActiveOverlayInfo.Clear();
            m_ActiveOverlayInfo.active = true;
            m_ActiveOverlayInfo.accentColor = col;
            m_ActiveOverlayInfo.primaryAnchorScreen = gizmoInfo.mousePos;
            m_ActiveOverlayInfo.titleText = "Physics Grab";
            char buf[96];
            std::snprintf(buf, sizeof(buf), "Dist: %.2fm", m_PhysicsGrab.grabDistance);
            m_ActiveOverlayInfo.primaryText = buf;
            m_ActiveOverlayInfo.secondaryText = "Scroll: Push / Pull";
        }
    }

    void EditorHostLayer::UpdatePhysicsGrab(float deltaTime)
    {
        Ref<Scene> scene = GetActiveScene();
        const bool allowed = scene
            && scene->GetState() == ESceneState::Simulate
            && !InputSystem::IsGameplayInputEnabled()
            && !m_IsCameraNavigating
            && !m_Gizmo.IsManipulating()
            && !m_Gizmo.IsHovered()
            && !m_ComponentGizmo.IsManipulating()
            && !m_ComponentGizmo.IsHovered();

        const bool mouseDown = InputSystem::IsMouseButtonPressed(Mouse::ButtonLeft);
        const bool mouseJustPressed = mouseDown && !m_PrevPhysicsGrabMouseDown;
        m_PrevPhysicsGrabMouseDown = mouseDown;

        if (!allowed || !mouseDown)
        {
            m_PhysicsGrab.active = false;
            return;
        }

        const float vpW = static_cast<float>(std::max(1u, m_Width));
        const float vpH = static_cast<float>(std::max(1u, m_Height));
        const glm::ivec2 mp = InputSystem::GetMousePosition();
        const float ndcX = (static_cast<float>(mp.x) / vpW) * 2.0f - 1.0f;
        const float ndcY = 1.0f - (static_cast<float>(mp.y) / vpH) * 2.0f;
        const glm::mat4 invVP = glm::inverse(m_EditorCamera.GetProjection() * m_EditorCamera.GetView());
        glm::vec4 nearW = invVP * glm::vec4(ndcX, ndcY, 0.0f, 1.0f);
        glm::vec4 farW = invVP * glm::vec4(ndcX, ndcY, 1.0f, 1.0f);
        if (std::abs(nearW.w) > 1e-6f) nearW /= nearW.w;
        if (std::abs(farW.w) > 1e-6f) farW /= farW.w;
        Ray ray;
        ray.origin = (m_EditorCamera.projectionType == ProjectionType::Orthographic) ? glm::vec3(nearW) : m_EditorCamera.position;
        ray.direction = glm::normalize(glm::vec3(farW - nearW));

        if (!m_PhysicsGrab.active)
        {
            if (!mouseJustPressed || !scene->GetPhysics3D())
                return;
            RaycastHit hit;
            if (!scene->GetPhysics3D()->Raycast(ray, hit, 500.0f))
                return;
            Entity hitEnt = SceneManager::GetEntity(scene.get(), UUID(hit.userData));
            if (!hitEnt.IsValid() || !hitEnt.HasComponent<RigidbodyComponent>())
                return;
            auto &rb = hitEnt.GetComponent<RigidbodyComponent>();
            if (rb.bodyType != physics::BodyType::Dynamic)
                return;
            auto actor = rb.dynamicActor.lock();
            if (!actor)
                return;

            const glm::vec3 bodyPos = actor->GetPosition();
            const glm::quat bodyRot = actor->GetRotation();
            m_PhysicsGrab.active = true;
            m_PhysicsGrab.entityUUID = hitEnt.GetUUID();
            m_PhysicsGrab.localGrabPoint = glm::inverse(bodyRot) * (hit.hitPoint - bodyPos);
            m_PhysicsGrab.grabDistance = glm::clamp(hit.fraction * 500.0f, 0.5f, 100.0f);
            m_PhysicsGrab.currentGrabWorldPoint = hit.hitPoint;
            m_PhysicsGrab.targetWorldPoint = hit.hitPoint;
            actor->ActivateBody();
            return;
        }

        Entity ent = SceneManager::GetEntity(scene.get(), m_PhysicsGrab.entityUUID);
        if (!ent.IsValid() || !ent.HasComponent<RigidbodyComponent>())
        {
            m_PhysicsGrab.active = false;
            return;
        }
        auto actor = ent.GetComponent<RigidbodyComponent>().dynamicActor.lock();
        if (!actor)
        {
            m_PhysicsGrab.active = false;
            return;
        }

        const glm::vec3 bodyPos = actor->GetPosition();
        const glm::quat bodyRot = actor->GetRotation();
        const glm::vec3 worldGrab = bodyPos + bodyRot * m_PhysicsGrab.localGrabPoint;
        const glm::vec3 target = ray.origin + ray.direction * m_PhysicsGrab.grabDistance;
        const glm::vec3 err = target - worldGrab;

        actor->ActivateBody();
        const float dt = glm::clamp(deltaTime, 0.001f, 0.05f);
        glm::vec3 desiredVel = err * 14.0f;
        const float speed = glm::length(desiredVel);
        if (speed > 25.0f)
            desiredVel *= (25.0f / speed);
        actor->SetLinearVelocity(glm::mix(actor->GetLinearVelocity(), desiredVel, glm::clamp(dt * 18.0f, 0.0f, 1.0f)));
        actor->SetAngularVelocity(actor->GetAngularVelocity() * std::max(0.0f, 1.0f - dt * 6.0f));

        m_PhysicsGrab.currentGrabWorldPoint = worldGrab;
        m_PhysicsGrab.targetWorldPoint = target;
    }

    bool EditorHostLayer::CaptureEditorViewportScreenshot(const std::filesystem::path &outPath)
    {
        if (!m_SceneRenderer)
            return false;
        auto target = m_SceneRenderer->GetRenderTarget(&m_EditorCamera);
        Ref<Texture> tex = (target && target->compositeRT) ? target->compositeRT->GetColorAttachment(0) : nullptr;
        if (!tex || !tex->GetHandle())
            return false;
        std::vector<uint8_t> bytes;
        uint32_t rowPitch = 0, slicePitch = 0;
        if (!Texture::ReadbackTextureSubresource(tex, 0, 0, bytes, rowPitch, slicePitch))
            return false;
        const int w = tex->GetWidth();
        const int h = tex->GetHeight();
        if (w <= 0 || h <= 0)
            return false;
        std::vector<uint8_t> tight(static_cast<size_t>(w) * h * 4u);
        for (int y = 0; y < h; ++y)
            std::memcpy(tight.data() + static_cast<size_t>(y) * w * 4u, bytes.data() + static_cast<size_t>(y) * rowPitch, static_cast<size_t>(w) * 4u);
        std::error_code ec;
        if (outPath.has_parent_path())
            std::filesystem::create_directories(outPath.parent_path(), ec);
        return stbi_write_png(outPath.string().c_str(), w, h, 4, tight.data(), w * 4) != 0;
    }

    void EditorHostLayer::SetNavigationMode(int mode)
    {
        m_EditorCamera.SetNavigationMode(static_cast<EditorCamera::NavigationMode>(mode));
        m_EditorCamera.UpdateView();
        m_EditorCamera.UpdateProjection(m_CameraWidth, m_CameraHeight);
    }

    int EditorHostLayer::GetNavigationMode() const
    {
        return static_cast<int>(m_EditorCamera.GetNavigationMode());
    }

    void EditorHostLayer::ApplyGizmoOperation()
    {
        if (m_SelectedEntities.empty())
        {
            m_IsGizmoManipulating = false;
            m_IsGizmoBeingUse = false;
            m_Gizmo.SetOperation(GizmoOperation::NONE);
            return;
        }

        if (m_GizmoOperation == GizmoOperation::NONE)
        {
            m_IsGizmoManipulating = false;
            m_IsGizmoBeingUse = false;
        }

        m_Gizmo.SetOperation(m_GizmoOperation);
    }

    void EditorHostLayer::SetGizmoOperation(int op)
    {
        m_GizmoOperation = static_cast<GizmoOperation>(op);
        if (m_GizmoOperation == GizmoOperation::NONE)
        {
            m_IsGizmoManipulating = false;
            m_IsGizmoBeingUse = false;
        }
        ApplyGizmoOperation();

        if (m_GizmoOperationChangedCallback)
        {
            m_GizmoOperationChangedCallback(static_cast<int>(m_GizmoOperation));
        }
    }

    int EditorHostLayer::GetGizmoOperation() const
    {
        return static_cast<int>(m_GizmoOperation);
    }

    void EditorHostLayer::CycleGizmoOperation()
    {
        GizmoOperation nextOp;
        switch (m_GizmoOperation)
        {
        case GizmoOperation::TRANSLATE:
            nextOp = GizmoOperation::ROTATE;
            break;
        case GizmoOperation::ROTATE:
            nextOp = GizmoOperation::SCALE;
            break;
        case GizmoOperation::SCALE:
            nextOp = GizmoOperation::TRANSLATE;
            break;
        default:
            nextOp = GizmoOperation::TRANSLATE;
            break;
        }
        SetGizmoOperation(static_cast<int>(nextOp));
    }

    void EditorHostLayer::SetGizmoMode(int mode)
    {
        m_Gizmo.SetMode(mode == 1 ? GizmoMode::WORLD : GizmoMode::LOCAL);
    }

    int EditorHostLayer::GetGizmoMode() const
    {
        return m_Gizmo.GetMode() == GizmoMode::WORLD ? 1 : 0;
    }

    void EditorHostLayer::SetSnapEnabled(bool enabled)
    {
        m_SnapEnabled = enabled;
    }

    bool EditorHostLayer::GetSnapEnabled() const
    {
        return m_SnapEnabled;
    }

    void EditorHostLayer::SetViewportDpiScale(float dpiScale)
    {
        m_ViewportDpiScale = glm::clamp(dpiScale, 0.5f, 4.0f);
        if (m_SceneRenderer)
        {
            m_SceneRenderer->SetViewportDpiScale(m_ViewportDpiScale);
            m_SceneRenderer->SetCameraDpiScale(&m_EditorCamera, m_ViewportDpiScale);
        }
    }

    void EditorHostLayer::SetGameViewportDpiScale(float dpiScale)
    {
        m_GameViewportDpiScale = glm::clamp(dpiScale, 0.5f, 4.0f);
        if (m_SceneRenderer)
        {
            m_SceneRenderer->SetCameraDpiScale(&m_EditorPlayCamera, m_GameViewportDpiScale);
        }
    }

    void EditorHostLayer::SetSnapValue(int op, float value)
    {
        if (op >= 0 && op < static_cast<int>(m_SnapValues.size()))
        {
            m_SnapValues[op] = value;
        }
    }

    float EditorHostLayer::GetSnapValue(int op) const
    {
        if (op >= 0 && op < static_cast<int>(m_SnapValues.size()))
        {
            return m_SnapValues[op];
        }
        return 0.0f;
    }

    bool EditorHostLayer::FocusSelectedEntity()
    {
        Entity selected = GetSelectedEntity();
        if (!selected.IsValid() || !selected.HasComponent<TransformComponent>())
            return false;

        glm::vec3 center(0.0f);
        float radius = 1.0f;
        bool haveTerrain = false;

        if (selected.HasComponent<TerrainComponent>())
        {
            const auto &tc = selected.GetComponent<TerrainComponent>();
            const glm::mat4 world = selected.GetComponent<TransformComponent>().world.GetMatrix();
            glm::vec3 mn(std::numeric_limits<float>::max());
            glm::vec3 mx(std::numeric_limits<float>::lowest());
            for (const auto &chunk : tc.chunks)
            {
                if (!chunk.primitive || !chunk.primitive->vertexBuffer || !chunk.primitive->indexBuffer)
                    continue;
                auto [cmin, cmax] = chunk.bounds.Transform(world);
                mn = glm::min(mn, cmin);
                mx = glm::max(mx, cmax);
                haveTerrain = true;
            }
            if (haveTerrain)
            {
                center = (mn + mx) * 0.5f;
                radius = glm::max(glm::length(mx - mn) * 0.5f, 0.05f);
            }
        }

        if (!ComputeHostEntityWorldSphere(m_ActiveScene.get(), selected, center, radius))
            return false;

        // Fit the bounding sphere inside the vertical/horizontal FOV with a little margin.
        const float halfFov = glm::radians(glm::clamp(m_EditorCamera.fov, 10.0f, 140.0f)) * 0.5f;
        const float distance = (radius / std::sin(halfFov)) * 1.15f;
        m_EditorCamera.FocusTarget(center, glm::max(distance, 0.5f));
        return true;
    }

    void EditorHostLayer::SetCameraViewPreset(int preset)
    {
        m_EditorCamera.SetViewPreset(static_cast<EditorCamera::EditorViewPreset>(preset));
        m_EditorCamera.UpdateView();
        m_EditorCamera.UpdateProjection(m_CameraWidth, m_CameraHeight);
    }

    std::string EditorHostLayer::GetCameraSettingsJson() const
    {
        nlohmann::json j = {
            { "navigationMode", static_cast<int>(m_EditorCamera.GetNavigationMode()) },
            { "viewPreset", static_cast<int>(m_EditorCamera.GetViewPreset()) },
            { "projectionType", static_cast<int>(m_EditorCamera.projectionType) },
            { "flySpeed", m_EditorCamera.GetFlySpeed() },
            { "focusSpeed", m_EditorCamera.GetFocusSpeed() },
            { "mouseSensitivity", m_EditorCamera.controls.mouseSensitivity },
            { "panSensitivity", m_EditorCamera.controls.panSensitivity },
            { "zoomSensitivity", m_EditorCamera.controls.zoomSensitivity },
            { "enableInertia", m_EditorCamera.controls.enableInertia },
            { "inertiaDamping", m_EditorCamera.controls.inertiaDamping },
            { "zoomDamping", m_EditorCamera.controls.zoomDamping },
            { "fov", m_EditorCamera.fov },
            { "nearPlane", m_EditorCamera.nearPlane },
            { "farPlane", m_EditorCamera.farPlane },
            { "orthoSize", m_EditorCamera.orthoSize },
            { "panSnapValue", m_EditorCamera.GetPanSnapValue() }
        };
        return j.dump();
    }

    bool EditorHostLayer::GetCameraSettings(IgniteCameraSettings *outSettings) const
    {
        if (!outSettings)
            return false;
        *outSettings = {};
        outSettings->navigationMode = static_cast<int32_t>(m_EditorCamera.GetNavigationMode());
        outSettings->viewPreset = static_cast<int32_t>(m_EditorCamera.GetViewPreset());
        outSettings->projectionType = static_cast<int32_t>(m_EditorCamera.projectionType);
        outSettings->flySpeed = m_EditorCamera.GetFlySpeed();
        outSettings->focusSpeed = m_EditorCamera.GetFocusSpeed();
        outSettings->mouseSensitivity = m_EditorCamera.controls.mouseSensitivity;
        outSettings->panSensitivity = m_EditorCamera.controls.panSensitivity;
        outSettings->zoomSensitivity = m_EditorCamera.controls.zoomSensitivity;
        outSettings->inertiaDamping = m_EditorCamera.controls.inertiaDamping;
        outSettings->zoomDamping = m_EditorCamera.controls.zoomDamping;
        outSettings->fov = m_EditorCamera.fov;
        outSettings->nearPlane = m_EditorCamera.nearPlane;
        outSettings->farPlane = m_EditorCamera.farPlane;
        outSettings->orthoSize = m_EditorCamera.orthoSize;
        outSettings->panSnapValue = m_EditorCamera.GetPanSnapValue();
        outSettings->enableInertia = m_EditorCamera.controls.enableInertia ? 1 : 0;
        return true;
    }

    bool EditorHostLayer::SetCameraSettings(const IgniteCameraSettings *settings)
    {
        if (!settings)
            return false;
        SetNavigationMode(settings->navigationMode);
        m_EditorCamera.projectionType = static_cast<ProjectionType>(std::clamp(settings->projectionType, 0, 1));
        if (std::isfinite(settings->flySpeed)) m_EditorCamera.SetFlySpeed(settings->flySpeed);
        if (std::isfinite(settings->focusSpeed)) m_EditorCamera.SetFocusSpeed(settings->focusSpeed);
        if (std::isfinite(settings->mouseSensitivity)) m_EditorCamera.controls.mouseSensitivity = glm::clamp(settings->mouseSensitivity, 0.0002f, 0.05f);
        if (std::isfinite(settings->panSensitivity)) m_EditorCamera.controls.panSensitivity = glm::clamp(settings->panSensitivity, 0.0001f, 0.05f);
        if (std::isfinite(settings->zoomSensitivity)) m_EditorCamera.controls.zoomSensitivity = glm::clamp(settings->zoomSensitivity, 0.1f, 20.0f);
        m_EditorCamera.controls.enableInertia = (settings->enableInertia != 0);
        if (std::isfinite(settings->inertiaDamping)) m_EditorCamera.controls.inertiaDamping = glm::clamp(settings->inertiaDamping, 0.0f, 0.99f);
        if (std::isfinite(settings->zoomDamping)) m_EditorCamera.controls.zoomDamping = glm::clamp(settings->zoomDamping, 0.0f, 0.99f);
        if (std::isfinite(settings->fov)) m_EditorCamera.fov = glm::clamp(settings->fov, 10.0f, 140.0f);
        if (std::isfinite(settings->nearPlane)) m_EditorCamera.nearPlane = glm::max(settings->nearPlane, 0.001f);
        if (std::isfinite(settings->farPlane)) m_EditorCamera.farPlane = glm::max(settings->farPlane, m_EditorCamera.nearPlane + 1.0f);
        if (std::isfinite(settings->orthoSize)) m_EditorCamera.orthoSize = glm::max(settings->orthoSize, 0.01f);
        if (std::isfinite(settings->panSnapValue)) m_EditorCamera.SetPanSnapValue(glm::max(settings->panSnapValue, 0.0f));
        m_EditorCamera.UpdateView();
        m_EditorCamera.UpdateProjection(m_CameraWidth, m_CameraHeight);
        return true;
    }

    bool EditorHostLayer::ResetCameraSettings()
    {
        m_EditorCamera.ResetControlSettings();
        m_EditorCamera.UpdateView();
        m_EditorCamera.UpdateProjection(m_CameraWidth, m_CameraHeight);
        return true;
    }

    bool EditorHostLayer::SetCameraSettingsJson(const char *jsonStr)
    {
        if (!jsonStr || !*jsonStr)
            return false;
        try
        {
            nlohmann::json j = nlohmann::json::parse(jsonStr);
            if (j.value("reset", false))
            {
                m_EditorCamera.ResetControlSettings();
                m_EditorCamera.UpdateView();
                m_EditorCamera.UpdateProjection(m_CameraWidth, m_CameraHeight);
                return true;
            }
            if (j.contains("navigationMode"))
                SetNavigationMode(j["navigationMode"].get<int>());
            if (j.contains("projectionType"))
                m_EditorCamera.projectionType = static_cast<ProjectionType>(j["projectionType"].get<int>());
            if (j.contains("flySpeed"))
                m_EditorCamera.SetFlySpeed(j["flySpeed"].get<float>());
            if (j.contains("focusSpeed"))
                m_EditorCamera.SetFocusSpeed(j["focusSpeed"].get<float>());
            if (j.contains("mouseSensitivity"))
                m_EditorCamera.controls.mouseSensitivity = glm::clamp(j["mouseSensitivity"].get<float>(), 0.0002f, 0.05f);
            if (j.contains("panSensitivity"))
                m_EditorCamera.controls.panSensitivity = glm::clamp(j["panSensitivity"].get<float>(), 0.0001f, 0.05f);
            if (j.contains("zoomSensitivity"))
                m_EditorCamera.controls.zoomSensitivity = glm::clamp(j["zoomSensitivity"].get<float>(), 0.1f, 20.0f);
            if (j.contains("enableInertia"))
                m_EditorCamera.controls.enableInertia = j["enableInertia"].get<bool>();
            if (j.contains("inertiaDamping"))
                m_EditorCamera.controls.inertiaDamping = glm::clamp(j["inertiaDamping"].get<float>(), 0.0f, 0.99f);
            if (j.contains("zoomDamping"))
                m_EditorCamera.controls.zoomDamping = glm::clamp(j["zoomDamping"].get<float>(), 0.0f, 0.99f);
            if (j.contains("fov"))
                m_EditorCamera.fov = glm::clamp(j["fov"].get<float>(), 10.0f, 140.0f);
            if (j.contains("nearPlane"))
                m_EditorCamera.nearPlane = glm::max(j["nearPlane"].get<float>(), 0.001f);
            if (j.contains("farPlane"))
                m_EditorCamera.farPlane = glm::max(j["farPlane"].get<float>(), m_EditorCamera.nearPlane + 1.0f);
            if (j.contains("orthoSize"))
                m_EditorCamera.orthoSize = glm::max(j["orthoSize"].get<float>(), 0.01f);
            if (j.contains("panSnapValue"))
                m_EditorCamera.SetPanSnapValue(glm::max(j["panSnapValue"].get<float>(), 0.0f));

            m_EditorCamera.UpdateView();
            m_EditorCamera.UpdateProjection(m_CameraWidth, m_CameraHeight);
            return true;
        }
        catch (...)
        {
            return false;
        }
    }

    std::string EditorHostLayer::GetRenderSettingsJson() const
    {
        if (!m_SceneRenderer)
            return "{}";

        const auto &rs = m_SceneRenderer->sceneRenderSettings;
        nlohmann::json j = {
            { "showBoundingBox", rs.showBoundingBox },
            { "showPhysicsCollider", rs.showPhysicsCollider },
            { "showEntityNames", rs.showEntityNames },
            { "showGIProbes", rs.showGIProbes },
            { "showNavMesh", rs.showNavMesh },
            { "renderEnvironment", rs.renderEnvironment },
            { "giModeOverride", rs.giModeOverride },
            { "aoModeOverride", rs.aoModeOverride },
            { "enableDepthPrepass", rs.enableDepthPrepass },
            { "enableGPUCulling", rs.enableGPUCulling },
            { "enableSpecularAA", rs.enableSpecularAA },
            { "enableSSR", rs.enableSSR },
            { "enableBloom", rs.enableBloom },
            { "ssrIntensity", rs.ssrIntensity },
            { "ssrMaxRoughness", rs.ssrMaxRoughness },
            { "ssrResolutionScale", rs.ssrResolutionScale },
            { "ssrMaxSteps", rs.ssrMaxSteps },
            { "ssrBinarySearchSteps", rs.ssrBinarySearchSteps },
            { "gtaoResolutionScale", rs.gtaoResolutionScale },
            { "gtaoSliceCount", rs.gtaoSliceCount },
            { "gtaoStepsPerSlice", rs.gtaoStepsPerSlice },
            { "gtaoDenoiseRadius", rs.gtaoDenoiseRadius },
            { "gtaoUpsampleMode", rs.gtaoUpsampleMode },
            { "bloomResolutionScale", rs.bloomResolutionScale },
            { "bloomMaxIterations", rs.bloomMaxIterations },
            { "sampleMethod", static_cast<int>(rs.sampleMethod) },
            { "renderScale", rs.renderScale },
            { "upscalingMode", static_cast<int>(rs.upscalingMode) },
            { "shadowQuality", static_cast<int>(rs.shadowQuality) },
            { "fillMode", static_cast<int>(rs.fillMode) },
            { "taaBlendFactor", rs.taaProperties.blendFactor },
            { "msaaSamples", rs.msaaProperties.sampleCount },
            { "fxaaEdgeThreshold", rs.fxaaProperties.edgeThreshold },
            { "gridEnabled3D", rs.worldGrid3D.enabled },
            { "gridCellSize3D", rs.worldGrid3D.cellSize },
            { "scalability", {
                { "overall", static_cast<int>(rs.scalability.overall) },
                { "shadows", static_cast<int>(rs.scalability.shadows) },
                { "globalIllumination", static_cast<int>(rs.scalability.globalIllumination) },
                { "ambientOcclusion", static_cast<int>(rs.scalability.ambientOcclusion) },
                { "reflections", static_cast<int>(rs.scalability.reflections) },
                { "resolutionScale", static_cast<int>(rs.scalability.resolutionScale) },
                { "postProcessing", static_cast<int>(rs.scalability.postProcessing) }
            }}
        };
        return j.dump();
    }

    bool EditorHostLayer::SetRenderSettingsJson(const char *jsonStr)
    {
        if (!m_SceneRenderer || !jsonStr || !*jsonStr)
            return false;

        try
        {
            auto j = nlohmann::json::parse(jsonStr);
            auto &rs = m_SceneRenderer->sceneRenderSettings;

            if (j.contains("showBoundingBox")) rs.showBoundingBox = j["showBoundingBox"].get<bool>();
            if (j.contains("showPhysicsCollider")) rs.showPhysicsCollider = j["showPhysicsCollider"].get<bool>();
            if (j.contains("showEntityNames")) rs.showEntityNames = j["showEntityNames"].get<bool>();
            if (j.contains("showGIProbes")) rs.showGIProbes = j["showGIProbes"].get<bool>();
            if (j.contains("showNavMesh")) rs.showNavMesh = j["showNavMesh"].get<bool>();
            if (j.contains("renderEnvironment")) rs.renderEnvironment = j["renderEnvironment"].get<bool>();
            if (j.contains("giModeOverride")) rs.giModeOverride = j["giModeOverride"].get<int>();
            if (j.contains("aoModeOverride")) rs.aoModeOverride = j["aoModeOverride"].get<int>();
            if (j.contains("enableDepthPrepass")) rs.enableDepthPrepass = j["enableDepthPrepass"].get<bool>();
            if (j.contains("enableGPUCulling")) rs.enableGPUCulling = j["enableGPUCulling"].get<bool>();
            if (j.contains("enableSpecularAA")) rs.enableSpecularAA = j["enableSpecularAA"].get<bool>();
            if (j.contains("enableSSR")) rs.enableSSR = j["enableSSR"].get<bool>();
            if (j.contains("enableBloom")) rs.enableBloom = j["enableBloom"].get<bool>();
            if (j.contains("ssrIntensity")) rs.ssrIntensity = glm::clamp(j["ssrIntensity"].get<float>(), 0.0f, 3.0f);
            if (j.contains("ssrMaxRoughness")) rs.ssrMaxRoughness = glm::clamp(j["ssrMaxRoughness"].get<float>(), 0.0f, 1.0f);
            if (j.contains("ssrResolutionScale")) rs.ssrResolutionScale = glm::clamp(j["ssrResolutionScale"].get<float>(), 0.25f, 1.0f);
            if (j.contains("ssrMaxSteps")) rs.ssrMaxSteps = std::clamp(j["ssrMaxSteps"].get<uint32_t>(), 4u, 128u);
            if (j.contains("ssrBinarySearchSteps")) rs.ssrBinarySearchSteps = std::clamp(j["ssrBinarySearchSteps"].get<uint32_t>(), 0u, 16u);
            if (j.contains("gtaoResolutionScale")) rs.gtaoResolutionScale = glm::clamp(j["gtaoResolutionScale"].get<float>(), 0.25f, 1.0f);
            if (j.contains("gtaoSliceCount")) rs.gtaoSliceCount = std::clamp(j["gtaoSliceCount"].get<uint32_t>(), 1u, 8u);
            if (j.contains("gtaoStepsPerSlice")) rs.gtaoStepsPerSlice = std::clamp(j["gtaoStepsPerSlice"].get<uint32_t>(), 1u, 16u);
            if (j.contains("gtaoDenoiseRadius")) rs.gtaoDenoiseRadius = std::clamp(j["gtaoDenoiseRadius"].get<uint32_t>(), 0u, 8u);
            if (j.contains("gtaoUpsampleMode")) rs.gtaoUpsampleMode = std::min(j["gtaoUpsampleMode"].get<uint32_t>(), 2u);
            if (j.contains("bloomResolutionScale")) rs.bloomResolutionScale = glm::clamp(j["bloomResolutionScale"].get<float>(), 0.25f, 1.0f);
            if (j.contains("bloomMaxIterations")) rs.bloomMaxIterations = std::clamp(j["bloomMaxIterations"].get<int>(), 1, 8);
            if (j.contains("sampleMethod")) rs.sampleMethod = static_cast<SampleMethod>(std::clamp(j["sampleMethod"].get<int>(), 0, 3));
            if (j.contains("renderScale")) rs.renderScale = glm::clamp(j["renderScale"].get<float>(), 0.25f, 1.0f);
            if (j.contains("upscalingMode")) rs.upscalingMode = static_cast<UpscalingMode>(std::clamp(j["upscalingMode"].get<int>(), 0, 3));
            if (j.contains("shadowQuality")) rs.shadowQuality = static_cast<ShadowMapQuality>(std::clamp(j["shadowQuality"].get<int>(), 0, 5));
            if (j.contains("fillMode")) rs.fillMode = static_cast<nri::FillMode>(std::clamp(j["fillMode"].get<int>(), 0, 1));
            if (j.contains("taaBlendFactor")) rs.taaProperties.blendFactor = glm::clamp(j["taaBlendFactor"].get<float>(), 0.01f, 0.99f);
            if (j.contains("msaaSamples")) rs.msaaProperties.sampleCount = std::clamp(j["msaaSamples"].get<uint32_t>(), 1u, 8u);
            if (j.contains("fxaaEdgeThreshold")) rs.fxaaProperties.edgeThreshold = glm::clamp(j["fxaaEdgeThreshold"].get<float>(), 0.01f, 0.5f);
            if (j.contains("gridEnabled3D")) rs.worldGrid3D.enabled = j["gridEnabled3D"].get<bool>();
            if (j.contains("gridCellSize3D")) rs.worldGrid3D.cellSize = glm::clamp(j["gridCellSize3D"].get<float>(), 0.05f, 10.0f);

            if (j.contains("scalability") && j["scalability"].is_object())
            {
                const auto &sc = j["scalability"];
                auto clampScal = [](int v) { return static_cast<ScalabilityLevel>(std::clamp(v, 0, 3)); };
                if (sc.contains("shadows")) rs.scalability.shadows = clampScal(sc["shadows"].get<int>());
                if (sc.contains("globalIllumination")) rs.scalability.globalIllumination = clampScal(sc["globalIllumination"].get<int>());
                if (sc.contains("ambientOcclusion")) rs.scalability.ambientOcclusion = static_cast<AOMode>(std::clamp(sc["ambientOcclusion"].get<int>(), 0, 2));
                if (sc.contains("reflections")) rs.scalability.reflections = clampScal(sc["reflections"].get<int>());
                if (sc.contains("resolutionScale")) rs.scalability.resolutionScale = clampScal(sc["resolutionScale"].get<int>());
                if (sc.contains("postProcessing")) rs.scalability.postProcessing = clampScal(sc["postProcessing"].get<int>());
                if (sc.contains("overall") && sc["overall"].get<int>() <= 3)
                {
                    rs.ApplyIndividualScalability();
                }
            }

            if (Ref<Scene> active = GetActiveScene())
            {
                rs.SyncToScene(active.get(), &m_EditorCamera);
            }
            SaveGameSettings();
            return true;
        }
        catch (...)
        {
            return false;
        }
    }

    bool EditorHostLayer::GetRenderSettings(IgniteRenderSettings *outSettings) const
    {
        if (!outSettings || !m_SceneRenderer)
            return false;
        const auto &rs = m_SceneRenderer->sceneRenderSettings;
        *outSettings = {};
        outSettings->giModeOverride = rs.giModeOverride;
        outSettings->giBackend = static_cast<int32_t>(rs.giBackend);
        outSettings->aoModeOverride = rs.aoModeOverride;
        outSettings->sampleMethod = static_cast<int32_t>(rs.sampleMethod);
        outSettings->upscalingMode = static_cast<int32_t>(rs.upscalingMode);
        outSettings->shadowQuality = static_cast<int32_t>(rs.shadowQuality);
        outSettings->fillMode = static_cast<int32_t>(rs.fillMode);
        outSettings->msaaSamples = static_cast<int32_t>(rs.msaaProperties.sampleCount);
        outSettings->bloomMaxIterations = rs.bloomMaxIterations;
        outSettings->gtaoSliceCount = rs.gtaoSliceCount;
        outSettings->gtaoStepsPerSlice = rs.gtaoStepsPerSlice;
        outSettings->gtaoDenoiseRadius = rs.gtaoDenoiseRadius;
        outSettings->gtaoUpsampleMode = rs.gtaoUpsampleMode;
        outSettings->ssrMaxSteps = rs.ssrMaxSteps;
        outSettings->ssrBinarySearchSteps = rs.ssrBinarySearchSteps;
        outSettings->scalabilityOverall = static_cast<int32_t>(rs.scalability.overall);
        outSettings->scalabilityShadows = static_cast<int32_t>(rs.scalability.shadows);
        outSettings->scalabilityGI = static_cast<int32_t>(rs.scalability.globalIllumination);
        outSettings->scalabilityAO = static_cast<int32_t>(rs.scalability.ambientOcclusion);
        outSettings->scalabilityReflections = static_cast<int32_t>(rs.scalability.reflections);
        outSettings->scalabilityResolutionScale = static_cast<int32_t>(rs.scalability.resolutionScale);
        outSettings->scalabilityPostProcessing = static_cast<int32_t>(rs.scalability.postProcessing);
        outSettings->ssrIntensity = rs.ssrIntensity;
        outSettings->ssrMaxRoughness = rs.ssrMaxRoughness;
        outSettings->ssrResolutionScale = rs.ssrResolutionScale;
        outSettings->gtaoResolutionScale = rs.gtaoResolutionScale;
        outSettings->bloomResolutionScale = rs.bloomResolutionScale;
        outSettings->renderScale = rs.renderScale;
        outSettings->taaBlendFactor = rs.taaProperties.blendFactor;
        outSettings->fxaaEdgeThreshold = rs.fxaaProperties.edgeThreshold;
        outSettings->gridCellSize3D = rs.worldGrid3D.cellSize;
        outSettings->showBoundingBox = rs.showBoundingBox ? 1 : 0;
        outSettings->showPhysicsCollider = rs.showPhysicsCollider ? 1 : 0;
        outSettings->showEntityNames = rs.showEntityNames ? 1 : 0;
        outSettings->showGIProbes = rs.showGIProbes ? 1 : 0;
        outSettings->showNavMesh = rs.showNavMesh ? 1 : 0;
        outSettings->renderEnvironment = rs.renderEnvironment ? 1 : 0;
        outSettings->enableDepthPrepass = rs.enableDepthPrepass ? 1 : 0;
        outSettings->enableGPUCulling = rs.enableGPUCulling ? 1 : 0;
        outSettings->enableSpecularAA = rs.enableSpecularAA ? 1 : 0;
        outSettings->enableSSR = rs.enableSSR ? 1 : 0;
        outSettings->enableBloom = rs.enableBloom ? 1 : 0;
        outSettings->gridEnabled3D = rs.worldGrid3D.enabled ? 1 : 0;
        return true;
    }

    bool EditorHostLayer::SetRenderSettings(const IgniteRenderSettings *settings)
    {
        if (!settings || !m_SceneRenderer)
            return false;
        auto &rs = m_SceneRenderer->sceneRenderSettings;
        auto clampScal = [](int32_t v) { return static_cast<ScalabilityLevel>(std::clamp(v, 0, 3)); };

        const bool scalabilityChanged =
            static_cast<int32_t>(rs.scalability.shadows) != settings->scalabilityShadows ||
            static_cast<int32_t>(rs.scalability.globalIllumination) != settings->scalabilityGI ||
            static_cast<int32_t>(rs.scalability.ambientOcclusion) != settings->scalabilityAO ||
            static_cast<int32_t>(rs.scalability.reflections) != settings->scalabilityReflections ||
            static_cast<int32_t>(rs.scalability.resolutionScale) != settings->scalabilityResolutionScale ||
            static_cast<int32_t>(rs.scalability.postProcessing) != settings->scalabilityPostProcessing;

        rs.showBoundingBox = (settings->showBoundingBox != 0);
        rs.showPhysicsCollider = (settings->showPhysicsCollider != 0);
        rs.showEntityNames = (settings->showEntityNames != 0);
        rs.showGIProbes = (settings->showGIProbes != 0);
        rs.showNavMesh = (settings->showNavMesh != 0);
        rs.renderEnvironment = (settings->renderEnvironment != 0);
        rs.giModeOverride = settings->giModeOverride;
        rs.giBackend = static_cast<GIBackend>(std::clamp(settings->giBackend, 0, 2));
        rs.aoModeOverride = settings->aoModeOverride;
        rs.enableDepthPrepass = (settings->enableDepthPrepass != 0);
        rs.enableGPUCulling = (settings->enableGPUCulling != 0);
        rs.enableSpecularAA = (settings->enableSpecularAA != 0);
        rs.enableSSR = (settings->enableSSR != 0);
        rs.enableBloom = (settings->enableBloom != 0);
        if (std::isfinite(settings->ssrIntensity)) rs.ssrIntensity = glm::clamp(settings->ssrIntensity, 0.0f, 3.0f);
        if (std::isfinite(settings->ssrMaxRoughness)) rs.ssrMaxRoughness = glm::clamp(settings->ssrMaxRoughness, 0.0f, 1.0f);
        if (std::isfinite(settings->ssrResolutionScale)) rs.ssrResolutionScale = glm::clamp(settings->ssrResolutionScale, 0.25f, 1.0f);
        rs.ssrMaxSteps = std::clamp(settings->ssrMaxSteps, 4u, 128u);
        rs.ssrBinarySearchSteps = std::clamp(settings->ssrBinarySearchSteps, 0u, 16u);
        if (std::isfinite(settings->gtaoResolutionScale)) rs.gtaoResolutionScale = glm::clamp(settings->gtaoResolutionScale, 0.25f, 1.0f);
        rs.gtaoSliceCount = std::clamp(settings->gtaoSliceCount, 1u, 8u);
        rs.gtaoStepsPerSlice = std::clamp(settings->gtaoStepsPerSlice, 1u, 16u);
        rs.gtaoDenoiseRadius = std::clamp(settings->gtaoDenoiseRadius, 0u, 8u);
        rs.gtaoUpsampleMode = std::min(settings->gtaoUpsampleMode, 2u);
        if (std::isfinite(settings->bloomResolutionScale)) rs.bloomResolutionScale = glm::clamp(settings->bloomResolutionScale, 0.25f, 1.0f);
        rs.bloomMaxIterations = std::clamp(settings->bloomMaxIterations, 1, 8);
        rs.sampleMethod = static_cast<SampleMethod>(std::clamp(settings->sampleMethod, 0, 3));
        if (std::isfinite(settings->renderScale)) rs.renderScale = glm::clamp(settings->renderScale, 0.25f, 1.0f);
        rs.upscalingMode = static_cast<UpscalingMode>(std::clamp(settings->upscalingMode, 0, 3));
        rs.shadowQuality = static_cast<ShadowMapQuality>(std::clamp(settings->shadowQuality, 0, 5));
        rs.fillMode = static_cast<nri::FillMode>(std::clamp(settings->fillMode, 0, 1));
        if (std::isfinite(settings->taaBlendFactor)) rs.taaProperties.blendFactor = glm::clamp(settings->taaBlendFactor, 0.01f, 0.99f);
        rs.msaaProperties.sampleCount = std::clamp(settings->msaaSamples, 1, 8);
        if (std::isfinite(settings->fxaaEdgeThreshold)) rs.fxaaProperties.edgeThreshold = glm::clamp(settings->fxaaEdgeThreshold, 0.01f, 0.5f);
        rs.worldGrid3D.enabled = (settings->gridEnabled3D != 0);
        if (std::isfinite(settings->gridCellSize3D)) rs.worldGrid3D.cellSize = glm::clamp(settings->gridCellSize3D, 0.05f, 10.0f);

        if (scalabilityChanged)
        {
            rs.scalability.shadows = clampScal(settings->scalabilityShadows);
            rs.scalability.globalIllumination = clampScal(settings->scalabilityGI);
            rs.scalability.ambientOcclusion = static_cast<AOMode>(std::clamp(settings->scalabilityAO, 0, 2));
            rs.scalability.reflections = clampScal(settings->scalabilityReflections);
            rs.scalability.resolutionScale = clampScal(settings->scalabilityResolutionScale);
            rs.scalability.postProcessing = clampScal(settings->scalabilityPostProcessing);
            if (settings->scalabilityOverall <= 3)
            {
                rs.ApplyIndividualScalability();
            }
        }

        if (Ref<Scene> active = GetActiveScene())
        {
            rs.SyncToScene(active.get(), &m_EditorCamera);
        }
        SaveGameSettings();
        return true;
    }

    int EditorHostLayer::GetRenderMode() const
    {
        return m_SceneRenderer ? m_SceneRenderer->GetRenderMode() : 0;
    }

    bool EditorHostLayer::SetRenderMode(int renderMode)
    {
        if (!m_SceneRenderer)
            return false;
        const int clamped = std::clamp(renderMode, 0, 23);
        if (m_SceneRenderer->GetRenderMode() != clamped)
        {
            m_SceneRenderer->SetRenderMode(clamped);
            m_SceneRenderer->ResetTemporalHistory();
        }
        return true;
    }

    bool EditorHostLayer::GetSCGISettings(IgniteSCGISettings *outSettings) const
    {
        if (!outSettings || !m_SceneRenderer)
            return false;
        const auto &rs = m_SceneRenderer->sceneRenderSettings;
        *outSettings = {};
        outSettings->bounceCount = std::clamp(rs.scgiBounceCount, 0, 4);
        outSettings->traceBackend = std::clamp(rs.scgiTraceBackend, 0, 2);
        outSettings->activeCascades = std::clamp(rs.scgiActiveCascades, 2u, 4u);
        outSettings->raysPerPatch = std::clamp(rs.scgiRaysPerPatch, 1u, 16u);
        outSettings->warmUpMultiplier = std::clamp(rs.scgiWarmUpMultiplier, 1u, 4u);
        outSettings->intensity = rs.scgiIntensity;
        outSettings->temporalStability = rs.scgiTemporalStability;
        outSettings->baseCellSize = rs.scgiBaseCellSize;
        outSettings->baseHalfExtent = rs.scgiBaseHalfExtent;
        outSettings->enableRIS = rs.scgiEnableRIS ? 1u : 0u;
        outSettings->enableEmissiveMIS = rs.scgiEnableEmissiveMIS ? 1u : 0u;
        outSettings->bouncePatchAlloc = rs.scgiBouncePatchAlloc ? 1u : 0u;
        outSettings->spatialFilter = rs.scgiSpatialFilter ? 1u : 0u;
        outSettings->patchWarping = rs.scgiPatchWarping ? 1u : 0u;
        outSettings->resolveHalfRes = rs.scgiResolveHalfRes ? 1u : 0u;
        if (const SCGISystem *sys = m_SceneRenderer->GetSCGISystem())
        {
            outSettings->rayQueryCapable = sys->IsRayQueryCapable() ? 1u : 0u;
            outSettings->activeBackendIsRT = sys->IsLastFrameRayQuery() ? 1u : 0u;
        }
        return true;
    }

    bool EditorHostLayer::SetSCGISettings(const IgniteSCGISettings *settings)
    {
        if (!settings || !m_SceneRenderer)
            return false;
        auto &rs = m_SceneRenderer->sceneRenderSettings;
        const bool cellChanged = std::abs(rs.scgiBaseCellSize - settings->baseCellSize) > 0.005f
            || std::abs(rs.scgiBaseHalfExtent - settings->baseHalfExtent) > 0.05f
            || rs.scgiActiveCascades != settings->activeCascades;
        rs.scgiBounceCount = std::clamp(settings->bounceCount, 0, 4);
        rs.scgiTraceBackend = std::clamp(settings->traceBackend, 0, 2);
        rs.scgiActiveCascades = std::clamp(settings->activeCascades, 2u, 4u);
        rs.scgiRaysPerPatch = std::clamp(settings->raysPerPatch, 1u, 16u);
        rs.scgiWarmUpMultiplier = std::clamp(settings->warmUpMultiplier, 1u, 4u);
        rs.scgiIntensity = std::clamp(settings->intensity, 0.0f, 4.0f);
        rs.scgiTemporalStability = std::clamp(settings->temporalStability, 0.50f, 0.98f);
        rs.scgiBaseCellSize = std::clamp(settings->baseCellSize, 0.08f, 2.0f);
        rs.scgiBaseHalfExtent = std::clamp(settings->baseHalfExtent, 2.0f, 64.0f);
        rs.scgiEnableRIS = (settings->enableRIS != 0u);
        rs.scgiEnableEmissiveMIS = (settings->enableEmissiveMIS != 0u);
        rs.scgiBouncePatchAlloc = (settings->bouncePatchAlloc != 0u);
        rs.scgiSpatialFilter = (settings->spatialFilter != 0u);
        rs.scgiPatchWarping = (settings->patchWarping != 0u);
        rs.scgiResolveHalfRes = (settings->resolveHalfRes != 0u);
        if (cellChanged)
        {
            if (SCGISystem *sys = m_SceneRenderer->GetSCGISystem())
                sys->ResetWorldCache();
        }
        SaveGameSettings();
        return true;
    }

    bool EditorHostLayer::GetVGeomSettings(IgniteVGeomSettings *outSettings) const
    {
        if (!outSettings || !m_SceneRenderer)
            return false;
        const auto &rs = m_SceneRenderer->sceneRenderSettings;
        *outSettings = {};
        outSettings->errorThresholdPx = rs.vgeomErrorThresholdPx;
        outSettings->swMaxRectPx = rs.vgeomSWMaxRectPx;
        outSettings->overdrawScale = rs.vgeomOverdrawScale;
        outSettings->candidateClusters = m_SceneRenderer->GetVGeomLastCandidateCount();
        if (const VirtualGeometryPool *pool = m_SceneRenderer->GetVirtualGeometryPool())
        {
            outSettings->poolClusters = pool->GetTotalClusterCount();
            outSettings->poolVertices = pool->GetTotalVertexCount();
        }
        outSettings->enabled = rs.enableVirtualGeometry ? 1u : 0u;
        outSettings->enableConeCull = rs.vgeomEnableConeCull ? 1u : 0u;
        outSettings->enableHiZ = rs.vgeomEnableHiZ ? 1u : 0u;
        outSettings->enableSWRaster = rs.vgeomEnableSWRaster ? 1u : 0u;
        outSettings->twoPassHiZ = rs.vgeomTwoPassHiZ ? 1u : 0u;
        if (DeviceManager *dm = DeviceManager::GetInstance())
            outSettings->swRasterCapable = dm->IsShaderBufferInt64AtomicsSupported() ? 1u : 0u;
        return true;
    }

    bool EditorHostLayer::SetVGeomSettings(const IgniteVGeomSettings *settings)
    {
        if (!settings || !m_SceneRenderer)
            return false;
        auto &rs = m_SceneRenderer->sceneRenderSettings;
        if (std::isfinite(settings->errorThresholdPx))
            rs.vgeomErrorThresholdPx = std::clamp(settings->errorThresholdPx, 0.1f, 16.0f);
        if (std::isfinite(settings->swMaxRectPx))
            rs.vgeomSWMaxRectPx = std::clamp(settings->swMaxRectPx, 0.0f, 128.0f);
        if (std::isfinite(settings->overdrawScale))
            rs.vgeomOverdrawScale = std::clamp(settings->overdrawScale, 1.0f, 128.0f);
        rs.enableVirtualGeometry = (settings->enabled != 0u);
        rs.vgeomEnableConeCull = (settings->enableConeCull != 0u);
        rs.vgeomEnableHiZ = (settings->enableHiZ != 0u);
        rs.vgeomEnableSWRaster = (settings->enableSWRaster != 0u);
        rs.vgeomTwoPassHiZ = (settings->twoPassHiZ != 0u);
        SaveGameSettings();
        return true;
    }

    int EditorHostLayer::GetDebugShadowMode() const
    {
        return m_SceneRenderer ? m_SceneRenderer->GetDebugShadowMode() : 0;
    }

    bool EditorHostLayer::SetDebugShadowMode(int debugShadow)
    {
        if (!m_SceneRenderer)
            return false;
        const int clamped = std::clamp(debugShadow, 0, 2);
        m_SceneRenderer->SetDebugShadowMode(clamped);
        return true;
    }

    bool EditorHostLayer::GetRendererStats(IgniteRenderStats *outStats) const
    {
        if (!outStats || !m_SceneRenderer)
            return false;
        *outStats = {};
        const auto &timings = m_SceneRenderer->GetLastGPUTimingsMs();
        const auto &stats = Renderer::Stats;
        const auto &fpStats = m_SceneRenderer->GetLastFramePacket().stats;
        double totalGpuMs = 0.0;
        uint32_t count = 0;
        for (const auto &[name, ms] : timings)
        {
            totalGpuMs += ms;
            if (count < 16)
            {
                const size_t n = std::min(name.size(), size_t(63));
                std::memcpy(outStats->timings[count].name, name.data(), n);
                outStats->timings[count].name[n] = '\0';
                outStats->timings[count].ms = ms;
                ++count;
            }
        }
        outStats->totalGpuMs = totalGpuMs;
        outStats->indicesSubmitted = stats.indexCount3D;
        outStats->gpuVertexBufferBytes = stats.gpuVertexBufferBytes;
        outStats->gpuIndexBufferBytes = stats.gpuIndexBufferBytes;
        outStats->gpuConstantBufferBytes = stats.gpuConstantBufferBytes;
        outStats->drawCalls = static_cast<uint32_t>(stats.drawCallCount);
        outStats->shadowDrawCalls = static_cast<uint32_t>(stats.shadowDrawCallCount);
        outStats->staticMeshes = static_cast<uint32_t>(stats.staticMeshCount);
        outStats->skeletalMeshes = static_cast<uint32_t>(stats.skeletalMeshCount);
        outStats->quads2D = static_cast<uint32_t>(stats.quadCount);
        outStats->lines2D = static_cast<uint32_t>(stats.lineCount);
        outStats->circles2D = static_cast<uint32_t>(stats.circleCount);
        outStats->textGlyphs2D = static_cast<uint32_t>(stats.textCount);
        outStats->pointLights2D = static_cast<uint32_t>(stats.pointLight2dCount);
        outStats->timingCount = count;

        outStats->totalCpuMs = CPUTimings::GetMs(CPUTimingSlot::FrameTotal);
        outStats->vgeomPoolBytes = m_SceneRenderer->GetVirtualGeometryPool()
            ? m_SceneRenderer->GetVirtualGeometryPool()->GetAllocatedVRAMBytes()
            : 0ull;
        outStats->visibleStaticMeshes = fpStats.visibleStaticMeshes;
        outStats->totalStaticMeshes = fpStats.totalStaticMeshes;
        outStats->vgeomCandidateClusters = m_SceneRenderer->GetVGeomLastCandidateCount();

        uint32_t cpuCount = 0;
        const uint32_t slotCount = static_cast<uint32_t>(CPUTimingSlot::Count);
        for (uint32_t i = 0; i < slotCount && cpuCount < 16; ++i)
        {
            const auto slot = static_cast<CPUTimingSlot>(i);
            const char *name = CPUTimings::GetName(slot);
            if (!name || !*name)
                continue;
            const size_t n = std::min(std::strlen(name), size_t(63));
            std::memcpy(outStats->cpuTimings[cpuCount].name, name, n);
            outStats->cpuTimings[cpuCount].name[n] = '\0';
            outStats->cpuTimings[cpuCount].ms = CPUTimings::GetMs(slot);
            ++cpuCount;
        }
        outStats->cpuTimingCount = cpuCount;
        return true;
    }

    std::string EditorHostLayer::GetRendererStatsJson() const
    {
        if (!m_SceneRenderer)
            return "{}";

        const auto &timings = m_SceneRenderer->GetLastGPUTimingsMs();
        const auto &stats = Renderer::Stats;
        const auto &fpStats = m_SceneRenderer->GetLastFramePacket().stats;

        nlohmann::json gpuTimingsJson = nlohmann::json::array();
        double totalGpuMs = 0.0;
        for (const auto &[name, ms] : timings)
        {
            gpuTimingsJson.push_back({ { "name", name }, { "ms", ms } });
            totalGpuMs += ms;
        }

        nlohmann::json cpuTimingsJson = nlohmann::json::array();
        const uint32_t slotCount = static_cast<uint32_t>(CPUTimingSlot::Count);
        for (uint32_t i = 0; i < slotCount; ++i)
        {
            const auto slot = static_cast<CPUTimingSlot>(i);
            const char *name = CPUTimings::GetName(slot);
            if (name && *name)
            {
                cpuTimingsJson.push_back({ { "name", name }, { "ms", CPUTimings::GetMs(slot) } });
            }
        }

        nlohmann::json pipelinesJson = nlohmann::json::array();
        for (const auto &[name, count] : stats.pipelineCounts)
        {
            pipelinesJson.push_back({ { "name", name }, { "count", count } });
        }

        nlohmann::json bindingsJson = nlohmann::json::array();
        for (const auto &[name, count] : stats.bindingSetCounts)
        {
            bindingsJson.push_back({ { "name", name }, { "count", count } });
        }

        const uint64_t vgeomPoolBytes = m_SceneRenderer->GetVirtualGeometryPool()
            ? m_SceneRenderer->GetVirtualGeometryPool()->GetAllocatedVRAMBytes()
            : 0ull;

        nlohmann::json j = {
            { "totalCpuMs", CPUTimings::GetMs(CPUTimingSlot::FrameTotal) },
            { "totalGpuMs", totalGpuMs },
            { "drawCalls", stats.drawCallCount },
            { "shadowDrawCalls", stats.shadowDrawCallCount },
            { "staticMeshes", stats.staticMeshCount },
            { "visibleStaticMeshes", fpStats.visibleStaticMeshes },
            { "totalStaticMeshes", fpStats.totalStaticMeshes },
            { "skeletalMeshes", stats.skeletalMeshCount },
            { "vgeomCandidateClusters", m_SceneRenderer->GetVGeomLastCandidateCount() },
            { "vgeomPoolBytes", vgeomPoolBytes },
            { "indicesSubmitted", stats.indexCount3D },
            { "quads2D", stats.quadCount },
            { "lines2D", stats.lineCount },
            { "circles2D", stats.circleCount },
            { "textGlyphs2D", stats.textCount },
            { "pointLights2D", stats.pointLight2dCount },
            { "gpuVertexBufferBytes", stats.gpuVertexBufferBytes },
            { "gpuIndexBufferBytes", stats.gpuIndexBufferBytes },
            { "gpuConstantBufferBytes", stats.gpuConstantBufferBytes },
            { "gpuTimings", gpuTimingsJson },
            { "cpuTimings", cpuTimingsJson },
            { "pipelines", pipelinesJson },
            { "bindingSets", bindingsJson }
        };
        return j.dump();
    }

    bool EditorHostLayer::StartGIBake()
    {
        Ref<Scene> activeScene = GetActiveScene();
        if (!activeScene || !m_ActiveProject || m_GIBaker.IsBaking())
            return false;

        Entity bakeVolume;
        auto view = activeScene->registry->view<IrradianceVolumeComponent>();
        for (entt::entity e : view)
        {
            bakeVolume = Entity(e, activeScene.get());
            break;
        }
        if (!bakeVolume.IsValid())
        {
            m_LastGIError = "No IrradianceVolumeComponent in active scene";
            return false;
        }

        const std::string sceneName = m_CurrentSceneFilepath.empty() ? "Scene" : m_CurrentSceneFilepath.stem().string();
        const std::filesystem::path bakedDir = m_ActiveProject->GetDirectory() / "Baked" / sceneName;
        std::filesystem::create_directories(bakedDir);
        const std::filesystem::path output = bakedDir / (std::to_string(static_cast<uint64_t>(bakeVolume.GetUUID())) + ".igi");

        m_LastGIError.clear();
        return m_GIBaker.StartBake(activeScene.get(), activeScene->GetAssetManager(), bakeVolume, output);
    }

    bool EditorHostLayer::BakeReflectionProbes()
    {
        Ref<Scene> activeScene = GetActiveScene();
        if (!activeScene || !m_ActiveProject || m_GIBaker.IsBaking())
            return false;

        const std::string sceneName = m_CurrentSceneFilepath.empty() ? "Scene" : m_CurrentSceneFilepath.stem().string();
        const std::filesystem::path bakedDir = m_ActiveProject->GetDirectory() / "Baked" / sceneName;
        std::filesystem::create_directories(bakedDir);

        const bool ok = m_GIBaker.BakeReflectionProbes(
            activeScene.get(),
            activeScene->GetAssetManager(),
            m_SceneRenderer ? m_SceneRenderer->GetIrradianceVolume().get() : nullptr,
            bakedDir);
        if (m_SceneRenderer)
        {
            m_SceneRenderer->ClearReflectionProbeSet();
        }
        if (ok)
        {
            activeScene->SetDirtyFlag(true);
            BumpSceneRevision();
        }
        return ok;
    }

    bool EditorHostLayer::ClearGIBakedData()
    {
        Ref<Scene> activeScene = GetActiveScene();
        if (!activeScene || m_GIBaker.IsBaking())
            return false;

        for (entt::entity e : activeScene->registry->view<IrradianceVolumeComponent>())
        {
            auto &vol = activeScene->registry->get<IrradianceVolumeComponent>(e);
            vol.bakedAssetPath.clear();
            vol.bakeHash = 0;
        }
        for (entt::entity e : activeScene->registry->view<ReflectionProbeComponent>())
        {
            auto &rp = activeScene->registry->get<ReflectionProbeComponent>(e);
            rp.bakedAssetPath.clear();
            rp.bakeHash = 0;
        }
        if (m_SceneRenderer)
        {
            m_SceneRenderer->ClearIrradianceVolume();
            m_SceneRenderer->ClearReflectionProbeSet();
        }
        activeScene->SetDirtyFlag(true);
        BumpSceneRevision();
        return true;
    }

    void EditorHostLayer::CancelGIBake()
    {
        if (m_GIBaker.IsBaking())
        {
            m_GIBaker.CancelBake();
        }
    }

    std::string EditorHostLayer::GetGIStatusJson() const
    {
        Ref<Scene> activeScene = m_ActiveScene ? m_ActiveScene : (m_ActiveProject ? m_ActiveProject->LockActiveScene() : nullptr);
        bool hasVolume = false;
        bool outOfDate = false;
        int probeCount = 0;
        if (activeScene && activeScene->registry)
        {
            hasVolume = !activeScene->registry->view<IrradianceVolumeComponent>().empty();
            outOfDate = hasVolume && IsSceneGIOutOfDate(activeScene.get());
            probeCount = static_cast<int>(activeScene->registry->view<ReflectionProbeComponent>().size());
        }
        nlohmann::json j = {
            { "hasVolume", hasVolume },
            { "reflectionProbeCount", probeCount },
            { "outOfDate", outOfDate },
            { "isBaking", m_GIBaker.IsBaking() },
            { "progress", m_GIBaker.GetProgress() },
            { "completedProbes", m_GIBaker.GetCompletedProbes() },
            { "totalProbes", m_GIBaker.GetTotalProbes() },
            { "finishedOk", m_GIBaker.DidFinishSuccessfully() },
            { "lastError", m_LastGIError }
        };
        return j.dump();
    }

    bool EditorHostLayer::GetGIStatus(IgniteGIStatus *outStatus) const
    {
        if (!outStatus)
            return false;
        *outStatus = {};
        Ref<Scene> activeScene = m_ActiveScene ? m_ActiveScene : (m_ActiveProject ? m_ActiveProject->LockActiveScene() : nullptr);
        if (activeScene && activeScene->registry)
        {
            const bool hasVolume = !activeScene->registry->view<IrradianceVolumeComponent>().empty();
            outStatus->hasVolume = hasVolume ? 1 : 0;
            outStatus->outOfDate = (hasVolume && IsSceneGIOutOfDate(activeScene.get())) ? 1 : 0;
            outStatus->reflectionProbeCount = static_cast<int32_t>(activeScene->registry->view<ReflectionProbeComponent>().size());
        }
        outStatus->isBaking = m_GIBaker.IsBaking() ? 1 : 0;
        outStatus->progress = m_GIBaker.GetProgress();
        outStatus->completedProbes = static_cast<uint32_t>(m_GIBaker.GetCompletedProbes());
        outStatus->totalProbes = static_cast<uint32_t>(m_GIBaker.GetTotalProbes());
        outStatus->finishedOk = m_GIBaker.DidFinishSuccessfully() ? 1 : 0;
        return true;
    }

    std::string EditorHostLayer::GetEngineStatusJson() const
    {
        const bool workerBusy = AssetWorker::IsBusy();
        const int activeJobs = AssetWorker::GetActiveJobCount();
        float progress = 0.0f;
        std::string status = AssetWorker::GetLastStatus();
        if (status.empty())
            status = "Ready";

        bool allReady = true;
        uint32_t readyAssets = 0;
        uint32_t totalAssets = 0;

        if (m_ActiveScene)
        {
            const SceneAssetLoadProgress sap = m_ActiveScene->GetAssetLoadProgress();
            allReady = sap.allReady;
            readyAssets = static_cast<uint32_t>(sap.readyAssets);
            totalAssets = static_cast<uint32_t>(sap.totalAssets);
            if (!sap.allReady)
            {
                progress = std::clamp(sap.progress, 0.02f, 0.99f);
                status = std::format("Loading scene assets ({}/{})...", sap.readyAssets, sap.totalAssets);
            }
        }

        if (allReady && workerBusy)
        {
            const float wp = AssetWorker::GetProgress();
            progress = wp > 0.0f ? wp : 0.15f;
        }
        else if (allReady && !workerBusy)
        {
            progress = 0.0f;
            if (status.rfind("Loading scene assets", 0) == 0)
                status = "Ready";
        }

        return nlohmann::json({
            { "status", status },
            { "progress", progress },
            { "readyAssets", readyAssets },
            { "totalAssets", totalAssets },
            { "allReady", allReady },
            { "workerBusy", workerBusy },
            { "activeJobs", activeJobs }
        }).dump();
    }

    bool EditorHostLayer::GetEngineStatus(IgniteEngineStatus *outStatus) const
    {
        if (!outStatus)
            return false;
        *outStatus = {};
        const bool workerBusy = AssetWorker::IsBusy();
        const int activeJobs = AssetWorker::GetActiveJobCount();
        float progress = 0.0f;
        std::string status = AssetWorker::GetLastStatus();
        if (status.empty())
            status = "Ready";

        bool allReady = true;
        uint32_t readyAssets = 0;
        uint32_t totalAssets = 0;
        if (m_ActiveScene)
        {
            const SceneAssetLoadProgress sap = m_ActiveScene->GetAssetLoadProgress();
            allReady = sap.allReady;
            readyAssets = static_cast<uint32_t>(sap.readyAssets);
            totalAssets = static_cast<uint32_t>(sap.totalAssets);
            if (!sap.allReady)
            {
                progress = std::clamp(sap.progress, 0.02f, 0.99f);
                status = std::format("Loading scene assets ({}/{})...", sap.readyAssets, sap.totalAssets);
            }
        }
        if (allReady && workerBusy)
        {
            const float wp = AssetWorker::GetProgress();
            progress = wp > 0.0f ? wp : 0.15f;
        }
        else if (allReady && !workerBusy)
        {
            progress = 0.0f;
            if (status.rfind("Loading scene assets", 0) == 0)
                status = "Ready";
        }

        outStatus->completed = readyAssets;
        outStatus->total = totalAssets;
        outStatus->activeJobs = activeJobs;
        outStatus->progress = progress;
        outStatus->isLoading = !allReady ? 1 : 0;
        outStatus->workerBusy = workerBusy ? 1 : 0;
        const size_t n = std::min(status.size(), size_t(127));
        std::memcpy(outStatus->status, status.data(), n);
        outStatus->status[n] = '\0';
        return true;
    }

    bool EditorHostLayer::EnterPrefabIsolation(uint64_t prefabHandle)
    {
        if (prefabHandle == 0)
            return false;

        AssetManager *am = AssetManager::GetInstance();
        if (!am)
            return false;

        Ref<Prefab> prefab = am->GetAssetImmediate<Prefab>(AssetHandle(prefabHandle));
        if (!prefab || !prefab->GetPrefabScene())
        {
            LOG_ERROR("[EditorHostLayer] Failed to open prefab {} for isolation editing", prefabHandle);
            return false;
        }

        SceneStop();
        if (m_IsInPrefabIsolationMode)
            ExitPrefabIsolation(true);

        m_MainSceneBeforeIsolation = m_ActiveScene;
        m_EditingPrefab = prefab;
        m_EditingPrefabHandle = AssetHandle(prefabHandle);
        m_IsInPrefabIsolationMode = true;

        if (auto *cmdMgr = CommandManager::GetInstance())
            cmdMgr->ClearSceneHistory();

        if (m_SceneRenderer)
            m_SceneRenderer->SetPrefabIsolationMode(true);
        SetActiveScene(prefab->GetPrefabScene());
        return true;
    }

    bool EditorHostLayer::ExitPrefabIsolation(bool save)
    {
        if (!m_IsInPrefabIsolationMode)
            return false;

        AssetManager *am = AssetManager::GetInstance();
        Ref<Prefab> savedPrefab = m_EditingPrefab;
        const bool isDirty = savedPrefab && savedPrefab->GetPrefabScene() && savedPrefab->GetPrefabScene()->IsDirty();
        bool savedAny = false;

        if (save && isDirty && savedPrefab && m_EditingPrefabHandle != AssetHandle(0) && am)
        {
            const auto &meta = am->GetMetaData(m_EditingPrefabHandle);
            if (!meta.filepath.empty())
            {
                const std::filesystem::path fullPath = m_ActiveProject
                    ? m_ActiveProject->GetProjectFilepath(meta.filepath)
                    : meta.filepath;
                am->SuppressWatchPath(fullPath);
                if (savedPrefab->Serialize(fullPath))
                {
                    if (auto ps = savedPrefab->GetPrefabScene())
                        ps->SetDirtyFlag(false);
                    if (m_ActiveProject)
                        ThumbnailGenerator::Get().InvalidateThumbnail(m_ActiveProject.get(), m_EditingPrefabHandle, fullPath);
                    savedAny = true;
                }
            }
        }

        Ref<Scene> prevScene = m_MainSceneBeforeIsolation ? m_MainSceneBeforeIsolation : m_EditorScene;
        const AssetHandle editingHandle = m_EditingPrefabHandle;

        m_IsInPrefabIsolationMode = false;
        m_EditingPrefab.reset();
        m_EditingPrefabHandle = AssetHandle(0);
        m_MainSceneBeforeIsolation.reset();
        if (m_SceneRenderer)
            m_SceneRenderer->SetPrefabIsolationMode(false);

        if (auto *cmdMgr = CommandManager::GetInstance())
            cmdMgr->ClearSceneHistory();

        if (savedAny && editingHandle != AssetHandle(0))
        {
            SceneManager::SyncAllPrefabInstancesAcrossProject(
                m_ActiveProject.get(),
                editingHandle,
                { prevScene.get(), m_EditorScene.get() },
                savedPrefab);
            SignalBus::Emit(AssetChangeSignal{ editingHandle, AssetType::Prefab });
        }

        if (prevScene)
            SetActiveScene(prevScene);
        BumpSceneRevision();
        return true;
    }

    std::string EditorHostLayer::GetPrefabIsolationJson() const
    {
        std::string name;
        bool dirty = false;
        if (m_IsInPrefabIsolationMode)
        {
            if (AssetManager *am = AssetManager::GetInstance())
            {
                const auto &meta = am->GetMetaData(m_EditingPrefabHandle);
                if (!meta.filepath.empty())
                    name = meta.filepath.filename().string();
            }
            if (m_EditingPrefab && m_EditingPrefab->GetPrefabScene())
                dirty = m_EditingPrefab->GetPrefabScene()->IsDirty();
        }
        return nlohmann::json({
            { "active", m_IsInPrefabIsolationMode },
            { "handle", static_cast<uint64_t>(m_EditingPrefabHandle) },
            { "name", name },
            { "dirty", dirty }
        }).dump();
    }

    bool EditorHostLayer::GetPrefabIsolation(IgnitePrefabIsolation *outInfo) const
    {
        if (!outInfo)
            return false;
        *outInfo = {};
        outInfo->active = m_IsInPrefabIsolationMode ? 1 : 0;
        std::string name;
        if (m_IsInPrefabIsolationMode)
        {
            if (AssetManager *am = AssetManager::GetInstance())
            {
                const auto &meta = am->GetMetaData(m_EditingPrefabHandle);
                if (!meta.filepath.empty())
                    name = meta.filepath.filename().string();
            }
            if (name.empty())
                name = "Prefab";
        }
        const size_t n = std::min(name.size(), size_t(127));
        std::memcpy(outInfo->name, name.data(), n);
        outInfo->name[n] = '\0';
        return true;
    }

    // =========================================================================
    // M8 & M9 Hosted Asset Editors Implementation
    // =========================================================================

    static void ConfigureHostedPreviewRenderer(HostedAssetEditor &ed, AssetManager *am)
    {
        if (!ed.asset)
            return;

        const bool wants3D =
            ed.type == AssetType::Material ||
            ed.type == AssetType::StaticMesh ||
            ed.type == AssetType::SkeletalMesh ||
            ed.type == AssetType::Skeleton ||
            ed.type == AssetType::SkeletalAnimation ||
            ed.type == AssetType::AnimationMontage ||
            ed.type == AssetType::AnimatorController ||
            ed.type == AssetType::Widget;

        if (!wants3D)
            return;

        if (!ed.previewRenderer)
        {
            ed.previewRenderer = CreateRef<AssetSceneRenderer>();
            ed.previewRenderer->GetPostProcessingSettings().tonemapMode = TonemapMode::Filmic;
        }
        if (ed.auxSurfaceId == 0)
        {
            // Allocated on OpenAssetEditor via EditorHostLayer::m_NextAssetAuxSurfaceId
        }

        if (ed.type == AssetType::Material)
        {
            static constexpr EMeshType kMeshTypes[] = {
                EMeshType::UV_SPHERE, EMeshType::CUBE, EMeshType::CYLINDER, EMeshType::TORUS, EMeshType::PLANE
            };
            const int idx = std::clamp(ed.previewMeshType, 0, 4);
            ed.previewRenderer->SetPreviewStaticMesh(Renderer::GetDefaultMesh(kMeshTypes[idx]));
            ed.previewRenderer->SetPreviewMaterial(ed.asset->As<Material>());
        }
        else if (ed.type == AssetType::StaticMesh)
        {
            ed.previewRenderer->SetPreviewStaticMesh(ed.asset->As<StaticMesh>());
            ed.previewRenderer->SetPreviewForcedLOD(ed.forcedLod);
            ed.previewRenderer->SetPreviewWireframe(ed.wireframe);
        }
        else if (ed.type == AssetType::SkeletalMesh)
        {
            ed.previewRenderer->SetPreviewSkeletalMesh(ed.asset->As<SkeletalMesh>());
            ed.previewRenderer->SetPreviewForcedLOD(ed.forcedLod);
            ed.previewRenderer->SetPreviewWireframe(ed.wireframe);
        }
        else if (ed.type == AssetType::SkeletalAnimation && am)
        {
            // Manual drag-and-drop / explicit selection only (no auto-pick).
            Ref<SkeletalMesh> meshToUse;
            if (ed.previewSkeletalMeshHandle != AssetHandle(0))
            {
                meshToUse = am->GetAsset<SkeletalMesh>(ed.previewSkeletalMeshHandle);
            }
            ed.previewRenderer->SetPreviewSkeletalMesh(meshToUse);
        }
        else if (ed.type == AssetType::AnimatorController && am)
        {
            auto ac = ed.asset->As<AnimatorController>();
            Ref<SkeletalMesh> meshToUse;
            if (ed.previewSkeletalMeshHandle != AssetHandle(0))
            {
                meshToUse = am->GetAsset<SkeletalMesh>(ed.previewSkeletalMeshHandle);
            }
            if (!meshToUse && ac)
            {
                for (const auto &[h, meta] : am->GetAssetAssetRegistry())
                {
                    if (meta.type != AssetType::SkeletalMesh) continue;
                    if (auto sm = am->GetAsset<SkeletalMesh>(h))
                    {
                        if (ac->GetSkeletonHandle() != AssetHandle(0) && sm->GetSkeletonHandle() == ac->GetSkeletonHandle())
                        {
                            meshToUse = sm;
                            ed.previewSkeletalMeshHandle = h;
                            break;
                        }
                    }
                }
            }
            ed.previewRenderer->SetPreviewSkeletalMesh(meshToUse);
        }
        else if (ed.type == AssetType::AnimationMontage && am)
        {
            auto mnt = ed.asset->As<AnimationMontage>();
            if (mnt && mnt->GetSkeletonHandle() != AssetHandle(0))
            {
                for (const auto &[h, meta] : am->GetAssetAssetRegistry())
                {
                    if (meta.type == AssetType::SkeletalMesh)
                    {
                        if (auto sm = am->GetAsset<SkeletalMesh>(h))
                        {
                            if (sm->GetSkeletonHandle() == mnt->GetSkeletonHandle())
                            {
                                ed.previewRenderer->SetPreviewSkeletalMesh(sm);
                                break;
                            }
                        }
                    }
                }
            }
        }
        else if (ed.type == AssetType::Widget)
        {
            ed.previewRenderer->SetPreviewWidget(ed.asset->As<WidgetCanvas>());
            ed.previewRenderer->SetPreviewInteractionEnabled(ed.widgetInteractive);
        }
    }

    static nlohmann::json CollectRmlDomJson(Rml::Element *el)
    {
        if (!el)
            return nullptr;
        nlohmann::json children = nlohmann::json::array();
        for (int i = 0; i < el->GetNumChildren(); ++i)
        {
            children.push_back(CollectRmlDomJson(el->GetChild(i)));
        }
        return {
            { "tag", el->GetTagName() },
            { "id", el->GetId() },
            { "classes", el->GetClassNames() },
            { "visible", el->IsVisible() },
            { "children", children }
        };
    }

    static std::string AssetTypeToStringHost(AssetType t)
    {
        switch (t)
        {
            case AssetType::Material: return "Material";
            case AssetType::Material2D: return "Material2D";
            case AssetType::Texture: return "Texture";
            case AssetType::StaticMesh: return "StaticMesh";
            case AssetType::SkeletalMesh: return "SkeletalMesh";
            case AssetType::Skeleton: return "Skeleton";
            case AssetType::SkeletalAnimation: return "SkeletalAnimation";
            case AssetType::AnimationMontage: return "AnimationMontage";
            case AssetType::AnimatorController: return "AnimatorController";
            case AssetType::AnimatorController2D: return "AnimatorController2D";
            case AssetType::InputAction: return "InputAction";
            case AssetType::InputMappingContext: return "InputMappingContext";
            case AssetType::VfxEffect: return "VfxEffect";
            case AssetType::SurfaceAudioTable: return "SurfaceAudioTable";
            case AssetType::SoundCue: return "SoundCue";
            case AssetType::Animation2D: return "Animation2D";
            case AssetType::SpriteSheet: return "SpriteSheet";
            case AssetType::BlendSpace: return "BlendSpace";
            case AssetType::LocomotionController: return "LocomotionController";
            case AssetType::Terrain: return "TerrainData";
            case AssetType::ScriptableObject: return "ScriptableObject";
            case AssetType::LuaScript: return "LuaScript";
            case AssetType::CSharpScript: return "CSharpScript";
            case AssetType::Widget: return "Widget";
            default: return "Unknown";
        }
    }

    // Frames the previewed asset by its AABB (bounding sphere fitted to the FOV) instead of a fixed distance.
    static void FocusHostedPreviewCamera(HostedAssetEditor &ed, bool resetAngles = true)
    {
        glm::vec3 center(0.0f);
        float radius = 1.0f;
        bool haveBounds = false;

        auto fromAABB = [&](const AABB &aabb)
        {
            if (glm::length(aabb.GetSize()) > 1e-4f)
            {
                center = (aabb.min + aabb.max) * 0.5f;
                radius = glm::max(glm::length(aabb.max - aabb.min) * 0.5f, 0.05f);
                haveBounds = true;
            }
        };

        if (ed.asset)
        {
            if (auto sm = ed.asset->As<StaticMesh>())
                fromAABB((glm::length(sm->localAABB.GetSize()) > 1e-4f) ? sm->localAABB : sm->CalculateLocalAABB());
            else if (auto skm = ed.asset->As<SkeletalMesh>())
                fromAABB((glm::length(skm->localAABB.GetSize()) > 1e-4f) ? skm->localAABB : skm->CalculateLocalAABB());
            else if (auto sk = ed.asset->As<Skeleton>())
            {
                sk->UpdateGlobalTransforms();
                if (!sk->joints.empty())
                {
                    glm::vec3 mn(std::numeric_limits<float>::max());
                    glm::vec3 mx(std::numeric_limits<float>::lowest());
                    for (const auto &j : sk->joints)
                    {
                        const glm::vec3 p = glm::vec3(j.globalTransform[3]);
                        mn = glm::min(mn, p);
                        mx = glm::max(mx, p);
                    }
                    fromAABB(AABB::FromMinMax(mn, mx));
                }
            }
        }

        if (!haveBounds && ed.previewRenderer)
        {
            if (const auto &sm = ed.previewRenderer->GetPreviewStaticMesh())
                fromAABB((glm::length(sm->localAABB.GetSize()) > 1e-4f) ? sm->localAABB : sm->CalculateLocalAABB());
            else if (const auto &skm = ed.previewRenderer->GetPreviewSkeletalMesh())
                fromAABB((glm::length(skm->localAABB.GetSize()) > 1e-4f) ? skm->localAABB : skm->CalculateLocalAABB());
        }

        if (ed.previewRenderer)
        {
            const auto bounds = ed.previewRenderer->ComputePreviewBounds(ed.previewCamera.fov);
            if (bounds.valid)
            {
                ed.previewBounds = bounds;
                ed.previewCamera.nearPlane = bounds.nearPlane;
                ed.previewCamera.farPlane = bounds.farPlane;
                ed.previewCamera.controls.minDistance = bounds.minDistance;
                ed.previewCamera.controls.maxDistance = bounds.maxDistance;
                ed.previewCamera.SetTarget(bounds.center);
                ed.previewCamera.SetDistance(bounds.defaultDistance);
                if (resetAngles)
                {
                    ed.previewCamera.yaw = glm::radians(45.0f);
                    ed.previewCamera.pitch = glm::radians(18.0f);
                }
                ed.previewCamera.UpdateSphericalPosition();
                ed.previewCamera.UpdateView();
                ed.previewCamera.UpdateProjection(std::max(64u, ed.previewWidth), std::max(64u, ed.previewHeight));
                return;
            }
        }

        const float halfFov = glm::radians(glm::clamp(ed.previewCamera.fov, 10.0f, 140.0f)) * 0.5f;
        const float distance = haveBounds ? (radius / std::sin(halfFov)) * 1.15f : 3.6f;

        ed.previewCamera.SetTarget(center);
        ed.previewCamera.SetDistance(glm::clamp(distance, 0.002f, 5000.0f));
        if (resetAngles)
        {
            ed.previewCamera.yaw = glm::radians(45.0f);
            ed.previewCamera.pitch = glm::radians(18.0f);
        }
        ed.previewCamera.UpdateSphericalPosition();
        ed.previewCamera.UpdateView();
    }

    void EditorHostLayer::InitHostedPreview(HostedAssetEditor &ed)
    {
        ed.previewCamera = EditorCamera("AssetPreviewCamera");
        ed.previewCamera.SetTarget(glm::vec3(0.0f));
        ed.previewCamera.SetDistance(3.6f);
        ed.previewCamera.yaw = glm::radians(45.0f);
        ed.previewCamera.pitch = glm::radians(18.0f);
        ed.previewCamera.UpdateSphericalPosition();
        ed.previewCamera.UpdateView();
        ed.previewCamera.UpdateProjection(ed.previewWidth, ed.previewHeight);

        if (ed.type == AssetType::Texture && ed.asset)
        {
            if (auto tex = ed.asset->As<Texture>())
            {
                ed.texCreateInfo = tex->GetCreateInfo();
                ed.texCreateInfoInit = true;
            }
        }
        ConfigureHostedPreviewRenderer(ed, AssetManager::GetInstance());
        FocusHostedPreviewCamera(ed);
    }

    bool EditorHostLayer::OpenAssetEditor(uint64_t handle)
    {
        if (handle == 0)
            return false;

        if (m_HostedAssetEditors.contains(handle))
            return true;

        AssetManager *am = AssetManager::GetInstance();
        if (!am)
            return false;

        Ref<Asset> loaded = am->GetAssetImmediate(AssetHandle(handle));
        if (!loaded)
            loaded = am->GetAsset(AssetHandle(handle));
        if (!loaded)
            return false;

        HostedAssetEditor ed;
        ed.handle = AssetHandle(handle);
        ed.metadata = am->GetMetaData(AssetHandle(handle));
        ed.type = (ed.metadata.type != AssetType::Invalid) ? ed.metadata.type : loaded->GetAssetType();
        ed.asset = loaded;
        ed.auxSurfaceId = m_NextAssetAuxSurfaceId++;
        if (ed.type == AssetType::SkeletalMesh)
        {
            if (auto skm = loaded->As<SkeletalMesh>())
            {
                ed.animPlaying = (skm->GetAnimatorHandle() != AssetHandle(0));
                ed.previewLastAnimatorHandle = skm->GetAnimatorHandle();
            }
        }
        else if (ed.type == AssetType::AnimatorController)
        {
            ed.animPlaying = true;
            ed.animLoop = true;
        }
        InitHostedPreview(ed);
        m_HostedAssetEditors[handle] = std::move(ed);

        if (auto *cmd = CommandManager::GetInstance())
        {
            (void)cmd->GetOrCreateAssetHistory(handle);
        }
        return true;
    }

    bool EditorHostLayer::CloseAssetEditor(uint64_t handle, bool save)
    {
        if (save)
        {
            (void)SaveAssetEditor(handle);
        }
        auto it = m_HostedAssetEditors.find(handle);
        if (it == m_HostedAssetEditors.end())
            return false;

        if (auto *dm = DeviceManager::GetInstance())
        {
            if (it->second.auxSurfaceId != 0)
                dm->DestroyAuxSharedSurface(it->second.auxSurfaceId);
        }
        m_HostedAssetEditors.erase(it);
        return true;
    }

    bool EditorHostLayer::SaveAssetEditor(uint64_t handle)
    {
        auto it = m_HostedAssetEditors.find(handle);
        if (it == m_HostedAssetEditors.end() || !it->second.asset || !m_ActiveProject)
            return false;

        HostedAssetEditor &ed = it->second;
        const std::filesystem::path savePath = m_ActiveProject->GetProjectFilepath(ed.metadata.filepath);
        const std::filesystem::path metaPath = (ed.type == AssetType::Texture)
            ? Texture::GetMetaPath(m_ActiveProject.get(), ed.metadata)
            : Asset::GetMetaFilePath(savePath);

        bool saved = false;
        if (ed.type == AssetType::Texture)
        {
            auto tex = ed.asset->As<Texture>();
            if (tex)
            {
                const TextureCreateInfo ci = ed.texCreateInfoInit ? ed.texCreateInfo : tex->GetCreateInfo();
                saved = Texture::SerializeMetaFile(metaPath, ed.handle, ci);
                if (saved) tex->SetDirtyFlag(false);
            }
        }
        else if (ed.type == AssetType::VfxEffect)
        {
            std::string ext = savePath.extension().string();
            std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (ext == ".ixvfx")
            {
                saved = ed.asset->Serialize(savePath);
                if (saved)
                {
                    ed.asset->SetDirtyFlag(false);
                    ed.asset->NotifyChange();
                    (void)ed.asset->SerializeMetaFile(metaPath);
                }
            }
            else
            {
                // Raw Effekseer binary (.efk / .efkefc) must never be overwritten with JSON metadata.
                saved = true;
                ed.asset->SetDirtyFlag(false);
            }
        }
        else
        {
            if (ed.type == AssetType::Material)
            {
                if (auto mat = ed.asset->As<Material>())
                    mat->InvalidateBindingSet();
            }
            saved = ed.asset->Serialize(savePath);
            if (saved)
            {
                ed.asset->SetDirtyFlag(false);
                ed.asset->NotifyChange();
                (void)ed.asset->SerializeMetaFile(metaPath);
            }
        }

        if (saved)
        {
            ed.dirty = false;
            if (auto *cmd = CommandManager::GetInstance())
            {
                if (CommandHistory *hist = cmd->FindAssetHistory(handle))
                    hist->MarkSaved();
            }
        }
        return saved;
    }

    void EditorHostLayer::NotifyAssetExternallyModified(uint64_t handle, bool savedToDisk)
    {
        auto it = m_HostedAssetEditors.find(handle);
        if (it == m_HostedAssetEditors.end())
            return;

        HostedAssetEditor &ed = it->second;
        ed.dirty = !savedToDisk;
        if (savedToDisk)
        {
            if (auto *cmd = CommandManager::GetInstance())
            {
                if (CommandHistory *hist = cmd->FindAssetHistory(handle))
                    hist->MarkSaved();
            }
        }
    }

    std::string EditorHostLayer::SerializeHostedAssetJson(HostedAssetEditor &ed) const
    {
        using json = nlohmann::json;
        if (!ed.asset)
            return "{}";

        auto am = AssetManager::GetInstance();
        json out = {
            { "handle", static_cast<uint64_t>(ed.handle) },
            { "type", AssetTypeToStringHost(ed.type) },
            { "name", ed.metadata.filepath.filename().string() },
            { "filepath", ed.metadata.filepath.generic_string() },
            { "dirty", ed.dirty || ed.asset->IsDirty() },
            { "hasPreview3D", ed.previewRenderer != nullptr },
            { "previewMeshType", ed.previewMeshType },
            { "wireframe", ed.wireframe },
            { "forcedLod", ed.forcedLod },
            { "animTime", ed.animTime },
            { "animPlaying", ed.animPlaying },
            { "animSpeed", ed.animSpeed },
            { "animLoop", ed.animLoop },
            { "previewInScene", ed.previewInScene },
            { "widgetInteractive", ed.widgetInteractive },
            { "widgetDebugger", ed.widgetDebugger },
        };

        switch (ed.type)
        {
        case AssetType::Material:
        {
            auto mat = ed.asset->As<Material>();
            if (mat)
            {
                const auto &g = mat->gpuData;
                out["materialName"] = mat->name;
                out["materialType"] = static_cast<int>(mat->GetType());
                out["cullMode"] = static_cast<int>(mat->GetCullMode());
                out["baseColor"] = { g.baseColorFactor.x, g.baseColorFactor.y, g.baseColorFactor.z, g.baseColorFactor.w };
                out["emissiveColor"] = { g.emissiveFactor.x, g.emissiveFactor.y, g.emissiveFactor.z, g.emissiveFactor.w };
                out["metallic"] = g.metallicFactor;
                out["roughness"] = g.roughnessFactor;
                out["occlusionStrength"] = g.occlusionStrength;
                out["metallicChannel"] = g.metallicChannel;
                out["roughnessChannel"] = g.roughnessChannel;
                out["tiling"] = { g.tilingFactor.x, g.tilingFactor.y };
                out["baseWeight"] = g.baseWeight;
                out["specularWeight"] = g.specularWeight;
                out["specularIOR"] = g.specularIOR;
                out["specularAnisotropy"] = g.specularAnisotropy;
                out["coatWeight"] = g.coatWeight;
                out["coatRoughness"] = g.coatRoughness;
                out["coatIOR"] = g.coatIOR;
                out["coatColor"] = { g.coatColor.x, g.coatColor.y, g.coatColor.z, g.coatColor.w };
                out["subsurfaceWeight"] = g.subsurfaceWeight;
                out["subsurfaceScale"] = g.subsurfaceScale;
                out["subsurfaceColor"] = { g.subsurfaceColor.x, g.subsurfaceColor.y, g.subsurfaceColor.z, g.subsurfaceColor.w };
                out["transmissionWeight"] = g.transmissionWeight;
                out["transmissionDepth"] = g.transmissionDepth;
                out["fuzzWeight"] = g.fuzzWeight;
                out["fuzzRoughness"] = g.fuzzRoughness;
                out["fuzzColor"] = { g.fuzzColor.x, g.fuzzColor.y, g.fuzzColor.z, g.fuzzColor.w };
                out["emissionLuminance"] = g.emissionLuminance;
                out["alphaCutoff"] = g.alphaCutoff;
                out["normalScale"] = g.normalScale;
                out["baseColorTexture"] = static_cast<uint64_t>(mat->baseColorTextureHandle);
                out["normalTexture"] = static_cast<uint64_t>(mat->normalTextureHandle);
                out["metallicTexture"] = static_cast<uint64_t>(mat->metallicTextureHandle);
                out["roughnessTexture"] = static_cast<uint64_t>(mat->roughnessTextureHandle);
                out["occlusionTexture"] = static_cast<uint64_t>(mat->occlusionTextureHandle);
                out["emissiveTexture"] = static_cast<uint64_t>(mat->emissiveTextureHandle);
            }
            break;
        }
        case AssetType::Material2D:
        {
            auto m = ed.asset->As<Material2D>();
            if (m)
            {
                out["name"] = m->name;
                out["material2DType"] = static_cast<int>(m->data.type);
                out["textureHandle"] = static_cast<uint64_t>(m->textureHandle);
                out["baseColor"] = { m->data.baseColor.x, m->data.baseColor.y, m->data.baseColor.z, m->data.baseColor.w };
                out["additiveColor"] = { m->data.additiveColor.x, m->data.additiveColor.y, m->data.additiveColor.z, m->data.additiveColor.w };
                out["tilingFactor"] = { m->data.tilingFactor.x, m->data.tilingFactor.y };
                out["flipX"] = m->data.flipX;
                out["flipY"] = m->data.flipY;
            }
            break;
        }
        case AssetType::Texture:
        {
            auto t = ed.asset->As<Texture>();
            if (t)
            {
                const TextureCreateInfo ci = ed.texCreateInfoInit ? ed.texCreateInfo : t->GetCreateInfo();
                auto formatName = [](nri::Format fmt) -> const char *
                {
                    switch (fmt)
                    {
                        case nri::Format::RGBA8_UNORM: return "RGBA8_UNORM";
                        case nri::Format::RGBA8_SRGB: return "RGBA8_SRGB";
                        case nri::Format::RGBA16_SFLOAT: return "RGBA16_SFLOAT";
                        case nri::Format::RGBA32_SFLOAT: return "RGBA32_SFLOAT";
                        case nri::Format::R8_UNORM: return "R8_UNORM";
                        case nri::Format::RG8_UNORM: return "RG8_UNORM";
                        default: return "Other";
                    }
                };
                out["width"] = t->GetWidth();
                out["height"] = t->GetHeight();
                out["channels"] = t->GetChannels();
                out["mipLevels"] = static_cast<int>(ci.mipLevels);
                out["arraySize"] = static_cast<int>(ci.arraySize);
                out["sampleCount"] = static_cast<int>(ci.sampleCount);
                out["sampleQuality"] = static_cast<int>(ci.sampleQuality);
                out["format"] = static_cast<int>(ci.format);
                out["formatName"] = formatName(t->GetFormat());
                out["importFormatName"] = formatName(ci.format);
                out["flip"] = ci.flip;
                out["linearFilter"] = ci.samplerLinearFiltering;
                out["keepCpuData"] = ci.keepCpuData;
                out["keepInitialState"] = ci.keepInitialState;
                out["addressU"] = static_cast<int>(ci.samplerAddressU);
                out["addressV"] = static_cast<int>(ci.samplerAddressV);
                out["addressW"] = static_cast<int>(ci.samplerAddressW);
                out["gpuBytes"] = t->GetEstimatedGPUBytes();
                out["sourcePath"] = t->GetFilepath().generic_string();
            }
            break;
        }
        case AssetType::StaticMesh:
        {
            auto sm = ed.asset->As<StaticMesh>();
            if (sm)
            {
                out["lodCount"] = sm->GetLODCount();
                out["totalVertices"] = sm->GetTotalVertexCount();
                out["totalTriangles"] = sm->GetTotalTriangleCount(0);
                out["lodSettings"] = {
                    { "autoGenerate", sm->GetLODSettings().autoGenerateLODs },
                    { "lodCount", sm->GetLODSettings().lodCount },
                    { "lodBias", sm->GetLODSettings().lodBias }
                };
                if (ed.previewRenderer)
                {
                    out["lastPreviewLod"] = ed.previewRenderer->GetLastPreviewLOD();
                    out["lastPreviewScreenSize"] = ed.previewRenderer->GetLastPreviewScreenSize();
                    out["lastPreviewTris"] = ed.previewRenderer->GetLastPreviewTriangleCount();
                    out["lastPreviewVerts"] = ed.previewRenderer->GetLastPreviewVertexCount();
                }
                json submeshes = json::array();
                json lodRows = json::array();
                const auto &insts = sm->GetMeshInstances();
                for (size_t i = 0; i < insts.size(); ++i)
                {
                    if (!insts[i]) continue;
                    submeshes.push_back({
                        { "index", i },
                        { "name", insts[i]->GetName() },
                        { "materialHandle", static_cast<uint64_t>(insts[i]->GetMaterialAssetHandle()) }
                    });
                    if (i == 0 && insts[i]->GetPrimitive())
                    {
                        const auto &prim = *insts[i]->GetPrimitive();
                        lodRows.push_back({
                            { "lod", 0 },
                            { "screenSize", 1.0f },
                            { "targetRatio", 1.0f },
                            { "triangles", static_cast<uint32_t>(prim.indices.size() / 3u) },
                            { "vertices", static_cast<uint32_t>(prim.vertices.size()) }
                        });
                        for (size_t l = 0; l < prim.lods.size(); ++l)
                        {
                            lodRows.push_back({
                                { "lod", l + 1 },
                                { "screenSize", prim.lods[l].screenSizeThreshold },
                                { "targetRatio", prim.lods[l].targetRatio },
                                { "triangles", prim.lods[l].GetTriangleCount() },
                                { "vertices", static_cast<uint32_t>(prim.vertices.size()) }
                            });
                        }
                    }
                }
                out["submeshes"] = submeshes;
                out["lods"] = lodRows;
            }
            break;
        }
        case AssetType::Terrain:
        {
            auto td = ed.asset->As<TerrainData>();
            if (td)
            {
                out["resolution"] = td->resolution;
                out["worldSize"] = td->worldSize;
                out["maxHeight"] = td->maxHeight;
                out["tileSize"] = td->tileSize;
                out["layerCount"] = td->layers.size();
                out["foliageCount"] = td->foliageTypes.size();
                float minH = 0.0f, maxH = 0.0f;
                if (!td->heightmap.empty())
                {
                    auto [mn, mx] = std::minmax_element(td->heightmap.begin(), td->heightmap.end());
                    minH = *mn;
                    maxH = *mx;
                }
                out["minSampleHeight"] = minH;
                out["maxSampleHeight"] = maxH;
            }
            break;
        }
        case AssetType::ScriptableObject:
        {
            auto so = ed.asset->As<ScriptableObject>();
            if (so)
            {
                out["className"] = so->GetClassName();
                json fields = json::array();
                for (const auto &[fname, fval] : so->GetFields())
                {
                    json fj = {
                        { "name", fname },
                        { "fieldType", ScriptFieldTypeToString(fval.field.Type) }
                    };
                    switch (fval.field.Type)
                    {
                    case ScriptFieldType::Bool: fj["value"] = fval.GetValue<bool>(); break;
                    case ScriptFieldType::Byte: fj["value"] = fval.GetValue<uint8_t>(); break;
                    case ScriptFieldType::SByte: fj["value"] = fval.GetValue<int8_t>(); break;
                    case ScriptFieldType::Short: fj["value"] = fval.GetValue<int16_t>(); break;
                    case ScriptFieldType::UShort: fj["value"] = fval.GetValue<uint16_t>(); break;
                    case ScriptFieldType::Int:
                    case ScriptFieldType::Enum: fj["value"] = fval.GetValue<int32_t>(); break;
                    case ScriptFieldType::UInt: fj["value"] = fval.GetValue<uint32_t>(); break;
                    case ScriptFieldType::Long: fj["value"] = fval.GetValue<int64_t>(); break;
                    case ScriptFieldType::ULong:
                    case ScriptFieldType::Entity:
                    case ScriptFieldType::Asset: fj["value"] = fval.GetValue<uint64_t>(); break;
                    case ScriptFieldType::Float: fj["value"] = fval.GetValue<float>(); break;
                    case ScriptFieldType::Double: fj["value"] = fval.GetValue<double>(); break;
                    case ScriptFieldType::String: fj["value"] = fval.GetValue<std::string>(); break;
                    case ScriptFieldType::Vector2:
                    {
                        auto v = fval.GetValue<glm::vec2>();
                        fj["value"] = { v.x, v.y };
                        break;
                    }
                    case ScriptFieldType::Vector3:
                    {
                        auto v = fval.GetValue<glm::vec3>();
                        fj["value"] = { v.x, v.y, v.z };
                        break;
                    }
                    case ScriptFieldType::Vector4:
                    case ScriptFieldType::Quat:
                    case ScriptFieldType::Color:
                    {
                        auto v = fval.GetValue<glm::vec4>();
                        fj["value"] = { v.x, v.y, v.z, v.w };
                        break;
                    }
                    default: fj["value"] = ""; break;
                    }
                    fields.push_back(fj);
                }
                out["fields"] = fields;
            }
            break;
        }
        case AssetType::CSharpScript:
        {
            auto script = ed.asset->As<CSharpScript>();
            const std::string source = script ? script->GetSource() : std::string{};
            const size_t lineCount = source.empty()
                ? 0
                : static_cast<size_t>(std::count(source.begin(), source.end(), '\n')) + 1;
            const std::string absPath = m_ActiveProject
                ? m_ActiveProject->GetProjectFilepath(ed.metadata.filepath).generic_string()
                : ed.metadata.filepath.generic_string();
            std::string slnxPath;
            if (m_ActiveProject && std::filesystem::exists(m_ActiveProject->GetSolutionFilepath()))
            {
                slnxPath = m_ActiveProject->GetSolutionFilepath().generic_string();
            }
            json exposedFields = json::array();
            std::string matchedClass;
            if (ScriptEngine *se = ScriptEngine::GetInstance())
            {
                const std::string stem = ed.metadata.filepath.stem().string();
                const auto &classes = se->GetEntityClasses();
                Ref<ScriptClass> matched;
                if (m_ActiveProject)
                {
                    const std::string qual = m_ActiveProject->GetInfo().name + "." + stem;
                    if (auto it = classes.find(qual); it != classes.end())
                    {
                        matched = it->second;
                        matchedClass = it->first;
                    }
                }
                if (!matched)
                {
                    const std::string suffix = "." + stem;
                    for (const auto &[fn, sc] : classes)
                    {
                        if (fn == stem || (fn.size() >= suffix.size() && fn.compare(fn.size() - suffix.size(), suffix.size(), suffix) == 0))
                        {
                            matched = sc;
                            matchedClass = fn;
                            break;
                        }
                    }
                }
                if (matched)
                {
                    const auto &defsMap = matched->GetFields();
                    const auto &defaultsMap = matched->GetDefaultFields();
                    for (const std::string &name : matched->GetOrderedFieldNames())
                    {
                        auto dit = defsMap.find(name);
                        if (dit == defsMap.end())
                            continue;
                        const auto &fd = dit->second;
                        if (!fd.IsPublic && !fd.HasSerializeFieldAttribute)
                            continue;
                        json defVal = nullptr;
                        if (defaultsMap.contains(name))
                        {
                            const auto &inst = defaultsMap.at(name);
                            switch (fd.Type)
                            {
                            case ScriptFieldType::Bool: defVal = inst.GetValue<bool>(); break;
                            case ScriptFieldType::Int:
                            case ScriptFieldType::Enum: defVal = inst.GetValue<int32_t>(); break;
                            case ScriptFieldType::Float: defVal = inst.GetValue<float>(); break;
                            case ScriptFieldType::Double: defVal = inst.GetValue<double>(); break;
                            case ScriptFieldType::String: defVal = inst.GetValue<std::string>(); break;
                            case ScriptFieldType::Vector2: { auto v = inst.GetValue<glm::vec2>(); defVal = { v.x, v.y }; break; }
                            case ScriptFieldType::Vector3: { auto v = inst.GetValue<glm::vec3>(); defVal = { v.x, v.y, v.z }; break; }
                            case ScriptFieldType::Vector4:
                            case ScriptFieldType::Color: { auto v = inst.GetValue<glm::vec4>(); defVal = { v.x, v.y, v.z, v.w }; break; }
                            default: break;
                            }
                        }
                        exposedFields.push_back({
                            { "name", name },
                            { "type", ScriptFieldTypeToString(fd.Type) },
                            { "defaultValue", defVal }
                        });
                    }
                }
            }
            out["source"] = source;
            out["lineCount"] = lineCount;
            out["absolutePath"] = absPath;
            out["solutionPath"] = slnxPath;
            out["className"] = matchedClass;
            out["exposedFields"] = exposedFields;
            break;
        }
        case AssetType::LuaScript:
        {
            auto script = ed.asset->As<lua::Script>();
            const std::string source = script ? script->GetSource() : std::string{};
            const size_t lineCount = source.empty()
                ? 0
                : static_cast<size_t>(std::count(source.begin(), source.end(), '\n')) + 1;
            const std::string absPath = m_ActiveProject
                ? m_ActiveProject->GetProjectFilepath(ed.metadata.filepath).generic_string()
                : ed.metadata.filepath.generic_string();
            json exposedFields = json::array();
            if (script)
            {
                auto luaValToJson = [](const LuaFieldValue &val) -> json
                {
                    return std::visit([](const auto &v) -> json
                    {
                        using T = std::decay_t<decltype(v)>;
                        if constexpr (std::is_same_v<T, std::monostate>) return nullptr;
                        else if constexpr (std::is_same_v<T, glm::vec2>) return json::array({ v.x, v.y });
                        else if constexpr (std::is_same_v<T, glm::vec3>) return json::array({ v.x, v.y, v.z });
                        else if constexpr (std::is_same_v<T, glm::vec4>) return json::array({ v.x, v.y, v.z, v.w });
                        else return v;
                    }, val);
                };
                for (const auto &fd : lua::Script::GetOrInspectFields(absPath))
                {
                    exposedFields.push_back({
                        { "name", fd.name },
                        { "type", ScriptFieldTypeToString(fd.type) },
                        { "defaultValue", luaValToJson(fd.defaultValue) },
                        { "tooltip", fd.tooltip }
                    });
                }
            }
            out["source"] = source;
            out["lineCount"] = lineCount;
            out["absolutePath"] = absPath;
            out["solutionPath"] = "";
            out["className"] = "";
            out["exposedFields"] = exposedFields;
            break;
        }
        case AssetType::SpriteSheet:
        {
            auto ss = ed.asset->As<SpriteSheet>();
            if (ss)
            {
                out["textureHandle"] = static_cast<uint64_t>(ss->GetTextureHandle());
                out["atlasSize"] = { ss->GetAtlasSize().x, ss->GetAtlasSize().y };
                if (am && ss->GetTextureHandle() != AssetHandle(0))
                {
                    if (auto tex = am->GetAsset<Texture>(ss->GetTextureHandle()))
                    {
                        out["textureWidth"] = tex->GetWidth();
                        out["textureHeight"] = tex->GetHeight();
                    }
                }
                json sprites = json::array();
                for (size_t i = 0; i < ss->GetSprites().size(); ++i)
                {
                    const auto &sp = ss->GetSprites()[i];
                    sprites.push_back({
                        { "index", i },
                        { "uv0", { sp.uv0.x, sp.uv0.y } },
                        { "uv1", { sp.uv1.x, sp.uv1.y } }
                    });
                }
                out["sprites"] = sprites;
            }
            break;
        }
        case AssetType::Animation2D:
        {
            auto a2d = ed.asset->As<Animation2D>();
            if (a2d)
            {
                out["name"] = a2d->name;
                out["textureHandle"] = static_cast<uint64_t>(a2d->textureHandle);
                out["fps"] = a2d->fps;
                out["loop"] = a2d->loop;
                out["currentFrame"] = a2d->currentFrame;
                json frames = json::array();
                for (size_t i = 0; i < a2d->frames.size(); ++i)
                {
                    frames.push_back({
                        { "index", i },
                        { "uv0", { a2d->frames[i].uv0.x, a2d->frames[i].uv0.y } },
                        { "uv1", { a2d->frames[i].uv1.x, a2d->frames[i].uv1.y } }
                    });
                }
                out["frames"] = frames;
            }
            break;
        }
        case AssetType::AnimatorController2D:
        {
            auto ac = ed.asset->As<AnimatorController2D>();
            if (ac)
            {
                out["defaultState"] = ac->defaultState;
                json states = json::array();
                for (const auto &st : ac->states)
                {
                    states.push_back({
                        { "name", st.name },
                        { "editorPos", { st.editorPos.x, st.editorPos.y } },
                        { "animHandle", static_cast<uint64_t>(st.GetAnimationAssetHandle()) }
                    });
                }
                json params = json::array();
                for (const auto &[pname, p] : ac->params)
                {
                    params.push_back({
                        { "name", pname },
                        { "type", anim_utils::ParamTypeToStr(p.type) },
                        { "floatVal", p.floatVal },
                        { "intVal", p.intVal },
                        { "boolVal", p.boolVal },
                        { "strVal", p.strVal }
                    });
                }
                json transitions = json::array();
                for (const auto &tr : ac->transitions)
                {
                    json conds = json::array();
                    for (const auto &c : tr.conditions)
                    {
                        conds.push_back({
                            { "paramName", c.paramName },
                            { "op", anim_utils::OpToStr(c.op) },
                            { "floatThreshold", c.floatThreshold },
                            { "intThreshold", c.intThreshold },
                            { "boolThreshold", c.boolThreshold },
                            { "strThreshold", c.strThreshold }
                        });
                    }
                    transitions.push_back({
                        { "fromState", tr.fromState },
                        { "toState", tr.toState },
                        { "hasExitTime", tr.hasExitTime },
                        { "exitTime", tr.exitTime },
                        { "duration", tr.transitionDuration },
                        { "allowSelfTransition", tr.allowSelfTransition },
                        { "conditions", conds }
                    });
                }
                out["states"] = states;
                out["params"] = params;
                out["transitions"] = transitions;
            }
            break;
        }
        case AssetType::SkeletalMesh:
        {
            auto skm = ed.asset->As<SkeletalMesh>();
            if (skm)
            {
                out["skeletonHandle"] = static_cast<uint64_t>(skm->GetSkeletonHandle());
                out["animatorHandle"] = static_cast<uint64_t>(skm->GetAnimatorHandle());
                out["lodCount"] = skm->GetLODCount();
                out["totalVertices"] = skm->GetTotalVertexCount();
                out["totalTriangles"] = skm->GetTotalTriangleCount(0);
                out["lodSettings"] = {
                    { "autoGenerate", skm->GetLODSettings().autoGenerateLODs },
                    { "lodCount", skm->GetLODSettings().lodCount },
                    { "lodBias", skm->GetLODSettings().lodBias }
                };
                if (ed.previewRenderer)
                {
                    out["lastPreviewLod"] = ed.previewRenderer->GetLastPreviewLOD();
                    out["lastPreviewScreenSize"] = ed.previewRenderer->GetLastPreviewScreenSize();
                    out["lastPreviewTris"] = ed.previewRenderer->GetLastPreviewTriangleCount();
                    out["lastPreviewVerts"] = ed.previewRenderer->GetLastPreviewVertexCount();
                }
                json submeshes = json::array();
                json lodRows = json::array();
                const auto &insts = skm->GetMeshInstances();
                const uint32_t totalVerts = skm->GetTotalVertexCount();
                const uint32_t totalLodCount = skm->GetLODCount();
                for (size_t i = 0; i < insts.size(); ++i)
                {
                    if (!insts[i]) continue;
                    submeshes.push_back({
                        { "index", i },
                        { "name", insts[i]->GetName() },
                        { "materialHandle", static_cast<uint64_t>(insts[i]->GetMaterialAssetHandle()) }
                    });
                }
                const auto *refPrim = (!insts.empty() && insts[0]) ? insts[0]->GetPrimitive().get() : nullptr;
                for (uint32_t l = 0; l < totalLodCount; ++l)
                {
                    float screenSize = 1.0f;
                    float targetRatio = 1.0f;
                    if (l > 0 && refPrim && (l - 1u) < refPrim->lods.size())
                    {
                        screenSize = refPrim->lods[l - 1u].screenSizeThreshold;
                        targetRatio = refPrim->lods[l - 1u].targetRatio;
                    }
                    lodRows.push_back({
                        { "lod", l },
                        { "screenSize", screenSize },
                        { "targetRatio", targetRatio },
                        { "triangles", skm->GetTotalTriangleCount(l) },
                        { "vertices", totalVerts }
                    });
                }
                out["submeshes"] = submeshes;
                out["lods"] = lodRows;
                if (am && skm->GetSkeletonHandle() != AssetHandle(0))
                {
                    if (auto sk = am->GetAsset<Skeleton>(skm->GetSkeletonHandle()))
                    {
                        json joints = json::array();
                        for (const auto &j : sk->joints)
                            joints.push_back({ { "id", j.id }, { "parentId", j.parentJointId }, { "name", j.name } });
                        out["joints"] = joints;
                    }
                }
            }
            break;
        }
        case AssetType::Skeleton:
        {
            auto sk = ed.asset->As<Skeleton>();
            if (sk)
            {
                json joints = json::array();
                for (const auto &j : sk->joints)
                {
                    joints.push_back({
                        { "id", j.id },
                        { "parentId", j.parentJointId },
                        { "name", j.name }
                    });
                }
                json sockets = json::array();
                for (const auto &s : sk->sockets)
                {
                    const auto euler = glm::degrees(glm::eulerAngles(s.local.rotation));
                    sockets.push_back({
                        { "name", s.name },
                        { "parentJointId", s.parentJointId },
                        { "position", { s.local.translation.x, s.local.translation.y, s.local.translation.z } },
                        { "rotation", { euler.x, euler.y, euler.z } },
                        { "scale", { s.local.scale.x, s.local.scale.y, s.local.scale.z } }
                    });
                }
                out["joints"] = joints;
                out["sockets"] = sockets;
            }
            break;
        }
        case AssetType::SkeletalAnimation:
        {
            auto anim = ed.asset->As<SkeletalAnimation>();
            if (anim)
            {
                const float tps = anim->GetTicksPerSecond();
                const float durSec = anim->GetDurationSeconds();
                out["name"] = anim->name;
                out["duration"] = durSec;
                out["durationTicks"] = anim->duration;
                out["ticksPerSeconds"] = tps;
                out["rootMotion"] = anim->rootMotion;
                out["inPlace"] = anim->inPlace;
                out["skeletonHandle"] = static_cast<uint64_t>(anim->GetSkeletonHandle());
                out["previewSkeletalMeshHandle"] = static_cast<uint64_t>(ed.previewSkeletalMeshHandle);
                json chIds = json::array();
                for (const auto &[jid, _] : anim->channels)
                {
                    chIds.push_back(jid);
                }
                out["animatedChannelIds"] = chIds;
                json events = json::array();
                for (size_t i = 0; i < anim->timelineEvents.size(); ++i)
                {
                    const auto &ev = anim->timelineEvents[i];
                    events.push_back({
                        { "index", i },
                        { "time", ev.normalizedTime },
                        { "name", ev.name },
                        { "action", static_cast<int>(ev.action) },
                        { "audioHandle", static_cast<uint64_t>(ev.GetAudioHandle()) },
                        { "socketOrBoneName", ev.socketOrBoneName },
                        { "volumeMultiplier", ev.volumeMultiplier },
                        { "pitchVariance", ev.pitchVariance },
                        { "surfaceLookup", ev.surfaceLookup }
                    });
                }
                out["events"] = events;
                json notifyStates = json::array();
                for (const auto &[nsName, ns] : anim->notifyStates)
                {
                    notifyStates.push_back({
                        { "name", nsName },
                        { "startTime", ns.startTime },
                        { "endTime", ns.endTime }
                    });
                }
                out["notifyStates"] = notifyStates;
                if (am && anim->GetSkeletonHandle() != AssetHandle(0))
                {
                    if (auto sk = am->GetAsset<Skeleton>(anim->GetSkeletonHandle()))
                    {
                        json joints = json::array();
                        for (const auto &j : sk->joints)
                        {
                            joints.push_back({
                                { "id", j.id },
                                { "parentId", j.parentJointId },
                                { "name", j.name },
                                { "animated", anim->channels.contains(j.id) }
                            });
                        }
                        out["joints"] = joints;
                    }
                }
            }
            break;
        }
        case AssetType::AnimationMontage:
        {
            auto mnt = ed.asset->As<AnimationMontage>();
            if (mnt)
            {
                float durSec = 1.0f;
                float tps = 30.0f;
                float durTicks = 30.0f;
                if (am && mnt->GetAnimationHandle() != AssetHandle(0))
                {
                    if (auto anim = am->GetAsset<SkeletalAnimation>(mnt->GetAnimationHandle()))
                    {
                        tps = anim->GetTicksPerSecond();
                        durSec = anim->GetDurationSeconds();
                        durTicks = anim->duration;
                    }
                }
                out["name"] = mnt->name;
                out["duration"] = durSec;
                out["durationTicks"] = durTicks;
                out["ticksPerSeconds"] = tps;
                out["animationHandle"] = static_cast<uint64_t>(mnt->GetAnimationHandle());
                out["skeletonHandle"] = static_cast<uint64_t>(mnt->GetSkeletonHandle());
                out["maskedJoints"] = mnt->GetMaskedJoints();
                json notifies = json::array();
                for (size_t i = 0; i < mnt->GetNotifyCallbacks().size(); ++i)
                {
                    const auto &cb = mnt->GetNotifyCallbacks()[i];
                    notifies.push_back({
                        { "index", i },
                        { "timestep", cb.timestep },
                        { "name", cb.callbackName },
                        { "actionType", static_cast<int>(cb.actionType) },
                        { "audioHandle", static_cast<uint64_t>(cb.audioHandle) },
                        { "socketOrBoneName", cb.socketOrBoneName },
                        { "volumeMultiplier", cb.volumeMultiplier },
                        { "pitchVariance", cb.pitchVariance },
                        { "surfaceLookup", cb.surfaceLookup }
                    });
                }
                out["notifies"] = notifies;
                json notifyStates = json::array();
                for (const auto &[nsName, ns] : mnt->GetAnimNotifies())
                {
                    notifyStates.push_back({
                        { "name", nsName },
                        { "startTime", ns.startTime },
                        { "endTime", ns.endTime }
                    });
                }
                out["notifyStates"] = notifyStates;
                if (am && mnt->GetSkeletonHandle() != AssetHandle(0))
                {
                    if (auto sk = am->GetAsset<Skeleton>(mnt->GetSkeletonHandle()))
                    {
                        json joints = json::array();
                        for (const auto &j : sk->joints)
                            joints.push_back({ { "id", j.id }, { "parentId", j.parentJointId }, { "name", j.name } });
                        out["joints"] = joints;
                    }
                }
            }
            break;
        }
        case AssetType::AnimatorController:
        {
            auto ac = ed.asset->As<AnimatorController>();
            if (ac)
            {
                out["defaultState"] = ac->defaultState;
                out["skeletonHandle"] = static_cast<uint64_t>(ac->GetSkeletonHandle());
                json states = json::array();
                for (const auto &[_, st] : ac->states)
                {
                    states.push_back({
                        { "name", st.name },
                        { "editorPos", { st.editorPos.x, st.editorPos.y } },
                        { "motionType", static_cast<int>(st.GetMotionType()) },
                        { "motionHandle", static_cast<uint64_t>(st.GetMotionHandle()) }
                    });
                }
                json params = json::array();
                for (const auto &[pname, p] : ac->params)
                {
                    params.push_back({
                        { "name", pname },
                        { "type", anim_utils::ParamTypeToStr(p.type) },
                        { "floatVal", p.floatVal },
                        { "intVal", p.intVal },
                        { "boolVal", p.boolVal },
                        { "strVal", p.strVal }
                    });
                }
                json transitions = json::array();
                for (const auto &tr : ac->transitions)
                {
                    json conds = json::array();
                    for (const auto &c : tr.conditions)
                    {
                        conds.push_back({
                            { "paramName", c.paramName },
                            { "op", anim_utils::OpToStr(c.op) },
                            { "floatThreshold", c.floatThreshold },
                            { "intThreshold", c.intThreshold },
                            { "boolThreshold", c.boolThreshold },
                            { "strThreshold", c.strThreshold }
                        });
                    }
                    transitions.push_back({
                        { "fromState", tr.fromState },
                        { "toState", tr.toState },
                        { "hasExitTime", tr.hasExitTime },
                        { "exitTime", tr.exitTime },
                        { "duration", tr.transitionDuration },
                        { "allowSelfTransition", tr.allowSelfTransition },
                        { "conditions", conds }
                    });
                }
                json layers = json::array();
                for (const auto &l : ac->layers)
                {
                    layers.push_back({
                        { "name", l.name },
                        { "clipHandle", static_cast<uint64_t>(l.clipHandle) },
                        { "weight", l.weight },
                        { "blendMode", static_cast<int>(l.blendMode) },
                        { "loop", l.loop },
                        { "enabled", l.enabled }
                    });
                }
                out["states"] = states;
                out["params"] = params;
                out["transitions"] = transitions;
                out["layers"] = layers;
                out["previewSkeletalMeshHandle"] = static_cast<uint64_t>(ed.previewSkeletalMeshHandle);
                out["previewCurrentState"] = ed.previewAnimRuntime.currentStateName;
                out["previewStateNormalized"] = ed.previewAnimRuntime.stateNormalized;
                out["previewIsTransitioning"] = ed.previewAnimRuntime.isTransitioning;
                out["previewTransitionTarget"] = ed.previewAnimRuntime.transitionTargetState;
                out["previewTransitionProgress"] = (ed.previewAnimRuntime.isTransitioning && ed.previewAnimRuntime.transitionDuration > 1e-4f)
                    ? std::clamp(ed.previewAnimRuntime.transitionElapsed / ed.previewAnimRuntime.transitionDuration, 0.0f, 1.0f)
                    : 0.0f;
                out["previewOverrideState"] = ed.previewOverrideState;
                out["previewOverrideTransitionIdx"] = ed.previewOverrideTransitionIdx;
                json previewParams = json::object();
                for (const auto &[pname, p] : ac->params)
                {
                    const auto ovIt = ed.previewParamOverrides.find(pname);
                    const AnimParam &eff = (ovIt != ed.previewParamOverrides.end()) ? ovIt->second : p;
                    previewParams[pname] = {
                        { "type", anim_utils::ParamTypeToStr(p.type) },
                        { "floatVal", eff.floatVal },
                        { "intVal", eff.intVal },
                        { "boolVal", eff.boolVal },
                        { "strVal", eff.strVal }
                    };
                }
                out["previewParams"] = previewParams;
            }
            break;
        }
        case AssetType::InputAction:
        {
            auto ia = ed.asset->As<InputAction>();
            if (ia)
            {
                out["name"] = ia->name;
                out["valueType"] = static_cast<int>(ia->valueType);
                out["consumeInput"] = ia->consumeInput;
            }
            break;
        }
        case AssetType::InputMappingContext:
        {
            auto imc = ed.asset->As<InputMappingContext>();
            if (imc)
            {
                out["name"] = imc->name;
                json bindings = json::array();
                for (const auto &b : imc->bindings)
                {
                    bindings.push_back({
                        { "actionHandle", static_cast<uint64_t>(b.actionHandle) },
                        { "actionName", b.actionName },
                        { "sourceType", static_cast<int>(b.sourceType) },
                        { "sourceCode", b.sourceCode }
                    });
                }
                out["bindings"] = bindings;
            }
            break;
        }
        case AssetType::VfxEffect:
        {
            auto vfx = ed.asset->As<VfxEffect>();
            if (vfx)
            {
                std::string ext = ed.metadata.filepath.extension().string();
                std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                out["effectPath"] = vfx->GetEffectPath().generic_string();
                out["magnification"] = vfx->GetMagnification();
                out["defaultSpeed"] = vfx->GetDefaultSpeed();
                const auto &tint = vfx->GetDefaultTint();
                out["defaultTint"] = { tint.r, tint.g, tint.b, tint.a };
                out["rawBytes"] = static_cast<uint64_t>(vfx->GetRawBytes().size());
                out["isWrapper"] = (ext == ".ixvfx");
            }
            break;
        }
        case AssetType::BlendSpace:
        {
            auto bs = ed.asset->As<BlendSpace>();
            if (bs)
            {
                out["skeletonHandle"] = static_cast<uint64_t>(bs->GetSkeletonAssetHandle());
                out["axisXName"] = bs->axisXName;
                out["axisYName"] = bs->axisYName;
                out["axisMin"] = { bs->axisMin.x, bs->axisMin.y };
                out["axisMax"] = { bs->axisMax.x, bs->axisMax.y };
                out["gridDivisions"] = { bs->gridDivisions.x, bs->gridDivisions.y };
                out["snapToGrid"] = bs->snapToGrid;
                out["smoothingTime"] = { bs->smoothingTime.x, bs->smoothingTime.y };
                out["smoothingType"] = static_cast<int>(bs->smoothingType);
                out["dampingRatio"] = bs->dampingRatio;
                json samples = json::array();
                for (size_t i = 0; i < bs->samples.size(); ++i)
                {
                    samples.push_back({
                        { "index", i },
                        { "position", { bs->samples[i].position.x, bs->samples[i].position.y } },
                        { "animHandle", static_cast<uint64_t>(bs->samples[i].GetAnimationAssetHandle()) }
                    });
                }
                out["samples"] = samples;
            }
            break;
        }
        case AssetType::Widget:
        {
            auto wc = ed.asset->As<WidgetCanvas>();
            if (wc)
            {
                out["name"] = wc->GetName();
                out["enabled"] = wc->IsEnabled();
                out["blocksWidgetsBelow"] = wc->BlocksWidgetsBelow();
                out["rmlPath"] = wc->GetRmlDocumentPath();
                out["rmlSource"] = wc->GetRmlSource();
                out["rcss"] = wc->GetRmlStyleSheet();
                out["scaleMode"] = static_cast<int>(wc->GetScaleMode());
                out["refResolution"] = { wc->GetReferenceResolution().x, wc->GetReferenceResolution().y };
                out["matchWidthOrHeight"] = wc->GetMatchWidthOrHeight();
                out["minUiScale"] = wc->GetMinUiScale();
                out["maxUiScale"] = wc->GetMaxUiScale();
                out["viewportSize"] = { wc->GetViewportSize().x, wc->GetViewportSize().y };
                json children = json::array();
                for (const auto &cw : wc->GetChildWidgets())
                {
                    children.push_back({
                        { "handle", static_cast<uint64_t>(cw.handle) },
                        { "enabled", cw.enabled },
                        { "blockWidgetsBelow", cw.blockWidgetsBelow }
                    });
                }
                out["childWidgets"] = children;
                json dom = json::array();
                if (ed.previewRenderer && ed.previewRenderer->GetWidgetRenderer())
                {
                    for (Rml::ElementDocument *doc : ed.previewRenderer->GetWidgetRenderer()->GetRmlDocuments())
                    {
                        dom.push_back(CollectRmlDomJson(doc));
                    }
                }
                out["domTree"] = dom;
            }
            break;
        }
        default:
            break;
        }
        return out.dump();
    }

    bool EditorHostLayer::ApplyHostedAssetJson(HostedAssetEditor &ed, const std::string &jsonStr, bool pushUndo)
    {
        using json = nlohmann::json;
        if (!ed.asset)
            return false;

        try
        {
            const std::string beforeSnapshot = pushUndo ? SerializeHostedAssetJson(ed) : std::string();
            const json j = json::parse(jsonStr);

            if (j.contains("previewMeshType"))
            {
                ed.previewMeshType = j["previewMeshType"].get<int>();
                ConfigureHostedPreviewRenderer(ed, AssetManager::GetInstance());
            }
            if (j.contains("wireframe"))
            {
                ed.wireframe = j["wireframe"].get<bool>();
                if (ed.previewRenderer) ed.previewRenderer->SetPreviewWireframe(ed.wireframe);
            }
            if (j.contains("forcedLod"))
            {
                ed.forcedLod = j["forcedLod"].get<int>();
                if (ed.previewRenderer) ed.previewRenderer->SetPreviewForcedLOD(ed.forcedLod);
            }
            if (j.contains("animTime")) ed.animTime = j["animTime"].get<float>();
            if (j.contains("animPlaying")) ed.animPlaying = j["animPlaying"].get<bool>();
            if (j.contains("animSpeed")) ed.animSpeed = j["animSpeed"].get<float>();
            if (j.contains("animLoop")) ed.animLoop = j["animLoop"].get<bool>();
            if (j.contains("previewInScene")) ed.previewInScene = j["previewInScene"].get<bool>();
            if (j.contains("widgetInteractive"))
            {
                ed.widgetInteractive = j["widgetInteractive"].get<bool>();
                if (ed.previewRenderer) ed.previewRenderer->SetPreviewInteractionEnabled(ed.widgetInteractive);
            }

            bool mutatedAsset = false;
            auto readV2 = [&](const char *k, glm::vec2 &v) {
                if (j.contains(k) && j[k].is_array() && j[k].size() >= 2)
                {
                    v = { j[k][0].get<float>(), j[k][1].get<float>() };
                    mutatedAsset = true;
                }
            };
            auto readV4 = [&](const char *k, glm::vec4 &v) {
                if (j.contains(k) && j[k].is_array() && j[k].size() >= 4)
                {
                    v = { j[k][0].get<float>(), j[k][1].get<float>(), j[k][2].get<float>(), j[k][3].get<float>() };
                    mutatedAsset = true;
                }
            };

            switch (ed.type)
            {
            case AssetType::Material:
            {
                if (auto mat = ed.asset->As<Material>())
                {
                    auto &g = mat->gpuData;
                    if (j.contains("materialName")) { mat->name = j["materialName"].get<std::string>(); mutatedAsset = true; }
                    if (j.contains("materialType")) { mat->SetType(static_cast<MaterialType>(j["materialType"].get<int>())); mutatedAsset = true; }
                    if (j.contains("cullMode")) { mat->SetCullMode(static_cast<nri::CullMode>(j["cullMode"].get<int>())); mutatedAsset = true; }
                    readV4("baseColor", g.baseColorFactor);
                    readV4("emissiveColor", g.emissiveFactor);
                    readV4("coatColor", g.coatColor);
                    readV4("subsurfaceColor", g.subsurfaceColor);
                    readV4("fuzzColor", g.fuzzColor);
                    readV2("tiling", g.tilingFactor);
                    if (j.contains("metallic")) { g.metallicFactor = j["metallic"].get<float>(); mutatedAsset = true; }
                    if (j.contains("roughness")) { g.roughnessFactor = j["roughness"].get<float>(); mutatedAsset = true; }
                    if (j.contains("occlusionStrength")) { g.occlusionStrength = j["occlusionStrength"].get<float>(); mutatedAsset = true; }
                    if (j.contains("metallicChannel")) { g.metallicChannel = j["metallicChannel"].get<int>(); mutatedAsset = true; }
                    if (j.contains("roughnessChannel")) { g.roughnessChannel = j["roughnessChannel"].get<int>(); mutatedAsset = true; }
                    if (j.contains("baseWeight")) { g.baseWeight = j["baseWeight"].get<float>(); mutatedAsset = true; }
                    if (j.contains("specularWeight")) { g.specularWeight = j["specularWeight"].get<float>(); mutatedAsset = true; }
                    if (j.contains("specularIOR")) { g.specularIOR = j["specularIOR"].get<float>(); mutatedAsset = true; }
                    if (j.contains("specularAnisotropy")) { g.specularAnisotropy = j["specularAnisotropy"].get<float>(); mutatedAsset = true; }
                    if (j.contains("coatWeight")) { g.coatWeight = j["coatWeight"].get<float>(); mutatedAsset = true; }
                    if (j.contains("coatRoughness")) { g.coatRoughness = j["coatRoughness"].get<float>(); mutatedAsset = true; }
                    if (j.contains("coatIOR")) { g.coatIOR = j["coatIOR"].get<float>(); mutatedAsset = true; }
                    if (j.contains("subsurfaceWeight")) { g.subsurfaceWeight = j["subsurfaceWeight"].get<float>(); mutatedAsset = true; }
                    if (j.contains("subsurfaceScale")) { g.subsurfaceScale = j["subsurfaceScale"].get<float>(); mutatedAsset = true; }
                    if (j.contains("transmissionWeight")) { g.transmissionWeight = j["transmissionWeight"].get<float>(); mutatedAsset = true; }
                    if (j.contains("transmissionDepth")) { g.transmissionDepth = j["transmissionDepth"].get<float>(); mutatedAsset = true; }
                    if (j.contains("fuzzWeight")) { g.fuzzWeight = j["fuzzWeight"].get<float>(); mutatedAsset = true; }
                    if (j.contains("fuzzRoughness")) { g.fuzzRoughness = j["fuzzRoughness"].get<float>(); mutatedAsset = true; }
                    if (j.contains("emissionLuminance")) { g.emissionLuminance = j["emissionLuminance"].get<float>(); mutatedAsset = true; }
                    if (j.contains("alphaCutoff")) { g.alphaCutoff = j["alphaCutoff"].get<float>(); mutatedAsset = true; }
                    if (j.contains("normalScale")) { g.normalScale = j["normalScale"].get<float>(); mutatedAsset = true; }
                    if (j.contains("baseColorTexture")) { mat->baseColorTextureHandle = AssetHandle(j["baseColorTexture"].get<uint64_t>()); mutatedAsset = true; }
                    if (j.contains("normalTexture")) { mat->normalTextureHandle = AssetHandle(j["normalTexture"].get<uint64_t>()); mutatedAsset = true; }
                    if (j.contains("metallicTexture")) { mat->metallicTextureHandle = AssetHandle(j["metallicTexture"].get<uint64_t>()); mutatedAsset = true; }
                    if (j.contains("roughnessTexture")) { mat->roughnessTextureHandle = AssetHandle(j["roughnessTexture"].get<uint64_t>()); mutatedAsset = true; }
                    if (j.contains("occlusionTexture")) { mat->occlusionTextureHandle = AssetHandle(j["occlusionTexture"].get<uint64_t>()); mutatedAsset = true; }
                    if (j.contains("emissiveTexture")) { mat->emissiveTextureHandle = AssetHandle(j["emissiveTexture"].get<uint64_t>()); mutatedAsset = true; }
                    if (mutatedAsset) mat->InvalidateBindingSet();
                }
                break;
            }
            case AssetType::Material2D:
            {
                if (auto m = ed.asset->As<Material2D>())
                {
                    if (j.contains("name")) { m->name = j["name"].get<std::string>(); mutatedAsset = true; }
                    if (j.contains("material2DType")) { m->data.type = static_cast<Material2DType>(j["material2DType"].get<int>()); mutatedAsset = true; }
                    if (j.contains("textureHandle")) { m->textureHandle = AssetHandle(j["textureHandle"].get<uint64_t>()); mutatedAsset = true; }
                    readV4("baseColor", m->data.baseColor);
                    readV4("additiveColor", m->data.additiveColor);
                    readV2("tilingFactor", m->data.tilingFactor);
                    if (j.contains("flipX")) { m->data.flipX = j["flipX"].get<bool>(); mutatedAsset = true; }
                    if (j.contains("flipY")) { m->data.flipY = j["flipY"].get<bool>(); mutatedAsset = true; }
                }
                break;
            }
            case AssetType::Texture:
            {
                if (j.contains("mipLevels")) { ed.texCreateInfo.mipLevels = static_cast<uint32_t>(std::clamp(j["mipLevels"].get<int>(), 1, 16)); mutatedAsset = true; }
                if (j.contains("arraySize")) { ed.texCreateInfo.arraySize = static_cast<uint32_t>(std::clamp(j["arraySize"].get<int>(), 1, 64)); mutatedAsset = true; }
                if (j.contains("sampleCount")) { ed.texCreateInfo.sampleCount = static_cast<uint32_t>(std::clamp(j["sampleCount"].get<int>(), 1, 16)); mutatedAsset = true; }
                if (j.contains("sampleQuality")) { ed.texCreateInfo.sampleQuality = static_cast<uint32_t>(std::clamp(j["sampleQuality"].get<int>(), 0, 16)); mutatedAsset = true; }
                if (j.contains("format")) { ed.texCreateInfo.format = static_cast<nri::Format>(j["format"].get<int>()); mutatedAsset = true; }
                if (j.contains("importFormatName") && j["importFormatName"].is_string())
                {
                    const std::string fmtStr = j["importFormatName"].get<std::string>();
                    if (fmtStr == "RGBA8_UNORM") ed.texCreateInfo.format = nri::Format::RGBA8_UNORM;
                    else if (fmtStr == "RGBA8_SRGB") ed.texCreateInfo.format = nri::Format::RGBA8_SRGB;
                    else if (fmtStr == "RGBA16_SFLOAT") ed.texCreateInfo.format = nri::Format::RGBA16_SFLOAT;
                    else if (fmtStr == "RGBA32_SFLOAT") ed.texCreateInfo.format = nri::Format::RGBA32_SFLOAT;
                    else if (fmtStr == "R8_UNORM") ed.texCreateInfo.format = nri::Format::R8_UNORM;
                    else if (fmtStr == "RG8_UNORM") ed.texCreateInfo.format = nri::Format::RG8_UNORM;
                    mutatedAsset = true;
                }
                if (j.contains("flip")) { ed.texCreateInfo.flip = j["flip"].get<bool>(); mutatedAsset = true; }
                if (j.contains("linearFilter")) { ed.texCreateInfo.samplerLinearFiltering = j["linearFilter"].get<bool>(); mutatedAsset = true; }
                if (j.contains("keepCpuData")) { ed.texCreateInfo.keepCpuData = j["keepCpuData"].get<bool>(); mutatedAsset = true; }
                if (j.contains("keepInitialState")) { ed.texCreateInfo.keepInitialState = j["keepInitialState"].get<bool>(); mutatedAsset = true; }
                if (j.contains("addressU")) { ed.texCreateInfo.samplerAddressU = static_cast<nri::AddressMode>(j["addressU"].get<int>()); mutatedAsset = true; }
                if (j.contains("addressV")) { ed.texCreateInfo.samplerAddressV = static_cast<nri::AddressMode>(j["addressV"].get<int>()); mutatedAsset = true; }
                if (j.contains("addressW")) { ed.texCreateInfo.samplerAddressW = static_cast<nri::AddressMode>(j["addressW"].get<int>()); mutatedAsset = true; }
                ed.texCreateInfoInit = true;
                break;
            }
            case AssetType::StaticMesh:
            {
                if (auto sm = ed.asset->As<StaticMesh>())
                {
                    if (j.contains("lodSettings"))
                    {
                        const auto &ls = j["lodSettings"];
                        if (ls.contains("autoGenerate")) sm->GetLODSettings().autoGenerateLODs = ls["autoGenerate"].get<bool>();
                        if (ls.contains("lodCount")) sm->GetLODSettings().lodCount = ls["lodCount"].get<uint32_t>();
                        if (ls.contains("lodBias")) sm->GetLODSettings().lodBias = ls["lodBias"].get<float>();
                        mutatedAsset = true;
                    }
                    if (j.contains("submeshMaterials") && j["submeshMaterials"].is_array())
                    {
                        const auto &insts = sm->GetMeshInstances();
                        for (const auto &entry : j["submeshMaterials"])
                        {
                            const size_t idx = entry.value("index", size_t(9999));
                            if (idx < insts.size() && insts[idx])
                            {
                                insts[idx]->SetMaterial(AssetHandle(entry.value("materialHandle", uint64_t(0))));
                                mutatedAsset = true;
                            }
                        }
                    }
                }
                break;
            }
            case AssetType::Terrain:
            {
                if (auto td = ed.asset->As<TerrainData>())
                {
                    if (j.contains("resolution")) { td->resolution = std::clamp(j["resolution"].get<uint32_t>(), 16u, 513u); mutatedAsset = true; }
                    if (j.contains("worldSize")) { td->worldSize = j["worldSize"].get<float>(); mutatedAsset = true; }
                    if (j.contains("maxHeight")) { td->maxHeight = j["maxHeight"].get<float>(); mutatedAsset = true; }
                }
                break;
            }
            case AssetType::ScriptableObject:
            {
                if (auto so = ed.asset->As<ScriptableObject>())
                {
                    if (j.contains("fields") && j["fields"].is_array())
                    {
                        auto &fields = so->GetFields();
                        for (const auto &fj : j["fields"])
                        {
                            const std::string fname = fj.value("name", "");
                            auto it = fields.find(fname);
                            if (it == fields.end() || !fj.contains("value")) continue;
                            auto &fval = it->second;
                            const auto &v = fj["value"];
                            switch (fval.field.Type)
                            {
                            case ScriptFieldType::Bool: fval.SetValue<bool>(v.get<bool>()); break;
                            case ScriptFieldType::Int:
                            case ScriptFieldType::Enum: fval.SetValue<int32_t>(v.get<int32_t>()); break;
                            case ScriptFieldType::UInt: fval.SetValue<uint32_t>(v.get<uint32_t>()); break;
                            case ScriptFieldType::Long: fval.SetValue<int64_t>(v.get<int64_t>()); break;
                            case ScriptFieldType::ULong:
                            case ScriptFieldType::Entity:
                            case ScriptFieldType::Asset: fval.SetValue<uint64_t>(v.get<uint64_t>()); break;
                            case ScriptFieldType::Float: fval.SetValue<float>(v.get<float>()); break;
                            case ScriptFieldType::Double: fval.SetValue<double>(v.get<double>()); break;
                            case ScriptFieldType::String: fval.SetValue<std::string>(v.get<std::string>()); break;
                            case ScriptFieldType::Vector2:
                                if (v.is_array() && v.size() >= 2) fval.SetValue<glm::vec2>({ v[0].get<float>(), v[1].get<float>() });
                                break;
                            case ScriptFieldType::Vector3:
                                if (v.is_array() && v.size() >= 3) fval.SetValue<glm::vec3>({ v[0].get<float>(), v[1].get<float>(), v[2].get<float>() });
                                break;
                            case ScriptFieldType::Vector4:
                            case ScriptFieldType::Quat:
                            case ScriptFieldType::Color:
                                if (v.is_array() && v.size() >= 4) fval.SetValue<glm::vec4>({ v[0].get<float>(), v[1].get<float>(), v[2].get<float>(), v[3].get<float>() });
                                break;
                            default: break;
                            }
                            mutatedAsset = true;
                        }
                    }
                }
                break;
            }
            case AssetType::SpriteSheet:
            {
                if (auto ss = ed.asset->As<SpriteSheet>())
                {
                    if (j.contains("textureHandle")) { ss->SetTextureHandle(AssetHandle(j["textureHandle"].get<uint64_t>())); mutatedAsset = true; }
                    if (j.contains("atlasSize") && j["atlasSize"].is_array() && j["atlasSize"].size() >= 2)
                    {
                        ss->SetAtlasSize({ j["atlasSize"][0].get<float>(), j["atlasSize"][1].get<float>() });
                        mutatedAsset = true;
                    }
                    if (j.contains("sprites") && j["sprites"].is_array())
                    {
                        ss->GetSprites().clear();
                        for (const auto &sp : j["sprites"])
                        {
                            SpriteSheet::Data d;
                            if (sp.contains("uv0") && sp["uv0"].size() >= 2) d.uv0 = { sp["uv0"][0].get<float>(), sp["uv0"][1].get<float>() };
                            if (sp.contains("uv1") && sp["uv1"].size() >= 2) d.uv1 = { sp["uv1"][0].get<float>(), sp["uv1"][1].get<float>() };
                            ss->GetSprites().push_back(d);
                        }
                        mutatedAsset = true;
                    }
                }
                break;
            }
            case AssetType::Animation2D:
            {
                if (auto a2d = ed.asset->As<Animation2D>())
                {
                    if (j.contains("name")) { a2d->name = j["name"].get<std::string>(); mutatedAsset = true; }
                    if (j.contains("textureHandle")) { a2d->textureHandle = AssetHandle(j["textureHandle"].get<uint64_t>()); mutatedAsset = true; }
                    if (j.contains("fps")) { a2d->fps = std::max(0.1f, j["fps"].get<float>()); mutatedAsset = true; }
                    if (j.contains("loop")) { a2d->loop = j["loop"].get<bool>(); mutatedAsset = true; }
                    if (j.contains("currentFrame")) { a2d->currentFrame = std::max(0, j["currentFrame"].get<int>()); }
                    if (j.contains("frames") && j["frames"].is_array())
                    {
                        a2d->frames.clear();
                        for (const auto &fr : j["frames"])
                        {
                            Animation2D::Frame f;
                            if (fr.contains("uv0") && fr["uv0"].size() >= 2) f.uv0 = { fr["uv0"][0].get<float>(), fr["uv0"][1].get<float>() };
                            if (fr.contains("uv1") && fr["uv1"].size() >= 2) f.uv1 = { fr["uv1"][0].get<float>(), fr["uv1"][1].get<float>() };
                            a2d->frames.push_back(f);
                        }
                        mutatedAsset = true;
                    }
                }
                break;
            }
            case AssetType::AnimatorController2D:
            {
                if (auto ac = ed.asset->As<AnimatorController2D>())
                {
                    if (j.contains("defaultState")) { ac->defaultState = j["defaultState"].get<std::string>(); mutatedAsset = true; }
                    if (j.contains("states") && j["states"].is_array())
                    {
                        ac->states.clear();
                        for (const auto &sj : j["states"])
                        {
                            AnimState2D st;
                            st.name = sj.value("name", "State");
                            if (sj.contains("editorPos") && sj["editorPos"].size() >= 2)
                                st.editorPos = { sj["editorPos"][0].get<float>(), sj["editorPos"][1].get<float>() };
                            st.SetAnimationHandle(AssetHandle(sj.value("animHandle", uint64_t(0))));
                            ac->states.push_back(std::move(st));
                        }
                        mutatedAsset = true;
                    }
                    if (j.contains("params") && j["params"].is_array())
                    {
                        ac->params.clear();
                        for (const auto &pj : j["params"])
                        {
                            AnimParam p;
                            p.name = pj.value("name", "Param");
                            p.type = anim_utils::StrToParamType(pj.value("type", "Float"));
                            p.floatVal = pj.value("floatVal", 0.0f);
                            p.intVal = pj.value("intVal", 0);
                            p.boolVal = pj.value("boolVal", false);
                            p.strVal = pj.value("strVal", "");
                            ac->params[p.name] = p;
                        }
                        mutatedAsset = true;
                    }
                    if (j.contains("transitions") && j["transitions"].is_array())
                    {
                        ac->transitions.clear();
                        for (const auto &tj : j["transitions"])
                        {
                            AnimTransition tr;
                            tr.fromState = tj.value("fromState", "");
                            tr.toState = tj.value("toState", "");
                            tr.hasExitTime = tj.value("hasExitTime", false);
                            tr.exitTime = tj.value("exitTime", 1.0f);
                            tr.transitionDuration = tj.value("duration", 0.2f);
                            tr.allowSelfTransition = tj.value("allowSelfTransition", false);
                            if (tj.contains("conditions") && tj["conditions"].is_array())
                            {
                                for (const auto &cj : tj["conditions"])
                                {
                                    AnimCondition c;
                                    c.paramName = cj.value("paramName", "");
                                    c.op = anim_utils::StrToOp(cj.value("op", "Equals"));
                                    c.floatThreshold = cj.value("floatThreshold", 0.0f);
                                    c.intThreshold = cj.value("intThreshold", 0);
                                    c.boolThreshold = cj.value("boolThreshold", false);
                                    c.strThreshold = cj.value("strThreshold", "");
                                    tr.conditions.push_back(c);
                                }
                            }
                            ac->transitions.push_back(std::move(tr));
                        }
                        mutatedAsset = true;
                    }
                }
                break;
            }
            case AssetType::SkeletalMesh:
            {
                if (auto skm = ed.asset->As<SkeletalMesh>())
                {
                    if (j.contains("skeletonHandle")) { skm->SetSkeleton(AssetHandle(j["skeletonHandle"].get<uint64_t>())); mutatedAsset = true; }
                    if (j.contains("animatorHandle"))
                    {
                        const AssetHandle prevAnim = skm->GetAnimatorHandle();
                        const AssetHandle nextAnim = AssetHandle(j["animatorHandle"].get<uint64_t>());
                        skm->SetAnimator(nextAnim);
                        if (prevAnim == AssetHandle(0) && nextAnim != AssetHandle(0))
                            ed.animPlaying = true;
                        mutatedAsset = true;
                    }
                    if (j.contains("lodSettings"))
                    {
                        const auto &ls = j["lodSettings"];
                        if (ls.contains("autoGenerate")) skm->GetLODSettings().autoGenerateLODs = ls["autoGenerate"].get<bool>();
                        if (ls.contains("lodCount")) skm->GetLODSettings().lodCount = ls["lodCount"].get<uint32_t>();
                        if (ls.contains("lodBias")) skm->GetLODSettings().lodBias = ls["lodBias"].get<float>();
                        mutatedAsset = true;
                    }
                    if (j.contains("submeshMaterials") && j["submeshMaterials"].is_array())
                    {
                        const auto &insts = skm->GetMeshInstances();
                        for (const auto &entry : j["submeshMaterials"])
                        {
                            const size_t idx = entry.value("index", size_t(9999));
                            if (idx < insts.size() && insts[idx])
                            {
                                insts[idx]->SetMaterial(AssetHandle(entry.value("materialHandle", uint64_t(0))));
                                mutatedAsset = true;
                            }
                        }
                    }
                }
                break;
            }
            case AssetType::Skeleton:
            {
                if (auto sk = ed.asset->As<Skeleton>())
                {
                    if (j.contains("sockets") && j["sockets"].is_array())
                    {
                        sk->sockets.clear();
                        for (const auto &sj : j["sockets"])
                        {
                            JointSocket s;
                            s.name = sj.value("name", "Socket");
                            s.parentJointId = sj.value("parentJointId", 0);
                            if (sj.contains("position") && sj["position"].size() >= 3)
                                s.local.translation = { sj["position"][0].get<float>(), sj["position"][1].get<float>(), sj["position"][2].get<float>() };
                            if (sj.contains("rotation") && sj["rotation"].size() >= 3)
                                s.local.rotation = glm::quat(glm::radians(glm::vec3(sj["rotation"][0].get<float>(), sj["rotation"][1].get<float>(), sj["rotation"][2].get<float>())));
                            if (sj.contains("scale") && sj["scale"].size() >= 3)
                                s.local.scale = { sj["scale"][0].get<float>(), sj["scale"][1].get<float>(), sj["scale"][2].get<float>() };
                            sk->sockets.push_back(std::move(s));
                        }
                        sk->RebuildSocketMap();
                        mutatedAsset = true;
                    }
                }
                break;
            }
            case AssetType::SkeletalAnimation:
            {
                if (j.contains("previewSkeletalMeshHandle"))
                {
                    const AssetHandle newMeshH = AssetHandle(j["previewSkeletalMeshHandle"].get<uint64_t>());
                    if (newMeshH != ed.previewSkeletalMeshHandle)
                    {
                        ed.previewSkeletalMeshHandle = newMeshH;
                        ConfigureHostedPreviewRenderer(ed, AssetManager::GetInstance());
                        FocusHostedPreviewCamera(ed);
                    }
                }
                if (auto anim = ed.asset->As<SkeletalAnimation>())
                {
                    if (j.contains("name")) { anim->name = j["name"].get<std::string>(); mutatedAsset = true; }
                    if (j.contains("rootMotion")) { anim->rootMotion = j["rootMotion"].get<bool>(); mutatedAsset = true; }
                    if (j.contains("inPlace")) { anim->inPlace = j["inPlace"].get<bool>(); mutatedAsset = true; }
                    if (j.contains("ticksPerSeconds")) { anim->ticksPerSeconds = std::max(1.0f, j["ticksPerSeconds"].get<float>()); mutatedAsset = true; }
                    if (j.contains("events") && j["events"].is_array())
                    {
                        anim->timelineEvents.clear();
                        for (const auto &ej : j["events"])
                        {
                            AnimationTimelineEvent ev;
                            ev.normalizedTime = std::clamp(ej.value("time", 0.0f), 0.0f, 1.0f);
                            ev.name = ej.value("name", "Event");
                            ev.action = static_cast<AnimationTimelineEvent::Action>(ej.value("action", 1));
                            ev.SetAudioHandle(AssetHandle(ej.value("audioHandle", uint64_t(0))));
                            ev.socketOrBoneName = ej.value("socketOrBoneName", "");
                            ev.volumeMultiplier = ej.value("volumeMultiplier", 1.0f);
                            ev.pitchVariance = ej.value("pitchVariance", 0.0f);
                            ev.surfaceLookup = ej.value("surfaceLookup", false);
                            anim->timelineEvents.push_back(std::move(ev));
                        }
                        mutatedAsset = true;
                    }
                    if (j.contains("notifyStates") && j["notifyStates"].is_array())
                    {
                        anim->notifyStates.clear();
                        for (const auto &nsj : j["notifyStates"])
                        {
                            const std::string nsName = nsj.value("name", "");
                            if (!nsName.empty())
                                anim->notifyStates[nsName] = AnimNotif(
                                    std::clamp(nsj.value("startTime", 0.0f), 0.0f, 1.0f),
                                    std::clamp(nsj.value("endTime", 0.25f), 0.0f, 1.0f));
                        }
                        mutatedAsset = true;
                    }
                }
                break;
            }
            case AssetType::AnimationMontage:
            {
                if (auto mnt = ed.asset->As<AnimationMontage>())
                {
                    if (j.contains("name")) { mnt->name = j["name"].get<std::string>(); mutatedAsset = true; }
                    if (j.contains("animationHandle")) { mnt->SetAnimationHandle(AssetHandle(j["animationHandle"].get<uint64_t>())); mutatedAsset = true; }
                    if (j.contains("skeletonHandle")) { mnt->SetSkeletonHandle(AssetHandle(j["skeletonHandle"].get<uint64_t>())); mutatedAsset = true; }
                    if (j.contains("maskedJoints") && j["maskedJoints"].is_array())
                    {
                        mnt->SetMaskedJoints(j["maskedJoints"].get<std::vector<int32_t>>());
                        mutatedAsset = true;
                    }
                    if (j.contains("notifies") && j["notifies"].is_array())
                    {
                        mnt->GetNotifyCallbacks().clear();
                        for (const auto &nj : j["notifies"])
                        {
                            AnimNotifyCallback cb(
                                std::clamp(nj.value("timestep", 0.0f), 0.0f, 1.0f),
                                static_cast<AnimationTimelineEvent::Action>(nj.value("actionType", 1)),
                                nj.value("name", "Notify"));
                            cb.audioHandle = AssetHandle(nj.value("audioHandle", uint64_t(0)));
                            cb.socketOrBoneName = nj.value("socketOrBoneName", "");
                            cb.volumeMultiplier = nj.value("volumeMultiplier", 1.0f);
                            cb.pitchVariance = nj.value("pitchVariance", 0.0f);
                            cb.surfaceLookup = nj.value("surfaceLookup", false);
                            mnt->GetNotifyCallbacks().push_back(std::move(cb));
                        }
                        mutatedAsset = true;
                    }
                    if (j.contains("notifyStates") && j["notifyStates"].is_array())
                    {
                        mnt->GetAnimNotifies().clear();
                        for (const auto &nsj : j["notifyStates"])
                        {
                            const std::string nsName = nsj.value("name", "");
                            if (!nsName.empty())
                                mnt->AddNotif(
                                    nsName,
                                    std::clamp(nsj.value("startTime", 0.0f), 0.0f, 1.0f),
                                    std::clamp(nsj.value("endTime", 0.25f), 0.0f, 1.0f));
                        }
                        mutatedAsset = true;
                    }
                }
                break;
            }
            case AssetType::AnimatorController:
            {
                if (auto ac = ed.asset->As<AnimatorController>())
                {
                    if (j.contains("previewSkeletalMeshHandle"))
                    {
                        const AssetHandle newMeshH = AssetHandle(j["previewSkeletalMeshHandle"].get<uint64_t>());
                        if (newMeshH != ed.previewSkeletalMeshHandle)
                        {
                            ed.previewSkeletalMeshHandle = newMeshH;
                            ed.previewAnimRuntime = {};
                            ConfigureHostedPreviewRenderer(ed, AssetManager::GetInstance());
                            FocusHostedPreviewCamera(ed);
                        }
                    }
                    if (j.contains("defaultState")) { ac->defaultState = j["defaultState"].get<std::string>(); mutatedAsset = true; }
                    if (j.contains("skeletonHandle")) { ac->SetSkeletonHandle(AssetHandle(j["skeletonHandle"].get<uint64_t>())); mutatedAsset = true; }
                    if (j.contains("states") && j["states"].is_array())
                    {
                        ac->states.clear();
                        for (const auto &sj : j["states"])
                        {
                            AnimState st;
                            st.name = sj.value("name", "State");
                            if (sj.contains("editorPos") && sj["editorPos"].size() >= 2)
                                st.editorPos = { sj["editorPos"][0].get<float>(), sj["editorPos"][1].get<float>() };
                            st.SetMotion(static_cast<AnimState::MotionType>(sj.value("motionType", 0)),
                                AssetHandle(sj.value("motionHandle", uint64_t(0))));
                            ac->states[st.name] = std::move(st);
                        }
                        mutatedAsset = true;
                    }
                    if (j.contains("params") && j["params"].is_array())
                    {
                        ac->params.clear();
                        for (const auto &pj : j["params"])
                        {
                            AnimParam p;
                            p.name = pj.value("name", "Param");
                            p.type = anim_utils::StrToParamType(pj.value("type", "Float"));
                            p.floatVal = pj.value("floatVal", 0.0f);
                            p.intVal = pj.value("intVal", 0);
                            p.boolVal = pj.value("boolVal", false);
                            p.strVal = pj.value("strVal", "");
                            ac->params[p.name] = p;
                        }
                        mutatedAsset = true;
                    }
                    if (j.contains("transitions") && j["transitions"].is_array())
                    {
                        ac->transitions.clear();
                        for (const auto &tj : j["transitions"])
                        {
                            AnimTransition tr;
                            tr.fromState = tj.value("fromState", "");
                            tr.toState = tj.value("toState", "");
                            tr.hasExitTime = tj.value("hasExitTime", false);
                            tr.exitTime = tj.value("exitTime", 1.0f);
                            tr.transitionDuration = tj.value("duration", 0.2f);
                            tr.allowSelfTransition = tj.value("allowSelfTransition", false);
                            if (tj.contains("conditions") && tj["conditions"].is_array())
                            {
                                for (const auto &cj : tj["conditions"])
                                {
                                    AnimCondition c;
                                    c.paramName = cj.value("paramName", "");
                                    c.op = anim_utils::StrToOp(cj.value("op", "Equals"));
                                    c.floatThreshold = cj.value("floatThreshold", 0.0f);
                                    c.intThreshold = cj.value("intThreshold", 0);
                                    c.boolThreshold = cj.value("boolThreshold", false);
                                    c.strThreshold = cj.value("strThreshold", "");
                                    tr.conditions.push_back(c);
                                }
                            }
                            ac->transitions.push_back(std::move(tr));
                        }
                        mutatedAsset = true;
                    }
                    if (j.contains("layers") && j["layers"].is_array())
                    {
                        ac->layers.clear();
                        for (const auto &lj : j["layers"])
                        {
                            AnimLayer l;
                            l.name = lj.value("name", "Layer");
                            l.clipHandle = AssetHandle(lj.value("clipHandle", uint64_t(0)));
                            l.weight = lj.value("weight", 1.0f);
                            l.blendMode = static_cast<AnimLayerBlendMode>(lj.value("blendMode", 0));
                            l.loop = lj.value("loop", true);
                            l.enabled = lj.value("enabled", true);
                            ac->layers.push_back(std::move(l));
                        }
                        mutatedAsset = true;
                    }
                }
                break;
            }
            case AssetType::InputAction:
            {
                if (auto ia = ed.asset->As<InputAction>())
                {
                    if (j.contains("name")) { ia->name = j["name"].get<std::string>(); mutatedAsset = true; }
                    if (j.contains("valueType")) { ia->valueType = static_cast<InputValueType>(std::clamp(j["valueType"].get<int>(), 0, 2)); mutatedAsset = true; }
                    if (j.contains("consumeInput")) { ia->consumeInput = j["consumeInput"].get<bool>(); mutatedAsset = true; }
                }
                break;
            }
            case AssetType::InputMappingContext:
            {
                if (auto imc = ed.asset->As<InputMappingContext>())
                {
                    if (j.contains("name")) { imc->name = j["name"].get<std::string>(); mutatedAsset = true; }
                    if (j.contains("bindings") && j["bindings"].is_array())
                    {
                        imc->bindings.clear();
                        for (const auto &bj : j["bindings"])
                        {
                            EnhancedInputBinding b;
                            b.actionHandle = AssetHandle(bj.value("actionHandle", uint64_t(0)));
                            b.actionName = bj.value("actionName", "");
                            b.sourceType = static_cast<InputPhysicalSourceType>(std::clamp(bj.value("sourceType", 0), 0, 6));
                            b.sourceCode = bj.value("sourceCode", 0u);
                            imc->bindings.push_back(std::move(b));
                        }
                        mutatedAsset = true;
                    }
                }
                break;
            }
            case AssetType::VfxEffect:
            {
                if (auto vfx = ed.asset->As<VfxEffect>())
                {
                    if (j.contains("effectPath") && j["effectPath"].is_string()) { vfx->SetEffectPath(j["effectPath"].get<std::string>()); mutatedAsset = true; }
                    if (j.contains("magnification") && j["magnification"].is_number()) { vfx->SetMagnification(j["magnification"].get<float>()); mutatedAsset = true; }
                    if (j.contains("defaultSpeed") && j["defaultSpeed"].is_number()) { vfx->SetDefaultSpeed(j["defaultSpeed"].get<float>()); mutatedAsset = true; }
                    if (j.contains("defaultTint") && j["defaultTint"].is_array() && j["defaultTint"].size() >= 4)
                    {
                        vfx->SetDefaultTint(glm::vec4(
                            j["defaultTint"][0].get<float>(),
                            j["defaultTint"][1].get<float>(),
                            j["defaultTint"][2].get<float>(),
                            j["defaultTint"][3].get<float>()));
                        mutatedAsset = true;
                    }
                }
                break;
            }
            case AssetType::BlendSpace:
            {
                if (auto bs = ed.asset->As<BlendSpace>())
                {
                    if (j.contains("skeletonHandle")) { bs->SetSkeletonAssetHandle(AssetHandle(j["skeletonHandle"].get<uint64_t>())); mutatedAsset = true; }
                    if (j.contains("axisXName")) { bs->axisXName = j["axisXName"].get<std::string>(); mutatedAsset = true; }
                    if (j.contains("axisYName")) { bs->axisYName = j["axisYName"].get<std::string>(); mutatedAsset = true; }
                    readV2("axisMin", bs->axisMin);
                    readV2("axisMax", bs->axisMax);
                    if (j.contains("gridDivisions") && j["gridDivisions"].size() >= 2)
                    {
                        bs->gridDivisions = { std::max(1, j["gridDivisions"][0].get<int>()), std::max(1, j["gridDivisions"][1].get<int>()) };
                        mutatedAsset = true;
                    }
                    if (j.contains("snapToGrid")) { bs->snapToGrid = j["snapToGrid"].get<bool>(); mutatedAsset = true; }
                    readV2("smoothingTime", bs->smoothingTime);
                    if (j.contains("smoothingType")) { bs->smoothingType = static_cast<BlendSpaceSmoothingType>(j["smoothingType"].get<int>()); mutatedAsset = true; }
                    if (j.contains("dampingRatio")) { bs->dampingRatio = j["dampingRatio"].get<float>(); mutatedAsset = true; }
                    if (j.contains("samples") && j["samples"].is_array())
                    {
                        bs->samples.clear();
                        for (const auto &sp : j["samples"])
                        {
                            BlendSpaceSample s;
                            if (sp.contains("position") && sp["position"].size() >= 2)
                                s.position = { sp["position"][0].get<float>(), sp["position"][1].get<float>() };
                            s.SetAnimationHandle(AssetHandle(sp.value("animHandle", uint64_t(0))));
                            bs->samples.push_back(s);
                        }
                        mutatedAsset = true;
                    }
                }
                break;
            }
            case AssetType::Widget:
            {
                if (auto wc = ed.asset->As<WidgetCanvas>())
                {
                    if (j.contains("name")) { wc->SetName(j["name"].get<std::string>()); mutatedAsset = true; }
                    if (j.contains("enabled")) { wc->SetEnabled(j["enabled"].get<bool>()); mutatedAsset = true; }
                    if (j.contains("blocksWidgetsBelow")) { wc->SetBlocksWidgetsBelow(j["blocksWidgetsBelow"].get<bool>()); mutatedAsset = true; }
                    if (j.contains("rmlPath")) { wc->SetRmlDocumentPath(j["rmlPath"].get<std::string>()); mutatedAsset = true; }
                    if (j.contains("rmlSource")) { wc->SetRmlSource(j["rmlSource"].get<std::string>()); mutatedAsset = true; }
                    if (j.contains("rcss")) { wc->SetRmlStyleSheet(j["rcss"].get<std::string>()); mutatedAsset = true; }
                    if (j.contains("scaleMode")) { wc->SetScaleMode(static_cast<WidgetScaleMode>(j["scaleMode"].get<int>())); mutatedAsset = true; }
                    if (j.contains("refResolution") && j["refResolution"].size() >= 2)
                    {
                        wc->SetReferenceResolution({ j["refResolution"][0].get<uint32_t>(), j["refResolution"][1].get<uint32_t>() });
                        mutatedAsset = true;
                    }
                    if (j.contains("matchWidthOrHeight")) { wc->SetMatchWidthOrHeight(j["matchWidthOrHeight"].get<float>()); mutatedAsset = true; }
                    if (j.contains("minUiScale")) { wc->SetMinUiScale(j["minUiScale"].get<float>()); mutatedAsset = true; }
                    if (j.contains("maxUiScale")) { wc->SetMaxUiScale(j["maxUiScale"].get<float>()); mutatedAsset = true; }
                }
                break;
            }
            default:
                break;
            }

            if (mutatedAsset)
            {
                ed.dirty = true;
                ed.asset->SetDirtyFlag(true);
                if (pushUndo)
                {
                    if (auto *cmdMgr = CommandManager::GetInstance())
                    {
                        if (CommandHistory *hist = cmdMgr->GetOrCreateAssetHistory(static_cast<uint64_t>(ed.handle)))
                        {
                            if (!hist->IsExecutingUndoRedo())
                            {
                                const std::string afterSnapshot = SerializeHostedAssetJson(ed);
                                const uint64_t hKey = static_cast<uint64_t>(ed.handle);
                                hist->AddCommand(CreateScope<LambdaCommand>(
                                    "Edit Asset",
                                    [this, hKey, afterSnapshot]() {
                                        auto it = m_HostedAssetEditors.find(hKey);
                                        if (it != m_HostedAssetEditors.end())
                                            ApplyHostedAssetJson(it->second, afterSnapshot, false);
                                    },
                                    [this, hKey, beforeSnapshot]() {
                                        auto it = m_HostedAssetEditors.find(hKey);
                                        if (it != m_HostedAssetEditors.end())
                                            ApplyHostedAssetJson(it->second, beforeSnapshot, false);
                                    },
                                    beforeSnapshot.capacity() + afterSnapshot.capacity()));
                            }
                        }
                    }
                }
            }
            return true;
        }
        catch (...)
        {
            return false;
        }
    }

    std::string EditorHostLayer::GetAssetEditorStateJson(uint64_t handle)
    {
        if (!m_HostedAssetEditors.contains(handle) && !OpenAssetEditor(handle))
            return "{}";
        return SerializeHostedAssetJson(m_HostedAssetEditors[handle]);
    }

    bool EditorHostLayer::SetAssetEditorStateJson(uint64_t handle, const char *jsonStr)
    {
        if (!jsonStr)
            return false;
        if (!m_HostedAssetEditors.contains(handle) && !OpenAssetEditor(handle))
            return false;
        return ApplyHostedAssetJson(m_HostedAssetEditors[handle], jsonStr, true);
    }

    bool EditorHostLayer::AssetEditorAction(uint64_t handle, const char *action, const char *payloadJson)
    {
        if (!action)
            return false;
        if (!m_HostedAssetEditors.contains(handle) && !OpenAssetEditor(handle))
            return false;

        HostedAssetEditor &ed = m_HostedAssetEditors[handle];
        const std::string act(action);
        nlohmann::json payload = nlohmann::json::object();
        if (payloadJson && *payloadJson)
        {
            try { payload = nlohmann::json::parse(payloadJson); } catch (...) {}
        }

        if (act == "reload_shaders")
        {
            for (auto &[_, shader] : Shader::GetShaderCache())
            {
                if (shader) shader->Recompile();
            }
            return true;
        }
        if (act == "reimport_texture" && ed.type == AssetType::Texture)
        {
            if (auto *am = AssetManager::GetInstance())
            {
                const TextureCreateInfo ci = ed.texCreateInfoInit
                    ? ed.texCreateInfo
                    : (ed.asset && ed.asset->As<Texture>() ? ed.asset->As<Texture>()->GetCreateInfo() : TextureCreateInfo{});
                if (m_ActiveProject)
                {
                    const std::filesystem::path metaPath = Texture::GetMetaPath(m_ActiveProject.get(), ed.metadata);
                    Texture::SerializeMetaFile(metaPath, AssetHandle(handle), ci);

                    AssetMetaData importMeta = ed.metadata;
                    importMeta.filepath = m_ActiveProject->GetProjectFilepath(ed.metadata.filepath);
                    if (Ref<Texture> reimported = AssetImporter::ImportTexture(AssetHandle(handle), importMeta, ci, am))
                    {
                        reimported->handle = AssetHandle(handle);
                        am->AssignAsset(AssetHandle(handle), reimported);
                        ThumbnailGenerator::Get().InvalidateThumbnail(m_ActiveProject.get(), AssetHandle(handle), importMeta.filepath);
                        ed.asset = reimported;
                        ed.dirty = false;
                        reimported->SetDirtyFlag(false);
                        InitHostedPreview(ed);
                        return true;
                    }
                }
                (void)SaveAssetEditor(handle);
                am->ReloadAssetImmediate(AssetHandle(handle));
                if (Ref<Asset> reloaded = am->GetAssetImmediate(AssetHandle(handle)))
                {
                    ed.asset = reloaded;
                    InitHostedPreview(ed);
                }
                return true;
            }
        }
        if (act == "generate_lods" && ed.type == AssetType::StaticMesh)
        {
            if (auto sm = ed.asset->As<StaticMesh>())
            {
                sm->GenerateLODs(&sm->GetLODSettings());
                ed.dirty = true;
                sm->SetDirtyFlag(true);
                return true;
            }
        }
        if (act == "clear_lods" && ed.type == AssetType::StaticMesh)
        {
            if (auto sm = ed.asset->As<StaticMesh>())
            {
                sm->ClearLODs();
                ed.dirty = true;
                sm->SetDirtyFlag(true);
                return true;
            }
        }
        if (act == "generate_lods" && ed.type == AssetType::SkeletalMesh)
        {
            if (auto skm = ed.asset->As<SkeletalMesh>())
            {
                skm->GenerateLODs(&skm->GetLODSettings());
                ed.dirty = true;
                skm->SetDirtyFlag(true);
                return true;
            }
        }
        if (act == "clear_lods" && ed.type == AssetType::SkeletalMesh)
        {
            if (auto skm = ed.asset->As<SkeletalMesh>())
            {
                skm->ClearLODs();
                ed.dirty = true;
                skm->SetDirtyFlag(true);
                return true;
            }
        }
        if (act == "rebuild_flat_terrain" && ed.type == AssetType::Terrain)
        {
            if (auto td = ed.asset->As<TerrainData>())
            {
                td->InitFlat(td->resolution, td->worldSize, td->maxHeight);
                ed.dirty = true;
                td->SetDirtyFlag(true);
                return true;
            }
        }
        if (act == "generate_terrain_noise" && ed.type == AssetType::Terrain)
        {
            if (auto td = ed.asset->As<TerrainData>())
            {
                const float freq = payload.value("frequency", 0.04f);
                const float amp = payload.value("amplitude", td->maxHeight * 0.45f);
                const int seed = payload.value("seed", 42);
                const uint32_t res = td->resolution;
                td->heightmap.resize(static_cast<size_t>(res) * res, 0.0f);
                for (uint32_t z = 0; z < res; ++z)
                {
                    for (uint32_t x = 0; x < res; ++x)
                    {
                        const float fx = (static_cast<float>(x) + seed * 1.37f) * freq;
                        const float fz = (static_cast<float>(z) + seed * 2.13f) * freq;
                        const float h = (std::sin(fx) * std::cos(fz) + 0.5f * std::sin(fx * 2.1f + fz * 1.7f) + 1.5f) / 3.0f;
                        td->heightmap[z * res + x] = std::clamp(h * amp, 0.0f, td->maxHeight);
                    }
                }
                td->dirty = true;
                ed.dirty = true;
                td->SetDirtyFlag(true);
                return true;
            }
        }
        if (act == "auto_slice_grid" && ed.type == AssetType::SpriteSheet)
        {
            if (auto ss = ed.asset->As<SpriteSheet>())
            {
                const uint32_t cols = std::max(1u, payload.value("cols", 4u));
                const uint32_t rows = std::max(1u, payload.value("rows", 4u));
                const float du = 1.0f / static_cast<float>(cols);
                const float dv = 1.0f / static_cast<float>(rows);
                ss->GetSprites().clear();
                for (uint32_t r = 0; r < rows; ++r)
                {
                    for (uint32_t c = 0; c < cols; ++c)
                    {
                        SpriteSheet::Data d;
                        d.uv0 = { c * du, r * dv };
                        d.uv1 = { (c + 1) * du, (r + 1) * dv };
                        ss->GetSprites().push_back(d);
                    }
                }
                ed.dirty = true;
                ss->SetDirtyFlag(true);
                return true;
            }
        }
        if (act == "toggle_rml_debugger" && ed.type == AssetType::Widget)
        {
            if (ed.previewRenderer && ed.previewRenderer->GetWidgetRenderer())
            {
                if (Rml::Context *ctx = ed.previewRenderer->GetWidgetRenderer()->GetRmlContext())
                    GameUISystem::SetDebuggerContext(ctx);
            }
            GameUISystem::ToggleDebugger();
            ed.widgetDebugger = !ed.widgetDebugger;
            return true;
        }
        if (act == "reset_preview_camera")
        {
            FocusHostedPreviewCamera(ed, true);
            return true;
        }
        if (act == "focus_preview")
        {
            FocusHostedPreviewCamera(ed, false);
            return true;
        }
        if (act == "set_preview_override" && ed.type == AssetType::AnimatorController)
        {
            const std::string nextState = payload.value("state", std::string{});
            const int nextTrIdx = payload.value("transitionIndex", -1);
            if (nextState != ed.previewOverrideState || nextTrIdx != ed.previewOverrideTransitionIdx)
            {
                ed.previewOverrideState = nextState;
                ed.previewOverrideTransitionIdx = nextTrIdx;
                ed.previewTransitionTimer = 0.0f;
            }
            return true;
        }
        if (act == "set_preview_param" && ed.type == AssetType::AnimatorController)
        {
            const std::string pname = payload.value("name", std::string{});
            if (!pname.empty())
            {
                AnimParam &p = ed.previewParamOverrides[pname];
                p.name = pname;
                if (payload.contains("floatVal")) p.floatVal = payload["floatVal"].get<float>();
                if (payload.contains("intVal")) p.intVal = payload["intVal"].get<int>();
                if (payload.contains("boolVal")) p.boolVal = payload["boolVal"].get<bool>();
                if (payload.contains("strVal")) p.strVal = payload["strVal"].get<std::string>();
            }
            return true;
        }
        if (act == "reset_preview_runtime" && ed.type == AssetType::AnimatorController)
        {
            ed.previewAnimRuntime = {};
            ed.previewParamOverrides.clear();
            ed.previewOverrideState.clear();
            ed.previewOverrideTransitionIdx = -1;
            ed.previewTransitionTimer = 0.0f;
            return true;
        }
        return false;
    }

    std::string EditorHostLayer::GetAssetEditorAnimationTracksJson(uint64_t handle)
    {
        using json = nlohmann::json;
        auto it = m_HostedAssetEditors.find(handle);
        if (it == m_HostedAssetEditors.end() || !it->second.asset)
            return "{}";

        HostedAssetEditor &ed = it->second;
        AssetManager *am = AssetManager::GetInstance();
        Ref<SkeletalAnimation> anim;
        Ref<Skeleton> skel;

        if (ed.type == AssetType::SkeletalAnimation)
        {
            anim = ed.asset->As<SkeletalAnimation>();
        }
        else if (ed.type == AssetType::AnimationMontage && am)
        {
            if (auto mnt = ed.asset->As<AnimationMontage>(); mnt && mnt->GetAnimationHandle() != AssetHandle(0))
                anim = am->GetAsset<SkeletalAnimation>(mnt->GetAnimationHandle());
        }
        if (!anim)
            return "{}";

        if (ed.previewRenderer && ed.previewRenderer->GetPreviewSkeletalMesh() && am)
        {
            const AssetHandle mh = ed.previewRenderer->GetPreviewSkeletalMesh()->GetSkeletonHandle();
            if (mh != AssetHandle(0))
                skel = am->GetAsset<Skeleton>(mh);
        }
        if (!skel && am && anim->GetSkeletonHandle() != AssetHandle(0))
            skel = am->GetAsset<Skeleton>(anim->GetSkeletonHandle());

        const float tps = anim->GetTicksPerSecond();
        const float durSec = anim->GetDurationSeconds();
        json tracks = json::array();

        auto appendChannelJson = [&](int jointId, int parentId, const std::string &jName, const AnimationChannel *ch)
        {
            json posArr = json::array();
            json rotArr = json::array();
            json sclArr = json::array();
            if (ch)
            {
                for (const auto &kf : ch->translationKeys.frames)
                    posArr.push_back({ kf.Timestamp / tps, kf.Value.x, kf.Value.y, kf.Value.z });
                for (const auto &kf : ch->rotationKeys.frames)
                {
                    const glm::vec3 deg = glm::degrees(glm::eulerAngles(glm::normalize(kf.Value)));
                    rotArr.push_back({ kf.Timestamp / tps, deg.x, deg.y, deg.z });
                }
                for (const auto &kf : ch->scaleKeys.frames)
                    sclArr.push_back({ kf.Timestamp / tps, kf.Value.x, kf.Value.y, kf.Value.z });
            }
            tracks.push_back({
                { "jointId", jointId },
                { "parentId", parentId },
                { "name", jName },
                { "pos", std::move(posArr) },
                { "rot", std::move(rotArr) },
                { "scale", std::move(sclArr) }
            });
        };

        if (skel && !skel->joints.empty())
        {
            Ref<Skeleton> srcSkel;
            if (am && anim->GetSkeletonHandle() != AssetHandle(0) && anim->GetSkeletonHandle() != skel->handle)
                srcSkel = am->GetAsset<Skeleton>(anim->GetSkeletonHandle());
            const auto chMap = anim->BuildJointChannelMap(*skel, srcSkel.get());
            for (size_t i = 0; i < skel->joints.size(); ++i)
            {
                if (!chMap[i]) continue;
                const Joint &j = skel->joints[i];
                appendChannelJson(j.id, j.parentJointId, j.name, chMap[i]);
            }
        }
        else
        {
            for (const auto &[jid, ch] : anim->channels)
            {
                const std::string jName = ch.jointName.empty() ? ("Joint_" + std::to_string(jid)) : ch.jointName;
                appendChannelJson(jid, -1, jName, &ch);
            }
        }

        return json({
            { "duration", durSec },
            { "ticksPerSeconds", tps },
            { "tracks", std::move(tracks) }
        }).dump();
    }

    bool EditorHostLayer::UndoAssetEditor(uint64_t handle)
    {
        if (auto *cmd = CommandManager::GetInstance())
        {
            if (CommandHistory *hist = cmd->FindAssetHistory(handle))
            {
                const bool ok = hist->Undo();
                if (auto it = m_HostedAssetEditors.find(handle); it != m_HostedAssetEditors.end())
                    it->second.dirty = !hist->IsAtSavedRevision();
                return ok;
            }
        }
        return false;
    }

    bool EditorHostLayer::RedoAssetEditor(uint64_t handle)
    {
        if (auto *cmd = CommandManager::GetInstance())
        {
            if (CommandHistory *hist = cmd->FindAssetHistory(handle))
            {
                const bool ok = hist->Redo();
                if (auto it = m_HostedAssetEditors.find(handle); it != m_HostedAssetEditors.end())
                    it->second.dirty = !hist->IsAtSavedRevision();
                return ok;
            }
        }
        return false;
    }

    std::string EditorHostLayer::GetAssetEditorUndoInfoJson(uint64_t handle) const
    {
        if (auto *cmd = CommandManager::GetInstance())
        {
            if (const CommandHistory *hist = cmd->FindAssetHistory(handle))
            {
                nlohmann::json j = {
                    { "canUndo", hist->CanUndo() },
                    { "canRedo", hist->CanRedo() },
                    { "undoName", hist->GetUndoName() },
                    { "redoName", hist->GetRedoName() },
                    { "undoCount", hist->GetUndoCount() },
                    { "redoCount", hist->GetRedoCount() },
                    { "memoryBytes", hist->GetEstimatedMemoryUsage() }
                };
                return j.dump();
            }
        }
        return R"({"canUndo":false,"canRedo":false,"undoCount":0,"redoCount":0,"memoryBytes":0})";
    }

    void EditorHostLayer::ResizeAssetEditorPreview(uint64_t handle, uint32_t width, uint32_t height)
    {
        auto it = m_HostedAssetEditors.find(handle);
        if (it == m_HostedAssetEditors.end())
            return;
        it->second.previewWidth = std::max(64u, width);
        it->second.previewHeight = std::max(64u, height);
    }

    bool EditorHostLayer::GetAssetEditorPreviewSurfaceInfo(uint64_t handle, DeviceManager::SharedSurfaceInfo &outInfo) const
    {
        auto it = m_HostedAssetEditors.find(handle);
        if (it == m_HostedAssetEditors.end() || it->second.auxSurfaceId == 0)
            return false;
        auto *dm = DeviceManager::GetInstance();
        return dm && dm->GetAuxSharedSurfaceInfo(it->second.auxSurfaceId, outInfo);
    }

    bool EditorHostLayer::UIStudioOpen()
    {
        if (!m_UiStudioSession)
            m_UiStudioSession = std::make_unique<RmlUiPreviewSession>();
        m_UiStudioActive = true;
        return true;
    }

    void EditorHostLayer::UIStudioClose()
    {
        m_UiStudioActive = false;
        m_UiStudioSession.reset();
        if (auto *dm = DeviceManager::GetInstance())
            dm->DestroyAuxSharedSurface(2);
    }

    void EditorHostLayer::UIStudioSetActive(bool active)
    {
        m_UiStudioActive = active && (m_UiStudioSession != nullptr);
    }

    void EditorHostLayer::UIStudioSetSources(const char *rml, const char *rcss, const char *baseDir, const char *docPath)
    {
        if (!m_UiStudioSession)
            m_UiStudioSession = std::make_unique<RmlUiPreviewSession>();
        m_UiStudioSession->SetSources(
            rml ? rml : "",
            rcss ? rcss : "",
            baseDir ? baseDir : "",
            docPath ? docPath : "");
    }

    void EditorHostLayer::UIStudioSetSettingsJson(const char *jsonStr)
    {
        if (!m_UiStudioSession)
            m_UiStudioSession = std::make_unique<RmlUiPreviewSession>();
        m_UiStudioSession->ApplySettingsJson(jsonStr ? jsonStr : "");
    }

    bool EditorHostLayer::UIStudioGetSharedSurfaceInfo(DeviceManager::SharedSurfaceInfo &outInfo) const
    {
        if (!m_UiStudioSession)
            return false;
        auto *dm = DeviceManager::GetInstance();
        return dm && dm->GetAuxSharedSurfaceInfo(2, outInfo);
    }

    void EditorHostLayer::UIStudioInjectMouseMove(float x, float y, bool hovered)
    {
        if (m_UiStudioSession)
            m_UiStudioSession->InjectMouseMove(x, y, hovered);
    }

    bool EditorHostLayer::UIStudioInjectMouseButton(int rmlBtn, bool isDown, float x, float y)
    {
        return m_UiStudioSession ? m_UiStudioSession->InjectMouseButton(rmlBtn, isDown, x, y) : false;
    }

    bool EditorHostLayer::UIStudioInjectMouseWheel(float dx, float dy)
    {
        return m_UiStudioSession ? m_UiStudioSession->InjectMouseWheel(dx, dy) : false;
    }

    std::string EditorHostLayer::UIStudioPickElementJson(float x, float y)
    {
        return m_UiStudioSession ? m_UiStudioSession->PickElementJson(x, y) : R"({"found":false})";
    }

    std::string EditorHostLayer::UIStudioGetDomTreeJson() const
    {
        return m_UiStudioSession ? m_UiStudioSession->GetDomTreeJson() : "[]";
    }

    std::string EditorHostLayer::UIStudioGetDiagnosticsJson() const
    {
        return m_UiStudioSession ? m_UiStudioSession->GetDiagnosticsJson() : "[]";
    }

    void EditorHostLayer::UIStudioClearDiagnostics()
    {
        if (m_UiStudioSession)
            m_UiStudioSession->ClearDiagnostics();
    }

    std::string EditorHostLayer::UIStudioGetMockBindingsJson() const
    {
        return m_UiStudioSession ? m_UiStudioSession->GetMockBindingsJson() : "[]";
    }

    void EditorHostLayer::UIStudioSetMockValueJson(const char *jsonStr)
    {
        if (m_UiStudioSession && jsonStr)
            m_UiStudioSession->SetMockValueJson(jsonStr);
    }

    void EditorHostLayer::HandleAssetEditorPreviewInput(uint64_t handle, int eventType, float x, float y, float dx, float dy, int buttons)
    {
        auto it = m_HostedAssetEditors.find(handle);
        if (it == m_HostedAssetEditors.end())
            return;
        HostedAssetEditor &ed = it->second;

        if (ed.type == AssetType::Widget && ed.previewRenderer && ed.widgetInteractive)
        {
            ed.previewRenderer->SetPreviewMouseState(
                static_cast<uint32_t>(std::max(0.0f, x)),
                static_cast<uint32_t>(std::max(0.0f, y)),
                true);
            if (eventType == 3)
            {
                ed.previewRenderer->ProcessPreviewMouseWheel(dx, dy);
                return;
            }
        }

        if (eventType == 2) // Move / Drag
        {
            if ((buttons & 1) || (buttons & 2)) // LMB or RMB orbit
            {
                ed.previewCamera.yaw += dx * 0.006f;
                ed.previewCamera.pitch = glm::clamp(ed.previewCamera.pitch + dy * 0.006f, -1.45f, 1.45f);
                ed.previewCamera.UpdateSphericalPosition();
                ed.previewCamera.UpdateView();
            }
            else if (buttons & 4) // MMB pan
            {
                const float minD = ed.previewBounds.valid ? ed.previewBounds.minDistance : 0.002f;
                const float scale = glm::max(ed.previewCamera.GetDistance() * 0.002f, minD * 0.002f);
                const glm::vec3 newTarget = ed.previewCamera.GetTarget()
                    - ed.previewCamera.GetRightDirection() * (dx * scale)
                    + ed.previewCamera.GetUpDirection() * (dy * scale);
                ed.previewCamera.SetTarget(newTarget);
                ed.previewCamera.UpdateSphericalPosition();
                ed.previewCamera.UpdateView();
            }
        }
        else if (eventType == 3) // Wheel zoom (dynamic AABB-based limits + near-plane scaling)
        {
            if (!ed.previewBounds.valid && ed.previewRenderer)
                ed.previewBounds = ed.previewRenderer->ComputePreviewBounds(ed.previewCamera.fov);
            const float minDist = ed.previewBounds.valid ? ed.previewBounds.minDistance : 0.002f;
            const float maxDist = ed.previewBounds.valid ? ed.previewBounds.maxDistance : 500.0f;
            const float curDist = ed.previewCamera.GetDistance();
            const float step = glm::max(curDist * 0.12f, minDist * 0.15f);
            const float nextDist = glm::clamp(curDist - dy * step, minDist, maxDist);
            ed.previewCamera.SetDistance(nextDist);
            ed.previewCamera.nearPlane = glm::clamp(nextDist * 0.05f, 0.0005f, 0.1f);
            ed.previewCamera.farPlane = glm::max(ed.previewBounds.valid ? ed.previewBounds.farPlane : 500.0f, nextDist * 4.0f);
            ed.previewCamera.UpdateSphericalPosition();
            ed.previewCamera.UpdateView();
            ed.previewCamera.UpdateProjection(std::max(64u, ed.previewWidth), std::max(64u, ed.previewHeight));
        }
    }

    bool EditorHostLayer::IsSceneDirty() const
    {
        if (!m_ActiveProject || !m_ActiveScene)
            return false;
        return m_ActiveScene->IsDirty() || !IsCurrentSceneSaved();
    }

    std::string EditorHostLayer::GetDirtyAssetsJson() const
    {
        nlohmann::json arr = nlohmann::json::array();
        if (!m_ActiveProject)
            return arr.dump();

        std::unordered_set<uint64_t> seenHandles;

        if (IsSceneDirty())
        {
            const uint64_t sceneHandle = static_cast<uint64_t>(m_CurrentSceneHandle);
            const std::string pathStr = m_CurrentSceneFilepath.empty()
                ? std::string{}
                : m_ActiveProject->GetProjectRelativeFilepath(m_CurrentSceneFilepath).generic_string();
            const std::string name = m_CurrentSceneFilepath.empty()
                ? std::string("Untitled Scene")
                : m_CurrentSceneFilepath.filename().string();
            arr.push_back({
                { "handle", sceneHandle },
                { "name", name },
                { "type", "Scene" },
                { "path", pathStr },
                { "kind", "scene" }
            });
            if (sceneHandle != 0)
                seenHandles.insert(sceneHandle);
        }

        if (m_ActiveProject->IsDirty())
        {
            const std::string projName = m_ActiveProject->GetInfo().name;
            arr.push_back({
                { "handle", 0 },
                { "name", projName + ".ixproj" },
                { "type", "Project" },
                { "path", projName + ".ixproj" },
                { "kind", "project" }
            });
        }

        for (const auto &[h, ed] : m_HostedAssetEditors)
        {
            if (!ed.dirty || seenHandles.count(h))
                continue;
            const std::string pathStr = ed.metadata.filepath.generic_string();
            const std::string name = ed.metadata.filepath.empty()
                ? std::string("Asset")
                : ed.metadata.filepath.filename().string();
            arr.push_back({
                { "handle", h },
                { "name", name },
                { "type", AssetTypeToString(ed.type) },
                { "path", pathStr },
                { "kind", "editor" }
            });
            seenHandles.insert(h);
        }

        if (AssetManager *am = AssetManager::GetInstance())
        {
            const auto &loaded = am->GetLoadedAssets();
            const auto &registry = am->GetAssetAssetRegistry();
            for (const auto &[handle, meta] : registry)
            {
                const uint64_t h = static_cast<uint64_t>(handle);
                if (h == 0 || seenHandles.count(h))
                    continue;
                auto it = loaded.find(handle);
                if (it == loaded.end() || !it->second || !it->second->IsDirty())
                    continue;
                const std::string pathStr = meta.filepath.generic_string();
                const std::string name = meta.filepath.empty()
                    ? std::string("Asset")
                    : meta.filepath.filename().string();
                arr.push_back({
                    { "handle", h },
                    { "name", name },
                    { "type", AssetTypeToString(meta.type) },
                    { "path", pathStr },
                    { "kind", "asset" }
                });
                seenHandles.insert(h);
            }
        }

        return arr.dump();
    }

    bool EditorHostLayer::SaveDirtyAssets(const uint64_t *handles, uint32_t count, bool saveScene, bool saveProject)
    {
        if (!m_ActiveProject)
            return false;

        bool ok = true;
        if (saveScene && m_ActiveScene && IsSceneDirty())
        {
            if (!m_CurrentSceneFilepath.empty())
            {
                ok = SceneSave() && ok;
            }
        }
        if (saveProject && m_ActiveProject->IsDirty())
        {
            ok = ProjectSave() && ok;
        }

        if (handles && count > 0)
        {
            AssetManager *am = AssetManager::GetInstance();
            for (uint32_t i = 0; i < count; ++i)
            {
                const uint64_t h = handles[i];
                if (h == 0)
                    continue;
                if (m_HostedAssetEditors.count(h))
                {
                    ok = SaveAssetEditor(h) && ok;
                    continue;
                }
                if (am)
                {
                    const AssetHandle ah(h);
                    const auto &registry = am->GetAssetAssetRegistry();
                    const auto &loaded = am->GetLoadedAssets();
                    auto regIt = registry.find(ah);
                    auto loadIt = loaded.find(ah);
                    if (regIt != registry.end() && loadIt != loaded.end() && loadIt->second)
                    {
                        const std::filesystem::path absPath = m_ActiveProject->GetProjectFilepath(regIt->second.filepath);
                        if (!absPath.empty())
                        {
                            loadIt->second->Serialize(absPath);
                            loadIt->second->SetDirtyFlag(false);
                        }
                    }
                }
            }
        }
        BumpSceneRevision();
        return ok;
    }

    bool EditorHostLayer::DiscardDirtyAssets(const uint64_t *handles, uint32_t count, bool discardScene, bool discardProject)
    {
        if (!m_ActiveProject)
            return false;

        if (discardScene && m_ActiveScene)
        {
            m_ActiveScene->SetDirtyFlag(false);
        }
        if (discardProject)
        {
            m_ActiveProject->SetDirtyFlag(false);
        }
        if (handles && count > 0)
        {
            AssetManager *am = AssetManager::GetInstance();
            for (uint32_t i = 0; i < count; ++i)
            {
                const uint64_t h = handles[i];
                if (h == 0)
                    continue;
                if (auto edIt = m_HostedAssetEditors.find(h); edIt != m_HostedAssetEditors.end())
                {
                    edIt->second.dirty = false;
                }
                if (am)
                {
                    const auto &loaded = am->GetLoadedAssets();
                    if (auto loadIt = loaded.find(AssetHandle(h)); loadIt != loaded.end() && loadIt->second)
                    {
                        loadIt->second->SetDirtyFlag(false);
                    }
                }
            }
        }
        BumpSceneRevision();
        return true;
    }
}
