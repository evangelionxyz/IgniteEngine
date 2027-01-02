// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_CORE_ASSET_HEADER_HPP
#define IGN_CORE_ASSET_HEADER_HPP

#include "ignite/core/base.hpp"
#include "ignite/core/asset_types.hpp"

#include <stdint.h>
#include <stddef.h>
#include <string.h>

#ifdef __cplusplus
#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#endif

#ifdef __cplusplus
extern "C" {
#endif

static const char kIgniteAssetFileMagic[4] = { 'I', 'G', 'N', 'A' };
static const char kIgniteAssetRegistryTypeMagic[4] = { 'I', 'R', 'E', 'G' };

enum IgniteAssetHeaderFlags
#ifdef __cplusplus
    : uint32_t
#endif
{
    IGN_ASSET_FLAG_NONE            = 0,
    IGN_ASSET_FLAG_ZLIB_COMPRESSED = 1u << 0, // Main payload is Zlib-compressed
    IGN_ASSET_FLAG_CBOR_PAYLOAD    = 1u << 1, // Main payload is CBOR-encoded (structured JSON-equivalent)
    IGN_ASSET_FLAG_HAS_EDITOR_META = 1u << 2, // Trailing editor-only footer (source path, import hash)
    IGN_ASSET_FLAG_STREAMING_MIPS  = 1u << 3, // Asset supports partial/offset-based streaming (.ixtex)
};

#pragma pack(push, 1)
struct IgniteAssetHeader
{
    char     fileMagic[4];       // 0x00: Always "IGNA" (distinguishes binary from JSON '{')
    char     typeMagic[4];       // 0x04: Canonical 4CC per asset type
    uint16_t formatVersion;      // 0x08: Per-asset-type schema version (starts at 1)
    uint16_t headerSize;         // 0x0A: sizeof(IgniteAssetHeader) == 64
    uint32_t flags;              // 0x0C: IgniteAssetHeaderFlags bitmask
    uint64_t assetHandle;        // 0x10: Baked AssetHandle (ignite::UUID)
    uint32_t assetType;          // 0x18: static_cast<uint32_t>(ignite::AssetType)
    uint32_t engineVersion;      // 0x1C: Packed (major << 16) | (minor << 8) | patch
    uint64_t payloadOffset;      // 0x20: Byte offset to main payload (>= 64)
    uint64_t payloadSize;        // 0x28: Stored payload size in bytes
    uint64_t uncompressedSize;   // 0x30: Uncompressed payload size (== payloadSize if uncompressed)
    uint32_t payloadChecksum;    // 0x38: CRC32 of stored payload (0 = unchecked)
    uint32_t reserved;           // 0x3C: Reserved (must be 0)
};
#pragma pack(pop)

#ifdef __cplusplus
} // extern "C"
#endif

#ifdef __cplusplus
static_assert(sizeof(IgniteAssetHeader) == 64, "IgniteAssetHeader must be exactly 64 bytes");
static_assert(offsetof(IgniteAssetHeader, fileMagic) == 0x00);
static_assert(offsetof(IgniteAssetHeader, typeMagic) == 0x04);
static_assert(offsetof(IgniteAssetHeader, formatVersion) == 0x08);
static_assert(offsetof(IgniteAssetHeader, headerSize) == 0x0A);
static_assert(offsetof(IgniteAssetHeader, flags) == 0x0C);
static_assert(offsetof(IgniteAssetHeader, assetHandle) == 0x10);
static_assert(offsetof(IgniteAssetHeader, assetType) == 0x18);
static_assert(offsetof(IgniteAssetHeader, engineVersion) == 0x1C);
static_assert(offsetof(IgniteAssetHeader, payloadOffset) == 0x20);
static_assert(offsetof(IgniteAssetHeader, payloadSize) == 0x28);
static_assert(offsetof(IgniteAssetHeader, uncompressedSize) == 0x30);
static_assert(offsetof(IgniteAssetHeader, payloadChecksum) == 0x38);
static_assert(offsetof(IgniteAssetHeader, reserved) == 0x3C);

namespace ignite
{
    using ::IgniteAssetHeader;
    using ::IgniteAssetHeaderFlags;
    using ::kIgniteAssetFileMagic;
    using ::kIgniteAssetRegistryTypeMagic;

    constexpr uint32_t PackEngineVersion(uint8_t major, uint8_t minor, uint8_t patch) noexcept
    {
        return (static_cast<uint32_t>(major) << 16)
             | (static_cast<uint32_t>(minor) << 8)
             |  static_cast<uint32_t>(patch);
    }

