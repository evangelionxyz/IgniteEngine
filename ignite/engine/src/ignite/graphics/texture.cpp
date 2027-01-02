// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"

#include "texture.hpp"
#include "texture_streamer.hpp"
#include "bindless_system.hpp"
#include "ignite/core/asset_header.hpp"
#include "ignite/core/application.hpp"
#include "ignite/core/device/device_manager.hpp"
#include "ignite/core/profiler/profiler.hpp"
#include "ignite/core/worker_manager.hpp"
#include "ignite/graphics/gpu_upload_sync.hpp"
#include "ignite/imgui/imgui_nri.hpp"
#include "ignite/project/project.hpp"
#include "ignite/serializer/serializer.hpp"

#include <Extensions/NRIHelper.h>
#include <stb_image.h>

namespace ignite
{
    namespace texture_utils
    {
        static std::filesystem::path BuildMetaPath(Project *project, const AssetMetaData &metadata, const char *extension)
        {
            if (!project)
            {
                return {};
            }

            std::filesystem::path assetPath = project->GetProjectFilepath(metadata.filepath);
            assetPath += extension;
            return assetPath;
        }

        static bool IsDepthFormat(nri::Format format)
        {
            switch (format)
            {
            case nri::Format::D16_UNORM:
            case nri::Format::D32_SFLOAT:
            case nri::Format::D24_UNORM_S8_UINT:
            case nri::Format::D32_SFLOAT_S8_UINT:
                return true;
            default:
                return false;
            }
        }

        static size_t GetBytesPerPixel(nri::Format format)
        {
            const auto *props = nri::nriGetFormatProps(format);
            if (props && props->stride > 0)
            {
                return props->stride;
            }

            switch (format)
            {
            case nri::Format::RGBA32_SFLOAT:
            case nri::Format::RGBA32_UINT:
            case nri::Format::RGBA32_SINT:
                return 16;
            case nri::Format::RGB32_SFLOAT:
                return 12;
            case nri::Format::RGBA16_SFLOAT:
            case nri::Format::RGBA16_UNORM:
            case nri::Format::RGBA16_UINT:
            case nri::Format::RG32_SFLOAT:
            case nri::Format::RG32_UINT:
                return 8;
            case nri::Format::RGBA8_UNORM:
            case nri::Format::RGBA8_SRGB:
            case nri::Format::BGRA8_UNORM:
            case nri::Format::BGRA8_SRGB:
            case nri::Format::R32_UINT:
            case nri::Format::R32_SFLOAT:
            case nri::Format::R32_SINT:
            case nri::Format::D32_SFLOAT:
            case nri::Format::RG16_SFLOAT:
            case nri::Format::RG16_UNORM:
            case nri::Format::R11_G11_B10_UFLOAT:
                return 4;
            case nri::Format::RG8_UNORM:
            case nri::Format::RG8_SNORM:
            case nri::Format::R16_UNORM:
            case nri::Format::R16_SFLOAT:
            case nri::Format::D16_UNORM:
                return 2;
            case nri::Format::R8_UNORM:
            case nri::Format::R8_SNORM:
            case nri::Format::R8_UINT:
                return 1;
            default:
                return 4;
            }
        }
    }

    namespace
    {
        struct RetiredStagingBuffer
        {
            uint64_t retiredFrame = 0;
            nri::Buffer *buffer = nullptr;
        };

        struct RetiredDescriptor
        {
            uint64_t retiredFrame = 0;
            nri::Descriptor *descriptor = nullptr;
        };

        struct RetiredTexture
        {
            uint64_t retiredFrame = 0;
            nri::Texture *texture = nullptr;
        };

        std::vector<RetiredStagingBuffer> s_RetiredStagingBuffers;
        std::vector<RetiredDescriptor> s_RetiredDescriptors;
        std::vector<RetiredTexture> s_RetiredTextures;
        std::mutex s_RetiredStagingMutex;
        std::atomic<uint64_t> s_StagingCurrentFrame{ 0 };

        void RetireDescriptor(nri::Descriptor *descriptor)
        {
            if (!descriptor)
                return;

            std::lock_guard<std::mutex> lock(s_RetiredStagingMutex);
            s_RetiredDescriptors.push_back({ s_StagingCurrentFrame.load(std::memory_order_relaxed), descriptor });
        }
    }

    TextureCreateInfo Texture::GetDefaultCreateInfo(const AssetMetaData &metadata)
    {
        TextureCreateInfo createInfo;
        const std::string extension = texture_utils::ToLowerCopy(metadata.filepath.extension().string());
        const bool isHDR = extension == ".hdr" || extension == ".exr";
        const bool isDDS = extension == ".dds";

        createInfo.format = isDDS ? nri::Format::UNKNOWN : (isHDR ? nri::Format::RGBA32_SFLOAT : nri::Format::RGBA8_UNORM);
        createInfo.mipLevels = isDDS ? 0 : (isHDR ? 1 : 4);
        createInfo.flip = isHDR;
        createInfo.initialAccess = nri::AccessBits::SHADER_RESOURCE;
        createInfo.initialLayout = nri::Layout::SHADER_RESOURCE;
        createInfo.initialStages = nri::StageBits::ALL;
        createInfo.keepInitialState = true;
        createInfo.deferGpuCreate = true;

        return createInfo;
    }

    std::filesystem::path Texture::GetMetaPath(Project *project, const AssetMetaData &metadata)
    {
        return texture_utils::BuildMetaPath(project, metadata, ".meta");
    }

    std::filesystem::path Texture::GetLegacyMetaPath(Project *project, const AssetMetaData &metadata)
    {
        return texture_utils::BuildMetaPath(project, metadata, ".ixtex");
    }

    bool Texture::LoadCreateInfoFile(const std::filesystem::path &filepath, TextureCreateInfo &outCreateInfo)
    {
        if (filepath.empty() || !std::filesystem::exists(filepath))
        {
            return false;
        }

        JsonNode root = Serializer::Deserialize(filepath);
        JsonNode node = root["DATA"];
        if (!node)
        {
            node = root["TextureImportSettings"];
        }
        if (!node)
        {
            return false;
        }

        if (node["Width"]) outCreateInfo.width = node["Width"].as<uint32_t>();
        if (node["Height"]) outCreateInfo.height = node["Height"].as<uint32_t>();
        if (node["Depth"]) outCreateInfo.depth = node["Depth"].as<uint32_t>();
        if (node["MipLevels"]) outCreateInfo.mipLevels = node["MipLevels"].as<uint32_t>();
        if (node["ArraySize"]) outCreateInfo.arraySize = node["ArraySize"].as<uint32_t>();
        if (node["SampleCount"]) outCreateInfo.sampleCount = node["SampleCount"].as<uint32_t>();
        if (node["SampleQuality"]) outCreateInfo.sampleQuality = node["SampleQuality"].as<uint32_t>();

        if (node["Flip"]) outCreateInfo.flip = node["Flip"].as<bool>();
        if (node["IsRenderTarget"]) outCreateInfo.isRenderTarget = node["IsRenderTarget"].as<bool>();
        if (node["IsTypeless"]) outCreateInfo.isTypeless = node["IsTypeless"].as<bool>();
        if (node["IsUAV"]) outCreateInfo.isUAV = node["IsUAV"].as<bool>();
        if (node["IsShadingRateSurface"]) outCreateInfo.isShadingRateSurface = node["IsShadingRateSurface"].as<bool>();
        if (node["KeepCpuData"]) outCreateInfo.keepCpuData = node["KeepCpuData"].as<bool>();
        if (node["DeferGpuCreate"]) outCreateInfo.deferGpuCreate = node["DeferGpuCreate"].as<bool>();
        if (node["KeepInitialState"]) outCreateInfo.keepInitialState = node["KeepInitialState"].as<bool>();
        if (node["SamplerLinearFiltering"]) outCreateInfo.samplerLinearFiltering = node["SamplerLinearFiltering"].as<bool>();

        if (node["Format"]) outCreateInfo.format = static_cast<nri::Format>(node["Format"].as<uint32_t>());
        if (node["InitialState"]) outCreateInfo.initialLayout = static_cast<nri::Layout>(node["InitialState"].as<uint32_t>());
        if (node["Dimension"]) outCreateInfo.dimension = static_cast<nri::TextureType>(node["Dimension"].as<uint32_t>());
        if (node["SamplerAddressU"]) outCreateInfo.samplerAddressU = static_cast<nri::AddressMode>(node["SamplerAddressU"].as<uint32_t>());
        if (node["SamplerAddressV"]) outCreateInfo.samplerAddressV = static_cast<nri::AddressMode>(node["SamplerAddressV"].as<uint32_t>());
        if (node["SamplerAddressW"]) outCreateInfo.samplerAddressW = static_cast<nri::AddressMode>(node["SamplerAddressW"].as<uint32_t>());

        return true;
    }

    bool Texture::SerializeMetaFile(const std::filesystem::path &filepath, AssetHandle handle, const TextureCreateInfo &createInfo)
    {
        if (filepath.empty())
        {
            return false;
        }

        Serializer sr(filepath);
        sr.BeginMap();
        sr.AddKeyValue("Version", Application::GetVersion());
        sr.AddKeyValue("ASSET_HANDLE", static_cast<uint64_t>(handle));
        sr.AddKeyValue("ASSET_TYPE", AssetTypeToString(AssetType::Texture));

        sr.BeginMap("DATA");
        sr.AddKeyValue("Width", createInfo.width);
        sr.AddKeyValue("Height", createInfo.height);
        sr.AddKeyValue("Depth", createInfo.depth);
        sr.AddKeyValue("MipLevels", createInfo.mipLevels);
        sr.AddKeyValue("ArraySize", createInfo.arraySize);
        sr.AddKeyValue("SampleCount", createInfo.sampleCount);
        sr.AddKeyValue("SampleQuality", createInfo.sampleQuality);

        sr.AddKeyValue("Flip", createInfo.flip);
        sr.AddKeyValue("IsRenderTarget", createInfo.isRenderTarget);
        sr.AddKeyValue("IsTypeless", createInfo.isTypeless);
        sr.AddKeyValue("IsUAV", createInfo.isUAV);
        sr.AddKeyValue("IsShadingRateSurface", createInfo.isShadingRateSurface);
        sr.AddKeyValue("KeepCpuData", createInfo.keepCpuData);
        sr.AddKeyValue("DeferGpuCreate", createInfo.deferGpuCreate);
        sr.AddKeyValue("KeepInitialState", createInfo.keepInitialState);
        sr.AddKeyValue("SamplerLinearFiltering", createInfo.samplerLinearFiltering);

        sr.AddKeyValue("Format", static_cast<uint32_t>(createInfo.format));
        sr.AddKeyValue("InitialState", static_cast<uint32_t>(createInfo.initialLayout));
        sr.AddKeyValue("Dimension", static_cast<uint32_t>(createInfo.dimension));
        sr.AddKeyValue("SamplerAddressU", static_cast<uint32_t>(createInfo.samplerAddressU));
        sr.AddKeyValue("SamplerAddressV", static_cast<uint32_t>(createInfo.samplerAddressV));
        sr.AddKeyValue("SamplerAddressW", static_cast<uint32_t>(createInfo.samplerAddressW));
        sr.EndMap();

        sr.EndMap();
        sr.Serialize();
        return true;
    }

    size_t Texture::GetApproxSizeBytes() const
    {
        const uint32_t blockSizeBytes = texture_utils::GetBlockSizeBytes(m_CreateInfo.format);
        const size_t bytesPerPixel = (blockSizeBytes == 0) ? texture_utils::GetBytesPerPixel(m_CreateInfo.format) : 0;

        const size_t width = static_cast<size_t>(std::max(m_CreateInfo.width, 1u));
        const size_t height = static_cast<size_t>(std::max(m_CreateInfo.height, 1u));
        const size_t depth = static_cast<size_t>(std::max(m_CreateInfo.depth, 1u));
        const size_t arraySize = static_cast<size_t>(std::max(m_CreateInfo.arraySize, 1u));
        const size_t sampleCount = static_cast<size_t>(std::max(m_CreateInfo.sampleCount, 1u));
        const size_t mipLevels = static_cast<size_t>(std::max(m_CreateInfo.mipLevels, 1u));
        const size_t startMip = std::min<size_t>(m_HandleBaseMip, mipLevels - 1u);

        size_t total = 0;
        size_t mipWidth = std::max<size_t>(1, width >> startMip);
        size_t mipHeight = std::max<size_t>(1, height >> startMip);
        size_t mipDepth = std::max<size_t>(1, depth >> startMip);
        for (size_t mip = startMip; mip < mipLevels; ++mip)
        {
            if (blockSizeBytes > 0)
            {
                const size_t bx = std::max<size_t>(1, (mipWidth + 3u) / 4u);
                const size_t by = std::max<size_t>(1, (mipHeight + 3u) / 4u);
                total += bx * by * mipDepth * blockSizeBytes;
            }
            else
            {
                total += mipWidth * mipHeight * mipDepth * bytesPerPixel;
            }
            mipWidth = std::max<size_t>(1, mipWidth / 2);
            mipHeight = std::max<size_t>(1, mipHeight / 2);
            mipDepth = std::max<size_t>(1, mipDepth / 2);
        }

        return total * arraySize * sampleCount;
    }

    Texture::Texture(TextureCreateInfo createInfo, const std::string &debugName)
        : m_CreateInfo(createInfo), m_DebugName(debugName),
          m_CurrentAccess(createInfo.initialAccess),
          m_CurrentLayout(createInfo.initialLayout),
          m_CurrentStages(createInfo.initialStages)
    {
        m_Ready = true;
        if (!m_CreateInfo.deferGpuCreate)
        {
            CreateTextureHandle();
        }
    }

    Texture::Texture(const std::vector<uint8_t> &data, TextureCreateInfo createInfo, nri::CommandBuffer *cmd, const std::string &debugName)
        : m_Buffer(data), m_CreateInfo(createInfo), m_DebugName(debugName),
          m_CurrentAccess(createInfo.initialAccess),
          m_CurrentLayout(createInfo.initialLayout),
          m_CurrentStages(createInfo.initialStages)
    {
        m_Ready = (cmd != nullptr);
        if (!m_CreateInfo.deferGpuCreate)
        {
            CreateTextureHandle();

            const uint32_t bpp = static_cast<uint32_t>(std::max<size_t>(1, texture_utils::GetBytesPerPixel(m_CreateInfo.format)));
            const uint32_t rowPitch = m_CreateInfo.width * bpp;
            uint32_t depthPitch = rowPitch * m_CreateInfo.height;

            SetData(cmd, rowPitch, depthPitch);
            m_Ready = true;
        }
    }

