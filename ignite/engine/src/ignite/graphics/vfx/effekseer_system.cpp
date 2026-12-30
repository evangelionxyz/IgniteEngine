// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"
#include "effekseer_system.hpp"

#include "ignite/core/device/device_manager.hpp"
#ifdef IGNITE_WITH_VULKAN
#include "ignite/core/device/device_manager_vk.hpp"
#endif
#include "ignite/scene/icamera.hpp"
#include "ignite/graphics/render_target.hpp"
#include "ignite/graphics/texture.hpp"

#include <Effekseer.h>
#include <Effekseer/Effekseer.DefaultFile.h>
#ifdef IGNITE_WITH_VULKAN
#include <EffekseerRendererVulkan.h>
#endif

#include <glm/gtc/matrix_transform.hpp>
#include <unordered_map>
#include <algorithm>
#include <cstring>
#include <fstream>
#include <mutex>

namespace ignite
{
    namespace
    {
        static std::string U16ToUtf8(const char16_t *u16)
        {
            if (!u16) return {};
            std::string out;
            for (const char16_t *p = u16; *p != 0; ++p)
            {
                const uint32_t cp = static_cast<uint32_t>(*p);
                if (cp < 0x80u)
                {
                    out.push_back(static_cast<char>(cp));
                }
                else if (cp < 0x800u)
                {
                    out.push_back(static_cast<char>(0xC0u | (cp >> 6)));
                    out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
                }
                else
                {
                    out.push_back(static_cast<char>(0xE0u | (cp >> 12)));
                    out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
                    out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
                }
            }
            return out;
        }

        static std::u16string Utf8ToU16(const std::string &utf8)
        {
            std::u16string out;
            out.reserve(utf8.size());
            size_t i = 0;
            while (i < utf8.size())
            {
                const uint8_t c = static_cast<uint8_t>(utf8[i]);
                if (c < 0x80u)
                {
                    out.push_back(static_cast<char16_t>(c));
                    ++i;
                }
                else if ((c & 0xE0u) == 0xC0u && i + 1 < utf8.size())
                {
                    uint32_t cp = ((c & 0x1Fu) << 6) | (static_cast<uint8_t>(utf8[i + 1]) & 0x3Fu);
                    out.push_back(static_cast<char16_t>(cp));
                    i += 2;
                }
                else if ((c & 0xF0u) == 0xE0u && i + 2 < utf8.size())
                {
                    uint32_t cp = ((c & 0x0Fu) << 12) | ((static_cast<uint8_t>(utf8[i + 1]) & 0x3Fu) << 6) |
                                  (static_cast<uint8_t>(utf8[i + 2]) & 0x3Fu);
                    out.push_back(static_cast<char16_t>(cp));
                    i += 3;
                }
                else
                {
                    ++i;
                }
            }
            return out;
        }

        static Effekseer::Matrix44 ToEfkMat44(const glm::mat4 &m)
        {
            Effekseer::Matrix44 r;
            // GLM is column-major; Effekseer Matrix44 is row-major (row-vector convention: v * M)
            for (int row = 0; row < 4; ++row)
                for (int col = 0; col < 4; ++col)
                    r.Values[row][col] = m[row][col];
            return r;
        }