    inline constexpr uint32_t kIgniteEnginePackedVersion = PackEngineVersion(
        static_cast<uint8_t>(IGN_VERSION_MAJOR(IGN_ENGINE_VERSION)),
        static_cast<uint8_t>(IGN_VERSION_MINOR(IGN_ENGINE_VERSION)),
        static_cast<uint8_t>(IGN_VERSION_PATCH(IGN_ENGINE_VERSION)));

    constexpr const char *GetAssetTypeMagic(ignite::AssetType type) noexcept
    {
        switch (type)
        {
            case ignite::AssetType::Texture:              return "ITEX";
            case ignite::AssetType::TextureCube:          return "ITEX";
            case ignite::AssetType::StaticMesh:           return "MESH";
            case ignite::AssetType::SkeletalMesh:         return "SKMS";
            case ignite::AssetType::Skeleton:             return "SKEL";
            case ignite::AssetType::SkeletalAnimation:    return "ANIM";
            case ignite::AssetType::Terrain:              return "TERR";
            case ignite::AssetType::Material:             return "IMAT";
            case ignite::AssetType::Material2D:           return "MT2D";
            case ignite::AssetType::Scene:                return "SCEN";
            case ignite::AssetType::World:                return "WRLD";
            case ignite::AssetType::Prefab:               return "PREF";
            case ignite::AssetType::Environment:          return "IENV";
            case ignite::AssetType::Widget:               return "WDGT";
            case ignite::AssetType::SpriteSheet:          return "ISPR";
            case ignite::AssetType::Animation2D:          return "AN2D";
            case ignite::AssetType::Anim2D:               return "AN2D";
            case ignite::AssetType::AnimatorController:   return "AC3D";
            case ignite::AssetType::AnimatorController2D: return "AC2D";
            case ignite::AssetType::AnimationMontage:     return "MONT";
            case ignite::AssetType::BlendSpace:           return "BLND";
            case ignite::AssetType::LocomotionController: return "LOCO";
            case ignite::AssetType::SoundCue:             return "ICUE";
            case ignite::AssetType::AudioMixer:           return "IMIX";
            case ignite::AssetType::SurfaceAudioTable:    return "ISRF";
            case ignite::AssetType::VfxEffect:            return "IVFX";
            case ignite::AssetType::ScriptableObject:     return "IXSO";
            case ignite::AssetType::InputMapping:         return "INPT";
            case ignite::AssetType::InputAction:          return "IACT";
            case ignite::AssetType::InputMappingContext:  return "ICTX";
            default:                                      return "IGNA";
        }
    }

    namespace detail
    {
        constexpr std::array<uint32_t, 256> MakeCRC32Table() noexcept
        {
            std::array<uint32_t, 256> table{};
            for (uint32_t i = 0; i < 256; ++i)
            {
                uint32_t c = i;
                for (int bit = 0; bit < 8; ++bit)
                {
                    if ((c & 1u) != 0u)
                        c = 0xEDB88320u ^ (c >> 1);
                    else
                        c >>= 1;
                }
                table[i] = c;
            }
            return table;
        }

        inline constexpr std::array<uint32_t, 256> kCRC32Table = MakeCRC32Table();
    }

    // Inline IEEE 802.3 CRC32 (no Zlib dependency)
    inline uint32_t ComputeCRC32(const void *data, size_t size) noexcept
    {
        if (data == nullptr || size == 0)
            return 0u;

        const auto *bytes = static_cast<const uint8_t *>(data);
        uint32_t crc = 0xFFFFFFFFu;
        for (size_t i = 0; i < size; ++i)
        {
            crc = detail::kCRC32Table[(crc ^ bytes[i]) & 0xFFu] ^ (crc >> 8);
        }
        return crc ^ 0xFFFFFFFFu;
    }

    inline IgniteAssetHeader MakeAssetHeader(
        ignite::AssetType type,
        ignite::AssetHandle handle,
        uint16_t formatVersion = 1,
        uint32_t flags = IGN_ASSET_FLAG_NONE) noexcept
    {
        IgniteAssetHeader hdr{};
        std::memcpy(hdr.fileMagic, kIgniteAssetFileMagic, 4);
        std::memcpy(hdr.typeMagic, GetAssetTypeMagic(type), 4);
        hdr.formatVersion = formatVersion;
        hdr.headerSize = static_cast<uint16_t>(sizeof(IgniteAssetHeader));
        hdr.flags = flags;
        hdr.assetHandle = static_cast<uint64_t>(handle);
        hdr.assetType = static_cast<uint32_t>(type);
        hdr.engineVersion = kIgniteEnginePackedVersion;
        hdr.payloadOffset = sizeof(IgniteAssetHeader);
        hdr.payloadSize = 0;
        hdr.uncompressedSize = 0;
        hdr.payloadChecksum = 0;
        hdr.reserved = 0;
        return hdr;
    }

