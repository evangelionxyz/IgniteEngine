// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"

#include "ignite/graphics/window.hpp"
#include "ignite/graphics/texture.hpp"
#include "ignite/core/profiler/profiler.hpp"

#include "device_manager_vk.hpp"
#include "device_manager.hpp"
#include "ignite/core/vfs/pack_file_system.hpp"
#include "ignite/graphics/gpu_upload_sync.hpp"

#include <cstring>
#include <fstream>

#include <SDL3/SDL_vulkan.h>

// Define the Vulkan dynamic dispatcher - this needs to occur in exactly one cpp file in the program.
VULKAN_HPP_DEFAULT_DISPATCH_LOADER_DYNAMIC_STORAGE

namespace ignite
{
    static constexpr uint32_t kComputeQueueIndex = 0;
    static constexpr uint32_t kGraphicsQueueIndex = 0;
    static constexpr uint32_t kPresentQueueIndex = 0;
    static constexpr uint32_t kTransferQueueIndex = 0;

#define CHECK(a) if (!(a)) { return false; }

    static std::vector<const char *> StringSetToVector(const std::unordered_set<std::string> &set)
    {
        std::vector<const char *> ret;
        ret.reserve(set.size());
        for (const auto &s : set)
            ret.push_back(s.c_str());
        return ret;
    }

    template<typename T>
    static std::vector<T> SetToVector(const std::unordered_set<T> &set)
    {
        std::vector<T> ret;
        ret.reserve(set.size());
        for (const auto &s : set)
            ret.push_back(s);
        return ret;
    }

    static VKAPI_ATTR VkBool32 VKAPI_CALL VkDebugReportCallback(vk::DebugReportFlagsEXT flags, vk::DebugReportObjectTypeEXT objType,
        uint64_t obj, size_t location, int32_t code, const char *layerPrefix, const char *msg, void *userData)
    {
        if (auto manager = (DeviceManager_VK*)userData)
        {
            const auto &ignored = manager->GetDeviceParameters().ignoreVulkanValidationMessageLocations;
            const auto found = std::find(ignored.begin(), ignored.end(), location);
            if (found != ignored.end())
                return VK_FALSE;
        }

        LOG_WARN("[VULKAN: Location={} code {}, layerPrefix='{}'] \n\t{}\n", location, code, layerPrefix, msg);
        return VK_FALSE;
    }

    static DeviceManager_VK *s_VulkanDeviceInstance = nullptr;

    DeviceManager *DeviceManager::CreateVK(Window *window, const DeviceParameters &params)
    {
        s_VulkanDeviceInstance = new DeviceManager_VK(window, params);
        return s_VulkanDeviceInstance;
    }

    DeviceManager_VK *DeviceManager_VK::GetInstance()
    {
        return s_VulkanDeviceInstance;
    }

    DeviceManager_VK::DeviceManager_VK(Window* window, const DeviceParameters& params)
    {
        m_Window = window;
        m_DeviceParameters = params;
    }

    bool DeviceManager_VK::EnumerateAdapters(std::vector<AdapterInfo> &outAdapters)
    {
        if (!m_VulkanInstance)
            return false;

        std::vector<vk::PhysicalDevice> devices = m_VulkanInstance.enumeratePhysicalDevices();
        outAdapters.clear();

        for (auto physicalDevice : devices)
        {
            vk::PhysicalDeviceProperties2 properties2;
            vk::PhysicalDeviceIDProperties idProperties;
            properties2.pNext = &idProperties;
            physicalDevice.getProperties2(&properties2);

            auto const &properties = properties2.properties;

            AdapterInfo adapterInfo;
            adapterInfo.name = properties.deviceName.data();
            adapterInfo.vendorID = properties.vendorID;
            adapterInfo.deviceID = properties.deviceID;
            adapterInfo.vkPhysicalDevice = physicalDevice;
            adapterInfo.dedicatedVideoMemory = 0;

            std::array<uint8_t, 16> uuid;
            static_assert(uuid.size() == idProperties.deviceUUID.size());
            memcpy(uuid.data(), idProperties.deviceUUID.data(), uuid.size());
            adapterInfo.uuid = uuid;

            if (idProperties.deviceLUIDValid)
            {
                std::array<uint8_t, 8> luid;
                static_assert(luid.size() == idProperties.deviceLUID.size());
                memcpy(luid.data(), idProperties.deviceLUID.data(), luid.size());
                adapterInfo.luid = luid;
            }

            // Go through the memory types to figure out the amount of VRAM on this physical device.
            vk::PhysicalDeviceMemoryProperties memoryProperties = physicalDevice.getMemoryProperties();
            for (uint32_t heapIndex = 0; heapIndex < memoryProperties.memoryHeapCount; ++heapIndex)
            {
                vk::MemoryHeap const &heap = memoryProperties.memoryHeaps[heapIndex];
                if (heap.flags & vk::MemoryHeapFlagBits::eDeviceLocal)
                {
                    adapterInfo.dedicatedVideoMemory += heap.size;
                }
            }

            outAdapters.push_back(std::move(adapterInfo));
        }

        return true;
    }

    bool DeviceManager_VK::CreateInstanceInternal()
    {
        if (m_DeviceParameters.enableDebugRuntime)
        {
            enabledExtensions.instance.insert(VK_EXT_DEBUG_REPORT_EXTENSION_NAME);
            enabledExtensions.instance.insert(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);

            enabledExtensions.layers.insert("VK_LAYER_KHRONOS_validation");
            // "VK_LAYER_KHRONOS_synchronization2" is deprecated and no longer ships with the modern
            // validation layers; synchronization validation is requested through
            // "VK_EXT_validation_features" instead (see below).
        }

        if (m_DeviceParameters.enableDebugRuntime
            || IsVulkanSyncValidationRequested()
            || IsVulkanGpuValidationRequested())
        {
            enabledExtensions.layers.insert("VK_LAYER_KHRONOS_validation");
            // All per-check toggles below are delivered as VkLayerSettingsCreateInfoEXT, which needs this
            // instance extension. It lives on the validation layer, so it is resolved in "CreateInstance".
            optionalExtensions.instance.insert(VK_EXT_LAYER_SETTINGS_EXTENSION_NAME);
        }

        if (IsVulkanSyncValidationRequested())
        {
            optionalExtensions.instance.insert(VK_EXT_VALIDATION_FEATURES_EXTENSION_NAME);
        }

        m_DynamicLoader = std::make_unique<VulkanDynamicLoader>(m_DeviceParameters.vulkanLibraryName);

        PFN_vkGetInstanceProcAddr vkGetInstanceProcAddr = m_DynamicLoader->getProcAddress<PFN_vkGetInstanceProcAddr>("vkGetInstanceProcAddr");

        VULKAN_HPP_DEFAULT_DISPATCHER.init(vkGetInstanceProcAddr);

        return CreateInstance();
    }

    bool DeviceManager_VK::CreateDevice()
    {
        if (m_DeviceParameters.enableDebugRuntime)
        {
            InstallDebugCallback();
        }

        // add device extensions requested by the user
        for (const std::string &name : m_DeviceParameters.requiredVulkanDeviceExtensions)
        {
            enabledExtensions.device.insert(name);
        }
        for (const std::string &name : m_DeviceParameters.optionalVulkanDeviceExtensions)
        {
            optionalExtensions.device.insert(name);
        }

        if (!m_DeviceParameters.headlessDevice)
        {
#ifndef IGN_PLATFORM_ANDROID
            // Need to adjust the swap chain format before creating the device because it affects physical device selection
            // and matches D3D11/DXGI BGRA8_UNORM for Windows shared offscreen interop.
            if (m_DeviceParameters.swapChainFormat == nri::Format::RGBA8_SRGB)
                m_DeviceParameters.swapChainFormat = nri::Format::BGRA8_SRGB;
            else if (m_DeviceParameters.swapChainFormat == nri::Format::RGBA8_UNORM)
                m_DeviceParameters.swapChainFormat = nri::Format::BGRA8_UNORM;
#endif
        }

        if (!m_DeviceParameters.headlessDevice && !m_DeviceParameters.offscreen)
        {
            CHECK(CreateWindowSurface())
        }

        CHECK(PickPhysicalDevice())
        CHECK(FindQueueFamilies(m_VulkanPhysicalDevice))
        CHECK(CreateVkDevice())

        CreateDescriptorPool();

        auto vecInstanceExt = StringSetToVector(enabledExtensions.instance);
        auto vecLayers = StringSetToVector(enabledExtensions.layers);
        auto vecDeviceExt = StringSetToVector(enabledExtensions.device);

        std::vector<nri::QueueFamilyVKDesc> queueFamilies;
        queueFamilies.push_back({ 1, nri::QueueType::GRAPHICS, static_cast<uint32_t>(m_GraphicsQueueFamily) });
        if (m_DeviceParameters.enableComputeQueue && m_ComputeQueueFamily != -1)
        {
            queueFamilies.push_back({ 1, nri::QueueType::COMPUTE, static_cast<uint32_t>(m_ComputeQueueFamily) });
        }
        if (m_DeviceParameters.enableCopyQueue && m_TransferQueueFamily != -1)
        {
            queueFamilies.push_back({ 1, nri::QueueType::COPY, static_cast<uint32_t>(m_TransferQueueFamily) });
        }

        nri::VKExtensions vkExt{};
        vkExt.instanceExtensions = vecInstanceExt.data();
        vkExt.instanceExtensionNum = static_cast<uint32_t>(vecInstanceExt.size());
        vkExt.deviceExtensions = vecDeviceExt.data();
        vkExt.deviceExtensionNum = static_cast<uint32_t>(vecDeviceExt.size());

        const vk::PhysicalDeviceProperties physProps = m_VulkanPhysicalDevice.getProperties();
        const uint32_t effectiveVersion = std::min(m_InstanceApiVersion, physProps.apiVersion);
        const uint8_t effectiveMinor = static_cast<uint8_t>(VK_API_VERSION_MINOR(effectiveVersion));

        nri::DeviceCreationVKDesc deviceCreationVKDesc{};
        deviceCreationVKDesc.callbackInterface = DefaultMessageCallback::GetInterface();
        deviceCreationVKDesc.vkInstance = (VKHandle)(VkInstance)m_VulkanInstance;
        deviceCreationVKDesc.vkDevice = (VKHandle)(VkDevice)m_VulkanDevice;
        deviceCreationVKDesc.vkPhysicalDevice = (VKHandle)(VkPhysicalDevice)m_VulkanPhysicalDevice;
        deviceCreationVKDesc.queueFamilies = queueFamilies.data();
        deviceCreationVKDesc.queueFamilyNum = static_cast<uint32_t>(queueFamilies.size());
#ifdef IGN_PLATFORM_ANDROID
        deviceCreationVKDesc.minorVersion = std::min<uint8_t>(effectiveMinor, 3);
#else
        deviceCreationVKDesc.minorVersion = 2;
#endif
        deviceCreationVKDesc.vkExtensions = vkExt;
        deviceCreationVKDesc.vkBindingOffsets = { 128, 0, 256, 384 };
        deviceCreationVKDesc.enableNRIValidation = m_DeviceParameters.enableNRIValidation || m_DeviceParameters.enableNvrhiValidationLayer;

        nri::Result res = nriCreateDeviceFromVKDevice(deviceCreationVKDesc, m_Device);
        if (res != nri::Result::SUCCESS)
        {
            LOG_ERROR("Failed to create NRI device from Vulkan device");
            return false;
        }

        if (nriGetInterface(*m_Device, NRI_INTERFACE(nri::CoreInterface), &m_NRI) != nri::Result::SUCCESS)
        {
            LOG_ERROR("Failed to get NRI CoreInterface");
            return false;
        }

        if (nriGetInterface(*m_Device, NRI_INTERFACE(nri::HelperInterface), &m_HelperNRI) != nri::Result::SUCCESS)
        {
            LOG_ERROR("Failed to get NRI HelperInterface");
            return false;
        }

        if (nriGetInterface(*m_Device, NRI_INTERFACE(nri::WrapperVKInterface), &m_WrapperVK) != nri::Result::SUCCESS)
        {
            LOG_ERROR("Failed to get NRI WrapperVKInterface");
            return false;
        }

        if (nriGetInterface(*m_Device, NRI_INTERFACE(nri::UpscalerInterface), &m_UpscalerNRI) == nri::Result::SUCCESS)
        {
            m_HasUpscalerInterface = true;
            LOG_INFO("[Vulkan Device] NRI UpscalerInterface ready (FSR supported: {})",
                m_UpscalerNRI.IsUpscalerSupported(*m_Device, nri::UpscalerType::FSR));
        }
        else
        {
            m_HasUpscalerInterface = false;
            LOG_WARN("[Vulkan Device] NRI UpscalerInterface unavailable");
        }

        if (m_RayQuerySupported && nriGetInterface(*m_Device, NRI_INTERFACE(nri::RayTracingInterface), &m_RayTracingNRI) == nri::Result::SUCCESS)
        {
            m_HasRayTracingInterface = true;
            LOG_INFO("[Vulkan Device] NRI RayTracingInterface ready (inline RayQuery: true, RT pipeline: {})",
                m_RayTracingPipelineSupported);
        }
        else
        {
            m_HasRayTracingInterface = false;
            if (m_RayQuerySupported)
            {
                LOG_WARN("[Vulkan Device] NRI RayTracingInterface unavailable; falling back to Compute HLBVH");
            }
        }

        if (m_NRI.GetQueue(*m_Device, nri::QueueType::GRAPHICS, 0, m_NriGraphicsQueue) != nri::Result::SUCCESS)
        {
            LOG_ERROR("Failed to get NRI graphics queue");
            return false;
        }

        if (m_DeviceParameters.enableComputeQueue && m_ComputeQueueFamily != -1)
        {
            m_NRI.GetQueue(*m_Device, nri::QueueType::COMPUTE, 0, m_NriComputeQueue);
        }
        if (m_DeviceParameters.enableCopyQueue && m_TransferQueueFamily != -1)
        {
            m_NRI.GetQueue(*m_Device, nri::QueueType::COPY, 0, m_NriCopyQueue);
        }

        const auto &devDesc = m_NRI.GetDeviceDesc(*m_Device);
        LOG_INFO("[Vulkan Device] Initialized NRI device with {} (Adapter: {})", nriGetGraphicsAPIString(devDesc.graphicsAPI), devDesc.adapterDesc.name);

        return true;
    }

    bool DeviceManager_VK::CreateSwapChain()
    {
        if (m_DeviceParameters.headlessDevice)
            return true;

        if (m_DeviceParameters.offscreen)
        {
            return CreateOffscreenBuffers();
        }

        CHECK(CreateVkSwapChain())

        if (m_PresentSemaphores.empty())
        {
            const uint32_t maxFrames = m_DeviceParameters.maxFramesInFlight;
            m_PresentSemaphores.reserve(maxFrames);
            m_AcquireSemaphores.reserve(maxFrames);
            m_InFlightFences.reserve(maxFrames);
            for (uint32_t i = 0; i < maxFrames; ++i)
            {
                m_PresentSemaphores.push_back(m_VulkanDevice.createSemaphore(vk::SemaphoreCreateInfo()));
                m_AcquireSemaphores.push_back(m_VulkanDevice.createSemaphore(vk::SemaphoreCreateInfo()));
                m_InFlightFences.push_back(m_VulkanDevice.createFence(vk::FenceCreateInfo(vk::FenceCreateFlagBits::eSignaled)));
            }
        }

        return true;
    }

    void DeviceManager_VK::DestroyDeviceAndSwapChain()
    {
        WaitForIdle();

        if (m_DeviceParameters.offscreen)
        {
            DestroyOffscreenBuffers(true);
#ifdef PLATFORM_WINDOWS
            DestroyWindowsSharedInterop();
#endif
        }
        else
        {
            DestroySwapChain();
        }

        for (auto &semaphore : m_PresentSemaphores)
        {
            if (semaphore)
            {
                m_VulkanDevice.destroySemaphore(semaphore);
                semaphore = nullptr;
            }
        }
        m_PresentSemaphores.clear();

        for (auto &semaphore : m_AcquireSemaphores)
        {
            if (semaphore)
            {
                m_VulkanDevice.destroySemaphore(semaphore);
                semaphore = nullptr;
            }
        }
        m_AcquireSemaphores.clear();

        for (auto &fence : m_InFlightFences)
        {
            if (fence)
            {
                m_VulkanDevice.destroyFence(fence);
                fence = nullptr;
            }
        }
        m_InFlightFences.clear();

        if (m_DescriptorPool)
        {
            m_VulkanDevice.destroyDescriptorPool(m_DescriptorPool);
            m_DescriptorPool = nullptr;
        }

        m_RendererString.clear();

        if (m_Device)
        {
            m_NRI.DeviceWaitIdle(m_Device);
            nriDestroyDevice(m_Device);
            m_Device = nullptr;
            m_NriGraphicsQueue = nullptr;
            m_NriComputeQueue = nullptr;
            m_NriCopyQueue = nullptr;
        }

        if (m_VulkanDevice)
        {
            if (m_PipelineCache)
            {
                SavePipelineCache();
                m_VulkanDevice.destroyPipelineCache(m_PipelineCache);
                m_PipelineCache = nullptr;
            }
            m_VulkanDevice.destroy();
            m_VulkanDevice = nullptr;
        }

        // destroy instance
        if (m_WindowSurface)
        {
            assert(m_VulkanInstance);
            m_VulkanInstance.destroySurfaceKHR(m_WindowSurface);
            m_WindowSurface = nullptr;
        }

        if (m_DebugReportCallback)
        {
            m_VulkanInstance.destroyDebugReportCallbackEXT(m_DebugReportCallback);
            m_DebugReportCallback = nullptr;
        }

        if (m_VulkanInstance)
        {
            m_VulkanInstance.destroy();
            m_VulkanInstance = nullptr;
        }
    }

    void DeviceManager_VK::ResizeSwapChain()
    {
        if (m_VulkanDevice)
        {
            if (m_DeviceParameters.offscreen)
            {
                CreateOffscreenBuffers();
            }
            else
            {
                CreateVkSwapChain();
            }
        }
    }

    nri::Texture *DeviceManager_VK::GetCurrentBackBuffer()
    {
        return GetBackBuffer(GetCurrentBackBufferIndex());
    }