        static Effekseer::Matrix43 ToEfkMat43(const glm::mat4 &m)
        {
            Effekseer::Matrix43 r;
            for (int row = 0; row < 4; ++row)
                for (int col = 0; col < 3; ++col)
                    r.Value[row][col] = m[row][col];
            return r;
        }

#ifdef IGNITE_WITH_VULKAN
        static VkFormat NriToVkFormat(nri::Format fmt)
        {
            switch (fmt)
            {
            case nri::Format::RGBA8_UNORM:        return VK_FORMAT_R8G8B8A8_UNORM;
            case nri::Format::RGBA8_SRGB:         return VK_FORMAT_R8G8B8A8_SRGB;
            case nri::Format::BGRA8_UNORM:        return VK_FORMAT_B8G8R8A8_UNORM;
            case nri::Format::BGRA8_SRGB:         return VK_FORMAT_B8G8R8A8_SRGB;
            case nri::Format::RGBA16_SFLOAT:      return VK_FORMAT_R16G16B16A16_SFLOAT;
            case nri::Format::RGBA32_SFLOAT:      return VK_FORMAT_R32G32B32A32_SFLOAT;
            case nri::Format::R11_G11_B10_UFLOAT: return VK_FORMAT_B10G11R11_UFLOAT_PACK32;
            case nri::Format::D16_UNORM:          return VK_FORMAT_D16_UNORM;
            case nri::Format::D24_UNORM_S8_UINT:  return VK_FORMAT_D24_UNORM_S8_UINT;
            case nri::Format::D32_SFLOAT:         return VK_FORMAT_D32_SFLOAT;
            case nri::Format::D32_SFLOAT_S8_UINT: return VK_FORMAT_D32_SFLOAT_S8_UINT;
            default:                              return VK_FORMAT_UNDEFINED;
            }
        }
#endif

        class IgniteEffekseerFileReader : public Effekseer::FileReader
        {
        public:
            explicit IgniteEffekseerFileReader(std::vector<uint8_t> data) : m_Data(std::move(data)) {}

            size_t Read(void *buffer, size_t size) override
            {
                if (m_Offset >= m_Data.size()) return 0;
                const size_t avail = m_Data.size() - m_Offset;
                const size_t toRead = std::min(size, avail);
                std::memcpy(buffer, m_Data.data() + m_Offset, toRead);
                m_Offset += toRead;
                return toRead;
            }

            void Seek(int position) override
            {
                m_Offset = std::clamp<size_t>(static_cast<size_t>(std::max(0, position)), 0, m_Data.size());
            }

            int GetPosition() const override { return static_cast<int>(m_Offset); }
            size_t GetLength() const override { return m_Data.size(); }

        private:
            std::vector<uint8_t> m_Data;
            size_t m_Offset = 0;
        };

        class IgniteEffekseerFileInterface : public Effekseer::FileInterface
        {
        public:
            Effekseer::FileReaderRef OpenRead(const char16_t *path) override
            {
                const std::string p = U16ToUtf8(path);
                std::ifstream ifs(std::filesystem::path(p), std::ios::binary | std::ios::ate);
                if (!ifs.is_open())
                    return nullptr;
                const std::streamsize sz = ifs.tellg();
                if (sz <= 0)
                    return nullptr;
                ifs.seekg(0, std::ios::beg);
                std::vector<uint8_t> data(static_cast<size_t>(sz));
                if (!ifs.read(reinterpret_cast<char *>(data.data()), sz))
                    return nullptr;
                return Effekseer::MakeRefPtr<IgniteEffekseerFileReader>(std::move(data));
            }

            Effekseer::FileWriterRef OpenWrite(const char16_t *) override { return nullptr; }
        };

        struct FramebufferCacheKey
        {
            uint64_t colorView = 0;
            uint64_t depthView = 0;
            uint32_t width = 0;
            uint32_t height = 0;

            bool operator==(const FramebufferCacheKey &o) const
            {
                return colorView == o.colorView && depthView == o.depthView && width == o.width && height == o.height;
            }
        };

        struct FramebufferCacheKeyHash
        {
            size_t operator()(const FramebufferCacheKey &k) const noexcept
            {
                size_t h = std::hash<uint64_t>{}(k.colorView);
                h ^= std::hash<uint64_t>{}(k.depthView) + 0x9e3779b9 + (h << 6) + (h >> 2);
                h ^= std::hash<uint32_t>{}(k.width) + 0x9e3779b9 + (h << 6) + (h >> 2);
                h ^= std::hash<uint32_t>{}(k.height) + 0x9e3779b9 + (h << 6) + (h >> 2);
                return h;
            }
        };
    }

