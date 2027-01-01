// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"

#include "application.hpp"
#include "ignite/core/file_watcher.hpp"
#include "ignite/core/vfs/pack_file_system.hpp"
#include "ignite/core/profiler/profiler.hpp"
#include "ignite/core/worker_manager.hpp"
#include "input/app_event.hpp"

#include "ignite/imgui/imgui_layer.hpp"
#include "ignite/asset/asset_worker.hpp"
#include "ignite/graphics/renderer.hpp"
#include "ignite/audio/fmod_audio.hpp"
#include "ignite/net/network_manager.hpp"
#include "ignite/graphics/gpu_upload_sync.hpp"
#include "ignite/graphics/window.hpp"
#include "ignite/graphics/ui/game_ui_system.hpp"
#include "ignite/scripting/lua/lua_engine.hpp"
#include "ignite/scene/scene.hpp"
#include "ignite/scene/scene_manager.hpp"
#include "input/input_system.hpp"
#include "ignite/asset/asset_manager.hpp"
#include "ignite/graphics/texture.hpp"
#include "ignite/graphics/texture_streamer.hpp"

#include "ignite/core/log.hpp"
#include "ignite/core/rust.hpp"
#include "ignite/core/agent_controller.hpp"

#include "command.hpp"
#include "ignite/graphics/render_target.hpp"

namespace ignite
{
    static Application *s_AppInstance = nullptr;

    static std::array<std::atomic<uint64_t>, static_cast<size_t>(CPUTimingSlot::Count)> s_CPUTimingNs{};

    static const char *s_CPUTimingNames[static_cast<size_t>(CPUTimingSlot::Count)] = {
        "Frame.Total",
        "Main.OnUpdate",
        "Scene.UpdateTransforms",
        "Main.BeginFrameWait",
        "Main.WaitRenderThread",
        "Main.Present",
        "Render.Total",
        "Render.BuildPlan",
        "Render.PreallocateGPU",
        "Render.VGeomCollect",
        "Render.RecordGraph",
        "Render.Submit"
    };

    void CPUTimings::Record(CPUTimingSlot slot, double ms)
    {
        const size_t idx = static_cast<size_t>(slot);
        if (idx >= s_CPUTimingNs.size())
            return;
        const uint64_t ns = ms > 0.0 ? static_cast<uint64_t>(ms * 1'000'000.0) : 0ull;
        s_CPUTimingNs[idx].store(ns, std::memory_order_relaxed);
    }

    void CPUTimings::RecordNs(CPUTimingSlot slot, uint64_t ns)
    {
        const size_t idx = static_cast<size_t>(slot);
        if (idx >= s_CPUTimingNs.size())
            return;
        s_CPUTimingNs[idx].store(ns, std::memory_order_relaxed);
    }

    double CPUTimings::GetMs(CPUTimingSlot slot)
    {
        const size_t idx = static_cast<size_t>(slot);
        if (idx >= s_CPUTimingNs.size())
            return 0.0;
        return static_cast<double>(s_CPUTimingNs[idx].load(std::memory_order_relaxed)) * 1e-6;
    }

    const char *CPUTimings::GetName(CPUTimingSlot slot)
    {
        const size_t idx = static_cast<size_t>(slot);
        if (idx >= static_cast<size_t>(CPUTimingSlot::Count))
            return "";
        return s_CPUTimingNames[idx];
    }

    static void IgniteRustLogCallback(IgniteLogLevel level, const char *message)
    {
        if (message)
        {
            switch (level)
            {
                case IgniteLogLevel_Error: LOG_ERROR("[Rust] {}", message); break;
                case IgniteLogLevel_Info: LOG_INFO("[Rust] {}", message); break;
                case IgniteLogLevel_Warn: LOG_WARN("[Rust] {}", message); break;
                case IgniteLogLevel_Trace: LOG_TRACE("[Rust] {}", message); break;
            }
        }
    }