    Texture::Texture(const std::filesystem::path &filepath, TextureCreateInfo createInfo, nri::CommandBuffer *cmd, const std::string &debugName)
        : m_CreateInfo(createInfo), m_Filepath(filepath), m_DebugName(debugName),
          m_CurrentAccess(createInfo.initialAccess),
          m_CurrentLayout(createInfo.initialLayout),
          m_CurrentStages(createInfo.initialStages)
    {
        m_Ready = (cmd != nullptr);
        if (!std::filesystem::exists(filepath))
        {
            LOG_ERROR("[Texture] File does not found! {}", filepath.generic_string());
            return;
        }

        if (IsIgniteBinaryFile(filepath))
        {
            IgniteAssetHeader hdr{};
            IxTexMetadataHeader meta{};
            std::vector<IxTexMipEntry> mipTable;
            std::vector<MipLevelData> tailMips;
            std::string ixErr;
            if (!IxTexIO::ReadHeaderAndTail(filepath, hdr, meta, mipTable, tailMips, &ixErr))
            {
                LOG_ERROR("[Texture] Failed to load .ixtex '{}': {}", filepath.generic_string(), ixErr);
                return;
            }

            if (hdr.assetHandle != 0)
            {
                handle = AssetHandle(hdr.assetHandle);
            }

            m_CreateInfo.width = meta.width;
            m_CreateInfo.height = meta.height;
            m_CreateInfo.depth = meta.depth > 0 ? meta.depth : 1u;
            m_CreateInfo.mipLevels = meta.mipCount;
            m_CreateInfo.arraySize = meta.arraySize;
            m_CreateInfo.format = static_cast<nri::Format>(meta.nriFormat);
            m_CreateInfo.dimension = static_cast<nri::TextureType>(meta.dimension);
            m_CreateInfo.samplerAddressU = static_cast<nri::AddressMode>(meta.addressU);
            m_CreateInfo.samplerAddressV = static_cast<nri::AddressMode>(meta.addressV);
            m_CreateInfo.samplerAddressW = static_cast<nri::AddressMode>(meta.addressW);
            m_CreateInfo.samplerLinearFiltering = (meta.filterLinear != 0);
            m_CreateInfo.isCubeMap = (meta.isCubeMap != 0);
            m_CreateInfo.flip = false; // Flip is baked at cook time

            m_Usage = static_cast<TextureUsage>(meta.usage);
            m_IxTexMipTable = std::move(mipTable);
            m_TailMipOffset = meta.tailMipOffset;
            m_StreamingEnabled = (meta.tailMipOffset > 0);
            m_HasIxTexBacking = (meta.tailMipOffset > 0);
            m_ResidentMipOffset = meta.tailMipOffset;
            m_DesiredMipOffset = meta.tailMipOffset;
            m_HandleBaseMip = meta.tailMipOffset;

            m_PreparedMipChain = std::move(tailMips);
            m_UploadDataPrepared = !m_PreparedMipChain.empty();
            m_EstimatedGPUBytes = CalculateEstimatedGPUBytes(m_ResidentMipOffset);

            if (!m_CreateInfo.deferGpuCreate)
            {
                CreateTextureHandle();
                SetData(cmd, 0, 0);
                m_Ready = true;
            }
            return;
        }

        if (texture_utils::ToLowerCopy(filepath.extension().string()) == ".ixtex")
        {
            LOG_ERROR("[Texture] Invalid .ixtex file (missing 'IGNA' header): '{}'", filepath.generic_string());
            return;
        }

        if (texture_utils::IsDdsFile(filepath))
        {
            if (!DDSLoader::ReadHeader(filepath, m_DDSInfo))
            {
                LOG_ERROR("[Texture] Failed to parse DDS header '{}'", filepath.generic_string());
                return;
            }

            if (DDSLoader::IsSRGBFormat(m_CreateInfo.format))
            {
                m_DDSInfo.format = DDSLoader::ToSRGBFormat(m_DDSInfo.format);
            }

            m_CreateInfo.width = m_DDSInfo.width;
            m_CreateInfo.height = m_DDSInfo.height;
            m_CreateInfo.depth = m_DDSInfo.depth;
            m_CreateInfo.mipLevels = m_DDSInfo.mipLevels;
            m_CreateInfo.arraySize = m_DDSInfo.arraySize;
            m_CreateInfo.isCubeMap = m_DDSInfo.isCubeMap;
            m_CreateInfo.format = m_DDSInfo.format;

            const bool streamable = !m_CreateInfo.isRenderTarget
                && !m_CreateInfo.isCubeMap
                && !m_CreateInfo.keepCpuData
                && m_CreateInfo.dimension == nri::TextureType::TEXTURE_2D
                && m_CreateInfo.arraySize == 1
                && m_CreateInfo.width >= 256
                && m_CreateInfo.height >= 256
                && m_CreateInfo.mipLevels >= 4;

            if (streamable)
            {
                InitializeStreamingMetadata();
                m_HasDDSBacking = true;
                m_ResidentMipOffset = m_TailMipOffset;
                m_DesiredMipOffset = m_TailMipOffset;
                m_HandleBaseMip = m_TailMipOffset;

                const uint32_t tailCount = m_CreateInfo.mipLevels - m_TailMipOffset;
                if (!DDSLoader::ReadMipRange(filepath, m_DDSInfo, m_TailMipOffset, tailCount, m_PreparedMipChain))
                {
                    LOG_ERROR("[Texture] Failed to read DDS tail mips for '{}'", filepath.generic_string());
                    m_HasDDSBacking = false;
                    return;
                }
                if (m_CreateInfo.flip)
                {
                    DDSLoader::FlipMipsVertical(m_PreparedMipChain, m_CreateInfo.format);
                }
                m_UploadDataPrepared = true;
                m_EstimatedGPUBytes = CalculateEstimatedGPUBytes(m_ResidentMipOffset);
            }
            else
            {
                m_HasDDSBacking = false;
                m_HandleBaseMip = 0;
                m_ResidentMipOffset = 0;
                m_DesiredMipOffset = 0;
                if (!DDSLoader::ReadMipRange(filepath, m_DDSInfo, 0, m_CreateInfo.mipLevels, m_PreparedMipChain))
                {
                    LOG_ERROR("[Texture] Failed to read DDS mip chain for '{}'", filepath.generic_string());
                    return;
                }
                if (m_CreateInfo.flip)
                {
                    DDSLoader::FlipMipsVertical(m_PreparedMipChain, m_CreateInfo.format);
                }
                m_UploadDataPrepared = true;
                m_EstimatedGPUBytes = CalculateEstimatedGPUBytes(0);
            }

            if (!m_CreateInfo.deferGpuCreate)
            {
                CreateTextureHandle();
                SetData(cmd, 0, 0);
                m_Ready = true;
            }
            return;
        }

        if (texture_utils::IsExrFile(filepath))
        {
            if (m_CreateInfo.format == nri::Format::UNKNOWN)
            {
                m_CreateInfo.format = nri::Format::RGBA32_SFLOAT;
            }

            int w = 0, h = 0;
            if (!texture_utils::LoadEXRTexture(filepath, w, h, m_CreateInfo.format, m_Buffer))
            {
                LOG_ERROR("[Texture] Failed to load EXR texture {}", filepath.generic_string());
                return;
            }

            m_CreateInfo.width = static_cast<uint32_t>(w);
            m_CreateInfo.height = static_cast<uint32_t>(h);

            if (!m_CreateInfo.deferGpuCreate)
            {
                CreateTextureHandle();

                const uint32_t channelCount = 4;
                const uint32_t rowPitch = m_CreateInfo.width * channelCount;
                const uint32_t depthPitch = rowPitch * m_CreateInfo.height;
                SetData(cmd, rowPitch, depthPitch);
                m_Ready = true;
            }

            return;
        }

        // always use RGBA
        const int channels = 4;

        switch (m_CreateInfo.format)
        {
            case nri::Format::RGBA8_UNORM:
            case nri::Format::RGBA8_SRGB:
            {
                int width = 0, height = 0, channelsOut = 0;
                uint8_t *pixelData = stbi_load(filepath.generic_string().c_str(), &width, &height, &channelsOut, channels);
                if (!pixelData || width <= 0 || height <= 0)
                {
                    LOG_ERROR("[Texture] Failed to load texture '{}' ({})", filepath.generic_string(), stbi_failure_reason() ? stbi_failure_reason() : "unknown error");
                    if (pixelData)
                    {
                        stbi_image_free(pixelData);
                    }
                    return;
                }
                const uint32_t maxDim = (m_CreateInfo.maxTextureDimension > 0)
                    ? m_CreateInfo.maxTextureDimension
                    : TextureStreamer::GetConfig().maxUncompressedDimension;
                if (maxDim > 0 && !m_CreateInfo.keepCpuData && (width > static_cast<int>(maxDim) || height > static_cast<int>(maxDim)))
                {
                    const int maxSrc = std::max(width, height);
                    const float scale = static_cast<float>(maxDim) / static_cast<float>(maxSrc);
                    const int dstW = std::max(1, static_cast<int>(std::round(static_cast<float>(width) * scale)));
                    const int dstH = std::max(1, static_cast<int>(std::round(static_cast<float>(height) * scale)));
                    const uint64_t dstSize = static_cast<uint64_t>(dstW) * static_cast<uint64_t>(dstH) * channels;
                    m_Buffer.resize(dstSize);
                    texture_utils::DownSample(pixelData, m_Buffer.data(), width, height, dstW, dstH, channels);
                    stbi_image_free(pixelData);
                    width = dstW;
                    height = dstH;
                }
                else
                {
                    const uint64_t dataSize = static_cast<uint64_t>(width) * static_cast<uint64_t>(height) * channels;
                    m_Buffer.resize(dataSize);
                    memcpy(m_Buffer.data(), pixelData, dataSize);
                    stbi_image_free(pixelData);
                }

                m_CreateInfo.width = static_cast<uint32_t>(width);
                m_CreateInfo.height = static_cast<uint32_t>(height);
                LOG_ASSERT(m_Buffer.data(), "Failed to load texture data");
                break;
            }
            case nri::Format::RGBA32_SFLOAT:
            {
                int width = 0, height = 0, channelsOut = 0;
                float *pixelData = stbi_loadf(filepath.generic_string().c_str(), &width, &height, &channelsOut, channels);
                if (!pixelData || width <= 0 || height <= 0)
                {
                    LOG_ERROR("[Texture] Failed to load HDR texture '{}' ({})", filepath.generic_string(), stbi_failure_reason() ? stbi_failure_reason() : "unknown error");
                    if (pixelData)
                    {
                        stbi_image_free(pixelData);
                    }
                    return;
                }
                const uint64_t dataSize = static_cast<uint64_t>(width) * static_cast<uint64_t>(height) * channels * sizeof(float);
                m_Buffer.resize(dataSize);
                memcpy(m_Buffer.data(), pixelData, dataSize);
                stbi_image_free(pixelData);

                m_CreateInfo.width = static_cast<uint32_t>(width);
                m_CreateInfo.height = static_cast<uint32_t>(height);
                LOG_ASSERT(m_Buffer.data(), "Failed to load texture data");
                break;
            }
            default:
            {
                LOG_ASSERT(false, "[Texture] Please specify format explicitly!");
                return;
            }
        }

        if (!m_CreateInfo.deferGpuCreate)
        {
            CreateTextureHandle();

            const uint32_t rowPitch = m_CreateInfo.width * channels;
            const uint32_t depthPitch = rowPitch * m_CreateInfo.height;
            SetData(cmd, rowPitch, depthPitch);
            m_Ready = true;
        }
    }

    Texture::~Texture()
    {
        IGN_PROFILE_FUNCTION();

        if (m_BindlessIndex != 0xFFFFFFFF)
        {
            BindlessSystem::UnregisterTexture(m_BindlessIndex);
            m_BindlessIndex = 0xFFFFFFFF;
        }

        if (m_Handle && m_TracyAllocationTracked)
        {
            IGN_PROFILE_FREE_N(m_Handle, "GPU Texture");
            m_TracyAllocationTracked = false;
        }

        auto *deviceManager = DeviceManager::GetInstance();
        if (deviceManager && (m_Handle || m_ShaderResourceView || m_Sampler))
        {
            GPUUploadSync::DeviceWaitIdle(deviceManager->GetDevice());
            const auto &nri = deviceManager->GetCoreInterface();
            for (nri::Descriptor *mipSrv : m_MipSRVs)
            {
                if (mipSrv)
                {
                    ImGui_NRI::InvalidateTextureCache(mipSrv);
                    nri.DestroyDescriptor(mipSrv);
                }
            }
            for (nri::Descriptor *uav : m_StorageViews)
            {
                if (uav) nri.DestroyDescriptor(uav);
            }
            if (m_ShaderResourceView)
            {
                ImGui_NRI::InvalidateTextureCache(m_ShaderResourceView);
                nri.DestroyDescriptor(m_ShaderResourceView);
            }
            if (m_ArrayShaderResourceView)
            {
                ImGui_NRI::InvalidateTextureCache(m_ArrayShaderResourceView);
                nri.DestroyDescriptor(m_ArrayShaderResourceView);
            }
            if (m_Sampler)
            {
                nri.DestroyDescriptor(m_Sampler);
            }
            if (m_TailSRV && m_TailSRV != m_ShaderResourceView)
            {
                ImGui_NRI::InvalidateTextureCache(m_TailSRV);
                nri.DestroyDescriptor(m_TailSRV);
            }
            if (m_StagingBuffer)
            {
                nri.DestroyBuffer(m_StagingBuffer);
            }
            if (m_TailHandle && m_TailHandle != m_Handle && !m_CreateInfo.isNativeObject)
            {
                nri.DestroyTexture(m_TailHandle);
            }
            if (m_Handle && !m_CreateInfo.isNativeObject)
            {
                nri.DestroyTexture(m_Handle);
            }
        }

        m_MipSRVs.clear();
        m_StorageViews.clear();
        m_ShaderResourceView = nullptr;
        m_ArrayShaderResourceView = nullptr;
        m_TailSRV = nullptr;
        m_TailHandle = nullptr;
        m_Sampler = nullptr;
        m_StagingBuffer = nullptr;
        m_Handle = nullptr;
        std::vector<uint8_t>().swap(m_Buffer);
        std::vector<MipLevelData>().swap(m_PreparedMipChain);
        std::vector<MipLevelData>().swap(m_PendingStreamMips);
    }

    void Texture::PrepareUploadData(uint32_t rowPitch, uint32_t depthPitch)
    {
        IGN_PROFILE_FUNCTION();
        (void)depthPitch;
        if (m_UploadDataPrepared)
        {
            return;
        }
        if (!m_Buffer.data())
        {
            return;
        }

        if (m_CreateInfo.width > 0 && m_CreateInfo.height > 0)
        {
            const uint32_t maxMips = CalculateMaxMipLevels(m_CreateInfo.width, m_CreateInfo.height, m_CreateInfo.depth);
            m_CreateInfo.mipLevels = (m_CreateInfo.mipLevels == 0) ? 1u : std::min(m_CreateInfo.mipLevels, maxMips);
        }

        if (m_CreateInfo.format == nri::Format::RGBA8_UNORM || m_CreateInfo.format == nri::Format::RGBA8_SRGB)
        {
            if (m_CreateInfo.flip)
            {
                texture_utils::FlipImageBuffer(m_Buffer, m_CreateInfo.width, m_CreateInfo.height, rowPitch);
            }

            uint8_t *byteData = static_cast<uint8_t *>(m_Buffer.data());
            m_PreparedMipChain = CPUMipGenerator::GenerateMipChain(byteData,
                m_CreateInfo.width, m_CreateInfo.height, rowPitch,
                m_CreateInfo.format, m_CreateInfo.mipLevels);
            m_UploadDataPrepared = true;
        }
        else if (m_CreateInfo.format == nri::Format::RGBA32_SFLOAT)
        {
            if (m_CreateInfo.flip)
            {
                texture_utils::FlipImageBuffer(m_Buffer, m_CreateInfo.width, m_CreateInfo.height, rowPitch * sizeof(float));
            }

            float *floatData = reinterpret_cast<float *>(m_Buffer.data());
            m_PreparedMipChain = CPUMipGenerator::GenerateMipChain(floatData,
                m_CreateInfo.width, m_CreateInfo.height, rowPitch * sizeof(float),
                m_CreateInfo.format, m_CreateInfo.mipLevels);
            m_UploadDataPrepared = true;
        }
        else
        {
            MipLevelData baseMip;
            baseMip.width = m_CreateInfo.width;
            baseMip.height = m_CreateInfo.height;
            baseMip.rowPitch = rowPitch;
            baseMip.slicePitch = rowPitch * m_CreateInfo.height;
            baseMip.data = m_Buffer;
            m_PreparedMipChain.clear();
            m_PreparedMipChain.push_back(std::move(baseMip));
            m_UploadDataPrepared = true;
        }
    }

    void Texture::PrepareUploadData(uint32_t channelCount)
    {
        const uint32_t rowPitch = m_CreateInfo.width * channelCount;
        const uint32_t depthPitch = rowPitch * m_CreateInfo.height;
        PrepareUploadData(rowPitch, depthPitch);
    }

