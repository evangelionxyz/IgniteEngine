// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"
#include "dds_loader.hpp"

#include "ignite/core/logger.hpp"

#include <algorithm>
#include <cstring>
#include <fstream>

namespace ignite
{
    namespace
    {
        constexpr uint32_t kDDSMagic = 0x20534444u; // "DDS "

        constexpr uint32_t MakeFourCC(char a, char b, char c, char d) noexcept
        {
            return static_cast<uint32_t>(static_cast<uint8_t>(a))
                | (static_cast<uint32_t>(static_cast<uint8_t>(b)) << 8)
                | (static_cast<uint32_t>(static_cast<uint8_t>(c)) << 16)
                | (static_cast<uint32_t>(static_cast<uint8_t>(d)) << 24);
        }

        constexpr uint32_t kDDPF_ALPHAPIXELS = 0x00000001u;
        constexpr uint32_t kDDPF_FOURCC      = 0x00000004u;
        constexpr uint32_t kDDPF_RGB         = 0x00000040u;

        constexpr uint32_t kDDSCAPS2_CUBEMAP = 0x00000200u;

        constexpr uint32_t kDXGI_FORMAT_R8G8B8A8_UNORM      = 28u;
        constexpr uint32_t kDXGI_FORMAT_R8G8B8A8_UNORM_SRGB = 29u;
        constexpr uint32_t kDXGI_FORMAT_B8G8R8A8_UNORM      = 87u;
        constexpr uint32_t kDXGI_FORMAT_B8G8R8A8_UNORM_SRGB = 91u;
        constexpr uint32_t kDXGI_FORMAT_BC1_UNORM           = 71u;
        constexpr uint32_t kDXGI_FORMAT_BC1_UNORM_SRGB      = 72u;
        constexpr uint32_t kDXGI_FORMAT_BC2_UNORM           = 74u;
        constexpr uint32_t kDXGI_FORMAT_BC2_UNORM_SRGB      = 75u;
        constexpr uint32_t kDXGI_FORMAT_BC3_UNORM           = 77u;
        constexpr uint32_t kDXGI_FORMAT_BC3_UNORM_SRGB      = 78u;
        constexpr uint32_t kDXGI_FORMAT_BC4_UNORM           = 80u;
        constexpr uint32_t kDXGI_FORMAT_BC4_SNORM           = 81u;
        constexpr uint32_t kDXGI_FORMAT_BC5_UNORM           = 83u;
        constexpr uint32_t kDXGI_FORMAT_BC5_SNORM           = 84u;
        constexpr uint32_t kDXGI_FORMAT_BC6H_UF16           = 95u;
        constexpr uint32_t kDXGI_FORMAT_BC6H_SF16           = 96u;
        constexpr uint32_t kDXGI_FORMAT_BC7_UNORM           = 98u;
        constexpr uint32_t kDXGI_FORMAT_BC7_UNORM_SRGB      = 99u;

        constexpr uint32_t kDDS_RESOURCE_MISC_TEXTURECUBE = 0x4u;

#pragma pack(push, 1)
        struct DDSPixelFormat
        {
            uint32_t size;
            uint32_t flags;
            uint32_t fourCC;
            uint32_t rgbBitCount;
            uint32_t rBitMask;
            uint32_t gBitMask;
            uint32_t bBitMask;
            uint32_t aBitMask;
        };

        struct DDSHeader
        {
            uint32_t size;
            uint32_t flags;
            uint32_t height;
            uint32_t width;
            uint32_t pitchOrLinearSize;
            uint32_t depth;
            uint32_t mipMapCount;
            uint32_t reserved1[11];
            DDSPixelFormat ddspf;
            uint32_t caps;
            uint32_t caps2;
            uint32_t caps3;
            uint32_t caps4;
            uint32_t reserved2;
        };

        struct DDSHeaderDXT10
        {
            uint32_t dxgiFormat;
            uint32_t resourceDimension;
            uint32_t miscFlag;
            uint32_t arraySize;
            uint32_t miscFlags2;
        };
#pragma pack(pop)