    Application::~Application()
    {
        // 1. Shutdown render thread first so no GPU rendering occurs
        StopRenderThread();

        // 2. Shutdown file watcher
        FileWatcher::Shutdown();

        // 3. Shutdown worker threads so no background tasks produce new GPU uploads or touch assets
        WorkerManager::Get().Shutdown();

        // 4. Clear pending texture uploads and application-level queued callbacks
        Texture::ClearPendingUploads();
        {
            std::lock_guard lock(m_ThreadFuncsMutex);
            std::queue<std::pair<std::function<void()>, std::string>> empty;
            m_ThreadFuncs.swap(empty);
        }
        {
            std::lock_guard lock(m_RenderThreadFuncsMutex);
            std::queue<std::pair<std::function<void()>, std::string>> empty;
            m_RenderThreadFuncs.swap(empty);
        }
        {
            std::lock_guard lock(m_CommandListMutex);
            m_PendingCommandLists.clear();
            m_PendingCommandListCallbacks.clear();
        }
        m_CommandManager.reset();

        // 5. Wait for any in-flight GPU work before tearing down resources
        if (auto *dm = DeviceManager::GetInstance())
        {
            if (auto *device = dm->GetDevice())
            {
                GPUUploadSync::DeviceWaitIdle(device);
            }
        }

        // 6. Detach and delete layers in reverse order
        for (auto it = m_LayerStack.rbegin(); it != m_LayerStack.rend(); ++it)
        {
            (*it)->OnDetach();
            delete *it;
        }
        m_LayerStack.Clear();

        // 7. Destroy subsystems in reverse order while Rust backend is still available.
        // AssetManager owns cached assets that may hold GPU resources, so shut it down
        // immediately before Renderer while the renderer and graphics device are valid.
        Subsystem *assetManagerSubsystem = m_AssetManager;
        for (auto it = m_Subsystems.rbegin(); it != m_Subsystems.rend(); ++it)
        {
            Subsystem *subsystem = *it;
            if (subsystem == assetManagerSubsystem)
            {
                continue;
            }

            if (subsystem == m_Renderer && m_AssetManager)
            {
                m_AssetManager->Shutdown();
                delete m_AssetManager;
                m_AssetManager = nullptr;
            }

            subsystem->Shutdown();
            delete subsystem;
        }

        if (m_AssetManager)
        {
            m_AssetManager->Shutdown();
            delete m_AssetManager;
            m_AssetManager = nullptr;
        }

        m_Subsystems.clear();

        // 8. Clear any texture uploads or callbacks that might have been queued during layer/subsystem teardown
        Texture::ClearPendingUploads();

        // 9. Shutdown Rust engine
        ::ignite::rust::Core::Shutdown();

        // 10. Final GPU wait-idle before destroying the graphics device
        if (auto *dm = DeviceManager::GetInstance())
        {
            if (auto *device = dm->GetDevice())
            {
                GPUUploadSync::DeviceWaitIdle(device);
            }
        }

        // 11. Destroy graphics device and swap chain
        DeviceManager::GetInstance()->Destroy();
        m_Window->Destroy();

        ::ignite::rust::Log::UnregisterCallback();
    }

    Application::Application(const ApplicationCreateInfo &createInfo)
        : m_CreateInfo(createInfo)
    {
        IGN_PROFILE_FUNCTION();
        s_AppInstance = this;
        m_MainThreadId = std::this_thread::get_id();

        // Input user arguments
        if (m_CreateInfo.cmdLineArgs.count > 1)
        {
            for (i32 i = 0; i < m_CreateInfo.cmdLineArgs.count; ++i)
            {
                if (strcmp(createInfo.cmdLineArgs.args[i], "-dx12") == 0)
                {
                    m_CreateInfo.graphicsApi = nri::GraphicsAPI::D3D12;
                }
            }
        }

        // Print engine version
        {
            const uint32_t major = version::GetMajor(m_CreateInfo.version);
            const uint32_t minor = version::GetMinor(m_CreateInfo.version);
            const uint32_t patch = version::GetPatch(m_CreateInfo.version);

            LOG_TRACE("Ignite version: {}.{}.{}\n", major, minor, patch);
        }

        // Create native filesystem
        std::filesystem::path exeDir = (m_CreateInfo.cmdLineArgs.count > 0 && m_CreateInfo.cmdLineArgs.args)
            ? std::filesystem::path(m_CreateInfo.cmdLineArgs[0]).parent_path()
            : std::filesystem::current_path();
        if (exeDir.empty())
        {
            exeDir = std::filesystem::current_path();
        }
        {
            bool extractPack = false;
            for (int i = 1; i < m_CreateInfo.cmdLineArgs.count; ++i)
            {
                if (m_CreateInfo.cmdLineArgs.args && std::string_view(m_CreateInfo.cmdLineArgs[i]) == "--extract-pack")
                {
                    extractPack = true;
                    break;
                }
            }

#ifdef IGN_PLATFORM_ANDROID
            const std::filesystem::path packedRoot = vfs::BootstrapGamePack(exeDir);
            if (!packedRoot.empty())
            {
                exeDir = packedRoot;
            }
#else
            bool mounted = false;
            if (extractPack)
            {
                const std::filesystem::path packedRoot = vfs::BootstrapGamePack(exeDir);
                if (!packedRoot.empty())
                {
                    exeDir = packedRoot;
                    mounted = true;
                }
            }
            else
            {
                mounted = vfs::MountGamePack(exeDir);
            }

            if (!mounted)
            {
                std::error_code ec;
                if (!std::filesystem::exists("resources", ec) && std::filesystem::exists(exeDir / "resources", ec))
                {
                    std::filesystem::current_path(exeDir, ec);
                }
            }
#endif
        }
        m_AppNativeFileSystem = CreateRef<vfs::NativeFileSystem>();
        m_AppRelativeFilesystem = CreateRef<vfs::RelativeFileSystem>(m_AppNativeFileSystem, exeDir);

        m_CommandManager = CreateScope<CommandManager>();
        DeviceParameters deviceParams;
        deviceParams.backBufferWidth = m_CreateInfo.width;
        deviceParams.backBufferHeight = m_CreateInfo.height;
        deviceParams.startMaximized = m_CreateInfo.maximized;
        deviceParams.startBorderless = m_CreateInfo.borderless;
#if _DEBUG
        constexpr bool enableValidation = false;
        const char *d3d12ValEnv = std::getenv("IGNITE_D3D12_VALIDATION");
        const bool enableD3D12Validation = (d3d12ValEnv && (strcmp(d3d12ValEnv, "1") == 0 || strcmp(d3d12ValEnv, "true") == 0));

        deviceParams.enableDebugRuntime = enableValidation || enableD3D12Validation;
        deviceParams.enableNRIValidation = enableValidation || enableD3D12Validation;
        // Every validation check is individually switchable through "deviceParams.vkValidation" (see
        // "VulkanValidationSettings"): turn a check off once the class of error it reports is gone.
        // Core validation left on, everything expensive/opinionated opt-in only.
        deviceParams.vkValidation.core = true; // Core is always enabled on debug mode
        deviceParams.vkValidation.synchronization = enableValidation;
        deviceParams.vkValidation.bestPractices = enableValidation;
        deviceParams.vkValidation.threadSafety = enableValidation;
        deviceParams.vkValidation.statelessParameters = enableValidation;
        deviceParams.vkValidation.objectLifetime = enableValidation;
        deviceParams.vkValidation.uniqueHandles = enableValidation;
        deviceParams.vkValidation.shaderValidation = enableValidation;
        // GPU-AV and core validation are mutually exclusive: GPU-AV is very slow and the layer warns when
        // both are on. Leave it off and enable it explicitly while debugging GPU-side errors.
        deviceParams.enableGPUValidation = enableValidation;
        deviceParams.enableVulkanSyncValidation = enableValidation;
#endif
        deviceParams.swapChainBufferCount = 3; // TRIPLE BUFFER
        deviceParams.enableComputeQueue = true;
        deviceParams.enableRayTracingExtensions = true;
        deviceParams.enablePerMonitorDPI = true;
        deviceParams.supportExplicitDisplayScaling = true;
        deviceParams.enableHeapDirectlyIndexed = true;
        deviceParams.headlessDevice = m_CreateInfo.headless;
        deviceParams.offscreen = m_CreateInfo.offscreen;
        deviceParams.nativeWindowHandle = m_CreateInfo.nativeWindowHandle;

        m_Window = CreateScope<Window>(m_CreateInfo.name.c_str(),  deviceParams, m_CreateInfo.graphicsApi );
        m_Window->SetEventCallback(BIND_CLASS_EVENT_FN(Application::OnEvent));
        m_Window->SetIcon("resources/ignite-icon256px.png");

        InputSystem::SetWindow(m_Window.get());

        {
            // Initialize Rust back-end
            const int testConnResult = ::ignite::rust::Core::TestConnection();
            const IgniteResult res = ::ignite::rust::Log::RegisterCallback(IgniteRustLogCallback);
            LOG_ASSERT(res == IgniteResult_Ok, "[Application] Failed to initalize Rust Log Callback");

            const bool initialized = ::ignite::rust::Core::Init();
            LOG_ASSERT(initialized, "[Application] Rust backend Failed to initialized");
        }

        WorkerManager::Get().Initialize();

        // Create subsystems
        m_AssetManager = (AssetManager *)AddSubsystem(new AssetManager());
        m_EditorInputSystem = (EditorInputSystem *)AddSubsystem(new EditorInputSystem());
        m_GameInputSystem = (GameInputSystem *)AddSubsystem(new GameInputSystem());
        m_Renderer = (Renderer *)AddSubsystem(new Renderer(m_Window->GetDeviceManager(), m_CreateInfo.graphicsApi));
        AddSubsystem(new lua::LuaEngine());
        AddSubsystem(new GameUISystem());

        InputSystem::SetActiveSystem(m_EditorInputSystem);

        if (createInfo.useGui)
        {
            m_ImGuiLayer = new ImGuiLayer(m_Window->GetDeviceManager());
            PushLayer(m_ImGuiLayer);
        }

        AddSubsystem(new AssetWorker());
        if (m_CreateInfo.useAudio)
        {
            AddSubsystem(new FmodAudio());
        }

        AddSubsystem(new NetworkManager());

        if (!m_CreateInfo.headless)
        {
            StartRenderThread();
        }
    }