    nri::Texture *DeviceManager_VK::GetBackBuffer(uint32_t index)
    {
        if (index < m_BackBufferTextures.size())
            return m_BackBufferTextures[index];
        return nullptr;
    }

    nri::Texture *DeviceManager_VK::GetBackDepthBuffer(uint32_t index)
    {
        if (index < m_DepthBufferTextures.size())
            return m_DepthBufferTextures[index];
        return nullptr;
    }

    nri::Descriptor *DeviceManager_VK::GetCurrentBackBufferRTV()
    {
        return GetBackBufferRTV(GetCurrentBackBufferIndex());
    }

    nri::Descriptor *DeviceManager_VK::GetBackBufferRTV(uint32_t index)
    {
        if (index < m_BackBufferRTVs.size())
            return m_BackBufferRTVs[index];
        return nullptr;
    }

    nri::Descriptor *DeviceManager_VK::GetCurrentBackDepthBufferDSV()
    {
        return GetBackDepthBufferDSV(GetCurrentBackBufferIndex());
    }

    nri::Descriptor *DeviceManager_VK::GetBackDepthBufferDSV(uint32_t index)
    {
        if (index < m_DepthBufferDSVs.size())
            return m_DepthBufferDSVs[index];
        return nullptr;
    }

    uint32_t DeviceManager_VK::GetCurrentBackBufferIndex()
    {
        return m_SwapChainIndex;
    }

    uint32_t DeviceManager_VK::GetBackBufferCount()
    {
        return static_cast<uint32_t>(m_BackBufferTextures.size());
    }

    RenderTarget *DeviceManager_VK::GetCurrentBackBufferRenderTarget()
    {
        return GetBackBufferRenderTarget(GetCurrentBackBufferIndex());
    }

    RenderTarget *DeviceManager_VK::GetBackBufferRenderTarget(uint32_t index)
    {
        if (index < m_BackBufferRenderTargets.size())
            return m_BackBufferRenderTargets[index].get();
        return nullptr;
    }

    bool DeviceManager_VK::BeginFrame()
    {
        if (m_DeviceParameters.headlessDevice)
            return true;

        if (m_DeviceParameters.offscreen)
        {
#ifdef PLATFORM_WINDOWS
            ReleaseExpiredOffscreenSets();
#endif
            if (m_BackBufferTextures.empty())
                return false;

            m_SwapChainIndex = (m_SwapChainIndex + 1) % m_BackBufferTextures.size();

#ifdef PLATFORM_WINDOWS
            if (m_UseSharedOffscreenInterop && m_SharedFenceSemaphore && m_SwapChainIndex < m_OffscreenBufferFenceValues.size())
            {
                const uint64_t waitValue = m_OffscreenBufferFenceValues[m_SwapChainIndex];
                if (waitValue > 0)
                {
                    vk::SemaphoreWaitInfo waitInfo{};
                    waitInfo.semaphoreCount = 1;
                    waitInfo.pSemaphores = &m_SharedFenceSemaphore;
                    waitInfo.pValues = &waitValue;
                    (void)m_VulkanDevice.waitSemaphores(waitInfo, UINT64_MAX);
                }
            }
#endif
            return true;
        }

        if (m_InFlightFences.empty())
            return false;

        // Wait for previous frame in flight
        {
            IGN_PROFILE_SCOPE("DeviceManager_VK::BeginFrame::WaitInFlightFence");
            (void)m_VulkanDevice.waitForFences(1, &m_InFlightFences[m_CurrentFrame], VK_TRUE, UINT64_MAX);
        }
        vk::Result resetRes = m_VulkanDevice.resetFences(1, &m_InFlightFences[m_CurrentFrame]); (void)resetRes;

        const auto &acquireSemaphore = m_AcquireSemaphores[m_CurrentFrame];

        vk::Result res = vk::Result::eErrorUnknown;
        if (m_SwapChain)
        {
            IGN_PROFILE_SCOPE("DeviceManager_VK::BeginFrame::AcquireNextImage");
            for (int attempt = 0; attempt < 3; ++attempt)
            {
                res = m_VulkanDevice.acquireNextImageKHR(
                    m_SwapChain,
                    std::numeric_limits<uint64_t>::max(),
                    acquireSemaphore,
                    vk::Fence(),
                    &m_SwapChainIndex);

                if (res == vk::Result::eErrorOutOfDateKHR)
                {
                    ResizeSwapChain();
                    return false;
                }

                if (res == vk::Result::eSuccess || res == vk::Result::eSuboptimalKHR)
                    break;
            }
        }
        

        if (res == vk::Result::eSuccess || res == vk::Result::eSuboptimalKHR)
        {
            // Defer the acquire binary semaphore wait directly onto the first graphics QueueSubmit
            // of this frame, eliminating an empty WDDM vkQueueSubmit + eAllCommands stall.
            if (m_NriGraphicsQueue && m_WrapperVK.ExchangeQueueWaitSemaphoreVK)
            {
                m_WrapperVK.ExchangeQueueWaitSemaphoreVK(
                    *m_NriGraphicsQueue,
                    reinterpret_cast<VKNonDispatchableHandle>(static_cast<VkSemaphore>(acquireSemaphore)),
                    VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT);
            }
            else
            {
                vk::PipelineStageFlags waitStage = vk::PipelineStageFlagBits::eColorAttachmentOutput;
                vk::SubmitInfo submitInfo{};
                submitInfo.waitSemaphoreCount = 1;
                submitInfo.pWaitSemaphores = &acquireSemaphore;
                submitInfo.pWaitDstStageMask = &waitStage;

                IGN_PROFILE_SCOPE("DeviceManager_VK::BeginFrame::SubmitAcquireWait");
                std::lock_guard<std::mutex> queueLock(GPUUploadSync::GetQueueMutex());
                vk::Result submitRes = m_GraphicsQueue.submit(1, &submitInfo, vk::Fence()); (void)submitRes;
            }

            return true;
        }

        return false;
    }

    bool DeviceManager_VK::Present()
    {
        if (m_DeviceParameters.headlessDevice)
            return true;

        if (m_DeviceParameters.offscreen)
        {
#ifdef PLATFORM_WINDOWS
            if (m_UseSharedOffscreenInterop && m_SharedFenceSemaphore)
            {
                ++m_SharedFenceValue;
                const uint64_t signalValue = m_SharedFenceValue;

                vk::TimelineSemaphoreSubmitInfo timelineInfo{};
                timelineInfo.signalSemaphoreValueCount = 1;
                timelineInfo.pSignalSemaphoreValues = &signalValue;

                vk::SubmitInfo submitInfo{};
                submitInfo.pNext = &timelineInfo;
                submitInfo.signalSemaphoreCount = 1;
                submitInfo.pSignalSemaphores = &m_SharedFenceSemaphore;

                {
                    std::lock_guard<std::mutex> queueLock(GPUUploadSync::GetQueueMutex());
                    (void)m_GraphicsQueue.submit(1, &submitInfo, vk::Fence());
                }

                if (m_SwapChainIndex < m_OffscreenBufferFenceValues.size())
                {
                    m_OffscreenBufferFenceValues[m_SwapChainIndex] = signalValue;
                }
                m_LastPresentedBufferIndex = m_SwapChainIndex;
                m_HasPresentedCurrentGeneration = true;
                if (m_LastPresentedBufferIndex < m_OffscreenSharedHandles.size())
                {
                    m_LastValidSharedSurfaceInfo.sharedTextureHandle = (void *)m_OffscreenSharedHandles[m_LastPresentedBufferIndex];
                    m_LastValidSharedSurfaceInfo.sharedFenceHandle = (void *)m_SharedFenceHandle;
                    m_LastValidSharedSurfaceInfo.fenceValue = signalValue;
                    m_LastValidSharedSurfaceInfo.surfaceGeneration = m_OffscreenSurfaceGeneration;
                    m_LastValidSharedSurfaceInfo.width = m_DeviceParameters.backBufferWidth;
                    m_LastValidSharedSurfaceInfo.height = m_DeviceParameters.backBufferHeight;
                    m_LastValidSharedSurfaceInfo.dxgiFormat = static_cast<uint32_t>(DXGI_FORMAT_B8G8R8A8_UNORM);
                    m_LastValidSharedSurfaceInfo.bufferIndex = m_LastPresentedBufferIndex;
                }

                for (auto &[auxId, aux] : m_AuxSharedSurfaces)
                {
                    (void)auxId;
                    if (!aux.renderedThisFrame || aux.sharedHandles.empty())
                        continue;

                    if (aux.writeIndex < aux.fenceValues.size())
                    {
                        aux.fenceValues[aux.writeIndex] = signalValue;
                    }
                    aux.lastPresentedIndex = aux.writeIndex;
                    aux.hasPresented = true;
                    aux.renderedThisFrame = false;
                    if (aux.lastPresentedIndex < aux.sharedHandles.size())
                    {
                        aux.lastValidInfo.sharedTextureHandle = (void *)aux.sharedHandles[aux.lastPresentedIndex];
                        aux.lastValidInfo.sharedFenceHandle = (void *)m_SharedFenceHandle;
                        aux.lastValidInfo.fenceValue = signalValue;
                        aux.lastValidInfo.surfaceGeneration = aux.generation;
                        aux.lastValidInfo.width = aux.width;
                        aux.lastValidInfo.height = aux.height;
                        aux.lastValidInfo.dxgiFormat = static_cast<uint32_t>(DXGI_FORMAT_B8G8R8A8_UNORM);
                        aux.lastValidInfo.bufferIndex = aux.lastPresentedIndex;
                    }
                }
            }
#endif
            m_FrameIndex++;
            return true;
        }

        IGN_PROFILE_FUNCTION();
        const auto &presentSemaphore = m_PresentSemaphores[m_CurrentFrame];

        vk::Semaphore pendingAcquireWait = vk::Semaphore();
        if (m_NriGraphicsQueue && m_WrapperVK.ExchangeQueueWaitSemaphoreVK)
        {
            pendingAcquireWait = (VkSemaphore)m_WrapperVK.ExchangeQueueWaitSemaphoreVK(*m_NriGraphicsQueue, 0, 0);
        }

        // Submit sync on graphics queue to signal present semaphore and in-flight fence after rendering
        vk::PipelineStageFlags waitStage = vk::PipelineStageFlagBits::eColorAttachmentOutput;
        vk::SubmitInfo submitInfo{};
        if (pendingAcquireWait)
        {
            submitInfo.waitSemaphoreCount = 1;
            submitInfo.pWaitSemaphores = &pendingAcquireWait;
            submitInfo.pWaitDstStageMask = &waitStage;
        }
        submitInfo.signalSemaphoreCount = 1;
        submitInfo.pSignalSemaphores = &presentSemaphore;

        {
            IGN_PROFILE_SCOPE("DeviceManager_VK::Present::SignalSubmit");
            std::lock_guard<std::mutex> queueLock(GPUUploadSync::GetQueueMutex());
            vk::Result submitRes = m_GraphicsQueue.submit(1, &submitInfo, m_InFlightFences[m_CurrentFrame]); (void)submitRes;
        }

        vk::PresentInfoKHR info = vk::PresentInfoKHR()
            .setWaitSemaphoreCount(1)
            .setPWaitSemaphores(&presentSemaphore)
            .setSwapchainCount(1)
            .setPSwapchains(&m_SwapChain)
            .setPImageIndices(&m_SwapChainIndex);

        vk::Result res;
        {
            std::lock_guard<std::mutex> queueLock(GPUUploadSync::GetQueueMutex());
            IGN_PROFILE_SCOPE("DeviceManager_VK::Present::PresentKHR");
            res = m_PresentQueue.presentKHR(&info);
        }

#ifdef IGN_PLATFORM_ANDROID
        if (res == vk::Result::eErrorOutOfDateKHR)
#else
        if (res == vk::Result::eErrorOutOfDateKHR || res == vk::Result::eSuboptimalKHR)
#endif
        {
            ResizeSwapChain();
        }

        m_CurrentFrame = (m_CurrentFrame + 1) % m_DeviceParameters.maxFramesInFlight;
        m_FrameIndex++;

        return (res == vk::Result::eSuccess || res == vk::Result::eSuboptimalKHR);
    }

    const char *DeviceManager_VK::GetRendererString() const
    {
        return m_RendererString.c_str();
    }

    bool DeviceManager_VK::IsVulkanInstanceExtensionEnabled(const char *extensionName) const
    {
        return enabledExtensions.instance.contains(extensionName);
    }

    bool DeviceManager_VK::IsVulkanDeviceExtensionEnabled(const char *extensionName) const
    {
        return enabledExtensions.device.contains(extensionName);
    }

    bool DeviceManager_VK::IsVulkanLayerEnabled(const char *layerName) const
    {
        return enabledExtensions.layers.contains(layerName);
    }

    void DeviceManager_VK::GetEnabledVulkanInstanceExtensions(std::vector<std::string> &extensions) const
    {
        for (const auto &ext : enabledExtensions.instance)
            extensions.push_back(ext);
    }

    void DeviceManager_VK::GetEnabledVulkanDeviceExtensions(std::vector<std::string> &extensions) const
    {
        for (const auto &ext : enabledExtensions.device)
            extensions.push_back(ext);
    }

    void DeviceManager_VK::GetEnabledVulkanLayers(std::vector<std::string> &layers) const
    {
        for (const auto &ext : enabledExtensions.layers)
            layers.push_back(ext);
    }

    namespace
    {
        // Reads a boolean-ish environment variable. Returns "-1" when it is not set.
        int ReadBoolEnv(const char *name)
        {
            const char *raw = std::getenv(name);
            if (!raw)
                return -1;

            const std::string_view text(raw);
            return (text == "1" || text == "true" || text == "on") ? 1 : 0;
        }
    }

    bool DeviceManager_VK::IsVulkanSyncValidationRequested() const
    {
        if (m_DeviceParameters.enableVulkanSyncValidation || m_DeviceParameters.vkValidation.synchronization)
            return true;

        return ReadBoolEnv("IGNITE_VK_SYNC_VALIDATION") == 1;
    }

    bool DeviceManager_VK::IsVulkanGpuValidationRequested() const
    {
        if (m_DeviceParameters.enableGPUValidation || m_DeviceParameters.vkValidation.gpuAssisted)
            return true;

        return ReadBoolEnv("IGNITE_VK_GPU_VALIDATION") == 1;
    }

    void DeviceManager_VK::CollectValidationLayerSettings(std::vector<vk::LayerSettingEXT> &settings,
        std::vector<VkBool32> &valueStorage) const
    {
        settings.clear();
        valueStorage.clear();

        const VulkanValidationSettings &cfg = m_DeviceParameters.vkValidation;

        // GPU-AV and core validation running together is extremely slow and the layer reports a
        // VALIDATION-SETTINGS warning about it. GPU-AV takes precedence; core validation is only
        // enabled while GPU-AV is off.
        const bool gpuAssisted = IsVulkanGpuValidationRequested();
        const bool coreValidation = cfg.core && !gpuAssisted;

        struct Entry
        {
            const char *name;
            bool enabled;
        };

        const Entry entries[] = {
            { "validate_core", coreValidation },
            { "validate_sync", IsVulkanSyncValidationRequested() },
            { "validate_best_practices", cfg.bestPractices },
            { "thread_safety", cfg.threadSafety },
            { "stateless_param", cfg.statelessParameters },
            { "object_lifetime", cfg.objectLifetime },
            { "unique_handles", cfg.uniqueHandles },
            // Synchronization validation always parses SPIR-V to learn read/write access, so it warns when
            // shader validation is explicitly off. Keep it on while sync validation runs.
            { "check_shaders", cfg.shaderValidation || IsVulkanSyncValidationRequested() },
            { "gpuav_enable", gpuAssisted },
            { "printf_enable", cfg.debugPrintf },
            // GPU-AV sub-checks for features this engine never enables. Leaving them at the layer default
            // ("on") makes the layer announce that it had to disable unsupported instrumentation itself.
            // Note: this layer version has no "gpuav_validate_ray_hit_object" setting key - only the
            // internal flag behind "gpuav_validate_ray_query" and "gpuav_mesh_shading" exist.
            { "gpuav_validate_ray_query", gpuAssisted && cfg.gpuAssistedRayQuery },
            { "gpuav_mesh_shading", gpuAssisted && cfg.gpuAssistedMeshShading },
            { "gpuav_force_on_robustness", gpuAssisted },
        };

        // The layer dereferences "pValues" lazily during "vkCreateInstance", so the backing storage must
        // outlive this call. It belongs to the caller's vector for that reason.
        valueStorage.reserve(std::size(entries));
        for (const Entry &entry : entries)
            valueStorage.push_back(entry.enabled ? VK_TRUE : VK_FALSE);

        settings.reserve(std::size(entries));
        for (size_t i = 0; i < std::size(entries); ++i)
        {
            settings.push_back(vk::LayerSettingEXT{
                "VK_LAYER_KHRONOS_validation",
                entries[i].name,
                vk::LayerSettingTypeEXT::eBool32,
                1,
                &valueStorage[i] });
        }
    }

