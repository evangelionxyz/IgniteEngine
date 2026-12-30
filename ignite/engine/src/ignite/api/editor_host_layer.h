// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_EDITOR_HOST_LAYER_H
#define IGN_EDITOR_HOST_LAYER_H

#include "ignite/core/layer.hpp"
#include "ignite/scene/editor_camera.hpp"
#include "ignite/animation/animator/animator_controller.hpp"
#include "ignite/scene/entity.hpp"

#include "ignite/graphics/gizmo/gizmo.hpp"
#include "ignite/graphics/gizmo/component_gizmo.hpp"
#include "ignite/graphics/gizmo/mesh_snap.hpp"
#include "ignite/graphics/gi/gi_baker.hpp"
#include "ignite/graphics/renderer/asset_scene_renderer.hpp"
#include "ignite/graphics/texture.hpp"
#include "ignite/core/device/device_manager.hpp"
#include "engine_api.h"

#include <unordered_map>

namespace ignite
{
    class Scene;
    class SceneRenderer;
    class AssetSceneRenderer;
    class RenderTarget;
    class RmlUiPreviewSession;

    struct HostedAssetEditor
    {
        AssetHandle handle = AssetHandle(0);
        AssetType type = AssetType::Invalid;
        Ref<Asset> asset;
        AssetMetaData metadata;
        bool active = true;

        Ref<AssetSceneRenderer> previewRenderer;
        EditorCamera previewCamera{ "AssetPreviewCamera" };
        Ref<RenderTarget> sceneRT;
        Ref<RenderTarget> uiRT;
        uint32_t auxSurfaceId = 0;
        uint32_t previewWidth = 512;
        uint32_t previewHeight = 512;
        int previewMeshType = 0;
        bool wireframe = false;
        int forcedLod = -1;

        float animTime = 0.0f;
        bool animPlaying = false;
        float animSpeed = 1.0f;
        bool animLoop = true;

        // Live AnimatorController / SkeletalMesh preview state (non-dirtying)
        AnimatorControllerRuntime previewAnimRuntime{};
        AssetHandle previewLastAnimatorHandle = AssetHandle(0);
        AssetHandle previewSkeletalMeshHandle = AssetHandle(0);
        std::string previewOverrideState;
        int previewOverrideTransitionIdx = -1;
        float previewTransitionTimer = 0.0f;
        std::unordered_map<std::string, AnimParam> previewParamOverrides;

        TextureCreateInfo texCreateInfo{};
        bool texCreateInfoInit = false;
        bool dirty = false;
        bool previewInScene = false;
        bool widgetInteractive = true;
        bool widgetDebugger = false;
        bool previewRightDown = false;
        bool previewMiddleDown = false;
        AssetSceneRenderer::PreviewBoundsInfo previewBounds{};
    };

    struct PhysicsGrabState
    {
        bool active = false;
        UUID entityUUID = UUID(0);
        glm::vec3 localGrabPoint = glm::vec3(0.0f);
        float grabDistance = 3.0f;
        glm::vec3 targetWorldPoint = glm::vec3(0.0f);
        glm::vec3 currentGrabWorldPoint = glm::vec3(0.0f);
    };

    class EditorHostLayer : public Layer
    {
    public:
        EditorHostLayer(uint32_t width, uint32_t height);

        void OnAttach() override;
        void OnDetach() override;
        void Resize(uint32_t width, uint32_t height);
        void ResizeCamera(uint32_t width, uint32_t height);
        void OnUpdate(float deltaTime) override;
        void OnRender(RenderTarget *mainFramebuffer) override;
        void OnGuiRender() override;
        bool DidRenderToBackBuffer() const override { return m_RenderedToBackBuffer; }

        // Scene Management
        void SetActiveScene(const Ref<Scene> &scene);
        bool SceneNew();
        bool SceneOpen(const std::filesystem::path &filepath);
        bool SceneSave();
        bool SceneSave(const std::filesystem::path &filepath);
        AssetHandle GetCurrentSceneHandle() const { return m_CurrentSceneHandle; }
        AssetHandle GetActiveSceneHandle() const;
        const std::filesystem::path &GetCurrentSceneFilePath() const { return m_CurrentSceneFilepath; }
        bool IsCurrentSceneSaved() const;
        bool IsSceneDirty() const;
        std::string GetDirtyAssetsJson() const;
        bool SaveDirtyAssets(const uint64_t *handles, uint32_t count, bool saveScene, bool saveProject);
        bool DiscardDirtyAssets(const uint64_t *handles, uint32_t count, bool discardScene, bool discardProject);

        void ScenePlay();
        void SceneSimulate();
        void SceneStop();
        void ScenePause();
        void SceneStepFrame(int frames);
        int SceneGetState();
        void SetPieEjected(bool ejected);
        bool IsPieEjected() const { return m_PieEjected; }
        Ref<Scene> GetActiveScene();