    static int s_HeadlessCliExitCode = 0;

    void Application::SetHeadlessCliExitCode(int code)
    {
        s_HeadlessCliExitCode = code;
    }

    int Application::GetHeadlessCliExitCode()
    {
        return s_HeadlessCliExitCode;
    }

    Application *Application::GetInstance()
    {
        return s_AppInstance;
    }

    void Application::SetWindowTitle(const std::string &title)
    {
        GetInstance()->m_Window->SetTitle(title);
    }

    void Application::Shutdown()
    {
        GetInstance()->m_Window->Shutdown();
    }

    void Application::UpdateAverageTimeTime(float elapsedTime)
    {
        m_FrameTimeSum += elapsedTime;
        m_NumberOfAccumulatedFrames++;

        if (m_FrameTimeSum >= m_AverageTimeUpdateInterval && m_NumberOfAccumulatedFrames > 0)
        {
            m_AverageFrameTime = m_FrameTimeSum / static_cast<float>(m_NumberOfAccumulatedFrames);
            m_NumberOfAccumulatedFrames = 0;
            m_FrameTimeSum = 0.0;
        }
    }

    void Application::ProcessRenderThreadSubmissions()
    {
        IGN_PROFILE_FUNCTION();
        std::queue<std::pair<std::function<void()>, std::string>> pending;

        {
            std::lock_guard lock(m_RenderThreadFuncsMutex);
            pending.swap(m_RenderThreadFuncs);
            m_RenderThreadHasTasks = !pending.empty();
        }

        while (!pending.empty())
        {
            auto func = std::move(pending.front());
            pending.pop();
            if (func.first)
            {
                func.first();
            }
        }

        {
            std::lock_guard lock(m_RenderThreadFuncsMutex);
            m_RenderThreadHasTasks = !m_RenderThreadFuncs.empty();
        }
    }