    bool DeviceManager_VK::CreateInstance()
    {
        if (!m_DeviceParameters.headlessDevice)
        {
            uint32_t extCount;
            const auto extensions = SDL_Vulkan_GetInstanceExtensions(&extCount);
            LOG_ASSERT(extensions, " Failed to get required instance extensions");

            for (uint32_t i = 0; i < extCount; ++i)
            {
                enabledExtensions.instance.insert(std::string(extensions[i]));
            }
        }

        // add instance extensions requested by the user
        for (const std::string& name : m_DeviceParameters.requiredVulkanInstanceExtensions)
        {
            enabledExtensions.instance.insert(name);
        }

        for (const std::string& name : m_DeviceParameters.optionalVulkanInstanceExtensions)
        {
            optionalExtensions.instance.insert(name);
        }

        // add layers requested by the user
        for (const std::string& name : m_DeviceParameters.requiredVulkanLayers)
        {
            enabledExtensions.layers.insert(name);
        }

        for (const std::string& name : m_DeviceParameters.optionalVulkanLayers)
        {
            optionalExtensions.layers.insert(name);
        }

        std::unordered_set<std::string> requiredExtensions = enabledExtensions.instance;

        // figure out which optional extensions are supported
        for (const auto& instanceExt : vk::enumerateInstanceExtensionProperties())
        {
            const std::string name = instanceExt.extensionName;
            if (optionalExtensions.instance.contains(name))
                enabledExtensions.instance.insert(name);

            requiredExtensions.erase(name);
        }
        if (enabledExtensions.layers.contains("VK_LAYER_KHRONOS_validation"))
        {
            try
            {
                for (const auto& layerExt : vk::enumerateInstanceExtensionProperties(std::string("VK_LAYER_KHRONOS_validation")))
                {
                    const std::string name = layerExt.extensionName;
                    if (optionalExtensions.instance.contains(name))
                        enabledExtensions.instance.insert(name);

                    requiredExtensions.erase(name);
                }
            }
            catch (...)
            {
            }
        }

        if (!requiredExtensions.empty())
        {
            std::stringstream ss;
            ss << "Cannot create a Vulkan instance because the following required extension(s) are note supported: ";
            for (const auto& ext : requiredExtensions)
            {
                ss << '\n' << " - " << ext;
            }

            LOG_ASSERT(false, "{}", ss.str());
            return false;
        }

        LOG_WARN("Enabled Vulkan instance extensions: ");
        for (const auto& ext : enabledExtensions.instance)
        {
            LOG_TRACE("    {}", ext);
        }

        std::unordered_set<std::string> requiredLayers = enabledExtensions.layers;
        LOG_WARN("Available Vulkan Layers: ");
        for (const auto& layer : vk::enumerateInstanceLayerProperties())
        {
            const std::string name = layer.layerName;
            LOG_TRACE("    {}", name);
            if (optionalExtensions.layers.contains(name))
            {
                enabledExtensions.layers.insert(name);
            }

            requiredLayers.erase(name);
        }

        if (!requiredLayers.empty())
        {
            std::stringstream ss;
            ss << "Cannot create a Vulkan instance because the following required layer(s) are not support: ";
            for (const auto& ext : requiredLayers)
                ss << '\n' << " - " << ext;
            LOG_ASSERT(false, "{}", ss.str());
            return false;
        }

        LOG_WARN("Enabled Vulkan layers: ");
        for (const auto& layer : enabledExtensions.layers)
        {
            LOG_TRACE("    {}", layer.c_str());
        }

        auto instanceExtVec = StringSetToVector(enabledExtensions.instance);
        auto layerVec = StringSetToVector(enabledExtensions.layers);

        auto applicationInfo = vk::ApplicationInfo();

        vk::Result res = vk::enumerateInstanceVersion(&applicationInfo.apiVersion);

        // query the Vulkan API version supported on the system to make sure we use at lease 1.3 when that's present.

        if (res != vk::Result::eSuccess)
        {
            std::string resultStr = vk::to_string(res);
            LOG_ASSERT(false, "Call to vkEnumerateInstanceVerion failed, error code {}", resultStr);
            return false;
        }

#ifdef IGN_PLATFORM_ANDROID
        const uint32_t minimumVulkanVersion = VK_MAKE_API_VERSION(0, 1, 1, 0);
#else
        const uint32_t minimumVulkanVersion = VK_MAKE_API_VERSION(0, 1, 4, 0);
#endif
        if (applicationInfo.apiVersion < minimumVulkanVersion)
        {
            LOG_ASSERT(false, "The Vulkan API version supported on the system ({}.{}.{}) is too low, at least {}.{}.{} is required",
                VK_API_VERSION_MAJOR(applicationInfo.apiVersion),
                VK_API_VERSION_MINOR(applicationInfo.apiVersion),
                VK_API_VERSION_PATCH(applicationInfo.apiVersion),
                VK_API_VERSION_MAJOR(minimumVulkanVersion),
                VK_API_VERSION_MINOR(minimumVulkanVersion),
                VK_API_VERSION_PATCH(minimumVulkanVersion)
            );
            return false;
        }

        m_InstanceApiVersion = applicationInfo.apiVersion;

        LOG_INFO("Vulkan API version supported on the system ({}.{}.{})",
            VK_API_VERSION_MAJOR(applicationInfo.apiVersion),
            VK_API_VERSION_MINOR(applicationInfo.apiVersion),
            VK_API_VERSION_PATCH(applicationInfo.apiVersion)
        );

        // spec says: a non zero variant indicates the API is a variant of the Vulkan API and applications will typically need to modified to run against it.
        if (VK_API_VERSION_VARIANT(applicationInfo.apiVersion) != 0)
        {
            LOG_ASSERT(false, "The Vulkan API supported on the system uses an unexpected variant: {}", VK_API_VERSION_VARIANT(applicationInfo.apiVersion));
            return false;
        }

        // create the Vulkan Instance
        auto instanceCreateInfo = vk::InstanceCreateInfo()
            .setEnabledLayerCount(uint32_t(layerVec.size()))
            .setPpEnabledLayerNames(layerVec.data())
            .setEnabledExtensionCount(uint32_t(instanceExtVec.size()))
            .setPpEnabledExtensionNames(instanceExtVec.data())
            .setPApplicationInfo(&applicationInfo);

        vk::ValidationFeaturesEXT validationFeatures{};
        std::vector<vk::ValidationFeatureEnableEXT> enabledValidationFeatures;
        const bool useValidationFeatures = IsVulkanSyncValidationRequested() && enabledExtensions.instance.contains(VK_EXT_VALIDATION_FEATURES_EXTENSION_NAME);
        if (useValidationFeatures)
        {
            enabledValidationFeatures.push_back(vk::ValidationFeatureEnableEXT::eSynchronizationValidation);
            validationFeatures.setEnabledValidationFeatureCount(static_cast<uint32_t>(enabledValidationFeatures.size()));
            validationFeatures.setPEnabledValidationFeatures(enabledValidationFeatures.data());

            LOG_INFO("[Vulkan] Enabling VK_EXT_validation_features synchronization validation");
        }

        std::vector<vk::LayerSettingEXT> validationSettings;
        std::vector<VkBool32> validationSettingValues;
        vk::LayerSettingsCreateInfoEXT layerSettings{};
        const bool useLayerSettings = enabledExtensions.instance.contains(VK_EXT_LAYER_SETTINGS_EXTENSION_NAME);
        if (useLayerSettings)
        {
            CollectValidationLayerSettings(validationSettings, validationSettingValues);
            if (!validationSettings.empty())
            {
                layerSettings.setPSettings(validationSettings.data())
                    .setSettingCount(static_cast<uint32_t>(validationSettings.size()));

                LOG_INFO("[Vulkan] Layer Settings: ");
                for (size_t i = 0; i < validationSettings.size(); ++i)
                {
                    LOG_INFO("    {} {}", validationSettings[i].pSettingName,
                        validationSettingValues[i] ? "Enabled" : "Disabled");
                }
            }
        }

        // Chain the validation structures (locals live until "vkCreateInstance" returns).
        void *validationChain = nullptr;
        if (!validationSettings.empty())
        {
            layerSettings.setPNext(validationChain);
            validationChain = &layerSettings;
        }
        if (useValidationFeatures)
        {
            validationFeatures.setPNext(validationChain);
            validationChain = &validationFeatures;
        }
        if (validationChain)
            instanceCreateInfo.setPNext(validationChain);

        res = vk::createInstance(&instanceCreateInfo, nullptr, &m_VulkanInstance);
        if (res != vk::Result::eSuccess)
        {
            std::string resultStr = vk::to_string(res);
            LOG_ASSERT(false, "Failed to create a Vulkan instance, error code: {}", resultStr);
        }

        VULKAN_HPP_DEFAULT_DISPATCHER.init(m_VulkanInstance);

        return true;
    }

    bool DeviceManager_VK::CreateWindowSurface()
    {
        bool success = SDL_Vulkan_CreateSurface(m_Window->GetWindowHandle(), m_VulkanInstance, nullptr, (VkSurfaceKHR*)&m_WindowSurface);
        LOG_ASSERT(success, "Failed to create SDL window surface, error code");

        return success;
    }

    void DeviceManager_VK::InstallDebugCallback()
    {
        constexpr auto flags =
              vk::DebugReportFlagBitsEXT::eError
#if _DEBUG
            | vk::DebugReportFlagBitsEXT::eDebug
#endif
            | vk::DebugReportFlagBitsEXT::eWarning
            | vk::DebugReportFlagBitsEXT::ePerformanceWarning;

        const auto info = vk::DebugReportCallbackCreateInfoEXT()
            .setFlags(flags)
            .setPfnCallback(VkDebugReportCallback)
            .setPUserData(this);

        vk::Result res = m_VulkanInstance.createDebugReportCallbackEXT(&info, nullptr, &m_DebugReportCallback);
        LOG_ASSERT(res == vk::Result::eSuccess, "Vulkan: Failed to create report debug callback");
    }

    bool DeviceManager_VK::PickPhysicalDevice()
    {
        const auto requestedFormat = static_cast<vk::Format>(nriConvertNRIFormatToVK(m_DeviceParameters.swapChainFormat));

        auto devices = m_VulkanInstance.enumeratePhysicalDevices();
        if (devices.empty())
        {
            LOG_ERROR("[Vulkan] No Vulkan physical devices found");
            return false;
        }

        int32_t adapterIndex = m_DeviceParameters.adapterIndex;

        int32_t firstDevice = 0;
        int32_t lastDevice = int32_t(devices.size()) - 1;

        if (adapterIndex >= 0)
        {
            LOG_ASSERT(adapterIndex <= lastDevice, "The specified Vulkan physical device {} does note exists.", adapterIndex);

            firstDevice = adapterIndex;
            lastDevice = adapterIndex;
        }

        std::stringstream errorStream;
        errorStream << "Cannot find a Vulkan device that supports all the required extensions and properties";

        struct CandidateGPU
        {
            vk::PhysicalDevice device;
            nri::Format swapChainFormat;
        };

        // build a list of GPUs
        std::vector<CandidateGPU> discreteGPUs;
        std::vector<CandidateGPU> otherGPUs;
        for (int32_t deviceIndex = firstDevice; deviceIndex <= lastDevice; ++deviceIndex)
        {
            const vk::PhysicalDevice &dev = devices[deviceIndex];
            vk::PhysicalDeviceProperties prop = dev.getProperties();

            errorStream << '\n' << prop.deviceName.data() << ':';

            // check all required extensions are present
            std::unordered_set<std::string> requiredExtensions = enabledExtensions.device;
            if (prop.apiVersion >= VK_API_VERSION_1_1)
            {
                requiredExtensions.erase(VK_KHR_MAINTENANCE1_EXTENSION_NAME);
            }
            auto deviceExtensions = dev.enumerateDeviceExtensionProperties();
            for (const auto &ext : deviceExtensions)
            {
                requiredExtensions.erase(std::string(ext.extensionName.data()));
            }

            bool deviceIsGood = true;

            if (!requiredExtensions.empty())
            {
                // device is missing one or more required extensions
                for (const auto &ext : requiredExtensions)
                {
                    errorStream << '\n' << "  - missing " << ext;
                }
                deviceIsGood = false;
            }

            auto deviceFeatures = dev.getFeatures();
#ifdef IGN_PLATFORM_ANDROID
            if (!deviceFeatures.samplerAnisotropy)
            {
                LOG_WARN("[Vulkan] Physical device '{}' does not support samplerAnisotropy", prop.deviceName.data());
            }

            if (!deviceFeatures.textureCompressionBC)
            {
                LOG_TRACE("[Vulkan] Physical device '{}' does not support textureCompressionBC", prop.deviceName.data());
            }
#else
            if (!deviceFeatures.samplerAnisotropy)
            {
                // device is toaster oven
                errorStream << '\n' << "  - does not support samplerAnisotropy";
                deviceIsGood = false;
            }

            if (!deviceFeatures.textureCompressionBC)
            {
                errorStream << '\n' << "  - does not support textureCompressionBC";
                deviceIsGood = false;
            }
#endif

            if (!FindQueueFamilies(dev))
            {
                // device does not have all the queue families we need
                errorStream << '\n' << "  - does note support the necessary queue types";
                deviceIsGood = false;
            }

            nri::Format selectedSwapChainFormat = m_DeviceParameters.swapChainFormat;

            if (deviceIsGood && m_WindowSurface)
            {
                bool surfaceSupported = dev.getSurfaceSupportKHR(m_PresentQueueFamily, m_WindowSurface);
                if (!surfaceSupported)
                {
                    errorStream << '\n' << "  - does not support the window surface";
                    deviceIsGood = false;
                }
                else
                {
                    // check that this device supports our intended swap chain creation parameters
                    auto surfaceCaps = dev.getSurfaceCapabilitiesKHR(m_WindowSurface);
                    auto surfaceFmts = dev.getSurfaceFormatsKHR(m_WindowSurface);

                    if (surfaceCaps.maxImageExtent.width == 0 || surfaceCaps.maxImageExtent.height == 0 ||
                        (surfaceCaps.currentExtent.width != 0xFFFFFFFF &&
                         (surfaceCaps.currentExtent.width == 0 || surfaceCaps.currentExtent.height == 0)))
                    {
                        errorStream << '\n' << "  - invalid window surface extent";
                        deviceIsGood = false;
                    }

                    auto hasSurfaceFormat = [&surfaceFmts](vk::Format fmt) -> bool
                    {
                        return std::any_of(surfaceFmts.begin(), surfaceFmts.end(), [fmt](const vk::SurfaceFormatKHR &surfaceFmt)
                        {
                            return surfaceFmt.format == fmt;
                        });
                    };

                    bool surfaceFormatPresent = hasSurfaceFormat(requestedFormat);
                    if (!surfaceFormatPresent)
                    {
                        std::optional<nri::Format> swappedFormat;
                        if (m_DeviceParameters.swapChainFormat == nri::Format::RGBA8_UNORM)
                            swappedFormat = nri::Format::BGRA8_UNORM;
                        else if (m_DeviceParameters.swapChainFormat == nri::Format::BGRA8_UNORM)
                            swappedFormat = nri::Format::RGBA8_UNORM;
                        else if (m_DeviceParameters.swapChainFormat == nri::Format::RGBA8_SRGB)
                            swappedFormat = nri::Format::BGRA8_SRGB;
                        else if (m_DeviceParameters.swapChainFormat == nri::Format::BGRA8_SRGB)
                            swappedFormat = nri::Format::RGBA8_SRGB;

                        if (swappedFormat.has_value() && hasSurfaceFormat(static_cast<vk::Format>(nriConvertNRIFormatToVK(*swappedFormat))))
                        {
                            selectedSwapChainFormat = *swappedFormat;
                            surfaceFormatPresent = true;
                        }
                        else
                        {
                            for (const vk::SurfaceFormatKHR &surfaceFmt : surfaceFmts)
                            {
                                switch (surfaceFmt.format)
                                {
                                case vk::Format::eR8G8B8A8Unorm:
                                    selectedSwapChainFormat = nri::Format::RGBA8_UNORM;
                                    surfaceFormatPresent = true;
                                    break;
                                case vk::Format::eB8G8R8A8Unorm:
                                    selectedSwapChainFormat = nri::Format::BGRA8_UNORM;
                                    surfaceFormatPresent = true;
                                    break;
                                case vk::Format::eR8G8B8A8Srgb:
                                    selectedSwapChainFormat = nri::Format::RGBA8_SRGB;
                                    surfaceFormatPresent = true;
                                    break;
                                case vk::Format::eB8G8R8A8Srgb:
                                    selectedSwapChainFormat = nri::Format::BGRA8_SRGB;
                                    surfaceFormatPresent = true;
                                    break;
                                default:
                                    break;
                                }
                                if (surfaceFormatPresent)
                                    break;
                            }
                        }
                    }

                    if (!surfaceFormatPresent)
                    {
                        // can't create a swapchain using a compatible 8-bit format
                        errorStream << '\n' << "  - does not support a compatible swap chain format";
                        deviceIsGood = false;
                    }

                    const uint32_t canPresent = dev.getSurfaceSupportKHR(m_GraphicsQueueFamily, m_WindowSurface);
                    if (canPresent == 0)
                    {
                        errorStream << '\n' << "  - cannot present";
                        deviceIsGood = false;
                    }
                }
            }

            if (!deviceIsGood)
                continue;

            CandidateGPU candidate{ dev, selectedSwapChainFormat };
            if (prop.deviceType == vk::PhysicalDeviceType::eDiscreteGpu)
            {
                discreteGPUs.push_back(candidate);
            }
            else
            {
                otherGPUs.push_back(candidate);
            }
        }

        // pick up first discrete GPU if it exists, otherwise the first integrated GPU
        auto selectCandidate = [this](const CandidateGPU &candidate)
        {
            if (candidate.swapChainFormat != m_DeviceParameters.swapChainFormat)
            {
                LOG_WARN("[Vulkan] Adjusted swapchain format from {} to {} for surface compatibility",
                    static_cast<uint32_t>(m_DeviceParameters.swapChainFormat),
                    static_cast<uint32_t>(candidate.swapChainFormat));
                m_DeviceParameters.swapChainFormat = candidate.swapChainFormat;
            }
            m_VulkanPhysicalDevice = candidate.device;
        };

        if (!discreteGPUs.empty())
        {
            selectCandidate(discreteGPUs[0]);
            return true;
        }

        if (!otherGPUs.empty())
        {
            selectCandidate(otherGPUs[0]);
            return true;
        }

        LOG_ERROR("{}", errorStream.str());
        return false;
    }