        void OnEvent(Event &e) override;
        void SetNavigationMode(int mode);
        int GetNavigationMode() const;
        EditorCamera &GetEditorCamera() { return m_EditorCamera; }
        bool IsGizmoBeingUsed() const { return m_IsGizmoManipulating || m_IsGizmoBeingUse || m_Gizmo.IsManipulating() || m_Gizmo.IsHovered() || m_ComponentGizmo.IsManipulating() || m_ComponentGizmo.IsHovered() || m_MeshSnapTool.IsManipulating() || m_MeshSnapTool.IsHovered() || m_PhysicsGrab.active; }
        const Gizmo::GizmoOverlayInfo &GetActiveGizmoOverlay() const { return m_ActiveOverlayInfo; }
        void SetVertexSnapEnabled(bool enabled) { m_MeshSnapTool.SetEnabled(enabled); }
        bool GetVertexSnapEnabled() const { return m_MeshSnapTool.IsEnabled(); }
        void SetVertexSnapTempKey(bool held) { m_MeshSnapTool.SetTempKeyHeld(held); }
        bool IsPhysicsGrabActive() const { return m_PhysicsGrab.active; }
        bool CaptureEditorViewportScreenshot(const std::filesystem::path &outPath);

        static uint64_t GetSceneRevision();
        static void BumpSceneRevision();

        UUID PickEntity(float mouseX, float mouseY, uint32_t viewportWidth, uint32_t viewportHeight, bool isDoubleClick = false, bool isShiftDown = false);
        // Viewport-originated selection changes notify the managed UI.
        void SelectSingleEntityFromViewport(UUID uuid);
        void AddEntityToSelectionFromViewport(UUID uuid);
        void DeselectEntityFromViewport(UUID uuid);
        void ClearSelectionFromViewport();

        // Managed hierarchy synchronization is silent and never emits callbacks.
        void SyncSingleSelection(UUID uuid);
        void SyncSelectedEntities(const uint64_t *uuids, uint32_t count);
        void SyncClearSelection();
        /// Enables host-managed selection without disabling injected viewport input.
        void SetExternalSelectionManaged(bool enabled) { m_ExternalSelectionManaged = enabled; }
        bool IsEntitySelected(UUID uuid) const;
        uint32_t GetSelectedEntities(uint64_t *outUuids, uint32_t maxCount) const;
        uint32_t GetSelectedEntityCount() const;

        void SetMultiSelect(bool multiSelect) { m_MultiSelect = multiSelect; }
        bool IsMultiSelect() const { return m_MultiSelect; }

        /// Returns the active selected entity, falling back to any surviving selection.
        Entity GetSelectedEntity()
        {
            const auto it = m_SelectedEntities.find(m_PrimarySelectedEntity);
            return it != m_SelectedEntities.end() ? it->second : (m_SelectedEntities.empty() ? Entity{} : m_SelectedEntities.begin()->second);
        }
        /// Returns the active selected UUID, falling back to any surviving selection.
        UUID GetSelectedEntityUUID()
        {
            const auto it = m_SelectedEntities.find(m_PrimarySelectedEntity);
            return it != m_SelectedEntities.end() ? it->first : (m_SelectedEntities.empty() ? UUID(0) : m_SelectedEntities.begin()->first);
        }

        using EntitySelectedCallback = void (*)(uint64_t uuid, bool isMultiSelect);
        void SetEntitySelectedCallback(EntitySelectedCallback callback) { m_EntitySelectedCallback = callback; }

        // Gizmo & Snapping
        void SetGizmoOperation(int op);
        int GetGizmoOperation() const;
        void CycleGizmoOperation();
        void SetGizmoMode(int mode);
        int GetGizmoMode() const;
        void SetSnapEnabled(bool enabled);
        bool GetSnapEnabled() const;
        void SetSnapValue(int op, float value);
        float GetSnapValue(int op) const;
        void SetViewportDpiScale(float dpiScale);
        float GetViewportDpiScale() const { return m_ViewportDpiScale; }
        void SetGameViewportDpiScale(float dpiScale);
        float GetGameViewportDpiScale() const { return m_GameViewportDpiScale; }

        using GizmoOperationChangedCallback = void (*)(int op);
        void SetGizmoOperationChangedCallback(GizmoOperationChangedCallback callback) { m_GizmoOperationChangedCallback = callback; }

        // Project
        bool ProjectSave();
        bool ProjectClose();
        bool LoadGameSettings();
        bool SaveGameSettings();
        Ref<SceneRenderer> GetSceneRenderer() const { return m_SceneRenderer; }

        void OnOpenProject();
        void OnOpenProjectWithScene(
            const Ref<Project> &project,
            const Ref<Scene> &preloadedScene,
            const std::filesystem::path &scenePath,
            AssetHandle sceneHandle);