        static_assert(sizeof(DDSPixelFormat) == 32, "DDSPixelFormat must be 32 bytes");
        static_assert(sizeof(DDSHeader) == 124, "DDSHeader must be 124 bytes");
        static_assert(sizeof(DDSHeaderDXT10) == 20, "DDSHeaderDXT10 must be 20 bytes");

        bool MapDxgiFormat(uint32_t dxgiFormat, nri::Format &outFormat, uint32_t &outBlockBytes, uint32_t &outBpp)
        {
            outBlockBytes = 0;
            outBpp = 0;
            switch (dxgiFormat)
            {
            case kDXGI_FORMAT_R8G8B8A8_UNORM:      outFormat = nri::Format::RGBA8_UNORM;     outBpp = 4; return true;
            case kDXGI_FORMAT_R8G8B8A8_UNORM_SRGB: outFormat = nri::Format::RGBA8_SRGB;      outBpp = 4; return true;
            case kDXGI_FORMAT_B8G8R8A8_UNORM:      outFormat = nri::Format::BGRA8_UNORM;     outBpp = 4; return true;
            case kDXGI_FORMAT_B8G8R8A8_UNORM_SRGB: outFormat = nri::Format::BGRA8_SRGB;      outBpp = 4; return true;
            case kDXGI_FORMAT_BC1_UNORM:           outFormat = nri::Format::BC1_RGBA_UNORM;  outBlockBytes = 8;  return true;
            case kDXGI_FORMAT_BC1_UNORM_SRGB:      outFormat = nri::Format::BC1_RGBA_SRGB;   outBlockBytes = 8;  return true;
            case kDXGI_FORMAT_BC2_UNORM:           outFormat = nri::Format::BC2_RGBA_UNORM;  outBlockBytes = 16; return true;
            case kDXGI_FORMAT_BC2_UNORM_SRGB:      outFormat = nri::Format::BC2_RGBA_SRGB;   outBlockBytes = 16; return true;
            case kDXGI_FORMAT_BC3_UNORM:           outFormat = nri::Format::BC3_RGBA_UNORM;  outBlockBytes = 16; return true;
            case kDXGI_FORMAT_BC3_UNORM_SRGB:      outFormat = nri::Format::BC3_RGBA_SRGB;   outBlockBytes = 16; return true;
            case kDXGI_FORMAT_BC4_UNORM:           outFormat = nri::Format::BC4_R_UNORM;     outBlockBytes = 8;  return true;
            case kDXGI_FORMAT_BC4_SNORM:           outFormat = nri::Format::BC4_R_SNORM;     outBlockBytes = 8;  return true;
            case kDXGI_FORMAT_BC5_UNORM:           outFormat = nri::Format::BC5_RG_UNORM;    outBlockBytes = 16; return true;
            case kDXGI_FORMAT_BC5_SNORM:           outFormat = nri::Format::BC5_RG_SNORM;    outBlockBytes = 16; return true;
            case kDXGI_FORMAT_BC6H_UF16:           outFormat = nri::Format::BC6H_RGB_UFLOAT; outBlockBytes = 16; return true;
            case kDXGI_FORMAT_BC6H_SF16:           outFormat = nri::Format::BC6H_RGB_SFLOAT; outBlockBytes = 16; return true;
            case kDXGI_FORMAT_BC7_UNORM:           outFormat = nri::Format::BC7_RGBA_UNORM;  outBlockBytes = 16; return true;
            case kDXGI_FORMAT_BC7_UNORM_SRGB:      outFormat = nri::Format::BC7_RGBA_SRGB;   outBlockBytes = 16; return true;
            default:
                outFormat = nri::Format::UNKNOWN;
                return false;
            }
        }
    }