    bool DeviceManager_VK::FindQueueFamilies(vk::PhysicalDevice physicalDevice)
    {
        m_GraphicsQueueFamily = -1;
        m_ComputeQueueFamily = -1;
        m_TransferQueueFamily = -1;
        m_PresentQueueFamily = -1;

        auto props = physicalDevice.getQueueFamilyProperties();

        for (int i = 0; i < int(props.size()); i++)
        {
            const auto &queueFamily = props[i];

            if (m_GraphicsQueueFamily == -1)
            {
                if (queueFamily.queueCount > 0 &&
                    (queueFamily.queueFlags & vk::QueueFlagBits::eGraphics))
                {
                    m_GraphicsQueueFamily = i;
                }
            }

            if (m_ComputeQueueFamily == -1)
            {
                if (queueFamily.queueCount > 0 &&
                    (queueFamily.queueFlags & vk::QueueFlagBits::eCompute) &&
                    !(queueFamily.queueFlags & vk::QueueFlagBits::eGraphics))
                {
                    m_ComputeQueueFamily = i;
                }
            }

            if (m_TransferQueueFamily == -1)
            {
                if (queueFamily.queueCount > 0 &&
                    (queueFamily.queueFlags & vk::QueueFlagBits::eTransfer) &&
                    !(queueFamily.queueFlags & vk::QueueFlagBits::eCompute) &&
                    !(queueFamily.queueFlags & vk::QueueFlagBits::eGraphics))
                {
                    m_TransferQueueFamily = i;
                }
            }

            if (m_PresentQueueFamily == -1 && !m_DeviceParameters.headlessDevice && !m_DeviceParameters.offscreen)
            {
                const bool presentSupported = m_WindowSurface
                    ? static_cast<bool>(physicalDevice.getSurfaceSupportKHR(i, m_WindowSurface))
                    : SDL_Vulkan_GetPresentationSupport(m_VulkanInstance, physicalDevice, i);
                if (queueFamily.queueCount > 0 && presentSupported)
                {
                    m_PresentQueueFamily = i;
                }
            }
        }

        if (m_GraphicsQueueFamily == -1 ||
            (m_PresentQueueFamily == -1 && !m_DeviceParameters.headlessDevice && !m_DeviceParameters.offscreen) ||
            (m_TransferQueueFamily == -1 && m_DeviceParameters.enableCopyQueue))
        {
            return false;
        }

        return true;
    }

    bool DeviceManager_VK::CreateVkDevice()
    {
        optionalExtensions.device.insert(VK_EXT_MUTABLE_DESCRIPTOR_TYPE_EXTENSION_NAME);
#ifdef PLATFORM_WINDOWS
        if (m_DeviceParameters.offscreen)
        {
            optionalExtensions.device.insert(VK_KHR_EXTERNAL_MEMORY_EXTENSION_NAME);
            optionalExtensions.device.insert(VK_KHR_EXTERNAL_MEMORY_WIN32_EXTENSION_NAME);
            optionalExtensions.device.insert(VK_KHR_EXTERNAL_SEMAPHORE_EXTENSION_NAME);
            optionalExtensions.device.insert(VK_KHR_EXTERNAL_SEMAPHORE_WIN32_EXTENSION_NAME);
        }
#endif

        // figure out which optional extensions are supported
        auto deviceExtensions = m_VulkanPhysicalDevice.enumerateDeviceExtensionProperties();
        bool maintenance1Advertised = false;
        for (const auto &ext : deviceExtensions)
        {
            const std::string name = ext.extensionName;
            if (name == VK_KHR_MAINTENANCE1_EXTENSION_NAME)
                maintenance1Advertised = true;

            if (optionalExtensions.device.contains(name))
            {
                if (name == VK_KHR_SWAPCHAIN_MUTABLE_FORMAT_EXTENSION_NAME && m_DeviceParameters.headlessDevice)
                    continue;

                enabledExtensions.device.insert(name);
            }

            if (m_DeviceParameters.enableRayTracingExtensions && m_RayTracingExtensions.contains(name))
            {
                enabledExtensions.device.insert(name);
            }
        }

        const vk::PhysicalDeviceProperties physicalDeviceProperties = m_VulkanPhysicalDevice.getProperties();
        if (physicalDeviceProperties.apiVersion >= VK_API_VERSION_1_1 && !maintenance1Advertised)
        {
            enabledExtensions.device.erase(VK_KHR_MAINTENANCE1_EXTENSION_NAME);
        }

        if (!m_DeviceParameters.headlessDevice)
        {
            enabledExtensions.device.insert(VK_KHR_SWAPCHAIN_EXTENSION_NAME);
        }

        m_RendererString = std::string(physicalDeviceProperties.deviceName.data());

        bool accelStructSupported = false;
        bool rayPipelineSupported = false;
        bool rayQuerySupported = false;
        bool meshletsSupported = false;
        bool vrsSupported = false;
        bool interlockSupported = false;
        bool barycentricSupported = false;
        bool storage16BitSupported = false;
        bool synchronization2Supported = false;
        bool dynamicRenderingSupported = false;
        bool maintenance4Supported = false;
        bool aftermathSupported = false;
        bool mutableDescriptorSupported = false;

        LOG_INFO("Enabled Vulkan device extensions: ");
        for (const auto &ext : enabledExtensions.device)
        {
            LOG_INFO("   {}", ext.c_str());

            if (ext == VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME)
                accelStructSupported = true;
            else if (ext == VK_KHR_RAY_TRACING_PIPELINE_EXTENSION_NAME)
                rayPipelineSupported = true;
            else if (ext == VK_KHR_RAY_QUERY_EXTENSION_NAME)
                rayQuerySupported = true;
            else if (ext == VK_NV_MESH_SHADER_EXTENSION_NAME)
                meshletsSupported = true;
            else if (ext == VK_KHR_FRAGMENT_SHADING_RATE_EXTENSION_NAME)
                vrsSupported = true;
            else if (ext == VK_EXT_FRAGMENT_SHADER_INTERLOCK_EXTENSION_NAME)
                interlockSupported = true;
            else if (ext == VK_KHR_FRAGMENT_SHADER_BARYCENTRIC_EXTENSION_NAME)
                barycentricSupported = true;
            else if (ext == VK_KHR_16BIT_STORAGE_EXTENSION_NAME)
                storage16BitSupported = true;
            else if (ext == VK_KHR_SYNCHRONIZATION_2_EXTENSION_NAME)
                synchronization2Supported = true;
            else if (ext == VK_KHR_DYNAMIC_RENDERING_EXTENSION_NAME)
                dynamicRenderingSupported = true;
            else if (ext == VK_KHR_MAINTENANCE_4_EXTENSION_NAME)
                maintenance4Supported = true;
            else if (ext == VK_KHR_SWAPCHAIN_MUTABLE_FORMAT_EXTENSION_NAME)
                m_SwapChainMutableFormatSupported = true;
            else if (ext == VK_NV_DEVICE_DIAGNOSTICS_CONFIG_EXTENSION_NAME)
                aftermathSupported = true;
            else if (ext == VK_EXT_MUTABLE_DESCRIPTOR_TYPE_EXTENSION_NAME)
                mutableDescriptorSupported = true;
        }

#define APPEND_EXTENSION(condition, desc) if (condition) { (desc).pNext = pNext; pNext = &(desc); }
        void *pNext = nullptr;

        vk::PhysicalDeviceFeatures2 physicalDeviceFeatures2;
        // determine support for maintenance4, synchronization2, and dynamicRendering (required explicitly on Vulkan < 1.3 / RenderDoc clamp)
        auto maintenance4Features = vk::PhysicalDeviceMaintenance4Features();
        auto synchronization2Features = vk::PhysicalDeviceSynchronization2Features();
        auto dynamicRenderingFeatures = vk::PhysicalDeviceDynamicRenderingFeatures();
        // determine support for aftermath
        auto aftermathPhysicalFeatures  = vk::PhysicalDeviceDiagnosticsConfigFeaturesNV();
        // determine support for mutable descriptor type
        auto mutableDescriptorPhysicalFeatures = vk::PhysicalDeviceMutableDescriptorTypeFeaturesEXT();
        // determine support for Vulkan 1.3 features
        auto vulkan13PhysicalFeatures = vk::PhysicalDeviceVulkan13Features();
        // determine support for Vulkan 1.2 features (update after bind, descriptor indexing, BDA, etc.)
        auto vulkan12PhysicalFeatures = vk::PhysicalDeviceVulkan12Features();
        // determine support for Vulkan 1.1 features (16-bit storage)
        auto vulkan11PhysicalFeatures = vk::PhysicalDeviceVulkan11Features();

        // put the user provided extension structure at the end of the chain
        pNext = m_DeviceParameters.physicalDeviceFeatures2Extensions;
        APPEND_EXTENSION(physicalDeviceProperties.apiVersion < VK_API_VERSION_1_3 && maintenance4Supported, maintenance4Features);
        APPEND_EXTENSION(physicalDeviceProperties.apiVersion < VK_API_VERSION_1_3 && synchronization2Supported, synchronization2Features);
        APPEND_EXTENSION(physicalDeviceProperties.apiVersion < VK_API_VERSION_1_3 && dynamicRenderingSupported, dynamicRenderingFeatures);
        APPEND_EXTENSION(aftermathSupported, aftermathPhysicalFeatures);
        APPEND_EXTENSION(mutableDescriptorSupported, mutableDescriptorPhysicalFeatures);
        APPEND_EXTENSION(physicalDeviceProperties.apiVersion >= VK_API_VERSION_1_3, vulkan13PhysicalFeatures);
        APPEND_EXTENSION(physicalDeviceProperties.apiVersion >= VK_API_VERSION_1_2, vulkan12PhysicalFeatures);
        APPEND_EXTENSION(physicalDeviceProperties.apiVersion >= VK_API_VERSION_1_1, vulkan11PhysicalFeatures);

        physicalDeviceFeatures2.pNext = pNext;
        m_VulkanPhysicalDevice.getFeatures2(&physicalDeviceFeatures2);

        std::unordered_set uniqueQueueFamilies = {
            m_GraphicsQueueFamily
        };

        if (!m_DeviceParameters.headlessDevice && !m_DeviceParameters.offscreen)
            uniqueQueueFamilies.insert(m_PresentQueueFamily);

        if (m_DeviceParameters.enableComputeQueue && m_ComputeQueueFamily != -1)
            uniqueQueueFamilies.insert(m_ComputeQueueFamily);

        if (m_DeviceParameters.enableCopyQueue)
            uniqueQueueFamilies.insert(m_TransferQueueFamily);

        f32 priority = 1.0f;
        std::vector<vk::DeviceQueueCreateInfo> queueDesc;
        queueDesc.reserve(uniqueQueueFamilies.size());

        for (int32_t queueFamily : uniqueQueueFamilies)
        {
            queueDesc.push_back(vk::DeviceQueueCreateInfo()
                .setQueueFamilyIndex(queueFamily)
                .setQueueCount(1)
                .setPQueuePriorities(&priority));
        }

        auto accelStructFeatures = vk::PhysicalDeviceAccelerationStructureFeaturesKHR()
            .setAccelerationStructure(true);
        auto rayPipelineFeatures = vk::PhysicalDeviceRayTracingPipelineFeaturesKHR()
            .setRayTracingPipeline(true)
            .setRayTraversalPrimitiveCulling(true);
        auto rayQueryFeatures = vk::PhysicalDeviceRayQueryFeaturesKHR()
            .setRayQuery(true);
        auto meshletFeatures = vk::PhysicalDeviceMeshShaderFeaturesNV()
            .setTaskShader(true)
            .setMeshShader(true);
        auto interlockFeatures = vk::PhysicalDeviceFragmentShaderInterlockFeaturesEXT()
            .setFragmentShaderPixelInterlock(true);
        auto barycentricFeatures = vk::PhysicalDeviceFragmentShaderBarycentricFeaturesKHR()
            .setFragmentShaderBarycentric(true);
        auto storage16BitFeatures = vk::PhysicalDevice16BitStorageFeatures()
            .setStorageBuffer16BitAccess(true);
        auto vrsFeatures = vk::PhysicalDeviceFragmentShadingRateFeaturesKHR()
            .setPipelineFragmentShadingRate(true)
            .setPrimitiveFragmentShadingRate(true)
            .setAttachmentFragmentShadingRate(true);
        auto vulkan13features = vk::PhysicalDeviceVulkan13Features()
            .setSynchronization2(vulkan13PhysicalFeatures.synchronization2)
            .setDynamicRendering(vulkan13PhysicalFeatures.dynamicRendering)
            .setShaderDemoteToHelperInvocation(vulkan13PhysicalFeatures.shaderDemoteToHelperInvocation)
            .setMaintenance4(vulkan13PhysicalFeatures.maintenance4);
        auto aftermathFeatures = vk::DeviceDiagnosticsConfigCreateInfoNV()
            .setFlags(vk::DeviceDiagnosticsConfigFlagBitsNV::eEnableResourceTracking
            | vk::DeviceDiagnosticsConfigFlagBitsNV::eEnableShaderDebugInfo
            | vk::DeviceDiagnosticsConfigFlagBitsNV::eEnableShaderErrorReporting);
        auto mutableDescriptorFeatures = vk::PhysicalDeviceMutableDescriptorTypeFeaturesEXT()
            .setMutableDescriptorType(mutableDescriptorPhysicalFeatures.mutableDescriptorType);


        pNext = nullptr;
        APPEND_EXTENSION(accelStructSupported, accelStructFeatures)
        APPEND_EXTENSION(rayPipelineSupported, rayPipelineFeatures)
        APPEND_EXTENSION(rayQuerySupported, rayQueryFeatures)
        APPEND_EXTENSION(meshletsSupported, meshletFeatures)
        APPEND_EXTENSION(vrsSupported, vrsFeatures)
        APPEND_EXTENSION(interlockSupported, interlockFeatures)
        APPEND_EXTENSION(barycentricSupported, barycentricFeatures)
        APPEND_EXTENSION(storage16BitSupported, storage16BitFeatures)
        APPEND_EXTENSION(physicalDeviceProperties.apiVersion >= VK_API_VERSION_1_3, vulkan13features)
        APPEND_EXTENSION(physicalDeviceProperties.apiVersion < VK_API_VERSION_1_3 && synchronization2Supported && synchronization2Features.synchronization2, synchronization2Features);
        APPEND_EXTENSION(physicalDeviceProperties.apiVersion < VK_API_VERSION_1_3 && dynamicRenderingSupported && dynamicRenderingFeatures.dynamicRendering, dynamicRenderingFeatures);
        APPEND_EXTENSION(physicalDeviceProperties.apiVersion < VK_API_VERSION_1_3 && maintenance4Supported && maintenance4Features.maintenance4, maintenance4Features);
        APPEND_EXTENSION(aftermathSupported, aftermathFeatures);
        APPEND_EXTENSION(mutableDescriptorSupported && mutableDescriptorPhysicalFeatures.mutableDescriptorType, mutableDescriptorFeatures);

#undef APPEND_EXTENSION

        const auto &supportedFeatures = physicalDeviceFeatures2.features;
        m_DepthClampSupported = supportedFeatures.depthClamp;
        m_MultiViewportSupported = supportedFeatures.multiViewport;

        auto deviceFeatures = vk::PhysicalDeviceFeatures()
            .setIndependentBlend(supportedFeatures.independentBlend)
            .setShaderImageGatherExtended(supportedFeatures.shaderImageGatherExtended)
            .setSamplerAnisotropy(supportedFeatures.samplerAnisotropy)
            .setTessellationShader(supportedFeatures.tessellationShader)
            .setTextureCompressionBC(supportedFeatures.textureCompressionBC)
            .setGeometryShader(supportedFeatures.geometryShader)
            .setImageCubeArray(supportedFeatures.imageCubeArray)
            .setShaderInt16(supportedFeatures.shaderInt16)
            .setShaderInt64(supportedFeatures.shaderInt64)
            .setFillModeNonSolid(supportedFeatures.fillModeNonSolid)
            .setFragmentStoresAndAtomics(supportedFeatures.fragmentStoresAndAtomics)
            .setDualSrcBlend(supportedFeatures.dualSrcBlend)
            .setVertexPipelineStoresAndAtomics(supportedFeatures.vertexPipelineStoresAndAtomics)
            .setShaderStorageImageExtendedFormats(supportedFeatures.shaderStorageImageExtendedFormats)
            .setShaderStorageImageWriteWithoutFormat(supportedFeatures.shaderStorageImageWriteWithoutFormat)
            .setMultiDrawIndirect(supportedFeatures.multiDrawIndirect)
            .setDrawIndirectFirstInstance(supportedFeatures.drawIndirectFirstInstance)
            .setDepthClamp(m_DepthClampSupported)
            .setMultiViewport(m_MultiViewportSupported);

        // add a Vulkan 1.1 structure with default settings to make it easier for apps to modify them
        //
        // "storageBuffer16BitAccess" is core Vulkan 1.1 functionality: on a 1.1+ device the feature can be
        // enabled without "VK_KHR_16bit_storage", so gating it on the extension alone would make the
        // validation layer force the feature on our behalf (the "validation is adjusting settings" warning).
        const bool storageBuffer16BitAccessSupported = vulkan11PhysicalFeatures.storageBuffer16BitAccess
            || (storage16BitSupported && physicalDeviceProperties.apiVersion < VK_API_VERSION_1_1);
        auto vulkan11features = vk::PhysicalDeviceVulkan11Features()
            .setStorageBuffer16BitAccess(storageBuffer16BitAccessSupported)
            .setUniformAndStorageBuffer16BitAccess(vulkan11PhysicalFeatures.uniformAndStorageBuffer16BitAccess);

        // Vulkan memory model / scalar block layout / 8-bit storage are needed by the shader toolchain
        // (and by GPU-Assisted Validation). They are requested only when the device reports support, which
        // avoids the validation layer having to force them behind our back ("validation is adjusting
        // settings" warning).
        auto vulkan12features = vk::PhysicalDeviceVulkan12Features()
            .setDescriptorIndexing(vulkan12PhysicalFeatures.descriptorIndexing)
            .setRuntimeDescriptorArray(vulkan12PhysicalFeatures.runtimeDescriptorArray)
            .setDescriptorBindingPartiallyBound(vulkan12PhysicalFeatures.descriptorBindingPartiallyBound)
            .setDescriptorBindingVariableDescriptorCount(vulkan12PhysicalFeatures.descriptorBindingVariableDescriptorCount)
            .setDescriptorBindingSampledImageUpdateAfterBind(vulkan12PhysicalFeatures.descriptorBindingSampledImageUpdateAfterBind)
            .setDescriptorBindingStorageImageUpdateAfterBind(vulkan12PhysicalFeatures.descriptorBindingStorageImageUpdateAfterBind)
            .setDescriptorBindingStorageBufferUpdateAfterBind(vulkan12PhysicalFeatures.descriptorBindingStorageBufferUpdateAfterBind)
            .setDescriptorBindingUniformBufferUpdateAfterBind(vulkan12PhysicalFeatures.descriptorBindingUniformBufferUpdateAfterBind)
            .setDescriptorBindingUpdateUnusedWhilePending(vulkan12PhysicalFeatures.descriptorBindingUpdateUnusedWhilePending)
            .setTimelineSemaphore(vulkan12PhysicalFeatures.timelineSemaphore)
            .setShaderSampledImageArrayNonUniformIndexing(vulkan12PhysicalFeatures.shaderSampledImageArrayNonUniformIndexing)
            .setScalarBlockLayout(vulkan12PhysicalFeatures.scalarBlockLayout)
            .setVulkanMemoryModel(vulkan12PhysicalFeatures.vulkanMemoryModel)
            .setVulkanMemoryModelDeviceScope(vulkan12PhysicalFeatures.vulkanMemoryModelDeviceScope)
            .setStorageBuffer8BitAccess(vulkan12PhysicalFeatures.storageBuffer8BitAccess)
            .setShaderFloat16(vulkan12PhysicalFeatures.shaderFloat16)
            .setShaderBufferInt64Atomics(vulkan12PhysicalFeatures.shaderBufferInt64Atomics)
            .setDrawIndirectCount(vulkan12PhysicalFeatures.drawIndirectCount)
            .setBufferDeviceAddress(accelStructSupported ? vulkan12PhysicalFeatures.bufferDeviceAddress : VK_FALSE);

        m_ShaderBufferInt64AtomicsSupported = (physicalDeviceProperties.apiVersion >= VK_API_VERSION_1_2)
            && (vulkan12PhysicalFeatures.shaderBufferInt64Atomics != VK_FALSE);

        if (physicalDeviceProperties.apiVersion >= VK_API_VERSION_1_1)
        {
            vulkan11features.setPNext(pNext);
            pNext = &vulkan11features;
        }
        if (physicalDeviceProperties.apiVersion >= VK_API_VERSION_1_2)
        {
            vulkan12features.setPNext(pNext);
            pNext = &vulkan12features;
        }

        auto layerVec = StringSetToVector(enabledExtensions.layers);
        auto extVec = StringSetToVector(enabledExtensions.device);

        auto deviceDesc = vk::DeviceCreateInfo()
            .setPQueueCreateInfos(queueDesc.data())
            .setQueueCreateInfoCount(static_cast<uint32_t>(queueDesc.size()))
            .setPEnabledFeatures(&deviceFeatures)
            .setEnabledExtensionCount(static_cast<uint32_t>(extVec.size()))
            .setPpEnabledExtensionNames(extVec.data())
            .setPNext(pNext);

        if (m_DeviceParameters.deviceCreateInfoCallback)
            m_DeviceParameters.deviceCreateInfoCallback(deviceDesc);

        const vk::Result res = m_VulkanPhysicalDevice.createDevice(&deviceDesc, nullptr, &m_VulkanDevice);
        if (res != vk::Result::eSuccess)
        {
            LOG_ERROR("Failed to create a Vulkan physical device, error code: {}", vk::to_string(res));
            return false;
        }

        m_VulkanDevice.getQueue(m_GraphicsQueueFamily, kGraphicsQueueIndex, &m_GraphicsQueue);
        if (m_DeviceParameters.enableComputeQueue && m_ComputeQueueFamily != -1)
            m_VulkanDevice.getQueue(m_ComputeQueueFamily, kComputeQueueIndex, &m_ComputeQueue);
        if (m_DeviceParameters.enableCopyQueue)
            m_VulkanDevice.getQueue(m_TransferQueueFamily, kTransferQueueIndex, &m_TransferQueue);
        if (!m_DeviceParameters.headlessDevice && !m_DeviceParameters.offscreen)
            m_VulkanDevice.getQueue(m_PresentQueueFamily, kPresentQueueIndex, &m_PresentQueue);

        VULKAN_HPP_DEFAULT_DISPATCHER.init(m_VulkanDevice);

        // remember the bufferDeviceAddress and update-after-bind feature enablement
        m_BufferDeviceAddressSupported = (physicalDeviceProperties.apiVersion >= VK_API_VERSION_1_2) && vulkan12features.bufferDeviceAddress;
        m_UpdateAfterBindSupported = (physicalDeviceProperties.apiVersion >= VK_API_VERSION_1_2) && vulkan12features.descriptorBindingSampledImageUpdateAfterBind;
        m_ShaderFloat16Supported = (physicalDeviceProperties.apiVersion >= VK_API_VERSION_1_2) && vulkan12features.shaderFloat16;
        m_StorageImageExtendedFormatsSupported = (supportedFeatures.shaderStorageImageExtendedFormats != VK_FALSE);
        m_RayTracingPipelineSupported = rayPipelineSupported;
        m_RayQuerySupported = rayQuerySupported && accelStructSupported && m_BufferDeviceAddressSupported;

        LOG_INFO("Created Vulkan device: {}", m_RendererString.c_str());

        InitPipelineCache();

        return true;
    }

