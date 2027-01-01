// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_APPLICATION_HPP
#define IGN_APPLICATION_HPP

#include "ignite/core/base.hpp"
#include "ignite/core/logger.hpp"
#include "ignite/core/types.hpp"

#include "layer.hpp"
#include "layer_stack.hpp"
#include "subsystem.hpp"
#include "device/device_manager.hpp"
#include "vfs/vfs.hpp"
#include "input/event.hpp"
#include <NRI.h>

#include <queue>
#include <mutex>

struct ImGuiContext;

namespace ignite
{
    class RenderTarget;
    class ShaderFactory;
    class Renderer;
    class Window;
    class CommandManager;
    class InputSystem;
    class EditorInputSystem;
    class GameInputSystem;
    class AssetManager;
    class ImGuiLayer;

    struct ApplicationCommandLineArgs
    {
        int count = 0;
        char **args = nullptr;
        const char *operator[](int index) const
        {
            LOG_ASSERT(index < count, "Invalid index");
            return args[index];
        }
    };

    struct ApplicationCreateInfo
    {
        ApplicationCommandLineArgs cmdLineArgs;
        std::string name = "Ignite";
        std::string iconPath = " ";
        std::string workingDirectory;

        uint32_t version = IGN_ENGINE_VERSION;
        uint32_t width = 1280;
        uint32_t height = 640;
		bool borderless = false;
        bool maximized = false;
        bool useGui = true;
        bool usePhysics = true;
        bool useAudio = true;
        bool headless = false;
        bool offscreen = false;
        void *nativeWindowHandle = nullptr;

        nri::GraphicsAPI graphicsApi = nri::GraphicsAPI::VK;
    };

    class IGN_API Application
    {
    public:
        Application(const ApplicationCreateInfo &createInfo);
        virtual ~Application();

        void PushLayer(Layer *layer);
        void PopLayer(Layer *layer);

        void Run();
        void Tick(float deltaTime);
        void Resize(uint32_t width, uint32_t height);
        void StartRenderThread();
        void StopRenderThread();
        void OnEvent(Event &e);

        std::string GetAppName() { return m_CreateInfo.name; }
        const ApplicationCreateInfo &GetCreateInfo() { return m_CreateInfo; }
        bool IsOffscreen() const { return m_CreateInfo.offscreen; }

        Window *GetWindow() { return m_Window.get(); }
        Renderer *GetRenderer() { return m_Renderer; }
        EditorInputSystem *GetEditorInputSystem() { return m_EditorInputSystem; }
        GameInputSystem *GetGameInputSystem() { return m_GameInputSystem; }

        static Application *GetInstance();
        static CommandManager *GetCommandManager();
        static bool IsRenderThreadRunning();
        static bool IsOnRenderThread();
        static std::thread::id GetMainThreadId();
        static ImGuiContext *GetImGuiContext();
        ImGuiLayer *GetImGuiLayer() { return m_ImGuiLayer; }

        static Subsystem *AddSubsystem(Subsystem* subsystem);
        static Ref<vfs::NativeFileSystem> GetNativeFileSystem();
        static Ref<vfs::RelativeFileSystem> GeRelativeFileSystem();
        static inline uint32_t GetVersion()
        {
            return (GetInstance() && GetInstance()->m_CreateInfo.version != 0)
                ? GetInstance()->m_CreateInfo.version
                : IGN_ENGINE_VERSION;
        }
        
        static inline std::string GetVersionString()
        {
			const uint32_t major = version::GetMajor(GetVersion());
			const uint32_t minor = version::GetMinor(GetVersion());
			const uint32_t patch = version::GetPatch(GetVersion());
			return std::format("{}.{}.{}", major, minor, patch);
        }

        static float GetDeltaTime();
        static float GetAverageFrameTime();
        static int32_t GetFrameIndex();

        static void SetWindowTitle(const std::string &title);
        static void Shutdown();
        static void SetHeadlessCliExitCode(int code);
        static int GetHeadlessCliExitCode();

        static void WindowIconify();
        static void WindowMaximize();
        static void WindowRestore();
        static void SubmitToMainThread(const std::function<void()> func, const std::string &funcName = "MainThread");
        static void SubmitToRenderThread(const std::function<void()> func, const std::string &funcName = "RenderThread");
        static void SubmitWorkerCommandList(nri::CommandBuffer *commandBuffer, std::function<void()> onExecuted = {});

        const std::thread *GetRenderThread() const;
        void ProcessMainThreadSubmissions();

    private:
        void UpdateAverageTimeTime(float elapsedTime);
        void ProcessRenderThreadSubmissions();

        void RenderThreadFunc();

    protected:
        ApplicationCreateInfo m_CreateInfo;
        Scope<Window> m_Window;
        Scope<CommandManager> m_CommandManager;
        LayerStack m_LayerStack;
        ImGuiLayer *m_ImGuiLayer = nullptr;
        EditorInputSystem *m_EditorInputSystem = nullptr;
        GameInputSystem *m_GameInputSystem = nullptr;
        Renderer *m_Renderer;
        AssetManager *m_AssetManager;

        std::vector<Subsystem *> m_Subsystems;

        Ref<vfs::NativeFileSystem> m_AppNativeFileSystem;
        Ref<vfs::RelativeFileSystem> m_AppRelativeFilesystem;

        float m_PreviousTime = 0.0f;
        float m_FrameTimeSum = 0.0f;
        float m_AverageFrameTime = 0.0f;
        float m_DeltaTime = 0.0f;
        const float m_AverageTimeUpdateInterval = 0.5f;
        int32_t m_NumberOfAccumulatedFrames = 0;
        int32_t m_FrameIndex = 0;

        std::queue<std::pair<std::function<void()>, std::string>> m_ThreadFuncs;
        std::mutex m_ThreadFuncsMutex;

        std::queue<std::pair<std::function<void()>, std::string>> m_RenderThreadFuncs;
        std::mutex m_RenderThreadFuncsMutex;
        std::mutex m_RenderTaskMutex;
        std::condition_variable m_RenderTaskCV;
        std::atomic<bool> m_RenderThreadHasTasks{ false };

        // Rendering thread
        Scope<std::thread> m_RenderThread;
        std::thread::id m_MainThreadId;
        std::atomic<bool> m_RenderThreadRunning{ false };
        std::atomic<bool> m_CurrentFrameReady{ false };
        std::atomic<bool> m_RenderComplete{ false };

        // Synchronization
        std::mutex m_CommandListMutex;
        std::vector<nri::CommandBuffer *> m_PendingCommandLists;
        std::vector<std::function<void()>> m_PendingCommandListCallbacks;

        // Frame synchronization
        std::condition_variable m_FrameCV;
        std::mutex m_FrameMutex;
        uint64_t m_FrameCounter{ 0 };
    };

    Application *CreateApplication(ApplicationCommandLineArgs args);
}

#endif