        // M3 Camera / Game Viewport Extensions
        bool FocusSelectedEntity();
        void SetCameraViewPreset(int preset);
        std::string GetCameraSettingsJson() const;
        bool SetCameraSettingsJson(const char *jsonStr);
        bool GetCameraSettings(IgniteCameraSettings *outSettings) const;
        bool SetCameraSettings(const IgniteCameraSettings *settings);
        bool ResetCameraSettings();
        void SetUseGameCamera(bool enabled) { m_UseGameCamera = enabled; }
        bool GetUseGameCamera() const { return m_UseGameCamera; }
        void SetGameViewportActive(bool active);
        void ResizeGameViewport(uint32_t width, uint32_t height);
        void ResizeGameViewportCamera(uint32_t width, uint32_t height);
        uint32_t GetGameViewportWidth() const { return m_GameWidth; }
        uint32_t GetGameViewportHeight() const { return m_GameHeight; }

        // M4 Render Settings, Stats & GI Extensions
        std::string GetRenderSettingsJson() const;
        bool SetRenderSettingsJson(const char *jsonStr);
        bool GetRenderSettings(IgniteRenderSettings *outSettings) const;
        bool SetRenderSettings(const IgniteRenderSettings *settings);
        bool GetSCGISettings(IgniteSCGISettings *outSettings) const;
        bool SetSCGISettings(const IgniteSCGISettings *settings);
        bool GetVGeomSettings(IgniteVGeomSettings *outSettings) const;
        bool SetVGeomSettings(const IgniteVGeomSettings *settings);
        int GetRenderMode() const;
        bool SetRenderMode(int renderMode);
        int GetDebugShadowMode() const;
        bool SetDebugShadowMode(int debugShadow);
        std::string GetRendererStatsJson() const;
        bool GetRendererStats(IgniteRenderStats *outStats) const;
        bool StartGIBake();
        bool BakeReflectionProbes();
        bool ClearGIBakedData();
        void CancelGIBake();
        std::string GetGIStatusJson() const;
        bool GetGIStatus(IgniteGIStatus *outStatus) const;
        std::string GetEngineStatusJson() const;
        bool GetEngineStatus(IgniteEngineStatus *outStatus) const;

        // Prefab Isolation Editing
        bool EnterPrefabIsolation(uint64_t prefabHandle);
        bool ExitPrefabIsolation(bool save);
        bool IsInPrefabIsolation() const { return m_IsInPrefabIsolationMode; }
        std::string GetPrefabIsolationJson() const;
        bool GetPrefabIsolation(IgnitePrefabIsolation *outInfo) const;

        // M8/M9 Hosted Asset Editors
        bool OpenAssetEditor(uint64_t handle);
        bool CloseAssetEditor(uint64_t handle, bool save);
        bool SaveAssetEditor(uint64_t handle);
        void NotifyAssetExternallyModified(uint64_t handle, bool savedToDisk);
        void SetAssetEditorActive(uint64_t handle, bool active);
        void SetEditorViewportActive(bool active);
        std::string GetAssetEditorStateJson(uint64_t handle);
        std::string GetAssetEditorAnimationTracksJson(uint64_t handle);
        bool SetAssetEditorStateJson(uint64_t handle, const char *jsonStr);
        bool AssetEditorAction(uint64_t handle, const char *action, const char *payloadJson);
        bool UndoAssetEditor(uint64_t handle);
        bool RedoAssetEditor(uint64_t handle);
        std::string GetAssetEditorUndoInfoJson(uint64_t handle) const;
        void ResizeAssetEditorPreview(uint64_t handle, uint32_t width, uint32_t height);
        bool GetAssetEditorPreviewSurfaceInfo(uint64_t handle, DeviceManager::SharedSurfaceInfo &outInfo) const;
        void HandleAssetEditorPreviewInput(uint64_t handle, int eventType, float x, float y, float dx, float dy, int buttons);

        // RmlUi Live Studio Session (aux surface id = 2)
        bool UIStudioOpen();
        void UIStudioClose();
        void UIStudioSetActive(bool active);
        void UIStudioSetSources(const char *rml, const char *rcss, const char *baseDir, const char *docPath);
        void UIStudioSetSettingsJson(const char *jsonStr);
        bool UIStudioGetSharedSurfaceInfo(DeviceManager::SharedSurfaceInfo &outInfo) const;
        void UIStudioInjectMouseMove(float x, float y, bool hovered);
        bool UIStudioInjectMouseButton(int rmlBtn, bool isDown, float x, float y);
        bool UIStudioInjectMouseWheel(float dx, float dy);
        std::string UIStudioPickElementJson(float x, float y);
        std::string UIStudioGetDomTreeJson() const;
        std::string UIStudioGetDiagnosticsJson() const;
        void UIStudioClearDiagnostics();
        std::string UIStudioGetMockBindingsJson() const;
        void UIStudioSetMockValueJson(const char *jsonStr);