    struct EffekseerSystem::Impl
    {
        Effekseer::ManagerRef manager;
        Effekseer::RefPtr<IgniteEffekseerFileInterface> fileInterface;
        std::unordered_map<std::string, Effekseer::EffectRef> effectCache;
        std::mutex mutex;
        int32_t maxSprites = 8000;
        bool cpuInitialized = false;
        bool gpuInitialized = false;

#ifdef IGNITE_WITH_VULKAN
        Effekseer::Backend::GraphicsDeviceRef graphicsDevice;
        EffekseerRenderer::RendererRef renderer;
        Effekseer::RefPtr<EffekseerRenderer::SingleFrameMemoryPool> memoryPool;
        Effekseer::RefPtr<EffekseerRenderer::CommandList> commandList;
        VkCommandPool transferCommandPool = VK_NULL_HANDLE;
        VkRenderPass renderPass = VK_NULL_HANDLE;
        VkFormat colorFormat = VK_FORMAT_UNDEFINED;
        VkFormat depthFormat = VK_FORMAT_UNDEFINED;
        std::unordered_map<FramebufferCacheKey, VkFramebuffer, FramebufferCacheKeyHash> framebuffers;
#endif
    };

    EffekseerSystem &EffekseerSystem::Get()
    {
        static EffekseerSystem s_Instance;
        return s_Instance;
    }

    EffekseerSystem::~EffekseerSystem()
    {
        Shutdown();
    }

    bool EffekseerSystem::InitCpuOnly(int32_t maxSprites)
    {
        if (!m_Impl)
            m_Impl = new Impl();

        std::lock_guard<std::mutex> lock(m_Impl->mutex);
        if (m_Impl->cpuInitialized)
            return true;

        m_Impl->maxSprites = std::max(256, maxSprites);
        m_Impl->fileInterface = Effekseer::MakeRefPtr<IgniteEffekseerFileInterface>();
        m_Impl->manager = Effekseer::Manager::Create(m_Impl->maxSprites);
        if (!m_Impl->manager)
            return false;

        m_Impl->manager->SetCoordinateSystem(Effekseer::CoordinateSystem::RH);
        m_Impl->manager->SetEffectLoader(Effekseer::Effect::CreateEffectLoader(m_Impl->fileInterface));
        m_Impl->manager->SetCurveLoader(Effekseer::MakeRefPtr<Effekseer::CurveLoader>(m_Impl->fileInterface));
        m_Impl->cpuInitialized = true;
        return true;
    }