    std::filesystem::path DeviceManager_VK::GetDefaultPipelineCachePath()
    {
        return std::filesystem::path(".cache") / "pso_vk.bin";
    }

    bool DeviceManager_VK::ValidatePipelineCacheHeader(
        const std::vector<uint8_t> &bytes,
        uint32_t expectedVendorId,
        uint32_t expectedDeviceId,
        const uint8_t expectedUuid[VK_UUID_SIZE])
    {
        if (bytes.size() < sizeof(VkPipelineCacheHeaderVersionOne))
            return false;

        VkPipelineCacheHeaderVersionOne header{};
        std::memcpy(&header, bytes.data(), sizeof(header));
        if (header.headerSize < sizeof(VkPipelineCacheHeaderVersionOne))
            return false;
        if (header.headerVersion != VK_PIPELINE_CACHE_HEADER_VERSION_ONE)
            return false;
        if (header.vendorID != expectedVendorId || header.deviceID != expectedDeviceId)
            return false;
        if (std::memcmp(header.pipelineCacheUUID, expectedUuid, VK_UUID_SIZE) != 0)
            return false;
        return true;
    }

    bool DeviceManager_VK::InitPipelineCache(const std::filesystem::path &cachePath)
    {
        if (!m_VulkanDevice || !m_VulkanPhysicalDevice)
            return false;

        if (m_PipelineCache)
        {
            m_VulkanDevice.destroyPipelineCache(m_PipelineCache);
            m_PipelineCache = nullptr;
        }

        m_PipelineCachePath = cachePath.empty() ? GetDefaultPipelineCachePath() : cachePath;

        std::vector<uint8_t> initialData;
        std::error_code ec;
        if (std::filesystem::is_regular_file(m_PipelineCachePath, ec) && !ec)
        {
            std::ifstream in(m_PipelineCachePath, std::ios::binary | std::ios::ate);
            if (in.is_open())
            {
                const std::streamsize sz = in.tellg();
                if (sz > 0)
                {
                    in.seekg(0, std::ios::beg);
                    initialData.resize(static_cast<size_t>(sz));
                    if (!in.read(reinterpret_cast<char *>(initialData.data()), sz))
                        initialData.clear();
                }
            }
        }
        else
        {
            vfs::VfsReadFileBytes(m_PipelineCachePath, initialData);
        }

        const vk::PhysicalDeviceProperties props = m_VulkanPhysicalDevice.getProperties();
        if (!initialData.empty() &&
            !ValidatePipelineCacheHeader(initialData, props.vendorID, props.deviceID, props.pipelineCacheUUID.data()))
        {
            LOG_WARN("[Vulkan PSO Cache] Header mismatch or corrupt cache '{}'; starting fresh.", m_PipelineCachePath.string());
            initialData.clear();
        }

        vk::PipelineCacheCreateInfo cacheInfo{};
        if (!initialData.empty())
        {
            cacheInfo.initialDataSize = initialData.size();
            cacheInfo.pInitialData = initialData.data();
        }

        vk::PipelineCache cache;
        const vk::Result res = m_VulkanDevice.createPipelineCache(&cacheInfo, nullptr, &cache);
        if (res != vk::Result::eSuccess)
        {
            // Fallback to empty cache if driver rejected initial blob
            cacheInfo.initialDataSize = 0;
            cacheInfo.pInitialData = nullptr;
            if (m_VulkanDevice.createPipelineCache(&cacheInfo, nullptr, &cache) != vk::Result::eSuccess)
            {
                LOG_WARN("[Vulkan PSO Cache] Failed to create vk::PipelineCache.");
                return false;
            }
            initialData.clear();
        }

        m_PipelineCache = cache;
        if (!initialData.empty())
        {
            LOG_INFO("[Vulkan PSO Cache] Loaded {} bytes from '{}'.", initialData.size(), m_PipelineCachePath.string());
        }
        return true;
    }

    bool DeviceManager_VK::SavePipelineCache(const std::filesystem::path &cachePath) const
    {
        if (!m_VulkanDevice || !m_PipelineCache)
            return false;

        const std::filesystem::path targetPath = cachePath.empty()
            ? (m_PipelineCachePath.empty() ? GetDefaultPipelineCachePath() : m_PipelineCachePath)
            : cachePath;

        size_t dataSize = 0;
        if (m_VulkanDevice.getPipelineCacheData(m_PipelineCache, &dataSize, nullptr) != vk::Result::eSuccess || dataSize == 0)
            return false;

        std::vector<uint8_t> data(dataSize);
        if (m_VulkanDevice.getPipelineCacheData(m_PipelineCache, &dataSize, data.data()) != vk::Result::eSuccess || dataSize == 0)
            return false;
        data.resize(dataSize);

        std::error_code ec;
        if (targetPath.has_parent_path())
            std::filesystem::create_directories(targetPath.parent_path(), ec);

        const std::filesystem::path tmpPath = targetPath.string() + ".tmp";
        {
            std::ofstream out(tmpPath, std::ios::binary | std::ios::trunc);
            if (!out.is_open())
                return false;
            out.write(reinterpret_cast<const char *>(data.data()), static_cast<std::streamsize>(data.size()));
            if (!out.good())
                return false;
        }

        std::filesystem::rename(tmpPath, targetPath, ec);
        if (ec)
        {
            std::filesystem::remove(targetPath, ec);
            ec.clear();
            std::filesystem::rename(tmpPath, targetPath, ec);
            if (ec)
            {
                std::filesystem::remove(tmpPath, ec);
                return false;
            }
        }

        LOG_INFO("[Vulkan PSO Cache] Saved {} bytes to '{}'.", data.size(), targetPath.string());
        return true;
    }

    bool DeviceManager_VK::CreateVkSwapChain()
    {
        DestroySwapChain();

        m_SwapChainFormat =
        {
            vk::Format(nriConvertNRIFormatToVK(m_DeviceParameters.swapChainFormat)),
            vk::ColorSpaceKHR::eSrgbNonlinear
        };

        std::unordered_set<uint32_t> uniqueQueues =
        {
            uint32_t(m_GraphicsQueueFamily),
            uint32_t(m_PresentQueueFamily)
        };

        std::vector<uint32_t> queues = SetToVector(uniqueQueues);

        const bool enableSwapChainSharing = queues.size() > 1;

        vk::SurfaceCapabilitiesKHR capabilities = m_VulkanPhysicalDevice.getSurfaceCapabilitiesKHR(m_WindowSurface);

        // Get Surface Present Mode
        PFN_vkGetPhysicalDeviceSurfacePresentModesKHR vkPFN_vkGetPhysicalDeviceSurfacePresentModesKHRAddr = m_DynamicLoader->getProcAddress<PFN_vkGetPhysicalDeviceSurfacePresentModesKHR>("vkGetPhysicalDeviceSurfacePresentModesKHR");
        uint32_t presentModeCount = 0;
        vkPFN_vkGetPhysicalDeviceSurfacePresentModesKHRAddr(m_VulkanPhysicalDevice, m_WindowSurface, &presentModeCount, nullptr);
        std::vector<VkPresentModeKHR> presentModes(presentModeCount);
        vkPFN_vkGetPhysicalDeviceSurfacePresentModesKHRAddr(m_VulkanPhysicalDevice, m_WindowSurface, &presentModeCount, presentModes.data());

        const bool supportVSync = std::ranges::any_of(presentModes, [](const VkPresentModeKHR mode)
        {
            return mode == VK_PRESENT_MODE_FIFO_KHR;
        });
        const bool supportImmediate = std::ranges::any_of(presentModes, [](const VkPresentModeKHR mode)
        {
            return mode == VK_PRESENT_MODE_IMMEDIATE_KHR;
        });
        const bool supportMailbox = std::ranges::any_of(presentModes, [](const VkPresentModeKHR mode)
        {
            return mode == VK_PRESENT_MODE_MAILBOX_KHR;
        });

        vk::PresentModeKHR optimalPresentMode = vk::PresentModeKHR::eFifo;
        if (m_DeviceParameters.vsyncEnable && supportVSync)
            optimalPresentMode = vk::PresentModeKHR::eFifo;
        else if (supportImmediate)
            optimalPresentMode = vk::PresentModeKHR::eImmediate;
        else if (supportMailbox)
            optimalPresentMode = vk::PresentModeKHR::eMailbox;
        else
            optimalPresentMode = vk::PresentModeKHR::eFifo;

        const vk::SurfaceTransformFlagBitsKHR preTransform =
            (capabilities.supportedTransforms & vk::SurfaceTransformFlagBitsKHR::eIdentity)
                ? vk::SurfaceTransformFlagBitsKHR::eIdentity
                : capabilities.currentTransform;

        vk::Extent2D extent;
        if (capabilities.currentExtent.width != 0xFFFFFFFF)
        {
            extent = capabilities.currentExtent;
        }
        else
        {
            extent.width = std::clamp(m_DeviceParameters.backBufferWidth, capabilities.minImageExtent.width, capabilities.maxImageExtent.width);
            extent.height = std::clamp(m_DeviceParameters.backBufferHeight, capabilities.minImageExtent.height, capabilities.maxImageExtent.height);
        }

        if (extent.width == 0 || extent.height == 0)
        {
            return false;
        }

        m_DeviceParameters.backBufferWidth = extent.width;
        m_DeviceParameters.backBufferHeight = extent.height;

        uint32_t desiredImageCount = std::max(m_DeviceParameters.swapChainBufferCount, capabilities.minImageCount);
        if (capabilities.maxImageCount > 0)
        {
            desiredImageCount = std::min(desiredImageCount, capabilities.maxImageCount);
        }
        m_DeviceParameters.swapChainBufferCount = desiredImageCount;

        vk::CompositeAlphaFlagBitsKHR compositeAlpha = vk::CompositeAlphaFlagBitsKHR::eOpaque;
        if (capabilities.supportedCompositeAlpha & vk::CompositeAlphaFlagBitsKHR::eOpaque)
            compositeAlpha = vk::CompositeAlphaFlagBitsKHR::eOpaque;
        else if (capabilities.supportedCompositeAlpha & vk::CompositeAlphaFlagBitsKHR::eInherit)
            compositeAlpha = vk::CompositeAlphaFlagBitsKHR::eInherit;
        else if (capabilities.supportedCompositeAlpha & vk::CompositeAlphaFlagBitsKHR::ePreMultiplied)
            compositeAlpha = vk::CompositeAlphaFlagBitsKHR::ePreMultiplied;
        else if (capabilities.supportedCompositeAlpha & vk::CompositeAlphaFlagBitsKHR::ePostMultiplied)
            compositeAlpha = vk::CompositeAlphaFlagBitsKHR::ePostMultiplied;

        vk::ImageUsageFlags imageUsage = vk::ImageUsageFlagBits::eColorAttachment;
        if (capabilities.supportedUsageFlags & vk::ImageUsageFlagBits::eTransferDst)
            imageUsage |= vk::ImageUsageFlagBits::eTransferDst;

        auto desc = vk::SwapchainCreateInfoKHR()
            .setSurface(m_WindowSurface)
            .setMinImageCount(desiredImageCount)
            .setImageFormat(m_SwapChainFormat.format)
            .setImageColorSpace(m_SwapChainFormat.colorSpace)
            .setImageExtent(extent)
            .setImageArrayLayers(1)
            .setImageUsage(imageUsage)
            .setImageSharingMode(enableSwapChainSharing ? vk::SharingMode::eConcurrent : vk::SharingMode::eExclusive)
            .setFlags(vk::SwapchainCreateFlagBitsKHR(0))
            .setQueueFamilyIndexCount(enableSwapChainSharing ? uint32_t(queues.size()) : 0)
            .setPQueueFamilyIndices(enableSwapChainSharing ? queues.data() : nullptr)
            .setPreTransform(preTransform)
            .setCompositeAlpha(compositeAlpha)
            .setPresentMode(optimalPresentMode)
            .setClipped(VK_TRUE)
            .setOldSwapchain(VK_NULL_HANDLE);

        LOG_INFO("[Vulkan SwapChain] extent={}x{} (currentExtent={}x{}, currentTransform={}, preTransform={})",
            extent.width, extent.height,
            capabilities.currentExtent.width, capabilities.currentExtent.height,
            vk::to_string(capabilities.currentTransform), vk::to_string(preTransform));

        const vk::Result res = m_VulkanDevice.createSwapchainKHR(&desc, nullptr, &m_SwapChain);

        if (res != vk::Result::eSuccess)
        {
            LOG_ERROR("Failed to create a Vulkan swap chain, error code = {}", vk::to_string(res));
            return false;
        }

        // retrieve swap chain images
        m_SwapchainImages = m_VulkanDevice.getSwapchainImagesKHR(m_SwapChain);
        const uint32_t imageCount = static_cast<uint32_t>(m_SwapchainImages.size());

        m_BackBufferTextures.resize(imageCount, nullptr);
        m_BackBufferRTVs.resize(imageCount, nullptr);
        m_DepthBufferTextures.resize(imageCount, nullptr);
        m_DepthBufferMemories.resize(imageCount, nullptr);
        m_DepthBufferDSVs.resize(imageCount, nullptr);

        for (uint32_t n = 0; n < imageCount; ++n)
        {
            auto image = m_SwapchainImages[n];

            nri::TextureVKDesc texVKDesc{};
            texVKDesc.vkImage = (uint64_t)(VkImage)image;
            texVKDesc.vkFormat = (int32_t)m_SwapChainFormat.format;
            texVKDesc.vkImageType = (int32_t)VK_IMAGE_TYPE_2D;
            texVKDesc.vkImageUsageFlags = static_cast<uint32_t>(imageUsage);
            texVKDesc.width = static_cast<nri::Dim_t>(m_DeviceParameters.backBufferWidth);
            texVKDesc.height = static_cast<nri::Dim_t>(m_DeviceParameters.backBufferHeight);
            texVKDesc.depth = 1;
            texVKDesc.mipNum = 1;
            texVKDesc.layerNum = 1;
            texVKDesc.sampleNum = 1;

            if (m_WrapperVK.CreateTextureVK(*m_Device, texVKDesc, m_BackBufferTextures[n]) != nri::Result::SUCCESS)
            {
                LOG_ERROR("Failed to wrap Vulkan swapchain image {} into NRI texture", n);
                return false;
            }

            m_NRI.SetDebugName((nri::Object *)m_BackBufferTextures[n], ("[BackBuffer Color " + std::to_string(n) + "]").c_str());
            nri::TextureViewDesc rtvDesc{};
            rtvDesc.texture = m_BackBufferTextures[n];
            rtvDesc.type = nri::TextureView::COLOR_ATTACHMENT;
            rtvDesc.format = m_DeviceParameters.swapChainFormat;
            rtvDesc.mipOffset = 0;
            rtvDesc.mipNum = 1;
            rtvDesc.layerOffset = 0;
            rtvDesc.layerNum = 1;
            if (m_NRI.CreateTextureView(rtvDesc, m_BackBufferRTVs[n]) != nri::Result::SUCCESS)
            {
                LOG_ERROR("Failed to create RTV descriptor for back buffer {}", n);
                return false;
            }

            // Depth Stencil texture
            nri::TextureDesc depthDesc{};
            depthDesc.type = nri::TextureType::TEXTURE_2D;
            depthDesc.usage = nri::TextureUsageBits::DEPTH_STENCIL_ATTACHMENT;
            depthDesc.format = nri::Format::D32_SFLOAT;
            depthDesc.width = static_cast<nri::Dim_t>(m_DeviceParameters.backBufferWidth);
            depthDesc.height = static_cast<nri::Dim_t>(m_DeviceParameters.backBufferHeight);
            depthDesc.depth = 1;
            depthDesc.mipNum = 1;
            depthDesc.layerNum = 1;
            depthDesc.sampleNum = 1;

            if (m_NRI.CreateTexture(*m_Device, depthDesc, m_DepthBufferTextures[n]) != nri::Result::SUCCESS)
            {
                LOG_ERROR("Failed to create depth texture for swapchain image {}", n);
                return false;
            }
            m_NRI.SetDebugName((nri::Object *)m_DepthBufferTextures[n], ("[BackBuffer Depth " + std::to_string(n) + "]").c_str());

            nri::ResourceGroupDesc resGroup{};
            resGroup.textureNum = 1;
            resGroup.textures = &m_DepthBufferTextures[n];
            resGroup.memoryLocation = nri::MemoryLocation::DEVICE;
            if (m_HelperNRI.AllocateAndBindMemory(*m_Device, resGroup, &m_DepthBufferMemories[n]) != nri::Result::SUCCESS)
            {
                LOG_ERROR("Failed to allocate and bind memory for depth texture {}", n);
                return false;
            }

            nri::TextureViewDesc dsvDesc{};
            dsvDesc.texture = m_DepthBufferTextures[n];
            dsvDesc.type = nri::TextureView::DEPTH_STENCIL_ATTACHMENT;
            dsvDesc.format = nri::Format::D32_SFLOAT;
            dsvDesc.mipOffset = 0;
            dsvDesc.mipNum = 1;
            dsvDesc.layerOffset = 0;
            dsvDesc.layerNum = 1;
            if (m_NRI.CreateTextureView(dsvDesc, m_DepthBufferDSVs[n]) != nri::Result::SUCCESS)
            {
                LOG_ERROR("Failed to create DSV descriptor for depth buffer {}", n);
                return false;
            }
        }

        m_BackBufferRenderTargets.resize(imageCount);
        for (uint32_t n = 0; n < imageCount; ++n)
        {
            RenderTargetCreateInfo rtDesc;
            rtDesc.width = m_DeviceParameters.backBufferWidth;
            rtDesc.height = m_DeviceParameters.backBufferHeight;
            rtDesc.attachments = {
                FramebufferAttachments {
                    .name = "[BackBufferColor " + std::to_string(n) + "]",
                    .format = m_DeviceParameters.swapChainFormat,
                    .state = nri::Layout::PRESENT,
                    .nativeObjectPtr = m_BackBufferTextures[n],
                    .isNativeObject = true,
                    .nativeObjectType = 2
                },
                FramebufferAttachments {
                    .name = "[BackBufferDepth " + std::to_string(n) + "]",
                    .format = nri::Format::D32_SFLOAT,
                    .state = nri::Layout::DEPTH_STENCIL_ATTACHMENT,
                    .nativeObjectPtr = m_DepthBufferTextures[n],
                    .isNativeObject = true,
                    .nativeObjectType = 2
                }
            };

            m_BackBufferRenderTargets[n] = RenderTarget::Create(rtDesc, "[BackBuffer RT " + std::to_string(n) + "]");
        }

        m_SwapChainIndex = 0;
        return true;
    }