    void Application::ProcessMainThreadSubmissions()
    {
        IGN_PROFILE_FUNCTION();

        std::queue<std::pair<std::function<void()>, std::string>> pending;

        {
            std::lock_guard lock(m_ThreadFuncsMutex);
            pending.swap(m_ThreadFuncs);
        }

        while (!pending.empty())
        {
            auto func = std::move(pending.front());
            pending.pop();
            if (func.first)
            {
                func.first();
            }
        }
    }

    // ------------------------------
    // Running/process render thread
    // ------------------------------
    void Application::RenderThreadFunc()
    {
        IGN_PROFILE_THREAD_NAME("Render Thread");
        IGN_PROFILE_SCOPE("Application::RenderThread");
        DeviceManager *deviceManager = m_Window->GetDeviceManager();
        nri::Device *device = deviceManager ? deviceManager->GetDevice() : nullptr;
        const nri::CoreInterface &nri = deviceManager ? deviceManager->GetCoreInterface() : nri::CoreInterface{};
        nri::Queue *graphicsQueue = deviceManager ? deviceManager->GetGraphicsQueue() : nullptr;

        // Create per-frame-in-flight command allocators and command buffers to prevent GPU use-after-free
        struct RenderCommandSlot
        {
            nri::CommandAllocator *allocator = nullptr;
            nri::CommandBuffer *commandBuffer = nullptr;
            uint64_t fenceValue = 0;
        };

        const uint32_t maxInFlight = deviceManager ? std::max(1u, deviceManager->GetDeviceParameters().maxFramesInFlight) : 3u;
        std::vector<RenderCommandSlot> renderCommandSlots(maxInFlight);
        nri::Fence *renderCommandFence = nullptr;
        uint64_t nextRenderFenceValue = 1;

        if (device && graphicsQueue)
        {
            nri::FenceDesc fenceDesc = {};
            fenceDesc.initialValue = 0;
            nri.CreateFence(*device, fenceDesc, renderCommandFence);

            for (auto &slot : renderCommandSlots)
            {
                nri.CreateCommandAllocator(*graphicsQueue, slot.allocator);
                if (slot.allocator)
                {
                    nri.CreateCommandBuffer(*slot.allocator, slot.commandBuffer);
                }
            }
        }

        while (m_RenderThreadRunning)
        {
            // ---------------------------------------------------------------
            // Frame takes absolute priority over task processing.
            // If the main thread has already signalled a frame-ready, jump
            // straight to executing it so we never stall m_RenderComplete.
            // Only drain pre-frame render-thread tasks when no frame is pending.
            // ---------------------------------------------------------------
            if (!m_CurrentFrameReady.load() && m_RenderThreadHasTasks.load())
            {
                IGN_PROFILE_SCOPE("RenderThread::PreFrameSubmissions");
                ProcessRenderThreadSubmissions();
            }

            if (!m_RenderThreadRunning)
                break;

            uint64_t currentFrame = 0;
            {
                IGN_PROFILE_SCOPE("RenderThread::WaitForFrameReady");
                std::unique_lock<std::mutex> lock(m_FrameMutex);

                m_FrameCV.wait(lock, [this]
                {
                    return m_CurrentFrameReady.load() || m_RenderThreadHasTasks.load() || !m_RenderThreadRunning.load();
                });

                if (!m_RenderThreadRunning)
                    break;

                if (!m_CurrentFrameReady.load())
                    continue;

                currentFrame = m_FrameCounter;
                m_CurrentFrameReady = false;
            }

            IGN_PROFILE_SCOPE("RenderThread::Frame");

            // Get current back buffer texture and RTV descriptor
            nri::Texture *backBuffer = deviceManager ? deviceManager->GetCurrentBackBuffer() : nullptr;
            nri::Descriptor *backBufferRTV = deviceManager ? deviceManager->GetCurrentBackBufferRTV() : nullptr;
            RenderTarget *backBufferRenderTarget = deviceManager ? deviceManager->GetCurrentBackBufferRenderTarget() : nullptr;

            if (Texture::HasPendingUploads())
            {
                IGN_PROFILE_SCOPE("RenderThread::TextureAsyncUploads");
                TextureStreamer::ProcessFrame();
            }

            // Begin frame
            m_Renderer->BeginFrame(m_FrameCounter);

            // Render layers
            bool anyLayerWroteBackBuffer = false;
            {
                IGN_PROFILE_SCOPE("RenderThread::LayerRender");
                for (auto it = m_LayerStack.rbegin(); it != m_LayerStack.rend(); ++it)
                {
                    Layer *layer = *it;
                    layer->OnRender(backBufferRenderTarget);
                    if (layer->DidRenderToBackBuffer())
                    {
                        anyLayerWroteBackBuffer = true;
                    }
                }
            }

            if (m_CreateInfo.useGui && m_ImGuiLayer)
            {
                IGN_PROFILE_SCOPE("RenderThread::ImGuiBeginFrame");
                m_ImGuiLayer->BeginFrame();
            }

            if (m_CreateInfo.useGui)
            {
                IGN_PROFILE_SCOPE("RenderThread::OnGuiRender");
                for (auto it = m_LayerStack.begin(); it != m_LayerStack.end(); ++it)
                {
                    Layer *layer = *it;
                    if (layer == m_ImGuiLayer)
                        continue;

                    layer->OnGuiRender();
                }
            }

            if (m_CreateInfo.useGui && m_ImGuiLayer)
            {
                // Fold swapchain backbuffer clear into ImGui's render pass unless a layer already rendered to it
                m_ImGuiLayer->EndFrame(backBufferRenderTarget, !anyLayerWroteBackBuffer);
                m_ImGuiLayer->RenderPlatformWindows();
            }
            else if (!anyLayerWroteBackBuffer)
            {
                // Standalone clear only when neither a layer nor ImGui rendered to the backbuffer
                auto &slot = renderCommandSlots[currentFrame % renderCommandSlots.size()];
                if (renderCommandFence && slot.fenceValue > 0 && nri.GetFenceValue(*renderCommandFence) < slot.fenceValue)
                {
                    IGN_PROFILE_SCOPE("RenderThread::WaitSlotFence");
                    nri.Wait(*renderCommandFence, slot.fenceValue);
                }

                nri::CommandAllocator *renderCmdAllocator = slot.allocator;
                nri::CommandBuffer *renderCommandBuffer = slot.commandBuffer;

                if (backBufferRenderTarget && renderCmdAllocator && renderCommandBuffer && graphicsQueue)
                {
                    IGN_PROFILE_SCOPE("RenderThread::ClearFramebuffer");
                    nri.ResetCommandAllocator(*renderCmdAllocator);
                    nri.BeginCommandBuffer(*renderCommandBuffer, nullptr);

                    backBufferRenderTarget->SetClearColorAttachmentFloat(glm::vec4(0.0f, 0.0f, 0.0f, 1.0f), 0);
                    backBufferRenderTarget->BeginRendering(renderCommandBuffer, true, true);
                    backBufferRenderTarget->EndRendering(renderCommandBuffer);
                    nri.EndCommandBuffer(*renderCommandBuffer);

                    const uint64_t signalValue = nextRenderFenceValue++;
                    nri::FenceSubmitDesc signalFence = {};
                    signalFence.fence = renderCommandFence;
                    signalFence.value = signalValue;
                    signalFence.stages = nri::StageBits::ALL;

                    nri::QueueSubmitDesc submitDesc = {};
                    submitDesc.commandBuffers = &renderCommandBuffer;
                    submitDesc.commandBufferNum = 1;
                    if (renderCommandFence)
                    {
                        submitDesc.signalFences = &signalFence;
                        submitDesc.signalFenceNum = 1;
                    }

                    {
                        std::lock_guard<std::mutex> queueLock(GPUUploadSync::GetQueueMutex());
                        const nri::Result result = nri.QueueSubmit(*graphicsQueue, submitDesc);
                        if (result != nri::Result::SUCCESS)
                        {
                            LOG_ERROR("[RenderThread] Clear framebuffer QueueSubmit failed with NRI result {}", static_cast<uint32_t>(result));
                            m_RenderThreadRunning = false;
                        }
                    }
                    if (m_RenderThreadRunning)
                        slot.fenceValue = signalValue;
                }
                else if (backBuffer && backBufferRTV && renderCmdAllocator && renderCommandBuffer && graphicsQueue)
                {
                    IGN_PROFILE_SCOPE("RenderThread::ClearFramebuffer");
                    nri.ResetCommandAllocator(*renderCmdAllocator);
                    nri.BeginCommandBuffer(*renderCommandBuffer, nullptr);

                    nri::TextureBarrierDesc barrier = {};
                    barrier.texture = backBuffer;
                    barrier.before = { nri::AccessBits::NONE, nri::Layout::UNDEFINED, nri::StageBits::NONE };
                    barrier.after = { nri::AccessBits::COLOR_ATTACHMENT, nri::Layout::COLOR_ATTACHMENT, nri::StageBits::COLOR_ATTACHMENT };
                    barrier.mipNum = nri::REMAINING;
                    barrier.layerNum = nri::REMAINING;
                    barrier.planes = nri::PlaneBits::ALL;

                    nri::BarrierDesc barrierDesc = {};
                    barrierDesc.textures = &barrier;
                    barrierDesc.textureNum = 1;
                    nri.CmdBarrier(*renderCommandBuffer, barrierDesc);

                    nri::AttachmentDesc colorAtt = {};
                    colorAtt.descriptor = backBufferRTV;
                    colorAtt.clearValue.color.f = { 0.0f, 0.0f, 0.0f, 1.0f };
                    colorAtt.loadOp = nri::LoadOp::CLEAR;
                    colorAtt.storeOp = nri::StoreOp::STORE;

                    nri::RenderingDesc renderingDesc = {};
                    renderingDesc.colors = &colorAtt;
                    renderingDesc.colorNum = 1;
                    nri.CmdBeginRendering(*renderCommandBuffer, renderingDesc);
                    nri.CmdEndRendering(*renderCommandBuffer);

                    barrier.before = barrier.after;
                    barrier.after = { nri::AccessBits::NONE, nri::Layout::PRESENT, nri::StageBits::NONE };
                    nri.CmdBarrier(*renderCommandBuffer, barrierDesc);
                    nri.EndCommandBuffer(*renderCommandBuffer);

                    const uint64_t signalValue = nextRenderFenceValue++;
                    nri::FenceSubmitDesc signalFence = {};
                    signalFence.fence = renderCommandFence;
                    signalFence.value = signalValue;
                    signalFence.stages = nri::StageBits::ALL;

                    nri::QueueSubmitDesc submitDesc = {};
                    submitDesc.commandBuffers = &renderCommandBuffer;
                    submitDesc.commandBufferNum = 1;
                    if (renderCommandFence)
                    {
                        submitDesc.signalFences = &signalFence;
                        submitDesc.signalFenceNum = 1;
                    }

                    {
                        std::lock_guard<std::mutex> queueLock(GPUUploadSync::GetQueueMutex());
                        const nri::Result result = nri.QueueSubmit(*graphicsQueue, submitDesc);
                        if (result != nri::Result::SUCCESS)
                        {
                            LOG_ERROR("[RenderThread] Clear framebuffer QueueSubmit failed with NRI result {}", static_cast<uint32_t>(result));
                            m_RenderThreadRunning = false;
                        }
                    }
                    if (m_RenderThreadRunning)
                        slot.fenceValue = signalValue;
                }

                if (!m_RenderThreadRunning)
                    break;
            }

            if (Texture::HasPendingUploads())
            {
                IGN_PROFILE_SCOPE("RenderThread::TextureAsyncUploads");
                TextureStreamer::ProcessFrame();
            }

            // Collect worker command lists with minimal lock hold.
            std::vector<nri::CommandBuffer *> pendingWorkerCommandLists;
            std::vector<std::function<void()>> callbacks;
            {
                std::lock_guard<std::mutex> lock(m_CommandListMutex);
                if (!m_PendingCommandLists.empty())
                {
                    pendingWorkerCommandLists.swap(m_PendingCommandLists);
                    callbacks.swap(m_PendingCommandListCallbacks);
                }
            }

            if (!pendingWorkerCommandLists.empty() && graphicsQueue)
            {
                IGN_PROFILE_SCOPE("RenderThread::WorkerSubmit");
                nri::QueueSubmitDesc submitDesc = {};
                submitDesc.commandBuffers = pendingWorkerCommandLists.data();
                submitDesc.commandBufferNum = static_cast<uint32_t>(pendingWorkerCommandLists.size());

                {
                    auto &queueMutex = GPUUploadSync::GetQueueMutex();
                    std::unique_lock<std::mutex> queueLock(queueMutex);
                    {
                        IGN_PROFILE_SCOPE("RenderThread::WorkerSubmit::QueueMutexHold");
                        const nri::Result result = nri.QueueSubmit(*graphicsQueue, submitDesc);
                        if (result != nri::Result::SUCCESS)
                        {
                            LOG_ERROR("[RenderThread] Worker QueueSubmit failed with NRI result {}", static_cast<uint32_t>(result));
                            m_RenderThreadRunning = false;
                        }
                    }
                }
            }

            if (!m_RenderThreadRunning)
            {
                break;
            }

            // Signal frame complete as soon as all GPU work for this frame has been submitted.
            {
                std::lock_guard<std::mutex> lock(m_FrameMutex);
                m_RenderComplete = true;
            }
            m_FrameCV.notify_all();

            for (auto &callback : callbacks)
            {
                if (callback)
                {
                    callback();
                }
            }

            // Drain any render-thread tasks that arrived during the frame.
            if (m_RenderThreadHasTasks.load())
            {
                IGN_PROFILE_SCOPE("RenderThread::PostFrameSubmissions");
                ProcessRenderThreadSubmissions();
            }
        }

        if (renderCommandFence)
        {
            for (auto &slot : renderCommandSlots)
            {
                if (slot.fenceValue > 0 && nri.GetFenceValue(*renderCommandFence) < slot.fenceValue)
                {
                    nri.Wait(*renderCommandFence, slot.fenceValue);
                }
            }
        }

        for (auto &slot : renderCommandSlots)
        {
            if (slot.commandBuffer)
            {
                nri.DestroyCommandBuffer(slot.commandBuffer);
                slot.commandBuffer = nullptr;
            }
            if (slot.allocator)
            {
                nri.DestroyCommandAllocator(slot.allocator);
                slot.allocator = nullptr;
            }
        }

        if (renderCommandFence)
        {
            nri.DestroyFence(renderCommandFence);
            renderCommandFence = nullptr;
        }
    }

