// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_DEVICE_MANAGER_HPP
#define IGN_DEVICE_MANAGER_HPP

#include "ignite/core/base.hpp"

#ifdef PLATFORM_WINDOWS
    #include <wrl/client.h>
    #include <dxgi.h>
    #include <d3dcommon.h>
#endif

#ifdef IGNITE_WITH_DX12
    #include <d3d12.h>
#endif

#if IGNITE_WITH_VULKAN
    #define VK_NO_PROTOTYPES
    #define VULKAN_HPP_DISPATCH_LOADER_DYNAMIC 1
    #include <vulkan/vulkan.hpp>
#endif

#ifdef ERROR
    #undef ERROR
#endif
#ifdef RGB
    #undef RGB
#endif

#include <NRI.h>
#include <NRIDescs.h>
#include <Extensions/NRIHelper.h>
#include <Extensions/NRISwapChain.h>
#include <Extensions/NRIDeviceCreation.h>
#include <Extensions/NRIUpscaler.h>
#include <Extensions/NRIRayTracing.h>

#include <optional>
#include <array>
#include <functional>
#include <vector>
#include <string>

#include "ignite/core/base.hpp"
#include "ignite/core/types.hpp"

namespace ignite
{
    class Window;
    class RenderTarget;

    struct IGN_API DefaultMessageCallback
    {
        static void NRI_CALL MessageCallback(nri::Message messageType, const char *file, uint32_t line, const char *message, void *userArg);
        static void NRI_CALL AbortExecution(void *userArg);
        static nri::CallbackInterface GetInterface();
    };

    // Individual VK_LAYER_KHRONOS_validation layer settings. Every one of these can be turned off,
    // so once an error class no longer reproduces the check can simply be disabled instead of the
    // whole layer. Names match the keys in VkLayer_khronos_validation.json.
    struct VulkanValidationSettings
    {
        bool core = true;                 // "validate_core"
        bool synchronization = false;     // "validate_sync"
        bool bestPractices = false;       // "validate_best_practices"
        bool threadSafety = false;        // "thread_safety"
        bool statelessParameters = false; // "stateless_param"
        bool objectLifetime = false;      // "object_lifetime"
        bool uniqueHandles = false;       // "unique_handles"
        bool shaderValidation = false;    // "check_shaders"
        bool gpuAssisted = false;         // "gpuav_enable" (very slow together with core)
        bool debugPrintf = false;         // "printf_enable"

        // GPU-AV sub-checks for features this engine never enables. Leaving them at the layer default
        // ("on") makes the layer print "option was enabled, but the feature is not supported".
        // "gpuav_validate_ray_hit_object" has no layer setting key in the current validation layer, so it
        // cannot be toggled from the application.
        bool gpuAssistedRayQuery = false;    // "gpuav_validate_ray_query"
        bool gpuAssistedMeshShading = false; // "gpuav_mesh_shading"
    };

    struct InstanceParameters
    {
        bool enableDebugRuntime = false;
        bool enableWarningAsErrors = false;
        bool enableGPUValidation = false;
        bool enableVulkanSyncValidation = false;
        VulkanValidationSettings vkValidation{};
        bool headlessDevice = false;
        bool logBufferLifetime = false;
        bool enableHeapDirectlyIndexed = false;
        bool enablePerMonitorDPI = true;

#ifdef IGNITE_WITH_VULKAN
        std::string vulkanLibraryName;
        std::vector<std::string> requiredVulkanInstanceExtensions;
        std::vector<std::string> requiredVulkanLayers;
        std::vector<std::string> optionalVulkanInstanceExtensions;
        std::vector<std::string> optionalVulkanLayers;
#endif
    };

    struct DeviceParameters : public InstanceParameters
    {
        bool startMaximized = false;
        bool startFullscreen = false;
        bool startBorderless = false;
        bool allowModeSwitch = false;
        bool offscreen = false;
        void *nativeWindowHandle = nullptr;

        int windowPosX = -1; // -1 means use default placement
        int windowPosY = -1;
        int windowWidth = 1080;
        int windowHeight = 640;

        uint32_t backBufferWidth = 1080;
        uint32_t backBufferHeight = 640;

        uint32_t refreshRate = 0;
        uint32_t swapChainBufferCount = 3;
        uint32_t swapChainSampleCount = 1;
        uint32_t swapChainSampleQuality = 0;
        uint32_t maxFramesInFlight = 3;

        nri::Format swapChainFormat = nri::Format::RGBA8_UNORM;

        bool enableNRIValidation = false;
        bool enableNvrhiValidationLayer = false; // Backward compatibility alias
        bool vsyncEnable = false;
        bool enableRayTracingExtensions = false; // for vulkan
        bool enableComputeQueue = false;
        bool enableCopyQueue = false;
        int adapterIndex = -1;
        bool supportExplicitDisplayScaling = false;
        bool resizeWindowWithDisplayScale = false;