    void Texture::SetData(nri::CommandBuffer *cmd, uint32_t rowPitch, uint32_t depthPitch)
    {
        IGN_PROFILE_FUNCTION();
        (void)depthPitch;
        if (!m_UploadDataPrepared && m_Buffer.empty())
        {
            return;
        }

        EnsureTextureHandle();
        PrepareUploadData(rowPitch, depthPitch);

        auto *deviceManager = DeviceManager::GetInstance();
        if (!deviceManager || !m_Handle || m_PreparedMipChain.empty())
        {
            return;
        }

        const auto &nri = deviceManager->GetCoreInterface();
        const uint32_t maxHandleMips = (m_CreateInfo.mipLevels > m_HandleBaseMip) ? (m_CreateInfo.mipLevels - m_HandleBaseMip) : 1u;
        const uint32_t mipCount = std::min<uint32_t>(maxHandleMips, static_cast<uint32_t>(m_PreparedMipChain.size()));
        const bool isBC = texture_utils::IsBlockCompressedFormat(m_CreateInfo.format);

        if (cmd != nullptr)
        {
            if (m_StagingBuffer)
            {
                nri.DestroyBuffer(m_StagingBuffer);
                m_StagingBuffer = nullptr;
            }

            struct MipPlacement
            {
                uint64_t offset = 0;
                uint32_t alignedRowPitch = 0;
                uint32_t alignedSlicePitch = 0;
            };
            std::vector<MipPlacement> placements(mipCount);
            uint64_t totalSize = 0;

            const auto &devDesc = nri.GetDeviceDesc(*deviceManager->GetDevice());
            const uint32_t rowAlign = std::max<uint32_t>(devDesc.memoryAlignment.uploadBufferTextureRow, 256u);
            const uint32_t sliceAlign = std::max<uint32_t>(devDesc.memoryAlignment.uploadBufferTextureSlice, 512u);

            for (uint32_t mip = 0; mip < mipCount; ++mip)
            {
                const auto &mipData = m_PreparedMipChain[mip];
                const uint32_t rowCount = isBC ? std::max(1u, (mipData.height + 3u) / 4u) : mipData.height;
                totalSize = ((totalSize + sliceAlign - 1ULL) / sliceAlign) * sliceAlign;
                placements[mip].offset = totalSize;
                placements[mip].alignedRowPitch = ((mipData.rowPitch + rowAlign - 1u) / rowAlign) * rowAlign;
                placements[mip].alignedSlicePitch = placements[mip].alignedRowPitch * rowCount;
                totalSize += placements[mip].alignedSlicePitch;
            }

            nri::BufferDesc stagingDesc = {};
            stagingDesc.size = totalSize;
            stagingDesc.usage = nri::BufferUsageBits::NONE;

            nri::Result res = nri.CreateCommittedBuffer(*deviceManager->GetDevice(), nri::MemoryLocation::HOST_UPLOAD, 1.0f, stagingDesc, m_StagingBuffer);
            LOG_ASSERT(res == nri::Result::SUCCESS && m_StagingBuffer, "[Texture] Failed to create staging buffer!");

            if (m_StagingBuffer)
            {
                uint8_t *mapped = static_cast<uint8_t *>(nri.MapBuffer(*m_StagingBuffer, 0, totalSize));
                if (mapped)
                {
                    for (uint32_t mip = 0; mip < mipCount; ++mip)
                    {
                        const auto &mipData = m_PreparedMipChain[mip];
                        const auto &placement = placements[mip];
                        const uint32_t rowCount = isBC ? std::max(1u, (mipData.height + 3u) / 4u) : mipData.height;
                        uint8_t *dstMipPtr = mapped + placement.offset;
                        for (uint32_t row = 0; row < rowCount; ++row)
                        {
                            memcpy(dstMipPtr + row * placement.alignedRowPitch,
                                mipData.data.data() + row * mipData.rowPitch,
                                mipData.rowPitch);
                        }
                    }
                    nri.UnmapBuffer(*m_StagingBuffer);
                }

                nri::TextureBarrierDesc preBarrier = {};
                preBarrier.texture = m_Handle;
                preBarrier.before = (m_CurrentLayout == nri::Layout::UNDEFINED)
                    ? nri::AccessLayoutStage{ nri::AccessBits::NONE, nri::Layout::UNDEFINED, nri::StageBits::NONE }
                    : nri::AccessLayoutStage{ m_CurrentAccess, m_CurrentLayout, m_CurrentStages };
                preBarrier.after = { nri::AccessBits::COPY_DESTINATION, nri::Layout::COPY_DESTINATION, nri::StageBits::COPY };
                preBarrier.mipOffset = 0;
                preBarrier.mipNum = nri::REMAINING;
                preBarrier.layerOffset = 0;
                preBarrier.layerNum = nri::REMAINING;
                preBarrier.planes = nri::PlaneBits::ALL;

                nri::BarrierDesc barrierDesc = {};
                barrierDesc.textures = &preBarrier;
                barrierDesc.textureNum = 1;
                nri.CmdBarrier(*cmd, barrierDesc);

                for (uint32_t mip = 0; mip < mipCount; ++mip)
                {
                    const auto &mipData = m_PreparedMipChain[mip];
                    const auto &placement = placements[mip];

                    nri::TextureRegionDesc dstRegion = {};
                    dstRegion.x = 0;
                    dstRegion.y = 0;
                    dstRegion.z = 0;
                    dstRegion.width = static_cast<nri::Dim_t>(mipData.width);
                    dstRegion.height = static_cast<nri::Dim_t>(mipData.height);
                    dstRegion.depth = 1;
                    dstRegion.mipOffset = static_cast<nri::Dim_t>(mip);
                    dstRegion.layerOffset = 0;
                    dstRegion.planes = nri::PlaneBits::ALL;

                    nri::TextureDataLayoutDesc srcLayout = {};
                    srcLayout.offset = placement.offset;
                    srcLayout.rowPitch = placement.alignedRowPitch;
                    srcLayout.slicePitch = placement.alignedSlicePitch;

                    nri.CmdUploadBufferToTexture(*cmd, *m_Handle, dstRegion, *m_StagingBuffer, srcLayout);
                }

                nri::TextureBarrierDesc postBarrier = preBarrier;
                postBarrier.before = preBarrier.after;
                postBarrier.after = { nri::AccessBits::SHADER_RESOURCE, nri::Layout::SHADER_RESOURCE, nri::StageBits::ALL };
                barrierDesc.textures = &postBarrier;
                nri.CmdBarrier(*cmd, barrierDesc);

                SetCurrentState(nri::Layout::SHADER_RESOURCE, nri::AccessBits::SHADER_RESOURCE, nri::StageBits::ALL);

                RetireStagingBuffer(m_StagingBuffer);
                m_StagingBuffer = nullptr;
            }
        }
        else
        {
            std::vector<nri::TextureSubresourceUploadDesc> subresources(mipCount);
            for (uint32_t mip = 0; mip < mipCount; ++mip)
            {
                const auto &mipData = m_PreparedMipChain[mip];
                subresources[mip].slices = mipData.data.data();
                subresources[mip].sliceNum = 1;
                subresources[mip].rowPitch = mipData.rowPitch;
                subresources[mip].slicePitch = mipData.slicePitch;
            }

            nri::TextureUploadDesc uploadDesc = {};
            uploadDesc.subresources = subresources.data();
            uploadDesc.texture = m_Handle;
            uploadDesc.after = { nri::AccessBits::SHADER_RESOURCE, nri::Layout::SHADER_RESOURCE };
            uploadDesc.planes = nri::PlaneBits::ALL;

            IGN_PROFILE_SCOPE("Texture::SetData::SyncUploadData");
            std::lock_guard<std::mutex> queueLock(GPUUploadSync::GetQueueMutex());
            deviceManager->GetHelperInterface().UploadData(*deviceManager->GetGraphicsQueue(), &uploadDesc, 1, nullptr, 0);

            SetCurrentState(nri::Layout::SHADER_RESOURCE, nri::AccessBits::SHADER_RESOURCE, nri::StageBits::ALL);
        }

        if (!m_CreateInfo.keepCpuData)
        {
            std::vector<MipLevelData>().swap(m_PreparedMipChain);
            m_UploadDataPrepared = false;
            std::vector<uint8_t>().swap(m_Buffer);
        }

        m_Ready = true;
    }

    void Texture::SetData(nri::CommandBuffer *cmd, uint32_t channelCount)
    {
        const uint32_t rowPitch = m_CreateInfo.width * channelCount;
        const uint32_t depthPitch = rowPitch * m_CreateInfo.height;
        SetData(cmd, rowPitch, depthPitch);
    }

    void Texture::RetireStagingBuffer(nri::Buffer *buffer)
    {
        if (!buffer)
            return;

        std::lock_guard<std::mutex> lock(s_RetiredStagingMutex);
        s_RetiredStagingBuffers.push_back({ s_StagingCurrentFrame.load(std::memory_order_relaxed), buffer });
    }

    void Texture::RetireTexture(nri::Texture *texture)
    {
        if (!texture)
            return;

        std::lock_guard<std::mutex> lock(s_RetiredStagingMutex);
        s_RetiredTextures.push_back({ s_StagingCurrentFrame.load(std::memory_order_relaxed), texture });
    }

    void Texture::ClearRetiredStagingBuffers(uint64_t currentFrame, bool forceAll)
    {
        std::vector<nri::Buffer *> toDestroy;
        std::vector<nri::Descriptor *> descriptorsToDestroy;
        std::vector<nri::Texture *> texturesToDestroy;
        {
            std::lock_guard<std::mutex> lock(s_RetiredStagingMutex);
            if (currentFrame > 0)
            {
                s_StagingCurrentFrame.store(currentFrame, std::memory_order_relaxed);
            }
            else
            {
                currentFrame = s_StagingCurrentFrame.load(std::memory_order_relaxed);
            }

            if (forceAll)
            {
                for (const auto &entry : s_RetiredStagingBuffers)
                {
                    if (entry.buffer)
                        toDestroy.push_back(entry.buffer);
                }
                s_RetiredStagingBuffers.clear();

                for (const auto &entry : s_RetiredDescriptors)
                {
                    if (entry.descriptor)
                        descriptorsToDestroy.push_back(entry.descriptor);
                }
                s_RetiredDescriptors.clear();

                for (const auto &entry : s_RetiredTextures)
                {
                    if (entry.texture)
                        texturesToDestroy.push_back(entry.texture);
                }
                s_RetiredTextures.clear();
            }
            else
            {
                constexpr uint64_t kRetireDelayFrames = 6;
                s_RetiredStagingBuffers.erase(
                    std::remove_if(s_RetiredStagingBuffers.begin(), s_RetiredStagingBuffers.end(),
                        [currentFrame, &toDestroy](const RetiredStagingBuffer &entry)
                        {
                            if (currentFrame >= entry.retiredFrame + kRetireDelayFrames)
                            {
                                if (entry.buffer)
                                    toDestroy.push_back(entry.buffer);
                                return true;
                            }
                            return false;
                        }),
                    s_RetiredStagingBuffers.end());

                s_RetiredDescriptors.erase(
                    std::remove_if(s_RetiredDescriptors.begin(), s_RetiredDescriptors.end(),
                        [currentFrame, &descriptorsToDestroy](const RetiredDescriptor &entry)
                        {
                            if (currentFrame >= entry.retiredFrame + kRetireDelayFrames)
                            {
                                if (entry.descriptor)
                                    descriptorsToDestroy.push_back(entry.descriptor);
                                return true;
                            }
                            return false;
                        }),
                    s_RetiredDescriptors.end());

                s_RetiredTextures.erase(
                    std::remove_if(s_RetiredTextures.begin(), s_RetiredTextures.end(),
                        [currentFrame, &texturesToDestroy](const RetiredTexture &entry)
                        {
                            if (currentFrame >= entry.retiredFrame + kRetireDelayFrames)
                            {
                                if (entry.texture)
                                    texturesToDestroy.push_back(entry.texture);
                                return true;
                            }
                            return false;
                        }),
                    s_RetiredTextures.end());
            }
        }

        if (toDestroy.empty() && descriptorsToDestroy.empty() && texturesToDestroy.empty())
            return;

        auto *dm = DeviceManager::GetInstance();
        if (!dm || !dm->GetDevice())
            return;

        const auto &nri = dm->GetCoreInterface();
        for (nri::Buffer *buf : toDestroy)
        {
            nri.DestroyBuffer(buf);
        }
        for (nri::Descriptor *desc : descriptorsToDestroy)
        {
            ImGui_NRI::InvalidateTextureCache(desc);
            nri.DestroyDescriptor(desc);
        }
        for (nri::Texture *tex : texturesToDestroy)
        {
            nri.DestroyTexture(tex);
        }
    }

    uint32_t Texture::CalculateMaxMipLevels(uint32_t width, uint32_t height, uint32_t depth)
    {
        const uint32_t maxDim = std::max({ width, height, depth, 1u });
        return 1u + static_cast<uint32_t>(std::floor(std::log2(static_cast<float>(maxDim))));
    }

    void Texture::CreateTextureHandle()
    {
        IGN_PROFILE_FUNCTION();
        if (m_Handle)
        {
            return;
        }

        if (m_CreateInfo.sampleCount > 1)
        {
            m_CreateInfo.mipLevels = 1;
        }
        else if (m_CreateInfo.width > 0 && m_CreateInfo.height > 0)
        {
            const uint32_t maxMips = CalculateMaxMipLevels(m_CreateInfo.width, m_CreateInfo.height, m_CreateInfo.depth);
            m_CreateInfo.mipLevels = (m_CreateInfo.mipLevels == 0) ? 1u : std::min(m_CreateInfo.mipLevels, maxMips);
        }

        auto *deviceManager = DeviceManager::GetInstance();
        if (!deviceManager)
        {
            return;
        }

        nri::Device *device = deviceManager->GetDevice();
        const auto &nri = deviceManager->GetCoreInterface();

        const bool isDepth = texture_utils::IsDepthFormat(m_CreateInfo.format);

        nri::TextureUsageBits usage = nri::TextureUsageBits::SHADER_RESOURCE;
        if (m_CreateInfo.isUAV)
        {
            usage |= nri::TextureUsageBits::SHADER_RESOURCE_STORAGE;
        }
        if (m_CreateInfo.isRenderTarget)
        {
            usage |= isDepth ? nri::TextureUsageBits::DEPTH_STENCIL_ATTACHMENT : nri::TextureUsageBits::COLOR_ATTACHMENT;
        }
        if (m_CreateInfo.isShadingRateSurface)
        {
            usage |= nri::TextureUsageBits::SHADING_RATE_ATTACHMENT;
        }

        if (m_CreateInfo.allowHostReadback && m_CreateInfo.sampleCount <= 1 && !isDepth)
        {
            if (device && (nri.GetFormatSupport(*device, m_CreateInfo.format) & nri::FormatSupportBits::HOST_COPY) != 0)
            {
                usage |= nri::TextureUsageBits::HOST_TRANSFER;
            }
        }

        const uint32_t allocW = std::max(1u, m_CreateInfo.width >> m_HandleBaseMip);
        const uint32_t allocH = std::max(1u, m_CreateInfo.height >> m_HandleBaseMip);
        const uint32_t allocD = std::max(1u, m_CreateInfo.depth >> m_HandleBaseMip);
        const uint32_t allocMips = std::max(1u, (m_CreateInfo.mipLevels > m_HandleBaseMip) ? (m_CreateInfo.mipLevels - m_HandleBaseMip) : 1u);

        nri::TextureDesc textureDesc = {};
        textureDesc.type = m_CreateInfo.dimension;
        textureDesc.usage = usage;
        textureDesc.format = m_CreateInfo.format;
        textureDesc.width = static_cast<nri::Dim_t>(allocW);
        textureDesc.height = static_cast<nri::Dim_t>(allocH);
        textureDesc.depth = static_cast<nri::Dim_t>(allocD);
        textureDesc.mipNum = static_cast<nri::Dim_t>(allocMips);
        textureDesc.layerNum = static_cast<nri::Dim_t>(m_CreateInfo.arraySize);
        textureDesc.sampleNum = static_cast<nri::Sample_t>(m_CreateInfo.sampleCount);

        if (m_CreateInfo.isNativeObject)
        {
            m_Handle = static_cast<nri::Texture *>(m_CreateInfo.nativeObjectPtr);
        }
        else
        {
            nri::Result res = nri.CreateCommittedTexture(*device, nri::MemoryLocation::DEVICE, 1.0f, textureDesc, m_Handle);
            LOG_ASSERT(res == nri::Result::SUCCESS && m_Handle, "Failed to create texture");
        }

        if (m_Handle)
        {
            if (m_CreateInfo.isNativeObject)
            {
                m_CurrentAccess = m_CreateInfo.initialAccess;
                m_CurrentLayout = m_CreateInfo.initialLayout;
                m_CurrentStages = m_CreateInfo.initialStages;
            }
            else
            {
                m_CurrentAccess = nri::AccessBits::NONE;
                m_CurrentLayout = nri::Layout::UNDEFINED;
                m_CurrentStages = nri::StageBits::NONE;
            }

            if (!m_CreateInfo.isNativeObject)
            {
                nri.SetDebugName((nri::Object *)m_Handle, m_DebugName.c_str());
            }

            IGN_PROFILE_ALLOC_N(m_Handle, GetApproxSizeBytes(), "GPU Texture");
            m_TracyAllocationTracked = true;

            const auto &desc = nri.GetTextureDesc(*m_Handle);
            if ((desc.usage & nri::TextureUsageBits::SHADER_RESOURCE) != 0)
            {
                // Create full-chain SRV
                nri::TextureViewDesc srvDesc = {};
                srvDesc.texture = m_Handle;
                if (m_CreateInfo.dimension == nri::TextureType::TEXTURE_3D)
                {
                    srvDesc.type = nri::TextureView::TEXTURE;
                    srvDesc.layerOffset = 0;
                    srvDesc.layerNum = 1;
                    srvDesc.sliceOffset = 0;
                    srvDesc.sliceNum = nri::REMAINING;
                }
                else
                {
                    if (m_CreateInfo.isCubeMap)
                    {
                        srvDesc.type = (m_CreateInfo.arraySize > 6) ? nri::TextureView::TEXTURE_CUBE_ARRAY : nri::TextureView::TEXTURE_CUBE;
                    }
                    else if (m_CreateInfo.arraySize > 1)
                    {
                        srvDesc.type = nri::TextureView::TEXTURE_ARRAY;
                    }
                    else
                    {
                        srvDesc.type = nri::TextureView::TEXTURE;
                    }
                    srvDesc.layerOffset = 0;
                    srvDesc.layerNum = nri::REMAINING;
                }
                srvDesc.format = m_CreateInfo.format;
                srvDesc.mipOffset = 0;
                srvDesc.mipNum = nri::REMAINING;
                srvDesc.planes = isDepth ? nri::PlaneBits::DEPTH : nri::PlaneBits::ALL;

                nri.CreateTextureView(srvDesc, m_ShaderResourceView);
            }

            if (m_CreateInfo.isUAV && ((desc.usage & nri::TextureUsageBits::SHADER_RESOURCE_STORAGE) != 0))
            {
                m_StorageViews.resize(m_CreateInfo.mipLevels, nullptr);
                for (uint32_t mip = 0; mip < m_CreateInfo.mipLevels; ++mip)
                {
                    nri::TextureViewDesc uavDesc = {};
                    uavDesc.texture = m_Handle;
                    if (m_CreateInfo.dimension == nri::TextureType::TEXTURE_3D)
                    {
                        uavDesc.type = nri::TextureView::STORAGE_TEXTURE;
                        uavDesc.layerOffset = 0;
                        uavDesc.layerNum = 1;
                        uavDesc.sliceOffset = 0;
                        uavDesc.sliceNum = nri::REMAINING;
                    }
                    else
                    {
                        uavDesc.type = (m_CreateInfo.arraySize > 1) ? nri::TextureView::STORAGE_TEXTURE_ARRAY : nri::TextureView::STORAGE_TEXTURE;
                        uavDesc.layerOffset = 0;
                        uavDesc.layerNum = nri::REMAINING;
                    }
                    uavDesc.format = m_CreateInfo.format;
                    uavDesc.mipOffset = static_cast<nri::Dim_t>(mip);
                    uavDesc.mipNum = 1;
                    nri.CreateTextureView(uavDesc, m_StorageViews[mip]);
                }
            }

            if (m_CreateInfo.bindless && (!m_CreateInfo.isRenderTarget || m_CreateInfo.forceBindless) && !m_CreateInfo.isNativeObject && m_ShaderResourceView)
            {
                m_BindlessIndex = BindlessSystem::RegisterTexture(m_ShaderResourceView);
            }

            if (HasStreamingBacking() && m_HandleBaseMip == m_TailMipOffset && !m_TailHandle && m_ShaderResourceView)
            {
                m_TailHandle = m_Handle;
                m_TailSRV = m_ShaderResourceView;
            }
        }

        if (m_Handle)
        {
            const auto &desc = nri.GetTextureDesc(*m_Handle);
            if ((desc.usage & nri::TextureUsageBits::SHADER_RESOURCE) != 0)
            {
                nri::SamplerDesc samplerDesc = {};
                samplerDesc.filters.min = m_CreateInfo.samplerLinearFiltering ? nri::Filter::LINEAR : nri::Filter::NEAREST;
                samplerDesc.filters.mag = m_CreateInfo.samplerLinearFiltering ? nri::Filter::LINEAR : nri::Filter::NEAREST;
                samplerDesc.filters.mip = m_CreateInfo.samplerLinearFiltering ? nri::Filter::LINEAR : nri::Filter::NEAREST;
                samplerDesc.addressModes.u = m_CreateInfo.samplerAddressU;
                samplerDesc.addressModes.v = m_CreateInfo.samplerAddressV;
                samplerDesc.addressModes.w = m_CreateInfo.samplerAddressW;
                samplerDesc.mipMax = 16.0f;

                nri::Result samplerRes = nri.CreateSampler(*device, samplerDesc, m_Sampler);
                LOG_ASSERT(samplerRes == nri::Result::SUCCESS && m_Sampler, "Failed to create texture sampler");
            }
        }
    }