    void DeviceManager_VK::DestroySwapChain()
    {
        WaitForIdle();

        m_BackBufferRenderTargets.clear();

        for (auto &rtv : m_BackBufferRTVs)
        {
            if (rtv)
            {
                m_NRI.DestroyDescriptor(rtv);
                rtv = nullptr;
            }
        }
        m_BackBufferRTVs.clear();

        for (auto &tex : m_BackBufferTextures)
        {
            if (tex)
            {
                m_NRI.DestroyTexture(tex);
                tex = nullptr;
            }
        }
        m_BackBufferTextures.clear();

        for (auto &dsv : m_DepthBufferDSVs)
        {
            if (dsv)
            {
                m_NRI.DestroyDescriptor(dsv);
                dsv = nullptr;
            }
        }
        m_DepthBufferDSVs.clear();

        for (auto &tex : m_DepthBufferTextures)
        {
            if (tex)
            {
                m_NRI.DestroyTexture(tex);
                tex = nullptr;
            }
        }
        m_DepthBufferTextures.clear();

        for (auto &mem : m_DepthBufferMemories)
        {
            if (mem)
            {
                m_NRI.FreeMemory(mem);
                mem = nullptr;
            }
        }
        m_DepthBufferMemories.clear();

        if (m_SwapChain)
        {
            m_VulkanDevice.destroySwapchainKHR(m_SwapChain);
            m_SwapChain = nullptr;
        }

        m_SwapchainImages.clear();
    }

    void DeviceManager_VK::CreateDescriptorPool()
    {
        vk::DescriptorPoolSize poolSizes[] =
        {
            { vk::DescriptorType::eCombinedImageSampler, 100 },
            { vk::DescriptorType::eSampledImage, 100 }
        };

        vk::DescriptorPoolCreateInfo createInfo = {};
        createInfo.flags = vk::DescriptorPoolCreateFlagBits::eFreeDescriptorSet;
        createInfo.maxSets = 0;
        for (auto poolSize : poolSizes)
            createInfo.maxSets += poolSize.descriptorCount;
        createInfo.poolSizeCount = std::size(poolSizes);
        createInfo.pPoolSizes = poolSizes;

        m_DescriptorPool = m_VulkanDevice.createDescriptorPool(createInfo);
        LOG_ASSERT(m_DescriptorPool, "[Vulkan] Failed to create descriptor pool");
    }

    void DeviceManager_VK::WaitForIdle()
    {
        if (m_Device)
        {
            std::scoped_lock lock(GPUUploadSync::GetWaitIdleMutex(), GPUUploadSync::GetQueueMutex());
            m_NRI.DeviceWaitIdle(m_Device);
        }
        else if (m_VulkanDevice)
        {
            std::scoped_lock lock(GPUUploadSync::GetWaitIdleMutex(), GPUUploadSync::GetQueueMutex());
            m_VulkanDevice.waitIdle();
        }
    }

#ifdef PLATFORM_WINDOWS
    bool DeviceManager_VK::InitWindowsSharedInterop()
    {
        if (m_WindowsInteropAttempted)
            return m_UseSharedOffscreenInterop;

        m_WindowsInteropAttempted = true;
        m_UseSharedOffscreenInterop = false;

        if (!IsVulkanDeviceExtensionEnabled(VK_KHR_EXTERNAL_MEMORY_WIN32_EXTENSION_NAME) ||
            !IsVulkanDeviceExtensionEnabled(VK_KHR_EXTERNAL_SEMAPHORE_WIN32_EXTENSION_NAME))
        {
            LOG_WARN("[DeviceManager_VK] Win32 external memory/semaphore extensions unavailable; falling back to standard offscreen buffers");
            return false;
        }

        // Match the Vulkan physical device adapter LUID so D3D11 and Vulkan share the exact same GPU.
        vk::PhysicalDeviceIDProperties idProps{};
        vk::PhysicalDeviceProperties2 props2{};
        props2.pNext = &idProps;
        m_VulkanPhysicalDevice.getProperties2(&props2);

        Microsoft::WRL::ComPtr<IDXGIFactory4> dxgiFactory;
        HRESULT hr = CreateDXGIFactory1(IID_PPV_ARGS(&dxgiFactory));
        if (FAILED(hr) || !dxgiFactory)
        {
            LOG_WARN("[DeviceManager_VK] Failed to create IDXGIFactory4 for shared offscreen interop (hr=0x{:08X})", (uint32_t)hr);
            return false;
        }

        Microsoft::WRL::ComPtr<IDXGIAdapter1> adapter;
        if (idProps.deviceLUIDValid)
        {
            LUID luid{};
            static_assert(sizeof(LUID) == sizeof(idProps.deviceLUID));
            memcpy(&luid, idProps.deviceLUID.data(), sizeof(LUID));
            hr = dxgiFactory->EnumAdapterByLuid(luid, IID_PPV_ARGS(&adapter));
        }
        if (FAILED(hr) || !adapter)
        {
            hr = dxgiFactory->EnumAdapters1(0, &adapter);
        }
        if (FAILED(hr) || !adapter)
        {
            LOG_WARN("[DeviceManager_VK] Failed to find matching DXGI adapter for shared offscreen interop");
            return false;
        }

        const D3D_FEATURE_LEVEL featureLevels[] = { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0 };
        Microsoft::WRL::ComPtr<ID3D11DeviceContext> d3d11Context;
        hr = D3D11CreateDevice(
            adapter.Get(),
            D3D_DRIVER_TYPE_UNKNOWN,
            nullptr,
            D3D11_CREATE_DEVICE_BGRA_SUPPORT,
            featureLevels,
            _countof(featureLevels),
            D3D11_SDK_VERSION,
            &m_InteropD3D11Device,
            nullptr,
            &d3d11Context);
        if (FAILED(hr) || !m_InteropD3D11Device)
        {
            LOG_WARN("[DeviceManager_VK] Failed to create D3D11 interop device (hr=0x{:08X})", (uint32_t)hr);
            DestroyWindowsSharedInterop();
            return false;
        }

        hr = m_InteropD3D11Device.As(&m_InteropD3D11Device5);
        if (FAILED(hr) || !m_InteropD3D11Device5)
        {
            LOG_WARN("[DeviceManager_VK] ID3D11Device5 unavailable for shared fence interop (hr=0x{:08X})", (uint32_t)hr);
            DestroyWindowsSharedInterop();
            return false;
        }

        hr = m_InteropD3D11Device5->CreateFence(0, D3D11_FENCE_FLAG_SHARED, IID_PPV_ARGS(&m_InteropD3D11Fence));
        if (FAILED(hr) || !m_InteropD3D11Fence)
        {
            LOG_WARN("[DeviceManager_VK] Failed to create shared D3D11 fence (hr=0x{:08X})", (uint32_t)hr);
            DestroyWindowsSharedInterop();
            return false;
        }

        hr = m_InteropD3D11Fence->CreateSharedHandle(nullptr, GENERIC_ALL, nullptr, &m_SharedFenceHandle);
        if (FAILED(hr) || !m_SharedFenceHandle)
        {
            LOG_WARN("[DeviceManager_VK] Failed to create shared fence NT handle (hr=0x{:08X})", (uint32_t)hr);
            DestroyWindowsSharedInterop();
            return false;
        }

        vk::SemaphoreTypeCreateInfo semTypeInfo{};
        semTypeInfo.semaphoreType = vk::SemaphoreType::eTimeline;
        semTypeInfo.initialValue = 0;

        vk::SemaphoreCreateInfo semInfo{};
        semInfo.pNext = &semTypeInfo;

        const vk::Result semRes = m_VulkanDevice.createSemaphore(&semInfo, nullptr, &m_SharedFenceSemaphore);
        if (semRes != vk::Result::eSuccess || !m_SharedFenceSemaphore)
        {
            LOG_WARN("[DeviceManager_VK] Failed to create Vulkan timeline semaphore ({})", vk::to_string(semRes));
            DestroyWindowsSharedInterop();
            return false;
        }

        vk::ImportSemaphoreWin32HandleInfoKHR importSemInfo{};
        importSemInfo.semaphore = m_SharedFenceSemaphore;
        importSemInfo.handleType = vk::ExternalSemaphoreHandleTypeFlagBits::eD3D12Fence;
        importSemInfo.handle = m_SharedFenceHandle;

        const vk::Result importRes = m_VulkanDevice.importSemaphoreWin32HandleKHR(&importSemInfo);
        if (importRes != vk::Result::eSuccess)
        {
            LOG_WARN("[DeviceManager_VK] Failed to import shared D3D11 fence into Vulkan ({})", vk::to_string(importRes));
            DestroyWindowsSharedInterop();
            return false;
        }

        m_SharedFenceValue = 0;
        m_UseSharedOffscreenInterop = true;
        LOG_INFO("[DeviceManager_VK] Initialized Windows D3D11 <-> Vulkan shared offscreen texture & fence interop");
        return true;
    }

    void DeviceManager_VK::DestroyWindowsSharedInterop()
    {
        if (m_SharedFenceSemaphore && m_VulkanDevice)
        {
            m_VulkanDevice.destroySemaphore(m_SharedFenceSemaphore);
            m_SharedFenceSemaphore = nullptr;
        }
        if (m_SharedFenceHandle)
        {
            CloseHandle(m_SharedFenceHandle);
            m_SharedFenceHandle = nullptr;
        }
        m_InteropD3D11Fence.Reset();
        m_InteropD3D11Device5.Reset();
        m_InteropD3D11Device.Reset();
        m_UseSharedOffscreenInterop = false;
    }
#endif