    bool EffekseerSystem::InitGpu(nri::Format colorFormat, nri::Format depthFormat, int32_t maxSprites)
    {
#ifndef IGNITE_WITH_VULKAN
        return InitCpuOnly(maxSprites);
#else
        DeviceManager_VK *dm = DeviceManager_VK::GetInstance();
        if (!dm || !dm->m_VulkanDevice || !dm->m_VulkanPhysicalDevice || !dm->m_GraphicsQueue)
            return InitCpuOnly(maxSprites);

        const VkFormat vkColor = NriToVkFormat(colorFormat);
        const VkFormat vkDepth = NriToVkFormat(depthFormat);
        if (vkColor == VK_FORMAT_UNDEFINED)
            return false;

        if (!m_Impl)
            m_Impl = new Impl();

        if (m_Impl->gpuInitialized && m_Impl->colorFormat == vkColor && m_Impl->depthFormat == vkDepth)
            return true;

        if (m_Impl->gpuInitialized)
            Shutdown();

        if (!m_Impl)
            m_Impl = new Impl();

        std::lock_guard<std::mutex> lock(m_Impl->mutex);
        m_Impl->maxSprites = std::max(256, maxSprites);
        m_Impl->colorFormat = vkColor;
        m_Impl->depthFormat = vkDepth;

        // Dedicated short-lived transfer command pool for Effekseer resource uploads
        vk::CommandPoolCreateInfo poolInfo;
        poolInfo.flags = vk::CommandPoolCreateFlagBits::eResetCommandBuffer;
        poolInfo.queueFamilyIndex = static_cast<uint32_t>(dm->m_GraphicsQueueFamily);
        m_Impl->transferCommandPool = static_cast<VkCommandPool>(dm->m_VulkanDevice.createCommandPool(poolInfo));

        m_Impl->graphicsDevice = EffekseerRendererVulkan::CreateGraphicsDevice(
            static_cast<VkPhysicalDevice>(dm->m_VulkanPhysicalDevice),
            static_cast<VkDevice>(dm->m_VulkanDevice),
            static_cast<VkQueue>(dm->m_GraphicsQueue),
            m_Impl->transferCommandPool,
            std::max<int32_t>(2, static_cast<int32_t>(dm->GetBackBufferCount())));

        if (!m_Impl->graphicsDevice)
        {
            LOG_ERROR("[EffekseerSystem] Failed to create Effekseer Vulkan graphics device");
            return false;
        }

        EffekseerRendererVulkan::RenderPassInformation rpInfo;
        rpInfo.DoesPresentToScreen = false;
        rpInfo.RenderTextureCount = 1;
        rpInfo.RenderTextureFormats[0] = vkColor;
        rpInfo.DepthFormat = vkDepth;

        m_Impl->renderer = EffekseerRendererVulkan::Create(m_Impl->graphicsDevice, rpInfo, m_Impl->maxSprites);
        if (!m_Impl->renderer)
        {
            LOG_ERROR("[EffekseerSystem] Failed to create Effekseer Vulkan renderer");
            return false;
        }

        m_Impl->memoryPool = EffekseerRenderer::CreateSingleFrameMemoryPool(m_Impl->renderer->GetGraphicsDevice());
        m_Impl->commandList = EffekseerRenderer::CreateCommandList(m_Impl->renderer->GetGraphicsDevice(), m_Impl->memoryPool);

        m_Impl->fileInterface = Effekseer::MakeRefPtr<IgniteEffekseerFileInterface>();
        m_Impl->manager = Effekseer::Manager::Create(m_Impl->maxSprites);
        m_Impl->manager->SetCoordinateSystem(Effekseer::CoordinateSystem::RH);

        m_Impl->manager->SetSpriteRenderer(m_Impl->renderer->CreateSpriteRenderer());
        m_Impl->manager->SetRibbonRenderer(m_Impl->renderer->CreateRibbonRenderer());
        m_Impl->manager->SetRingRenderer(m_Impl->renderer->CreateRingRenderer());
        m_Impl->manager->SetTrackRenderer(m_Impl->renderer->CreateTrackRenderer());
        m_Impl->manager->SetModelRenderer(m_Impl->renderer->CreateModelRenderer());

        m_Impl->manager->SetTextureLoader(m_Impl->renderer->CreateTextureLoader(m_Impl->fileInterface));
        m_Impl->manager->SetModelLoader(m_Impl->renderer->CreateModelLoader(m_Impl->fileInterface));
        m_Impl->manager->SetMaterialLoader(m_Impl->renderer->CreateMaterialLoader(m_Impl->fileInterface));
        m_Impl->manager->SetCurveLoader(Effekseer::MakeRefPtr<Effekseer::CurveLoader>(m_Impl->fileInterface));
        m_Impl->manager->SetEffectLoader(Effekseer::Effect::CreateEffectLoader(m_Impl->fileInterface));

        // Create compatible VkRenderPass that preserves existing color + read-only depth
        std::vector<vk::AttachmentDescription> attachments;
        vk::AttachmentDescription colorAtt;
        colorAtt.format = static_cast<vk::Format>(vkColor);
        colorAtt.samples = vk::SampleCountFlagBits::e1;
        colorAtt.loadOp = vk::AttachmentLoadOp::eLoad;
        colorAtt.storeOp = vk::AttachmentStoreOp::eStore;
        colorAtt.stencilLoadOp = vk::AttachmentLoadOp::eDontCare;
        colorAtt.stencilStoreOp = vk::AttachmentStoreOp::eDontCare;
        colorAtt.initialLayout = vk::ImageLayout::eColorAttachmentOptimal;
        colorAtt.finalLayout = vk::ImageLayout::eColorAttachmentOptimal;
        attachments.push_back(colorAtt);

        vk::AttachmentReference colorRef(0, vk::ImageLayout::eColorAttachmentOptimal);
        vk::AttachmentReference depthRef(1, vk::ImageLayout::eDepthStencilReadOnlyOptimal);
        bool hasDepth = (vkDepth != VK_FORMAT_UNDEFINED);
        if (hasDepth)
        {
            vk::AttachmentDescription depthAtt;
            depthAtt.format = static_cast<vk::Format>(vkDepth);
            depthAtt.samples = vk::SampleCountFlagBits::e1;
            depthAtt.loadOp = vk::AttachmentLoadOp::eLoad;
            depthAtt.storeOp = vk::AttachmentStoreOp::eNone;
            depthAtt.stencilLoadOp = vk::AttachmentLoadOp::eDontCare;
            depthAtt.stencilStoreOp = vk::AttachmentStoreOp::eDontCare;
            depthAtt.initialLayout = vk::ImageLayout::eDepthStencilReadOnlyOptimal;
            depthAtt.finalLayout = vk::ImageLayout::eDepthStencilReadOnlyOptimal;
            attachments.push_back(depthAtt);
        }

        vk::SubpassDescription subpass;
        subpass.pipelineBindPoint = vk::PipelineBindPoint::eGraphics;
        subpass.colorAttachmentCount = 1;
        subpass.pColorAttachments = &colorRef;
        subpass.pDepthStencilAttachment = hasDepth ? &depthRef : nullptr;

        vk::RenderPassCreateInfo rpCreateInfo;
        rpCreateInfo.attachmentCount = static_cast<uint32_t>(attachments.size());
        rpCreateInfo.pAttachments = attachments.data();
        rpCreateInfo.subpassCount = 1;
        rpCreateInfo.pSubpasses = &subpass;

        m_Impl->renderPass = static_cast<VkRenderPass>(dm->m_VulkanDevice.createRenderPass(rpCreateInfo));
        m_Impl->cpuInitialized = true;
        m_Impl->gpuInitialized = true;
        LOG_INFO("[EffekseerSystem] Initialized Vulkan renderer (maxSprites={})", m_Impl->maxSprites);
        return true;
#endif
    }