    void Application::PushLayer(Layer *layer)
    {
        IGN_PROFILE_FUNCTION();
        m_LayerStack.PushLayer(layer);
        layer->OnAttach();
    }

    void Application::PopLayer(Layer *layer)
    {
        IGN_PROFILE_FUNCTION();
        layer->OnDetach();
        m_LayerStack.PopLayer(layer);
    }

    void Application::Tick(float deltaTime)
    {
        IGN_PROFILE_SCOPE("MainThread::Tick");
        ScopedCPUTimer cpuFrameTotal(CPUTimingSlot::FrameTotal);

        m_DeltaTime = deltaTime;
        IGN_PROFILE_PLOT("Delta Time (s)", m_DeltaTime);

        // Keep FileWatcher debounced callbacks alive in embedded GPUI mode (asset/Lua hot-reload).
        FileWatcher::Update();

        // NOTE: Do NOT reset per-frame mouse delta here! Host frontends (GPUI) inject
        // relative mouse deltas between ticks; ResetMouseDelta() runs at the END of Tick()
        // so OnUpdate / EditorCamera / scripts receive all accumulated sub-pixel motion.

        SDL_Event sdlEvent;
        while (SDL_PollEvent(&sdlEvent))
        {
            GameUISystem::ProcessSDLEvent(sdlEvent);

            if (auto* activeInput = InputSystem::GetActiveSystem())
            {
                activeInput->ProcessEvent(&sdlEvent);
            }

            if (m_Window)
            {
                m_Window->PollEvents(sdlEvent);
            }

            if (m_CreateInfo.useGui && m_ImGuiLayer)
            {
                m_ImGuiLayer->PollEvent(sdlEvent);
            }
        }

        // Notify Rust engine of frame start (updates Rust-side timing and frame counter)
        ::ignite::rust::Frame::Begin(m_DeltaTime);

        ProcessMainThreadSubmissions();

        if (m_CreateInfo.useAudio)
        {
            FmodAudio::Update();
        }

        NetworkManager *netManager = NetworkManager::GetInstance();
        if (netManager)
        {
            netManager->Update(m_DeltaTime);
        }

        DeviceManager *deviceManager = m_Window ? m_Window->GetDeviceManager() : DeviceManager::GetInstance();
        nri::Device *device = deviceManager ? deviceManager->GetDevice() : nullptr;

        const bool canRender = m_CreateInfo.offscreen || AgentController::IsAutomationActive() || (m_Window && (m_Window->IsExternalWindow() || (m_Window->IsVisible() && m_Window->IsInFocus())));
        if (!canRender && netManager && (netManager->IsServerRunning() || netManager->IsConnected()))
        {
            Scene *networkScene = netManager->GetActiveScene();
            if (networkScene && networkScene->IsRunning())
            {
                networkScene->OnUpdateRuntimeSimulate(m_DeltaTime);
            }
        }

        if (canRender)
        {
            IGN_PROFILE_SCOPE("MainThread::SimulationAndPresent");

            {
                ScopedCPUTimer cpuOnUpdate(CPUTimingSlot::MainOnUpdate);
                for (auto layer = m_LayerStack.rbegin(); layer != m_LayerStack.rend(); ++layer)
                    (*layer)->OnUpdate(m_DeltaTime);
            }

            SceneManager::ExecutePendingTransition();

            if (!m_CreateInfo.headless && m_FrameIndex > 0 && deviceManager)
            {
                bool frameBegan = false;
                {
                    IGN_PROFILE_SCOPE("MainThread::BeginFrame");
                    ScopedCPUTimer cpuBeginFrame(CPUTimingSlot::MainBeginFrameWait);
                    frameBegan = deviceManager->BeginFrame();
                }

                if (frameBegan)
                {
                    {
                        std::lock_guard<std::mutex> lock(m_FrameMutex);
                        m_FrameCounter++;
                        m_CurrentFrameReady = true;
                    }
                    m_FrameCV.notify_one();

                    {
                        IGN_PROFILE_SCOPE("MainThread::WaitForRenderComplete");
                        ScopedCPUTimer cpuWaitRender(CPUTimingSlot::MainWaitRenderThread);
                        std::unique_lock<std::mutex> lock(m_FrameMutex);
                        m_FrameCV.wait(lock, [this]
                        {
                            return m_RenderComplete.load() || !m_RenderThreadRunning.load();
                        });

                        m_RenderComplete = false;
                    }

                    if (m_CreateInfo.useGui && m_ImGuiLayer)
                    {
                        m_ImGuiLayer->SyncImeOnMainThread();
                    }

                    bool presented = false;
                    {
                        IGN_PROFILE_SCOPE("MainThread::Present");
                        ScopedCPUTimer cpuPresent(CPUTimingSlot::MainPresent);
                        presented = deviceManager->Present();
                    }

                    if (m_CreateInfo.useGui && m_ImGuiLayer)
                    {
                        IGN_PROFILE_SCOPE("MainThread::ImGuiRenderPlatformWindows");
                        m_ImGuiLayer->RenderPlatformWindows();
                    }
                }
            }
        }

        // Flush Rust-side deferred operations before frame ends
        ::ignite::rust::Frame::End();

        // Clear accumulated relative mouse delta after layers have consumed it.
        if (auto* activeInput = InputSystem::GetActiveSystem())
        {
            activeInput->ResetMouseDelta();
        }

        UpdateAverageTimeTime(m_DeltaTime);
        ++m_FrameIndex;
        IGN_PROFILE_FRAME_NAMED("Main Frame");
    }

