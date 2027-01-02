// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_TEXTURE_HPP
#define IGN_TEXTURE_HPP

#include "ignite/asset/asset.hpp"
#include "dds_loader.hpp"
#include "ixtex_format.hpp"
#include "mip_generator.hpp"

#include <NRI.h>
#include <mutex>
#ifndef IGN_PLATFORM_ANDROID
#include <openexr.h>
#include <openexr_errors.h>
#endif

namespace ignite
{
    struct ImageData
    {
        std::vector<uint8_t> pixels;
        uint32_t width = 0;
        uint32_t height = 0;
    };

    struct TextureCreateInfo
    {
        uint32_t width = 0;
        uint32_t height = 0;
        uint32_t depth = 1;
        uint32_t mipLevels = 1;
        uint32_t arraySize = 1;
        uint32_t sampleCount = 1;
        uint32_t sampleQuality = 0;

        bool flip = false;
        bool isRenderTarget = false;
        bool isTypeless = false;
        bool isUAV = false;
        bool isShadingRateSurface = false;
        bool isCubeMap = false;
        bool keepCpuData = false;
        bool deferGpuCreate = false;
        bool bindless = true;
        bool forceBindless = false;
        bool allowHostReadback = false;

        bool keepInitialState = false;
        bool isNativeObject = false;

        void *nativeObjectPtr = nullptr;
        uint32_t nativeObjectType = 0;

        nri::Format format = nri::Format::UNKNOWN;
        nri::AccessBits initialAccess = nri::AccessBits::SHADER_RESOURCE;
        nri::Layout initialLayout = nri::Layout::SHADER_RESOURCE;
        nri::StageBits initialStages = nri::StageBits::ALL;
        nri::TextureType dimension = nri::TextureType::TEXTURE_2D;

        nri::AddressMode samplerAddressU = nri::AddressMode::CLAMP_TO_EDGE;
        nri::AddressMode samplerAddressV = nri::AddressMode::CLAMP_TO_EDGE;
        nri::AddressMode samplerAddressW = nri::AddressMode::CLAMP_TO_EDGE;
        bool samplerLinearFiltering = true;
        uint32_t maxTextureDimension = 0; // 0 = use TextureStreamerConfig::maxUncompressedDimension
    };

    namespace texture_utils
    {
        static std::string ToLowerCopy(std::string value)
        {
            std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c)
            {
                return static_cast<char>(std::tolower(c));
            });
            return value;
        }

        static bool IsExrFile(const std::filesystem::path &filepath)
        {
            return ToLowerCopy(filepath.extension().string()) == ".exr";
        }

        static bool IsDdsFile(const std::filesystem::path &filepath)
        {
            return ToLowerCopy(filepath.extension().string()) == ".dds";
        }

        static bool IsBlockCompressedFormat(nri::Format format)
        {
            switch (format)
            {
            case nri::Format::BC1_RGBA_UNORM:
            case nri::Format::BC1_RGBA_SRGB:
            case nri::Format::BC2_RGBA_UNORM:
            case nri::Format::BC2_RGBA_SRGB:
            case nri::Format::BC3_RGBA_UNORM:
            case nri::Format::BC3_RGBA_SRGB:
            case nri::Format::BC4_R_UNORM:
            case nri::Format::BC4_R_SNORM:
            case nri::Format::BC5_RG_UNORM:
            case nri::Format::BC5_RG_SNORM:
            case nri::Format::BC6H_RGB_UFLOAT:
            case nri::Format::BC6H_RGB_SFLOAT:
            case nri::Format::BC7_RGBA_UNORM:
            case nri::Format::BC7_RGBA_SRGB:
                return true;
            default:
                return false;
            }
        }

        static uint32_t GetBlockSizeBytes(nri::Format format)
        {
            switch (format)
            {
            case nri::Format::BC1_RGBA_UNORM:
            case nri::Format::BC1_RGBA_SRGB:
            case nri::Format::BC4_R_UNORM:
            case nri::Format::BC4_R_SNORM:
                return 8u;
            case nri::Format::BC2_RGBA_UNORM:
            case nri::Format::BC2_RGBA_SRGB:
            case nri::Format::BC3_RGBA_UNORM:
            case nri::Format::BC3_RGBA_SRGB:
            case nri::Format::BC5_RG_UNORM:
            case nri::Format::BC5_RG_SNORM:
            case nri::Format::BC6H_RGB_UFLOAT:
            case nri::Format::BC6H_RGB_SFLOAT:
            case nri::Format::BC7_RGBA_UNORM:
            case nri::Format::BC7_RGBA_SRGB:
                return 16u;
            default:
                return 0u;
            }
        }