    void EffekseerSystem::Shutdown()
    {
        if (!m_Impl)
            return;

        {
            std::lock_guard<std::mutex> lock(m_Impl->mutex);
            if (m_Impl->manager)
                m_Impl->manager->StopAllEffects();
            m_Impl->effectCache.clear();
            m_Impl->manager.Reset();
            m_Impl->fileInterface.Reset();

#ifdef IGNITE_WITH_VULKAN
            DeviceManager_VK *dm = DeviceManager_VK::GetInstance();
            if (dm && dm->m_VulkanDevice)
            {
                if (m_Impl->gpuInitialized)
                    dm->m_VulkanDevice.waitIdle();

                for (auto &[key, fb] : m_Impl->framebuffers)
                {
                    if (fb != VK_NULL_HANDLE)
                        dm->m_VulkanDevice.destroyFramebuffer(vk::Framebuffer(fb));
                }
                m_Impl->framebuffers.clear();

                if (m_Impl->renderPass != VK_NULL_HANDLE)
                {
                    dm->m_VulkanDevice.destroyRenderPass(vk::RenderPass(m_Impl->renderPass));
                    m_Impl->renderPass = VK_NULL_HANDLE;
                }
            }
            m_Impl->commandList.Reset();
            m_Impl->memoryPool.Reset();
            m_Impl->renderer.Reset();
            m_Impl->graphicsDevice.Reset();

            if (dm && dm->m_VulkanDevice && m_Impl->transferCommandPool != VK_NULL_HANDLE)
            {
                dm->m_VulkanDevice.destroyCommandPool(vk::CommandPool(m_Impl->transferCommandPool));
                m_Impl->transferCommandPool = VK_NULL_HANDLE;
            }
            m_Impl->gpuInitialized = false;
#endif
            m_Impl->cpuInitialized = false;
        }

        delete m_Impl;
        m_Impl = nullptr;
    }

    bool EffekseerSystem::IsInitialized() const
    {
        return m_Impl && m_Impl->cpuInitialized;
    }

