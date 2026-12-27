// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_AGENT_CONTROLLER_HPP
#define IGN_AGENT_CONTROLLER_HPP

#include "ignite/core/base.hpp"
#include "ignite/core/types.hpp"

#include <nlohmann/json.hpp>
#include <atomic>
#include <filesystem>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <queue>
#include <string>
#include <thread>
#include <vector>

namespace ignite
{
    class Scene;
    class Project;
    class SceneRenderer;
    class ICamera;
    class GIBaker;
    struct ApplicationCommandLineArgs;

    struct IGN_API AgentExecutionContext
    {
        Scene *scene = nullptr;
        Project *project = nullptr;
        SceneRenderer *sceneRenderer = nullptr;
        GIBaker *giBaker = nullptr;
        ICamera *camera = nullptr;

        std::function<void(const Ref<Scene> &)> onSceneReplaced;
        std::function<void()> onPlay;
        std::function<void()> onStop;
        std::function<void()> onSimulate;

        // Extended Editor Host Hooks (optional — populated by EditorHostLayer & EditorLayer)
        std::function<bool(const std::string &)> onOpenProject;
        std::function<void(const std::vector<uint64_t> &, bool)> onSelectEntities;
        std::function<std::vector<uint64_t>()> onGetSelection;
        std::function<uint64_t(float, float, bool, bool)> onPickEntity;
        std::function<void(int, int, int, int)> onSetGizmo; // op, mode, snapEnabled, vertexSnapEnabled (-1 = unchanged)
        std::function<nlohmann::ordered_json()> onGetGizmoOverlay;
        std::function<bool(const nlohmann::ordered_json &)> onSimulateViewportInput;
        std::function<void()> onFocusSelected;
        std::function<void(int)> onSetViewPreset;
        std::function<nlohmann::ordered_json(const nlohmann::ordered_json &)> onAssetPreviewCommand;
        std::function<bool(const std::filesystem::path &)> onCaptureViewportScreenshot;
        std::function<nlohmann::ordered_json()> onGetEditorStatus;
    };

    class IGN_API AgentController
    {
    public:
        static AgentController &Get();

        void InitializeFromArgs(const ApplicationCommandLineArgs &args);
        void Configure(uint16_t preferredPort, bool disableServer, const std::string &watchCmdPath = {}, const std::string &watchResPath = {}, const std::string &scriptPath = {});

        bool StartServer(const std::string &targetRole, uint16_t preferredPort = 19470);
        void StopServer();
        void Shutdown();
        bool IsServerRunning() const { return m_ServerRunning.load(std::memory_order_relaxed); }
        uint16_t GetServerPort() const { return m_ServerPort.load(std::memory_order_relaxed); }
        const std::string &GetTargetRole() const { return m_TargetRole; }
        void UpdateSessionMetadata(const std::string &projectPath, const std::string &scenePath);
        static std::filesystem::path GetSessionDirectory();

        void LoadCommandScript(const std::filesystem::path &scriptPath);
        void SetWatchCommandFile(const std::filesystem::path &commandFilePath, const std::filesystem::path &responseFilePath = {});
        void EnqueueCommand(const nlohmann::ordered_json &command);
        void Update(float deltaTime, AgentExecutionContext &ctx);

        static nlohmann::ordered_json ExecuteCommand(const nlohmann::ordered_json &command, AgentExecutionContext &ctx);
        static std::string ExecuteCommandJsonString(const std::string &jsonText, AgentExecutionContext &ctx);

        bool HasPendingWork() const;
        bool IsScriptCompleted() const { return m_ScriptLoaded && m_ScriptIndex >= m_ScriptCommands.size() && m_WaitFrames <= 0 && m_WaitSeconds <= 0.0f; }
        const std::vector<nlohmann::ordered_json> &GetResults() const { return m_Results; }

        static bool IsAutomationActive();

    private:
        struct PendingRemoteRequest
        {
            nlohmann::ordered_json command;
            std::shared_ptr<std::promise<nlohmann::ordered_json>> promise;
            std::atomic<bool> cancelled{ false };
        };

        AgentController() = default;
        ~AgentController();
        void WriteReportIfConfigured();
        void WriteWatchResponse(const nlohmann::ordered_json &response);
        void ServerThreadProc();
        void WriteSessionManifest();
        void RemoveSessionManifest();

        std::mutex m_QueueMutex;
        std::queue<nlohmann::ordered_json> m_AdhocQueue;

        std::mutex m_RemoteQueueMutex;
        std::queue<std::shared_ptr<PendingRemoteRequest>> m_RemoteQueue;
        std::shared_ptr<PendingRemoteRequest> m_ActiveRemoteRequest;

        std::thread m_ServerThread;
        std::atomic<bool> m_ServerRunning{ false };
        std::atomic<bool> m_ServerStopRequested{ false };
        std::atomic<uint16_t> m_ServerPort{ 0 };
        uint16_t m_PreferredPort = 19470;
        bool m_ServerDisabled = false;
        uintptr_t m_ListenSocket = ~uintptr_t(0);
        std::string m_TargetRole = "editor";
        std::string m_SessionProjectPath;
        std::string m_SessionScenePath;
        std::string m_StartedAtIso;
        std::filesystem::path m_SessionManifestPath;
        std::mutex m_MetadataMutex;

        std::filesystem::path m_ScriptPath;
        std::filesystem::path m_ReportPath;
        std::vector<nlohmann::ordered_json> m_ScriptCommands;
        size_t m_ScriptIndex = 0;
        bool m_ScriptLoaded = false;
        bool m_QuitAfterScript = false;
        bool m_ScriptReportWritten = false;

        std::filesystem::path m_WatchCommandPath;
        std::filesystem::path m_WatchResponsePath;
        std::string m_LastProcessedRequestId;
        std::filesystem::file_time_type m_LastWatchWriteTime{};
        bool m_HasLastWatchWriteTime = false;

        int m_WaitFrames = 0;
        float m_WaitSeconds = 0.0f;
        bool m_WasGIBaking = false;
        std::vector<nlohmann::ordered_json> m_Results;

        static std::atomic<bool> s_AutomationActive;
    };
}

#endif