    nri::Format DDSLoader::ToSRGBFormat(nri::Format fmt)
    {
        switch (fmt)
        {
        case nri::Format::BC1_RGBA_UNORM: return nri::Format::BC1_RGBA_SRGB;
        case nri::Format::BC2_RGBA_UNORM: return nri::Format::BC2_RGBA_SRGB;
        case nri::Format::BC3_RGBA_UNORM: return nri::Format::BC3_RGBA_SRGB;
        case nri::Format::BC7_RGBA_UNORM: return nri::Format::BC7_RGBA_SRGB;
        case nri::Format::RGBA8_UNORM:    return nri::Format::RGBA8_SRGB;
        case nri::Format::BGRA8_UNORM:    return nri::Format::BGRA8_SRGB;
        default:                          return fmt;
        }
    }

    bool DDSLoader::IsSRGBFormat(nri::Format fmt)
    {
        switch (fmt)
        {
        case nri::Format::BC1_RGBA_SRGB:
        case nri::Format::BC2_RGBA_SRGB:
        case nri::Format::BC3_RGBA_SRGB:
        case nri::Format::BC7_RGBA_SRGB:
        case nri::Format::RGBA8_SRGB:
        case nri::Format::BGRA8_SRGB:
            return true;
        default:
            return false;
        }
    }

    bool DDSLoader::ParseHeaderFromMemory(const uint8_t *data, size_t size, DDSHeaderInfo &outInfo)
    {
        outInfo = {};
        if (!data || size < 4 + sizeof(DDSHeader))
            return false;

        uint32_t magic = 0;
        std::memcpy(&magic, data, sizeof(magic));
        if (magic != kDDSMagic)
            return false;

        DDSHeader header{};
        std::memcpy(&header, data + 4, sizeof(DDSHeader));
        if (header.size != sizeof(DDSHeader) || header.ddspf.size != sizeof(DDSPixelFormat))
            return false;
        if (header.width == 0 || header.height == 0)
            return false;

        uint64_t dataOffset = 4 + sizeof(DDSHeader);
        uint32_t arraySize = 1;
        bool isCubeMap = (header.caps2 & kDDSCAPS2_CUBEMAP) != 0;
        nri::Format format = nri::Format::UNKNOWN;
        uint32_t blockSizeBytes = 0;
        uint32_t bytesPerPixel = 0;

        if ((header.ddspf.flags & kDDPF_FOURCC) != 0)
        {
            const uint32_t cc = header.ddspf.fourCC;
            if (cc == MakeFourCC('D', 'X', '1', '0'))
            {
                if (size < dataOffset + sizeof(DDSHeaderDXT10))
                    return false;
                DDSHeaderDXT10 dxt10{};
                std::memcpy(&dxt10, data + dataOffset, sizeof(DDSHeaderDXT10));
                dataOffset += sizeof(DDSHeaderDXT10);

                if (!MapDxgiFormat(dxt10.dxgiFormat, format, blockSizeBytes, bytesPerPixel))
                    return false;

                arraySize = std::max(1u, dxt10.arraySize);
                if ((dxt10.miscFlag & kDDS_RESOURCE_MISC_TEXTURECUBE) != 0)
                {
                    isCubeMap = true;
                    arraySize *= 6u;
                }
            }
            else if (cc == MakeFourCC('D', 'X', 'T', '1'))
            {
                format = nri::Format::BC1_RGBA_UNORM;
                blockSizeBytes = 8;
            }
            else if (cc == MakeFourCC('D', 'X', 'T', '2') || cc == MakeFourCC('D', 'X', 'T', '3'))
            {
                format = nri::Format::BC2_RGBA_UNORM;
                blockSizeBytes = 16;
            }
            else if (cc == MakeFourCC('D', 'X', 'T', '4') || cc == MakeFourCC('D', 'X', 'T', '5'))
            {
                format = nri::Format::BC3_RGBA_UNORM;
                blockSizeBytes = 16;
            }
            else if (cc == MakeFourCC('A', 'T', 'I', '1') || cc == MakeFourCC('B', 'C', '4', 'U'))
            {
                format = nri::Format::BC4_R_UNORM;
                blockSizeBytes = 8;
            }
            else if (cc == MakeFourCC('B', 'C', '4', 'S'))
            {
                format = nri::Format::BC4_R_SNORM;
                blockSizeBytes = 8;
            }
            else if (cc == MakeFourCC('A', 'T', 'I', '2') || cc == MakeFourCC('B', 'C', '5', 'U'))
            {
                format = nri::Format::BC5_RG_UNORM;
                blockSizeBytes = 16;
            }
            else if (cc == MakeFourCC('B', 'C', '5', 'S'))
            {
                format = nri::Format::BC5_RG_SNORM;
                blockSizeBytes = 16;
            }
            else
            {
                return false;
            }
        }
        else if ((header.ddspf.flags & kDDPF_RGB) != 0 && header.ddspf.rgbBitCount == 32)
        {
            const bool isRGBA = (header.ddspf.rBitMask == 0x000000FFu && header.ddspf.gBitMask == 0x0000FF00u && header.ddspf.bBitMask == 0x00FF0000u);
            const bool isBGRA = (header.ddspf.rBitMask == 0x00FF0000u && header.ddspf.gBitMask == 0x0000FF00u && header.ddspf.bBitMask == 0x000000FFu);
            if (isRGBA)
                format = nri::Format::RGBA8_UNORM;
            else if (isBGRA)
                format = nri::Format::BGRA8_UNORM;
            else
                return false;
            (void)kDDPF_ALPHAPIXELS;
            bytesPerPixel = 4;
        }
        else
        {
            return false;
        }

        if (isCubeMap && arraySize < 6u)
        {
            arraySize = 6u;
        }

        const uint32_t mipLevels = std::max(1u, header.mipMapCount);
        outInfo.width = header.width;
        outInfo.height = header.height;
        outInfo.depth = std::max(1u, header.depth);
        outInfo.mipLevels = mipLevels;
        outInfo.arraySize = arraySize;
        outInfo.isCubeMap = isCubeMap;
        outInfo.format = format;
        outInfo.blockSizeBytes = blockSizeBytes;
        outInfo.bytesPerPixel = bytesPerPixel;
        outInfo.mips.resize(mipLevels);

        uint64_t offset = dataOffset;
        uint32_t mipW = header.width;
        uint32_t mipH = header.height;
        for (uint32_t mip = 0; mip < mipLevels; ++mip)
        {
            DDSMipSliceInfo slice{};
            slice.width = mipW;
            slice.height = mipH;
            if (blockSizeBytes > 0)
            {
                const uint32_t blocksX = std::max(1u, (mipW + 3u) / 4u);
                const uint32_t blocksY = std::max(1u, (mipH + 3u) / 4u);
                slice.rowPitch = blocksX * blockSizeBytes;
                slice.slicePitch = slice.rowPitch * blocksY;
            }
            else
            {
                slice.rowPitch = mipW * bytesPerPixel;
                slice.slicePitch = slice.rowPitch * mipH;
            }
            slice.fileOffset = offset;
            outInfo.mips[mip] = slice;

            offset += slice.slicePitch;
            mipW = std::max(1u, mipW / 2u);
            mipH = std::max(1u, mipH / 2u);
        }

        return true;
    }