    bool EffekseerSystem::IsGpuReady() const
    {
        return m_Impl && m_Impl->gpuInitialized;
    }

    bool EffekseerSystem::PreloadEffect(const std::filesystem::path &path, float magnification)
    {
        if (!IsInitialized() && !InitCpuOnly())
            return false;

        std::error_code ec;
        if (!std::filesystem::exists(path, ec))
            return false;

        const std::string key = std::filesystem::weakly_canonical(path, ec).generic_string();
        std::lock_guard<std::mutex> lock(m_Impl->mutex);
        if (m_Impl->effectCache.contains(key))
            return true;

        std::ifstream ifs(path, std::ios::binary | std::ios::ate);
        if (!ifs.is_open())
            return false;
        const std::streamsize sz = ifs.tellg();
        if (sz <= 0)
            return false;
        ifs.seekg(0, std::ios::beg);
        std::vector<uint8_t> bytes(static_cast<size_t>(sz));
        if (!ifs.read(reinterpret_cast<char *>(bytes.data()), sz))
            return false;

        const std::u16string materialDir = Utf8ToU16(path.parent_path().generic_string());
        Effekseer::EffectRef effect = Effekseer::Effect::Create(
            m_Impl->manager,
            bytes.data(),
            static_cast<int32_t>(bytes.size()),
            magnification,
            materialDir.c_str());

        if (!effect)
            return false;

        m_Impl->effectCache[key] = effect;
        return true;
    }

    void EffekseerSystem::UnloadAllEffects()
    {
        if (!m_Impl) return;
        std::lock_guard<std::mutex> lock(m_Impl->mutex);
        if (m_Impl->manager)
            m_Impl->manager->StopAllEffects();
        m_Impl->effectCache.clear();
    }

    int32_t EffekseerSystem::Play(
        const std::filesystem::path &path,
        const glm::vec3 &pos,
        const glm::vec3 &rotEulerRad,
        float scale,
        float speed)
    {
        if (!PreloadEffect(path, 1.0f))
            return -1;

        std::error_code ec;
        const std::string key = std::filesystem::weakly_canonical(path, ec).generic_string();
        std::lock_guard<std::mutex> lock(m_Impl->mutex);
        auto it = m_Impl->effectCache.find(key);
        if (it == m_Impl->effectCache.end() || !it->second)
            return -1;

        const Effekseer::Handle handle = m_Impl->manager->Play(it->second, pos.x, pos.y, pos.z);
        if (handle < 0)
            return -1;

        if (glm::length(rotEulerRad) > 1e-5f)
            m_Impl->manager->SetRotation(handle, rotEulerRad.x, rotEulerRad.y, rotEulerRad.z);
        if (std::abs(scale - 1.0f) > 1e-4f)
            m_Impl->manager->SetScale(handle, scale, scale, scale);
        if (std::abs(speed - 1.0f) > 1e-4f)
            m_Impl->manager->SetSpeed(handle, speed);

        return static_cast<int32_t>(handle);
    }

    void EffekseerSystem::Stop(int32_t handle)
    {
        if (!m_Impl || !m_Impl->manager || handle < 0) return;
        std::lock_guard<std::mutex> lock(m_Impl->mutex);
        m_Impl->manager->StopEffect(handle);
    }

    void EffekseerSystem::StopRoot(int32_t handle)
    {
        if (!m_Impl || !m_Impl->manager || handle < 0) return;
        std::lock_guard<std::mutex> lock(m_Impl->mutex);
        m_Impl->manager->StopRoot(handle);
    }

    void EffekseerSystem::StopAll()
    {
        if (!m_Impl || !m_Impl->manager) return;
        std::lock_guard<std::mutex> lock(m_Impl->mutex);
        m_Impl->manager->StopAllEffects();
    }

    void EffekseerSystem::SetPaused(int32_t handle, bool paused)
    {
        if (!m_Impl || !m_Impl->manager || handle < 0) return;
        std::lock_guard<std::mutex> lock(m_Impl->mutex);
        m_Impl->manager->SetPaused(handle, paused);
    }

