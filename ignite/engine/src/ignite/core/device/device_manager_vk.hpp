// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_DEVICE_MANAGER_VK_HPP
#define IGN_DEVICE_MANAGER_VK_HPP

#include <string>
#include <vector>
#include <unordered_map>
#include <unordered_set>
#include <memory>

#include "device_manager.hpp"
#include "ignite/core/logger.hpp"
#include "ignite/graphics/render_target.hpp"

#include <NRI.h>
#include <NRIDescs.h>
#include <Extensions/NRIWrapperVK.h>
#include <Extensions/NRIHelper.h>

#ifdef PLATFORM_WINDOWS
    #include <d3d11_4.h>
    #include <dxgi1_6.h>
    #include <wrl/client.h>
#endif

#define VK_NO_PROTOTYPES
#define VULKAN_HPP_DISPATCH_LOADER_DYNAMIC 1
#include <vulkan/vulkan.hpp>

namespace ignite
{
    class IGN_API DeviceManager_VK : public DeviceManager
    {
    public:
        DeviceManager_VK(Window *window, const DeviceParameters &params);

        bool EnumerateAdapters(std::vector<AdapterInfo> &outAdapters) override;

        bool CreateInstanceInternal() override;
        bool CreateDevice() override;
        bool CreateSwapChain() override;
        void DestroyDeviceAndSwapChain() override;

        void ResizeSwapChain() override;

        nri::Texture *GetCurrentBackBuffer() override;
        nri::Texture *GetBackBuffer(uint32_t index) override;
        nri::Texture *GetBackDepthBuffer(uint32_t index) override;
        nri::Descriptor *GetCurrentBackBufferRTV() override;
        nri::Descriptor *GetBackBufferRTV(uint32_t index) override;
        nri::Descriptor *GetCurrentBackDepthBufferDSV() override;
        nri::Descriptor *GetBackDepthBufferDSV(uint32_t index) override;
        uint32_t GetCurrentBackBufferIndex() override;
        uint32_t GetBackBufferCount() override;
        RenderTarget *GetCurrentBackBufferRenderTarget() override;
        RenderTarget *GetBackBufferRenderTarget(uint32_t index) override;

        bool BeginFrame() override;
        bool Present() override;

        void *GetSharedBackBufferHandle() override;
        bool GetSharedBackBufferInfo(SharedSurfaceInfo &outInfo) override;
        bool ReadbackBackBuffer(void *outPixels, size_t bufferSize) override;

        bool CreateOrResizeAuxSharedSurface(uint32_t id, uint32_t width, uint32_t height) override;
        void DestroyAuxSharedSurface(uint32_t id) override;
        Ref<RenderTarget> GetAuxSharedSurfaceRenderTarget(uint32_t id) override;
        bool GetAuxSharedSurfaceInfo(uint32_t id, SharedSurfaceInfo &outInfo) override;

        const char *GetRendererString() const override;
        bool IsDepthClampSupported() const override { return m_DepthClampSupported; }
        bool IsMultiViewportSupported() const override { return m_MultiViewportSupported; }
        bool IsUpdateAfterBindSupported() const override { return m_UpdateAfterBindSupported; }
        bool IsShaderFloat16Supported() const override { return m_ShaderFloat16Supported; }
        bool IsShaderBufferInt64AtomicsSupported() const override
        {
            return m_ShaderBufferInt64AtomicsSupported && m_Device && GetCoreInterface().GetDeviceDesc(*m_Device).shaderFeatures.atomicsI64;
        }
        bool IsStorageImageExtendedFormatsSupported() const override { return m_StorageImageExtendedFormatsSupported; }
        bool IsRayQuerySupported() const override { return m_RayQuerySupported; }
        bool HasRayTracingInterface() const override { return m_HasRayTracingInterface; }
        const nri::RayTracingInterface &GetRayTracingInterface() const override { return m_RayTracingNRI; }
        bool IsRayTracingPipelineSupported() const override { return m_RayTracingPipelineSupported; }

        static std::filesystem::path GetDefaultPipelineCachePath();
        static bool ValidatePipelineCacheHeader(
            const std::vector<uint8_t> &bytes,
            uint32_t expectedVendorId,
            uint32_t expectedDeviceId,
            const uint8_t expectedUuid[VK_UUID_SIZE]);
        bool InitPipelineCache(const std::filesystem::path &cachePath = {});
        bool SavePipelineCache(const std::filesystem::path &cachePath = {}) const;
        vk::PipelineCache GetPipelineCache() const { return m_PipelineCache; }