    bool DDSLoader::ReadHeader(const std::filesystem::path &filepath, DDSHeaderInfo &outInfo)
    {
        outInfo = {};
        std::ifstream file(filepath, std::ios::binary);
        if (!file.is_open())
            return false;

        uint8_t headerBuf[4 + sizeof(DDSHeader) + sizeof(DDSHeaderDXT10)]{};
        file.read(reinterpret_cast<char *>(headerBuf), sizeof(headerBuf));
        const std::streamsize bytesRead = file.gcount();
        if (bytesRead < static_cast<std::streamsize>(4 + sizeof(DDSHeader)))
            return false;

        return ParseHeaderFromMemory(headerBuf, static_cast<size_t>(bytesRead), outInfo);
    }

    bool DDSLoader::ReadMipRange(
        const std::filesystem::path &filepath,
        const DDSHeaderInfo &info,
        uint32_t startMip,
        uint32_t mipCount,
        std::vector<MipLevelData> &outMips)
    {
        outMips.clear();
        if (info.mips.empty() || startMip >= info.mips.size() || mipCount == 0)
            return false;

        const uint32_t endMip = std::min<uint32_t>(
            static_cast<uint32_t>(info.mips.size()),
            startMip + mipCount);
        const uint32_t actualCount = endMip - startMip;
        if (actualCount == 0)
            return false;

        std::error_code ec;
        const uint64_t fileSize = std::filesystem::file_size(filepath, ec);
        if (ec)
            return false;

        const DDSMipSliceInfo &lastSlice = info.mips[endMip - 1];
        if (lastSlice.fileOffset + lastSlice.slicePitch > fileSize)
        {
            LOG_WARN("[DDSLoader] File '{}' is smaller ({} bytes) than expected mip range end ({} bytes)",
                filepath.generic_string(), fileSize, lastSlice.fileOffset + lastSlice.slicePitch);
            return false;
        }

        std::ifstream file(filepath, std::ios::binary);
        if (!file.is_open())
            return false;

        outMips.resize(actualCount);
        for (uint32_t i = 0; i < actualCount; ++i)
        {
            const DDSMipSliceInfo &slice = info.mips[startMip + i];
            MipLevelData &dst = outMips[i];
            dst.width = slice.width;
            dst.height = slice.height;
            dst.rowPitch = slice.rowPitch;
            dst.slicePitch = slice.slicePitch;
            dst.data.resize(slice.slicePitch);

            file.seekg(static_cast<std::streamoff>(slice.fileOffset), std::ios::beg);
            file.read(reinterpret_cast<char *>(dst.data.data()), static_cast<std::streamsize>(slice.slicePitch));
            if (file.gcount() != static_cast<std::streamsize>(slice.slicePitch))
            {
                outMips.clear();
                return false;
            }
        }

        return true;
    }

