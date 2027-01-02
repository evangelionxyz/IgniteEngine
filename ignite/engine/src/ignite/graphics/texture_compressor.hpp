// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_TEXTURE_COMPRESSOR_HPP
#define IGN_TEXTURE_COMPRESSOR_HPP

#include "ignite/core/base.hpp"
#include "ignite/graphics/ixtex_format.hpp"
#include "ignite/graphics/mip_generator.hpp"

#include <NRI.h>

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace ignite
{
    class IGN_API TextureCompressor
    {
    public:
        // Thread-safe one-time initialization of bc7enc / rgbcx lookup tables.
        static void EnsureInitialized();

        // Returns true if any RGBA8 pixel has alpha < 255.
        static bool HasNonOpaqueAlpha(const uint8_t *rgba, uint32_t width, uint32_t height);

        // Generates full mip chain (down to 1x1 if opts.generateMips) and encodes to BCn / RGBA8.
        static bool CompressRGBA8(
            const uint8_t *rgba,
            uint32_t width,
            uint32_t height,
            TextureUsage usage,
            const TextureCompressionOptions &opts,
            nri::Format &outFormat,
            std::vector<MipLevelData> &outMips,
            std::string *outError = nullptr);

        // Converts RGBA32_SFLOAT to IEEE 754 half-float RGBA16_SFLOAT with optional full mip chain.
        static bool CompressHDRFloat(
            const float *rgba32f,
            uint32_t width,
            uint32_t height,
            bool generateMips,
            nri::Format &outFormat,
            std::vector<MipLevelData> &outMips,
            std::string *outError = nullptr);

        // Cooks a source file (.dds zero-reencode passthrough, .exr/.hdr -> RGBA16_SFLOAT, .png/.jpg/.tga/etc. -> BCn/RGBA8)
        // directly into a native .ixtex file with editor footer populated.
        static bool CookFromFile(
            const std::filesystem::path &sourcePath,
            const std::filesystem::path &outIxTexPath,
            uint64_t assetHandle,
            TextureUsage usage,
            const TextureCompressionOptions &opts = {},
            std::string *outError = nullptr);

        // Cooks raw RGBA8 or RGBA32F pixels (e.g. embedded glTF/FBX textures) directly into a native .ixtex file.
        static bool CookFromMemory(
            const void *pixelData,
            size_t dataSizeBytes,
            uint32_t width,
            uint32_t height,
            bool isFloatHDR,
            const std::filesystem::path &outIxTexPath,
            uint64_t assetHandle,
            TextureUsage usage,
            const TextureCompressionOptions &opts = {},
            const uint64_t *sourceHashOverride = nullptr,
            std::string *outError = nullptr);

        // Cooks encoded image file bytes (PNG/JPG/TGA/HDR/DDS in memory, e.g. glTF bufferView) directly into .ixtex.
        static bool CookEncodedBytes(
            const uint8_t *encodedBytes,
            size_t encodedSize,
            const std::string &extensionHint,
            const std::filesystem::path &outIxTexPath,
            uint64_t assetHandle,
            TextureUsage usage,
            const TextureCompressionOptions &opts = {},
            std::string *outError = nullptr);

        static uint16_t FloatToHalf(float value);
        static float HalfToFloat(uint16_t h);
    };
}

#endif