        bool IsVulkanInstanceExtensionEnabled(const char *extensionName) const override;
        bool IsVulkanDeviceExtensionEnabled(const char *extensionName) const override;
        bool IsVulkanLayerEnabled(const char *layerName) const override;

        void GetEnabledVulkanInstanceExtensions(std::vector<std::string> &extensions) const override;
        void GetEnabledVulkanDeviceExtensions(std::vector<std::string> &extensions) const override;
        void GetEnabledVulkanLayers(std::vector<std::string> &layers) const override;

        bool CreateInstance();
        bool CreateWindowSurface();
        void InstallDebugCallback();
        bool PickPhysicalDevice();
        bool FindQueueFamilies(vk::PhysicalDevice physicalDevice);
        bool CreateVkDevice();
        bool CreateVkSwapChain();
        void DestroySwapChain();
        bool CreateOffscreenBuffers();
        void DestroyOffscreenBuffers(bool immediateRelease = true);
        void DestroyAllAuxSharedSurfaces();
        void ReleaseExpiredOffscreenSets();
#ifdef PLATFORM_WINDOWS
        bool InitWindowsSharedInterop();
        void DestroyWindowsSharedInterop();
#endif
        void CreateDescriptorPool();

        //
        // Validation helpers. The layer settings are collected once from "VulkanValidationSettings"
        // (plus the "IGNITE_VK_*" environment overrides) so the instance creation code stays readable
        // and individual checks can be turned off once they stop firing.
        //
        bool IsVulkanSyncValidationRequested() const;
        bool IsVulkanGpuValidationRequested() const;
        void CollectValidationLayerSettings(std::vector<vk::LayerSettingEXT> &settings,
            std::vector<VkBool32> &valueStorage) const;

        void WaitForIdle() override;

        nri::Device *GetDevice() const override { return m_Device; }
        nri::GraphicsAPI GetGraphicsAPI() const override { return nri::GraphicsAPI::VK; }
        const nri::CoreInterface &GetCoreInterface() const override { return m_NRI; }
        const nri::HelperInterface &GetHelperInterface() const override { return m_HelperNRI; }
        const nri::UpscalerInterface &GetUpscalerInterface() const override { return m_UpscalerNRI; }
        bool HasUpscalerInterface() const override { return m_HasUpscalerInterface; }
        bool IsUpscalerSupported(nri::UpscalerType type) const override
        {
            return m_HasUpscalerInterface && m_Device && m_UpscalerNRI.IsUpscalerSupported
                && m_UpscalerNRI.IsUpscalerSupported(*m_Device, type);
        }
        nri::Queue *GetGraphicsQueue() const override { return m_NriGraphicsQueue; }
        nri::Queue *GetComputeQueue() const override { return m_NriComputeQueue ? m_NriComputeQueue : m_NriGraphicsQueue; }
        nri::Queue *GetCopyQueue() const override { return m_NriCopyQueue ? m_NriCopyQueue : m_NriGraphicsQueue; }

        static DeviceManager_VK *GetInstance();

        struct VulkanExtensionSet
        {
            std::unordered_set<std::string> instance;
            std::unordered_set<std::string> layers;
            std::unordered_set<std::string> device;
        };

        // minimal set of required extensions
        VulkanExtensionSet enabledExtensions =
        {
            // instance
            {
                VK_KHR_GET_PHYSICAL_DEVICE_PROPERTIES_2_EXTENSION_NAME,
            },
            // layers
            { },
            // device
            { VK_KHR_MAINTENANCE1_EXTENSION_NAME }
        };