    void Application::Resize(uint32_t width, uint32_t height)
    {
        if (width == 0 || height == 0)
            return;

        if (m_CreateInfo.width == width && m_CreateInfo.height == height)
            return;

        m_CreateInfo.width = width;
        m_CreateInfo.height = height;

        DeviceManager *deviceManager = m_Window ? m_Window->GetDeviceManager() : DeviceManager::GetInstance();
        if (deviceManager)
        {
            DeviceParameters &params = deviceManager->GetDeviceParameters();
            if (params.backBufferWidth != width || params.backBufferHeight != height)
            {
                deviceManager->ResizeBackbuffer(width, height);
                deviceManager->ResizeSwapChain();
                deviceManager->CreateBackBuffers();
            }
        }
    }

    void Application::StartRenderThread()
    {
        if (m_RenderThreadRunning || m_CreateInfo.headless)
            return;

        m_RenderThreadRunning = true;
        m_RenderThread = CreateScope<std::thread>(&Application::RenderThreadFunc, this);

        std::stringstream ss;
        ss << m_RenderThread->get_id();
        unsigned long long id = std::stoull(ss.str());
        LOG_WARN("[Application] Render thread started: {}", id);
    }

    void Application::StopRenderThread()
    {
        if (!m_RenderThreadRunning)
            return;

        m_RenderThreadRunning = false;
        m_FrameCV.notify_all();
        m_RenderTaskCV.notify_all();
        if (m_RenderThread && m_RenderThread->joinable())
        {
            m_RenderThread->join();
            m_RenderThread.reset();
        }
    }

