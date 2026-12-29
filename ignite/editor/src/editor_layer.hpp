//Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef EDITOR_LAYER_HPP
#define EDITOR_LAYER_HPP

#include "ignite/core/layer.hpp"
#include "ignite/asset/asset_manager.hpp"
#include "ignite/project/project.hpp"
#include "ignite/project/game_packager.hpp"
#include "ignite/core/input/event.hpp"
#include "ignite/core/input/mouse_event.hpp"
#include "ignite/core/input/app_event.hpp"
#include "ignite/core/input/key_event.hpp"

#include "ignite/core/signal_bus.hpp"
#include "ignite/core/signals/signals.hpp"
#include "ignite/core/signals/asset_signal.hpp"

#include "ignite/core/application.hpp"
#include "ignite/graphics/texture.hpp"
#include "ignite/graphics/renderer.hpp"

#include "ignite/graphics/renderer/scene_renderer.hpp"
#include "ignite/graphics/renderer/asset_scene_renderer.hpp"
#include "panels/inspector/inspector_context.hpp"


#include <atomic>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <unordered_set>

namespace ignite
{
    class GIBaker;
    class ShaderFactory;
    class ScenePanel;
    class AssetImporterPanel;
    class AssetEditorPanel;
    class ContentBrowserPanel;
    class InspectorPanel;

    class EditorLayer final : public Layer
    {
        friend class ScenePanel;
        friend class AssetImporterPanel;
        friend class InspectorPanel;
        friend class AssetEditorPanel;
        friend class ContentBrowserPanel;

    private:
        struct EditorState
        {
            bool debugMode = false;
            bool developerMode = false;
            bool multiSelect = false;
            bool settingsWindow = false;
            bool imguiDemoWindow = false;
            bool uiShowcaseWindow = false;
            bool popupNewProjectModal = false;
            bool assetRegistryWindow = false;
            bool takeScreenshot = false;
            bool gameplayViewportWindow = false;
            bool sceneRendererWindow = false;
            bool consoleWindow = true;
            bool networkWindow = false;
            bool giBakeModal = false;

            const int STABLE_RESIZE_FRAME = 6;

            int editorResizingFrame = 0;
            int gameplayResizingFrame = 0;
            int editorPlayResizingFrame = 0;
            bool editorResizing = false;
            bool gameplayResizing = false;
            bool editorPlayResizing = false;

            bool editorRequestToResize = false;
            bool gameplayRequestToResize = false;
            bool isLoading = false;

            uint32_t hoveredEntity = static_cast<uint32_t>(-1);
            ProjectInfo projectCreateInfo;

            nri::FillMode rasterFillMode = nri::FillMode::SOLID;
            nri::CullMode rasterCullMode = nri::CullMode::FRONT;
        };

    public:
        explicit EditorLayer(const std::string &name);
        virtual ~EditorLayer() override;

        virtual void OnAttach() override;
        virtual void OnDetach() override;
        virtual void OnUpdate(float deltaTime) override;
        virtual void OnEvent(Event &e) override;

        bool OnKeyPressedEvent(KeyPressedEvent &event);
        bool OnWindowCloseEvent(WindowCloseEvent &event);

        virtual void OnRender(RenderTarget *framebuffer) override;
        virtual void OnGuiRender() override;

        void OnScenePlay();
        void OnSceneStop();
        void OnSceneSimulate();
        void NewScene();
        void SaveScene();
        void SaveSceneAs();
        void SaveScene(const std::filesystem::path &filepath);
        void OpenScene();
        void OpenScene(const std::filesystem::path &filepath);

        void SaveProject();
        void OpenProject();
        void CloseProject();
        void OpenProject(const std::filesystem::path &filepath);

        void SetActiveScene(const Ref<Scene> &scene);
        void SyncActiveSceneFromProject();

        void EnterPrefabIsolation(AssetHandle prefabHandle);
        void ExitPrefabIsolation(bool save = true);

        bool IsInPrefabIsolation() const { return m_InPrefabIsolationMode; }
        [[nodiscard]] Ref<Prefab> GetEditingPrefab() const { return m_EditingPrefab; }
        [[nodiscard]] AssetHandle GetEditingPrefabHandle() const { return m_EditingPrefabHandle; }

        static EditorLayer *GetInstance() { return s_Instance; }

        [[nodiscard]] Ref<Scene> GetActiveScene() const { return m_ActiveScene; }
        [[nodiscard]] Ref<Project> GetActiveProject() const { return m_ActiveProject; }

        SceneRenderer *GetSceneRenderer() { return m_SceneRenderer.get(); }
        ScenePanel *GetScenePanel() { return m_ScenePanel; }
        AssetEditorPanel *GetAssetEditorPanel() { return m_AssetEditorPanel; }
        ICamera *GetEditorPlayCamera() { return &m_EditorPlayCamera; }
        uint32_t GetActiveDockspaceID() const { return m_ActiveEditorDockspaceId; }