    bool DeviceManager_VK::CreateOffscreenBuffers()
    {
        DestroyOffscreenBuffers(false);

#ifdef PLATFORM_WINDOWS
        InitWindowsSharedInterop();
        ++m_OffscreenSurfaceGeneration;
        m_HasPresentedCurrentGeneration = false;
#endif

        uint32_t width = std::max(1u, m_DeviceParameters.backBufferWidth);
        uint32_t height = std::max(1u, m_DeviceParameters.backBufferHeight);
        uint32_t bufferCount = std::max(1u, m_DeviceParameters.swapChainBufferCount);

        m_BackBufferTextures.resize(bufferCount, nullptr);
        m_BackBufferRTVs.resize(bufferCount, nullptr);
        m_DepthBufferTextures.resize(bufferCount, nullptr);
        m_DepthBufferMemories.resize(bufferCount, nullptr);
        m_DepthBufferDSVs.resize(bufferCount, nullptr);
        m_OffscreenColorMemories.resize(bufferCount, nullptr);

#ifdef PLATFORM_WINDOWS
        if (m_UseSharedOffscreenInterop)
        {
            m_OffscreenD3D11Textures.resize(bufferCount);
            m_OffscreenSharedHandles.resize(bufferCount, nullptr);
            m_OffscreenVkImages.resize(bufferCount, nullptr);
            m_OffscreenVkMemories.resize(bufferCount, nullptr);
            m_OffscreenBufferFenceValues.assign(bufferCount, 0);
            m_LastPresentedBufferIndex = 0;
        }
#endif

        for (uint32_t i = 0; i < bufferCount; ++i)
        {
#ifdef PLATFORM_WINDOWS
            if (m_UseSharedOffscreenInterop)
            {
                D3D11_TEXTURE2D_DESC texDesc{};
                texDesc.Width = width;
                texDesc.Height = height;
                texDesc.MipLevels = 1;
                texDesc.ArraySize = 1;
                texDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
                texDesc.SampleDesc = { 1, 0 };
                texDesc.Usage = D3D11_USAGE_DEFAULT;
                texDesc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
                texDesc.CPUAccessFlags = 0;
                texDesc.MiscFlags = D3D11_RESOURCE_MISC_SHARED | D3D11_RESOURCE_MISC_SHARED_NTHANDLE;

                HRESULT hr = m_InteropD3D11Device->CreateTexture2D(&texDesc, nullptr, &m_OffscreenD3D11Textures[i]);
                if (FAILED(hr) || !m_OffscreenD3D11Textures[i])
                {
                    LOG_ERROR("[DeviceManager_VK] CreateTexture2D shared failed (hr=0x{:08X})", (uint32_t)hr);
                    DestroyOffscreenBuffers();
                    m_UseSharedOffscreenInterop = false;
                    return CreateOffscreenBuffers();
                }

                Microsoft::WRL::ComPtr<IDXGIResource1> dxgiResource;
                hr = m_OffscreenD3D11Textures[i].As(&dxgiResource);
                if (FAILED(hr) || !dxgiResource)
                {
                    DestroyOffscreenBuffers();
                    m_UseSharedOffscreenInterop = false;
                    return CreateOffscreenBuffers();
                }

                hr = dxgiResource->CreateSharedHandle(
                    nullptr,
                    DXGI_SHARED_RESOURCE_READ | DXGI_SHARED_RESOURCE_WRITE,
                    nullptr,
                    &m_OffscreenSharedHandles[i]);
                if (FAILED(hr) || !m_OffscreenSharedHandles[i])
                {
                    LOG_ERROR("[DeviceManager_VK] CreateSharedHandle failed (hr=0x{:08X})", (uint32_t)hr);
                    DestroyOffscreenBuffers();
                    m_UseSharedOffscreenInterop = false;
                    return CreateOffscreenBuffers();
                }

                const vk::Format vkFormat = static_cast<vk::Format>(nriConvertNRIFormatToVK(m_DeviceParameters.swapChainFormat));
                const vk::ImageUsageFlags imageUsage =
                    vk::ImageUsageFlagBits::eColorAttachment |
                    vk::ImageUsageFlagBits::eTransferSrc |
                    vk::ImageUsageFlagBits::eTransferDst |
                    vk::ImageUsageFlagBits::eSampled;

                vk::ExternalMemoryImageCreateInfo extImageInfo{};
                extImageInfo.handleTypes = vk::ExternalMemoryHandleTypeFlagBits::eD3D11Texture;

                vk::ImageCreateInfo imageInfo{};
                imageInfo.pNext = &extImageInfo;
                imageInfo.imageType = vk::ImageType::e2D;
                imageInfo.format = vkFormat;
                imageInfo.extent = vk::Extent3D{ width, height, 1 };
                imageInfo.mipLevels = 1;
                imageInfo.arrayLayers = 1;
                imageInfo.samples = vk::SampleCountFlagBits::e1;
                imageInfo.tiling = vk::ImageTiling::eOptimal;
                imageInfo.usage = imageUsage;
                imageInfo.sharingMode = vk::SharingMode::eExclusive;
                imageInfo.initialLayout = vk::ImageLayout::eUndefined;

                if (m_VulkanDevice.createImage(&imageInfo, nullptr, &m_OffscreenVkImages[i]) != vk::Result::eSuccess)
                {
                    DestroyOffscreenBuffers();
                    m_UseSharedOffscreenInterop = false;
                    return CreateOffscreenBuffers();
                }

                const vk::MemoryRequirements memReqs = m_VulkanDevice.getImageMemoryRequirements(m_OffscreenVkImages[i]);
                vk::MemoryWin32HandlePropertiesKHR handleProps{};
                if (m_VulkanDevice.getMemoryWin32HandlePropertiesKHR(
                        vk::ExternalMemoryHandleTypeFlagBits::eD3D11Texture,
                        m_OffscreenSharedHandles[i],
                        &handleProps) != vk::Result::eSuccess)
                {
                    DestroyOffscreenBuffers();
                    m_UseSharedOffscreenInterop = false;
                    return CreateOffscreenBuffers();
                }

                const uint32_t typeMask = memReqs.memoryTypeBits & handleProps.memoryTypeBits;
                uint32_t memoryTypeIndex = UINT32_MAX;
                for (uint32_t bit = 0; bit < 32; ++bit)
                {
                    if ((typeMask & (1u << bit)) != 0)
                    {
                        memoryTypeIndex = bit;
                        break;
                    }
                }
                if (memoryTypeIndex == UINT32_MAX)
                {
                    DestroyOffscreenBuffers();
                    m_UseSharedOffscreenInterop = false;
                    return CreateOffscreenBuffers();
                }

                vk::MemoryDedicatedAllocateInfo dedicatedInfo{};
                dedicatedInfo.image = m_OffscreenVkImages[i];

                vk::ImportMemoryWin32HandleInfoKHR importMemInfo{};
                importMemInfo.pNext = &dedicatedInfo;
                importMemInfo.handleType = vk::ExternalMemoryHandleTypeFlagBits::eD3D11Texture;
                importMemInfo.handle = m_OffscreenSharedHandles[i];

                vk::MemoryAllocateInfo allocInfo{};
                allocInfo.pNext = &importMemInfo;
                allocInfo.allocationSize = memReqs.size;
                allocInfo.memoryTypeIndex = memoryTypeIndex;

                if (m_VulkanDevice.allocateMemory(&allocInfo, nullptr, &m_OffscreenVkMemories[i]) != vk::Result::eSuccess)
                {
                    DestroyOffscreenBuffers();
                    m_UseSharedOffscreenInterop = false;
                    return CreateOffscreenBuffers();
                }

                m_VulkanDevice.bindImageMemory(m_OffscreenVkImages[i], m_OffscreenVkMemories[i], 0);

                nri::TextureVKDesc texVKDesc{};
                texVKDesc.vkImage = (uint64_t)(VkImage)m_OffscreenVkImages[i];
                texVKDesc.vkFormat = (int32_t)vkFormat;
                texVKDesc.vkImageType = (int32_t)VK_IMAGE_TYPE_2D;
                texVKDesc.vkImageUsageFlags = static_cast<uint32_t>(imageUsage);
                texVKDesc.width = static_cast<nri::Dim_t>(width);
                texVKDesc.height = static_cast<nri::Dim_t>(height);
                texVKDesc.depth = 1;
                texVKDesc.mipNum = 1;
                texVKDesc.layerNum = 1;
                texVKDesc.sampleNum = 1;

                if (m_WrapperVK.CreateTextureVK(*m_Device, texVKDesc, m_BackBufferTextures[i]) != nri::Result::SUCCESS)
                {
                    DestroyOffscreenBuffers();
                    m_UseSharedOffscreenInterop = false;
                    return CreateOffscreenBuffers();
                }
            }
            else
#endif
            {
                // Color texture (non-interop fallback)
                nri::TextureDesc colorDesc{};
                colorDesc.type = nri::TextureType::TEXTURE_2D;
                colorDesc.usage = nri::TextureUsageBits::COLOR_ATTACHMENT;
                if ((m_NRI.GetFormatSupport(*m_Device, m_DeviceParameters.swapChainFormat) & nri::FormatSupportBits::HOST_COPY) != 0)
                {
                    colorDesc.usage |= nri::TextureUsageBits::HOST_TRANSFER;
                }
                colorDesc.format = m_DeviceParameters.swapChainFormat;
                colorDesc.width = static_cast<nri::Dim_t>(width);
                colorDesc.height = static_cast<nri::Dim_t>(height);
                colorDesc.depth = 1;
                colorDesc.mipNum = 1;
                colorDesc.layerNum = 1;
                colorDesc.sampleNum = 1;

                if (m_NRI.CreateTexture(*m_Device, colorDesc, m_BackBufferTextures[i]) != nri::Result::SUCCESS)
                    return false;

                nri::ResourceGroupDesc colorResGroup{};
                colorResGroup.textureNum = 1;
                colorResGroup.textures = &m_BackBufferTextures[i];
                colorResGroup.memoryLocation = nri::MemoryLocation::DEVICE;
                if (m_HelperNRI.AllocateAndBindMemory(*m_Device, colorResGroup, &m_OffscreenColorMemories[i]) != nri::Result::SUCCESS)
                    return false;
            }

            m_NRI.SetDebugName((nri::Object *)m_BackBufferTextures[i], ("[Offscreen Color " + std::to_string(i) + "]").c_str());
            nri::TextureViewDesc rtvDesc{};
            rtvDesc.texture = m_BackBufferTextures[i];
            rtvDesc.type = nri::TextureView::COLOR_ATTACHMENT;
            rtvDesc.format = m_DeviceParameters.swapChainFormat;
            rtvDesc.mipOffset = 0;
            rtvDesc.mipNum = 1;
            rtvDesc.layerOffset = 0;
            rtvDesc.layerNum = 1;
            if (m_NRI.CreateTextureView(rtvDesc, m_BackBufferRTVs[i]) != nri::Result::SUCCESS)
                return false;

            // Depth texture
            nri::TextureDesc depthDesc{};
            depthDesc.type = nri::TextureType::TEXTURE_2D;
            depthDesc.usage = nri::TextureUsageBits::DEPTH_STENCIL_ATTACHMENT;
            depthDesc.format = nri::Format::D32_SFLOAT;
            depthDesc.width = static_cast<nri::Dim_t>(width);
            depthDesc.height = static_cast<nri::Dim_t>(height);
            depthDesc.depth = 1;
            depthDesc.mipNum = 1;
            depthDesc.layerNum = 1;
            depthDesc.sampleNum = 1;

            if (m_NRI.CreateTexture(*m_Device, depthDesc, m_DepthBufferTextures[i]) != nri::Result::SUCCESS)
                return false;
            m_NRI.SetDebugName((nri::Object *)m_DepthBufferTextures[i], ("[Offscreen Depth " + std::to_string(i) + "]").c_str());

            nri::ResourceGroupDesc depthResGroup{};
            depthResGroup.textureNum = 1;
            depthResGroup.textures = &m_DepthBufferTextures[i];
            depthResGroup.memoryLocation = nri::MemoryLocation::DEVICE;
            if (m_HelperNRI.AllocateAndBindMemory(*m_Device, depthResGroup, &m_DepthBufferMemories[i]) != nri::Result::SUCCESS)
                return false;

            nri::TextureViewDesc dsvDesc{};
            dsvDesc.texture = m_DepthBufferTextures[i];
            dsvDesc.type = nri::TextureView::DEPTH_STENCIL_ATTACHMENT;
            dsvDesc.format = nri::Format::D32_SFLOAT;
            dsvDesc.mipOffset = 0;
            dsvDesc.mipNum = 1;
            dsvDesc.layerOffset = 0;
            dsvDesc.layerNum = 1;
            if (m_NRI.CreateTextureView(dsvDesc, m_DepthBufferDSVs[i]) != nri::Result::SUCCESS)
                return false;
        }

        m_BackBufferRenderTargets.resize(bufferCount);
        for (uint32_t n = 0; n < bufferCount; ++n)
        {
            RenderTargetCreateInfo rtDesc;
            rtDesc.width = width;
            rtDesc.height = height;
            rtDesc.attachments = {
                FramebufferAttachments {
                    .name = "[OffscreenColor " + std::to_string(n) + "]",
                    .format = m_DeviceParameters.swapChainFormat,
                    .state = nri::Layout::PRESENT,
                    .nativeObjectPtr = m_BackBufferTextures[n],
                    .isNativeObject = true,
                    .nativeObjectType = 2
                },
                FramebufferAttachments {
                    .name = "[OffscreenDepth " + std::to_string(n) + "]",
                    .format = nri::Format::D32_SFLOAT,
                    .state = nri::Layout::DEPTH_STENCIL_ATTACHMENT,
                    .nativeObjectPtr = m_DepthBufferTextures[n],
                    .isNativeObject = true,
                    .nativeObjectType = 2
                }
            };
            m_BackBufferRenderTargets[n] = RenderTarget::Create(rtDesc, "[Offscreen RT " + std::to_string(n) + "]");
        }

        m_SwapChainIndex = 0;
        return true;
    }

    void DeviceManager_VK::ReleaseExpiredOffscreenSets()
    {
#ifdef PLATFORM_WINDOWS
        for (auto it = m_RetiredOffscreenSets.begin(); it != m_RetiredOffscreenSets.end(); )
        {
            if (m_FrameIndex >= it->retireAtFrame)
            {
                it->renderTargets.clear();
                for (auto &rtv : it->backBufferRTVs) { if (rtv) m_NRI.DestroyDescriptor(rtv); }
                for (auto &tex : it->backBufferTextures) { if (tex) m_NRI.DestroyTexture(tex); }
                for (auto &mem : it->colorMemories) { if (mem) m_NRI.FreeMemory(mem); }
                for (auto &dsv : it->depthDSVs) { if (dsv) m_NRI.DestroyDescriptor(dsv); }
                for (auto &tex : it->depthTextures) { if (tex) m_NRI.DestroyTexture(tex); }
                for (auto &mem : it->depthMemories) { if (mem) m_NRI.FreeMemory(mem); }
                for (auto &img : it->vkImages) { if (img && m_VulkanDevice) m_VulkanDevice.destroyImage(img); }
                for (auto &mem : it->vkMemories) { if (mem && m_VulkanDevice) m_VulkanDevice.freeMemory(mem); }
                for (auto &h : it->sharedHandles) { if (h) CloseHandle(h); }
                it->d3d11Textures.clear();
                it = m_RetiredOffscreenSets.erase(it);
            }
            else
            {
                ++it;
            }
        }
#endif
    }

    void DeviceManager_VK::DestroyOffscreenBuffers(bool immediateRelease)
    {
        WaitForIdle();

#ifdef PLATFORM_WINDOWS
        if (!immediateRelease && m_UseSharedOffscreenInterop && !m_OffscreenSharedHandles.empty())
        {
            RetiredOffscreenSet retired{};
            retired.retireAtFrame = m_FrameIndex + 4;
            retired.renderTargets = std::move(m_BackBufferRenderTargets);
            retired.backBufferRTVs = std::move(m_BackBufferRTVs);
            retired.backBufferTextures = std::move(m_BackBufferTextures);
            retired.colorMemories = std::move(m_OffscreenColorMemories);
            retired.depthDSVs = std::move(m_DepthBufferDSVs);
            retired.depthTextures = std::move(m_DepthBufferTextures);
            retired.depthMemories = std::move(m_DepthBufferMemories);
            retired.vkImages = std::move(m_OffscreenVkImages);
            retired.vkMemories = std::move(m_OffscreenVkMemories);
            retired.sharedHandles = std::move(m_OffscreenSharedHandles);
            retired.d3d11Textures = std::move(m_OffscreenD3D11Textures);
            m_RetiredOffscreenSets.push_back(std::move(retired));
            m_OffscreenBufferFenceValues.clear();
            return;
        }

        if (immediateRelease)
        {
            DestroyAllAuxSharedSurfaces();
            for (auto &retired : m_RetiredOffscreenSets)
            {
                retired.renderTargets.clear();
                for (auto &rtv : retired.backBufferRTVs) { if (rtv) m_NRI.DestroyDescriptor(rtv); }
                for (auto &tex : retired.backBufferTextures) { if (tex) m_NRI.DestroyTexture(tex); }
                for (auto &mem : retired.colorMemories) { if (mem) m_NRI.FreeMemory(mem); }
                for (auto &dsv : retired.depthDSVs) { if (dsv) m_NRI.DestroyDescriptor(dsv); }
                for (auto &tex : retired.depthTextures) { if (tex) m_NRI.DestroyTexture(tex); }
                for (auto &mem : retired.depthMemories) { if (mem) m_NRI.FreeMemory(mem); }
                for (auto &img : retired.vkImages) { if (img && m_VulkanDevice) m_VulkanDevice.destroyImage(img); }
                for (auto &mem : retired.vkMemories) { if (mem && m_VulkanDevice) m_VulkanDevice.freeMemory(mem); }
                for (auto &h : retired.sharedHandles) { if (h) CloseHandle(h); }
                retired.d3d11Textures.clear();
            }
            m_RetiredOffscreenSets.clear();
            m_LastValidSharedSurfaceInfo = {};
            m_HasPresentedCurrentGeneration = false;
        }
#endif

        m_BackBufferRenderTargets.clear();

        for (auto &rtv : m_BackBufferRTVs)
        {
            if (rtv) m_NRI.DestroyDescriptor(rtv);
        }
        m_BackBufferRTVs.clear();

        for (auto &tex : m_BackBufferTextures)
        {
            if (tex) m_NRI.DestroyTexture(tex);
        }
        m_BackBufferTextures.clear();

        for (auto &mem : m_OffscreenColorMemories)
        {
            if (mem) m_NRI.FreeMemory(mem);
        }
        m_OffscreenColorMemories.clear();

        for (auto &dsv : m_DepthBufferDSVs)
        {
            if (dsv) m_NRI.DestroyDescriptor(dsv);
        }
        m_DepthBufferDSVs.clear();

        for (auto &tex : m_DepthBufferTextures)
        {
            if (tex) m_NRI.DestroyTexture(tex);
        }
        m_DepthBufferTextures.clear();

        for (auto &mem : m_DepthBufferMemories)
        {
            if (mem) m_NRI.FreeMemory(mem);
        }
        m_DepthBufferMemories.clear();

#ifdef PLATFORM_WINDOWS
        for (auto &img : m_OffscreenVkImages)
        {
            if (img && m_VulkanDevice) m_VulkanDevice.destroyImage(img);
        }
        m_OffscreenVkImages.clear();

        for (auto &mem : m_OffscreenVkMemories)
        {
            if (mem && m_VulkanDevice) m_VulkanDevice.freeMemory(mem);
        }
        m_OffscreenVkMemories.clear();

        for (auto &h : m_OffscreenSharedHandles)
        {
            if (h) CloseHandle(h);
        }
        m_OffscreenSharedHandles.clear();
        m_OffscreenD3D11Textures.clear();
        m_OffscreenBufferFenceValues.clear();
#endif
    }

    void *DeviceManager_VK::GetSharedBackBufferHandle()
    {
#ifdef PLATFORM_WINDOWS
        if (m_UseSharedOffscreenInterop && m_LastPresentedBufferIndex < m_OffscreenSharedHandles.size())
        {
            return (void *)m_OffscreenSharedHandles[m_LastPresentedBufferIndex];
        }
#endif
        nri::Texture *backBuffer = GetCurrentBackBuffer();
        if (!backBuffer)
            return nullptr;
        return (void*)(uintptr_t)m_NRI.GetTextureNativeObject(backBuffer);
    }

    bool DeviceManager_VK::GetSharedBackBufferInfo(SharedSurfaceInfo &outInfo)
    {
#ifdef PLATFORM_WINDOWS
        if (m_UseSharedOffscreenInterop)
        {
            if (!m_HasPresentedCurrentGeneration && m_LastValidSharedSurfaceInfo.sharedTextureHandle != nullptr)
            {
                outInfo = m_LastValidSharedSurfaceInfo;
                return true;
            }
            if (m_HasPresentedCurrentGeneration && m_LastPresentedBufferIndex < m_OffscreenSharedHandles.size())
            {
                outInfo.sharedTextureHandle = (void *)m_OffscreenSharedHandles[m_LastPresentedBufferIndex];
                outInfo.sharedFenceHandle = (void *)m_SharedFenceHandle;
                outInfo.fenceValue = (m_LastPresentedBufferIndex < m_OffscreenBufferFenceValues.size())
                    ? m_OffscreenBufferFenceValues[m_LastPresentedBufferIndex]
                    : 0;
                outInfo.surfaceGeneration = m_OffscreenSurfaceGeneration;
                outInfo.width = m_DeviceParameters.backBufferWidth;
                outInfo.height = m_DeviceParameters.backBufferHeight;
                outInfo.dxgiFormat = static_cast<uint32_t>(DXGI_FORMAT_B8G8R8A8_UNORM);
                outInfo.bufferIndex = m_LastPresentedBufferIndex;
                return outInfo.sharedTextureHandle != nullptr;
            }
        }
#endif
        (void)outInfo;
        return false;
    }