    namespace
    {
        void FlipBC1ColorBlock(uint8_t *block, uint32_t height)
        {
            if (height <= 1u)
                return;
            if (height == 2u)
            {
                std::swap(block[4], block[5]);
            }
            else if (height == 3u)
            {
                std::swap(block[4], block[6]);
            }
            else
            {
                std::swap(block[4], block[7]);
                std::swap(block[5], block[6]);
            }
        }

        void FlipBC2AlphaBlock(uint8_t *block, uint32_t height)
        {
            if (height <= 1u)
                return;
            uint16_t rows[4];
            std::memcpy(rows, block, sizeof(rows));
            if (height == 2u)
            {
                std::swap(rows[0], rows[1]);
            }
            else if (height == 3u)
            {
                std::swap(rows[0], rows[2]);
            }
            else
            {
                std::swap(rows[0], rows[3]);
                std::swap(rows[1], rows[2]);
            }
            std::memcpy(block, rows, sizeof(rows));
        }

        void FlipBC4Block(uint8_t *block, uint32_t height)
        {
            if (height <= 1u)
                return;
            uint64_t bits = 0;
            std::memcpy(&bits, block + 2, 6);
            uint64_t r0 = (bits >> 0) & 0xFFFull;
            uint64_t r1 = (bits >> 12) & 0xFFFull;
            uint64_t r2 = (bits >> 24) & 0xFFFull;
            uint64_t r3 = (bits >> 36) & 0xFFFull;
            if (height == 2u)
            {
                std::swap(r0, r1);
            }
            else if (height == 3u)
            {
                std::swap(r0, r2);
            }
            else
            {
                std::swap(r0, r3);
                std::swap(r1, r2);
            }
            const uint64_t outBits = r0 | (r1 << 12) | (r2 << 24) | (r3 << 36);
            std::memcpy(block + 2, &outBits, 6);
        }
    }