    nri::Descriptor *Texture::GetMipShaderResourceView(uint32_t mipLevel)
    {
        EnsureTextureHandle();
        if (!m_Handle)
        {
            return nullptr;
        }

        auto *deviceManager = DeviceManager::GetInstance();
        if (!deviceManager)
        {
            return nullptr;
        }

        const auto &nri = deviceManager->GetCoreInterface();
        const auto &desc = nri.GetTextureDesc(*m_Handle);
        if ((desc.usage & nri::TextureUsageBits::SHADER_RESOURCE) == 0)
        {
            return nullptr;
        }
        if (mipLevel == 0 && m_CreateInfo.mipLevels <= 1)
        {
            return m_ShaderResourceView;
        }
        if (m_MipSRVs.size() < m_CreateInfo.mipLevels)
        {
            m_MipSRVs.resize(m_CreateInfo.mipLevels, nullptr);
        }
        if (mipLevel >= m_MipSRVs.size())
        {
            return m_ShaderResourceView;
        }
        if (!m_MipSRVs[mipLevel])
        {
            auto *deviceManager = DeviceManager::GetInstance();
            const auto &nri = deviceManager->GetCoreInterface();
            const bool isDepth = texture_utils::IsDepthFormat(m_CreateInfo.format);

            nri::TextureViewDesc srvDesc = {};
            srvDesc.texture = m_Handle;
            srvDesc.type = (m_CreateInfo.arraySize > 1) ? nri::TextureView::TEXTURE_ARRAY : nri::TextureView::TEXTURE;
            srvDesc.format = m_CreateInfo.format;
            srvDesc.mipOffset = static_cast<nri::Dim_t>(mipLevel);
            srvDesc.mipNum = 1;
            srvDesc.layerOffset = 0;
            srvDesc.layerNum = nri::REMAINING;
            srvDesc.planes = isDepth ? nri::PlaneBits::DEPTH : nri::PlaneBits::ALL;
            nri.CreateTextureView(srvDesc, m_MipSRVs[mipLevel]);
        }
        return m_MipSRVs[mipLevel];
    }

    nri::Descriptor *Texture::GetStorageView(uint32_t mipLevel)
    {
        EnsureTextureHandle();
        if (!m_Handle || mipLevel >= m_StorageViews.size())
        {
            return nullptr;
        }
        return m_StorageViews[mipLevel];
    }

    void Texture::EnsureTextureHandle()
    {
        if (!m_Handle)
        {
            CreateTextureHandle();
        }
    }

    Ref<Texture> Texture::Create()
    {
        return CreateRef<Texture>();
    }

    Ref<Texture> Texture::Create(TextureCreateInfo createInfo, const std::string &debugName)
    {
        return CreateRef<Texture>(createInfo, debugName);
    }

    Ref<Texture> Texture::Create(const std::vector<uint8_t> &data, TextureCreateInfo createInfo, nri::CommandBuffer *cmd, const std::string &debugName)
    {
        return CreateRef<Texture>(data, createInfo, cmd, debugName);
    }

    Ref<Texture> Texture::Create(const std::filesystem::path &filepath, TextureCreateInfo createInfo, nri::CommandBuffer *cmd, const std::string &debugName)
    {
        return CreateRef<Texture>(filepath, createInfo, cmd, debugName);
    }

    bool texture_utils::LoadEXRTexture(const std::filesystem::path &filepath, int &outWidth, int &outHeight, nri::Format &outFormat, std::vector<uint8_t> &data)
    {
#ifdef IGN_PLATFORM_ANDROID
        (void)outWidth;
        (void)outHeight;
        (void)outFormat;
        (void)data;
        LOG_ERROR("[Texture] EXR loading is not supported on Android: '{}'", filepath.generic_string());
        return false;
#else
        exr_context_t ctx = nullptr;
        exr_context_initializer_t cinit = EXR_DEFAULT_CONTEXT_INITIALIZER;
        exr_result_t rv = exr_start_read(&ctx, filepath.string().c_str(), &cinit);
        if (rv != EXR_ERR_SUCCESS)
        {
            LOG_ERROR("[Texture] Failed to open EXR '{}': {}", filepath.generic_string(), exr_get_default_error_message(rv));
            return false;
        }

        exr_decode_pipeline_t decode = EXR_DECODE_PIPELINE_INITIALIZER;
        bool decodeInitialized = false;
        bool success = false;

        do
        {
            int partCount = 0;
            rv = exr_get_count(ctx, &partCount);
            if (rv != EXR_ERR_SUCCESS || partCount <= 0)
            {
                LOG_ERROR("[Texture] EXR has no readable parts: {}", filepath.generic_string());
                break;
            }

            exr_attr_box2i_t dataWindow {};
            rv = exr_get_data_window(ctx, 0, &dataWindow);
            if (rv != EXR_ERR_SUCCESS)
            {
                LOG_ERROR("[Texture] Failed to read EXR data window '{}': {}", filepath.generic_string(), exr_get_default_error_message(rv));
                break;
            }

            const uint32_t width = static_cast<uint32_t>(dataWindow.max.x - dataWindow.min.x + 1);
            const uint32_t height = static_cast<uint32_t>(dataWindow.max.y - dataWindow.min.y + 1);
            if (width == 0 || height == 0)
            {
                LOG_ERROR("[Texture] Invalid EXR dimensions '{}': {}x{}", filepath.generic_string(), width, height);
                break;
            }

            exr_storage_t storage = EXR_STORAGE_SCANLINE;
            rv = exr_get_storage(ctx, 0, &storage);
            if (rv != EXR_ERR_SUCCESS)
            {
                LOG_ERROR("[Texture] Failed to read EXR storage '{}': {}", filepath.generic_string(), exr_get_default_error_message(rv));
                break;
            }

            exr_chunk_info_t chunk {};
            if (storage == EXR_STORAGE_SCANLINE)
            {
                rv = exr_read_scanline_chunk_info(ctx, 0, dataWindow.min.y, &chunk);
            }
            else if (storage == EXR_STORAGE_TILED)
            {
                rv = exr_read_tile_chunk_info(ctx, 0, 0, 0, 0, 0, &chunk);
            }
            else
            {
                LOG_ERROR("[Texture] Unsupported EXR storage for texture loading: {}", filepath.generic_string());
                break;
            }

            if (rv != EXR_ERR_SUCCESS)
            {
                LOG_ERROR("[Texture] Failed to initialize EXR chunk info '{}': {}", filepath.generic_string(), exr_get_default_error_message(rv));
                break;
            }

            rv = exr_decoding_initialize(ctx, 0, &chunk, &decode);
            if (rv != EXR_ERR_SUCCESS)
            {
                LOG_ERROR("[Texture] Failed to initialize EXR decode pipeline '{}': {}", filepath.generic_string(), exr_get_default_error_message(rv));
                break;
            }

            decodeInitialized = true;

            const int rIndex = FindExrChannelIndex(decode, "R");
            const int gIndex = FindExrChannelIndex(decode, "G");
            const int bIndex = FindExrChannelIndex(decode, "B");
            const int aIndex = FindExrChannelIndex(decode, "A");
            const int yIndex = FindExrChannelIndex(decode, "Y");

            std::vector<float> redPlane;
            std::vector<float> greenPlane;
            std::vector<float> bluePlane;
            std::vector<float> alphaPlane;
            std::vector<float> luminancePlane;

            ConfigureExrChannel(decode, rIndex, redPlane, width, height);
            ConfigureExrChannel(decode, gIndex, greenPlane, width, height);
            ConfigureExrChannel(decode, bIndex, bluePlane, width, height);
            ConfigureExrChannel(decode, aIndex, alphaPlane, width, height);
            ConfigureExrChannel(decode, yIndex, luminancePlane, width, height);

            auto setChunkDecodePointers = [&](const exr_chunk_info_t &cinfo)
            {
                const int32_t xOffset = cinfo.start_x - dataWindow.min.x;
                const int32_t yOffset = cinfo.start_y - dataWindow.min.y;
                if (xOffset < 0 || yOffset < 0)
                {
                    return false;
                }

                const size_t pixelOffset = static_cast<size_t>(yOffset) * static_cast<size_t>(width) + static_cast<size_t>(xOffset);

                auto setChannelPtr = [&](int channelIndex, std::vector<float> &plane)
                {
                    if (channelIndex < 0)
                    {
                        return true;
                    }

                    if (pixelOffset >= plane.size())
                    {
                        return false;
                    }

                    exr_coding_channel_info_t &channel = decode.channels[channelIndex];
                    channel.decode_to_ptr = reinterpret_cast<unsigned char *>(plane.data() + pixelOffset);
                    channel.user_pixel_stride = sizeof(float);
                    channel.user_line_stride = static_cast<int32_t>(sizeof(float) * width);
                    return true;
                };

                if (!setChannelPtr(rIndex, redPlane)) return false;
                if (!setChannelPtr(gIndex, greenPlane)) return false;
                if (!setChannelPtr(bIndex, bluePlane)) return false;
                if (!setChannelPtr(aIndex, alphaPlane)) return false;
                if (!setChannelPtr(yIndex, luminancePlane)) return false;
                return true;
            };

            rv = exr_decoding_choose_default_routines(ctx, 0, &decode);
            if (rv != EXR_ERR_SUCCESS)
            {
                LOG_ERROR("[Texture] Failed to select EXR decode routines '{}': {}", filepath.generic_string(), exr_get_default_error_message(rv));
                break;
            }

            if (storage == EXR_STORAGE_SCANLINE)
            {
                int scanlinesPerChunk = 1;
                if (exr_get_scanlines_per_chunk(ctx, 0, &scanlinesPerChunk) != EXR_ERR_SUCCESS || scanlinesPerChunk <= 0)
                {
                    scanlinesPerChunk = 1;
                }

                for (int y = dataWindow.min.y; y <= dataWindow.max.y; y += scanlinesPerChunk)
                {
                    rv = exr_read_scanline_chunk_info(ctx, 0, y, &chunk);
                    if (rv != EXR_ERR_SUCCESS)
                    {
                        continue;
                    }

                    rv = exr_decoding_update(ctx, 0, &chunk, &decode);
                    if (rv != EXR_ERR_SUCCESS)
                    {
                        continue;
                    }

                    if (!setChunkDecodePointers(chunk))
                    {
                        continue;
                    }

                    rv = exr_decoding_run(ctx, 0, &decode);
                    if (rv != EXR_ERR_SUCCESS)
                    {
                        continue;
                    }
                }
            }
            else if (storage == EXR_STORAGE_TILED)
            {
                int32_t tileCountX = 0;
                int32_t tileCountY = 0;
                int32_t levelWidth = 0;
                int32_t levelHeight = 0;
                int32_t tileWidth = 0;
                int32_t tileHeight = 0;
                if (exr_get_level_sizes(ctx, 0, 0, 0, &levelWidth, &levelHeight) != EXR_ERR_SUCCESS ||
                    exr_get_tile_sizes(ctx, 0, 0, 0, &tileWidth, &tileHeight) != EXR_ERR_SUCCESS ||
                    tileWidth <= 0 || tileHeight <= 0)
                {
                    LOG_ERROR("[Texture] Failed to query EXR level/tile sizes for '{}'", filepath.generic_string());
                    break;
                }
                tileCountX = (levelWidth + tileWidth - 1) / tileWidth;
                tileCountY = (levelHeight + tileHeight - 1) / tileHeight;
                if (tileCountX <= 0 || tileCountY <= 0)
                {
                    LOG_ERROR("[Texture] Invalid EXR tile counts '{}': {}x{}", filepath.generic_string(), tileCountX, tileCountY);
                    break;
                }

                for (int32_t tileY = 0; tileY < tileCountY; ++tileY)
                {
                    for (int32_t tileX = 0; tileX < tileCountX; ++tileX)
                    {
                        rv = exr_read_tile_chunk_info(ctx, 0, tileX, tileY, 0, 0, &chunk);
                        if (rv != EXR_ERR_SUCCESS)
                        {
                            continue;
                        }

                        rv = exr_decoding_update(ctx, 0, &chunk, &decode);
                        if (rv != EXR_ERR_SUCCESS)
                        {
                            continue;
                        }

                        if (!setChunkDecodePointers(chunk))
                        {
                            continue;
                        }

                        rv = exr_decoding_run(ctx, 0, &decode);
                        if (rv != EXR_ERR_SUCCESS)
                        {
                            continue;
                        }
                    }
                }
            }

            const size_t pixelCount = static_cast<size_t>(width) * static_cast<size_t>(height);
            const bool hasRGB = rIndex >= 0 || gIndex >= 0 || bIndex >= 0;
            const bool hasY = yIndex >= 0;
            const bool hasA = aIndex >= 0;

            std::vector<float> floatPixels(pixelCount * 4u, 0.0f);
            for (size_t i = 0; i < pixelCount; ++i)
            {
                const float y = hasY ? luminancePlane[i] : 0.0f;
                const float fallback = hasRGB
                    ? (rIndex >= 0 ? redPlane[i] : (gIndex >= 0 ? greenPlane[i] : bluePlane[i]))
                    : y;

                const float r = rIndex >= 0 ? redPlane[i] : (hasY ? y : fallback);
                const float g = gIndex >= 0 ? greenPlane[i] : (hasY ? y : fallback);
                const float b = bIndex >= 0 ? bluePlane[i] : (hasY ? y : fallback);
                const float a = hasA ? alphaPlane[i] : 1.0f;

                floatPixels[i * 4u + 0u] = r;
                floatPixels[i * 4u + 1u] = g;
                floatPixels[i * 4u + 2u] = b;
                floatPixels[i * 4u + 3u] = a;
            }

            outWidth = width;
            outHeight = height;

            if (outFormat == nri::Format::UNKNOWN)
            {
                outFormat = nri::Format::RGBA32_SFLOAT;
            }

            if (outFormat == nri::Format::RGBA32_SFLOAT)
            {
                data.resize(pixelCount * 4u * sizeof(float));
                std::memcpy(data.data(), floatPixels.data(), data.size());
            }
            else if (outFormat == nri::Format::RGBA8_UNORM || outFormat == nri::Format::RGBA8_SRGB)
            {
                data.resize(pixelCount * 4u);
                for (size_t i = 0; i < pixelCount * 4; ++i)
                    data[i] = FloatToByte(floatPixels[i]);
            }
            else
            {
                LOG_ERROR("[Texture] Unsupported texture format for EXR '{}': {}", filepath.generic_string(), static_cast<int>(outFormat));
                break;
            }

            success = (data.data() != nullptr) && !data.empty();
        }
        while (false);

        if (decodeInitialized)
        {
            exr_decoding_destroy(ctx, &decode);
        }

        exr_finish(&ctx);
        return success;
#endif
    }

    void texture_utils::FlipImageBuffer(std::vector<uint8_t> &data, int width, int height, int rowPitch)
    {
        if (!data.data())
            return;

        std::vector<uint8_t> flipped(data.size());

        for (int y = 0; y < height; y++)
        {
            // Copy each row from bottom to top
            memcpy(
                flipped.data() + y * rowPitch,
                data.data() + (height - 1 - y) * rowPitch,
                rowPitch
            );
        }

        // Copy the flipped data back to the original buffer
        memcpy(data.data(), flipped.data(), flipped.size());
    }

    uint32_t Texture::GetBindlessIndex() const
    {
        return (m_BindlessIndex == 0xFFFFFFFF) ? 0 : m_BindlessIndex;
    }

    struct TextureUploadTask
    {
        Ref<Texture> texture;
        std::function<void()> onComplete;
    };

    static std::mutex s_UploadQueueMutex;
    static std::deque<TextureUploadTask> s_UploadQueue;

    namespace
    {
        struct AsyncUploadSlot
        {
            struct QueuedPromotion
            {
                Ref<Texture> texture;
                nri::Texture *newHandle = nullptr;
                nri::Descriptor *newSRV = nullptr;
                uint32_t targetMip = 0;
            };

