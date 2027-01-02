// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"
#include "texture_compressor.hpp"
#include "dds_loader.hpp"
#include "texture.hpp"

#include "ignite/core/logger.hpp"

#include <bc7enc.h>
#include <rgbcx.h>
#include <stb_image.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstring>
#include <fstream>
#include <mutex>

namespace ignite
{
    namespace
    {
        std::once_flag s_CompressorInitFlag;

        std::string ToLowerExt(std::string s)
        {
            std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c)
            {
                return static_cast<char>(std::tolower(c));
            });
            return s;
        }

        const std::array<float, 256> &GetSRGBToLinearLUT()
        {
            static std::array<float, 256> s_Lut = []()
            {
                std::array<float, 256> lut{};
                for (int i = 0; i < 256; ++i)
                {
                    const float c = static_cast<float>(i) / 255.0f;
                    lut[static_cast<size_t>(i)] = (c <= 0.04045f)
                        ? (c / 12.92f)
                        : std::pow((c + 0.055f) / 1.055f, 2.4f);
                }
                return lut;
            }();
            return s_Lut;
        }

        uint8_t LinearToSRGBByte(float v)
        {
            v = std::clamp(v, 0.0f, 1.0f);
            const float s = (v <= 0.0031308f)
                ? (v * 12.92f)
                : (1.055f * std::pow(v, 1.0f / 2.4f) - 0.055f);
            return static_cast<uint8_t>(std::clamp(s * 255.0f + 0.5f, 0.0f, 255.0f));
        }

        uint8_t LinearToUnormByte(float v)
        {
            return static_cast<uint8_t>(std::clamp(v * 255.0f + 0.5f, 0.0f, 255.0f));
        }

        bool ReadAllFileBytes(const std::filesystem::path &path, std::vector<uint8_t> &out)
        {
            std::ifstream f(path, std::ios::binary | std::ios::ate);
            if (!f.is_open())
                return false;
            const std::streamsize sz = f.tellg();
            if (sz < 0)
                return false;
            f.seekg(0, std::ios::beg);
            out.resize(static_cast<size_t>(sz));
            if (sz > 0)
                f.read(reinterpret_cast<char *>(out.data()), sz);
            return f.good() || f.eof();
        }

        void FlipRGBA8Vertical(std::vector<uint8_t> &pixels, uint32_t w, uint32_t h)
        {
            const size_t rowBytes = static_cast<size_t>(w) * 4u;
            std::vector<uint8_t> tmp(rowBytes);
            for (uint32_t y = 0; y < h / 2u; ++y)
            {
                uint8_t *a = pixels.data() + static_cast<size_t>(y) * rowBytes;
                uint8_t *b = pixels.data() + static_cast<size_t>(h - 1u - y) * rowBytes;
                std::memcpy(tmp.data(), a, rowBytes);
                std::memcpy(a, b, rowBytes);
                std::memcpy(b, tmp.data(), rowBytes);
            }
        }

        void FlipRGBA32FVertical(std::vector<float> &pixels, uint32_t w, uint32_t h)
        {
            const size_t rowFloats = static_cast<size_t>(w) * 4u;
            const size_t rowBytes = rowFloats * sizeof(float);
            std::vector<float> tmp(rowFloats);
            for (uint32_t y = 0; y < h / 2u; ++y)
            {
                float *a = pixels.data() + static_cast<size_t>(y) * rowFloats;
                float *b = pixels.data() + static_cast<size_t>(h - 1u - y) * rowFloats;
                std::memcpy(tmp.data(), a, rowBytes);
                std::memcpy(a, b, rowBytes);
                std::memcpy(b, tmp.data(), rowBytes);
            }
        }

        void ResizeRGBA8Box(const uint8_t *src, uint32_t srcW, uint32_t srcH,
            std::vector<uint8_t> &dst, uint32_t dstW, uint32_t dstH,
            bool srgbColor, bool normalMap)
        {
            dst.resize(static_cast<size_t>(dstW) * static_cast<size_t>(dstH) * 4u);
            const auto &lut = GetSRGBToLinearLUT();
            const float xScale = static_cast<float>(srcW) / static_cast<float>(dstW);
            const float yScale = static_cast<float>(srcH) / static_cast<float>(dstH);

            for (uint32_t dy = 0; dy < dstH; ++dy)
            {
                const uint32_t y0 = static_cast<uint32_t>(dy * yScale);
                const uint32_t y1 = std::min(srcH - 1u, std::max(y0, static_cast<uint32_t>((dy + 1u) * yScale) - 1u));
                for (uint32_t dx = 0; dx < dstW; ++dx)
                {
                    const uint32_t x0 = static_cast<uint32_t>(dx * xScale);
                    const uint32_t x1 = std::min(srcW - 1u, std::max(x0, static_cast<uint32_t>((dx + 1u) * xScale) - 1u));

                    float acc[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
                    uint32_t count = 0;
                    for (uint32_t sy = y0; sy <= y1; ++sy)
                    {
                        for (uint32_t sx = x0; sx <= x1; ++sx)
                        {
                            const uint8_t *p = src + (static_cast<size_t>(sy) * srcW + sx) * 4u;
                            if (normalMap)
                            {
                                acc[0] += static_cast<float>(p[0]) / 255.0f * 2.0f - 1.0f;
                                acc[1] += static_cast<float>(p[1]) / 255.0f * 2.0f - 1.0f;
                                acc[2] += static_cast<float>(p[2]) / 255.0f * 2.0f - 1.0f;
                                acc[3] += static_cast<float>(p[3]) / 255.0f;
                            }
                            else if (srgbColor)
                            {
                                acc[0] += lut[p[0]];
                                acc[1] += lut[p[1]];
                                acc[2] += lut[p[2]];
                                acc[3] += static_cast<float>(p[3]) / 255.0f;
                            }
                            else
                            {
                                acc[0] += static_cast<float>(p[0]) / 255.0f;
                                acc[1] += static_cast<float>(p[1]) / 255.0f;
                                acc[2] += static_cast<float>(p[2]) / 255.0f;
                                acc[3] += static_cast<float>(p[3]) / 255.0f;
                            }
                            ++count;
                        }
                    }

                    const float inv = count > 0 ? (1.0f / static_cast<float>(count)) : 1.0f;
                    uint8_t *out = dst.data() + (static_cast<size_t>(dy) * dstW + dx) * 4u;
                    if (normalMap)
                    {
                        float nx = acc[0] * inv;
                        float ny = acc[1] * inv;
                        float nz = acc[2] * inv;
                        const float len = std::sqrt(nx * nx + ny * ny + nz * nz);
                        if (len > 1e-5f)
                        {
                            nx /= len;
                            ny /= len;
                            nz /= len;
                        }
                        else
                        {
                            nx = 0.0f; ny = 0.0f; nz = 1.0f;
                        }
                        out[0] = LinearToUnormByte(nx * 0.5f + 0.5f);
                        out[1] = LinearToUnormByte(ny * 0.5f + 0.5f);
                        out[2] = LinearToUnormByte(nz * 0.5f + 0.5f);
                        out[3] = LinearToUnormByte(acc[3] * inv);
                    }
                    else if (srgbColor)
                    {
                        out[0] = LinearToSRGBByte(acc[0] * inv);
                        out[1] = LinearToSRGBByte(acc[1] * inv);
                        out[2] = LinearToSRGBByte(acc[2] * inv);
                        out[3] = LinearToUnormByte(acc[3] * inv);
                    }
                    else
                    {
                        out[0] = LinearToUnormByte(acc[0] * inv);
                        out[1] = LinearToUnormByte(acc[1] * inv);
                        out[2] = LinearToUnormByte(acc[2] * inv);
                        out[3] = LinearToUnormByte(acc[3] * inv);
                    }
                }
            }
        }

        void ExtractBlock4x4EdgeClamped(const uint8_t *srcRGBA, uint32_t width, uint32_t height,
            uint32_t blockX, uint32_t blockY, uint8_t outBlock[64])
        {
            const uint32_t baseX = blockX * 4u;
            const uint32_t baseY = blockY * 4u;
            for (uint32_t py = 0; py < 4u; ++py)
            {
                const uint32_t sy = std::min(baseY + py, height - 1u);
                for (uint32_t px = 0; px < 4u; ++px)
                {
                    const uint32_t sx = std::min(baseX + px, width - 1u);
                    const uint8_t *src = srcRGBA + (static_cast<size_t>(sy) * width + sx) * 4u;
                    uint8_t *dst = outBlock + (py * 4u + px) * 4u;
                    dst[0] = src[0];
                    dst[1] = src[1];
                    dst[2] = src[2];
                    dst[3] = src[3];
                }
            }
        }

        void ConfigureBC7Params(bc7enc_compress_block_params &params, TextureCompressionQuality quality, bool perceptual)
        {
            bc7enc_compress_block_params_init(&params);
            if (perceptual)
                bc7enc_compress_block_params_init_perceptual_weights(&params);
            else
                bc7enc_compress_block_params_init_linear_weights(&params);

            switch (quality)
            {
            case TextureCompressionQuality::Fast:
                params.m_max_partitions = 0;
                params.m_uber_level = 0;
                params.m_try_least_squares = false;
                break;
            case TextureCompressionQuality::High:
                params.m_max_partitions = BC7ENC_MAX_PARTITIONS;
                params.m_uber_level = 2;
                params.m_try_least_squares = true;
                break;
            case TextureCompressionQuality::Normal:
            default:
                params.m_max_partitions = 16;
                params.m_uber_level = 1;
                params.m_try_least_squares = true;
                break;
            }
        }

        uint32_t QualityToBC1Level(TextureCompressionQuality quality)
        {
            switch (quality)
            {
            case TextureCompressionQuality::Fast:   return 1u;
            case TextureCompressionQuality::High:   return 12u;
            case TextureCompressionQuality::Normal:
            default:                                return 6u;
            }
        }

        void SelectOutputFormat(TextureUsage usage, const TextureCompressionOptions &opts, nri::Format &outFormat, uint32_t &outBlockBytes)
        {
            switch (usage)
            {
            case TextureUsage::DefaultColor:
                if (opts.quality == TextureCompressionQuality::High)
                {
                    outFormat = opts.sRGB ? nri::Format::BC7_RGBA_SRGB : nri::Format::BC7_RGBA_UNORM;
                    outBlockBytes = 16u;
                }
                else
                {
                    outFormat = opts.sRGB ? nri::Format::BC1_RGBA_SRGB : nri::Format::BC1_RGBA_UNORM;
                    outBlockBytes = 8u;
                }
                break;
            case TextureUsage::ColorAlpha:
                outFormat = opts.sRGB ? nri::Format::BC7_RGBA_SRGB : nri::Format::BC7_RGBA_UNORM;
                outBlockBytes = 16u;
                break;
            case TextureUsage::NormalMap:
                outFormat = nri::Format::BC5_RG_UNORM;
                outBlockBytes = 16u;
                break;
            case TextureUsage::MaskLinear:
                outFormat = nri::Format::BC4_R_UNORM;
                outBlockBytes = 8u;
                break;
            case TextureUsage::ORMPacked:
                outFormat = nri::Format::BC7_RGBA_UNORM;
                outBlockBytes = 16u;
                break;
            case TextureUsage::UI2D:
                outFormat = opts.sRGB ? nri::Format::RGBA8_SRGB : nri::Format::RGBA8_UNORM;
                outBlockBytes = 0u;
                break;
            case TextureUsage::HDR:
            default:
                outFormat = nri::Format::RGBA16_SFLOAT;
                outBlockBytes = 0u;
                break;
            }
        }

        bool IsSRGBNriFormat(nri::Format fmt)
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

        bool WriteIxTexFromMips(
            const std::filesystem::path &outIxTexPath,
            uint64_t assetHandle,
            uint32_t width,
            uint32_t height,
            uint32_t depth,
            uint32_t mipCount,
            uint32_t arraySize,
            bool isCubeMap,
            nri::Format format,
            TextureUsage usage,
            const TextureCompressionOptions &opts,
            const std::vector<MipLevelData> &mips,
            uint64_t sourceHash,
            std::string *outError)
        {
            IxTexMetadataHeader meta{};
            meta.width = width;
            meta.height = height;
            meta.depth = std::max(1u, depth);
            meta.mipCount = static_cast<uint16_t>(mipCount);
            meta.arraySize = static_cast<uint16_t>(arraySize);
            meta.nriFormat = static_cast<uint32_t>(format);
            meta.dimension = static_cast<uint8_t>(nri::TextureType::TEXTURE_2D);
            meta.usage = static_cast<uint8_t>(usage);
            meta.addressU = static_cast<uint8_t>(opts.addressU);
            meta.addressV = static_cast<uint8_t>(opts.addressV);
            meta.addressW = static_cast<uint8_t>(opts.addressW);
            meta.filterLinear = opts.filterLinear ? 1u : 0u;
            meta.isCubeMap = isCubeMap ? 1u : 0u;
            meta.isSRGB = IsSRGBNriFormat(format) ? 1u : 0u;
            meta.tailMipOffset = IxTexIO::ComputeTailMipOffset(width, height, mipCount, arraySize, isCubeMap);
            meta.blockSizeBytes = IxTexIO::GetFormatBlockSizeBytes(format);

            IgniteAssetHeader hdr = MakeAssetHeader(
                isCubeMap ? AssetType::TextureCube : AssetType::Texture,
                AssetHandle(assetHandle),
                kIxTexFormatVersion,
                IGN_ASSET_FLAG_NONE);

            IxTexEditorFooter footer{};
            footer.sourcePath = opts.sourcePath;
            footer.sourceHash = sourceHash;
            footer.usage = usage;
            footer.quality = opts.quality;
            footer.isSRGB = meta.isSRGB;
            footer.flip = opts.flip ? 1u : 0u;
            footer.maxDim = opts.maxDimension;

            const IxTexEditorFooter *footerPtr = opts.sourcePath.empty() && sourceHash == 0 ? nullptr : &footer;
            return IxTexIO::WriteFile(outIxTexPath, hdr, meta, mips, footerPtr, outError);
        }

        bool CookDDSFromMemory(
            const uint8_t *rawBytes,
            size_t rawSize,
            const std::filesystem::path &outIxTexPath,
            uint64_t assetHandle,
            TextureUsage usage,
            const TextureCompressionOptions &opts,
            std::string *outError)
        {
            DDSHeaderInfo ddsInfo{};
            if (!DDSLoader::ParseHeaderFromMemory(rawBytes, rawSize, ddsInfo))
            {
                if (outError) *outError = "Failed to parse DDS header for zero-reencode passthrough";
                return false;
            }

            nri::Format fmt = ddsInfo.format;
            if (usage == TextureUsage::DefaultColor || usage == TextureUsage::ColorAlpha || usage == TextureUsage::UI2D)
            {
                if (opts.sRGB)
                    fmt = DDSLoader::ToSRGBFormat(fmt);
            }

            std::vector<MipLevelData> mips;
            mips.reserve(ddsInfo.mips.size());
            for (const DDSMipSliceInfo &slice : ddsInfo.mips)
            {
                if (slice.fileOffset + slice.slicePitch > rawSize)
                {
                    if (outError) *outError = "DDS mip slice exceeds file size";
                    return false;
                }
                MipLevelData mip;
                mip.width = slice.width;
                mip.height = slice.height;
                mip.rowPitch = slice.rowPitch;
                mip.slicePitch = slice.slicePitch;
                mip.data.resize(slice.slicePitch);
                std::memcpy(mip.data.data(), rawBytes + slice.fileOffset, slice.slicePitch);
                mips.push_back(std::move(mip));
            }

            if (opts.flip)
            {
                DDSLoader::FlipMipsVertical(mips, fmt);
            }

            const uint64_t sourceHash = IxTexIO::ComputeFNV1a64(rawBytes, rawSize);
            // Note: DDSLoader currently parses single-layer mip table (`ddsInfo.mips.size() == mipLevels`)
            return WriteIxTexFromMips(
                outIxTexPath,
                assetHandle,
                ddsInfo.width,
                ddsInfo.height,
                ddsInfo.depth,
                static_cast<uint32_t>(mips.size()),
                1u,
                false,
                fmt,
                usage,
                opts,
                mips,
                sourceHash,
                outError);
        }
    }

    void TextureCompressor::EnsureInitialized()
    {
        std::call_once(s_CompressorInitFlag, []()
        {
            rgbcx::init();
            bc7enc_compress_block_init();
        });
    }

    bool TextureCompressor::HasNonOpaqueAlpha(const uint8_t *rgba, uint32_t width, uint32_t height)
    {
        if (!rgba || width == 0 || height == 0)
            return false;
        const size_t pixelCount = static_cast<size_t>(width) * static_cast<size_t>(height);
        for (size_t i = 0; i < pixelCount; ++i)
        {
            if (rgba[i * 4u + 3u] < 255u)
                return true;
        }
        return false;
    }

    uint16_t TextureCompressor::FloatToHalf(float value)
    {
        return CPUMipGenerator::float_to_half(value);
    }

    float TextureCompressor::HalfToFloat(uint16_t h)
    {
        return CPUMipGenerator::half_to_float(h);
    }

    bool TextureCompressor::CompressRGBA8(
        const uint8_t *rgba,
        uint32_t width,
        uint32_t height,
        TextureUsage usage,
        const TextureCompressionOptions &opts,
        nri::Format &outFormat,
        std::vector<MipLevelData> &outMips,
        std::string *outError)
    {
        outMips.clear();
        if (!rgba || width == 0 || height == 0)
        {
            if (outError) *outError = "Invalid RGBA8 input buffer or dimensions";
            return false;
        }

        EnsureInitialized();

        const bool isNormal = (usage == TextureUsage::NormalMap);
        const bool isSRGBColor = (usage == TextureUsage::DefaultColor || usage == TextureUsage::ColorAlpha) && opts.sRGB;

        uint32_t curW = width;
        uint32_t curH = height;
        std::vector<uint8_t> curPixels(rgba, rgba + static_cast<size_t>(width) * static_cast<size_t>(height) * 4u);

        if (opts.flip)
        {
            FlipRGBA8Vertical(curPixels, curW, curH);
        }

        if (opts.maxDimension > 0 && (curW > opts.maxDimension || curH > opts.maxDimension))
        {
            const uint32_t maxSrc = std::max(curW, curH);
            const float scale = static_cast<float>(opts.maxDimension) / static_cast<float>(maxSrc);
            const uint32_t dstW = std::max(1u, static_cast<uint32_t>(std::round(static_cast<float>(curW) * scale)));
            const uint32_t dstH = std::max(1u, static_cast<uint32_t>(std::round(static_cast<float>(curH) * scale)));
            std::vector<uint8_t> resized;
            ResizeRGBA8Box(curPixels.data(), curW, curH, resized, dstW, dstH, isSRGBColor, isNormal);
            curPixels = std::move(resized);
            curW = dstW;
            curH = dstH;
        }

        uint32_t blockBytes = 0;
        SelectOutputFormat(usage, opts, outFormat, blockBytes);

        bc7enc_compress_block_params bc7Params{};
        const bool useBC7 = (outFormat == nri::Format::BC7_RGBA_SRGB || outFormat == nri::Format::BC7_RGBA_UNORM);
        const bool useBC1 = (outFormat == nri::Format::BC1_RGBA_SRGB || outFormat == nri::Format::BC1_RGBA_UNORM);
        const bool useBC4 = (outFormat == nri::Format::BC4_R_UNORM);
        const bool useBC5 = (outFormat == nri::Format::BC5_RG_UNORM);
        const uint32_t bc1Level = QualityToBC1Level(opts.quality);
        if (useBC7)
        {
            const bool perceptual = (usage == TextureUsage::DefaultColor || usage == TextureUsage::ColorAlpha);
            ConfigureBC7Params(bc7Params, opts.quality, perceptual);
        }

        uint32_t mipCount = 1u;
        if (opts.generateMips)
        {
            const uint32_t maxDim = std::max(curW, curH);
            mipCount = 1u + static_cast<uint32_t>(std::floor(std::log2(static_cast<float>(maxDim))));
        }

        outMips.reserve(mipCount);
        for (uint32_t mip = 0; mip < mipCount; ++mip)
        {
            MipLevelData dst;
            dst.width = curW;
            dst.height = curH;

            if (blockBytes == 0)
            {
                dst.rowPitch = curW * 4u;
                dst.slicePitch = dst.rowPitch * curH;
                dst.data = curPixels;
            }
            else
            {
                const uint32_t blocksX = std::max(1u, (curW + 3u) / 4u);
                const uint32_t blocksY = std::max(1u, (curH + 3u) / 4u);
                dst.rowPitch = blocksX * blockBytes;
                dst.slicePitch = dst.rowPitch * blocksY;
                dst.data.resize(dst.slicePitch);

                uint8_t blockRGBA[64];
                for (uint32_t by = 0; by < blocksY; ++by)
                {
                    uint8_t *dstRow = dst.data.data() + static_cast<size_t>(by) * dst.rowPitch;
                    for (uint32_t bx = 0; bx < blocksX; ++bx)
                    {
                        ExtractBlock4x4EdgeClamped(curPixels.data(), curW, curH, bx, by, blockRGBA);
                        uint8_t *dstBlock = dstRow + static_cast<size_t>(bx) * blockBytes;

                        if (useBC1)
                        {
                            rgbcx::encode_bc1(bc1Level, dstBlock, blockRGBA, bc1Level >= 5u, false);
                        }
                        else if (useBC4)
                        {
                            rgbcx::encode_bc4(dstBlock, blockRGBA, 4u);
                        }
                        else if (useBC5)
                        {
                            rgbcx::encode_bc5(dstBlock, blockRGBA, 0u, 1u, 4u);
                        }
                        else if (useBC7)
                        {
                            bc7enc_compress_block(dstBlock, blockRGBA, &bc7Params);
                        }
                    }
                }
            }

            outMips.push_back(std::move(dst));

            if (mip + 1u < mipCount)
            {
                const uint32_t nextW = std::max(1u, curW / 2u);
                const uint32_t nextH = std::max(1u, curH / 2u);
                std::vector<uint8_t> nextPixels;
                ResizeRGBA8Box(curPixels.data(), curW, curH, nextPixels, nextW, nextH, isSRGBColor, isNormal);
                curPixels = std::move(nextPixels);
                curW = nextW;
                curH = nextH;
            }
        }

        return !outMips.empty();
    }

    bool TextureCompressor::CompressHDRFloat(
        const float *rgba32f,
        uint32_t width,
        uint32_t height,
        bool generateMips,
        nri::Format &outFormat,
        std::vector<MipLevelData> &outMips,
        std::string *outError)
    {
        outMips.clear();
        if (!rgba32f || width == 0 || height == 0)
        {
            if (outError) *outError = "Invalid RGBA32F input buffer or dimensions";
            return false;
        }

        outFormat = nri::Format::RGBA16_SFLOAT;

        uint32_t curW = width;
        uint32_t curH = height;
        std::vector<float> curPixels(rgba32f, rgba32f + static_cast<size_t>(width) * static_cast<size_t>(height) * 4u);

        uint32_t mipCount = 1u;
        if (generateMips)
        {
            const uint32_t maxDim = std::max(curW, curH);
            mipCount = 1u + static_cast<uint32_t>(std::floor(std::log2(static_cast<float>(maxDim))));
        }

        outMips.reserve(mipCount);
        for (uint32_t mip = 0; mip < mipCount; ++mip)
        {
            MipLevelData dst;
            dst.width = curW;
            dst.height = curH;
            dst.rowPitch = curW * 8u; // 4 * uint16_t
            dst.slicePitch = dst.rowPitch * curH;
            dst.data.resize(dst.slicePitch);

            auto *halfDst = reinterpret_cast<uint16_t *>(dst.data.data());
            const size_t floatCount = static_cast<size_t>(curW) * static_cast<size_t>(curH) * 4u;
            for (size_t i = 0; i < floatCount; ++i)
            {
                const float val = std::isfinite(curPixels[i]) ? curPixels[i] : 0.0f;
                halfDst[i] = FloatToHalf(val);
            }
            outMips.push_back(std::move(dst));

            if (mip + 1u < mipCount)
            {
                const uint32_t nextW = std::max(1u, curW / 2u);
                const uint32_t nextH = std::max(1u, curH / 2u);
                std::vector<float> nextPixels(static_cast<size_t>(nextW) * static_cast<size_t>(nextH) * 4u, 0.0f);
                for (uint32_t dy = 0; dy < nextH; ++dy)
                {
                    const uint32_t sy0 = dy * 2u;
                    for (uint32_t dx = 0; dx < nextW; ++dx)
                    {
                        const uint32_t sx0 = dx * 2u;
                        float acc[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
                        uint32_t count = 0;
                        for (uint32_t oy = 0; oy < 2u && (sy0 + oy) < curH; ++oy)
                        {
                            for (uint32_t ox = 0; ox < 2u && (sx0 + ox) < curW; ++ox)
                            {
                                const float *p = curPixels.data() + (static_cast<size_t>(sy0 + oy) * curW + (sx0 + ox)) * 4u;
                                acc[0] += p[0];
                                acc[1] += p[1];
                                acc[2] += p[2];
                                acc[3] += p[3];
                                ++count;
                            }
                        }
                        const float inv = count > 0 ? (1.0f / static_cast<float>(count)) : 1.0f;
                        float *out = nextPixels.data() + (static_cast<size_t>(dy) * nextW + dx) * 4u;
                        out[0] = acc[0] * inv;
                        out[1] = acc[1] * inv;
                        out[2] = acc[2] * inv;
                        out[3] = acc[3] * inv;
                    }
                }
                curPixels = std::move(nextPixels);
                curW = nextW;
                curH = nextH;
            }
        }

        return !outMips.empty();
    }

    bool TextureCompressor::CookFromFile(
        const std::filesystem::path &sourcePath,
        const std::filesystem::path &outIxTexPath,
        uint64_t assetHandle,
        TextureUsage usage,
        const TextureCompressionOptions &inOpts,
        std::string *outError)
    {
        std::error_code ec;
        if (!std::filesystem::exists(sourcePath, ec) || ec)
        {
            if (outError) *outError = "Source texture file does not exist: " + sourcePath.generic_string();
            return false;
        }

        TextureCompressionOptions opts = inOpts;
        if (opts.sourcePath.empty())
            opts.sourcePath = sourcePath.generic_string();

        const std::string ext = ToLowerExt(sourcePath.extension().string());

        // 1. DDS zero-reencode passthrough
        if (ext == ".dds")
        {
            std::vector<uint8_t> rawBytes;
            if (!ReadAllFileBytes(sourcePath, rawBytes))
            {
                if (outError) *outError = "Failed to read DDS file: " + sourcePath.generic_string();
                return false;
            }
            return CookDDSFromMemory(rawBytes.data(), rawBytes.size(), outIxTexPath, assetHandle, usage, opts, outError);
        }

        // 2. EXR -> RGBA16_SFLOAT
        if (ext == ".exr")
        {
            std::vector<uint8_t> rawBytes;
            ReadAllFileBytes(sourcePath, rawBytes);
            const uint64_t sourceHash = IxTexIO::ComputeFNV1a64(rawBytes.data(), rawBytes.size());

            int w = 0, h = 0;
            nri::Format fmt = nri::Format::RGBA32_SFLOAT;
            std::vector<uint8_t> floatBytes;
            if (!texture_utils::LoadEXRTexture(sourcePath, w, h, fmt, floatBytes) || w <= 0 || h <= 0)
            {
                if (outError) *outError = "Failed to decode EXR file: " + sourcePath.generic_string();
                return false;
            }

            return CookFromMemory(
                floatBytes.data(), floatBytes.size(),
                static_cast<uint32_t>(w), static_cast<uint32_t>(h),
                true, outIxTexPath, assetHandle, TextureUsage::HDR, opts, &sourceHash, outError);
        }

        // 3. Read raw bytes once for hashing and decoding
        std::vector<uint8_t> rawBytes;
        if (!ReadAllFileBytes(sourcePath, rawBytes))
        {
            if (outError) *outError = "Failed to read source texture file: " + sourcePath.generic_string();
            return false;
        }
        const uint64_t sourceHash = IxTexIO::ComputeFNV1a64(rawBytes.data(), rawBytes.size());

        // 4. HDR (.hdr) -> RGBA16_SFLOAT
        if (ext == ".hdr" || usage == TextureUsage::HDR)
        {
            int w = 0, h = 0, ch = 0;
            float *pixels = stbi_loadf_from_memory(rawBytes.data(), static_cast<int>(rawBytes.size()), &w, &h, &ch, 4);
            if (!pixels || w <= 0 || h <= 0)
            {
                if (pixels) stbi_image_free(pixels);
                if (outError) *outError = "Failed to decode HDR image: " + sourcePath.generic_string();
                return false;
            }

            const size_t byteSize = static_cast<size_t>(w) * static_cast<size_t>(h) * 4u * sizeof(float);
            const bool ok = CookFromMemory(pixels, byteSize, static_cast<uint32_t>(w), static_cast<uint32_t>(h),
                true, outIxTexPath, assetHandle, TextureUsage::HDR, opts, &sourceHash, outError);
            stbi_image_free(pixels);
            return ok;
        }

        // 5. LDR (.png/.jpg/.tga/.bmp/etc.) -> BCn / RGBA8
        int w = 0, h = 0, ch = 0;
        uint8_t *pixels = stbi_load_from_memory(rawBytes.data(), static_cast<int>(rawBytes.size()), &w, &h, &ch, 4);
        if (!pixels || w <= 0 || h <= 0)
        {
            if (pixels) stbi_image_free(pixels);
            if (outError) *outError = "Failed to decode LDR image: " + sourcePath.generic_string();
            return false;
        }

        const size_t byteSize = static_cast<size_t>(w) * static_cast<size_t>(h) * 4u;
        const bool ok = CookFromMemory(pixels, byteSize, static_cast<uint32_t>(w), static_cast<uint32_t>(h),
            false, outIxTexPath, assetHandle, usage, opts, &sourceHash, outError);
        stbi_image_free(pixels);
        return ok;
    }

    bool TextureCompressor::CookFromMemory(
        const void *pixelData,
        size_t dataSizeBytes,
        uint32_t width,
        uint32_t height,
        bool isFloatHDR,
        const std::filesystem::path &outIxTexPath,
        uint64_t assetHandle,
        TextureUsage usage,
        const TextureCompressionOptions &opts,
        const uint64_t *sourceHashOverride,
        std::string *outError)
    {
        if (!pixelData || width == 0 || height == 0)
        {
            if (outError) *outError = "Invalid memory pixel data for CookFromMemory";
            return false;
        }

        const uint64_t sourceHash = sourceHashOverride ? *sourceHashOverride : IxTexIO::ComputeFNV1a64(pixelData, dataSizeBytes);

        if (isFloatHDR || usage == TextureUsage::HDR)
        {
            const size_t required = static_cast<size_t>(width) * static_cast<size_t>(height) * 4u * sizeof(float);
            if (dataSizeBytes < required)
            {
                if (outError) *outError = "RGBA32F buffer too small for declared dimensions";
                return false;
            }

            std::vector<float> work(reinterpret_cast<const float *>(pixelData),
                reinterpret_cast<const float *>(pixelData) + static_cast<size_t>(width) * static_cast<size_t>(height) * 4u);
            if (opts.flip)
            {
                FlipRGBA32FVertical(work, width, height);
            }

            nri::Format outFmt = nri::Format::RGBA16_SFLOAT;
            std::vector<MipLevelData> mips;
            if (!CompressHDRFloat(work.data(), width, height, opts.generateMips, outFmt, mips, outError))
                return false;

            TextureCompressionOptions hdrOpts = opts;
            hdrOpts.sRGB = false;
            return WriteIxTexFromMips(
                outIxTexPath, assetHandle,
                mips[0].width, mips[0].height, 1u,
                static_cast<uint32_t>(mips.size()), 1u, false,
                outFmt, TextureUsage::HDR, hdrOpts, mips, sourceHash, outError);
        }

        const size_t required = static_cast<size_t>(width) * static_cast<size_t>(height) * 4u;
        if (dataSizeBytes < required)
        {
            if (outError) *outError = "RGBA8 buffer too small for declared dimensions";
            return false;
        }

        const auto *rgba = static_cast<const uint8_t *>(pixelData);
        TextureUsage effectiveUsage = usage;
        if (effectiveUsage == TextureUsage::DefaultColor && HasNonOpaqueAlpha(rgba, width, height))
        {
            effectiveUsage = TextureUsage::ColorAlpha;
        }

        TextureCompressionOptions effectiveOpts = opts;
        if (effectiveUsage == TextureUsage::NormalMap ||
            effectiveUsage == TextureUsage::MaskLinear ||
            effectiveUsage == TextureUsage::ORMPacked)
        {
            effectiveOpts.sRGB = false;
        }

        nri::Format outFmt = nri::Format::UNKNOWN;
        std::vector<MipLevelData> mips;
        if (!CompressRGBA8(rgba, width, height, effectiveUsage, effectiveOpts, outFmt, mips, outError))
            return false;

        return WriteIxTexFromMips(
            outIxTexPath, assetHandle,
            mips[0].width, mips[0].height, 1u,
            static_cast<uint32_t>(mips.size()), 1u, false,
            outFmt, effectiveUsage, effectiveOpts, mips, sourceHash, outError);
    }

    bool TextureCompressor::CookEncodedBytes(
        const uint8_t *encodedBytes,
        size_t encodedSize,
        const std::string &extensionHint,
        const std::filesystem::path &outIxTexPath,
        uint64_t assetHandle,
        TextureUsage usage,
        const TextureCompressionOptions &opts,
        std::string *outError)
    {
        if (!encodedBytes || encodedSize == 0)
        {
            if (outError) *outError = "Empty encoded image bytes";
            return false;
        }

        const std::string ext = ToLowerExt(extensionHint);
        const uint64_t sourceHash = IxTexIO::ComputeFNV1a64(encodedBytes, encodedSize);

        if (ext == ".dds")
        {
            return CookDDSFromMemory(encodedBytes, encodedSize, outIxTexPath, assetHandle, usage, opts, outError);
        }

        if (ext == ".hdr" || usage == TextureUsage::HDR)
        {
            int w = 0, h = 0, ch = 0;
            float *pixels = stbi_loadf_from_memory(encodedBytes, static_cast<int>(encodedSize), &w, &h, &ch, 4);
            if (!pixels || w <= 0 || h <= 0)
            {
                if (pixels) stbi_image_free(pixels);
                if (outError) *outError = "Failed to decode embedded HDR image bytes";
                return false;
            }
            const size_t byteSize = static_cast<size_t>(w) * static_cast<size_t>(h) * 4u * sizeof(float);
            const bool ok = CookFromMemory(pixels, byteSize, static_cast<uint32_t>(w), static_cast<uint32_t>(h),
                true, outIxTexPath, assetHandle, TextureUsage::HDR, opts, &sourceHash, outError);
            stbi_image_free(pixels);
            return ok;
        }

        int w = 0, h = 0, ch = 0;
        uint8_t *pixels = stbi_load_from_memory(encodedBytes, static_cast<int>(encodedSize), &w, &h, &ch, 4);
        if (!pixels || w <= 0 || h <= 0)
        {
            if (pixels) stbi_image_free(pixels);
            if (outError) *outError = "Failed to decode embedded image bytes";
            return false;
        }
        const size_t byteSize = static_cast<size_t>(w) * static_cast<size_t>(h) * 4u;
        const bool ok = CookFromMemory(pixels, byteSize, static_cast<uint32_t>(w), static_cast<uint32_t>(h),
            false, outIxTexPath, assetHandle, usage, opts, &sourceHash, outError);
        stbi_image_free(pixels);
        return ok;
    }
}