    bool EffekseerSystem::Exists(int32_t handle) const
    {
        if (!m_Impl || !m_Impl->manager || handle < 0) return false;
        std::lock_guard<std::mutex> lock(m_Impl->mutex);
        return m_Impl->manager->Exists(handle);
    }

    void EffekseerSystem::SetTransform(int32_t handle, const glm::mat4 &worldMatrix)
    {
        if (!m_Impl || !m_Impl->manager || handle < 0) return;
        std::lock_guard<std::mutex> lock(m_Impl->mutex);
        m_Impl->manager->SetMatrix(handle, ToEfkMat43(worldMatrix));
    }

    void EffekseerSystem::SetPosition(int32_t handle, const glm::vec3 &pos)
    {
        if (!m_Impl || !m_Impl->manager || handle < 0) return;
        std::lock_guard<std::mutex> lock(m_Impl->mutex);
        m_Impl->manager->SetLocation(handle, pos.x, pos.y, pos.z);
    }

    void EffekseerSystem::SetSpeed(int32_t handle, float speed)
    {
        if (!m_Impl || !m_Impl->manager || handle < 0) return;
        std::lock_guard<std::mutex> lock(m_Impl->mutex);
        m_Impl->manager->SetSpeed(handle, std::max(0.0f, speed));
    }

    void EffekseerSystem::SetAllColor(int32_t handle, const glm::vec4 &rgba)
    {
        if (!m_Impl || !m_Impl->manager || handle < 0) return;
        std::lock_guard<std::mutex> lock(m_Impl->mutex);
        Effekseer::Color c(
            static_cast<uint8_t>(std::clamp(rgba.r, 0.0f, 1.0f) * 255.0f),
            static_cast<uint8_t>(std::clamp(rgba.g, 0.0f, 1.0f) * 255.0f),
            static_cast<uint8_t>(std::clamp(rgba.b, 0.0f, 1.0f) * 255.0f),
            static_cast<uint8_t>(std::clamp(rgba.a, 0.0f, 1.0f) * 255.0f));
        m_Impl->manager->SetAllColor(handle, c);
    }

    void EffekseerSystem::SetDynamicInput(int32_t handle, int32_t index, float value)
    {
        if (!m_Impl || !m_Impl->manager || handle < 0 || index < 0 || index >= 4) return;
        std::lock_guard<std::mutex> lock(m_Impl->mutex);
        m_Impl->manager->SetDynamicInput(handle, index, value);
    }

    void EffekseerSystem::Update(float deltaTime)
    {
        if (!m_Impl || !m_Impl->manager || deltaTime <= 0.0f) return;
        std::lock_guard<std::mutex> lock(m_Impl->mutex);
        // Effekseer updates in 60 Hz frame units
        m_Impl->manager->Update(deltaTime * 60.0f);
    }

    int32_t EffekseerSystem::GetActiveInstanceCount() const
    {
        if (!m_Impl || !m_Impl->manager) return 0;
        std::lock_guard<std::mutex> lock(m_Impl->mutex);
        return m_Impl->manager->GetTotalInstanceCount();
    }