        nri::CallbackInterface callbackInterface{};

#ifdef PLATFORM_WINDOWS
        DXGI_USAGE swapChainUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        D3D_FEATURE_LEVEL featureLevel = D3D_FEATURE_LEVEL_11_1;
#endif

#ifdef IGNITE_WITH_VULKAN
        std::vector<std::string> requiredVulkanDeviceExtensions;
        std::vector<std::string> optionalVulkanDeviceExtensions;
        std::vector<size_t> ignoreVulkanValidationMessageLocations;
        std::function<void(VkDeviceCreateInfo &)> deviceCreateInfoCallback;
        void *physicalDeviceFeatures2Extensions = nullptr;
#endif
    };

    struct AdapterInfo
    {
        std::string name;
        uint32_t vendorID = 0;
        uint32_t deviceID = 0;
        uint64_t dedicatedVideoMemory = 0;

        std::optional<std::array<uint8_t, 16>> uuid;
        std::optional<std::array<uint8_t, 8>> luid;

#ifdef PLATFORM_WINDOWS
        Microsoft::WRL::ComPtr<IDXGIAdapter> dxgiAdapter;
#endif

#ifdef IGNITE_WITH_VULKAN
        VkPhysicalDevice vkPhysicalDevice = nullptr;
#endif
    };

    class IGN_API DeviceManager
    {
    public:
        static DeviceManager *Create(Window *window, const DeviceParameters &params, nri::GraphicsAPI api);
        static DeviceManager *GetInstance();

        bool CreateInstance(const InstanceParameters &params);
        virtual bool EnumerateAdapters(std::vector<AdapterInfo> &outAdapters) = 0;
        virtual void WaitForIdle() = 0;
        bool IsUpdateDPIScaleFactor();
        void GetDPIScaleInfo(float &x, float &y) const;
        void ResizeBackbuffer(uint32_t width, uint32_t height);

    public:
        // device specific methods
        virtual bool CreateInstanceInternal() = 0;
        virtual bool CreateDevice() = 0;
        virtual bool CreateSwapChain() = 0;
        virtual void DestroyDeviceAndSwapChain() = 0;
        virtual void ResizeSwapChain() = 0;
        virtual bool BeginFrame() = 0;
        virtual bool Present() = 0;

        virtual nri::Device *GetDevice() const = 0;
        virtual const char *GetRendererString() const = 0;
        virtual nri::GraphicsAPI GetGraphicsAPI() const = 0;

        virtual const nri::CoreInterface &GetCoreInterface() const = 0;
        virtual const nri::HelperInterface &GetHelperInterface() const = 0;
        virtual const nri::UpscalerInterface &GetUpscalerInterface() const = 0;
        virtual bool HasUpscalerInterface() const = 0;
        virtual bool IsUpscalerSupported(nri::UpscalerType type) const = 0;
        virtual bool HasRayTracingInterface() const { return false; }
        virtual const nri::RayTracingInterface &GetRayTracingInterface() const
        {
            static const nri::RayTracingInterface s_Empty{};
            return s_Empty;
        }
        virtual bool IsRayTracingPipelineSupported() const { return false; }
        const nri::CoreInterface &GetNRI() const { return GetCoreInterface(); }
        const nri::HelperInterface &GetHelperNRI() const { return GetHelperInterface(); }
        const nri::UpscalerInterface &GetUpscalerNRI() const { return GetUpscalerInterface(); }
        const nri::RayTracingInterface &GetRayTracingNRI() const { return GetRayTracingInterface(); }
        virtual nri::Queue *GetGraphicsQueue() const = 0;
        virtual nri::Queue *GetComputeQueue() const { return GetGraphicsQueue(); }
        virtual nri::Queue *GetCopyQueue() const { return GetGraphicsQueue(); }

        DeviceParameters &GetDeviceParameters() { return m_DeviceParameters; }
        double GetAverageFrameTimeSeconds() const { return m_AverageFrameTime; }
        double GetPreviousFrameTimestamp() const { return m_PreviousFrameTimestamp; }

        void SetFrameTimeUpdateInterval(double seconds) { m_AverageTimeUpdateInterval = seconds; }
        void SetEnableRenderDuringWindowMovement(bool val) { m_EnableRenderDuringWindowMovement = val; }
        void SetDPISacaleFactors(float x, float y);
        void SetHeadLessDevice(bool headless) { m_DeviceParameters.headlessDevice = headless; }

        inline bool IsVsyncEnabled() const { return m_DeviceParameters.vsyncEnable; }
        void EnableVsync();
        void DisableVsync();

        void CreateBackBuffers();

        Window *GetWindow() const { return m_Window; }
        uint32_t GetFrameIndex() const { return m_FrameIndex; }