        // optional extensions
        VulkanExtensionSet optionalExtensions =
        {
            // instance
            {
                VK_EXT_DEBUG_UTILS_EXTENSION_NAME,
                VK_EXT_SAMPLER_FILTER_MINMAX_EXTENSION_NAME
            },
            // layers
            { },
            // device
            {
                VK_EXT_DEBUG_MARKER_EXTENSION_NAME,
                VK_EXT_DESCRIPTOR_INDEXING_EXTENSION_NAME,
                VK_KHR_COPY_COMMANDS_2_EXTENSION_NAME,
                VK_KHR_CREATE_RENDERPASS_2_EXTENSION_NAME,
                VK_KHR_DEPTH_STENCIL_RESOLVE_EXTENSION_NAME,
                VK_KHR_DYNAMIC_RENDERING_EXTENSION_NAME,
                VK_KHR_FORMAT_FEATURE_FLAGS_2_EXTENSION_NAME,
                VK_KHR_FRAGMENT_SHADING_RATE_EXTENSION_NAME,
                VK_KHR_MAINTENANCE2_EXTENSION_NAME,
                VK_KHR_MAINTENANCE_4_EXTENSION_NAME,
                VK_KHR_MULTIVIEW_EXTENSION_NAME,
                VK_KHR_SWAPCHAIN_MUTABLE_FORMAT_EXTENSION_NAME,
                VK_KHR_SYNCHRONIZATION_2_EXTENSION_NAME,
                VK_NV_MESH_SHADER_EXTENSION_NAME,
             }
        };

        std::unordered_set<std::string> m_RayTracingExtensions =
        {
            VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME,
            VK_KHR_BUFFER_DEVICE_ADDRESS_EXTENSION_NAME,
            VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME,
            VK_KHR_PIPELINE_LIBRARY_EXTENSION_NAME,
            VK_KHR_RAY_QUERY_EXTENSION_NAME,
        };

        std::string m_RendererString;
        vk::Instance m_VulkanInstance;
        uint32_t m_InstanceApiVersion = VK_API_VERSION_1_0;
        vk::DebugReportCallbackEXT m_DebugReportCallback;

        vk::PhysicalDevice m_VulkanPhysicalDevice;
        int m_GraphicsQueueFamily = -1;
        int m_ComputeQueueFamily = -1;
        int m_TransferQueueFamily = -1;
        int m_PresentQueueFamily = -1;

        vk::Device m_VulkanDevice;
        vk::Queue m_GraphicsQueue;
        vk::Queue m_ComputeQueue;
        vk::Queue m_TransferQueue;
        vk::Queue m_PresentQueue;

        vk::SurfaceKHR m_WindowSurface;
        vk::SurfaceFormatKHR m_SwapChainFormat;
        vk::SwapchainKHR m_SwapChain;
        vk::RenderPass m_RenderPass;

        vk::PipelineCache m_PipelineCache;
        std::filesystem::path m_PipelineCachePath;
        vk::DescriptorPool m_DescriptorPool;

        bool m_SwapChainMutableFormatSupported = false;
        bool m_DepthClampSupported = false;
        bool m_MultiViewportSupported = false;

        // Swapchain images
        std::vector<vk::Image> m_SwapchainImages;
        uint32_t m_SwapChainIndex = 0;

        // NRI Device, interfaces and queues
        nri::Device *m_Device = nullptr;
        nri::CoreInterface m_NRI{};
        nri::HelperInterface m_HelperNRI{};
        nri::UpscalerInterface m_UpscalerNRI{};
        bool m_HasUpscalerInterface = false;
        nri::RayTracingInterface m_RayTracingNRI{};
        bool m_HasRayTracingInterface = false;
        nri::WrapperVKInterface m_WrapperVK{};
        nri::Queue *m_NriGraphicsQueue = nullptr;
        nri::Queue *m_NriComputeQueue = nullptr;
        nri::Queue *m_NriCopyQueue = nullptr;

        // NRI Back buffers & depth buffers
        std::vector<Ref<RenderTarget>> m_BackBufferRenderTargets;
        std::vector<nri::Texture *> m_BackBufferTextures;
        std::vector<nri::Descriptor *> m_BackBufferRTVs;
        std::vector<nri::Texture *> m_DepthBufferTextures;
        std::vector<nri::Memory *> m_DepthBufferMemories;
        std::vector<nri::Descriptor *> m_DepthBufferDSVs;
        std::vector<nri::Memory *> m_OffscreenColorMemories;

#ifdef PLATFORM_WINDOWS
        // Windows D3D11 <-> Vulkan shared offscreen interop
        Microsoft::WRL::ComPtr<ID3D11Device> m_InteropD3D11Device;
        Microsoft::WRL::ComPtr<ID3D11Device5> m_InteropD3D11Device5;
        Microsoft::WRL::ComPtr<ID3D11Fence> m_InteropD3D11Fence;
        HANDLE m_SharedFenceHandle = nullptr;
        vk::Semaphore m_SharedFenceSemaphore;
        uint64_t m_SharedFenceValue = 0;
        uint64_t m_OffscreenSurfaceGeneration = 0;
        uint32_t m_LastPresentedBufferIndex = 0;
        bool m_UseSharedOffscreenInterop = false;
        bool m_WindowsInteropAttempted = false;