            nri::CommandAllocator *allocator = nullptr;
            nri::CommandBuffer *commandBuffer = nullptr;
            uint64_t fenceValue = 0;
            std::vector<nri::Buffer *> stagingBuffers;
            std::vector<Ref<Texture>> retainedTextures;
            std::vector<QueuedPromotion> pendingPromotions;
        };

        struct AsyncUploadState
        {
            static constexpr uint32_t kUploadSlots = 4;
            nri::Device *device = nullptr;
            nri::Fence *fence = nullptr;
            uint64_t nextFenceValue = 1;
            uint32_t currentSlot = 0;
            std::array<AsyncUploadSlot, kUploadSlots> slots{};
            std::atomic<bool> hasInFlightUploads{ false };
        };

        AsyncUploadState s_AsyncUploadState;

        void FinalizeCompletedSlotPromotions(const nri::CoreInterface &nri, AsyncUploadSlot &slot, bool &outAppliedAny)
        {
            for (auto &qp : slot.pendingPromotions)
            {
                if (qp.texture)
                {
                    qp.texture->ApplyCompletedStreamedPromotion(qp.newHandle, qp.newSRV, qp.targetMip);
                    outAppliedAny = true;
                }
                else
                {
                    if (qp.newSRV)
                        nri.DestroyDescriptor(qp.newSRV);
                    if (qp.newHandle)
                        nri.DestroyTexture(qp.newHandle);
                }
            }
            slot.pendingPromotions.clear();
        }

        void ReclaimCompletedUploadSlots(const nri::CoreInterface &nri)
        {
            if (!s_AsyncUploadState.fence)
            {
                s_AsyncUploadState.hasInFlightUploads.store(false, std::memory_order_release);
                return;
            }

            const uint64_t completed = nri.GetFenceValue(*s_AsyncUploadState.fence);
            bool anyInFlight = false;
            bool appliedAnyPromotion = false;
            for (auto &slot : s_AsyncUploadState.slots)
            {
                if (slot.fenceValue == 0)
                    continue;

                if (completed >= slot.fenceValue)
                {
                    for (nri::Buffer *buf : slot.stagingBuffers)
                    {
                        if (buf)
                            nri.DestroyBuffer(buf);
                    }
                    slot.stagingBuffers.clear();
                    FinalizeCompletedSlotPromotions(nri, slot, appliedAnyPromotion);
                    slot.retainedTextures.clear();
                    slot.fenceValue = 0;
                }
                else
                {
                    anyInFlight = true;
                }
            }
            s_AsyncUploadState.hasInFlightUploads.store(anyInFlight, std::memory_order_release);
            if (appliedAnyPromotion && BindlessSystem::HasPendingWrites())
            {
                BindlessSystem::FlushPendingWrites();
            }
        }

        void TeardownAsyncUploadState()
        {
            auto *dm = DeviceManager::GetInstance();
            nri::Device *currentDevice = dm ? dm->GetDevice() : nullptr;
            const bool deviceValid = (currentDevice != nullptr && currentDevice == s_AsyncUploadState.device);

            if (deviceValid)
            {
                const auto &nri = dm->GetCoreInterface();
                if (s_AsyncUploadState.fence)
                {
                    uint64_t maxFence = 0;
                    for (const auto &slot : s_AsyncUploadState.slots)
                    {
                        maxFence = std::max(maxFence, slot.fenceValue);
                    }
                    if (maxFence > 0 && nri.GetFenceValue(*s_AsyncUploadState.fence) < maxFence)
                    {
                        nri.Wait(*s_AsyncUploadState.fence, maxFence);
                    }
                }

                for (auto &slot : s_AsyncUploadState.slots)
                {
                    for (nri::Buffer *buf : slot.stagingBuffers)
                    {
                        if (buf)
                            nri.DestroyBuffer(buf);
                    }
                    slot.stagingBuffers.clear();
                    for (auto &qp : slot.pendingPromotions)
                    {
                        if (qp.newSRV)
                            nri.DestroyDescriptor(qp.newSRV);
                        if (qp.newHandle)
                            nri.DestroyTexture(qp.newHandle);
                        if (qp.texture)
                            qp.texture->CancelUploadingState();
                    }
                    slot.pendingPromotions.clear();
                    slot.retainedTextures.clear();
                    slot.fenceValue = 0;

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

                if (s_AsyncUploadState.fence)
                {
                    nri.DestroyFence(s_AsyncUploadState.fence);
                    s_AsyncUploadState.fence = nullptr;
                }
            }
            else
            {
                for (auto &slot : s_AsyncUploadState.slots)
                {
                    slot.stagingBuffers.clear();
                    for (auto &qp : slot.pendingPromotions)
                    {
                        if (qp.texture)
                            qp.texture->CancelUploadingState();
                    }
                    slot.pendingPromotions.clear();
                    slot.retainedTextures.clear();
                    slot.fenceValue = 0;
                    slot.commandBuffer = nullptr;
                    slot.allocator = nullptr;
                }
                s_AsyncUploadState.fence = nullptr;
            }

            s_AsyncUploadState.device = nullptr;
            s_AsyncUploadState.nextFenceValue = 1;
            s_AsyncUploadState.currentSlot = 0;
            s_AsyncUploadState.hasInFlightUploads.store(false, std::memory_order_release);
        }

        bool EnsureAsyncUploadState(DeviceManager *dm)
        {
            if (!dm || !dm->GetDevice() || !dm->GetGraphicsQueue())
                return false;

            nri::Device *device = dm->GetDevice();
            if (s_AsyncUploadState.device && s_AsyncUploadState.device != device)
            {
                TeardownAsyncUploadState();
            }

            const auto &nri = dm->GetCoreInterface();
            if (!s_AsyncUploadState.device)
            {
                s_AsyncUploadState.device = device;
                nri::FenceDesc fenceDesc = {};
                if (nri.CreateFence(*device, fenceDesc, s_AsyncUploadState.fence) != nri::Result::SUCCESS || !s_AsyncUploadState.fence)
                {
                    TeardownAsyncUploadState();
                    return false;
                }

                for (auto &slot : s_AsyncUploadState.slots)
                {
                    if (nri.CreateCommandAllocator(*dm->GetGraphicsQueue(), slot.allocator) != nri::Result::SUCCESS || !slot.allocator)
                    {
                        TeardownAsyncUploadState();
                        return false;
                    }
                    if (nri.CreateCommandBuffer(*slot.allocator, slot.commandBuffer) != nri::Result::SUCCESS || !slot.commandBuffer)
                    {
                        TeardownAsyncUploadState();
                        return false;
                    }
                }
            }

            return s_AsyncUploadState.fence != nullptr;
        }
    }

    void Texture::SubmitAsyncUpload(Ref<Texture> texture, std::function<void()> onComplete)
    {
        if (!texture)
            return;

        if (texture->IsReady() && texture->GetHandle() && !texture->HasPendingCpuData())
        {
            if (onComplete)
                onComplete();
            return;
        }

        auto *app = Application::GetInstance();
        if (!app || !Application::IsRenderThreadRunning())
        {
            if (DeviceManager::GetInstance() && DeviceManager::GetInstance()->GetDevice())
            {
                if (!texture->HasPendingCpuData() && texture->GetHandle())
                {
                    texture->SetReadyFlag(true);
                    if (onComplete) onComplete();
                    return;
                }
                texture->SetReadyFlag(false);
                texture->SetData(nullptr, 4);
                texture->SetReadyFlag(true);
                texture->m_UploadQueued.store(false, std::memory_order_release);
                if (BindlessSystem::HasPendingWrites())
                {
                    BindlessSystem::FlushPendingWrites();
                }
                if (onComplete) onComplete();
            }
            return;
        }

        bool pushed = false;
        {
            std::lock_guard<std::mutex> lock(s_UploadQueueMutex);
            if (texture->m_UploadQueued.load(std::memory_order_acquire))
            {
                if (onComplete)
                {
                    for (auto &queued : s_UploadQueue)
                    {
                        if (queued.texture.get() == texture.get())
                        {
                            auto prev = std::move(queued.onComplete);
                            queued.onComplete = [prev = std::move(prev), next = std::move(onComplete)]()
                            {
                                if (prev) prev();
                                if (next) next();
                            };
                            break;
                        }
                    }
                }
                return;
            }
            texture->m_UploadQueued.store(true, std::memory_order_release);
            s_UploadQueue.push_back({ texture, std::move(onComplete) });
            pushed = true;
        }

        if (pushed)
        {
            Application::SubmitToRenderThread([]() {});
        }
    }

    bool Texture::HasPendingUploads()
    {
        std::lock_guard<std::mutex> lock(s_UploadQueueMutex);
        return !s_UploadQueue.empty() || s_AsyncUploadState.hasInFlightUploads.load(std::memory_order_acquire);
    }

    void Texture::ClearPendingUploads()
    {
        {
            std::lock_guard<std::mutex> lock(s_UploadQueueMutex);
            while (!s_UploadQueue.empty())
            {
                if (s_UploadQueue.front().texture)
                    s_UploadQueue.front().texture->m_UploadQueued.store(false, std::memory_order_release);
                s_UploadQueue.pop_front();
            }
        }
        TeardownAsyncUploadState();
    }

    void Texture::ProcessAsyncUploads(uint32_t maxUploadsPerFrame, uint64_t maxBytesPerFrame)
    {
        IGN_PROFILE_FUNCTION();

        auto *dm = DeviceManager::GetInstance();
        if (dm && dm->GetDevice() && s_AsyncUploadState.device == dm->GetDevice() && s_AsyncUploadState.fence)
        {
            ReclaimCompletedUploadSlots(dm->GetCoreInterface());
        }

        std::vector<TextureUploadTask> batch;
        {
            std::lock_guard<std::mutex> lock(s_UploadQueueMutex);
            if (s_UploadQueue.empty())
                return;

            uint32_t count = 0;
            uint64_t accumulatedBytes = 0;

            while (!s_UploadQueue.empty() && count < maxUploadsPerFrame)
            {
                auto task = std::move(s_UploadQueue.front());
                s_UploadQueue.pop_front();

                if (task.texture)
                {
                    uint64_t texBytes = static_cast<uint64_t>(task.texture->GetApproxSizeBytes());
                    batch.push_back(std::move(task));
                    accumulatedBytes += texBytes;
                    count++;

                    if (accumulatedBytes >= maxBytesPerFrame && count > 1)
                    {
                        break;
                    }
                }
            }
        }

        if (batch.empty())
            return;

        if (!dm || !dm->GetDevice())
            return;

        if (EnsureAsyncUploadState(dm))
        {
            const auto &nri = dm->GetCoreInterface();
            auto &slot = s_AsyncUploadState.slots[s_AsyncUploadState.currentSlot];
            s_AsyncUploadState.currentSlot = (s_AsyncUploadState.currentSlot + 1) % AsyncUploadState::kUploadSlots;

            if (slot.fenceValue > 0 && nri.GetFenceValue(*s_AsyncUploadState.fence) < slot.fenceValue)
            {
                IGN_PROFILE_SCOPE("Texture::ProcessAsyncUploads::WaitSlot");
                nri.Wait(*s_AsyncUploadState.fence, slot.fenceValue);
            }

            for (nri::Buffer *buf : slot.stagingBuffers)
            {
                if (buf)
                    nri.DestroyBuffer(buf);
            }
            slot.stagingBuffers.clear();
            bool appliedAny = false;
            FinalizeCompletedSlotPromotions(nri, slot, appliedAny);
            slot.retainedTextures.clear();
            slot.fenceValue = 0;
            if (appliedAny && BindlessSystem::HasPendingWrites())
            {
                BindlessSystem::FlushPendingWrites();
            }

            nri.ResetCommandAllocator(*slot.allocator);
            nri.BeginCommandBuffer(*slot.commandBuffer, nullptr);

            for (auto &task : batch)
            {
                if (!task.texture)
                    continue;

                if (task.texture->IsReady() && task.texture->GetHandle() && !task.texture->HasPendingCpuData())
                    continue;

                task.texture->SetReadyFlag(false);
                task.texture->SetData(slot.commandBuffer, 4);
                if (nri::Buffer *staging = task.texture->DetachStagingBuffer())
                {
                    slot.stagingBuffers.push_back(staging);
                }
                slot.retainedTextures.push_back(task.texture);
            }

            nri.EndCommandBuffer(*slot.commandBuffer);

            const uint64_t signalValue = s_AsyncUploadState.nextFenceValue++;
            nri::FenceSubmitDesc signalFence = {};
            signalFence.fence = s_AsyncUploadState.fence;
            signalFence.value = signalValue;
            signalFence.stages = nri::StageBits::ALL;

            nri::QueueSubmitDesc submitDesc = {};
            submitDesc.commandBuffers = &slot.commandBuffer;
            submitDesc.commandBufferNum = 1;
            submitDesc.signalFences = &signalFence;
            submitDesc.signalFenceNum = 1;

            nri::Result submitRes = nri::Result::FAILURE;
            {
                std::lock_guard<std::mutex> queueLock(GPUUploadSync::GetQueueMutex());
                submitRes = nri.QueueSubmit(*dm->GetGraphicsQueue(), submitDesc);
            }

            if (submitRes == nri::Result::SUCCESS)
            {
                slot.fenceValue = signalValue;
                s_AsyncUploadState.hasInFlightUploads.store(true, std::memory_order_release);
            }
            else
            {
                LOG_ERROR("[Texture] Async upload QueueSubmit failed with NRI result {}", static_cast<uint32_t>(submitRes));
                for (nri::Buffer *buf : slot.stagingBuffers)
                {
                    if (buf)
                        nri.DestroyBuffer(buf);
                }
                slot.stagingBuffers.clear();
                slot.retainedTextures.clear();
            }

            for (auto &task : batch)
            {
                if (!task.texture)
                    continue;
                task.texture->m_UploadQueued.store(false, std::memory_order_release);
                task.texture->SetReadyFlag(true);
                if (task.onComplete)
                {
                    task.onComplete();
                }
            }
        }
        else
        {
            for (auto &task : batch)
            {
                if (!task.texture)
                    continue;

                if (!task.texture->IsReady() || !task.texture->GetHandle() || task.texture->HasPendingCpuData())
                {
                    task.texture->SetReadyFlag(false);
                    task.texture->SetData(nullptr, 4);
                }
                task.texture->m_UploadQueued.store(false, std::memory_order_release);
                task.texture->SetReadyFlag(true);
                if (task.onComplete)
                {
                    task.onComplete();
                }
            }
        }

        if (BindlessSystem::HasPendingWrites())
        {
            BindlessSystem::FlushPendingWrites();
        }
    }

    void Texture::PollCompletedAsyncUploads()
    {
        auto *dm = DeviceManager::GetInstance();
        if (dm && dm->GetDevice() && s_AsyncUploadState.device == dm->GetDevice() && s_AsyncUploadState.fence)
        {
            ReclaimCompletedUploadSlots(dm->GetCoreInterface());
        }
    }

    void Texture::ProcessStreamedPromotions(const std::vector<Ref<Texture>> &textures)
    {
        if (textures.empty())
            return;

        auto *dm = DeviceManager::GetInstance();
        if (!dm || !dm->GetDevice())
            return;

        if (EnsureAsyncUploadState(dm))
        {
            const auto &nri = dm->GetCoreInterface();
            ReclaimCompletedUploadSlots(nri);

            auto &slot = s_AsyncUploadState.slots[s_AsyncUploadState.currentSlot];
            s_AsyncUploadState.currentSlot = (s_AsyncUploadState.currentSlot + 1) % AsyncUploadState::kUploadSlots;

            if (slot.fenceValue > 0 && nri.GetFenceValue(*s_AsyncUploadState.fence) < slot.fenceValue)
            {
                IGN_PROFILE_SCOPE("Texture::ProcessStreamedPromotions::WaitSlot");
                nri.Wait(*s_AsyncUploadState.fence, slot.fenceValue);
            }

            for (nri::Buffer *buf : slot.stagingBuffers)
            {
                if (buf)
                    nri.DestroyBuffer(buf);
            }
            slot.stagingBuffers.clear();
            bool appliedAny = false;
            FinalizeCompletedSlotPromotions(nri, slot, appliedAny);
            slot.retainedTextures.clear();
            slot.fenceValue = 0;
            if (appliedAny && BindlessSystem::HasPendingWrites())
            {
                BindlessSystem::FlushPendingWrites();
            }

            nri.ResetCommandAllocator(*slot.allocator);
            nri.BeginCommandBuffer(*slot.commandBuffer, nullptr);

            uint32_t committedCount = 0;
            for (const Ref<Texture> &tex : textures)
            {
                if (!tex)
                    continue;
                PendingStreamedPromotion deferred{};
                if (tex->CommitPendingStreamedMips(slot.commandBuffer, &slot.stagingBuffers, &deferred))
                {
                    slot.retainedTextures.push_back(tex);
                    slot.pendingPromotions.push_back({ tex, deferred.newHandle, deferred.newSRV, deferred.targetMip });
                    ++committedCount;
                }
            }

            nri.EndCommandBuffer(*slot.commandBuffer);

            if (committedCount > 0)
            {
                const uint64_t signalValue = s_AsyncUploadState.nextFenceValue++;
                nri::FenceSubmitDesc signalFence = {};
                signalFence.fence = s_AsyncUploadState.fence;
                signalFence.value = signalValue;
                signalFence.stages = nri::StageBits::ALL;

                nri::QueueSubmitDesc submitDesc = {};
                submitDesc.commandBuffers = &slot.commandBuffer;
                submitDesc.commandBufferNum = 1;
                submitDesc.signalFences = &signalFence;
                submitDesc.signalFenceNum = 1;

                nri::Result submitRes = nri::Result::FAILURE;
                {
                    std::lock_guard<std::mutex> queueLock(GPUUploadSync::GetQueueMutex());
                    submitRes = nri.QueueSubmit(*dm->GetGraphicsQueue(), submitDesc);
                }

                if (submitRes == nri::Result::SUCCESS)
                {
                    slot.fenceValue = signalValue;
                    s_AsyncUploadState.hasInFlightUploads.store(true, std::memory_order_release);
                }
                else
                {
                    LOG_ERROR("[Texture] Streamed mip promotion QueueSubmit failed with NRI result {}", static_cast<uint32_t>(submitRes));
                    for (nri::Buffer *buf : slot.stagingBuffers)
                    {
                        if (buf)
                            nri.DestroyBuffer(buf);
                    }
                    slot.stagingBuffers.clear();
                    for (auto &qp : slot.pendingPromotions)
                    {
                        if (qp.newSRV)
                            nri.DestroyDescriptor(qp.newSRV);
                        if (qp.newHandle)
                            nri.DestroyTexture(qp.newHandle);
                        if (qp.texture)
                            qp.texture->CancelUploadingState();
                    }
                    slot.pendingPromotions.clear();
                    slot.retainedTextures.clear();
                }
            }
        }
    }

