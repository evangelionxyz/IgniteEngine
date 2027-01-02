// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_DDS_LOADER_HPP
#define IGN_DDS_LOADER_HPP

#include "ignite/core/base.hpp"
#include "mip_generator.hpp"

#include <NRI.h>

#include <cstdint>
#include <filesystem>
#include <vector>

namespace ignite
{
    struct DDSMipSliceInfo
    {
        uint32_t width = 0;
        uint32_t height = 0;
        uint32_t rowPitch = 0;
        uint32_t slicePitch = 0;
        uint64_t fileOffset = 0;
    };

    struct DDSHeaderInfo
    {
        uint32_t width = 0;
        uint32_t height = 0;
        uint32_t depth = 1;
        uint32_t mipLevels = 1;
        uint32_t arraySize = 1;
        bool isCubeMap = false;
        nri::Format format = nri::Format::UNKNOWN;
        uint32_t blockSizeBytes = 0; // 8 for BC1/BC4, 16 for BC2/BC3/BC5/BC6H/BC7, 0 for uncompressed
        uint32_t bytesPerPixel = 0;  // non-zero for uncompressed DDS
        std::vector<DDSMipSliceInfo> mips;
    };

    class IGN_API DDSLoader
    {
    public:
        static bool ParseHeaderFromMemory(const uint8_t *data, size_t size, DDSHeaderInfo &outInfo);
        static bool ReadHeader(const std::filesystem::path &filepath, DDSHeaderInfo &outInfo);
        static bool ReadMipRange(
            const std::filesystem::path &filepath,
            const DDSHeaderInfo &info,
            uint32_t startMip,
            uint32_t mipCount,
            std::vector<MipLevelData> &outMips);

        static bool FlipMipVertical(MipLevelData &mip, nri::Format format);
        static bool FlipMipsVertical(std::vector<MipLevelData> &mips, nri::Format format);

        static nri::Format ToSRGBFormat(nri::Format fmt);
        static bool IsSRGBFormat(nri::Format fmt);
    };
}

#endif