    void EffekseerSystem::RenderVulkan(nri::CommandBuffer *cmd, RenderTarget *sceneFB, ICamera *camera, uint32_t width, uint32_t height)
    {
#ifdef IGNITE_WITH_VULKAN
        if (!cmd || !sceneFB || !camera || width == 0 || height == 0)
            return;

        Ref<Texture> colorTex = sceneFB->GetColorAttachment(0);
        if (!colorTex || sceneFB->GetSampleCount() > 1)
            return;

        Ref<Texture> depthTex = sceneFB->GetDepthAttachment();
        const nri::Format colorFmt = colorTex->GetFormat();
        const nri::Format depthFmt = depthTex ? depthTex->GetFormat() : nri::Format::UNKNOWN;

        if (!IsGpuReady() && !InitGpu(colorFmt, depthFmt))
            return;

        DeviceManager_VK *dm = DeviceManager_VK::GetInstance();
        if (!dm || !dm->m_VulkanDevice)
            return;

        const auto &nri = dm->GetCoreInterface();
        VkCommandBuffer vkCmd = static_cast<VkCommandBuffer>(nri.GetCommandBufferNativeObject(cmd));
        if (!vkCmd)
            return;

        nri::Descriptor *colorViewDesc = sceneFB->GetColorAttachmentView(0);
        nri::Descriptor *depthViewDesc = sceneFB->GetDepthAttachmentView();
        if (!colorViewDesc)
            return;

        const uint64_t colorViewRaw = nri.GetDescriptorNativeObject(colorViewDesc);
        const uint64_t depthViewRaw = depthViewDesc ? nri.GetDescriptorNativeObject(depthViewDesc) : 0ULL;
        if (!colorViewRaw)
            return;

        std::lock_guard<std::mutex> lock(m_Impl->mutex);
        if (!m_Impl->gpuInitialized || m_Impl->manager->GetTotalInstanceCount() <= 0)
            return;

        FramebufferCacheKey fbKey{ colorViewRaw, depthViewRaw, width, height };
        VkFramebuffer vkFB = VK_NULL_HANDLE;
        auto fbIt = m_Impl->framebuffers.find(fbKey);
        if (fbIt != m_Impl->framebuffers.end())
        {
            vkFB = fbIt->second;
        }
        else
        {
            std::vector<vk::ImageView> views;
            views.push_back(vk::ImageView(reinterpret_cast<VkImageView>(colorViewRaw)));
            if (depthViewRaw != 0 && m_Impl->depthFormat != VK_FORMAT_UNDEFINED)
                views.push_back(vk::ImageView(reinterpret_cast<VkImageView>(depthViewRaw)));

            vk::FramebufferCreateInfo fbInfo;
            fbInfo.renderPass = vk::RenderPass(m_Impl->renderPass);
            fbInfo.attachmentCount = static_cast<uint32_t>(views.size());
            fbInfo.pAttachments = views.data();
            fbInfo.width = width;
            fbInfo.height = height;
            fbInfo.layers = 1;

            vkFB = static_cast<VkFramebuffer>(dm->m_VulkanDevice.createFramebuffer(fbInfo));
            m_Impl->framebuffers[fbKey] = vkFB;
        }

        // Update camera matrices (Effekseer uses RH + row-vector convention)
        const glm::mat4 view = camera->GetView();
        glm::mat4 proj = camera->GetProjection();
        m_Impl->renderer->SetCameraMatrix(ToEfkMat44(view));
        m_Impl->renderer->SetProjectionMatrix(ToEfkMat44(proj));
        m_Impl->renderer->SetTime(m_Impl->renderer->GetTime() + 1.0f / 60.0f);

        m_Impl->memoryPool->NewFrame();

        vk::CommandBuffer cmdHpp(vkCmd);
        vk::RenderPassBeginInfo rpBegin;
        rpBegin.renderPass = vk::RenderPass(m_Impl->renderPass);
        rpBegin.framebuffer = vk::Framebuffer(vkFB);
        rpBegin.renderArea.offset = vk::Offset2D(0, 0);
        rpBegin.renderArea.extent = vk::Extent2D(width, height);

        cmdHpp.beginRenderPass(rpBegin, vk::SubpassContents::eInline);

        vk::Viewport vp(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height), 0.0f, 1.0f);
        vk::Rect2D scissor(vk::Offset2D(0, 0), vk::Extent2D(width, height));
        cmdHpp.setViewport(0, 1, &vp);
        cmdHpp.setScissor(0, 1, &scissor);

        EffekseerRendererVulkan::BeginCommandList(m_Impl->commandList, vkCmd);
        m_Impl->renderer->SetCommandList(m_Impl->commandList);
        m_Impl->renderer->BeginRendering();
        m_Impl->manager->Draw();
        m_Impl->renderer->EndRendering();
        m_Impl->renderer->SetCommandList(nullptr);
        EffekseerRendererVulkan::EndCommandList(m_Impl->commandList);

        cmdHpp.endRenderPass();
#endif
    }
}