    nri::Descriptor *Texture::GetArrayShaderResourceView()
    {
        EnsureTextureHandle();
        if (!m_Handle)
            return nullptr;
        if (m_CreateInfo.dimension == nri::TextureType::TEXTURE_3D || m_CreateInfo.arraySize <= 1)
            return m_ShaderResourceView;
        if (m_ArrayShaderResourceView)
            return m_ArrayShaderResourceView;

        auto *dm = DeviceManager::GetInstance();
        if (!dm)
            return nullptr;

        const auto &nri = dm->GetCoreInterface();
        const auto &desc = nri.GetTextureDesc(*m_Handle);
        if ((desc.usage & nri::TextureUsageBits::SHADER_RESOURCE) == 0)
            return nullptr;

        const bool isDepth = texture_utils::IsDepthFormat(m_CreateInfo.format);
        nri::TextureViewDesc srvDesc = {};
        srvDesc.texture = m_Handle;
        srvDesc.type = nri::TextureView::TEXTURE_ARRAY;
        srvDesc.format = m_CreateInfo.format;
        srvDesc.mipOffset = 0;
        srvDesc.mipNum = nri::REMAINING;
        srvDesc.layerOffset = 0;
        srvDesc.layerNum = nri::REMAINING;
        srvDesc.planes = isDepth ? nri::PlaneBits::DEPTH : nri::PlaneBits::ALL;

        nri.CreateTextureView(srvDesc, m_ArrayShaderResourceView);
        return m_ArrayShaderResourceView;
    }

    bool Texture::UploadRawData(const void *data, uint32_t rowPitch, uint32_t slicePitch, uint32_t mipLevel, uint32_t arrayLayer)
    {
        if (!data || rowPitch == 0)
            return false;

        EnsureTextureHandle();
        auto *dm = DeviceManager::GetInstance();
        if (!m_Handle || !dm || !dm->GetDevice() || !dm->GetGraphicsQueue())
            return false;

        const auto &nri = dm->GetCoreInterface();
        const auto &devDesc = nri.GetDeviceDesc(*dm->GetDevice());
        const uint32_t rowAlign = std::max<uint32_t>(devDesc.memoryAlignment.uploadBufferTextureRow, 256u);
        const uint32_t sliceAlign = std::max<uint32_t>(devDesc.memoryAlignment.uploadBufferTextureSlice, 512u);

        const uint32_t mipW = std::max(1u, m_CreateInfo.width >> mipLevel);
        const uint32_t mipH = std::max(1u, m_CreateInfo.height >> mipLevel);
        const uint32_t mipD = std::max(1u, m_CreateInfo.depth >> mipLevel);
        const uint32_t effectiveSlicePitch = (slicePitch > 0) ? slicePitch : (rowPitch * mipH);

        const uint32_t alignedRowPitch = ((rowPitch + rowAlign - 1u) / rowAlign) * rowAlign;
        const uint32_t alignedSlicePitch = ((alignedRowPitch * mipH + sliceAlign - 1u) / sliceAlign) * sliceAlign;
        const uint64_t totalSize = static_cast<uint64_t>(alignedSlicePitch) * mipD;

        nri::Buffer *staging = nullptr;
        nri::BufferDesc bufDesc = {};
        bufDesc.size = totalSize;
        bufDesc.usage = nri::BufferUsageBits::NONE;
        if (nri.CreateCommittedBuffer(*dm->GetDevice(), nri::MemoryLocation::HOST_UPLOAD, 1.0f, bufDesc, staging) != nri::Result::SUCCESS || !staging)
            return false;

        if (uint8_t *mapped = static_cast<uint8_t *>(nri.MapBuffer(*staging, 0, totalSize)))
        {
            const uint8_t *srcBase = static_cast<const uint8_t *>(data);
            for (uint32_t z = 0; z < mipD; ++z)
            {
                const uint8_t *srcSlice = srcBase + static_cast<size_t>(z) * effectiveSlicePitch;
                uint8_t *dstSlice = mapped + static_cast<size_t>(z) * alignedSlicePitch;
                for (uint32_t y = 0; y < mipH; ++y)
                {
                    std::memcpy(dstSlice + static_cast<size_t>(y) * alignedRowPitch, srcSlice + static_cast<size_t>(y) * rowPitch, rowPitch);
                }
            }
            nri.UnmapBuffer(*staging);
        }

        nri::CommandAllocator *alloc = nullptr;
        nri::CommandBuffer *cmd = nullptr;
        nri::Fence *fence = nullptr;
        nri::FenceDesc fenceDesc = {};
        if (nri.CreateFence(*dm->GetDevice(), fenceDesc, fence) != nri::Result::SUCCESS ||
            nri.CreateCommandAllocator(*dm->GetGraphicsQueue(), alloc) != nri::Result::SUCCESS ||
            nri.CreateCommandBuffer(*alloc, cmd) != nri::Result::SUCCESS)
        {
            if (cmd) nri.DestroyCommandBuffer(cmd);
            if (alloc) nri.DestroyCommandAllocator(alloc);
            if (fence) nri.DestroyFence(fence);
            nri.DestroyBuffer(staging);
            return false;
        }

        const bool isDepth = texture_utils::IsDepthFormat(m_CreateInfo.format);
        const nri::PlaneBits planes = isDepth ? nri::PlaneBits::DEPTH : nri::PlaneBits::ALL;

        bool ok = false;
        if (nri.BeginCommandBuffer(*cmd, nullptr) == nri::Result::SUCCESS)
        {
            nri::TextureBarrierDesc pre = {};
            pre.texture = m_Handle;
            pre.before = (m_CurrentLayout == nri::Layout::UNDEFINED)
                ? nri::AccessLayoutStage{ nri::AccessBits::NONE, nri::Layout::UNDEFINED, nri::StageBits::NONE }
                : nri::AccessLayoutStage{ m_CurrentAccess, m_CurrentLayout, m_CurrentStages };
            pre.after = { nri::AccessBits::COPY_DESTINATION, nri::Layout::COPY_DESTINATION, nri::StageBits::COPY };
            pre.mipOffset = 0;
            pre.mipNum = nri::REMAINING;
            pre.layerOffset = 0;
            pre.layerNum = nri::REMAINING;
            pre.planes = planes;

            nri::BarrierDesc bDesc = {};
            bDesc.textures = &pre;
            bDesc.textureNum = 1;
            nri.CmdBarrier(*cmd, bDesc);

            nri::TextureRegionDesc dstRegion = {};
            dstRegion.x = 0;
            dstRegion.y = 0;
            dstRegion.z = 0;
            dstRegion.width = static_cast<nri::Dim_t>(mipW);
            dstRegion.height = static_cast<nri::Dim_t>(mipH);
            dstRegion.depth = static_cast<nri::Dim_t>(mipD);
            dstRegion.mipOffset = static_cast<nri::Dim_t>(mipLevel);
            dstRegion.layerOffset = static_cast<nri::Dim_t>(arrayLayer);
            dstRegion.planes = planes;

            nri::TextureDataLayoutDesc srcLayout = {};
            srcLayout.offset = 0;
            srcLayout.rowPitch = alignedRowPitch;
            srcLayout.slicePitch = alignedSlicePitch;

            nri.CmdUploadBufferToTexture(*cmd, *m_Handle, dstRegion, *staging, srcLayout);

            nri::TextureBarrierDesc post = pre;
            post.before = pre.after;
            post.after = { nri::AccessBits::SHADER_RESOURCE, nri::Layout::SHADER_RESOURCE, nri::StageBits::ALL };
            bDesc.textures = &post;
            nri.CmdBarrier(*cmd, bDesc);

            nri.EndCommandBuffer(*cmd);

            nri::FenceSubmitDesc signal = { fence, 1, nri::StageBits::ALL };
            nri::QueueSubmitDesc submit = {};
            submit.commandBuffers = &cmd;
            submit.commandBufferNum = 1;
            submit.signalFences = &signal;
            submit.signalFenceNum = 1;
            {
                std::lock_guard<std::mutex> lock(GPUUploadSync::GetQueueMutex());
                nri.QueueSubmit(*dm->GetGraphicsQueue(), submit);
            }
            nri.Wait(*fence, 1);
            SetCurrentState(nri::Layout::SHADER_RESOURCE, nri::AccessBits::SHADER_RESOURCE, nri::StageBits::ALL);
            m_Ready = true;
            ok = true;
        }

        nri.DestroyCommandBuffer(cmd);
        nri.DestroyCommandAllocator(alloc);
        nri.DestroyFence(fence);
        nri.DestroyBuffer(staging);
        return ok;
    }

    bool Texture::UploadCubeMipChain(const std::vector<std::vector<uint8_t>> &subresourceBytes, uint32_t cubeSliceOffset)
    {
        EnsureTextureHandle();
        auto *dm = DeviceManager::GetInstance();
        if (!m_Handle || !dm || !dm->GetDevice() || !dm->GetGraphicsQueue())
            return false;

        const uint32_t mipCount = std::max(1u, m_CreateInfo.mipLevels);
        if (subresourceBytes.size() != 6u * mipCount)
            return false;

        const auto &nri = dm->GetCoreInterface();
        const auto &devDesc = nri.GetDeviceDesc(*dm->GetDevice());
        const uint32_t rowAlign = std::max<uint32_t>(devDesc.memoryAlignment.uploadBufferTextureRow, 256u);
        const uint32_t sliceAlign = std::max<uint32_t>(devDesc.memoryAlignment.uploadBufferTextureSlice, 512u);
        const size_t bpp = texture_utils::GetBytesPerPixel(m_CreateInfo.format);

        struct SubPlacement
        {
            uint64_t offset = 0;
            uint32_t mipW = 0;
            uint32_t mipH = 0;
            uint32_t srcRowPitch = 0;
            uint32_t alignedRowPitch = 0;
            uint32_t alignedSlicePitch = 0;
            uint32_t face = 0;
            uint32_t mip = 0;
        };

        std::vector<SubPlacement> placements;
        placements.reserve(subresourceBytes.size());
        uint64_t totalSize = 0;

        for (uint32_t face = 0; face < 6u; ++face)
        {
            for (uint32_t mip = 0; mip < mipCount; ++mip)
            {
                const size_t idx = static_cast<size_t>(face) * mipCount + mip;
                const uint32_t mipW = std::max(1u, m_CreateInfo.width >> mip);
                const uint32_t mipH = std::max(1u, m_CreateInfo.height >> mip);
                const uint32_t srcRowPitch = static_cast<uint32_t>(mipW * bpp);
                if (subresourceBytes[idx].size() < static_cast<size_t>(srcRowPitch) * mipH)
                    return false;

                totalSize = ((totalSize + sliceAlign - 1ull) / sliceAlign) * sliceAlign;
                SubPlacement p;
                p.offset = totalSize;
                p.mipW = mipW;
                p.mipH = mipH;
                p.srcRowPitch = srcRowPitch;
                p.alignedRowPitch = ((srcRowPitch + rowAlign - 1u) / rowAlign) * rowAlign;
                p.alignedSlicePitch = ((p.alignedRowPitch * mipH + sliceAlign - 1u) / sliceAlign) * sliceAlign;
                p.face = face;
                p.mip = mip;
                placements.push_back(p);
                totalSize += p.alignedSlicePitch;
            }
        }

        nri::Buffer *staging = nullptr;
        nri::BufferDesc bufDesc = {};
        bufDesc.size = totalSize;
        bufDesc.usage = nri::BufferUsageBits::NONE;
        if (nri.CreateCommittedBuffer(*dm->GetDevice(), nri::MemoryLocation::HOST_UPLOAD, 1.0f, bufDesc, staging) != nri::Result::SUCCESS || !staging)
            return false;

        if (uint8_t *mapped = static_cast<uint8_t *>(nri.MapBuffer(*staging, 0, totalSize)))
        {
            for (size_t i = 0; i < placements.size(); ++i)
            {
                const auto &p = placements[i];
                const uint8_t *src = subresourceBytes[i].data();
                uint8_t *dst = mapped + p.offset;
                for (uint32_t y = 0; y < p.mipH; ++y)
                {
                    std::memcpy(dst + static_cast<size_t>(y) * p.alignedRowPitch, src + static_cast<size_t>(y) * p.srcRowPitch, p.srcRowPitch);
                }
            }
            nri.UnmapBuffer(*staging);
        }

        nri::CommandAllocator *alloc = nullptr;
        nri::CommandBuffer *cmd = nullptr;
        nri::Fence *fence = nullptr;
        nri::FenceDesc fenceDesc = {};
        if (nri.CreateFence(*dm->GetDevice(), fenceDesc, fence) != nri::Result::SUCCESS ||
            nri.CreateCommandAllocator(*dm->GetGraphicsQueue(), alloc) != nri::Result::SUCCESS ||
            nri.CreateCommandBuffer(*alloc, cmd) != nri::Result::SUCCESS)
        {
            if (cmd) nri.DestroyCommandBuffer(cmd);
            if (alloc) nri.DestroyCommandAllocator(alloc);
            if (fence) nri.DestroyFence(fence);
            nri.DestroyBuffer(staging);
            return false;
        }

        bool ok = false;
        if (nri.BeginCommandBuffer(*cmd, nullptr) == nri::Result::SUCCESS)
        {
            nri::TextureBarrierDesc pre = {};
            pre.texture = m_Handle;
            pre.before = (m_CurrentLayout == nri::Layout::UNDEFINED)
                ? nri::AccessLayoutStage{ nri::AccessBits::NONE, nri::Layout::UNDEFINED, nri::StageBits::NONE }
                : nri::AccessLayoutStage{ m_CurrentAccess, m_CurrentLayout, m_CurrentStages };
            pre.after = { nri::AccessBits::COPY_DESTINATION, nri::Layout::COPY_DESTINATION, nri::StageBits::COPY };
            pre.mipOffset = 0;
            pre.mipNum = nri::REMAINING;
            pre.layerOffset = 0;
            pre.layerNum = nri::REMAINING;
            pre.planes = nri::PlaneBits::ALL;

            nri::BarrierDesc bDesc = {};
            bDesc.textures = &pre;
            bDesc.textureNum = 1;
            nri.CmdBarrier(*cmd, bDesc);

            const uint32_t baseLayer = cubeSliceOffset * 6u;
            for (const auto &p : placements)
            {
                nri::TextureRegionDesc dstRegion = {};
                dstRegion.width = static_cast<nri::Dim_t>(p.mipW);
                dstRegion.height = static_cast<nri::Dim_t>(p.mipH);
                dstRegion.depth = 1;
                dstRegion.mipOffset = static_cast<nri::Dim_t>(p.mip);
                dstRegion.layerOffset = static_cast<nri::Dim_t>(baseLayer + p.face);
                dstRegion.planes = nri::PlaneBits::ALL;

                nri::TextureDataLayoutDesc srcLayout = {};
                srcLayout.offset = p.offset;
                srcLayout.rowPitch = p.alignedRowPitch;
                srcLayout.slicePitch = p.alignedSlicePitch;

                nri.CmdUploadBufferToTexture(*cmd, *m_Handle, dstRegion, *staging, srcLayout);
            }

            nri::TextureBarrierDesc post = pre;
            post.before = pre.after;
            post.after = { nri::AccessBits::SHADER_RESOURCE, nri::Layout::SHADER_RESOURCE, nri::StageBits::ALL };
            bDesc.textures = &post;
            nri.CmdBarrier(*cmd, bDesc);
            nri.EndCommandBuffer(*cmd);

            nri::FenceSubmitDesc signal = { fence, 1, nri::StageBits::ALL };
            nri::QueueSubmitDesc submit = {};
            submit.commandBuffers = &cmd;
            submit.commandBufferNum = 1;
            submit.signalFences = &signal;
            submit.signalFenceNum = 1;
            {
                std::lock_guard<std::mutex> lock(GPUUploadSync::GetQueueMutex());
                nri.QueueSubmit(*dm->GetGraphicsQueue(), submit);
            }
            nri.Wait(*fence, 1);
            SetCurrentState(nri::Layout::SHADER_RESOURCE, nri::AccessBits::SHADER_RESOURCE, nri::StageBits::ALL);
            m_Ready = true;
            ok = true;
        }

        nri.DestroyCommandBuffer(cmd);
        nri.DestroyCommandAllocator(alloc);
        nri.DestroyFence(fence);
        nri.DestroyBuffer(staging);
        return ok;
    }