    inline bool ValidateAssetHeaderWithMagic(
        const IgniteAssetHeader &hdr,
        const char expectedMagic[4],
        std::string *outError = nullptr)
    {
        if (std::memcmp(hdr.fileMagic, kIgniteAssetFileMagic, 4) != 0)
        {
            if (outError) *outError = "Invalid fileMagic (expected 'IGNA')";
            return false;
        }
        if (hdr.headerSize != sizeof(IgniteAssetHeader))
        {
            if (outError) *outError = "Invalid headerSize (expected 64 bytes)";
            return false;
        }
        if (hdr.formatVersion == 0)
        {
            if (outError) *outError = "Invalid formatVersion (must be >= 1)";
            return false;
        }
        if (hdr.payloadOffset < sizeof(IgniteAssetHeader))
        {
            if (outError) *outError = "Invalid payloadOffset (must be >= 64)";
            return false;
        }
        if (hdr.reserved != 0)
        {
            if (outError) *outError = "Invalid reserved field (must be 0)";
            return false;
        }
        if ((hdr.flags & IGN_ASSET_FLAG_ZLIB_COMPRESSED) == 0
            && hdr.uncompressedSize != 0
            && hdr.uncompressedSize != hdr.payloadSize)
        {
            if (outError) *outError = "Uncompressed payload size mismatch";
            return false;
        }

        if (expectedMagic != nullptr && std::memcmp(hdr.typeMagic, expectedMagic, 4) != 0)
        {
            if (outError)
            {
                *outError = "Unexpected typeMagic (expected '"
                    + std::string(expectedMagic, 4)
                    + "', got '"
                    + std::string(hdr.typeMagic, 4)
                    + "')";
            }
            return false;
        }

        return true;
    }

    inline bool ValidateAssetHeader(
        const IgniteAssetHeader &hdr,
        ignite::AssetType expectedType,
        std::string *outError = nullptr)
    {
        // Auto / Invalid validate the IGNA envelope only (accepts any typeMagic including "IREG").
        if (expectedType == ignite::AssetType::Auto || expectedType == ignite::AssetType::Invalid)
        {
            return ValidateAssetHeaderWithMagic(hdr, nullptr, outError);
        }

        const char *expectedMagic = GetAssetTypeMagic(expectedType);
        if (!ValidateAssetHeaderWithMagic(hdr, expectedMagic, outError))
        {
            return false;
        }

        const bool isTextureFamily =
            (expectedType == ignite::AssetType::Texture || expectedType == ignite::AssetType::TextureCube)
            && (hdr.assetType == static_cast<uint32_t>(ignite::AssetType::Texture)
                || hdr.assetType == static_cast<uint32_t>(ignite::AssetType::TextureCube));

        if (!isTextureFamily && hdr.assetType != static_cast<uint32_t>(expectedType))
        {
            if (outError)
            {
                *outError = "Unexpected assetType (expected "
                    + std::to_string(static_cast<uint32_t>(expectedType))
                    + ", got "
                    + std::to_string(hdr.assetType)
                    + ")";
            }
            return false;
        }

        return true;
    }

    inline bool IsIgniteBinaryBuffer(const void *data, size_t size) noexcept
    {
        return data != nullptr
            && size >= 4
            && std::memcmp(data, kIgniteAssetFileMagic, 4) == 0;
    }

    inline bool IsIgniteBinaryFile(const std::filesystem::path &path)
    {
        std::ifstream file(path, std::ios::binary);
        if (!file.is_open())
            return false;

        char magic[4]{};
        file.read(magic, 4);
        return file.gcount() == 4 && std::memcmp(magic, kIgniteAssetFileMagic, 4) == 0;
    }

    inline bool PeekAssetHeader(const std::filesystem::path &path, IgniteAssetHeader &outHeader)
    {
        std::ifstream file(path, std::ios::binary);
        if (!file.is_open())
            return false;

        IgniteAssetHeader hdr{};
        file.read(reinterpret_cast<char *>(&hdr), static_cast<std::streamsize>(sizeof(IgniteAssetHeader)));
        if (file.gcount() != static_cast<std::streamsize>(sizeof(IgniteAssetHeader)))
            return false;

        if (std::memcmp(hdr.fileMagic, kIgniteAssetFileMagic, 4) != 0)
            return false;

        outHeader = hdr;
        return true;
    }
}
#endif // __cplusplus

#endif // IGN_CORE_ASSET_HEADER_HPP