    private:

        void DrawGizmo();
        void SanitizeSelection();
        void InitHostedPreview(HostedAssetEditor &ed);
        std::string SerializeHostedAssetJson(HostedAssetEditor &ed) const;
        bool ApplyHostedAssetJson(HostedAssetEditor &ed, const std::string &jsonStr, bool pushUndo = true);
        void UpdateHostGizmo();
        void UpdatePhysicsGrab(float deltaTime);
        void ApplyGizmoOperation();
        Entity ApplySingleSelection(Entity entity);

    private:
        // Project
        Ref<Project> m_ActiveProject;
        std::filesystem::path m_CurrentProjectFilepath;
        AssetHandle m_CurrentProjectAssetHandle = AssetHandle(0);

        // Scenes
        Ref<Scene> m_EditorScene;
        Ref<Scene> m_ActiveScene;
        Ref<Scene> m_MainSceneBeforeIsolation;

        Ref<SceneRenderer> m_SceneRenderer;
        std::filesystem::path m_CurrentSceneFilepath;
        AssetHandle m_CurrentSceneHandle = AssetHandle(0);

        // Prefab
        Ref<Prefab> m_EditingPrefab;
        AssetHandle m_EditingPrefabHandle = AssetHandle(0);
        bool m_IsInPrefabIsolationMode = false;

        std::unordered_map<UUID, Entity> m_SelectedEntities;
        UUID m_PrimarySelectedEntity = UUID(0);
        bool m_ExternalSelectionManaged = false;

        // Camera & Gizmo
        EditorCamera m_EditorCamera;
        EditorCamera m_EditorPlayCamera;
        bool m_UseGameCamera = true;
        bool m_EditorViewportActive = true;
        bool m_GameViewportActive = false;
        bool m_PieEjected = false;
        float m_FixedUpdateAccumulator = 0.0f;
        uint32_t m_GameWidth = 640;
        uint32_t m_GameHeight = 360;
        uint32_t m_GameCameraWidth = 640;
        uint32_t m_GameCameraHeight = 360;
        uint32_t m_LastAppliedGameRTWidth = 0;
        uint32_t m_LastAppliedGameRTHeight = 0;
        uint32_t m_Width = 1280;
        uint32_t m_Height = 720;
        uint32_t m_CameraWidth = 1280;
        uint32_t m_CameraHeight = 720;
        uint32_t m_LastAppliedRTWidth = 0;
        uint32_t m_LastAppliedRTHeight = 0;
        float m_LastAppliedRenderScale = -1.0f;
        float m_ViewportDpiScale = 1.0f;
        float m_GameViewportDpiScale = 1.0f;
        bool m_ResizePending = false;
        int m_ResizeStableFrames = 0;

        Gizmo m_Gizmo;
        ComponentGizmo m_ComponentGizmo;
        MeshSnapTool m_MeshSnapTool;
        GizmoDrawList m_CombinedGizmoDrawList;
        Gizmo::GizmoOverlayInfo m_ActiveOverlayInfo;
        PhysicsGrabState m_PhysicsGrab;
        bool m_PrevPhysicsGrabMouseDown = false;
        GizmoOperation m_GizmoOperation = GizmoOperation::NONE;
        bool m_SnapEnabled = true;
        bool m_IsGizmoManipulating = false;
        bool m_IsGizmoBeingUse = false;
        bool m_IsCameraNavigating = false;
        std::array<float, 3> m_SnapValues = { 0.5f, 15.0f, 0.25f };
        float m_PanningSnapValue = 0.0025f;

        EntitySelectedCallback m_EntitySelectedCallback = nullptr;
        GizmoOperationChangedCallback m_GizmoOperationChangedCallback = nullptr;
        std::chrono::steady_clock::time_point m_LastClickTime{};
        glm::ivec2 m_LastClickPos{ 0, 0 };
        bool m_MultiSelect = false;
        bool m_RenderedToBackBuffer = false;

        // M4 GI Baking
        GIBaker m_GIBaker;
        std::string m_LastGIError;
        bool m_PendingSceneThumbnailCapture = false;
        int m_SceneThumbnailWaitFrames = 0;

        // M8/M9 Hosted Asset Editors
        std::unordered_map<uint64_t, HostedAssetEditor> m_HostedAssetEditors;
        uint32_t m_NextAssetAuxSurfaceId = 100;
        uint64_t m_GCRootProviderToken = 0;

        // RmlUi Live Studio
        std::unique_ptr<RmlUiPreviewSession> m_UiStudioSession;
        bool m_UiStudioActive = false;
    };
}

#endif