    bool Texture::ReadbackTextureSubresource(const Ref<Texture> &texture, uint32_t mipLevel, uint32_t arrayLayer,
        std::vector<uint8_t> &outBytes, uint32_t &outRowPitch, uint32_t &outSlicePitch)
    {
        if (!texture || !texture->GetHandle())
            return false;

        auto *dm = DeviceManager::GetInstance();
        if (!dm || !dm->GetDevice() || !dm->GetGraphicsQueue())
            return false;

        const auto &nri = dm->GetCoreInterface();
        const auto &devDesc = nri.GetDeviceDesc(*dm->GetDevice());
        const auto &texDesc = nri.GetTextureDesc(*texture->GetHandle());
        if (mipLevel >= texDesc.mipNum || arrayLayer >= texDesc.layerNum)
            return false;

        const size_t bpp = texture_utils::GetBytesPerPixel(texDesc.format);
        const uint32_t mipW = std::max<uint32_t>(1u, static_cast<uint32_t>(texDesc.width) >> mipLevel);
        const uint32_t mipH = std::max<uint32_t>(1u, static_cast<uint32_t>(texDesc.height) >> mipLevel);
        const uint32_t mipD = std::max<uint32_t>(1u, static_cast<uint32_t>(texDesc.depth) >> mipLevel);

        const uint32_t tightRowPitch = static_cast<uint32_t>(mipW * bpp);
        const uint32_t tightSlicePitch = tightRowPitch * mipH;
        const uint32_t rowAlign = std::max<uint32_t>(devDesc.memoryAlignment.uploadBufferTextureRow, 256u);
        const uint32_t sliceAlign = std::max<uint32_t>(devDesc.memoryAlignment.uploadBufferTextureSlice, 512u);

        const uint32_t alignedRowPitch = ((tightRowPitch + rowAlign - 1u) / rowAlign) * rowAlign;
        const uint32_t alignedSlicePitch = ((alignedRowPitch * mipH + sliceAlign - 1u) / sliceAlign) * sliceAlign;
        const uint64_t readbackSize = static_cast<uint64_t>(alignedSlicePitch) * mipD;

        nri::Buffer *readbackBuf = nullptr;
        nri::BufferDesc bufDesc = {};
        bufDesc.size = readbackSize;
        bufDesc.usage = nri::BufferUsageBits::NONE;
        if (nri.CreateCommittedBuffer(*dm->GetDevice(), nri::MemoryLocation::HOST_READBACK, 1.0f, bufDesc, readbackBuf) != nri::Result::SUCCESS || !readbackBuf)
            return false;

        nri::CommandAllocator *alloc = nullptr;
        nri::CommandBuffer *cmd = nullptr;
        nri::Fence *fence = nullptr;
        nri::FenceDesc fenceDesc = {};
        if (nri.CreateFence(*dm->GetDevice(), fenceDesc, fence) != nri::Result::SUCCESS ||
            nri.CreateCommandAllocator(*dm->GetGraphicsQueue(), alloc) != nri::Result::SUCCESS ||
            nri.CreateCommandBuffer(*alloc, cmd) != nri::Result::SUCCESS)
        {
            if (cmd) nri.DestroyCommandBuffer(cmd);
            if (alloc) nri.DestroyCommandAllocator(alloc);
            if (fence) nri.DestroyFence(fence);
            nri.DestroyBuffer(readbackBuf);
            return false;
        }

        const bool isDepth = texture_utils::IsDepthFormat(texDesc.format);
        const nri::PlaneBits planes = isDepth ? nri::PlaneBits::DEPTH : nri::PlaneBits::ALL;
        const nri::Layout prevLayout = texture->GetCurrentLayout();
        const nri::AccessBits prevAccess = texture->GetCurrentAccess();
        const nri::StageBits prevStages = texture->GetCurrentStages();
        const nri::Layout afterLayout = (prevLayout == nri::Layout::UNDEFINED) ? nri::Layout::SHADER_RESOURCE : prevLayout;
        const nri::AccessBits afterAccess = (prevLayout == nri::Layout::UNDEFINED) ? nri::AccessBits::SHADER_RESOURCE : prevAccess;
        const nri::StageBits afterStages = (prevLayout == nri::Layout::UNDEFINED) ? nri::StageBits::ALL : prevStages;

        bool ok = false;
        if (nri.BeginCommandBuffer(*cmd, nullptr) == nri::Result::SUCCESS)
        {
            nri::TextureBarrierDesc pre = {};
            pre.texture = texture->GetHandle();
            pre.before = (prevLayout == nri::Layout::UNDEFINED)
                ? nri::AccessLayoutStage{ nri::AccessBits::NONE, nri::Layout::UNDEFINED, nri::StageBits::NONE }
                : nri::AccessLayoutStage{ prevAccess, prevLayout, prevStages };
            pre.after = { nri::AccessBits::COPY_SOURCE, nri::Layout::COPY_SOURCE, nri::StageBits::COPY };
            pre.mipOffset = 0;
            pre.mipNum = nri::REMAINING;
            pre.layerOffset = 0;
            pre.layerNum = nri::REMAINING;
            pre.planes = planes;

            nri::BarrierDesc bDesc = {};
            bDesc.textures = &pre;
            bDesc.textureNum = 1;
            nri.CmdBarrier(*cmd, bDesc);

            nri::TextureRegionDesc srcRegion = {};
            srcRegion.x = 0;
            srcRegion.y = 0;
            srcRegion.z = 0;
            srcRegion.width = static_cast<nri::Dim_t>(mipW);
            srcRegion.height = static_cast<nri::Dim_t>(mipH);
            srcRegion.depth = static_cast<nri::Dim_t>(mipD);
            srcRegion.mipOffset = static_cast<nri::Dim_t>(mipLevel);
            srcRegion.layerOffset = static_cast<nri::Dim_t>(arrayLayer);
            srcRegion.planes = planes;

            nri::TextureDataLayoutDesc dstLayout = {};
            dstLayout.offset = 0;
            dstLayout.rowPitch = alignedRowPitch;
            dstLayout.slicePitch = alignedSlicePitch;

            nri.CmdReadbackTextureToBuffer(*cmd, *readbackBuf, dstLayout, *texture->GetHandle(), srcRegion);

            nri::TextureBarrierDesc post = pre;
            post.before = pre.after;
            post.after = { afterAccess, afterLayout, afterStages };
            bDesc.textures = &post;
            nri.CmdBarrier(*cmd, bDesc);
            nri.EndCommandBuffer(*cmd);

            nri::FenceSubmitDesc signal = { fence, 1, nri::StageBits::ALL };
            nri::QueueSubmitDesc submit = {};
            submit.commandBuffers = &cmd;
            submit.commandBufferNum = 1;
            submit.signalFences = &signal;
            submit.signalFenceNum = 1;
            {
                std::lock_guard<std::mutex> lock(GPUUploadSync::GetQueueMutex());
                nri.QueueSubmit(*dm->GetGraphicsQueue(), submit);
            }
            nri.Wait(*fence, 1);
            texture->SetCurrentState(afterLayout, afterAccess, afterStages);

            if (const uint8_t *mapped = static_cast<const uint8_t *>(nri.MapBuffer(*readbackBuf, 0, readbackSize)))
            {
                outRowPitch = tightRowPitch;
                outSlicePitch = tightSlicePitch;
                outBytes.resize(static_cast<size_t>(tightSlicePitch) * mipD);
                for (uint32_t z = 0; z < mipD; ++z)
                {
                    const uint8_t *srcSlice = mapped + static_cast<size_t>(z) * alignedSlicePitch;
                    uint8_t *dstSlice = outBytes.data() + static_cast<size_t>(z) * tightSlicePitch;
                    for (uint32_t y = 0; y < mipH; ++y)
                    {
                        std::memcpy(dstSlice + static_cast<size_t>(y) * tightRowPitch, srcSlice + static_cast<size_t>(y) * alignedRowPitch, tightRowPitch);
                    }
                }
                nri.UnmapBuffer(*readbackBuf);
                ok = true;
            }
        }

        nri.DestroyCommandBuffer(cmd);
        nri.DestroyCommandAllocator(alloc);
        nri.DestroyFence(fence);
        nri.DestroyBuffer(readbackBuf);
        return ok;
    }

    bool Texture::ReadPixelData(void *outPixels, size_t bufferSize, uint32_t x, uint32_t y, uint32_t width, uint32_t height)
    {
        if (!outPixels || !m_Handle)
            return false;

        auto *dm = DeviceManager::GetInstance();
        if (!dm || !dm->GetDevice() || !dm->GetGraphicsQueue())
            return false;

        const uint32_t texWidth = (width == 0) ? m_CreateInfo.width : width;
        const uint32_t texHeight = (height == 0) ? m_CreateInfo.height : height;
        if (texWidth == 0 || texHeight == 0)
            return false;

        const auto &nri = dm->GetCoreInterface();
        const auto &desc = nri.GetTextureDesc(*m_Handle);
        if ((desc.usage & nri::TextureUsageBits::HOST_TRANSFER) == 0)
        {
            LOG_WARN("[Texture] ReadPixelData failed: texture '{}' was not created with TextureUsageBits::HOST_TRANSFER", m_DebugName);
            return false;
        }

        const size_t bytesPerPixel = texture_utils::GetBytesPerPixel(desc.format);
        const size_t rowPitch = texWidth * bytesPerPixel;
        const size_t requiredSize = rowPitch * texHeight;
        if (bufferSize < requiredSize)
            return false;

        nri::ReadbackTextureToHostMemoryDesc readbackDesc{};
        readbackDesc.srcTexture = m_Handle;
        readbackDesc.dstData = outPixels;
        readbackDesc.srcRegion = {
            static_cast<nri::Dim_t>(x),
            static_cast<nri::Dim_t>(y),
            0,
            static_cast<nri::Dim_t>(texWidth),
            static_cast<nri::Dim_t>(texHeight),
            1,
            0,
            0
        };
        readbackDesc.dstRowPitch = static_cast<uint32_t>(rowPitch);

        // NRI's host readback path requires the source image in GENERAL layout
        // with HOST_READ access. Render-target textures are normally left in
        // COLOR_ATTACHMENT (or SHADER_RESOURCE), so transition explicitly before
        // asking NRI to copy the pixel.
        nri::CommandAllocator *allocator = nullptr;
        nri::CommandBuffer *commandBuffer = nullptr;
        nri::Result transitionResult = nri.CreateCommandAllocator(*dm->GetGraphicsQueue(), allocator);
        if (transitionResult != nri::Result::SUCCESS || !allocator)
            return false;

        transitionResult = nri.CreateCommandBuffer(*allocator, commandBuffer);
        if (transitionResult != nri::Result::SUCCESS || !commandBuffer)
        {
            nri.DestroyCommandAllocator(allocator);
            return false;
        }

        transitionResult = nri.BeginCommandBuffer(*commandBuffer, BindlessSystem::GetDescriptorPool());
        if (transitionResult == nri::Result::SUCCESS)
        {
            nri::TextureBarrierDesc barrier = {};
            barrier.texture = m_Handle;
            if (m_CurrentLayout == nri::Layout::UNDEFINED)
                barrier.before = { nri::AccessBits::NONE, nri::Layout::UNDEFINED, nri::StageBits::NONE };
            else
                barrier.before = { m_CurrentAccess, m_CurrentLayout, m_CurrentStages };
            barrier.after = { nri::AccessBits::HOST_READ, nri::Layout::GENERAL, nri::StageBits::HOST };
            barrier.mipOffset = 0;
            barrier.mipNum = 1;
            barrier.layerOffset = 0;
            barrier.layerNum = 1;
            barrier.planes = texture_utils::IsDepthFormat(desc.format)
                ? nri::PlaneBits::DEPTH
                : nri::PlaneBits::ALL;

            nri::BarrierDesc barrierDesc = {};
            barrierDesc.textures = &barrier;
            barrierDesc.textureNum = 1;
            nri.CmdBarrier(*commandBuffer, barrierDesc);
            transitionResult = nri.EndCommandBuffer(*commandBuffer);
        }

        if (transitionResult == nri::Result::SUCCESS)
        {
            nri::QueueSubmitDesc submitDesc = {};
            submitDesc.commandBuffers = &commandBuffer;
            submitDesc.commandBufferNum = 1;
            {
                std::lock_guard<std::mutex> lock(GPUUploadSync::GetQueueMutex());
                transitionResult = nri.QueueSubmit(*dm->GetGraphicsQueue(), submitDesc);
            }
        }

        if (transitionResult == nri::Result::SUCCESS)
        {
            dm->WaitForIdle();
            SetCurrentState(nri::Layout::GENERAL, nri::AccessBits::HOST_READ, nri::StageBits::HOST);
        }

        nri.DestroyCommandBuffer(commandBuffer);
        nri.DestroyCommandAllocator(allocator);
        if (transitionResult != nri::Result::SUCCESS)
        {
            LOG_ERROR("[Texture] Failed to transition '{}' for host readback (NRI result {})", m_DebugName, static_cast<uint32_t>(transitionResult));
            return false;
        }

        nri::Result res = nri::Result::FAILURE;
        {
            auto &queueMutex = GPUUploadSync::GetQueueMutex();
            std::lock_guard<std::mutex> lock(queueMutex);
            res = nri.ReadbackTextureToHostMemory(*dm->GetGraphicsQueue(), &readbackDesc, 1);
        }
        return (res == nri::Result::SUCCESS);
    }

    uint32_t Texture::ReadPixel(uint32_t x, uint32_t y)
    {
        uint32_t pixelValue = 0xFFFFFFFFu;
        ReadPixelData(&pixelValue, sizeof(uint32_t), x, y, 1, 1);
        return pixelValue;
    }

    uint64_t Texture::CalculateEstimatedGPUBytes(uint32_t residentMipOffset) const
    {
        const uint32_t totalMips = std::max(1u, m_CreateInfo.mipLevels);
        const uint32_t startMip = std::min(residentMipOffset, totalMips - 1u);
        const uint32_t blockSizeBytes = texture_utils::GetBlockSizeBytes(m_CreateInfo.format);
        const uint32_t bpp = (blockSizeBytes == 0) ? static_cast<uint32_t>(texture_utils::GetBytesPerPixel(m_CreateInfo.format)) : 0u;
        const uint32_t layers = std::max(1u, m_CreateInfo.arraySize);

        uint64_t bytes = 0;
        for (uint32_t mip = startMip; mip < totalMips; ++mip)
        {
            const uint32_t mw = std::max(1u, m_CreateInfo.width >> mip);
            const uint32_t mh = std::max(1u, m_CreateInfo.height >> mip);
            const uint32_t md = std::max(1u, m_CreateInfo.depth >> mip);
            if (blockSizeBytes > 0)
            {
                const uint64_t bx = std::max(1u, (mw + 3u) / 4u);
                const uint64_t by = std::max(1u, (mh + 3u) / 4u);
                bytes += bx * by * static_cast<uint64_t>(md) * blockSizeBytes * layers;
            }
            else
            {
                bytes += static_cast<uint64_t>(mw) * static_cast<uint64_t>(mh) * static_cast<uint64_t>(md) * bpp * layers;
            }
        }
        return bytes;
    }

    void Texture::InitializeStreamingMetadata()
    {
        const uint32_t totalMips = std::max(1u, m_CreateInfo.mipLevels);
        m_TailMipOffset = 0;
        if (!m_CreateInfo.isRenderTarget && !m_CreateInfo.isCubeMap && m_CreateInfo.dimension == nri::TextureType::TEXTURE_2D
            && m_CreateInfo.width >= 256 && m_CreateInfo.height >= 256 && totalMips >= 4)
        {
            m_StreamingEnabled = true;
            uint32_t mip = 0;
            while (mip + 1u < totalMips && (std::max(m_CreateInfo.width >> mip, m_CreateInfo.height >> mip) > 64u))
            {
                ++mip;
            }
            m_TailMipOffset = mip;
        }
        m_ResidentMipOffset = std::min(m_ResidentMipOffset, m_TailMipOffset);
        m_EstimatedGPUBytes = CalculateEstimatedGPUBytes(m_ResidentMipOffset);
    }