    void Application::Run()
    {
        IGN_PROFILE_THREAD_NAME("Main Thread");
        IGN_PROFILE_SCOPE("Application::Run");

        // Start render thread if not already running
        StartRenderThread();

        while (m_Window && m_Window->IsLooping())
        {
            const auto currTime = static_cast<float>(SDL_GetTicks());
            const auto dt = static_cast<float>(currTime - m_PreviousTime) / 1000.0f;
            m_PreviousTime = currTime;

            FileWatcher::Update();
            Tick(dt);
        }
    }

    void Application::OnEvent(Event &e)
    {
        EventDispatcher dispatcher(e);

        if (m_CreateInfo.useGui && m_ImGuiLayer)
        {
            m_ImGuiLayer->OnEvent(e);
        }

        for (auto it = m_LayerStack.rbegin(); it != m_LayerStack.rend(); ++it)
        {
            if (e.Handled)
                break;

            if (*it == m_ImGuiLayer)
                continue;

            (*it)->OnEvent(e);
        }
    }

    void Application::WindowIconify()
    {
        GetInstance()->m_Window->Minimize();
    }

    void Application::WindowMaximize()
    {
        GetInstance()->m_Window->Maximize();
    }

    void Application::WindowRestore()
    {
        GetInstance()->m_Window->Restore();
    }

