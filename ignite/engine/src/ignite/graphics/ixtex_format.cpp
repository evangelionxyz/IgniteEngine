// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"
#include "ixtex_format.hpp"
#include "texture_compressor.hpp"

#include "ignite/core/logger.hpp"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <fstream>

namespace ignite
{
    namespace
    {
        std::string ToLowerAscii(std::string value)
        {
            std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c)
            {
                return static_cast<char>(std::tolower(c));
            });
            return value;
        }

        template <typename T>
        void AppendPod(std::vector<uint8_t> &dst, const T &value)
        {
            const auto *ptr = reinterpret_cast<const uint8_t *>(&value);
            dst.insert(dst.end(), ptr, ptr + sizeof(T));
        }

        template <typename T>
        bool ReadPod(const uint8_t *base, size_t size, size_t &offset, T &outValue)
        {
            if (offset + sizeof(T) > size)
                return false;
            std::memcpy(&outValue, base + offset, sizeof(T));
            offset += sizeof(T);
            return true;
        }

        std::vector<uint8_t> SerializeEditorFooter(const IxTexEditorFooter &footer)
        {
            std::vector<uint8_t> out;
            out.reserve(32 + footer.sourcePath.size());
            const uint32_t magic = kIxTexEditorFooterMagic;
            const uint32_t version = kIxTexEditorFooterVersion;
            const uint8_t usage = static_cast<uint8_t>(footer.usage);
            const uint8_t quality = static_cast<uint8_t>(footer.quality);
            const uint32_t pathLen = static_cast<uint32_t>(footer.sourcePath.size());

            AppendPod(out, magic);
            AppendPod(out, version);
            AppendPod(out, footer.sourceHash);
            AppendPod(out, usage);
            AppendPod(out, quality);
            AppendPod(out, footer.isSRGB);
            AppendPod(out, footer.flip);
            AppendPod(out, footer.maxDim);
            AppendPod(out, pathLen);
            if (pathLen > 0)
            {
                out.insert(out.end(), footer.sourcePath.begin(), footer.sourcePath.end());
            }
            return out;
        }

        bool DeserializeEditorFooter(const uint8_t *data, size_t size, IxTexEditorFooter &outFooter, std::string *outError)
        {
            outFooter = {};
            size_t offset = 0;
            uint32_t magic = 0;
            uint32_t version = 0;
            uint8_t usage = 0;
            uint8_t quality = 0;
            uint32_t pathLen = 0;

            if (!ReadPod(data, size, offset, magic) ||
                !ReadPod(data, size, offset, version) ||
                !ReadPod(data, size, offset, outFooter.sourceHash) ||
                !ReadPod(data, size, offset, usage) ||
                !ReadPod(data, size, offset, quality) ||
                !ReadPod(data, size, offset, outFooter.isSRGB) ||
                !ReadPod(data, size, offset, outFooter.flip) ||
                !ReadPod(data, size, offset, outFooter.maxDim) ||
                !ReadPod(data, size, offset, pathLen))
            {
                if (outError) *outError = "Truncated IxTex editor footer";
                return false;
            }

            if (magic != kIxTexEditorFooterMagic || version != kIxTexEditorFooterVersion)
            {
                if (outError) *outError = "Invalid IxTex editor footer magic or version";
                return false;
            }

            if (offset + pathLen > size)
            {
                if (outError) *outError = "Truncated IxTex editor footer sourcePath";
                return false;
            }

            outFooter.usage = static_cast<TextureUsage>(usage);
            outFooter.quality = static_cast<TextureCompressionQuality>(quality);
            if (pathLen > 0)
            {
                outFooter.sourcePath.assign(reinterpret_cast<const char *>(data + offset), pathLen);
            }
            return true;
        }

        bool ValidateMetaBasic(const IxTexMetadataHeader &meta, std::string *outError)
        {
            if (meta.width == 0 || meta.height == 0 || meta.mipCount == 0 || meta.arraySize == 0)
            {
                if (outError) *outError = "Invalid IxTexMetadataHeader dimensions/mipCount/arraySize";
                return false;
            }
            if (meta.tailMipOffset >= meta.mipCount)
            {
                if (outError) *outError = "Invalid IxTexMetadataHeader tailMipOffset";
                return false;
            }
            const uint64_t expectedTailOffset =
                sizeof(IgniteAssetHeader) + sizeof(IxTexMetadataHeader) +
                static_cast<uint64_t>(meta.mipCount) * static_cast<uint64_t>(meta.arraySize) * sizeof(IxTexMipEntry);
            if (meta.tailBlobOffset != expectedTailOffset)
            {
                if (outError) *outError = "Invalid IxTexMetadataHeader tailBlobOffset";
                return false;
            }
            return true;
        }
    }

    uint16_t IxTexIO::ComputeTailMipOffset(uint32_t width, uint32_t height, uint32_t mipCount, uint32_t arraySize, bool isCubeMap)
    {
        if (isCubeMap || arraySize != 1 || mipCount < 4 || width < 256 || height < 256)
            return 0;

        uint32_t mip = 0;
        while (mip + 1u < mipCount)
        {
            const uint32_t mw = std::max(1u, width >> mip);
            const uint32_t mh = std::max(1u, height >> mip);
            if (std::max(mw, mh) <= 64u)
                break;
            ++mip;
        }
        return static_cast<uint16_t>(mip);
    }

    uint16_t IxTexIO::GetFormatBlockSizeBytes(nri::Format format)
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

    TextureUsage IxTexIO::InferUsageFromSlotName(const std::string &slotOrFilename)
    {
        const std::string s = ToLowerAscii(slotOrFilename);
        if (s.empty())
            return TextureUsage::DefaultColor;

        if (s.ends_with(".exr") || s.ends_with(".hdr") ||
            s.find("skybox") != std::string::npos ||
            s.find("envmap") != std::string::npos ||
            s.find("environment") != std::string::npos)
        {
            return TextureUsage::HDR;
        }

        if (s.find("normal") != std::string::npos ||
            s.find("_nrm") != std::string::npos ||
            s.find("_nor") != std::string::npos ||
            s.find("bump") != std::string::npos ||
            s.ends_with("_n"))
        {
            return TextureUsage::NormalMap;
        }

        if (s.find("metallicroughness") != std::string::npos ||
            s.find("metalrough") != std::string::npos ||
            s.find("roughnessmetallic") != std::string::npos ||
            s.find("_orm") != std::string::npos ||
            s.find("_arm") != std::string::npos ||
            s.find("_mra") != std::string::npos)
        {
            return TextureUsage::ORMPacked;
        }

        if (s.find("roughness") != std::string::npos ||
            s.find("metallic") != std::string::npos ||
            s.find("metalness") != std::string::npos ||
            s.find("occlusion") != std::string::npos ||
            s.find("_ao") != std::string::npos ||
            s.find("mask") != std::string::npos ||
            s.find("height") != std::string::npos ||
            s.find("displace") != std::string::npos)
        {
            return TextureUsage::MaskLinear;
        }

        if (s.find("ui2d") != std::string::npos ||
            s.find("lut") != std::string::npos ||
            s.find("icon") != std::string::npos)
        {
            return TextureUsage::UI2D;
        }

        return TextureUsage::DefaultColor;
    }

    uint64_t IxTexIO::ComputeFNV1a64(const void *data, size_t size)
    {
        uint64_t hash = 14695981039346656037ull;
        if (!data || size == 0)
            return hash;
        const auto *bytes = static_cast<const uint8_t *>(data);
        for (size_t i = 0; i < size; ++i)
        {
            hash ^= static_cast<uint64_t>(bytes[i]);
            hash *= 1099511628211ull;
        }
        return hash;
    }

    uint32_t IxTexIO::ComputeCRC32(const void *data, size_t size)
    {
        return ignite::ComputeCRC32(data, size);
    }

    bool IxTexIO::WriteFile(
        const std::filesystem::path &outPath,
        const IgniteAssetHeader &baseHeader,
        const IxTexMetadataHeader &inMeta,
        const std::vector<MipLevelData> &mips,
        const IxTexEditorFooter *editorFooter,
        std::string *outError)
    {
        if (outPath.empty())
        {
            if (outError) *outError = "Output path is empty";
            return false;
        }

        const uint32_t mipCount = std::max<uint32_t>(1u, inMeta.mipCount);
        const uint32_t arraySize = std::max<uint32_t>(1u, inMeta.arraySize);
        const size_t expectedSubresources = static_cast<size_t>(mipCount) * static_cast<size_t>(arraySize);
        if (mips.size() != expectedSubresources)
        {
            if (outError) *outError = "Mip vector size does not match mipCount * arraySize";
            return false;
        }

        IxTexMetadataHeader meta = inMeta;
        meta.mipCount = static_cast<uint16_t>(mipCount);
        meta.arraySize = static_cast<uint16_t>(arraySize);
        if (meta.depth == 0) meta.depth = 1;
        if (meta.tailMipOffset >= meta.mipCount)
            meta.tailMipOffset = 0;
        std::memset(meta.reserved, 0, sizeof(meta.reserved));

        const size_t mipTableBytes = expectedSubresources * sizeof(IxTexMipEntry);
        const uint64_t tailBlobOffset = sizeof(IgniteAssetHeader) + sizeof(IxTexMetadataHeader) + mipTableBytes;

        std::vector<IxTexMipEntry> mipTable(expectedSubresources);
        std::vector<uint8_t> tailBlob;
        std::vector<uint8_t> highResBlob;

        // 1. Pack TailMipBlob: [tailMipOffset .. mipCount - 1]
        for (uint32_t layer = 0; layer < arraySize; ++layer)
        {
            for (uint32_t mip = meta.tailMipOffset; mip < mipCount; ++mip)
            {
                const size_t idx = static_cast<size_t>(layer) * mipCount + mip;
                const MipLevelData &src = mips[idx];
                const uint32_t byteSize = static_cast<uint32_t>(src.data.size());

                IxTexMipEntry &entry = mipTable[idx];
                entry.width = static_cast<uint16_t>(std::min<uint32_t>(src.width, 65535u));
                entry.height = static_cast<uint16_t>(std::min<uint32_t>(src.height, 65535u));
                entry.rowPitch = src.rowPitch;
                entry.slicePitch = src.slicePitch > 0 ? src.slicePitch : byteSize;
                entry.flags = IXTEX_MIP_FLAG_TAIL;
                entry.fileOffset = tailBlobOffset + tailBlob.size();
                entry.diskSize = byteSize;
                entry.rawSize = byteSize;

                tailBlob.insert(tailBlob.end(), src.data.begin(), src.data.end());
            }
        }

        // 2. Pack HighResBlob: [0 .. tailMipOffset - 1]
        const uint64_t highResBlobOffset = tailBlobOffset + tailBlob.size();
        for (uint32_t layer = 0; layer < arraySize; ++layer)
        {
            for (uint32_t mip = 0; mip < meta.tailMipOffset; ++mip)
            {
                const size_t idx = static_cast<size_t>(layer) * mipCount + mip;
                const MipLevelData &src = mips[idx];
                const uint32_t byteSize = static_cast<uint32_t>(src.data.size());

                IxTexMipEntry &entry = mipTable[idx];
                entry.width = static_cast<uint16_t>(std::min<uint32_t>(src.width, 65535u));
                entry.height = static_cast<uint16_t>(std::min<uint32_t>(src.height, 65535u));
                entry.rowPitch = src.rowPitch;
                entry.slicePitch = src.slicePitch > 0 ? src.slicePitch : byteSize;
                entry.flags = IXTEX_MIP_FLAG_NONE;
                entry.fileOffset = highResBlobOffset + highResBlob.size();
                entry.diskSize = byteSize;
                entry.rawSize = byteSize;

                highResBlob.insert(highResBlob.end(), src.data.begin(), src.data.end());
            }
        }

        meta.tailBlobOffset = tailBlobOffset;
        meta.tailBlobSize = static_cast<uint32_t>(tailBlob.size());

        std::vector<uint8_t> footerBytes;
        const uint64_t runtimePayloadSize = sizeof(IxTexMetadataHeader) + mipTableBytes + tailBlob.size() + highResBlob.size();
        if (editorFooter)
        {
            footerBytes = SerializeEditorFooter(*editorFooter);
            meta.editorFooterOffset = static_cast<uint32_t>(sizeof(IgniteAssetHeader) + runtimePayloadSize);
            meta.editorFooterSize = static_cast<uint32_t>(footerBytes.size());
        }
        else
        {
            meta.editorFooterOffset = 0;
            meta.editorFooterSize = 0;
        }

        // Build contiguous runtime payload to compute CRC32 accurately
        std::vector<uint8_t> payload;
        payload.reserve(runtimePayloadSize);
        const auto *metaPtr = reinterpret_cast<const uint8_t *>(&meta);
        payload.insert(payload.end(), metaPtr, metaPtr + sizeof(IxTexMetadataHeader));
        const auto *tablePtr = reinterpret_cast<const uint8_t *>(mipTable.data());
        payload.insert(payload.end(), tablePtr, tablePtr + mipTableBytes);
        payload.insert(payload.end(), tailBlob.begin(), tailBlob.end());
        payload.insert(payload.end(), highResBlob.begin(), highResBlob.end());

        IgniteAssetHeader hdr = baseHeader;
        if (std::memcmp(hdr.fileMagic, kIgniteAssetFileMagic, 4) != 0)
        {
            hdr = MakeAssetHeader(meta.isCubeMap ? AssetType::TextureCube : AssetType::Texture, AssetHandle(baseHeader.assetHandle), kIxTexFormatVersion);
        }
        std::memcpy(hdr.typeMagic, "ITEX", 4);
        hdr.formatVersion = kIxTexFormatVersion;
        hdr.headerSize = static_cast<uint16_t>(sizeof(IgniteAssetHeader));
        hdr.flags &= ~(IGN_ASSET_FLAG_ZLIB_COMPRESSED | IGN_ASSET_FLAG_CBOR_PAYLOAD | IGN_ASSET_FLAG_STREAMING_MIPS | IGN_ASSET_FLAG_HAS_EDITOR_META);
        if (meta.tailMipOffset > 0)
            hdr.flags |= IGN_ASSET_FLAG_STREAMING_MIPS;
        if (!footerBytes.empty())
            hdr.flags |= IGN_ASSET_FLAG_HAS_EDITOR_META;
        hdr.payloadOffset = sizeof(IgniteAssetHeader);
        hdr.payloadSize = runtimePayloadSize;
        hdr.uncompressedSize = runtimePayloadSize;
        hdr.payloadChecksum = ignite::ComputeCRC32(payload.data(), payload.size());
        hdr.reserved = 0;

        std::error_code ec;
        if (outPath.has_parent_path())
            std::filesystem::create_directories(outPath.parent_path(), ec);

        std::ofstream out(outPath, std::ios::binary | std::ios::trunc);
        if (!out.is_open())
        {
            if (outError) *outError = "Failed to open output .ixtex file for writing: " + outPath.generic_string();
            return false;
        }

        out.write(reinterpret_cast<const char *>(&hdr), static_cast<std::streamsize>(sizeof(IgniteAssetHeader)));
        out.write(reinterpret_cast<const char *>(payload.data()), static_cast<std::streamsize>(payload.size()));
        if (!footerBytes.empty())
        {
            out.write(reinterpret_cast<const char *>(footerBytes.data()), static_cast<std::streamsize>(footerBytes.size()));
        }
        out.flush();
        if (!out.good())
        {
            if (outError) *outError = "I/O error writing .ixtex file: " + outPath.generic_string();
            return false;
        }
        return true;
    }

    bool IxTexIO::ReadHeaderAndTail(
        const std::filesystem::path &path,
        IgniteAssetHeader &outHeader,
        IxTexMetadataHeader &outMeta,
        std::vector<IxTexMipEntry> &outMipTable,
        std::vector<MipLevelData> &outTailMips,
        std::string *outError)
    {
        outHeader = {};
        outMeta = {};
        outMipTable.clear();
        outTailMips.clear();

        std::ifstream file(path, std::ios::binary);
        if (!file.is_open())
        {
            if (outError) *outError = "Failed to open .ixtex file: " + path.generic_string();
            return false;
        }

        // Single strictly-sequential forward read: header+meta, then mipTable+tailBlob (never reads HighResBlob)
        uint8_t prefix[sizeof(IgniteAssetHeader) + sizeof(IxTexMetadataHeader)]{};
        file.read(reinterpret_cast<char *>(prefix), static_cast<std::streamsize>(sizeof(prefix)));
        if (file.gcount() != static_cast<std::streamsize>(sizeof(prefix)))
        {
            if (outError) *outError = "Truncated .ixtex header/metadata";
            return false;
        }

        std::memcpy(&outHeader, prefix, sizeof(IgniteAssetHeader));
        std::memcpy(&outMeta, prefix + sizeof(IgniteAssetHeader), sizeof(IxTexMetadataHeader));

        if (!ValidateAssetHeader(outHeader, AssetType::Texture, outError))
            return false;
        if (!ValidateMetaBasic(outMeta, outError))
            return false;

        const size_t entryCount = static_cast<size_t>(outMeta.mipCount) * static_cast<size_t>(outMeta.arraySize);
        const size_t mipTableBytes = entryCount * sizeof(IxTexMipEntry);
        const size_t remainingBytes = mipTableBytes + static_cast<size_t>(outMeta.tailBlobSize);

        std::vector<uint8_t> sequentialBuf(sizeof(prefix) + remainingBytes);
        std::memcpy(sequentialBuf.data(), prefix, sizeof(prefix));
        if (remainingBytes > 0)
        {
            file.read(reinterpret_cast<char *>(sequentialBuf.data() + sizeof(prefix)), static_cast<std::streamsize>(remainingBytes));
            if (file.gcount() != static_cast<std::streamsize>(remainingBytes))
            {
                if (outError) *outError = "Truncated .ixtex mip table or tail blob";
                return false;
            }
        }

        return ReadHeaderAndTailFromMemory(sequentialBuf.data(), sequentialBuf.size(), outHeader, outMeta, outMipTable, outTailMips, outError);
    }

    bool IxTexIO::ReadHeaderAndTailFromMemory(
        const uint8_t *data,
        size_t size,
        IgniteAssetHeader &outHeader,
        IxTexMetadataHeader &outMeta,
        std::vector<IxTexMipEntry> &outMipTable,
        std::vector<MipLevelData> &outTailMips,
        std::string *outError)
    {
        outHeader = {};
        outMeta = {};
        outMipTable.clear();
        outTailMips.clear();

        if (!data || size < sizeof(IgniteAssetHeader) + sizeof(IxTexMetadataHeader))
        {
            if (outError) *outError = "Buffer too small for .ixtex header/metadata";
            return false;
        }

        std::memcpy(&outHeader, data, sizeof(IgniteAssetHeader));
        std::memcpy(&outMeta, data + sizeof(IgniteAssetHeader), sizeof(IxTexMetadataHeader));

        if (!ValidateAssetHeader(outHeader, AssetType::Texture, outError))
            return false;
        if (!ValidateMetaBasic(outMeta, outError))
            return false;

        const size_t entryCount = static_cast<size_t>(outMeta.mipCount) * static_cast<size_t>(outMeta.arraySize);
        const size_t mipTableBytes = entryCount * sizeof(IxTexMipEntry);
        const uint64_t requiredEnd = outMeta.tailBlobOffset + static_cast<uint64_t>(outMeta.tailBlobSize);
        if (requiredEnd > size || sizeof(IgniteAssetHeader) + sizeof(IxTexMetadataHeader) + mipTableBytes > size)
        {
            if (outError) *outError = "Buffer too small for .ixtex mip table or tail blob";
            return false;
        }

        outMipTable.resize(entryCount);
        std::memcpy(outMipTable.data(), data + sizeof(IgniteAssetHeader) + sizeof(IxTexMetadataHeader), mipTableBytes);

        const uint32_t tailCountPerLayer = outMeta.mipCount - outMeta.tailMipOffset;
        outTailMips.reserve(static_cast<size_t>(tailCountPerLayer) * static_cast<size_t>(outMeta.arraySize));
        for (uint32_t layer = 0; layer < outMeta.arraySize; ++layer)
        {
            for (uint32_t mip = outMeta.tailMipOffset; mip < outMeta.mipCount; ++mip)
            {
                const IxTexMipEntry &entry = outMipTable[static_cast<size_t>(layer) * outMeta.mipCount + mip];
                if (entry.fileOffset < outMeta.tailBlobOffset ||
                    entry.fileOffset + entry.diskSize > requiredEnd)
                {
                    if (outError) *outError = "Tail mip entry out of tail blob bounds";
                    outTailMips.clear();
                    return false;
                }

                MipLevelData dst;
                dst.width = entry.width;
                dst.height = entry.height;
                dst.rowPitch = entry.rowPitch;
                dst.slicePitch = entry.slicePitch;
                dst.data.resize(entry.diskSize);
                if (entry.diskSize > 0)
                {
                    std::memcpy(dst.data.data(), data + entry.fileOffset, entry.diskSize);
                }
                outTailMips.push_back(std::move(dst));
            }
        }

        return true;
    }

    bool IxTexIO::ReadMipRange(
        const std::filesystem::path &path,
        const std::vector<IxTexMipEntry> &mipTable,
        uint32_t startMip,
        uint32_t mipCount,
        std::vector<MipLevelData> &outMips,
        std::string *outError)
    {
        outMips.clear();
        if (mipTable.empty() || startMip >= mipTable.size() || mipCount == 0)
        {
            if (outError) *outError = "Invalid mip range requested";
            return false;
        }

        const uint32_t endMip = std::min<uint32_t>(static_cast<uint32_t>(mipTable.size()), startMip + mipCount);
        const uint32_t actualCount = endMip - startMip;
        if (actualCount == 0)
            return false;

        std::error_code ec;
        const uint64_t fileSize = std::filesystem::file_size(path, ec);
        if (ec)
        {
            if (outError) *outError = "Failed to query .ixtex file size: " + path.generic_string();
            return false;
        }

        std::ifstream file(path, std::ios::binary);
        if (!file.is_open())
        {
            if (outError) *outError = "Failed to open .ixtex file for mip streaming: " + path.generic_string();
            return false;
        }

        outMips.resize(actualCount);
        for (uint32_t i = 0; i < actualCount; ++i)
        {
            const IxTexMipEntry &entry = mipTable[startMip + i];
            if (entry.fileOffset + entry.diskSize > fileSize)
            {
                if (outError) *outError = "Requested mip entry exceeds .ixtex file size";
                outMips.clear();
                return false;
            }

            MipLevelData &dst = outMips[i];
            dst.width = entry.width;
            dst.height = entry.height;
            dst.rowPitch = entry.rowPitch;
            dst.slicePitch = entry.slicePitch;
            dst.data.resize(entry.diskSize);

            if (entry.diskSize > 0)
            {
                file.seekg(static_cast<std::streamoff>(entry.fileOffset), std::ios::beg);
                file.read(reinterpret_cast<char *>(dst.data.data()), static_cast<std::streamsize>(entry.diskSize));
                if (file.gcount() != static_cast<std::streamsize>(entry.diskSize))
                {
                    if (outError) *outError = "Failed reading mip bytes from .ixtex";
                    outMips.clear();
                    return false;
                }
            }
        }

        return true;
    }

    bool IxTexIO::ReadEditorFooter(
        const std::filesystem::path &path,
        IxTexEditorFooter &outFooter,
        std::string *outError)
    {
        outFooter = {};
        std::ifstream file(path, std::ios::binary);
        if (!file.is_open())
        {
            if (outError) *outError = "Failed to open .ixtex file: " + path.generic_string();
            return false;
        }

        IgniteAssetHeader hdr{};
        IxTexMetadataHeader meta{};
        file.read(reinterpret_cast<char *>(&hdr), sizeof(hdr));
        file.read(reinterpret_cast<char *>(&meta), sizeof(meta));
        if (!file.good())
        {
            if (outError) *outError = "Truncated .ixtex header";
            return false;
        }

        if (!ValidateAssetHeader(hdr, AssetType::Texture, outError))
            return false;

        if ((hdr.flags & IGN_ASSET_FLAG_HAS_EDITOR_META) == 0 || meta.editorFooterOffset == 0 || meta.editorFooterSize == 0)
        {
            if (outError) *outError = "No editor footer present in .ixtex";
            return false;
        }

        std::vector<uint8_t> footerBytes(meta.editorFooterSize);
        file.seekg(static_cast<std::streamoff>(meta.editorFooterOffset), std::ios::beg);
        file.read(reinterpret_cast<char *>(footerBytes.data()), static_cast<std::streamsize>(meta.editorFooterSize));
        if (file.gcount() != static_cast<std::streamsize>(meta.editorFooterSize))
        {
            if (outError) *outError = "Truncated .ixtex editor footer";
            return false;
        }

        return DeserializeEditorFooter(footerBytes.data(), footerBytes.size(), outFooter, outError);
    }

    bool IxTexIO::ReadEditorFooterFromMemory(
        const uint8_t *data,
        size_t size,
        IxTexEditorFooter &outFooter,
        std::string *outError)
    {
        outFooter = {};
        if (!data || size < sizeof(IgniteAssetHeader) + sizeof(IxTexMetadataHeader))
        {
            if (outError) *outError = "Buffer too small for .ixtex header";
            return false;
        }

        IgniteAssetHeader hdr{};
        IxTexMetadataHeader meta{};
        std::memcpy(&hdr, data, sizeof(hdr));
        std::memcpy(&meta, data + sizeof(hdr), sizeof(meta));

        if (!ValidateAssetHeader(hdr, AssetType::Texture, outError))
            return false;

        if ((hdr.flags & IGN_ASSET_FLAG_HAS_EDITOR_META) == 0 || meta.editorFooterOffset == 0 || meta.editorFooterSize == 0)
        {
            if (outError) *outError = "No editor footer present in .ixtex";
            return false;
        }

        const uint64_t footerEnd = static_cast<uint64_t>(meta.editorFooterOffset) + static_cast<uint64_t>(meta.editorFooterSize);
        if (footerEnd > size)
        {
            if (outError) *outError = "Editor footer exceeds buffer bounds";
            return false;
        }

        return DeserializeEditorFooter(data + meta.editorFooterOffset, meta.editorFooterSize, outFooter, outError);
    }

    bool IxTexIO::StripEditorFooterInMemory(
        std::vector<uint8_t> &ixtexBytes,
        std::string *outError)
    {
        if (ixtexBytes.size() < sizeof(IgniteAssetHeader) + sizeof(IxTexMetadataHeader))
        {
            if (outError) *outError = "Buffer too small for .ixtex header";
            return false;
        }

        IgniteAssetHeader hdr{};
        IxTexMetadataHeader meta{};
        std::memcpy(&hdr, ixtexBytes.data(), sizeof(hdr));
        std::memcpy(&meta, ixtexBytes.data() + sizeof(hdr), sizeof(meta));

        if (!ValidateAssetHeader(hdr, AssetType::Texture, outError))
            return false;

        const bool hasFooter = (hdr.flags & IGN_ASSET_FLAG_HAS_EDITOR_META) != 0 ||
            meta.editorFooterOffset != 0 || meta.editorFooterSize != 0;
        if (!hasFooter)
            return true;

        size_t newSize = ixtexBytes.size();
        if (meta.editorFooterOffset > 0)
        {
            if (meta.editorFooterOffset < sizeof(IgniteAssetHeader) + sizeof(IxTexMetadataHeader) ||
                meta.editorFooterOffset > ixtexBytes.size())
            {
                if (outError) *outError = "Invalid editorFooterOffset in .ixtex";
                return false;
            }
            newSize = meta.editorFooterOffset;
        }
        else if (hdr.payloadOffset + hdr.payloadSize <= ixtexBytes.size())
        {
            newSize = static_cast<size_t>(hdr.payloadOffset + hdr.payloadSize);
        }

        ixtexBytes.resize(newSize);
        meta.editorFooterOffset = 0;
        meta.editorFooterSize = 0;
        std::memcpy(ixtexBytes.data() + sizeof(hdr), &meta, sizeof(meta));

        hdr.flags &= ~IGN_ASSET_FLAG_HAS_EDITOR_META;
        hdr.payloadSize = newSize - hdr.payloadOffset;
        hdr.uncompressedSize = hdr.payloadSize;
        hdr.payloadChecksum = ignite::ComputeCRC32(ixtexBytes.data() + hdr.payloadOffset, static_cast<size_t>(hdr.payloadSize));
        std::memcpy(ixtexBytes.data(), &hdr, sizeof(hdr));
        return true;
    }

    bool IxTexIO::ReimportFromEditorFooter(
        const std::filesystem::path &ixtexPath,
        const TextureCompressionOptions *overrideOpts,
        std::string *outError)
    {
        IgniteAssetHeader hdr{};
        if (!PeekAssetHeader(ixtexPath, hdr))
        {
            if (outError) *outError = "Failed to peek .ixtex header: " + ixtexPath.generic_string();
            return false;
        }

        IxTexEditorFooter footer{};
        if (!ReadEditorFooter(ixtexPath, footer, outError))
            return false;

        if (footer.sourcePath.empty())
        {
            if (outError) *outError = "Editor footer sourcePath is empty";
            return false;
        }

        const std::filesystem::path sourcePath(footer.sourcePath);
        std::error_code ec;
        if (!std::filesystem::exists(sourcePath, ec) || ec)
        {
            if (outError) *outError = "Editor footer sourcePath does not exist: " + footer.sourcePath;
            return false;
        }

        TextureCompressionOptions opts{};
        if (overrideOpts)
        {
            opts = *overrideOpts;
            if (opts.sourcePath.empty())
                opts.sourcePath = footer.sourcePath;
        }
        else
        {
            opts.quality = footer.quality;
            opts.sRGB = (footer.isSRGB != 0);
            opts.flip = (footer.flip != 0);
            opts.maxDimension = footer.maxDim;
            opts.sourcePath = footer.sourcePath;
        }

        return TextureCompressor::CookFromFile(sourcePath, ixtexPath, hdr.assetHandle, footer.usage, opts, outError);
    }
}