#ifndef IGN_PLATFORM_ANDROID
        static int FindExrChannelIndex(exr_decode_pipeline_t &decode, const char *name)
        {
            for (int i = 0; i < decode.channel_count; ++i)
            {
                const char *channelName = decode.channels[i].channel_name;
                if (channelName && ToLowerCopy(channelName) == ToLowerCopy(name))
                {
                    return i;
                }
            }
            return -1;
        }

        static bool ConfigureExrChannel(exr_decode_pipeline_t &decode, int channelIndex, std::vector<float> &plane, uint32_t width, uint32_t height)
        {
            if (channelIndex < 0)
            {
                return false;
            }

            plane.resize(static_cast<size_t>(width) * static_cast<size_t>(height));
            exr_coding_channel_info_t &channel = decode.channels[channelIndex];
            channel.user_data_type = EXR_PIXEL_FLOAT;
            channel.user_bytes_per_element = sizeof(float);
            channel.user_pixel_stride = sizeof(float);
            channel.user_line_stride = static_cast<int32_t>(sizeof(float) * width);
            channel.decode_to_ptr = reinterpret_cast<unsigned char *>(plane.data());
            return true;
        }
#endif

        static uint8_t FloatToByte(float value)
        {
            if (!std::isfinite(value))
            {
                value = 0.0f;
            }

            value = std::clamp(value, 0.0f, 1.0f);
            return static_cast<uint8_t>(value * 255.0f + 0.5f);
        }

        static void DownSample(uint8_t *srcPixels, uint8_t *destPixels, int srcWidth, int srcHeight, int destWidth, int destHeight, int channels)
        {
            // Simple box - filter downsample — good enough for thumbnails and avoids
            // pulling in stb_image_resize as an additional dependency.
            const float xScale = static_cast<float>(srcWidth) / static_cast<float>(destWidth);
            const float yScale = static_cast<float>(srcHeight) / static_cast<float>(destHeight);

            for (int dy = 0; dy < destHeight; ++dy)
            {
                const int srcY0 = static_cast<int>(dy * yScale);
                const int srcY1 = static_cast<int>((dy + 1) * yScale);
                const int clampedSrcY1 = std::min(srcY1, srcHeight - 1);

                for (int dx = 0; dx < destWidth; ++dx)
                {
                    const int srcX0 = static_cast<int>(dx * xScale);
                    const int srcX1 = static_cast<int>((dx + 1) * xScale);
                    const int clampedSrcX1 = std::min(srcX1, srcWidth - 1);

                    uint32_t r = 0, g = 0, b = 0, a = 0, count = 0;
                    for (int sy = srcY0; sy <= clampedSrcY1; ++sy)
                    {
                        for (int sx = srcX0; sx <= clampedSrcX1; ++sx)
                        {
                            const uint8_t *px = srcPixels + (sy * srcWidth + sx) * channels;
                            r += px[0]; g += px[1]; b += px[2]; a += px[3];
                            ++count;
                        }
                    }
                    if (count == 0) count = 1;
                    uint8_t *p = destPixels + (dy * destWidth + dx) * channels;
                    p[0] = static_cast<uint8_t>(r / count);
                    p[1] = static_cast<uint8_t>(g / count);
                    p[2] = static_cast<uint8_t>(b / count);
                    p[3] = static_cast<uint8_t>(a / count);
                }

            }
        }

        IGN_API bool LoadEXRTexture(const std::filesystem::path &filepath, int &outWidth, int &outHeight, nri::Format &outFormat, std::vector<uint8_t> &data);

        // Utility function to flip image buffer vertically
        void FlipImageBuffer(std::vector<uint8_t> &data, int width, int height, int rowPitch);
    }

    enum class TextureStreamingState : uint8_t
    {
        Idle = 0,
        LoadingFromDisk,
        ReadyToUpload,
        Uploading
    };

    class IGN_API Texture : public Asset
    {
    public:
        Texture() = default;
        Texture(TextureCreateInfo createInfo, const std::string &debugName = "Texture Class");
        Texture(const std::vector<uint8_t> &data, TextureCreateInfo createInfo, nri::CommandBuffer *cmd, const std::string &debugName = "Texture Class");
        Texture(const std::filesystem::path &filepath, TextureCreateInfo createInfo, nri::CommandBuffer *cmd, const std::string &debugName = "Texture Class");

        ~Texture() override;

        static Ref<Texture> Create();
        static Ref<Texture> Create(TextureCreateInfo createInfo, const std::string &debugName = "Texture Class");
        static Ref<Texture> Create(const std::vector<uint8_t> &data, TextureCreateInfo createInfo, nri::CommandBuffer *cmd, const std::string &debugName = "Texture Class");
        static Ref<Texture> Create(const std::filesystem::path &filepath, TextureCreateInfo createInfo, nri::CommandBuffer *cmd, const std::string &debugName = "Texture Class");

        static TextureCreateInfo GetDefaultCreateInfo(const AssetMetaData &metadata);
        static std::filesystem::path GetMetaPath(Project *project, const AssetMetaData &metadata);
        static std::filesystem::path GetLegacyMetaPath(Project *project, const AssetMetaData &metadata);
        static bool LoadCreateInfoFile(const std::filesystem::path &filepath, TextureCreateInfo &outCreateInfo);
        static bool SerializeMetaFile(const std::filesystem::path &filepath, AssetHandle handle, const TextureCreateInfo &createInfo);

        void SetData(nri::CommandBuffer *cmd, uint32_t channelCount);
        void SetData(nri::CommandBuffer *cmd, uint32_t rowPitch, uint32_t depthPitch);
        void PrepareUploadData(uint32_t channelCount);
        void PrepareUploadData(uint32_t rowPitch, uint32_t depthPitch);
        bool UploadRawData(const void *data, uint32_t rowPitch, uint32_t slicePitch, uint32_t mipLevel = 0, uint32_t arrayLayer = 0);
        bool UploadCubeMipChain(const std::vector<std::vector<uint8_t>> &subresourceBytes, uint32_t cubeSliceOffset = 0);
        static bool ReadbackTextureSubresource(const Ref<Texture> &texture, uint32_t mipLevel, uint32_t arrayLayer,
            std::vector<uint8_t> &outBytes, uint32_t &outRowPitch, uint32_t &outSlicePitch);

        // Asynchronous GPU upload queue management
        static void SubmitAsyncUpload(Ref<Texture> texture, std::function<void()> onComplete = nullptr);
        static void ProcessAsyncUploads(uint32_t maxUploadsPerFrame = 4, uint64_t maxBytesPerFrame = 16 * 1024 * 1024);
        static void ProcessStreamedPromotions(const std::vector<Ref<Texture>> &textures);
        static void PollCompletedAsyncUploads();
        static bool HasPendingUploads();
        static void ClearPendingUploads();
        static void RetireStagingBuffer(nri::Buffer *buffer);
        static void RetireTexture(nri::Texture *texture);
        static void ClearRetiredStagingBuffers(uint64_t currentFrame, bool forceAll = false);

        bool IsUploadQueued() const { return m_UploadQueued.load(std::memory_order_acquire); }
        bool HasPendingCpuData() const { return !m_Buffer.empty() || m_UploadDataPrepared; }

        TextureCreateInfo GetCreateInfo() const { return m_CreateInfo; }
        void SetCreateInfo(const TextureCreateInfo &ci) { m_CreateInfo = ci; }
        nri::Texture *GetHandle() const { return m_Handle; }
        nri::Descriptor *GetShaderResourceView() const { return m_ShaderResourceView; }
        nri::Descriptor *GetArrayShaderResourceView();
        nri::Descriptor *GetMipShaderResourceView(uint32_t mipLevel);
        nri::Descriptor *GetStorageView(uint32_t mipLevel = 0);
        nri::Descriptor *GetSampler() const { return m_Sampler; }
        nri::Buffer *DetachStagingBuffer() { nri::Buffer *buf = m_StagingBuffer; m_StagingBuffer = nullptr; return buf; }
        uint32_t GetBindlessIndex() const;

        static uint32_t CalculateMaxMipLevels(uint32_t width, uint32_t height, uint32_t depth = 1);

        bool ReadPixelData(void *outPixels, size_t bufferSize, uint32_t x = 0, uint32_t y = 0, uint32_t width = 0, uint32_t height = 0);
        uint32_t ReadPixel(uint32_t x, uint32_t y);

        int GetWidth() const { return m_CreateInfo.width; }
        int GetHeight() const { return m_CreateInfo.height; }
        int GetDepth() const { return m_CreateInfo.depth; }
        uint32_t GetArraySize() const { return m_CreateInfo.arraySize; }
        int GetChannels() const { return 4; }
        int GetMipLevel() const { return m_CreateInfo.mipLevels; }
        nri::Format GetFormat() const { return m_CreateInfo.format; }

        // Mip streaming residency control
        void SetStreamingEnabled(bool enabled) { m_StreamingEnabled = enabled; }
        bool IsStreamingEnabled() const { return m_StreamingEnabled; }
        bool HasDDSBacking() const { return m_HasDDSBacking; }
        bool HasIxTexBacking() const { return m_HasIxTexBacking; }
        bool HasStreamingBacking() const { return m_HasDDSBacking || m_HasIxTexBacking; }
        TextureUsage GetTextureUsage() const { return m_Usage; }
        const std::vector<IxTexMipEntry> &GetIxTexMipTable() const { return m_IxTexMipTable; }
        uint32_t GetHandleBaseMip() const { return m_HandleBaseMip; }
        uint32_t GetResidentMipOffset() const { return m_ResidentMipOffset; }
        uint32_t GetTailMipOffset() const { return m_TailMipOffset; }
        uint32_t GetDesiredMipOffset() const { return m_DesiredMipOffset; }
        void SetDesiredMipOffset(uint32_t mip) { m_DesiredMipOffset = mip; }
        uint64_t GetEstimatedGPUBytes() const { return m_EstimatedGPUBytes; }
        uint64_t CalculateEstimatedGPUBytes(uint32_t residentMipOffset) const;
        struct PendingStreamedPromotion
        {
            nri::Texture *newHandle = nullptr;
            nri::Descriptor *newSRV = nullptr;
            uint32_t targetMip = 0;
        };

        void InitializeStreamingMetadata();
        bool SetResidentMipOffset(uint32_t newMipOffset);
        TextureStreamingState GetStreamingState() const { return m_StreamingState.load(std::memory_order_acquire); }
        uint32_t GetInFlightTargetMip() const { return m_InFlightTargetMip.load(std::memory_order_acquire); }
        bool BeginAsyncMipPromotion(const Ref<Texture> &self, uint32_t targetMip);
        bool CommitPendingStreamedMips(nri::CommandBuffer *cmd, std::vector<nri::Buffer *> *outStagingBuffers = nullptr, PendingStreamedPromotion *outDeferredPromotion = nullptr);
        void ApplyCompletedStreamedPromotion(nri::Texture *newHandle, nri::Descriptor *newSRV, uint32_t targetMip);
        void CancelUploadingState();
        bool DemoteToTail();
        uint64_t GetBufferCapacityBytes() const { return static_cast<uint64_t>(m_Buffer.capacity()); }
        nri::Layout GetCurrentLayout() const { return m_CurrentLayout; }
        nri::AccessBits GetCurrentAccess() const { return m_CurrentAccess; }
        nri::StageBits GetCurrentStages() const { return m_CurrentStages; }

        void SetCurrentState(nri::Layout layout, nri::AccessBits access = nri::AccessBits::NONE, nri::StageBits stages = nri::StageBits::ALL)
        {
            m_CurrentLayout = layout;
            m_CurrentAccess = access;
            m_CurrentStages = stages;
        }

        const std::string &GetDebugName() const { return m_DebugName; }
        const std::filesystem::path &GetFilepath() { return m_Filepath; }

        const std::vector<uint8_t> &GetBuffer() { return m_Buffer; }
        static AssetType GetStaticType() { return AssetType::Texture; }
        virtual AssetType GetAssetType() override { return GetStaticType(); }
        virtual uint64_t GetEstimatedCpuBytes() const override { return static_cast<uint64_t>(m_Buffer.size()); }
        virtual uint64_t GetEstimatedGpuBytes() const override { return m_EstimatedGPUBytes > 0 ? m_EstimatedGPUBytes : (m_Handle ? static_cast<uint64_t>(GetApproxSizeBytes()) : 0); }

        bool operator ==(const Texture &other) const { return m_Handle == other.m_Handle; }

        operator nri::Texture *() const { return m_Handle; }

    private:
        void CreateTextureHandle();
        void EnsureTextureHandle();
        size_t GetApproxSizeBytes() const;

        std::vector<uint8_t> m_Buffer;
        TextureCreateInfo m_CreateInfo;
        std::filesystem::path m_Filepath;
        nri::Texture *m_Handle = nullptr;
        nri::Descriptor *m_ShaderResourceView = nullptr;
        nri::Descriptor *m_ArrayShaderResourceView = nullptr;
        std::vector<nri::Descriptor *> m_MipSRVs;
        std::vector<nri::Descriptor *> m_StorageViews;
        nri::Descriptor *m_Sampler = nullptr;
        nri::Buffer *m_StagingBuffer = nullptr;
        std::string m_DebugName;
        uint32_t m_BindlessIndex = 0xFFFFFFFF;
        bool m_TracyAllocationTracked = false;
        bool m_UploadDataPrepared = false;
        std::atomic<bool> m_UploadQueued{ false };
        std::vector<MipLevelData> m_PreparedMipChain;

        bool m_StreamingEnabled = false;
        bool m_HasDDSBacking = false;
        bool m_HasIxTexBacking = false;
        TextureUsage m_Usage = TextureUsage::DefaultColor;
        std::vector<IxTexMipEntry> m_IxTexMipTable;
        uint32_t m_HandleBaseMip = 0;
        uint32_t m_ResidentMipOffset = 0;
        uint32_t m_TailMipOffset = 0;
        uint32_t m_DesiredMipOffset = 0;
        uint64_t m_EstimatedGPUBytes = 0;
        DDSHeaderInfo m_DDSInfo;
        nri::Texture *m_TailHandle = nullptr;
        nri::Descriptor *m_TailSRV = nullptr;
        std::atomic<TextureStreamingState> m_StreamingState{ TextureStreamingState::Idle };
        std::atomic<uint32_t> m_InFlightTargetMip{ 0 };
        std::mutex m_StreamingMipMutex;
        uint32_t m_PendingStreamTargetMip = 0;
        std::vector<MipLevelData> m_PendingStreamMips;

        nri::AccessBits m_CurrentAccess = nri::AccessBits::SHADER_RESOURCE;
        nri::Layout m_CurrentLayout = nri::Layout::SHADER_RESOURCE;
        nri::StageBits m_CurrentStages = nri::StageBits::ALL;
    };
}

#endif