        std::vector<Microsoft::WRL::ComPtr<ID3D11Texture2D>> m_OffscreenD3D11Textures;
        std::vector<HANDLE> m_OffscreenSharedHandles;
        std::vector<vk::Image> m_OffscreenVkImages;
        std::vector<vk::DeviceMemory> m_OffscreenVkMemories;
        std::vector<uint64_t> m_OffscreenBufferFenceValues;
        bool m_HasPresentedCurrentGeneration = false;
        SharedSurfaceInfo m_LastValidSharedSurfaceInfo{};

        struct RetiredOffscreenSet
        {
            uint64_t retireAtFrame = 0;
            std::vector<Ref<RenderTarget>> renderTargets;
            std::vector<nri::Descriptor *> backBufferRTVs;
            std::vector<nri::Texture *> backBufferTextures;
            std::vector<nri::Memory *> colorMemories;
            std::vector<nri::Descriptor *> depthDSVs;
            std::vector<nri::Texture *> depthTextures;
            std::vector<nri::Memory *> depthMemories;
            std::vector<vk::Image> vkImages;
            std::vector<vk::DeviceMemory> vkMemories;
            std::vector<HANDLE> sharedHandles;
            std::vector<Microsoft::WRL::ComPtr<ID3D11Texture2D>> d3d11Textures;
        };
        std::vector<RetiredOffscreenSet> m_RetiredOffscreenSets;

        struct AuxSharedSurface
        {
            static constexpr uint32_t kBufferCount = 3;
            uint32_t width = 0;
            uint32_t height = 0;
            uint64_t generation = 0;
            uint32_t writeIndex = 0;
            uint32_t lastPresentedIndex = 0;
            bool renderedThisFrame = false;
            bool hasPresented = false;
            SharedSurfaceInfo lastValidInfo{};

            std::vector<Ref<RenderTarget>> renderTargets;
            std::vector<nri::Descriptor *> backBufferRTVs;
            std::vector<nri::Texture *> backBufferTextures;
            std::vector<nri::Descriptor *> depthDSVs;
            std::vector<nri::Texture *> depthTextures;
            std::vector<nri::Memory *> depthMemories;
            std::vector<vk::Image> vkImages;
            std::vector<vk::DeviceMemory> vkMemories;
            std::vector<HANDLE> sharedHandles;
            std::vector<Microsoft::WRL::ComPtr<ID3D11Texture2D>> d3d11Textures;
            std::vector<uint64_t> fenceValues;
        };
        std::unordered_map<uint32_t, AuxSharedSurface> m_AuxSharedSurfaces;
        uint64_t m_NextAuxSurfaceGeneration = 1;
#endif

        // Vulkan synchronization
        std::vector<vk::Semaphore> m_AcquireSemaphores;
        std::vector<vk::Semaphore> m_PresentSemaphores;
        std::vector<vk::Fence> m_InFlightFences;
        uint32_t m_CurrentFrame = 0;

        bool m_BufferDeviceAddressSupported = false;
        bool m_UpdateAfterBindSupported = false;
        bool m_ShaderFloat16Supported = false;
        bool m_ShaderBufferInt64AtomicsSupported = false;
        bool m_StorageImageExtendedFormatsSupported = false;
        bool m_RayQuerySupported = false;
        bool m_RayTracingPipelineSupported = false;

#if defined(VK_HEADER_VERSION) && (VK_HEADER_VERSION >= 301)
        typedef vk::detail::DynamicLoader VulkanDynamicLoader;
#else
        typedef vk::DynamicLoader VulkanDynamicLoader;
#endif

        std::unique_ptr<VulkanDynamicLoader> m_DynamicLoader;
    };
}

#endif
