// Copyright (c) 2026 Evangelion Manuhutu

#include "editor_host_layer.h"

#include "ignite/core/input/mouse_event.hpp"
#include "ignite/core/input/key_event.hpp"
#include "ignite/core/input/input_system.hpp"
#include "ignite/core/device/device_manager.hpp"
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

#ifndef IMGUI_DEFINE_MATH_OPERATORS
    #define IMGUI_DEFINE_MATH_OPERATORS
#endif

#include <imgui.h>
#include <imgui_internal.h>
#include <glm/glm.hpp>

#include <atomic>
#include <chrono>
#include <algorithm>
#include <SDL3/SDL_keyboard.h>
#include <nlohmann/json.hpp>

namespace ignite
{
    namespace
    {
        std::atomic<uint64_t> s_HostSceneRevision{ 1 };
        AABB ComputeHostEntityBounds(Entity entity)
        {
            if (!entity.IsValid())
                return AABB(glm::vec3(0.0f), glm::vec3(1.0f));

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
                            return aabb;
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
                            return aabb;
                    }
                }
            }
            if (entity.HasComponent<Sprite2DComponent>() || entity.HasComponent<Circle2DComponent>() || entity.HasComponent<TextComponent>())
                return AABB::FromMinMax(glm::vec3(-0.5f, -0.5f, 0.0f), glm::vec3(0.5f, 0.5f, 0.0f));

            return AABB(glm::vec3(0.0f), glm::vec3(1.0f));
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
        , m_EditorCamera("Embedded Viewport Camera")
    {
        m_EditorCamera.SetTarget(glm::vec3(0.0f));
        m_EditorCamera.SetDistance(24.0f);
        m_EditorCamera.yaw = glm::radians(45.0f);
        m_EditorCamera.pitch = glm::radians(25.0f);
        m_EditorCamera.farPlane = 1000.0f;
        m_EditorCamera.UpdateSphericalPosition();
        m_EditorCamera.UpdateView();
        m_EditorCamera.UpdateProjection(width, height);
        m_EditorCamera.SetNavigationMode(EditorCamera::NavigationMode::Orbit);
        m_Gizmo.SetOperation(GizmoOperation::NONE);

        if (auto *imguiLayer = Application::GetInstance()->GetImGuiLayer())
        {
            imguiLayer->SetBlock(false);
        }
    }

    void EditorHostLayer::OnAttach()
    {
        m_SceneRenderer = CreateRef<SceneRenderer>();
    }

    void EditorHostLayer::OnDetach()
    {
        if (m_EditorScene && m_EditorScene->IsRunning())
            m_EditorScene->OnStop();
        if (m_ActiveScene && m_ActiveScene->IsRunning())
            m_ActiveScene->OnStop();

        if (m_SceneRenderer)
            m_SceneRenderer->SetActiveScene(nullptr);

        m_SelectedEntities.clear();
        m_EditingPrefab.reset();
        m_MainSceneBeforeIsolation.reset();
        m_ActiveScene.reset();
        m_EditorScene.reset();
        m_SceneRenderer.reset();

        if (auto *am = AssetManager::GetInstance())
            am->Reset();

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
        if (m_Width == clampedW && m_Height == clampedH)
            return;

        m_Width = clampedW;
        m_Height = clampedH;
        m_EditorCamera.UpdateProjection(m_Width, m_Height);
        m_ResizePending = true;
        m_ResizeStableFrames = 0;
    }

    void EditorHostLayer::OnUpdate(float deltaTime)
    {
        // Update Scene
        if (Ref<Scene> activeScene = GetActiveScene())
        {
            switch (activeScene->GetState())
            {
                case ESceneState::Simulate:
                case ESceneState::Play:
                {
                    activeScene->OnFixedUpdateRuntimeSimulate();
                    activeScene->OnUpdateRuntimeSimulate(deltaTime);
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
            const bool gizmoEnabled = m_GizmoOperation != GizmoOperation::NONE && !m_SelectedEntities.empty();
            const bool isGizmoManipulating = gizmoEnabled && (m_Gizmo.IsManipulating() || m_IsGizmoManipulating);

            // Camera navigation: user can orbit (RMB) or pan (MMB).
            // Navigation can only begin if mouse is not blocked by ImGui and gizmo is not manipulating.
            const bool wantsNavigate = m_EditorCamera.mouse.rightButtonDown || m_EditorCamera.mouse.middleButtonDown;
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

            if ((!blockMouse || m_IsCameraNavigating) && !isGizmoManipulating)
            {
                switch (m_EditorCamera.GetNavigationMode())
                {
                case EditorCamera::NavigationMode::Fly:
                    if (!blockKeyboard)
                        m_EditorCamera.HandleFly(deltaTime);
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
                UpdateHostGizmo();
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
    }

    void EditorHostLayer::OnRender(RenderTarget *mainFramebuffer)
    {
        m_RenderedToBackBuffer = false;
        Ref<Scene> activeScene = GetActiveScene();
        if (!m_SceneRenderer || !activeScene)
            return;

        ICamera *cameraToUse = &m_EditorCamera;
        bool drawDebug = true;
        if (m_UseGameCamera || activeScene->IsPlaying())
        {
            if (Entity primaryCam = activeScene->GetPrimaryCamera())
            {
                auto &cc = primaryCam.GetComponent<CameraComponent>();
                m_EditorPlayCamera.projectionType = cc.camera.projectionType;
                m_EditorPlayCamera.fov = cc.camera.fov;
                m_EditorPlayCamera.nearPlane = cc.camera.nearPlane;
                m_EditorPlayCamera.farPlane = cc.camera.farPlane;
                m_EditorPlayCamera.orthoSize = cc.camera.orthoSize;
                m_EditorPlayCamera.position = cc.camera.position;
                m_EditorPlayCamera.SetView(cc.camera.GetView());
                m_EditorPlayCamera.UpdateProjection(m_Width, m_Height);
                cameraToUse = &m_EditorPlayCamera;
                drawDebug = false;
            }
        }
        const float currentRenderScale = glm::clamp(m_SceneRenderer->sceneRenderSettings.renderScale, 0.25f, 1.0f);
        const bool needsInitialRT = (m_LastAppliedRTWidth == 0 || m_LastAppliedRTHeight == 0 || !m_SceneRenderer->GetRenderTarget(cameraToUse));
        const bool sizeChanged = (m_LastAppliedRTWidth != m_Width || m_LastAppliedRTHeight != m_Height || m_LastAppliedRenderScale != currentRenderScale);
        if (needsInitialRT || (sizeChanged && (m_LastAppliedRenderScale != currentRenderScale || !m_ResizePending || ++m_ResizeStableFrames >= 6)))
        {
            m_SceneRenderer->ResizeFramebuffer(cameraToUse, m_Width, m_Height);
            m_LastAppliedRTWidth = m_Width;
            m_LastAppliedRTHeight = m_Height;
            m_LastAppliedRenderScale = currentRenderScale;
            m_ResizePending = false;
            m_ResizeStableFrames = 0;
        }
        else if (!sizeChanged)
        {
            m_ResizePending = false;
            m_ResizeStableFrames = 0;
        }
        m_SceneRenderer->SetActiveScene(activeScene);
        m_SceneRenderer->BeginFrame();

        if (!activeScene->IsPlaying() && m_GizmoOperation != GizmoOperation::NONE && !m_SelectedEntities.empty())
        {
            GizmoInfo gizmoInfo;
            gizmoInfo.cameraView = m_EditorCamera.GetView();
            gizmoInfo.cameraProjection = m_EditorCamera.GetProjection();
            gizmoInfo.cameraPosition = m_EditorCamera.position;
            gizmoInfo.cameraForward = m_EditorCamera.GetForwardDirection();
            gizmoInfo.cameraType = m_EditorCamera.projectionType;
            gizmoInfo.viewRect = Rect(glm::vec2(0.0f), glm::vec2(static_cast<float>(std::max(1u, m_Width)), static_cast<float>(std::max(1u, m_Height))));
            gizmoInfo.isSnapping = m_SnapEnabled;
            switch (m_GizmoOperation)
            {
            case GizmoOperation::ROTATE:    gizmoInfo.snapValue = m_SnapValues[1]; break;
            case GizmoOperation::SCALE:
            case GizmoOperation::BOUND_SIZING_2D:
            case GizmoOperation::BOUND_SIZING_3D:
                gizmoInfo.snapValue = m_SnapValues[2];
                break;
            default:                        gizmoInfo.snapValue = m_SnapValues[0]; break;
            }
            m_Gizmo.SetInfo(gizmoInfo);

            if (m_SelectedEntities.size() > 1)
            {
                glm::vec3 pivot(0.0f);
                AABB sharedBounds(glm::vec3(0.0f), glm::vec3(1.0f));
                ComputeHostSharedGizmo(m_SelectedEntities, pivot, sharedBounds);
                m_Gizmo.BuildDrawList(glm::translate(glm::mat4(1.0f), pivot), sharedBounds);
                m_SceneRenderer->SetGizmoDrawList(m_Gizmo.GetDrawList());
            }
            else if (Entity entity = GetSelectedEntity(); entity.IsValid())
            {
                m_Gizmo.BuildDrawList(entity.GetTransform().world.GetMatrix(), ComputeHostEntityBounds(entity));
                m_SceneRenderer->SetGizmoDrawList(m_Gizmo.GetDrawList());
            }
            else
            {
                m_SceneRenderer->ClearGizmoDrawList();
            }
        }
        else
        {
            m_SceneRenderer->ClearGizmoDrawList();
        }

        FrameContext *frameContext = Renderer::GetCurrentFrameContext();
        m_SceneRenderer->Render(cameraToUse, frameContext, drawDebug, mainFramebuffer);
        if (frameContext)
        {
            ThumbnailGenerator::Get().ProcessFrame(frameContext);
        }
        m_RenderedToBackBuffer = (mainFramebuffer != nullptr);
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
        if (!scene || m_ActiveScene == scene)
            return;

        // Update active scene
        if (auto project = Project::GetActive())
        {
            scene->PreloadReferencedAssets();
        }

        // Clear references in all systems before changing active scene
        m_SceneRenderer->SetActiveScene(nullptr); // null will clear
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
    }

    bool EditorHostLayer::SceneNew()
    {
        SceneStop();

        m_CurrentSceneFilepath.clear();
        m_CurrentSceneHandle = AssetHandle(0);

        // Clear active scene first to release references in renderer
        SetActiveScene(nullptr);

        // Reset scenes - this should trigger destructor
        m_EditorScene.reset();
        m_ActiveScene.reset();

        // Unload unused assets (assets not referenced by anything else)
        if (m_ActiveProject)
        {
            AssetManager::GetInstance()->UnloadUnusedAssets();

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
        const AssetHandle sceneHandle = AssetManager::GetInstance()->GetAssetHandle(filepath);
        if (m_CurrentSceneHandle == sceneHandle && m_CurrentSceneHandle != AssetHandle(0))
        {
            LOG_WARN("Dismiss opening current scene {0}", filepath.generic_string());
            return false;
        }

        m_CurrentSceneHandle = sceneHandle;

        // Submit heavy I/O work to asset worker
        AssetWorker::SubmitJob([this, filepath, sceneHandle]()
        {
            AssetWorker::ReportStatus(std::format("Loading scene {}...", filepath.filename().string()), 0.5f);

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

                    // Reset old scene
                    m_EditorScene.reset();
                    m_ActiveScene.reset();

                    // Unload unused assets
                    if (m_ActiveProject)
                    {
                        AssetManager::GetInstance()->UnloadUnusedAssets();
                    }

                    // Copy and activate new scene
                    m_EditorScene = SceneManager::Copy(loadedScene);
                    m_EditorScene->handle = sceneHandle;
                    m_EditorScene->SetDirtyFlag(false);

                    SetActiveScene(m_EditorScene);

                    m_CurrentSceneFilepath = filepath;
                    m_CurrentSceneHandle = sceneHandle;

                    AssetWorker::ReportStatus("Ready", 0.0f);
                });
            }
            else
            {
                LOG_ASSERT(false, "Failed to load scene: {}", filepath.generic_string());
            }
        });

        return true;
    }

    bool EditorHostLayer::SceneSave()
    {
        // Save Prefab Scene
        if (m_IsInPrefabIsolationMode)
        {
            if (m_EditingPrefabHandle != AssetHandle(0))
            {
                // Get filepath to serialize
                const auto &filepath = AssetManager::GetInstance()->GetFilepath(m_EditingPrefabHandle);
                const auto &absPath = m_ActiveProject->GetProjectFilepath(filepath);

                if (std::filesystem::exists(absPath))
                {
                    return m_EditingPrefab->Serialize(absPath);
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
        if (path.extension() != ".ixscene")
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
                am->AssignAsset(sceneToSave->handle, sceneToSave);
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
        Ref<Scene> playScene = SceneManager::Copy(m_EditorScene);
        if (playScene)
        {
            SetActiveScene(playScene);
            m_ActiveScene->OnStart(ESceneState::Play);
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
        Ref<Scene> simScene = SceneManager::Copy(m_EditorScene);
        if (simScene)
        {
            SetActiveScene(simScene);
            m_ActiveScene->OnStart(ESceneState::Simulate);
        }
    }

    void EditorHostLayer::SceneStop()
    {
        if (m_EditorScene)
            m_EditorScene->OnStop();

        if (m_ActiveScene)
            m_ActiveScene->OnStop();

        SetActiveScene(m_EditorScene);
    }

    void EditorHostLayer::ScenePause()
    {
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
                if (Entity entity = GetSelectedEntity())
                {
                    auto &cam = m_EditorCamera;
                    auto &tr = entity.GetComponent<TransformComponent>();

                    glm::vec3 focusCenter = tr.world.translation;
                    glm::vec3 halfExtents = glm::abs(tr.world.scale) * 0.5f;

                    if (entity.HasComponent<StaticMeshComponent>())
                    {
                        if (const auto &smc = entity.GetComponent<StaticMeshComponent>();
                            smc.handle != AssetHandle(0))
                        {
                            if (auto mesh = AssetManager::GetInstance()->GetAsset<StaticMesh>(smc.handle))
                            {
                                const auto &[min, max] = smc.worldAABB;
                                focusCenter = (min + max) * 0.5f;
                                halfExtents = glm::abs(max - min) * 0.5f;
                            }
                        }
                    }
                    else if (entity.HasComponent<SkeletalMeshComponent>())
                    {
                        if (const auto &smc = entity.GetComponent<SkeletalMeshComponent>();
                            smc.handle != AssetHandle(0))
                        {
                            if (auto mesh = AssetManager::GetInstance()->GetAsset<SkeletalMesh>(smc.handle))
                            {
                                const auto &[min, max] = smc.worldAABB;
                                focusCenter = (min + max) * 0.5f;
                                halfExtents = glm::abs(max - min) * 0.5f;
                            }
                        }
                    }
                    else if (entity.HasComponent<TerrainComponent>())
                    {
                        const auto &tc = entity.GetComponent<TerrainComponent>();

                        auto minPos = glm::vec3(std::numeric_limits<float>::max());
                        auto maxPos = glm::vec3(std::numeric_limits<float>::min());

                        for (size_t idx = 0; idx < tc.chunks.size(); ++idx)
                        {
                            auto &chunk = tc.chunks[idx];
                            if (!chunk.primitive || !chunk.primitive->vertexBuffer || !chunk.primitive->indexBuffer)
                            {
                                continue;
                            }

                            auto [min, max] = chunk.bounds.Transform(tr.world.GetMatrix());
                            minPos = glm::min(minPos, min);
                            maxPos = glm::max(maxPos, max);
                        }

                        focusCenter = (minPos + maxPos) * 0.5f;
                        halfExtents = glm::abs(maxPos - minPos) * 0.5f;
                    }

                    const float radius = glm::max(halfExtents.x, glm::max(halfExtents.y, halfExtents.z));
                    const float fov = glm::radians(cam.fov);
                    float distance = radius / std::tan(fov * 0.5f);

                    cam.FocusTarget(focusCenter, distance);
                }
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

            if (event.GetButton() == Mouse::ButtonLeft)
            {
                auto scene = GetActiveScene();

                // Picking is disabled while playing scene
                if (!scene || SceneGetState() == static_cast<int>(ESceneState::Play))
                    return false;

                auto *imguiLayer = Application::GetInstance()->GetImGuiLayer();
                if (imguiLayer && imguiLayer->WantCaptureMouse())
                    return false;

                if (m_IsGizmoManipulating || m_IsGizmoBeingUse)
                    return false;

                // Don't pick if right or middle mouse button is pressed (orbit/pan)
                if (InputSystem::IsMouseButtonPressed(Mouse::ButtonRight) || InputSystem::IsMouseButtonPressed(Mouse::ButtonMiddle))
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

            // Any explicit deselection returns to the safe picking mode.
            SetGizmoOperation(static_cast<int>(GizmoOperation::NONE));

            if (m_EntitySelectedCallback)
                m_EntitySelectedCallback(static_cast<uint64_t>(uuid), true);
        }
    }

    void EditorHostLayer::ClearSelectionFromViewport()
    {
        m_SelectedEntities.clear();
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
        m_IsGizmoManipulating = false;
        m_IsGizmoBeingUse = false;

        // Managed synchronization must not change the user's active tool.
        // The stored operation is restored by ApplyGizmoOperation when the
        // next entity is selected.
        if (m_SceneRenderer)
            m_SceneRenderer->ClearSelectedEntities();
    }

    void EditorHostLayer::SyncSelectedEntities(const uint64_t *uuids, uint32_t count)
    {
        m_SelectedEntities.clear();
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
        if (!m_ActiveProject)
            return false;

        if (m_IsInPrefabIsolationMode)
        {
            // ExitPrefabIsolation(true);
        }

        // Stop scene before saving
        if (m_EditorScene)
            m_EditorScene->OnStop();

        if (m_ActiveScene)
            m_ActiveScene->OnStop();

        // Save Project
        ProjectSave();

        if (m_SceneRenderer)
            m_SceneRenderer->SetActiveScene(nullptr);
        m_SelectedEntities.clear();
        m_EditingPrefab.reset();
        m_MainSceneBeforeIsolation.reset();

        SetActiveScene(nullptr);

        m_EditorScene.reset();
        m_ActiveScene.reset();

        if (auto *am = AssetManager::GetInstance())
            am->Reset();

        // Reset everything
        m_ActiveProject.reset();
        Project::CloseActive();

        m_CurrentProjectFilepath.clear();
        m_MainSceneBeforeIsolation.reset();
        m_EditingPrefab.reset();
        m_IsInPrefabIsolationMode = false;
        m_CurrentSceneFilepath.clear();

        m_EditingPrefabHandle = AssetHandle(0);
        m_CurrentSceneHandle = AssetHandle(0);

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
            if (Ref<Scene> activeScene = AssetManager::GetInstance()->GetAssetImmediate<Scene>(defaultSceneHandle))
            {
                m_EditorScene = SceneManager::Copy(activeScene);
                m_EditorScene->handle = activeScene->handle;
                m_EditorScene->SetDirtyFlag(false);
                SetActiveScene(m_EditorScene);

                const auto &[assetFilepath, assetType] = AssetManager::GetInstance()->GetMetaData(defaultSceneHandle);

                m_CurrentSceneFilepath = m_ActiveProject->GetProjectFilepath(assetFilepath);
                m_CurrentSceneHandle = activeScene->handle;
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
        gizmoInfo.viewportHovered = !m_IsCameraNavigating && gizmoInfo.viewRect.Contains(gizmoInfo.mousePos);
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

        const bool gizmoEnabled = m_GizmoOperation != GizmoOperation::NONE && !m_SelectedEntities.empty();

        static std::unordered_map<UUID, TransformComponent> initialTransforms;
        static glm::vec3 initialPivot(0.0f);
        static AABB initialSharedBounds(glm::vec3(0.0f), glm::vec3(1.0f));

        const bool isPlayOrSimulate = m_ActiveScene->GetState() == ESceneState::Play || m_ActiveScene->GetState() == ESceneState::Simulate;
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
                    BumpSceneRevision();
                }
            }

        }
        else
        {
            m_IsGizmoManipulating = false;
            m_IsGizmoBeingUse = false;
        }
    }

    void EditorHostLayer::SetNavigationMode(int mode)
    {
        m_EditorCamera.SetNavigationMode(static_cast<EditorCamera::NavigationMode>(mode));
        m_EditorCamera.UpdateView();
        m_EditorCamera.UpdateProjection(m_Width, m_Height);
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

        const auto &tr = selected.GetComponent<TransformComponent>();
        const glm::vec3 worldPos = tr.world.translation;
        const AABB localBounds = ComputeHostEntityBounds(selected);
        const glm::vec3 worldExtent = localBounds.GetSize() * glm::max(tr.world.scale, glm::vec3(0.01f));
        const float radius = glm::length(worldExtent) * 0.5f;
        m_EditorCamera.FocusTarget(worldPos, glm::clamp(radius * 2.5f, 3.0f, 120.0f));
        return true;
    }

    void EditorHostLayer::SetCameraViewPreset(int preset)
    {
        m_EditorCamera.SetViewPreset(static_cast<EditorCamera::EditorViewPreset>(preset));
        m_EditorCamera.UpdateView();
        m_EditorCamera.UpdateProjection(m_Width, m_Height);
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
                m_EditorCamera.UpdateProjection(m_Width, m_Height);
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
            m_EditorCamera.UpdateProjection(m_Width, m_Height);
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
            if (j.contains("shadowQuality")) rs.shadowQuality = static_cast<ShadowMapQuality>(std::clamp(j["shadowQuality"].get<int>(), 0, 3));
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
            return true;
        }
        catch (...)
        {
            return false;
        }
    }

    std::string EditorHostLayer::GetRendererStatsJson() const
    {
        if (!m_SceneRenderer)
            return "{}";

        const auto &timings = m_SceneRenderer->GetLastGPUTimingsMs();
        const auto &stats = Renderer::Stats;

        nlohmann::json gpuTimingsJson = nlohmann::json::array();
        double totalGpuMs = 0.0;
        for (const auto &[name, ms] : timings)
        {
            gpuTimingsJson.push_back({ { "name", name }, { "ms", ms } });
            totalGpuMs += ms;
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

        nlohmann::json j = {
            { "totalGpuMs", totalGpuMs },
            { "drawCalls", stats.drawCallCount },
            { "shadowDrawCalls", stats.shadowDrawCallCount },
            { "staticMeshes", stats.staticMeshCount },
            { "skeletalMeshes", stats.skeletalMeshCount },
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
}