    void Application::SubmitToMainThread(const std::function<void()> func, const std::string &funcName)
    {
        std::lock_guard lock(GetInstance()->m_ThreadFuncsMutex);
        GetInstance()->m_ThreadFuncs.push({ func, funcName });
    }

    void Application::SubmitToRenderThread(const std::function<void()> func, const std::string &funcName)
    {
        if (!GetInstance()->m_RenderThreadRunning.load())
        {
            if (func)
            {
                func();
            }
            return;
        }
        {
            std::lock_guard lock(GetInstance()->m_RenderThreadFuncsMutex);
            GetInstance()->m_RenderThreadFuncs.push({ func, funcName });
            GetInstance()->m_RenderThreadHasTasks = true;
        }
        // Wake the render thread:
        // - m_RenderTaskCV: dedicated task signal (used by the pre-frame check)
        // - m_FrameCV: wakes the render thread out of its frame wait_for so it
        //   can loop back immediately and process the new task without waiting
        //   the full 2ms timeout.
        GetInstance()->m_RenderTaskCV.notify_one();
        GetInstance()->m_FrameCV.notify_one();
    }

    void Application::SubmitWorkerCommandList(nri::CommandBuffer *commandBuffer, std::function<void()> onExecuted)
    {
        std::lock_guard<std::mutex> lock(GetInstance()->m_CommandListMutex);
        GetInstance()->m_PendingCommandLists.push_back(commandBuffer);
        GetInstance()->m_PendingCommandListCallbacks.push_back(std::move(onExecuted));
    }

    const std::thread *Application::GetRenderThread() const
    {
        return m_RenderThread.get();
    }

    CommandManager *Application::GetCommandManager()
    {
        return GetInstance()->m_CommandManager.get();
    }

    bool Application::IsRenderThreadRunning()
    {
        return s_AppInstance && s_AppInstance->m_RenderThreadRunning.load();
    }

    bool Application::IsOnRenderThread()
    {
        if (!IsRenderThreadRunning())
            return false;
        const std::thread *renderThread = s_AppInstance ? s_AppInstance->GetRenderThread() : nullptr;
        return renderThread && std::this_thread::get_id() == renderThread->get_id();
    }

    std::thread::id Application::GetMainThreadId()
    {
        return s_AppInstance ? s_AppInstance->m_MainThreadId : std::thread::id{};
    }

    ImGuiContext *Application::GetImGuiContext()
    {
        Application *app = GetInstance();
        if (!app->m_ImGuiLayer)
            return nullptr;

        return ImGui::GetCurrentContext();
    }

    Subsystem *Application::AddSubsystem(Subsystem* subsystem)
    {
        subsystem->Init();
        GetInstance()->m_Subsystems.push_back(subsystem);
        return subsystem;
    }

    Ref<vfs::NativeFileSystem> Application::GetNativeFileSystem()
    {
        return GetInstance()->m_AppNativeFileSystem;
    }

    Ref<vfs::RelativeFileSystem> Application::GeRelativeFileSystem()
    {
        return GetInstance()->m_AppRelativeFilesystem;
    }

    float Application::GetDeltaTime()
    {
        return GetInstance()->m_DeltaTime;
    }

    float Application::GetAverageFrameTime()
    {
        Application *app = GetInstance();
        if (!app)
            return 0.0f;
        return (app->m_AverageFrameTime > 1e-6f) ? app->m_AverageFrameTime : app->m_DeltaTime;
    }

    int32_t Application::GetFrameIndex()
    {
        return GetInstance()->m_FrameIndex;
    }

}