        virtual nri::Texture *GetCurrentBackBuffer() = 0;
        virtual nri::Texture *GetBackBuffer(uint32_t index) = 0;
        virtual nri::Texture *GetBackDepthBuffer(uint32_t index) = 0;
        virtual nri::Descriptor *GetCurrentBackBufferRTV() = 0;
        virtual nri::Descriptor *GetBackBufferRTV(uint32_t index) = 0;
        virtual nri::Descriptor *GetCurrentBackDepthBufferDSV() = 0;
        virtual nri::Descriptor *GetBackDepthBufferDSV(uint32_t index) = 0;
        virtual uint32_t GetCurrentBackBufferIndex() = 0;
        virtual uint32_t GetBackBufferCount() = 0;
        virtual RenderTarget *GetCurrentBackBufferRenderTarget() = 0;
        virtual RenderTarget *GetBackBufferRenderTarget(uint32_t index) = 0;

        struct SharedSurfaceInfo
        {
            void *sharedTextureHandle = nullptr;
            void *sharedFenceHandle = nullptr;
            uint64_t fenceValue = 0;
            uint64_t surfaceGeneration = 0;
            uint32_t width = 0;
            uint32_t height = 0;
            uint32_t dxgiFormat = 0;
            uint32_t bufferIndex = 0;
        };

        bool IsOffscreen() const { return m_DeviceParameters.offscreen; }
        virtual void *GetSharedBackBufferHandle() { return nullptr; }
        virtual bool GetSharedBackBufferInfo(SharedSurfaceInfo &outInfo) { (void)outInfo; return false; }
        virtual bool ReadbackBackBuffer(void *outPixels, size_t bufferSize) { return false; }

        // Auxiliary offscreen shared surfaces (for independent Game Viewport and Asset Editor 3D previews)
        virtual bool CreateOrResizeAuxSharedSurface(uint32_t id, uint32_t width, uint32_t height) { (void)id; (void)width; (void)height; return false; }
        virtual void DestroyAuxSharedSurface(uint32_t id) { (void)id; }
        virtual Ref<RenderTarget> GetAuxSharedSurfaceRenderTarget(uint32_t id) { (void)id; return nullptr; }
        virtual bool GetAuxSharedSurfaceInfo(uint32_t id, SharedSurfaceInfo &outInfo) { (void)id; (void)outInfo; return false; }

        virtual void Destroy();
        virtual ~DeviceManager() = default;

        virtual void ReportLiveObjects() {};

        virtual bool IsDepthClampSupported() const { return false; }
        virtual bool IsMultiViewportSupported() const { return false; }
        virtual bool IsUpdateAfterBindSupported() const { return true; }
        virtual bool IsShaderFloat16Supported() const { return false; }
        virtual bool IsShaderBufferInt64AtomicsSupported() const { return false; }
        virtual bool IsStorageImageExtendedFormatsSupported() const { return false; }
        virtual bool IsRayQuerySupported() const { return false; }
        virtual bool HasDedicatedComputeQueue() const { return GetComputeQueue() != nullptr && GetComputeQueue() != GetGraphicsQueue(); }

        virtual bool IsVulkanInstanceExtensionEnabled(const char *extensionName) const { return false; }
        virtual bool IsVulkanDeviceExtensionEnabled(const char *extensionName) const { return false; }
        virtual bool IsVulkanLayerEnabled(const char *layerName) const { return false; }
        virtual void GetEnabledVulkanInstanceExtensions(std::vector<std::string> &extensions) const {}
        virtual void GetEnabledVulkanDeviceExtensions(std::vector<std::string> &extensions) const {}
        virtual void GetEnabledVulkanLayers(std::vector<std::string> &layers) const {}

    protected:
        DeviceManager();

        bool m_SkipRenderOnFirstFrame = false;

        DeviceParameters m_DeviceParameters;
        Window *m_Window = nullptr;
        bool m_EnableRenderDuringWindowMovement = false;

        bool m_IsNvidia = false;
        double m_PreviousFrameTimestamp = 0.0f;

        // current DPI scale info (update when window moves)
        float m_DPIScaleFactorX = 1.0f;
        float m_DPIScaleFactorY = 1.0f;
        float m_PrevDPIScaleFactorX = 1.0f;
        float m_PrevDPIScaleFactorY = 1.0f;

        bool m_RequestedVSync = false;
        bool m_InstanceCreated = false;

        double m_AverageFrameTime = 0.0f;
        double m_AverageTimeUpdateInterval = 0.5;
        double m_FrameTimeSum = 0.0;
        int m_NumberOfAccumulatedFrames = 0;

        uint32_t m_FrameIndex = 0;

    private:
        static DeviceManager *CreateD3D12(Window *window, const DeviceParameters &params);
        static DeviceManager *CreateVK(Window *window, const DeviceParameters &params);

        std::string m_WindowTitle;
    };
}

#endif
