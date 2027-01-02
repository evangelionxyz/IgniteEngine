// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_IXTEX_FORMAT_HPP
#define IGN_IXTEX_FORMAT_HPP

#include "ignite/core/base.hpp"
#include "ignite/core/asset_header.hpp"
#include "ignite/graphics/mip_generator.hpp"

#include <NRI.h>

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace ignite
{
    constexpr uint16_t kIxTexFormatVersion = 1;
    constexpr uint32_t kIxTexEditorFooterMagic = 0x54465849u; // "IXFT" little-endian
    constexpr uint32_t kIxTexEditorFooterVersion = 1;

    enum class TextureUsage : uint8_t
    {
        DefaultColor = 0, // BaseColor / Emissive (sRGB -> BC1_RGBA_SRGB or BC7_RGBA_SRGB)
        ColorAlpha   = 1, // BaseColor with alpha/foliage (sRGB -> BC7_RGBA_SRGB)
        NormalMap    = 2, // Tangent-space normal (Linear -> BC5_RG_UNORM)
        MaskLinear   = 3, // Single-channel Roughness/Metallic/AO (Linear -> BC4_R_UNORM)
        ORMPacked    = 4, // Packed Occlusion/Roughness/Metallic (Linear -> BC7_RGBA_UNORM)
        HDR          = 5, // Skybox / EXR / HDR (Linear -> RGBA16_SFLOAT)
        UI2D         = 6, // Crisp UI / LUT / pixel-art (Uncompressed RGBA8_UNORM / SRGB)
    };

    enum class TextureCompressionQuality : uint8_t
    {
        Fast   = 0,
        Normal = 1,
        High   = 2,
    };

    struct TextureCompressionOptions
    {
        TextureCompressionQuality quality = TextureCompressionQuality::Normal;
        bool sRGB = true;
        bool flip = false;
        bool generateMips = true;
        uint32_t maxDimension = 0; // 0 = keep source dimensions
        nri::AddressMode addressU = nri::AddressMode::REPEAT;
        nri::AddressMode addressV = nri::AddressMode::REPEAT;
        nri::AddressMode addressW = nri::AddressMode::REPEAT;
        bool filterLinear = true;
        std::string sourcePath; // Optional UTF-8 source path recorded in editor footer
    };

#pragma pack(push, 1)
    struct IxTexMetadataHeader
    {
        uint32_t width;              // 0x00
        uint32_t height;             // 0x04
        uint32_t depth;              // 0x08
        uint16_t mipCount;           // 0x0C
        uint16_t arraySize;          // 0x0E
        uint32_t nriFormat;          // 0x10: static_cast<uint32_t>(nri::Format)
        uint8_t  dimension;          // 0x14: static_cast<uint8_t>(nri::TextureType)
        uint8_t  usage;              // 0x15: static_cast<uint8_t>(TextureUsage)
        uint8_t  addressU;           // 0x16: static_cast<uint8_t>(nri::AddressMode)
        uint8_t  addressV;           // 0x17: static_cast<uint8_t>(nri::AddressMode)
        uint8_t  addressW;           // 0x18: static_cast<uint8_t>(nri::AddressMode)
        uint8_t  filterLinear;       // 0x19: 1 = linear, 0 = nearest
        uint8_t  isCubeMap;          // 0x1A: 1 = cubemap
        uint8_t  isSRGB;             // 0x1B: 1 = sRGB
        uint16_t tailMipOffset;      // 0x1C: First mip index in TailMipBlob (<= 64x64)
        uint16_t blockSizeBytes;     // 0x1E: 0 = uncompressed, 8 = BC1/BC4, 16 = BC3/BC5/BC7
        uint64_t tailBlobOffset;     // 0x20: File offset of TailMipBlob
        uint32_t tailBlobSize;       // 0x28: Byte size of TailMipBlob
        uint32_t editorFooterOffset; // 0x2C: 0 if stripped (cooked/packaged build)
        uint32_t editorFooterSize;   // 0x30: 0 if stripped
        uint32_t reserved[3];        // 0x34: Must be 0
    };
#pragma pack(pop)
    static_assert(sizeof(IxTexMetadataHeader) == 64, "IxTexMetadataHeader must be exactly 64 bytes");

    enum IxTexMipFlags : uint32_t
    {
        IXTEX_MIP_FLAG_NONE = 0,
        IXTEX_MIP_FLAG_TAIL = 1u << 0,
    };

#pragma pack(push, 1)
    struct IxTexMipEntry
    {
        uint16_t width;      // 0x00
        uint16_t height;     // 0x02
        uint32_t rowPitch;   // 0x04
        uint32_t slicePitch; // 0x08
        uint32_t flags;      // 0x0C: IxTexMipFlags
        uint64_t fileOffset; // 0x10: Absolute file offset to mip bytes
        uint32_t diskSize;   // 0x18: Stored byte count on disk
        uint32_t rawSize;    // 0x1C: Uncompressed/expected byte count
    };
#pragma pack(pop)
    static_assert(sizeof(IxTexMipEntry) == 32, "IxTexMipEntry must be exactly 32 bytes");

    struct IxTexEditorFooter
    {
        std::string sourcePath;
        uint64_t sourceHash = 0; // FNV-1a 64-bit hash of source bytes
        TextureUsage usage = TextureUsage::DefaultColor;
        TextureCompressionQuality quality = TextureCompressionQuality::Normal;
        uint8_t isSRGB = 1;
        uint8_t flip = 0;
        uint32_t maxDim = 0;
    };

    class IGN_API IxTexIO
    {
    public:
        static uint16_t ComputeTailMipOffset(uint32_t width, uint32_t height, uint32_t mipCount, uint32_t arraySize = 1, bool isCubeMap = false);
        static uint16_t GetFormatBlockSizeBytes(nri::Format format);
        static TextureUsage InferUsageFromSlotName(const std::string &slotOrFilename);

        static uint64_t ComputeFNV1a64(const void *data, size_t size);
        static uint32_t ComputeCRC32(const void *data, size_t size);

        // Writes full .ixtex file with streaming-first layout:
        // [IgniteAssetHeader 64B][IxTexMetadataHeader 64B][IxTexMipEntry[N] 32B each][TailMipBlob][HighResBlob][Optional EditorFooter]
        // `mips` must be ordered [layer0 mip0..M-1, layer1 mip0..M-1, ...].
        static bool WriteFile(
            const std::filesystem::path &outPath,
            const IgniteAssetHeader &baseHeader,
            const IxTexMetadataHeader &meta,
            const std::vector<MipLevelData> &mips,
            const IxTexEditorFooter *editorFooter = nullptr,
            std::string *outError = nullptr);

        // Single sequential read from offset 0 through tailBlobOffset + tailBlobSize.
        // Never reads HighResBlob.
        static bool ReadHeaderAndTail(
            const std::filesystem::path &path,
            IgniteAssetHeader &outHeader,
            IxTexMetadataHeader &outMeta,
            std::vector<IxTexMipEntry> &outMipTable,
            std::vector<MipLevelData> &outTailMips,
            std::string *outError = nullptr);

        static bool ReadHeaderAndTailFromMemory(
            const uint8_t *data,
            size_t size,
            IgniteAssetHeader &outHeader,
            IxTexMetadataHeader &outMeta,
            std::vector<IxTexMipEntry> &outMipTable,
            std::vector<MipLevelData> &outTailMips,
            std::string *outError = nullptr);

        // O(1) seek+read for each requested mip in [startMip, startMip + mipCount).
        static bool ReadMipRange(
            const std::filesystem::path &path,
            const std::vector<IxTexMipEntry> &mipTable,
            uint32_t startMip,
            uint32_t mipCount,
            std::vector<MipLevelData> &outMips,
            std::string *outError = nullptr);

        static bool ReadEditorFooter(
            const std::filesystem::path &path,
            IxTexEditorFooter &outFooter,
            std::string *outError = nullptr);

        static bool ReadEditorFooterFromMemory(
            const uint8_t *data,
            size_t size,
            IxTexEditorFooter &outFooter,
            std::string *outError = nullptr);

        static bool StripEditorFooterInMemory(
            std::vector<uint8_t> &ixtexBytes,
            std::string *outError = nullptr);

        static bool ReimportFromEditorFooter(
            const std::filesystem::path &ixtexPath,
            const TextureCompressionOptions *overrideOpts = nullptr,
            std::string *outError = nullptr);
    };
}

#endif