    bool DDSLoader::FlipMipVertical(MipLevelData &mip, nri::Format format)
    {
        if (mip.width == 0 || mip.height == 0 || mip.data.empty())
            return false;

        switch (format)
        {
        case nri::Format::RGBA8_UNORM:
        case nri::Format::RGBA8_SRGB:
        case nri::Format::BGRA8_UNORM:
        case nri::Format::BGRA8_SRGB:
        {
            if (mip.rowPitch == 0 || mip.data.size() < static_cast<size_t>(mip.rowPitch) * mip.height)
                return false;
            std::vector<uint8_t> tmp(mip.rowPitch);
            for (uint32_t y = 0; y < mip.height / 2u; ++y)
            {
                uint8_t *rowA = mip.data.data() + static_cast<size_t>(y) * mip.rowPitch;
                uint8_t *rowB = mip.data.data() + static_cast<size_t>(mip.height - 1u - y) * mip.rowPitch;
                std::memcpy(tmp.data(), rowA, mip.rowPitch);
                std::memcpy(rowA, rowB, mip.rowPitch);
                std::memcpy(rowB, tmp.data(), mip.rowPitch);
            }
            return true;
        }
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
        {
            const bool is8Byte = (format == nri::Format::BC1_RGBA_UNORM
                || format == nri::Format::BC1_RGBA_SRGB
                || format == nri::Format::BC4_R_UNORM
                || format == nri::Format::BC4_R_SNORM);
            const uint32_t blockBytes = is8Byte ? 8u : 16u;
            const uint32_t blocksX = std::max(1u, (mip.width + 3u) / 4u);
            const uint32_t blocksY = std::max(1u, (mip.height + 3u) / 4u);
            const size_t minRowBytes = static_cast<size_t>(blocksX) * blockBytes;
            if (mip.rowPitch < minRowBytes || mip.data.size() < static_cast<size_t>(mip.rowPitch) * blocksY)
                return false;

            if (blocksY > 1u)
            {
                std::vector<uint8_t> tmp(mip.rowPitch);
                for (uint32_t by = 0; by < blocksY / 2u; ++by)
                {
                    uint8_t *rowA = mip.data.data() + static_cast<size_t>(by) * mip.rowPitch;
                    uint8_t *rowB = mip.data.data() + static_cast<size_t>(blocksY - 1u - by) * mip.rowPitch;
                    std::memcpy(tmp.data(), rowA, mip.rowPitch);
                    std::memcpy(rowA, rowB, mip.rowPitch);
                    std::memcpy(rowB, tmp.data(), mip.rowPitch);
                }
            }

            if (mip.height > 1u)
            {
                const uint32_t blockHeight = std::min(mip.height, 4u);
                for (uint32_t by = 0; by < blocksY; ++by)
                {
                    uint8_t *rowPtr = mip.data.data() + static_cast<size_t>(by) * mip.rowPitch;
                    for (uint32_t bx = 0; bx < blocksX; ++bx)
                    {
                        uint8_t *block = rowPtr + static_cast<size_t>(bx) * blockBytes;
                        switch (format)
                        {
                        case nri::Format::BC1_RGBA_UNORM:
                        case nri::Format::BC1_RGBA_SRGB:
                            FlipBC1ColorBlock(block, blockHeight);
                            break;
                        case nri::Format::BC2_RGBA_UNORM:
                        case nri::Format::BC2_RGBA_SRGB:
                            FlipBC2AlphaBlock(block, blockHeight);
                            FlipBC1ColorBlock(block + 8, blockHeight);
                            break;
                        case nri::Format::BC3_RGBA_UNORM:
                        case nri::Format::BC3_RGBA_SRGB:
                            FlipBC4Block(block, blockHeight);
                            FlipBC1ColorBlock(block + 8, blockHeight);
                            break;
                        case nri::Format::BC4_R_UNORM:
                        case nri::Format::BC4_R_SNORM:
                            FlipBC4Block(block, blockHeight);
                            break;
                        case nri::Format::BC5_RG_UNORM:
                        case nri::Format::BC5_RG_SNORM:
                            FlipBC4Block(block, blockHeight);
                            FlipBC4Block(block + 8, blockHeight);
                            break;
                        default:
                            break;
                        }
                    }
                }
            }
            return true;
        }
        default:
            return false;
        }
    }

    bool DDSLoader::FlipMipsVertical(std::vector<MipLevelData> &mips, nri::Format format)
    {
        bool allOk = true;
        for (MipLevelData &mip : mips)
        {
            if (!FlipMipVertical(mip, format))
                allOk = false;
        }
        return allOk;
    }
}