    bool DeviceManager_VK::CreateOrResizeAuxSharedSurface(uint32_t id, uint32_t width, uint32_t height)
    {
#ifdef PLATFORM_WINDOWS
        if (!m_DeviceParameters.offscreen || !m_VulkanDevice || !m_Device)
            return false;

        if (!m_UseSharedOffscreenInterop && !InitWindowsSharedInterop())
            return false;
        if (!m_UseSharedOffscreenInterop)
            return false;

        const uint32_t clampedW = std::max(1u, width);
        const uint32_t clampedH = std::max(1u, height);

        auto existingIt = m_AuxSharedSurfaces.find(id);
        if (existingIt != m_AuxSharedSurfaces.end())
        {
            if (existingIt->second.width == clampedW && existingIt->second.height == clampedH
                && !existingIt->second.renderTargets.empty())
            {
                return true;
            }
            // Retire existing buffers safely before recreating at new size
            if (!existingIt->second.sharedHandles.empty())
            {
                RetiredOffscreenSet retired{};
                retired.retireAtFrame = m_FrameIndex + 4;
                retired.renderTargets = std::move(existingIt->second.renderTargets);
                retired.backBufferRTVs = std::move(existingIt->second.backBufferRTVs);
                retired.backBufferTextures = std::move(existingIt->second.backBufferTextures);
                retired.depthDSVs = std::move(existingIt->second.depthDSVs);
                retired.depthTextures = std::move(existingIt->second.depthTextures);
                retired.depthMemories = std::move(existingIt->second.depthMemories);
                retired.vkImages = std::move(existingIt->second.vkImages);
                retired.vkMemories = std::move(existingIt->second.vkMemories);
                retired.sharedHandles = std::move(existingIt->second.sharedHandles);
                retired.d3d11Textures = std::move(existingIt->second.d3d11Textures);
                m_RetiredOffscreenSets.push_back(std::move(retired));
            }
        }

        AuxSharedSurface &surf = m_AuxSharedSurfaces[id];
        const SharedSurfaceInfo prevValid = surf.lastValidInfo;
        surf = AuxSharedSurface{};
        surf.width = clampedW;
        surf.height = clampedH;
        surf.generation = ++m_NextAuxSurfaceGeneration;
        surf.lastValidInfo = prevValid;

        constexpr uint32_t count = AuxSharedSurface::kBufferCount;
        surf.renderTargets.resize(count);
        surf.backBufferRTVs.resize(count, nullptr);
        surf.backBufferTextures.resize(count, nullptr);
        surf.depthDSVs.resize(count, nullptr);
        surf.depthTextures.resize(count, nullptr);
        surf.depthMemories.resize(count, nullptr);
        surf.vkImages.resize(count, nullptr);
        surf.vkMemories.resize(count, nullptr);
        surf.sharedHandles.resize(count, nullptr);
        surf.d3d11Textures.resize(count);
        surf.fenceValues.assign(count, 0);

        const vk::Format vkFormat = static_cast<vk::Format>(nriConvertNRIFormatToVK(m_DeviceParameters.swapChainFormat));
        const vk::ImageUsageFlags imageUsage =
            vk::ImageUsageFlagBits::eColorAttachment |
            vk::ImageUsageFlagBits::eTransferSrc |
            vk::ImageUsageFlagBits::eTransferDst |
            vk::ImageUsageFlagBits::eSampled;

        for (uint32_t i = 0; i < count; ++i)
        {
            D3D11_TEXTURE2D_DESC texDesc{};
            texDesc.Width = clampedW;
            texDesc.Height = clampedH;
            texDesc.MipLevels = 1;
            texDesc.ArraySize = 1;
            texDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
            texDesc.SampleDesc = { 1, 0 };
            texDesc.Usage = D3D11_USAGE_DEFAULT;
            texDesc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
            texDesc.CPUAccessFlags = 0;
            texDesc.MiscFlags = D3D11_RESOURCE_MISC_SHARED | D3D11_RESOURCE_MISC_SHARED_NTHANDLE;

            HRESULT hr = m_InteropD3D11Device->CreateTexture2D(&texDesc, nullptr, &surf.d3d11Textures[i]);
            if (FAILED(hr) || !surf.d3d11Textures[i])
            {
                DestroyAuxSharedSurface(id);
                return false;
            }

            Microsoft::WRL::ComPtr<IDXGIResource1> dxgiResource;
            hr = surf.d3d11Textures[i].As(&dxgiResource);
            if (FAILED(hr) || !dxgiResource)
            {
                DestroyAuxSharedSurface(id);
                return false;
            }

            hr = dxgiResource->CreateSharedHandle(nullptr, DXGI_SHARED_RESOURCE_READ | DXGI_SHARED_RESOURCE_WRITE, nullptr, &surf.sharedHandles[i]);
            if (FAILED(hr) || !surf.sharedHandles[i])
            {
                DestroyAuxSharedSurface(id);
                return false;
            }

            vk::ExternalMemoryImageCreateInfo extImageInfo{};
            extImageInfo.handleTypes = vk::ExternalMemoryHandleTypeFlagBits::eD3D11Texture;

            vk::ImageCreateInfo imageInfo{};
            imageInfo.pNext = &extImageInfo;
            imageInfo.imageType = vk::ImageType::e2D;
            imageInfo.format = vkFormat;
            imageInfo.extent = vk::Extent3D{ clampedW, clampedH, 1 };
            imageInfo.mipLevels = 1;
            imageInfo.arrayLayers = 1;
            imageInfo.samples = vk::SampleCountFlagBits::e1;
            imageInfo.tiling = vk::ImageTiling::eOptimal;
            imageInfo.usage = imageUsage;
            imageInfo.sharingMode = vk::SharingMode::eExclusive;
            imageInfo.initialLayout = vk::ImageLayout::eUndefined;

            if (m_VulkanDevice.createImage(&imageInfo, nullptr, &surf.vkImages[i]) != vk::Result::eSuccess)
            {
                DestroyAuxSharedSurface(id);
                return false;
            }

            const vk::MemoryRequirements memReqs = m_VulkanDevice.getImageMemoryRequirements(surf.vkImages[i]);
            vk::MemoryWin32HandlePropertiesKHR handleProps{};
            if (m_VulkanDevice.getMemoryWin32HandlePropertiesKHR(vk::ExternalMemoryHandleTypeFlagBits::eD3D11Texture, surf.sharedHandles[i], &handleProps) != vk::Result::eSuccess)
            {
                DestroyAuxSharedSurface(id);
                return false;
            }

            const uint32_t typeMask = memReqs.memoryTypeBits & handleProps.memoryTypeBits;
            uint32_t memoryTypeIndex = UINT32_MAX;
            for (uint32_t bit = 0; bit < 32; ++bit)
            {
                if ((typeMask & (1u << bit)) != 0)
                {
                    memoryTypeIndex = bit;
                    break;
                }
            }
            if (memoryTypeIndex == UINT32_MAX)
            {
                DestroyAuxSharedSurface(id);
                return false;
            }

            vk::MemoryDedicatedAllocateInfo dedicatedInfo{};
            dedicatedInfo.image = surf.vkImages[i];

            vk::ImportMemoryWin32HandleInfoKHR importMemInfo{};
            importMemInfo.pNext = &dedicatedInfo;
            importMemInfo.handleType = vk::ExternalMemoryHandleTypeFlagBits::eD3D11Texture;
            importMemInfo.handle = surf.sharedHandles[i];

            vk::MemoryAllocateInfo allocInfo{};
            allocInfo.pNext = &importMemInfo;
            allocInfo.allocationSize = memReqs.size;
            allocInfo.memoryTypeIndex = memoryTypeIndex;

            if (m_VulkanDevice.allocateMemory(&allocInfo, nullptr, &surf.vkMemories[i]) != vk::Result::eSuccess)
            {
                DestroyAuxSharedSurface(id);
                return false;
            }
            m_VulkanDevice.bindImageMemory(surf.vkImages[i], surf.vkMemories[i], 0);

            nri::TextureVKDesc texVKDesc{};
            texVKDesc.vkImage = (uint64_t)(VkImage)surf.vkImages[i];
            texVKDesc.vkFormat = (int32_t)vkFormat;
            texVKDesc.vkImageType = (int32_t)VK_IMAGE_TYPE_2D;
            texVKDesc.vkImageUsageFlags = static_cast<uint32_t>(imageUsage);
            texVKDesc.width = static_cast<nri::Dim_t>(clampedW);
            texVKDesc.height = static_cast<nri::Dim_t>(clampedH);
            texVKDesc.depth = 1;
            texVKDesc.mipNum = 1;
            texVKDesc.layerNum = 1;
            texVKDesc.sampleNum = 1;
            if (m_WrapperVK.CreateTextureVK(*m_Device, texVKDesc, surf.backBufferTextures[i]) != nri::Result::SUCCESS)
            {
                DestroyAuxSharedSurface(id);
                return false;
            }

            nri::TextureViewDesc rtvDesc{};
            rtvDesc.texture = surf.backBufferTextures[i];
            rtvDesc.type = nri::TextureView::COLOR_ATTACHMENT;
            rtvDesc.format = m_DeviceParameters.swapChainFormat;
            rtvDesc.mipNum = 1;
            rtvDesc.layerNum = 1;
            if (m_NRI.CreateTextureView(rtvDesc, surf.backBufferRTVs[i]) != nri::Result::SUCCESS)
            {
                DestroyAuxSharedSurface(id);
                return false;
            }

            nri::TextureDesc depthDesc{};
            depthDesc.type = nri::TextureType::TEXTURE_2D;
            depthDesc.usage = nri::TextureUsageBits::DEPTH_STENCIL_ATTACHMENT;
            depthDesc.format = nri::Format::D32_SFLOAT;
            depthDesc.width = static_cast<nri::Dim_t>(clampedW);
            depthDesc.height = static_cast<nri::Dim_t>(clampedH);
            depthDesc.depth = 1;
            depthDesc.mipNum = 1;
            depthDesc.layerNum = 1;
            depthDesc.sampleNum = 1;
            if (m_NRI.CreateTexture(*m_Device, depthDesc, surf.depthTextures[i]) != nri::Result::SUCCESS)
            {
                DestroyAuxSharedSurface(id);
                return false;
            }

            nri::ResourceGroupDesc depthResGroup{};
            depthResGroup.textureNum = 1;
            depthResGroup.textures = &surf.depthTextures[i];
            depthResGroup.memoryLocation = nri::MemoryLocation::DEVICE;
            if (m_HelperNRI.AllocateAndBindMemory(*m_Device, depthResGroup, &surf.depthMemories[i]) != nri::Result::SUCCESS)
            {
                DestroyAuxSharedSurface(id);
                return false;
            }

            nri::TextureViewDesc dsvDesc{};
            dsvDesc.texture = surf.depthTextures[i];
            dsvDesc.type = nri::TextureView::DEPTH_STENCIL_ATTACHMENT;
            dsvDesc.format = nri::Format::D32_SFLOAT;
            dsvDesc.mipNum = 1;
            dsvDesc.layerNum = 1;
            if (m_NRI.CreateTextureView(dsvDesc, surf.depthDSVs[i]) != nri::Result::SUCCESS)
            {
                DestroyAuxSharedSurface(id);
                return false;
            }

            RenderTargetCreateInfo rtDesc;
            rtDesc.width = clampedW;
            rtDesc.height = clampedH;
            rtDesc.attachments = {
                FramebufferAttachments {
                    .name = "[AuxColor " + std::to_string(id) + "_" + std::to_string(i) + "]",
                    .format = m_DeviceParameters.swapChainFormat,
                    .state = nri::Layout::PRESENT,
                    .nativeObjectPtr = surf.backBufferTextures[i],
                    .isNativeObject = true,
                    .nativeObjectType = 2
                },
                FramebufferAttachments {
                    .name = "[AuxDepth " + std::to_string(id) + "_" + std::to_string(i) + "]",
                    .format = nri::Format::D32_SFLOAT,
                    .state = nri::Layout::DEPTH_STENCIL_ATTACHMENT,
                    .nativeObjectPtr = surf.depthTextures[i],
                    .isNativeObject = true,
                    .nativeObjectType = 2
                }
            };
            surf.renderTargets[i] = RenderTarget::Create(rtDesc, "[Aux RT " + std::to_string(id) + "_" + std::to_string(i) + "]");
        }
        return true;
#else
        (void)id; (void)width; (void)height;
        return false;
#endif
    }

    void DeviceManager_VK::DestroyAuxSharedSurface(uint32_t id)
    {
#ifdef PLATFORM_WINDOWS
        auto it = m_AuxSharedSurfaces.find(id);
        if (it == m_AuxSharedSurfaces.end())
            return;

        WaitForIdle();
        AuxSharedSurface &surf = it->second;
        surf.renderTargets.clear();
        for (auto &rtv : surf.backBufferRTVs) { if (rtv) m_NRI.DestroyDescriptor(rtv); }
        for (auto &tex : surf.backBufferTextures) { if (tex) m_NRI.DestroyTexture(tex); }
        for (auto &dsv : surf.depthDSVs) { if (dsv) m_NRI.DestroyDescriptor(dsv); }
        for (auto &tex : surf.depthTextures) { if (tex) m_NRI.DestroyTexture(tex); }
        for (auto &mem : surf.depthMemories) { if (mem) m_NRI.FreeMemory(mem); }
        for (auto &img : surf.vkImages) { if (img && m_VulkanDevice) m_VulkanDevice.destroyImage(img); }
        for (auto &mem : surf.vkMemories) { if (mem && m_VulkanDevice) m_VulkanDevice.freeMemory(mem); }
        for (auto &h : surf.sharedHandles) { if (h) CloseHandle(h); }
        m_AuxSharedSurfaces.erase(it);
#else
        (void)id;
#endif
    }

    void DeviceManager_VK::DestroyAllAuxSharedSurfaces()
    {
#ifdef PLATFORM_WINDOWS
        std::vector<uint32_t> ids;
        ids.reserve(m_AuxSharedSurfaces.size());
        for (const auto &kv : m_AuxSharedSurfaces)
            ids.push_back(kv.first);
        for (uint32_t id : ids)
            DestroyAuxSharedSurface(id);
#endif
    }

    Ref<RenderTarget> DeviceManager_VK::GetAuxSharedSurfaceRenderTarget(uint32_t id)
    {
#ifdef PLATFORM_WINDOWS
        auto it = m_AuxSharedSurfaces.find(id);
        if (it == m_AuxSharedSurfaces.end() || it->second.renderTargets.empty())
            return nullptr;

        AuxSharedSurface &surf = it->second;
        surf.writeIndex = (surf.writeIndex + 1) % static_cast<uint32_t>(surf.renderTargets.size());
        if (m_SharedFenceSemaphore && surf.writeIndex < surf.fenceValues.size())
        {
            const uint64_t waitVal = surf.fenceValues[surf.writeIndex];
            if (waitVal > 0)
            {
                vk::SemaphoreWaitInfo waitInfo{};
                waitInfo.semaphoreCount = 1;
                waitInfo.pSemaphores = &m_SharedFenceSemaphore;
                waitInfo.pValues = &waitVal;
                (void)m_VulkanDevice.waitSemaphores(waitInfo, UINT64_MAX);
            }
        }
        surf.renderedThisFrame = true;
        return surf.renderTargets[surf.writeIndex];
#else
        (void)id;
        return nullptr;
#endif
    }

    bool DeviceManager_VK::GetAuxSharedSurfaceInfo(uint32_t id, SharedSurfaceInfo &outInfo)
    {
#ifdef PLATFORM_WINDOWS
        auto it = m_AuxSharedSurfaces.find(id);
        if (it == m_AuxSharedSurfaces.end() || !m_UseSharedOffscreenInterop)
            return false;

        const AuxSharedSurface &surf = it->second;
        if (!surf.hasPresented)
        {
            if (surf.lastValidInfo.sharedTextureHandle != nullptr)
            {
                outInfo = surf.lastValidInfo;
                return true;
            }
            return false;
        }
        if (surf.lastPresentedIndex < surf.sharedHandles.size())
        {
            outInfo.sharedTextureHandle = (void *)surf.sharedHandles[surf.lastPresentedIndex];
            outInfo.sharedFenceHandle = (void *)m_SharedFenceHandle;
            outInfo.fenceValue = (surf.lastPresentedIndex < surf.fenceValues.size()) ? surf.fenceValues[surf.lastPresentedIndex] : 0;
            outInfo.surfaceGeneration = surf.generation;
            outInfo.width = surf.width;
            outInfo.height = surf.height;
            outInfo.dxgiFormat = static_cast<uint32_t>(DXGI_FORMAT_B8G8R8A8_UNORM);
            outInfo.bufferIndex = surf.lastPresentedIndex;
            return outInfo.sharedTextureHandle != nullptr;
        }
#endif
        (void)id; (void)outInfo;
        return false;
    }

    bool DeviceManager_VK::ReadbackBackBuffer(void *outPixels, size_t bufferSize)
    {
        if (!outPixels || bufferSize == 0)
            return false;

        nri::Texture *backBuffer = GetCurrentBackBuffer();
        if (!backBuffer)
            return false;

        const auto &desc = m_NRI.GetTextureDesc(*backBuffer);
        size_t rowPitch = desc.width * 4;
        size_t requiredSize = rowPitch * desc.height;
        if (bufferSize < requiredSize)
            return false;

        nri::ReadbackTextureToHostMemoryDesc readbackDesc{};
        readbackDesc.srcTexture = backBuffer;
        readbackDesc.dstData = outPixels;
        readbackDesc.srcRegion = { 0, 0, 0, (nri::Dim_t)desc.width, (nri::Dim_t)desc.height, 1, 0, 0 };
        readbackDesc.dstRowPitch = (uint32_t)rowPitch;

        WaitForIdle();
        nri::Result res = m_NRI.ReadbackTextureToHostMemory(*m_NriGraphicsQueue, &readbackDesc, 1);
        return (res == nri::Result::SUCCESS);
    }
}