        // Contextual Multi-Inspector (up to 10 instances)
        void QueueAddInspectorPanel();
        void UnregisterInspectorPanel(InspectorPanel *panel);
        uint32_t GetOpenInspectorCount() const;
        bool HasFocusedInspectorPanel() const;
        bool IsAnyInspectorInteractingWithAsset(AssetHandle handle) const;
        bool IsAnyInspectorShowingAsset(AssetHandle handle) const;
        void SetActiveInspectorEntity(UUID entityUUID);
        void SetActiveInspectorAsset(AssetHandle assetHandle);
        void ClearActiveInspectorTargetIfAsset(AssetHandle assetHandle);
        const InspectorTarget &GetActiveInspectorTarget() const { return m_ActiveInspectorTarget; }

        void RevealAssetInContentBrowser(AssetHandle handle);

        EditorState &GetState() { return m_State; }

        void RefreshContentBrowsers();

        void SetStatusText(const std::string_view text) { m_StatusText = text; }
        void SetLoadingProgress(const float progress) { m_LoadingProgress = progress; }

    private:
        static void OnSceneSaveFileSelected(void *userData, const char *const *filelist, int filter);
        static void OnSceneOpenFileSelected(void *userData, const char *const *filelist, int filter);

        static void OnProjectSaveFileSelected(void *userData, const char *const *filelist, int filter);
        static void OnProjectOpenFileSelected(void *userData, const char *const *filelist, int filter);

        static void OnScreenshotSaveFileSelected(void *userData, const char *const *filelist, int filter);
        static void OnProjectFolderSelected(void *userData, const char *const *filelist, int filter);
        void StartPackageGame(PackageTargetPlatform targetPlatform, bool packAssets, bool androidBuildNative, bool androidBuildApk);

        struct PackageProgressState
        {
            std::mutex mutex;
            std::atomic<bool> active{ false };
            std::atomic<bool> finished{ false };
            std::atomic<bool> editorAlive{ true };
            std::string statusText;
            float progress = 0.0f;
            std::vector<std::pair<PackageLogLevel, std::string>> pendingLogs;
            PackageBuildResult result;
        };
        std::shared_ptr<PackageProgressState> m_PackageState;

        void SerializeEditorState();
        void DeserializeEditorState();

        void OnOpenProject();

        void OnFileImport(const FileImportPayload &payload);
        void AddContentBrowserPanel();
        void AddInspectorPanel();
        void ReloadContentBrowserPanels() const;
        uint32_t GetOpenContentBrowserCount() const;

        void UIProjectCreation();
        void UISettings();
        void UISceneRenderer();

        void ProcessCameraViewportResize(ICamera *camera, const glm::uvec2 &desiredSize, bool &isResizing, int &resizingFrame, bool &requestToResize) const;

        ScenePanel *m_ScenePanel;
        AssetImporterPanel *m_AssetImporterPanel;
        ContentBrowserPanel *m_ContentBrowserPanel;
        AssetEditorPanel *m_AssetEditorPanel;
        std::vector<ContentBrowserPanel *> m_ContentBrowserPanels;
        std::vector<InspectorPanel *> m_InspectorPanels;

        Ref<SceneRenderer> m_SceneRenderer;
        Scope<GIBaker> m_GIBaker;
        bool m_WasGIBaking = false;
        bool m_BakeReflectionProbesAfterGI = false;

        Ref<Scene> m_ActiveScene;
        Ref<Scene> m_EditorScene;
        Ref<Scene> m_MainSceneBeforeIsolation;
        Ref<Prefab> m_EditingPrefab;
        AssetHandle m_EditingPrefabHandle = AssetHandle(0);
        bool m_InPrefabIsolationMode = false;
        Ref<Project> m_ActiveProject;
        EditorState m_State;

        ICamera m_EditorPlayCamera;

        std::filesystem::path m_CurrentSceneFilePath;
    	std::filesystem::path m_CurrentProjectFilepath;

        glm::vec2 m_CurrentFramebufferSize;

        AssetHandle m_CurrentSceneHandle = AssetHandle(0);

        uint32_t m_PendingContentBrowserPanelsToAdd = 0;
        std::unordered_set<ContentBrowserPanel *> m_ContentBrowserPanelsPendingRemoval;
        uint32_t m_NextContentBrowserPanelId = 1;

        uint32_t m_PendingInspectorPanelsToAdd = 0;
        std::unordered_set<InspectorPanel *> m_InspectorPanelsPendingRemoval;
        uint32_t m_NextInspectorPanelId = 1;
        InspectorTarget m_ActiveInspectorTarget;

        uint32_t m_ActiveEditorDockspaceId = 0;

        SignalToken m_FileImportSignalToken = kInvalidSignalToken;
        SignalToken m_AssetChangeSignalToken = kInvalidSignalToken;
        AssetManager::GCRootProviderToken m_GCRootProviderToken = 0;
        bool m_SyncingPrefabFromSignal = false;

        std::string m_StatusText;
        float m_LoadingProgress = 0.0f;
        bool m_LoadingSceneAssets = false;
        bool m_CachedAllSceneAssetsReady = false;
        Scene *m_LastAssetProgressScene = nullptr;
        uint32_t m_AssetProgressCheckCounter = 0;
        float m_FixedAccumulator = 0.0f;
        bool m_PendingSceneThumbnailCapture = false;
        int m_SceneThumbnailWaitFrames = 0;

        static EditorLayer *s_Instance;

        friend class ScenePanel;
        friend class AssetImporterPanel;
        friend class InspectorPanel;
    };
}

#endif