    bool Texture::BeginAsyncMipPromotion(const Ref<Texture> &self, uint32_t targetMip)
    {
        if (!HasStreamingBacking() || m_Filepath.empty() || !self)
            return false;

        const uint32_t totalMips = std::max(1u, m_CreateInfo.mipLevels);
        const uint32_t clamped = std::min(targetMip, std::min(m_TailMipOffset, totalMips - 1u));
        if (clamped >= m_ResidentMipOffset)
            return false;

        TextureStreamingState expected = TextureStreamingState::Idle;
        if (!m_StreamingState.compare_exchange_strong(expected, TextureStreamingState::LoadingFromDisk, std::memory_order_acq_rel))
            return false;

        m_InFlightTargetMip.store(clamped, std::memory_order_release);

        WeakRef<Texture> weakSelf = self;
        const std::filesystem::path filepath = m_Filepath;
        const uint32_t mipCount = totalMips - clamped;

        if (m_HasIxTexBacking)
        {
            const std::vector<IxTexMipEntry> mipTable = m_IxTexMipTable;
            WorkerManager::Get().GetIOPool().Enqueue(std::function<void()>([weakSelf, filepath, mipTable, clamped, mipCount]()
            {
                Ref<Texture> tex = weakSelf.lock();
                if (!tex)
                    return;

                std::vector<MipLevelData> loadedMips;
                if (IxTexIO::ReadMipRange(filepath, mipTable, clamped, mipCount, loadedMips) && !loadedMips.empty())
                {
                    {
                        std::lock_guard<std::mutex> lock(tex->m_StreamingMipMutex);
                        tex->m_PendingStreamTargetMip = clamped;
                        tex->m_PendingStreamMips = std::move(loadedMips);
                    }
                    tex->m_StreamingState.store(TextureStreamingState::ReadyToUpload, std::memory_order_release);
                }
                else
                {
                    tex->m_StreamingState.store(TextureStreamingState::Idle, std::memory_order_release);
                }
            }));
            return true;
        }

        const DDSHeaderInfo ddsInfo = m_DDSInfo;
        const bool flipVertical = m_CreateInfo.flip;
        const nri::Format format = m_CreateInfo.format;

        WorkerManager::Get().GetIOPool().Enqueue(std::function<void()>([weakSelf, filepath, ddsInfo, clamped, mipCount, flipVertical, format]()
        {
            Ref<Texture> tex = weakSelf.lock();
            if (!tex)
                return;

            std::vector<MipLevelData> loadedMips;
            if (DDSLoader::ReadMipRange(filepath, ddsInfo, clamped, mipCount, loadedMips) && !loadedMips.empty())
            {
                if (flipVertical)
                {
                    DDSLoader::FlipMipsVertical(loadedMips, format);
                }
                {
                    std::lock_guard<std::mutex> lock(tex->m_StreamingMipMutex);
                    tex->m_PendingStreamTargetMip = clamped;
                    tex->m_PendingStreamMips = std::move(loadedMips);
                }
                tex->m_StreamingState.store(TextureStreamingState::ReadyToUpload, std::memory_order_release);
            }
            else
            {
                tex->m_StreamingState.store(TextureStreamingState::Idle, std::memory_order_release);
            }
        }));

        return true;
    }

    bool Texture::CommitPendingStreamedMips(nri::CommandBuffer *cmd, std::vector<nri::Buffer *> *outStagingBuffers, PendingStreamedPromotion *outDeferredPromotion)
    {
        if (m_StreamingState.load(std::memory_order_acquire) != TextureStreamingState::ReadyToUpload)
            return false;

        std::vector<MipLevelData> mips;
        uint32_t targetMip = m_TailMipOffset;
        {
            std::lock_guard<std::mutex> lock(m_StreamingMipMutex);
            mips.swap(m_PendingStreamMips);
            targetMip = m_PendingStreamTargetMip;
        }

        auto *dm = DeviceManager::GetInstance();
        nri::Device *device = dm ? dm->GetDevice() : nullptr;
        if (!cmd || !device || mips.empty() || !HasStreamingBacking())
        {
            std::vector<MipLevelData>().swap(mips);
            m_StreamingState.store(TextureStreamingState::Idle, std::memory_order_release);
            return false;
        }

        const auto &nri = dm->GetCoreInterface();
        const uint32_t totalMips = std::max(1u, m_CreateInfo.mipLevels);
        const uint32_t clamped = std::min(targetMip, totalMips - 1u);
        const uint32_t allocW = std::max(1u, m_CreateInfo.width >> clamped);
        const uint32_t allocH = std::max(1u, m_CreateInfo.height >> clamped);
        const uint32_t allocMips = std::min<uint32_t>(totalMips - clamped, static_cast<uint32_t>(mips.size()));

        nri::TextureDesc texDesc = {};
        texDesc.type = m_CreateInfo.dimension;
        texDesc.usage = nri::TextureUsageBits::SHADER_RESOURCE;
        texDesc.format = m_CreateInfo.format;
        texDesc.width = static_cast<nri::Dim_t>(allocW);
        texDesc.height = static_cast<nri::Dim_t>(allocH);
        texDesc.depth = 1;
        texDesc.mipNum = static_cast<nri::Dim_t>(allocMips);
        texDesc.layerNum = 1;
        texDesc.sampleNum = 1;

        nri::Texture *newHandle = nullptr;
        if (nri.CreateCommittedTexture(*device, nri::MemoryLocation::DEVICE, 1.0f, texDesc, newHandle) != nri::Result::SUCCESS || !newHandle)
        {
            std::vector<MipLevelData>().swap(mips);
            m_StreamingState.store(TextureStreamingState::Idle, std::memory_order_release);
            return false;
        }
        nri.SetDebugName((nri::Object *)newHandle, m_DebugName.c_str());

        const bool isBC = texture_utils::IsBlockCompressedFormat(m_CreateInfo.format);
        const auto &devDesc = nri.GetDeviceDesc(*device);
        const uint32_t rowAlign = std::max<uint32_t>(devDesc.memoryAlignment.uploadBufferTextureRow, 256u);
        const uint32_t sliceAlign = std::max<uint32_t>(devDesc.memoryAlignment.uploadBufferTextureSlice, 512u);

        struct MipPlacement
        {
            uint64_t offset = 0;
            uint32_t alignedRowPitch = 0;
            uint32_t alignedSlicePitch = 0;
            uint32_t rowCount = 0;
        };
        std::vector<MipPlacement> placements(allocMips);
        uint64_t totalSize = 0;
        for (uint32_t mip = 0; mip < allocMips; ++mip)
        {
            const auto &mipData = mips[mip];
            const uint32_t rowCount = isBC ? std::max(1u, (mipData.height + 3u) / 4u) : mipData.height;
            totalSize = ((totalSize + sliceAlign - 1ULL) / sliceAlign) * sliceAlign;
            placements[mip].offset = totalSize;
            placements[mip].alignedRowPitch = ((mipData.rowPitch + rowAlign - 1u) / rowAlign) * rowAlign;
            placements[mip].alignedSlicePitch = placements[mip].alignedRowPitch * rowCount;
            placements[mip].rowCount = rowCount;
            totalSize += placements[mip].alignedSlicePitch;
        }

        nri::BufferDesc stagingDesc = {};
        stagingDesc.size = totalSize;
        stagingDesc.usage = nri::BufferUsageBits::NONE;
        nri::Buffer *staging = nullptr;
        if (nri.CreateCommittedBuffer(*device, nri::MemoryLocation::HOST_UPLOAD, 1.0f, stagingDesc, staging) != nri::Result::SUCCESS || !staging)
        {
            nri.DestroyTexture(newHandle);
            std::vector<MipLevelData>().swap(mips);
            m_StreamingState.store(TextureStreamingState::Idle, std::memory_order_release);
            return false;
        }

        if (uint8_t *mapped = static_cast<uint8_t *>(nri.MapBuffer(*staging, 0, totalSize)))
        {
            for (uint32_t mip = 0; mip < allocMips; ++mip)
            {
                const auto &mipData = mips[mip];
                const auto &p = placements[mip];
                uint8_t *dstMipPtr = mapped + p.offset;
                for (uint32_t row = 0; row < p.rowCount; ++row)
                {
                    memcpy(dstMipPtr + row * p.alignedRowPitch,
                        mipData.data.data() + row * mipData.rowPitch,
                        mipData.rowPitch);
                }
            }
            nri.UnmapBuffer(*staging);
        }

        nri::TextureBarrierDesc preBarrier = {};
        preBarrier.texture = newHandle;
        preBarrier.before = { nri::AccessBits::NONE, nri::Layout::UNDEFINED, nri::StageBits::NONE };
        preBarrier.after = { nri::AccessBits::COPY_DESTINATION, nri::Layout::COPY_DESTINATION, nri::StageBits::COPY };
        preBarrier.mipOffset = 0;
        preBarrier.mipNum = nri::REMAINING;
        preBarrier.layerOffset = 0;
        preBarrier.layerNum = nri::REMAINING;
        preBarrier.planes = nri::PlaneBits::ALL;

        nri::BarrierDesc barrierDesc = {};
        barrierDesc.textures = &preBarrier;
        barrierDesc.textureNum = 1;
        nri.CmdBarrier(*cmd, barrierDesc);

        for (uint32_t mip = 0; mip < allocMips; ++mip)
        {
            const auto &mipData = mips[mip];
            const auto &p = placements[mip];

            nri::TextureRegionDesc dstRegion = {};
            dstRegion.width = static_cast<nri::Dim_t>(mipData.width);
            dstRegion.height = static_cast<nri::Dim_t>(mipData.height);
            dstRegion.depth = 1;
            dstRegion.mipOffset = static_cast<nri::Dim_t>(mip);
            dstRegion.layerOffset = 0;
            dstRegion.planes = nri::PlaneBits::ALL;

            nri::TextureDataLayoutDesc srcLayout = {};
            srcLayout.offset = p.offset;
            srcLayout.rowPitch = p.alignedRowPitch;
            srcLayout.slicePitch = p.alignedSlicePitch;

            nri.CmdUploadBufferToTexture(*cmd, *newHandle, dstRegion, *staging, srcLayout);
        }

        nri::TextureBarrierDesc postBarrier = preBarrier;
        postBarrier.before = preBarrier.after;
        postBarrier.after = { nri::AccessBits::SHADER_RESOURCE, nri::Layout::SHADER_RESOURCE, nri::StageBits::ALL };
        barrierDesc.textures = &postBarrier;
        nri.CmdBarrier(*cmd, barrierDesc);

        nri::TextureViewDesc srvDesc = {};
        srvDesc.texture = newHandle;
        srvDesc.type = nri::TextureView::TEXTURE;
        srvDesc.layerOffset = 0;
        srvDesc.layerNum = nri::REMAINING;
        srvDesc.format = m_CreateInfo.format;
        srvDesc.mipOffset = 0;
        srvDesc.mipNum = nri::REMAINING;
        srvDesc.planes = nri::PlaneBits::ALL;

        nri::Descriptor *newSRV = nullptr;
        if (nri.CreateTextureView(srvDesc, newSRV) != nri::Result::SUCCESS || !newSRV)
        {
            nri.DestroyTexture(newHandle);
            if (outStagingBuffers) outStagingBuffers->push_back(staging);
            else RetireStagingBuffer(staging);
            std::vector<MipLevelData>().swap(mips);
            m_StreamingState.store(TextureStreamingState::Idle, std::memory_order_release);
            return false;
        }

        if (outStagingBuffers)
            outStagingBuffers->push_back(staging);
        else
            RetireStagingBuffer(staging);

        std::vector<MipLevelData>().swap(mips);

        if (outDeferredPromotion)
        {
            outDeferredPromotion->newHandle = newHandle;
            outDeferredPromotion->newSRV = newSRV;
            outDeferredPromotion->targetMip = clamped;
            m_InFlightTargetMip.store(clamped, std::memory_order_release);
            m_StreamingState.store(TextureStreamingState::Uploading, std::memory_order_release);
            return true;
        }

        ApplyCompletedStreamedPromotion(newHandle, newSRV, clamped);
        return true;
    }

    void Texture::ApplyCompletedStreamedPromotion(nri::Texture *newHandle, nri::Descriptor *newSRV, uint32_t targetMip)
    {
        if (!newHandle || !newSRV)
        {
            m_StreamingState.store(TextureStreamingState::Idle, std::memory_order_release);
            return;
        }

        nri::Texture *oldHandle = m_Handle;
        nri::Descriptor *oldSRV = m_ShaderResourceView;

        m_Handle = newHandle;
        m_ShaderResourceView = newSRV;
        m_HandleBaseMip = targetMip;
        m_ResidentMipOffset = targetMip;
        m_EstimatedGPUBytes = CalculateEstimatedGPUBytes(targetMip);
        SetCurrentState(nri::Layout::SHADER_RESOURCE, nri::AccessBits::SHADER_RESOURCE, nri::StageBits::ALL);

        if (m_BindlessIndex != 0xFFFFFFFF)
        {
            BindlessSystem::UpdateTexture(m_BindlessIndex, newSRV);
        }
        else if (m_CreateInfo.bindless && !m_CreateInfo.isNativeObject)
        {
            m_BindlessIndex = BindlessSystem::RegisterTexture(newSRV);
        }

        if (oldHandle && oldHandle != m_TailHandle && !m_CreateInfo.isNativeObject)
            RetireTexture(oldHandle);
        if (oldSRV && oldSRV != m_TailSRV)
            RetireDescriptor(oldSRV);

        m_StreamingState.store(TextureStreamingState::Idle, std::memory_order_release);
    }

    void Texture::CancelUploadingState()
    {
        if (m_StreamingState.load(std::memory_order_acquire) == TextureStreamingState::Uploading)
        {
            m_StreamingState.store(TextureStreamingState::Idle, std::memory_order_release);
        }
    }

    bool Texture::DemoteToTail()
    {
        if (!HasStreamingBacking() || !m_TailHandle || !m_TailSRV)
            return false;

        if (m_StreamingState.load(std::memory_order_acquire) == TextureStreamingState::Uploading)
            return false;

        if (m_Handle == m_TailHandle && m_ResidentMipOffset == m_TailMipOffset)
            return false;

        if (m_StreamingState.load(std::memory_order_acquire) == TextureStreamingState::ReadyToUpload)
        {
            std::lock_guard<std::mutex> lock(m_StreamingMipMutex);
            std::vector<MipLevelData>().swap(m_PendingStreamMips);
            m_StreamingState.store(TextureStreamingState::Idle, std::memory_order_release);
        }

        nri::Texture *oldHandle = m_Handle;
        nri::Descriptor *oldSRV = m_ShaderResourceView;

        m_Handle = m_TailHandle;
        m_ShaderResourceView = m_TailSRV;
        m_HandleBaseMip = m_TailMipOffset;
        m_ResidentMipOffset = m_TailMipOffset;
        m_EstimatedGPUBytes = CalculateEstimatedGPUBytes(m_TailMipOffset);
        SetCurrentState(nri::Layout::SHADER_RESOURCE, nri::AccessBits::SHADER_RESOURCE, nri::StageBits::ALL);

        if (m_BindlessIndex != 0xFFFFFFFF)
        {
            BindlessSystem::UpdateTexture(m_BindlessIndex, m_TailSRV);
        }

        if (oldHandle && oldHandle != m_TailHandle && !m_CreateInfo.isNativeObject)
            RetireTexture(oldHandle);
        if (oldSRV && oldSRV != m_TailSRV)
            RetireDescriptor(oldSRV);

        return true;
    }

    bool Texture::SetResidentMipOffset(uint32_t newMipOffset)
    {
        if (m_TailMipOffset == 0 && !m_StreamingEnabled)
            InitializeStreamingMetadata();

        const uint32_t totalMips = std::max(1u, m_CreateInfo.mipLevels);
        const uint32_t clamped = std::min(newMipOffset, std::min(m_TailMipOffset, totalMips - 1u));
        const uint64_t newBytes = CalculateEstimatedGPUBytes(clamped);

        if (HasStreamingBacking() && m_TailHandle && m_TailSRV)
        {
            if (clamped >= m_TailMipOffset)
                return DemoteToTail();
            return false;
        }

        if (clamped == m_ResidentMipOffset && m_EstimatedGPUBytes == newBytes)
            return false;

        m_ResidentMipOffset = clamped;
        m_EstimatedGPUBytes = newBytes;

        // If a GPU handle exists, update its SRV mipOffset view and re-register bindless slot
        auto *dm = DeviceManager::GetInstance();
        nri::Device *device = dm ? dm->GetDevice() : nullptr;
        if (device && m_Handle)
        {
            const auto &nri = dm->GetCoreInterface();
            const auto &desc = nri.GetTextureDesc(*m_Handle);
            if ((desc.usage & nri::TextureUsageBits::SHADER_RESOURCE) != 0)
            {
                const uint32_t viewMipOffset = (m_ResidentMipOffset >= m_HandleBaseMip) ? (m_ResidentMipOffset - m_HandleBaseMip) : 0u;
                const uint32_t maxHandleMips = (totalMips > m_HandleBaseMip) ? (totalMips - m_HandleBaseMip) : 1u;
                const uint32_t viewMipNum = (maxHandleMips > viewMipOffset) ? (maxHandleMips - viewMipOffset) : 1u;

                nri::TextureViewDesc srvDesc = {};
                srvDesc.texture = m_Handle;
                srvDesc.type = m_CreateInfo.isCubeMap
                    ? ((m_CreateInfo.arraySize > 6) ? nri::TextureView::TEXTURE_CUBE_ARRAY : nri::TextureView::TEXTURE_CUBE)
                    : ((m_CreateInfo.arraySize > 1) ? nri::TextureView::TEXTURE_ARRAY : nri::TextureView::TEXTURE);
                srvDesc.layerOffset = 0;
                srvDesc.layerNum = nri::REMAINING;
                srvDesc.format = m_CreateInfo.format;
                srvDesc.mipOffset = static_cast<nri::Dim_t>(viewMipOffset);
                srvDesc.mipNum = static_cast<nri::Dim_t>(viewMipNum);
                srvDesc.planes = nri::PlaneBits::ALL;

                nri::Descriptor *newSRV = nullptr;
                if (nri.CreateTextureView(srvDesc, newSRV) == nri::Result::SUCCESS && newSRV)
                {
                    nri::Descriptor *oldSRV = m_ShaderResourceView;
                    m_ShaderResourceView = newSRV;
                    if (m_BindlessIndex != 0xFFFFFFFF)
                    {
                        BindlessSystem::UpdateTexture(m_BindlessIndex, m_ShaderResourceView);
                    }
                    if (oldSRV)
                    {
                        RetireDescriptor(oldSRV);
                    }
                }
            }
        }

        return true;
    }
}
