// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_BINARY_SERIALIZER_HPP
#define IGN_BINARY_SERIALIZER_HPP

#include <stb_image.h>
#include <stb_image_write.h>
#include <zlib.h>
#ifndef IGN_PLATFORM_ANDROID
#include <openexr.h>
#include <openexr_errors.h>
#endif

#include "ignite/core/asset_header.hpp"
#include "ignite/animation/skeletal_animation.hpp"
#include "ignite/animation/skeleton.hpp"
#include "ignite/graphics/renderer.hpp"
#include "ignite/graphics/texture.hpp"
#include "ignite/graphics/objects/mesh.hpp"
#include "ignite/terrain/terrain.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <vector>
#include <cinttypes>
#include <fstream>
#include <cstdlib>

namespace ignite
{
    struct DiskJoint
    {
        uint32_t nameOffset;          // into the string table
        int32_t  id;
        int32_t  parentId;
        float    inverseBindPose[16]; // column‑major 4×4
        float    localTransform[16]; // column‑major 4×4
    };

    struct DiskSocket
    {
        uint32_t nameOffset;
        int32_t parentId;
        float translation[3];
        float rotation[4]; // x, y, z, w
        float scale[3];
    };

    struct ThumbnailBinaryData
    {
        uint32_t width = 0;
        uint32_t height = 0;
        uint32_t channels = 4;
        int64_t sourceTimestamp = 0;
        uint64_t assetHandle = 0;
        std::vector<uint8_t> pixels;
    };

    struct TerrainTileDirectoryEntry
    {
        uint64_t fileOffset = 0;
        uint32_t compressedBytes = 0;
        uint32_t uncompressedBytes = 0;
        float minH = 0.0f;
        float maxH = 0.0f;
        uint32_t flags = 0;
    };

    struct TerrainTilePayload
    {
        uint32_t tileX = 0;
        uint32_t tileZ = 0;
        uint32_t width = 0;
        uint32_t height = 0;
        float minH = 0.0f;
        float maxH = 0.0f;
        std::vector<uint16_t> heightsQ16;
        std::vector<uint8_t> splat0;
        std::vector<uint8_t> splat1;
        std::vector<uint8_t> foliageMask;
        std::vector<FoliageSparseInstance> sparseInstances;
    };

    class BinarySerializer
    {
    public:
        template<typename T>
        static void AppendRaw(std::vector<std::byte> &out, const T &value, size_t sizeInBytes = 0)
        {
            const std::byte *raw = reinterpret_cast<const std::byte *>(&value);
            const size_t bytesToCopy = sizeInBytes ? sizeInBytes : sizeof(T);
            const size_t oldSize = out.size();
            out.resize(oldSize + bytesToCopy);
            std::memcpy(out.data() + oldSize, raw, bytesToCopy);
        }

		static void AppendBytes(std::vector<std::byte> &out, const void *data, size_t sizeInBytes)
		{
			const auto *raw = static_cast<const std::byte *>(data);
			const size_t oldSize = out.size();
			out.resize(oldSize + sizeInBytes);
			std::memcpy(out.data() + oldSize, raw, sizeInBytes);
		}

		static void AppendString(std::vector<std::byte> &out, const std::string &str, uint32_t &outStrSize)
        {
			std::string strCopy = str;
            strCopy += '\0';
			
            outStrSize = static_cast<uint32_t>(strCopy.size());
			AppendRaw(out, outStrSize);

			AppendBytes(out, strCopy.data(), outStrSize);
        }

        template<typename T>
        static bool ReadRaw(std::ifstream &stream, T *outData, size_t sizeInBytes = 0)
        {
            if (stream.peek() != std::ifstream::traits_type::eof())
            {
                stream.read(reinterpret_cast<char *>(outData), sizeInBytes ? sizeInBytes : sizeof(T));
                return !stream.fail();
            }
            return false;
        }

        static std::string ReadString(std::ifstream &stream, uint32_t strSize)
        {
            if (strSize == 0)
                return "";

            // Limit to maximum sensible string size (e.g 1MB) to prevent OOM
            if (strSize > 1024 * 1024)
            {
                throw std::runtime_error("String size exceeds safety limit");
            }

            if (!HasRemainingBytes(stream, strSize))
            {
                throw std::runtime_error("Corrupt file: string size exceeds remaining file size");
            }


            std::vector<char> stringBytes(strSize); // owns the bytes
            stream.read(stringBytes.data(), strSize);
            if (stream.gcount() < static_cast<std::streamsize>(strSize))
            {
                throw std::runtime_error("Corrupt file: failed to read complete string");
            }

            size_t len = 0;
			while (len < strSize && stringBytes[len] != '\0')
			{
				len++;
			}
			return std::string(stringBytes.data(), len);
        }

        static bool HasRemainingBytes(std::ifstream &stream, size_t neededBytes)
        {
            const std::streampos current = stream.tellg();
            if (current == std::streampos(-1))
                return false;
            stream.seekg(0, std::ios::end);
            const std::streampos end = stream.tellg();
            stream.seekg(current);
            if (end == std::streampos(-1) || end < current)
                return false;

            const uint64_t remaining = static_cast<uint64_t>(end - current);
            return remaining >= static_cast<uint64_t>(neededBytes);
        }

        static bool SerializeTextureToPNG(const Ref<Texture> &texture, const std::filesystem::path &filepath)
        {
            if (!texture)
                return false;

            const int channels = 4;
            const auto width = static_cast<int>(texture->GetWidth());
            const auto height = static_cast<int>(texture->GetHeight());

            if (width <= 0 || height <= 0)
                return false;

            const size_t bytesPerPixel = channels * sizeof(uint8_t);
            const size_t expectedSize = static_cast<size_t>(width) * static_cast<size_t>(height) * bytesPerPixel;

            const Buffer &texturePixel = texture->GetBuffer();
            Buffer pixelCopy(expectedSize);

            if (!texturePixel.IsEmpty())
            {
                pixelCopy = texturePixel;
            }
            else
            {
                const std::filesystem::path &sourceFilepath = texture->GetFilepath();
                if (sourceFilepath.empty() || !std::filesystem::exists(sourceFilepath))
                    return false;

                int sourceWidth = 0;
                int sourceHeight = 0;
                int sourceChannels = 0;
                stbi_uc *sourceData = stbi_load(sourceFilepath.generic_string().c_str(), &sourceWidth, &sourceHeight, &sourceChannels, channels);
                if (!sourceData)
                    return false;

                if (sourceWidth != width || sourceHeight != height)
                {
                    stbi_image_free(sourceData);
                    return false;
                }

                pixelCopy = Buffer(sourceData, expectedSize);
                stbi_image_free(sourceData);
            }

            int result = stbi_write_png(filepath.generic_string().c_str(), width, height, channels, pixelCopy.Data(), width * channels);
            return result == 1;
        }

        static bool SerializeTextureToEXR(const Ref<Texture> &texture, const std::filesystem::path &filepath)
        {
#ifdef IGN_PLATFORM_ANDROID
            (void)texture;
            (void)filepath;
            return false;
#else
            if (!texture)
            {
                return false;
            }

            const int width = static_cast<int>(texture->GetWidth());
            const int height = static_cast<int>(texture->GetHeight());
            if (width <= 0 || height <= 0)
            {
                return false;
            }

            const Buffer &buffer = texture->GetBuffer();
            if (buffer.IsEmpty())
            {
                return false;
            }

            const size_t pixelCount = static_cast<size_t>(width) * static_cast<size_t>(height);
            std::vector<float> red(pixelCount, 0.0f);
            std::vector<float> green(pixelCount, 0.0f);
            std::vector<float> blue(pixelCount, 0.0f);
            std::vector<float> alpha(pixelCount, 1.0f);

            const auto fillFromFloatRGBA = [&]() -> bool
                {
                    if (buffer.Size() < pixelCount * 4u * sizeof(float))
                    {
                        return false;
                    }

                    const auto src = (const float *)buffer.Data();
                    for (size_t i = 0; i < pixelCount; ++i)
                    {
                        red[i] = src[i * 4u + 0u];
                        green[i] = src[i * 4u + 1u];
                        blue[i] = src[i * 4u + 2u];
                        alpha[i] = src[i * 4u + 3u];
                    }
                    return true;
                };

            const auto fillFromByteRGBA = [&]() -> bool
                {
                    if (buffer.Size() < pixelCount * 4u)
                    {
                        return false;
                    }

                    const uint8_t *src = buffer.Data();
                    for (size_t i = 0; i < pixelCount; ++i)
                    {
                        red[i] = static_cast<float>(src[i * 4u + 0u]) / 255.0f;
                        green[i] = static_cast<float>(src[i * 4u + 1u]) / 255.0f;
                        blue[i] = static_cast<float>(src[i * 4u + 2u]) / 255.0f;
                        alpha[i] = static_cast<float>(src[i * 4u + 3u]) / 255.0f;
                    }
                    return true;
                };

            bool bufferDecoded = false;
            if (texture->GetFormat() == nri::Format::RGBA32_SFLOAT)
            {
                bufferDecoded = fillFromFloatRGBA();
            }
            else if (texture->GetFormat() == nri::Format::RGBA8_UNORM)
            {
                bufferDecoded = fillFromByteRGBA();
            }
            else if (buffer.Size() >= pixelCount * 4u * sizeof(float))
            {
                bufferDecoded = fillFromFloatRGBA();
            }
            else if (buffer.Size() >= pixelCount * 4u)
            {
                bufferDecoded = fillFromByteRGBA();
            }

            if (!bufferDecoded)
            {
                return false;
            }

            exr_context_t ctx = nullptr;
            exr_context_initializer_t cinit = EXR_DEFAULT_CONTEXT_INITIALIZER;
            exr_result_t rv = exr_start_write(&ctx, filepath.string().c_str(), EXR_WRITE_FILE_DIRECTLY, &cinit);
            if (rv != EXR_ERR_SUCCESS)
            {
                return false;
            }

            bool success = false;
            exr_encode_pipeline_t encode = EXR_ENCODE_PIPELINE_INITIALIZER;
            bool encodeInitialized = false;

            do
            {
                int partIndex = 0;
                rv = exr_add_part(ctx, "Texture", EXR_STORAGE_SCANLINE, &partIndex);
                if (rv != EXR_ERR_SUCCESS)
                {
                    break;
                }

                rv = exr_initialize_required_attr_simple(ctx, partIndex, width, height, EXR_COMPRESSION_NONE);
                if (rv != EXR_ERR_SUCCESS)
                {
                    break;
                }

                rv = exr_add_channel(ctx, partIndex, "R", EXR_PIXEL_FLOAT, EXR_PERCEPTUALLY_LOGARITHMIC, 1, 1);
                if (rv != EXR_ERR_SUCCESS) break;
                rv = exr_add_channel(ctx, partIndex, "G", EXR_PIXEL_FLOAT, EXR_PERCEPTUALLY_LOGARITHMIC, 1, 1);
                if (rv != EXR_ERR_SUCCESS) break;
                rv = exr_add_channel(ctx, partIndex, "B", EXR_PIXEL_FLOAT, EXR_PERCEPTUALLY_LOGARITHMIC, 1, 1);
                if (rv != EXR_ERR_SUCCESS) break;
                rv = exr_add_channel(ctx, partIndex, "A", EXR_PIXEL_FLOAT, EXR_PERCEPTUALLY_LINEAR, 1, 1);
                if (rv != EXR_ERR_SUCCESS) break;

                rv = exr_write_header(ctx);
                if (rv != EXR_ERR_SUCCESS)
                {
                    break;
                }

                exr_chunk_info_t chunk{};
                rv = exr_write_scanline_chunk_info(ctx, partIndex, 0, &chunk);
                if (rv != EXR_ERR_SUCCESS)
                {
                    break;
                }

                rv = exr_encoding_initialize(ctx, partIndex, &chunk, &encode);
                if (rv != EXR_ERR_SUCCESS)
                {
                    break;
                }

                encodeInitialized = true;

                const size_t rowStride = static_cast<size_t>(width);
                exr_coding_channel_info_t *channels = encode.channels;
                for (int c = 0; c < encode.channel_count; ++c)
                {
                    exr_coding_channel_info_t &channel = channels[c];
                    const char *channelName = channel.channel_name;
                    const float *channelData = red.data();

                    if (channelName && std::strcmp(channelName, "R") == 0) channelData = red.data();
                    else if (channelName && std::strcmp(channelName, "G") == 0) channelData = green.data();
                    else if (channelName && std::strcmp(channelName, "B") == 0) channelData = blue.data();
                    else if (channelName && std::strcmp(channelName, "A") == 0) channelData = alpha.data();

                    channel.user_data_type = EXR_PIXEL_FLOAT;
                    channel.user_bytes_per_element = sizeof(float);
                    channel.user_pixel_stride = sizeof(float);
                    channel.user_line_stride = static_cast<int32_t>(sizeof(float) * rowStride);
                    channel.encode_from_ptr = reinterpret_cast<const uint8_t *>(channelData);
                }

                rv = exr_encoding_choose_default_routines(ctx, partIndex, &encode);
                if (rv != EXR_ERR_SUCCESS)
                {
                    break;
                }

                for (int y = 0; y < height; ++y)
                {
                    rv = exr_write_scanline_chunk_info(ctx, partIndex, y, &chunk);
                    if (rv != EXR_ERR_SUCCESS)
                    {
                        break;
                    }

                    rv = exr_encoding_update(ctx, partIndex, &chunk, &encode);
                    if (rv != EXR_ERR_SUCCESS)
                    {
                        break;
                    }

                    rv = exr_encoding_run(ctx, partIndex, &encode);
                    if (rv != EXR_ERR_SUCCESS)
                    {
                        break;
                    }
                }

                success = (rv == EXR_ERR_SUCCESS);
            } while (false);

            if (encodeInitialized)
            {
                exr_encoding_destroy(ctx, &encode);
            }

            exr_finish(&ctx);
            return success;
#endif
        }

        static std::vector<std::byte> WriteIgniteBinaryAtomic(
            const std::filesystem::path &filepath,
            AssetType type,
            AssetHandle handle,
            const std::vector<std::byte> &payload,
            uint16_t formatVersion = 1,
            uint32_t flags = IGN_ASSET_FLAG_NONE)
        {
            IgniteAssetHeader hdr = MakeAssetHeader(type, handle, formatVersion, flags);
            hdr.payloadOffset = sizeof(IgniteAssetHeader);
            hdr.payloadSize = static_cast<uint64_t>(payload.size());
            hdr.uncompressedSize = static_cast<uint64_t>(payload.size());
            hdr.payloadChecksum = payload.empty() ? 0u : ComputeCRC32(payload.data(), payload.size());

            std::vector<std::byte> fileBuffer(sizeof(IgniteAssetHeader) + payload.size());
            std::memcpy(fileBuffer.data(), &hdr, sizeof(IgniteAssetHeader));
            if (!payload.empty())
                std::memcpy(fileBuffer.data() + sizeof(IgniteAssetHeader), payload.data(), payload.size());

            if (!filepath.empty())
            {
                std::error_code ec;
                if (filepath.has_parent_path())
                    std::filesystem::create_directories(filepath.parent_path(), ec);

                std::filesystem::path tempPath = filepath;
                tempPath += ".tmp";
                {
                    std::ofstream of(tempPath, std::ios::binary | std::ios::trunc);
                    if (of.is_open())
                    {
                        of.write(reinterpret_cast<const char *>(fileBuffer.data()), static_cast<std::streamsize>(fileBuffer.size()));
                        of.flush();
                    }
                }
                std::filesystem::rename(tempPath, filepath, ec);
                if (ec)
                {
                    std::error_code rmEc;
                    std::filesystem::remove(filepath, rmEc);
                    ec.clear();
                    std::filesystem::rename(tempPath, filepath, ec);
                    if (ec)
                    {
                        std::filesystem::remove(tempPath, rmEc);
                    }
                }
            }

            return fileBuffer;
        }

        static bool ReadAndValidateHeader(std::ifstream &inFile, AssetType expectedType, IgniteAssetHeader &outHeader)
        {
            outHeader = {};
            if (!ReadRaw(inFile, &outHeader, sizeof(IgniteAssetHeader)))
                return false;
            if (!ValidateAssetHeader(outHeader, expectedType))
                return false;
            inFile.seekg(static_cast<std::streamoff>(outHeader.payloadOffset), std::ios::beg);
            return !inFile.fail();
        }

        static bool CompressBytesZlib(const void *src, size_t srcSize, std::vector<std::byte> &outCompressed)
        {
            outCompressed.clear();
            if (!src || srcSize == 0)
                return true;

            uLongf bound = compressBound(static_cast<uLong>(srcSize));
            outCompressed.resize(bound);
            if (compress2(reinterpret_cast<Bytef *>(outCompressed.data()), &bound,
                          reinterpret_cast<const Bytef *>(src), static_cast<uLong>(srcSize),
                          Z_BEST_SPEED) != Z_OK)
            {
                outCompressed.clear();
                return false;
            }
            outCompressed.resize(bound);
            return true;
        }

        static constexpr size_t kMaxDecompressedBytes = 256ull * 1024ull * 1024ull;
        static constexpr size_t kMaxCompressedTileBytes = 64ull * 1024ull * 1024ull;

        static bool DecompressBytesZlib(const void *src, size_t srcSize, size_t expectedSize, std::vector<std::byte> &outUncompressed, size_t maxAllowedSize = kMaxDecompressedBytes)
        {
            outUncompressed.clear();
            if (expectedSize == 0)
                return true;
            if (!src || srcSize == 0)
                return false;
            if (expectedSize > maxAllowedSize
                || expectedSize > static_cast<size_t>(std::numeric_limits<uLongf>::max())
                || srcSize > static_cast<size_t>(std::numeric_limits<uLong>::max()))
            {
                return false;
            }

            outUncompressed.resize(expectedSize);
            uLongf destLen = static_cast<uLongf>(expectedSize);
            if (uncompress(reinterpret_cast<Bytef *>(outUncompressed.data()), &destLen,
                           reinterpret_cast<const Bytef *>(src), static_cast<uLong>(srcSize)) != Z_OK)
            {
                outUncompressed.clear();
                return false;
            }
            outUncompressed.resize(destLen);
            return true;
        }

        static std::vector<std::byte> SerializeTerrain(const TerrainData *terrain, const std::filesystem::path &filepath)
        {
            std::vector<std::byte> buffer;
            if (!terrain)
                return buffer;

            const uint32_t res = std::max(2u, terrain->resolution);
            const uint32_t splatRes = terrain->splatResolution > 0 ? terrain->splatResolution : res;
            const uint32_t tileSize = std::max(1u, terrain->tileSize);
            const uint32_t tilesX = (res + tileSize - 1u) / tileSize;
            const uint32_t tilesZ = (res + tileSize - 1u) / tileSize;
            const uint32_t layerCount = std::min<uint32_t>(static_cast<uint32_t>(terrain->layers.size()), kMaxTerrainLayers);
            const uint32_t foliageCount = static_cast<uint32_t>(terrain->foliageTypes.size());
            const uint32_t persistentMipRes = std::min(res, 512u);

            // Payload starts at byte 64 immediately after the standardized IgniteAssetHeader (IGNA / TERR).
            constexpr uint64_t kHeaderSize = sizeof(IgniteAssetHeader);

            AppendRaw(buffer, res);
            AppendRaw(buffer, splatRes);
            AppendRaw(buffer, tileSize);
            AppendRaw(buffer, terrain->worldSize);
            AppendRaw(buffer, terrain->maxHeight);
            AppendRaw(buffer, static_cast<uint64_t>(terrain->heightmapTextureHandle));
            AppendRaw(buffer, layerCount);
            AppendRaw(buffer, foliageCount);
            AppendRaw(buffer, persistentMipRes);

            // Section 1: Layer & Foliage Configs
            for (uint32_t i = 0; i < layerCount; ++i)
            {
                const auto &l = terrain->layers[i];
                uint32_t strLen = 0;
                AppendString(buffer, l.name, strLen);
                AppendRaw(buffer, static_cast<uint64_t>(l.albedoHandle));
                AppendRaw(buffer, static_cast<uint64_t>(l.normalHandle));
                AppendRaw(buffer, static_cast<uint64_t>(l.ormHandle));
                AppendRaw(buffer, l.tint);
                AppendRaw(buffer, l.uvScale);
                AppendRaw(buffer, l.triplanarThreshold);
                AppendRaw(buffer, l.heightContrast);
                AppendRaw(buffer, l.rule);
            }

            for (uint32_t i = 0; i < foliageCount; ++i)
            {
                const auto &f = terrain->foliageTypes[i];
                uint32_t strLen = 0;
                AppendString(buffer, f.name, strLen);
                AppendRaw(buffer, static_cast<uint32_t>(f.scatterMode));
                for (int k = 0; k < 3; ++k) AppendRaw(buffer, static_cast<uint64_t>(f.meshHandles[k]));
                for (int k = 0; k < 3; ++k) AppendRaw(buffer, f.lodDistances[k]);
                AppendRaw(buffer, f.maxDrawDistance);
                AppendRaw(buffer, static_cast<uint64_t>(f.materialHandle));
                AppendRaw(buffer, f.densityPerSqMeter);
                AppendRaw(buffer, f.minScale);
                AppendRaw(buffer, f.maxScale);
                AppendRaw(buffer, f.alignToNormal);
                AppendRaw(buffer, static_cast<uint8_t>(f.randomYaw ? 1 : 0));
                AppendRaw(buffer, f.randomPitchDeg);
                AppendRaw(buffer, f.allowedSplatMask);
                AppendRaw(buffer, f.minSplatWeight);
                AppendRaw(buffer, f.minSlopeDeg);
                AppendRaw(buffer, f.maxSlopeDeg);
                AppendRaw(buffer, f.minHeightNorm);
                AppendRaw(buffer, f.maxHeightNorm);
                AppendRaw(buffer, f.clusterNoiseScale);
                AppendRaw(buffer, f.clusterThreshold);
                AppendRaw(buffer, f.windStrength);
                AppendRaw(buffer, f.windSpeed);
                AppendRaw(buffer, f.windGustScale);
                AppendRaw(buffer, f.subsurfaceTint);
                AppendRaw(buffer, f.terrainColorBlend);
                AppendRaw(buffer, static_cast<uint8_t>(f.castShadows ? 1 : 0));
            }

            // Section 2: Persistent Base Mips (downsampled up to 512x512)
            std::vector<std::byte> mipRaw;
            const size_t mipCount = static_cast<size_t>(persistentMipRes) * persistentMipRes;
            mipRaw.reserve(mipCount * (sizeof(uint16_t) + 9u));
            for (uint32_t z = 0; z < persistentMipRes; ++z)
            {
                const uint32_t srcZ = std::min(static_cast<uint32_t>((static_cast<uint64_t>(z) * (res - 1u)) / std::max(1u, persistentMipRes - 1u)), res - 1u);
                const uint32_t sZ = std::min(static_cast<uint32_t>((static_cast<uint64_t>(z) * (splatRes - 1u)) / std::max(1u, persistentMipRes - 1u)), splatRes - 1u);
                for (uint32_t x = 0; x < persistentMipRes; ++x)
                {
                    const uint32_t srcX = std::min(static_cast<uint32_t>((static_cast<uint64_t>(x) * (res - 1u)) / std::max(1u, persistentMipRes - 1u)), res - 1u);
                    const uint32_t sX = std::min(static_cast<uint32_t>((static_cast<uint64_t>(x) * (splatRes - 1u)) / std::max(1u, persistentMipRes - 1u)), splatRes - 1u);
                    const uint16_t hq = static_cast<uint16_t>(std::clamp(terrain->GetHeight(srcX, srcZ), 0.0f, 1.0f) * 65535.0f + 0.5f);
                    AppendRaw(mipRaw, hq);
                    for (uint32_t l = 0; l < 8u; ++l)
                    {
                        AppendRaw(mipRaw, terrain->GetSplatWeight(sX, sZ, l));
                    }
                    AppendRaw(mipRaw, terrain->GetFoliageMask(sX, sZ));
                }
            }
            std::vector<std::byte> mipComp;
            CompressBytesZlib(mipRaw.data(), mipRaw.size(), mipComp);
            const uint32_t mipUncompSize = static_cast<uint32_t>(mipRaw.size());
            const uint32_t mipCompSize = static_cast<uint32_t>(mipComp.size());
            AppendRaw(buffer, mipUncompSize);
            AppendRaw(buffer, mipCompSize);
            AppendBytes(buffer, mipComp.data(), mipComp.size());

            // Section 3: Reserve Tile Directory
            const size_t totalTiles = static_cast<size_t>(tilesX) * static_cast<size_t>(tilesZ);
            const size_t dirOffset = buffer.size();
            std::vector<TerrainTileDirectoryEntry> directory(totalTiles);
            buffer.resize(dirOffset + totalTiles * sizeof(TerrainTileDirectoryEntry));

            // Partition sparse foliage instances by tile
            std::vector<std::vector<FoliageSparseInstance>> tileSparse(totalTiles);
            const float halfSize = terrain->worldSize * 0.5f;
            const float cellSize = terrain->worldSize / static_cast<float>(res - 1u);
            for (const auto &inst : terrain->sparseFoliage)
            {
                const uint32_t gx = static_cast<uint32_t>(std::clamp((inst.localPos.x + halfSize) / std::max(1e-5f, cellSize), 0.0f, static_cast<float>(res - 1u)));
                const uint32_t gz = static_cast<uint32_t>(std::clamp((inst.localPos.z + halfSize) / std::max(1e-5f, cellSize), 0.0f, static_cast<float>(res - 1u)));
                const uint32_t tx = std::min(gx / tileSize, tilesX - 1u);
                const uint32_t tz = std::min(gz / tileSize, tilesZ - 1u);
                tileSparse[static_cast<size_t>(tz) * tilesX + tx].push_back(inst);
            }

            // Section 4: Compressed Tile Payloads
            for (uint32_t tz = 0; tz < tilesZ; ++tz)
            {
                for (uint32_t tx = 0; tx < tilesX; ++tx)
                {
                    const uint32_t startX = tx * tileSize;
                    const uint32_t startZ = tz * tileSize;
                    const uint32_t w = std::min(tileSize, res - startX);
                    const uint32_t h = std::min(tileSize, res - startZ);

                    std::vector<std::byte> tileRaw;
                    const size_t tIdx = static_cast<size_t>(tz) * tilesX + tx;
                    const auto &sp = tileSparse[tIdx];
                    const uint32_t sparseCount = static_cast<uint32_t>(sp.size());

                    float minH = 1.0f;
                    float maxH = 0.0f;
                    AppendRaw(tileRaw, w);
                    AppendRaw(tileRaw, h);
                    AppendRaw(tileRaw, sparseCount);

                    for (uint32_t lz = 0; lz < h; ++lz)
                    {
                        for (uint32_t lx = 0; lx < w; ++lx)
                        {
                            const float hv = std::clamp(terrain->GetHeight(startX + lx, startZ + lz), 0.0f, 1.0f);
                            minH = std::min(minH, hv);
                            maxH = std::max(maxH, hv);
                            const uint16_t hq = static_cast<uint16_t>(hv * 65535.0f + 0.5f);
                            AppendRaw(tileRaw, hq);
                        }
                    }

                    for (uint32_t lz = 0; lz < h; ++lz)
                    {
                        for (uint32_t lx = 0; lx < w; ++lx)
                        {
                            const uint32_t sx = std::min(startX + lx, splatRes - 1u);
                            const uint32_t sz = std::min(startZ + lz, splatRes - 1u);
                            for (uint32_t l = 0; l < 8u; ++l)
                                AppendRaw(tileRaw, terrain->GetSplatWeight(sx, sz, l));
                            AppendRaw(tileRaw, terrain->GetFoliageMask(sx, sz));
                        }
                    }

                    if (sparseCount > 0)
                    {
                        AppendBytes(tileRaw, sp.data(), sparseCount * sizeof(FoliageSparseInstance));
                    }

                    std::vector<std::byte> tileComp;
                    CompressBytesZlib(tileRaw.data(), tileRaw.size(), tileComp);

                    auto &entry = directory[tIdx];
                    entry.fileOffset = kHeaderSize + static_cast<uint64_t>(buffer.size());
                    entry.uncompressedBytes = static_cast<uint32_t>(tileRaw.size());
                    entry.compressedBytes = static_cast<uint32_t>(tileComp.size());
                    entry.minH = minH;
                    entry.maxH = maxH;
                    entry.flags = 1u;

                    AppendBytes(buffer, tileComp.data(), tileComp.size());
                }
            }

            std::memcpy(buffer.data() + dirOffset, directory.data(), totalTiles * sizeof(TerrainTileDirectoryEntry));

            const bool hasAnyHole = !terrain->holeMask.empty() &&
                std::any_of(terrain->holeMask.begin(), terrain->holeMask.end(), [](uint8_t v) { return v != 0; });
            if (hasAnyHole)
            {
                constexpr uint32_t kHoleMagic = 0x4C4F4854u; // "THOL"
                const uint32_t holeCount = static_cast<uint32_t>(terrain->holeMask.size());
                AppendRaw(buffer, kHoleMagic);
                AppendRaw(buffer, holeCount);
                AppendBytes(buffer, terrain->holeMask.data(), terrain->holeMask.size());
            }

            IgniteAssetHeader hdr = MakeAssetHeader(AssetType::Terrain, terrain->handle, 1, IGN_ASSET_FLAG_NONE);
            hdr.payloadOffset = kHeaderSize;
            hdr.payloadSize = static_cast<uint64_t>(buffer.size());
            hdr.uncompressedSize = static_cast<uint64_t>(buffer.size());
            hdr.payloadChecksum = buffer.empty() ? 0u : ComputeCRC32(buffer.data(), buffer.size());

            std::vector<std::byte> fileBuffer(sizeof(IgniteAssetHeader) + buffer.size());
            std::memcpy(fileBuffer.data(), &hdr, sizeof(IgniteAssetHeader));
            if (!buffer.empty())
                std::memcpy(fileBuffer.data() + sizeof(IgniteAssetHeader), buffer.data(), buffer.size());

            if (!filepath.empty())
            {
                std::error_code ec;
                if (filepath.has_parent_path())
                    std::filesystem::create_directories(filepath.parent_path(), ec);

                std::filesystem::path tempPath = filepath;
                tempPath += ".tmp";
                {
                    std::ofstream of(tempPath, std::ios::binary | std::ios::trunc);
                    if (of.is_open())
                    {
                        of.write(reinterpret_cast<const char *>(fileBuffer.data()), static_cast<std::streamsize>(fileBuffer.size()));
                    }
                }
                std::filesystem::rename(tempPath, filepath, ec);
                if (ec)
                {
                    std::error_code rmEc;
                    std::filesystem::remove(filepath, rmEc);
                    ec.clear();
                    std::filesystem::rename(tempPath, filepath, ec);
                }
            }

            return fileBuffer;
        }

        static bool ReadTerrainTile(const std::filesystem::path &filepath, uint32_t tileX, uint32_t tileZ, TerrainTilePayload &outTile)
        {
            outTile = {};
            std::ifstream inFile(filepath, std::ios::binary);
            if (!inFile.is_open())
                return false;

            IgniteAssetHeader hdr{};
            if (!ReadRaw(inFile, &hdr, sizeof(IgniteAssetHeader)))
                return false;
            if (!ValidateAssetHeader(hdr, AssetType::Terrain))
                return false;

            inFile.seekg(static_cast<std::streamoff>(hdr.payloadOffset), std::ios::beg);
            if (inFile.fail())
                return false;

            uint32_t res = 0, splatRes = 0, tileSize = 0;
            float worldSize = 0.0f, maxHeight = 0.0f;
            uint64_t texHandle = 0;
            uint32_t layerCount = 0, foliageCount = 0, persistentMipRes = 0;

            if (!ReadRaw(inFile, &res) ||
                !ReadRaw(inFile, &splatRes) ||
                !ReadRaw(inFile, &tileSize) ||
                !ReadRaw(inFile, &worldSize) ||
                !ReadRaw(inFile, &maxHeight) ||
                !ReadRaw(inFile, &texHandle) ||
                !ReadRaw(inFile, &layerCount) ||
                !ReadRaw(inFile, &foliageCount) ||
                !ReadRaw(inFile, &persistentMipRes))
            {
                return false;
            }

            // Skip layer & foliage metadata
            for (uint32_t i = 0; i < layerCount; ++i)
            {
                uint32_t strSize = 0;
                if (!ReadRaw(inFile, &strSize)) return false;
                ReadString(inFile, strSize);
                uint64_t handles[3] = {};
                glm::vec4 tint{};
                float floats[3] = {};
                TerrainLayerRule rule{};
                inFile.read(reinterpret_cast<char *>(handles), sizeof(handles));
                inFile.read(reinterpret_cast<char *>(&tint), sizeof(tint));
                inFile.read(reinterpret_cast<char *>(floats), sizeof(floats));
                inFile.read(reinterpret_cast<char *>(&rule), sizeof(rule));
            }
            for (uint32_t i = 0; i < foliageCount; ++i)
            {
                uint32_t strSize = 0;
                if (!ReadRaw(inFile, &strSize)) return false;
                ReadString(inFile, strSize);
                const size_t foliageFixedBytes =
                    sizeof(uint32_t) + sizeof(uint64_t) * 3u + sizeof(float) * 3u + sizeof(float) +
                    sizeof(uint64_t) + sizeof(float) * 4u + sizeof(uint8_t) + sizeof(float) +
                    sizeof(uint32_t) + sizeof(float) * 7u + sizeof(float) * 3u + sizeof(glm::vec4) +
                    sizeof(float) + sizeof(uint8_t);
                inFile.seekg(static_cast<std::streamoff>(foliageFixedBytes), std::ios::cur);
            }

            uint32_t mipUncomp = 0, mipComp = 0;
            if (!ReadRaw(inFile, &mipUncomp) || !ReadRaw(inFile, &mipComp))
                return false;
            inFile.seekg(static_cast<std::streamoff>(mipComp), std::ios::cur);

            const uint32_t tilesX = (res + tileSize - 1u) / tileSize;
            const uint32_t tilesZ = (res + tileSize - 1u) / tileSize;
            if (tileX >= tilesX || tileZ >= tilesZ)
                return false;

            const size_t tileIdx = static_cast<size_t>(tileZ) * tilesX + tileX;
            inFile.seekg(static_cast<std::streamoff>(tileIdx * sizeof(TerrainTileDirectoryEntry)), std::ios::cur);

            TerrainTileDirectoryEntry entry{};
            if (!ReadRaw(inFile, &entry))
                return false;

            if (entry.compressedBytes == 0 || entry.compressedBytes > kMaxCompressedTileBytes)
                return false;
            inFile.seekg(static_cast<std::streamoff>(entry.fileOffset), std::ios::beg);
            if (inFile.fail() || !HasRemainingBytes(inFile, entry.compressedBytes))
                return false;
            std::vector<std::byte> compBuf(entry.compressedBytes);
            if (!ReadRaw(inFile, compBuf.data(), entry.compressedBytes))
                return false;

            std::vector<std::byte> rawBuf;
            if (!DecompressBytesZlib(compBuf.data(), compBuf.size(), entry.uncompressedBytes, rawBuf))
                return false;

            const std::byte *ptr = rawBuf.data();
            auto remainingMem = [&]() -> size_t
            {
                return rawBuf.size() - static_cast<size_t>(ptr - rawBuf.data());
            };
            auto readMem = [&](void *dst, size_t sz) -> bool
            {
                if (sz > remainingMem())
                    return false;
                std::memcpy(dst, ptr, sz);
                ptr += sz;
                return true;
            };

            uint32_t w = 0, h = 0, sparseCount = 0;
            if (!readMem(&w, sizeof(w)) || !readMem(&h, sizeof(h)) || !readMem(&sparseCount, sizeof(sparseCount)))
                return false;

            // Each tile cell requires uint16_t height (2B) + splat0/1 (8B) + foliageMask (1B) = 11 bytes.
            constexpr size_t kBytesPerTileCell = sizeof(uint16_t) + 8u + 1u;
            const uint64_t cellCount64 = static_cast<uint64_t>(w) * static_cast<uint64_t>(h);
            if (cellCount64 > remainingMem() / kBytesPerTileCell)
                return false;
            const size_t cellCount = static_cast<size_t>(cellCount64);

            outTile.tileX = tileX;
            outTile.tileZ = tileZ;
            outTile.width = w;
            outTile.height = h;
            outTile.minH = entry.minH;
            outTile.maxH = entry.maxH;

            outTile.heightsQ16.resize(cellCount);
            if (!readMem(outTile.heightsQ16.data(), cellCount * sizeof(uint16_t)))
                return false;

            outTile.splat0.resize(cellCount * 4u);
            outTile.splat1.resize(cellCount * 4u);
            outTile.foliageMask.resize(cellCount);
            for (size_t i = 0; i < cellCount; ++i)
            {
                uint8_t s[8] = {};
                uint8_t fm = 255u;
                if (!readMem(s, 8) || !readMem(&fm, 1))
                    return false;
                for (size_t c = 0; c < 4u; ++c)
                {
                    outTile.splat0[i * 4u + c] = s[c];
                    outTile.splat1[i * 4u + c] = s[c + 4u];
                }
                outTile.foliageMask[i] = fm;
            }

            if (sparseCount > 0)
            {
                if (sparseCount > remainingMem() / sizeof(FoliageSparseInstance))
                    return false;
                outTile.sparseInstances.resize(sparseCount);
                if (!readMem(outTile.sparseInstances.data(), static_cast<size_t>(sparseCount) * sizeof(FoliageSparseInstance)))
                    return false;
            }

            return true;
        }

        static Ref<TerrainData> DeserializeTerrain(const std::filesystem::path &filepath)
        {
            std::ifstream inFile(filepath, std::ios::binary);
            if (!inFile)
            {
                return nullptr;
            }

            IgniteAssetHeader hdr{};
            if (!ReadRaw(inFile, &hdr, sizeof(IgniteAssetHeader)))
                return nullptr;
            if (!ValidateAssetHeader(hdr, AssetType::Terrain))
                return nullptr;

            inFile.seekg(static_cast<std::streamoff>(hdr.payloadOffset), std::ios::beg);
            if (inFile.fail())
                return nullptr;

            Ref<TerrainData> terrain = CreateRef<TerrainData>();
            terrain->handle = AssetHandle(hdr.assetHandle);
            uint64_t texHandle = 0;
            uint32_t layerCount = 0, foliageCount = 0, persistentMipRes = 0;

            if (!ReadRaw(inFile, &terrain->resolution) ||
                !ReadRaw(inFile, &terrain->splatResolution) ||
                !ReadRaw(inFile, &terrain->tileSize) ||
                !ReadRaw(inFile, &terrain->worldSize) ||
                !ReadRaw(inFile, &terrain->maxHeight) ||
                !ReadRaw(inFile, &texHandle) ||
                !ReadRaw(inFile, &layerCount) ||
                !ReadRaw(inFile, &foliageCount) ||
                !ReadRaw(inFile, &persistentMipRes))
            {
                return nullptr;
            }
            terrain->heightmapTextureHandle = AssetHandle(texHandle);

            terrain->layers.resize(layerCount);
            for (uint32_t i = 0; i < layerCount; ++i)
            {
                auto &l = terrain->layers[i];
                uint32_t strSize = 0;
                ReadRaw(inFile, &strSize);
                l.name = ReadString(inFile, strSize);
                uint64_t hA = 0, hN = 0, hO = 0;
                ReadRaw(inFile, &hA);
                ReadRaw(inFile, &hN);
                ReadRaw(inFile, &hO);
                l.albedoHandle = AssetHandle(hA);
                l.normalHandle = AssetHandle(hN);
                l.ormHandle = AssetHandle(hO);
                ReadRaw(inFile, &l.tint);
                ReadRaw(inFile, &l.uvScale);
                ReadRaw(inFile, &l.triplanarThreshold);
                ReadRaw(inFile, &l.heightContrast);
                ReadRaw(inFile, &l.rule);
            }

            terrain->foliageTypes.resize(foliageCount);
            for (uint32_t i = 0; i < foliageCount; ++i)
            {
                auto &f = terrain->foliageTypes[i];
                uint32_t strSize = 0;
                ReadRaw(inFile, &strSize);
                f.name = ReadString(inFile, strSize);
                uint32_t sm = 0;
                ReadRaw(inFile, &sm);
                f.scatterMode = static_cast<FoliageScatterMode>(sm);
                for (int k = 0; k < 3; ++k) { uint64_t mh = 0; ReadRaw(inFile, &mh); f.meshHandles[k] = AssetHandle(mh); }
                for (int k = 0; k < 3; ++k) ReadRaw(inFile, &f.lodDistances[k]);
                ReadRaw(inFile, &f.maxDrawDistance);
                uint64_t math = 0;
                ReadRaw(inFile, &math);
                f.materialHandle = AssetHandle(math);
                ReadRaw(inFile, &f.densityPerSqMeter);
                ReadRaw(inFile, &f.minScale);
                ReadRaw(inFile, &f.maxScale);
                ReadRaw(inFile, &f.alignToNormal);
                uint8_t ry = 1;
                ReadRaw(inFile, &ry);
                f.randomYaw = (ry != 0);
                ReadRaw(inFile, &f.randomPitchDeg);
                ReadRaw(inFile, &f.allowedSplatMask);
                ReadRaw(inFile, &f.minSplatWeight);
                ReadRaw(inFile, &f.minSlopeDeg);
                ReadRaw(inFile, &f.maxSlopeDeg);
                ReadRaw(inFile, &f.minHeightNorm);
                ReadRaw(inFile, &f.maxHeightNorm);
                ReadRaw(inFile, &f.clusterNoiseScale);
                ReadRaw(inFile, &f.clusterThreshold);
                ReadRaw(inFile, &f.windStrength);
                ReadRaw(inFile, &f.windSpeed);
                ReadRaw(inFile, &f.windGustScale);
                ReadRaw(inFile, &f.subsurfaceTint);
                ReadRaw(inFile, &f.terrainColorBlend);
                uint8_t cs = 0;
                ReadRaw(inFile, &cs);
                f.castShadows = (cs != 0);
            }

            // Skip persistent base mip (we reconstruct full terrain from tiles here)
            uint32_t mipUncomp = 0, mipComp = 0;
            ReadRaw(inFile, &mipUncomp);
            ReadRaw(inFile, &mipComp);
            inFile.seekg(static_cast<std::streamoff>(mipComp), std::ios::cur);

            const uint32_t res = std::max(2u, terrain->resolution);
            const uint32_t splatRes = terrain->splatResolution > 0 ? terrain->splatResolution : res;
            const uint32_t ts = std::max(1u, terrain->tileSize);
            const uint32_t tilesX = (res + ts - 1u) / ts;
            const uint32_t tilesZ = (res + ts - 1u) / ts;
            const size_t totalTiles = static_cast<size_t>(tilesX) * tilesZ;

            std::vector<TerrainTileDirectoryEntry> directory(totalTiles);
            if (!ReadRaw(inFile, directory.data(), totalTiles * sizeof(TerrainTileDirectoryEntry)))
                return nullptr;

            terrain->heightmap.assign(static_cast<size_t>(res) * res, 0.0f);
            terrain->splatMap0.assign(static_cast<size_t>(splatRes) * splatRes * 4u, 0u);
            terrain->splatMap1.assign(static_cast<size_t>(splatRes) * splatRes * 4u, 0u);
            terrain->foliageMask.assign(static_cast<size_t>(splatRes) * splatRes, 255u);
            terrain->sparseFoliage.clear();

            uint64_t maxTileEndOffset = 0;
            for (uint32_t tz = 0; tz < tilesZ; ++tz)
            {
                for (uint32_t tx = 0; tx < tilesX; ++tx)
                {
                    const auto &entry = directory[static_cast<size_t>(tz) * tilesX + tx];
                    if (entry.compressedBytes == 0 || entry.compressedBytes > kMaxCompressedTileBytes)
                        return nullptr;
                    maxTileEndOffset = std::max(maxTileEndOffset, entry.fileOffset + static_cast<uint64_t>(entry.compressedBytes));
                    inFile.seekg(static_cast<std::streamoff>(entry.fileOffset), std::ios::beg);
                    if (inFile.fail() || !HasRemainingBytes(inFile, entry.compressedBytes))
                        return nullptr;
                    std::vector<std::byte> compBuf(entry.compressedBytes);
                    if (!ReadRaw(inFile, compBuf.data(), entry.compressedBytes))
                        return nullptr;

                    std::vector<std::byte> rawBuf;
                    if (!DecompressBytesZlib(compBuf.data(), compBuf.size(), entry.uncompressedBytes, rawBuf))
                        return nullptr;

                    const std::byte *ptr = rawBuf.data();
                    auto remainingMem = [&]() -> size_t
                    {
                        return rawBuf.size() - static_cast<size_t>(ptr - rawBuf.data());
                    };
                    auto readMem = [&](void *dst, size_t sz) -> bool
                    {
                        if (sz > remainingMem())
                            return false;
                        std::memcpy(dst, ptr, sz);
                        ptr += sz;
                        return true;
                    };

                    uint32_t w = 0, h = 0, sparseCount = 0;
                    if (!readMem(&w, sizeof(w)) || !readMem(&h, sizeof(h)) || !readMem(&sparseCount, sizeof(sparseCount)))
                        return nullptr;

                    const uint32_t startX = tx * ts;
                    const uint32_t startZ = tz * ts;

                    for (uint32_t lz = 0; lz < h; ++lz)
                    {
                        for (uint32_t lx = 0; lx < w; ++lx)
                        {
                            uint16_t hq = 0;
                            if (!readMem(&hq, sizeof(hq))) return nullptr;
                            if ((startX + lx) < res && (startZ + lz) < res)
                            {
                                terrain->heightmap[static_cast<size_t>(startZ + lz) * res + (startX + lx)] =
                                    static_cast<float>(hq) / 65535.0f;
                            }
                        }
                    }

                    for (uint32_t lz = 0; lz < h; ++lz)
                    {
                        for (uint32_t lx = 0; lx < w; ++lx)
                        {
                            uint8_t s[8] = {};
                            uint8_t fm = 255u;
                            if (!readMem(s, 8) || !readMem(&fm, 1)) return nullptr;
                            if ((startX + lx) < splatRes && (startZ + lz) < splatRes)
                            {
                                const size_t sIdx = (static_cast<size_t>(startZ + lz) * splatRes + (startX + lx)) * 4u;
                                for (size_t c = 0; c < 4u; ++c)
                                {
                                    terrain->splatMap0[sIdx + c] = s[c];
                                    terrain->splatMap1[sIdx + c] = s[c + 4u];
                                }
                                terrain->foliageMask[static_cast<size_t>(startZ + lz) * splatRes + (startX + lx)] = fm;
                            }
                        }
                    }

                    if (sparseCount > 0)
                    {
                        if (sparseCount > remainingMem() / sizeof(FoliageSparseInstance))
                            return nullptr;
                        const size_t oldSz = terrain->sparseFoliage.size();
                        terrain->sparseFoliage.resize(oldSz + sparseCount);
                        if (!readMem(terrain->sparseFoliage.data() + oldSz, static_cast<size_t>(sparseCount) * sizeof(FoliageSparseInstance)))
                            return nullptr;
                    }
                }
            }

            if (maxTileEndOffset > 0)
                inFile.seekg(static_cast<std::streamoff>(maxTileEndOffset), std::ios::beg);

            uint32_t tailMagic = 0;
            if (ReadRaw(inFile, &tailMagic) && tailMagic == 0x4C4F4854u)
            {
                uint32_t holeCount = 0;
                if (ReadRaw(inFile, &holeCount) && holeCount > 0 && holeCount <= 16777216u)
                {
                    terrain->holeMask.resize(holeCount);
                    inFile.read(reinterpret_cast<char *>(terrain->holeMask.data()), static_cast<std::streamsize>(holeCount));
                    if (inFile.gcount() != static_cast<std::streamsize>(holeCount))
                        terrain->holeMask.clear();
                }
            }

            terrain->MarkHeightDirty(0, 0, res - 1u, res - 1u);
            terrain->MarkSplatDirty(0, 0, splatRes - 1u, splatRes - 1u);
            terrain->MarkFoliageDirty(0, 0, splatRes - 1u, splatRes - 1u);
            inFile.close();
            terrain->dirty = false;
            return terrain;
        }

        template<typename MeshType_T, MeshVertex VertexType_T>
            requires std::is_base_of<Mesh, MeshType_T>::value
        static std::vector<std::byte> SerializeMesh(const MeshType_T *mesh, const std::filesystem::path &filepath)
        {
            std::vector<std::byte> buffer;

            const auto &meshInstances = mesh->GetMeshInstances();
            uint32_t meshCount = static_cast<uint32_t>(meshInstances.size());
            AppendRaw(buffer, meshCount);

            for (const auto &m : meshInstances)
            {
                const auto &primitive = m->GetPrimitive();

                uint32_t verticesCount = static_cast<uint32_t>(primitive->vertices.size());
                uint32_t indicesCount = static_cast<uint32_t>(primitive->indices.size());
                AppendRaw(buffer, verticesCount);
                AppendRaw(buffer, indicesCount);

                for (const VertexType_T &vertex : primitive->vertices)
                {
                    AppendRaw(buffer, vertex.position);
                    AppendRaw(buffer, vertex.normal);
                    AppendRaw(buffer, vertex.tangent);
                    AppendRaw(buffer, vertex.bitangent);
                    AppendRaw(buffer, vertex.uv);
                    AppendRaw(buffer, vertex.color);

                    if constexpr (SkeletalMeshVertex<VertexType_T>)
                    {
                        AppendRaw(buffer, vertex.boneIDs);
                        AppendRaw(buffer, vertex.weights);
                    }
                }

                AppendBytes(buffer, primitive->indices.data(), indicesCount * sizeof(uint32_t));

                uint32_t nameSize = 0;
                AppendString(buffer, m->GetName(), nameSize);

                for (int i = 0; i < 4; ++i)
                {
                    AppendRaw(buffer, m->local[i].x);
                    AppendRaw(buffer, m->local[i].y);
                    AppendRaw(buffer, m->local[i].z);
                    AppendRaw(buffer, m->local[i].w);
                }

                for (int i = 0; i < 4; ++i)
                {
                    AppendRaw(buffer, m->global[i].x);
                    AppendRaw(buffer, m->global[i].y);
                    AppendRaw(buffer, m->global[i].z);
                    AppendRaw(buffer, m->global[i].w);
                }

                AppendRaw(buffer, m->linkedJointIndex);

                uint64_t materialHandle = m->GetMaterialAssetHandle();
                AppendRaw(buffer, materialHandle);
            }

            if constexpr (SkeletalMeshVertex<VertexType_T>)
            {
                const uint64_t skeletonHandle = static_cast<uint64_t>(mesh->GetSkeletonHandle());
                AppendRaw(buffer, skeletonHandle);

                const uint64_t animatorHandle = static_cast<uint64_t>(mesh->GetAnimatorHandle());
                AppendRaw(buffer, animatorHandle);
            }

            // Optional hierarchy + prefab tail ("HMSH")
            constexpr uint32_t kHierarchyMagic = 0x48534D48u;
            const auto &hierarchyNodes = mesh->GetHierarchyNodes();
            const uint64_t prefabHandle = static_cast<uint64_t>(mesh->GetPrefabHandle());
            if (!hierarchyNodes.empty() || prefabHandle != 0)
            {
                AppendRaw(buffer, kHierarchyMagic);
                const uint32_t nodeCount = static_cast<uint32_t>(hierarchyNodes.size());
                AppendRaw(buffer, nodeCount);
                for (const MeshHierarchyNode &hNode : hierarchyNodes)
                {
                    uint32_t hNameSize = 0;
                    AppendString(buffer, hNode.name, hNameSize);
                    const int32_t parentIdx = static_cast<int32_t>(hNode.parentIndex);
                    AppendRaw(buffer, parentIdx);
                    for (int col = 0; col < 4; ++col)
                    {
                        AppendRaw(buffer, hNode.localTransform[col].x);
                        AppendRaw(buffer, hNode.localTransform[col].y);
                        AppendRaw(buffer, hNode.localTransform[col].z);
                        AppendRaw(buffer, hNode.localTransform[col].w);
                    }
                    const int32_t instIdx = static_cast<int32_t>(hNode.meshInstanceIndex);
                    AppendRaw(buffer, instIdx);
                }
                AppendRaw(buffer, prefabHandle);
            }

            // Optional LOD settings + per-instance LOD index buffers ("MLOD")
            const MeshLODSettings &lodSettings = mesh->GetLODSettings();
            bool hasExtraLods = false;
            for (const auto &meshInst : mesh->GetMeshInstances())
            {
                if (meshInst && meshInst->GetPrimitive() && !meshInst->GetPrimitive()->lods.empty())
                {
                    hasExtraLods = true;
                    break;
                }
            }
            if (hasExtraLods || lodSettings.lodCount != 4 || lodSettings.lodBias != 0.0f || lodSettings.forcedLOD != -1 || !lodSettings.autoGenerateLODs || !lodSettings.optimizeOnImport)
            {
                constexpr uint32_t kMeshLODMagic = 0x444F4C4Du; // "MLOD"
                constexpr uint32_t kMeshLODVersion = 1u;
                AppendRaw(buffer, kMeshLODMagic);
                AppendRaw(buffer, kMeshLODVersion);

                const uint8_t autoGen = lodSettings.autoGenerateLODs ? 1u : 0u;
                const uint8_t optImport = lodSettings.optimizeOnImport ? 1u : 0u;
                AppendRaw(buffer, autoGen);
                AppendRaw(buffer, optImport);
                AppendRaw(buffer, lodSettings.lodCount);
                AppendRaw(buffer, lodSettings.lodBias);
                AppendRaw(buffer, lodSettings.forcedLOD);

                const uint32_t cfgCount = static_cast<uint32_t>(lodSettings.levels.size());
                AppendRaw(buffer, cfgCount);
                for (const MeshLODGenConfig &cfg : lodSettings.levels)
                {
                    AppendRaw(buffer, cfg.targetRatio);
                    AppendRaw(buffer, cfg.screenSizeThreshold);
                    AppendRaw(buffer, cfg.maxError);
                    const uint8_t sloppy = cfg.allowSloppyFallback ? 1u : 0u;
                    AppendRaw(buffer, sloppy);
                }

                const auto &instances = mesh->GetMeshInstances();
                const uint32_t instCount = static_cast<uint32_t>(instances.size());
                AppendRaw(buffer, instCount);
                for (const auto &inst : instances)
                {
                    if (!inst || !inst->GetPrimitive())
                    {
                        const uint32_t zero = 0u;
                        AppendRaw(buffer, zero);
                        continue;
                    }

                    const auto &lods = inst->GetPrimitive()->lods;
                    const uint32_t extraLodCount = static_cast<uint32_t>(lods.size());
                    AppendRaw(buffer, extraLodCount);
                    for (const MeshLODLevel &lvl : lods)
                    {
                        AppendRaw(buffer, lvl.screenSizeThreshold);
                        AppendRaw(buffer, lvl.targetRatio);
                        AppendRaw(buffer, lvl.maxError);
                        AppendRaw(buffer, lvl.achievedError);
                        const uint8_t sloppy = lvl.allowSloppyFallback ? 1u : 0u;
                        AppendRaw(buffer, sloppy);

                        const uint32_t lodIndexCount = static_cast<uint32_t>(lvl.indices.size());
                        AppendRaw(buffer, lodIndexCount);
                        if (lodIndexCount > 0)
                        {
                            AppendBytes(buffer, lvl.indices.data(), lodIndexCount * sizeof(uint32_t));
                        }
                    }
                }
            }

            // Optional Surface Cache GI cards + zlib-compressed Mesh SDF tail chunk ("MSCG")
            if constexpr (std::is_same_v<MeshType_T, StaticMesh>)
            {
                if (mesh->HasSurfaceCacheData())
                {
                    std::vector<std::byte> scgiPayload;
                    const auto &cards = mesh->GetSurfaceCacheCards();
                    const uint32_t cardCount = static_cast<uint32_t>(cards.size());
                    AppendRaw(scgiPayload, cardCount);
                    if (cardCount > 0u)
                    {
                        AppendBytes(scgiPayload, cards.data(), static_cast<size_t>(cardCount) * sizeof(MeshCardLocalDesc));
                    }

                    const MeshSDFData &sdf = mesh->GetMeshSDF();
                    const uint8_t hasSDF = sdf.IsValid() ? 1u : 0u;
                    AppendRaw(scgiPayload, hasSDF);
                    if (hasSDF != 0u)
                    {
                        AppendRaw(scgiPayload, sdf.header);
                        const uint32_t rawBytes = static_cast<uint32_t>(sdf.voxels.size());
                        std::vector<std::byte> compressed;
                        CompressBytesZlib(sdf.voxels.data(), rawBytes, compressed);
                        const uint32_t compBytes = static_cast<uint32_t>(compressed.size());
                        AppendRaw(scgiPayload, rawBytes);
                        AppendRaw(scgiPayload, compBytes);
                        if (compBytes > 0u)
                        {
                            AppendBytes(scgiPayload, compressed.data(), compressed.size());
                        }
                    }

                    const uint32_t payloadBytes = static_cast<uint32_t>(scgiPayload.size());
                    AppendRaw(buffer, kMeshSCGIMagic);
                    AppendRaw(buffer, kMeshSCGIVersion);
                    AppendRaw(buffer, payloadBytes);
                    if (payloadBytes > 0u)
                    {
                        AppendBytes(buffer, scgiPayload.data(), scgiPayload.size());
                    }
                }

                // Optional Virtualized Geometry Cluster DAG tail chunk ("VGEO")
                if (mesh->HasVirtualGeometry())
                {
                    std::vector<std::byte> vgeoPayload;
                    const auto &instances = mesh->GetMeshInstances();
                    const uint32_t instCount = static_cast<uint32_t>(instances.size());
                    AppendRaw(vgeoPayload, instCount);

                    for (const auto &inst : instances)
                    {
                        const bool hasVG = inst && inst->GetPrimitive() && inst->GetPrimitive()->virtualGeometry.IsValid();
                        const uint8_t flag = hasVG ? 1u : 0u;
                        AppendRaw(vgeoPayload, flag);
                        if (!hasVG)
                            continue;

                        const VirtualGeometryData &vg = inst->GetPrimitive()->virtualGeometry;
                        const uint32_t clusterCount = static_cast<uint32_t>(vg.clusters.size());
                        const uint32_t clusterVertCount = static_cast<uint32_t>(vg.clusterVertices.size());
                        const uint32_t clusterTriBytes = static_cast<uint32_t>(vg.clusterTriangles.size());
                        AppendRaw(vgeoPayload, clusterCount);
                        AppendRaw(vgeoPayload, clusterVertCount);
                        AppendRaw(vgeoPayload, clusterTriBytes);
                        AppendRaw(vgeoPayload, vg.maxLodLevel);
                        AppendRaw(vgeoPayload, vg.leafClusterCount);

                        std::vector<std::byte> rawStream;
                        rawStream.reserve(
                            static_cast<size_t>(clusterCount) * sizeof(VirtualClusterGPU) +
                            static_cast<size_t>(clusterVertCount) * sizeof(uint32_t) +
                            static_cast<size_t>(clusterTriBytes));
                        AppendBytes(rawStream, vg.clusters.data(), static_cast<size_t>(clusterCount) * sizeof(VirtualClusterGPU));
                        AppendBytes(rawStream, vg.clusterVertices.data(), static_cast<size_t>(clusterVertCount) * sizeof(uint32_t));
                        AppendBytes(rawStream, vg.clusterTriangles.data(), static_cast<size_t>(clusterTriBytes));

                        std::vector<std::byte> compressed;
                        CompressBytesZlib(rawStream.data(), rawStream.size(), compressed);
                        const uint32_t rawBytes = static_cast<uint32_t>(rawStream.size());
                        const uint32_t compBytes = static_cast<uint32_t>(compressed.size());
                        AppendRaw(vgeoPayload, rawBytes);
                        AppendRaw(vgeoPayload, compBytes);
                        if (compBytes > 0u)
                        {
                            AppendBytes(vgeoPayload, compressed.data(), compressed.size());
                        }
                    }

                    const uint32_t payloadBytes = static_cast<uint32_t>(vgeoPayload.size());
                    AppendRaw(buffer, kMeshVGeomMagic);
                    AppendRaw(buffer, kMeshVGeomVersion);
                    AppendRaw(buffer, payloadBytes);
                    if (payloadBytes > 0u)
                    {
                        AppendBytes(buffer, vgeoPayload.data(), vgeoPayload.size());
                    }
                }
            }

            constexpr AssetType kMeshType = SkeletalMeshVertex<VertexType_T> ? AssetType::SkeletalMesh : AssetType::StaticMesh;
            return WriteIgniteBinaryAtomic(filepath, kMeshType, mesh->handle, buffer, 1, IGN_ASSET_FLAG_NONE);
        }

        template<typename MeshType_T, MeshVertex VertexType_T>
            requires std::is_base_of<Mesh, MeshType_T>::value
        static Ref<MeshType_T> DeserializeMesh(const std::filesystem::path &filepath)
        {
            std::ifstream inFile(filepath, std::ios::binary);
            if (!inFile)
            {
                return nullptr;
            }

            constexpr AssetType kMeshType = SkeletalMeshVertex<VertexType_T> ? AssetType::SkeletalMesh : AssetType::StaticMesh;
            IgniteAssetHeader hdr{};
            if (!ReadAndValidateHeader(inFile, kMeshType, hdr))
            {
                return nullptr;
            }

            Ref<MeshType_T> mesh = MeshType_T::Create();
            mesh->handle = AssetHandle(hdr.assetHandle);

            uint32_t meshCount = 0;
            ReadRaw(inFile, &meshCount);

            for (uint32_t i = 0; i < meshCount; ++i)
            {
                uint32_t verticesCount = 0, indicesCount = 0;
                ReadRaw(inFile, &verticesCount);
                ReadRaw(inFile, &indicesCount);

                Ref<MeshPrimitive<VertexType_T>> primitive = CreateRef<MeshPrimitive<VertexType_T>>();
                primitive->vertices.reserve(verticesCount);
                for (uint32_t vertexIndex = 0; vertexIndex < verticesCount; ++vertexIndex)
                {
                    VertexType_T vertex;
                    ReadRaw(inFile, &vertex.position);
                    ReadRaw(inFile, &vertex.normal);
                    ReadRaw(inFile, &vertex.tangent);
                    ReadRaw(inFile, &vertex.bitangent);
                    ReadRaw(inFile, &vertex.uv);
                    ReadRaw(inFile, &vertex.color);

                    if constexpr (SkeletalMeshVertex<VertexType_T>)
                    {
                        ReadRaw(inFile, &vertex.boneIDs);
                        ReadRaw(inFile, &vertex.weights);
                    }

                    primitive->vertices.push_back(vertex);
                }

                primitive->indices.resize(indicesCount);
                ReadRaw(inFile, primitive->indices.data(), indicesCount * sizeof(uint32_t));

                uint32_t nameSize = 0;
                ReadRaw(inFile, &nameSize);
                std::string name = ReadString(inFile, nameSize);

                auto meshInstance = MeshInstanceFor<VertexType_T>::Create(name, primitive);

                for (int j = 0; j < 4; ++j)
                {
                    ReadRaw(inFile, &meshInstance->local[j].x);
                    ReadRaw(inFile, &meshInstance->local[j].y);
                    ReadRaw(inFile, &meshInstance->local[j].z);
                    ReadRaw(inFile, &meshInstance->local[j].w);
                }

                for (int j = 0; j < 4; ++j)
                {
                    ReadRaw(inFile, &meshInstance->global[j].x);
                    ReadRaw(inFile, &meshInstance->global[j].y);
                    ReadRaw(inFile, &meshInstance->global[j].z);
                    ReadRaw(inFile, &meshInstance->global[j].w);
                }

                ReadRaw(inFile, &meshInstance->linkedJointIndex);

                uint64_t materialHandle = 0;
                ReadRaw(inFile, &materialHandle);
                if (materialHandle != 0)
                {
                    meshInstance->SetMaterial(AssetHandle(materialHandle));
                }

                mesh->AddMeshInstance(meshInstance);
            }

            if constexpr (SkeletalMeshVertex<VertexType_T>)
            {
                uint64_t skeletonHandle = 0;
                if (ReadRaw(inFile, &skeletonHandle) && skeletonHandle != 0)
                {
                    mesh->SetSkeleton(AssetHandle(skeletonHandle));
                }

                uint64_t animatorHandle = 0;
                if (ReadRaw(inFile, &animatorHandle) && animatorHandle != 0)
                {
                    mesh->SetAnimator(AssetHandle(animatorHandle));
                }
            }

            // Optional tail chunks ("HMSH", "MLOD")
            constexpr uint32_t kHierarchyMagic = 0x48534D48u;
            constexpr uint32_t kMeshLODMagic = 0x444F4C4Du;
            uint32_t tailMagic = 0;
            while (ReadRaw(inFile, &tailMagic))
            {
                if (tailMagic == kHierarchyMagic)
                {
                    uint32_t nodeCount = 0;
                    if (!ReadRaw(inFile, &nodeCount))
                        break;

                    std::vector<MeshHierarchyNode> hierarchyNodes;
                    hierarchyNodes.reserve(nodeCount);
                    for (uint32_t h = 0; h < nodeCount; ++h)
                    {
                        MeshHierarchyNode hNode{};
                        uint32_t hNameSize = 0;
                        if (!ReadRaw(inFile, &hNameSize))
                            break;
                        hNode.name = ReadString(inFile, hNameSize);
                        int32_t parentIdx = -1;
                        ReadRaw(inFile, &parentIdx);
                        hNode.parentIndex = parentIdx;
                        for (int col = 0; col < 4; ++col)
                        {
                            ReadRaw(inFile, &hNode.localTransform[col].x);
                            ReadRaw(inFile, &hNode.localTransform[col].y);
                            ReadRaw(inFile, &hNode.localTransform[col].z);
                            ReadRaw(inFile, &hNode.localTransform[col].w);
                        }
                        int32_t instIdx = -1;
                        ReadRaw(inFile, &instIdx);
                        hNode.meshInstanceIndex = instIdx;
                        hierarchyNodes.push_back(std::move(hNode));
                    }
                    mesh->SetHierarchyNodes(hierarchyNodes);

                    uint64_t prefabHandle = 0;
                    if (ReadRaw(inFile, &prefabHandle) && prefabHandle != 0)
                    {
                        mesh->SetPrefabHandle(AssetHandle(prefabHandle));
                    }
                }
                else if (tailMagic == kMeshLODMagic)
                {
                    uint32_t version = 0;
                    if (!ReadRaw(inFile, &version) || version != 1u)
                        break;

                    MeshLODSettings settings = MeshLODSettings::Default();
                    uint8_t autoGen = 1u;
                    uint8_t optImport = 1u;
                    if (!ReadRaw(inFile, &autoGen)) break;
                    if (!ReadRaw(inFile, &optImport)) break;
                    settings.autoGenerateLODs = (autoGen != 0u);
                    settings.optimizeOnImport = (optImport != 0u);
                    if (!ReadRaw(inFile, &settings.lodCount)) break;
                    if (!ReadRaw(inFile, &settings.lodBias)) break;
                    if (!ReadRaw(inFile, &settings.forcedLOD)) break;

                    uint32_t cfgCount = 0;
                    if (!ReadRaw(inFile, &cfgCount)) break;
                    settings.levels.clear();
                    settings.levels.reserve(cfgCount);
                    for (uint32_t c = 0; c < cfgCount; ++c)
                    {
                        MeshLODGenConfig cfg{};
                        uint8_t sloppy = 1u;
                        if (!ReadRaw(inFile, &cfg.targetRatio)) break;
                        if (!ReadRaw(inFile, &cfg.screenSizeThreshold)) break;
                        if (!ReadRaw(inFile, &cfg.maxError)) break;
                        if (!ReadRaw(inFile, &sloppy)) break;
                        cfg.allowSloppyFallback = (sloppy != 0u);
                        settings.levels.push_back(cfg);
                    }
                    mesh->SetLODSettings(settings);

                    uint32_t instCount = 0;
                    if (!ReadRaw(inFile, &instCount)) break;
                    const auto &instances = mesh->GetMeshInstances();
                    for (uint32_t instIdx = 0; instIdx < instCount; ++instIdx)
                    {
                        uint32_t extraLodCount = 0;
                        if (!ReadRaw(inFile, &extraLodCount)) break;
                        Ref<MeshPrimitive<VertexType_T>> prim = (instIdx < instances.size() && instances[instIdx])
                            ? instances[instIdx]->GetPrimitive()
                            : nullptr;

                        if (prim)
                        {
                            prim->lods.clear();
                            prim->lods.reserve(extraLodCount);
                        }

                        for (uint32_t l = 0; l < extraLodCount; ++l)
                        {
                            MeshLODLevel lvl;
                            uint8_t sloppy = 1u;
                            uint32_t lodIndexCount = 0;
                            if (!ReadRaw(inFile, &lvl.screenSizeThreshold)) break;
                            if (!ReadRaw(inFile, &lvl.targetRatio)) break;
                            if (!ReadRaw(inFile, &lvl.maxError)) break;
                            if (!ReadRaw(inFile, &lvl.achievedError)) break;
                            if (!ReadRaw(inFile, &sloppy)) break;
                            lvl.allowSloppyFallback = (sloppy != 0u);
                            if (!ReadRaw(inFile, &lodIndexCount)) break;
                            if (lodIndexCount > 0)
                            {
                                lvl.indices.resize(lodIndexCount);
                                if (!ReadRaw(inFile, lvl.indices.data(), lodIndexCount * sizeof(uint32_t)))
                                    break;
                            }
                            if (prim)
                            {
                                prim->lods.push_back(std::move(lvl));
                            }
                        }
                    }
                }
                else if (tailMagic == kMeshSCGIMagic)
                {
                    uint32_t version = 0;
                    uint32_t payloadBytes = 0;
                    if (!ReadRaw(inFile, &version) || !ReadRaw(inFile, &payloadBytes))
                        break;

                    if (version != kMeshSCGIVersion)
                    {
                        // Forward-compatible skip for unknown MSCG chunk versions
                        if (HasRemainingBytes(inFile, payloadBytes))
                        {
                            inFile.seekg(static_cast<std::streamoff>(payloadBytes), std::ios::cur);
                            continue;
                        }
                        break;
                    }

                    if (!HasRemainingBytes(inFile, payloadBytes))
                        break;

                    const std::streampos chunkEnd = inFile.tellg() + static_cast<std::streamoff>(payloadBytes);
                    uint32_t cardCount = 0;
                    if (!ReadRaw(inFile, &cardCount))
                        break;

                    std::vector<MeshCardLocalDesc> cards;
                    if (cardCount > 0u)
                    {
                        const size_t cardBytes = static_cast<size_t>(cardCount) * sizeof(MeshCardLocalDesc);
                        if (!HasRemainingBytes(inFile, cardBytes))
                            break;
                        cards.resize(cardCount);
                        if (!ReadRaw(inFile, cards.data(), cardBytes))
                            break;
                    }

                    uint8_t hasSDF = 0u;
                    if (!ReadRaw(inFile, &hasSDF))
                        break;

                    MeshSDFData sdfData{};
                    if (hasSDF != 0u)
                    {
                        if (!ReadRaw(inFile, &sdfData.header))
                            break;
                        uint32_t rawBytes = 0;
                        uint32_t compBytes = 0;
                        if (!ReadRaw(inFile, &rawBytes) || !ReadRaw(inFile, &compBytes))
                            break;
                        if (compBytes > 0u && HasRemainingBytes(inFile, compBytes))
                        {
                            std::vector<std::byte> compressed(compBytes);
                            if (!ReadRaw(inFile, compressed.data(), compBytes))
                                break;
                            std::vector<std::byte> raw;
                            if (DecompressBytesZlib(compressed.data(), compBytes, rawBytes, raw))
                            {
                                sdfData.voxels.resize(raw.size());
                                std::memcpy(sdfData.voxels.data(), raw.data(), raw.size());
                            }
                        }
                    }

                    if constexpr (std::is_same_v<MeshType_T, StaticMesh>)
                    {
                        if (!cards.empty())
                            mesh->SetSurfaceCacheCards(std::move(cards));
                        if (sdfData.IsValid())
                            mesh->SetMeshSDF(std::move(sdfData));
                    }

                    inFile.seekg(chunkEnd);
                }
                else if (tailMagic == kMeshVGeomMagic)
                {
                    uint32_t version = 0;
                    uint32_t payloadBytes = 0;
                    if (!ReadRaw(inFile, &version) || !ReadRaw(inFile, &payloadBytes))
                        break;

                    if (version != kMeshVGeomVersion)
                    {
                        if (HasRemainingBytes(inFile, payloadBytes))
                        {
                            inFile.seekg(static_cast<std::streamoff>(payloadBytes), std::ios::cur);
                            continue;
                        }
                        break;
                    }

                    if (!HasRemainingBytes(inFile, payloadBytes))
                        break;

                    const std::streampos chunkEnd = inFile.tellg() + static_cast<std::streamoff>(payloadBytes);
                    uint32_t instCount = 0;
                    if (!ReadRaw(inFile, &instCount))
                        break;

                    const auto &instances = mesh->GetMeshInstances();
                    for (uint32_t instIdx = 0; instIdx < instCount; ++instIdx)
                    {
                        uint8_t flag = 0u;
                        if (!ReadRaw(inFile, &flag))
                            break;
                        if (flag == 0u)
                            continue;

                        uint32_t clusterCount = 0, clusterVertCount = 0, clusterTriBytes = 0;
                        uint32_t maxLodLevel = 0, leafClusterCount = 0;
                        uint32_t rawBytes = 0, compBytes = 0;
                        if (!ReadRaw(inFile, &clusterCount) ||
                            !ReadRaw(inFile, &clusterVertCount) ||
                            !ReadRaw(inFile, &clusterTriBytes) ||
                            !ReadRaw(inFile, &maxLodLevel) ||
                            !ReadRaw(inFile, &leafClusterCount) ||
                            !ReadRaw(inFile, &rawBytes) ||
                            !ReadRaw(inFile, &compBytes))
                        {
                            break;
                        }

                        if (!HasRemainingBytes(inFile, compBytes))
                            break;

                        std::vector<std::byte> compressed(compBytes);
                        if (compBytes > 0u && !ReadRaw(inFile, compressed.data(), compBytes))
                            break;

                        if constexpr (std::is_same_v<MeshType_T, StaticMesh>)
                        {
                            const size_t expectedClusterBytes = static_cast<size_t>(clusterCount) * sizeof(VirtualClusterGPU);
                            const size_t expectedVertBytes = static_cast<size_t>(clusterVertCount) * sizeof(uint32_t);
                            const size_t expectedTriBytes = static_cast<size_t>(clusterTriBytes);
                            const size_t expectedTotal = expectedClusterBytes + expectedVertBytes + expectedTriBytes;

                            if (rawBytes == expectedTotal && instIdx < instances.size() && instances[instIdx] && instances[instIdx]->GetPrimitive())
                            {
                                std::vector<std::byte> rawStream;
                                if (DecompressBytesZlib(compressed.data(), compBytes, rawBytes, rawStream) && rawStream.size() == expectedTotal)
                                {
                                    VirtualGeometryData vg{};
                                    vg.clusters.resize(clusterCount);
                                    vg.clusterVertices.resize(clusterVertCount);
                                    vg.clusterTriangles.resize(clusterTriBytes);
                                    vg.maxLodLevel = maxLodLevel;
                                    vg.leafClusterCount = leafClusterCount;

                                    const std::byte *src = rawStream.data();
                                    if (expectedClusterBytes > 0u)
                                        std::memcpy(vg.clusters.data(), src, expectedClusterBytes);
                                    src += expectedClusterBytes;
                                    if (expectedVertBytes > 0u)
                                        std::memcpy(vg.clusterVertices.data(), src, expectedVertBytes);
                                    src += expectedVertBytes;
                                    if (expectedTriBytes > 0u)
                                        std::memcpy(vg.clusterTriangles.data(), src, expectedTriBytes);

                                    instances[instIdx]->GetPrimitive()->virtualGeometry = std::move(vg);
                                }
                            }
                        }
                    }

                    inFile.seekg(chunkEnd);
                }
                else
                {
                    break;
                }
            }

            mesh->CalculateLocalAABB();

            inFile.close();
            return mesh;
        }

        static std::vector<std::byte> SerializeSkeletalAnimation(SkeletalAnimation *anim, const std::filesystem::path &filepath)
        {
            std::vector<std::byte> buffer;

            // write animation duration and ticks per second
            AppendRaw(buffer, anim->duration);
            AppendRaw(buffer, anim->ticksPerSeconds);

            // write animation name size and name
            uint32_t animationNameSize = 0;
            AppendString(buffer, anim->name, animationNameSize);

            // write channels
            uint32_t channelCount = static_cast<uint32_t>(anim->channels.size());
            AppendRaw(buffer, channelCount);

            for (const auto &[jointIndex, channel] : anim->channels)
            {
                AppendRaw(buffer, jointIndex);

                uint32_t translationFrameCount = static_cast<uint32_t>(channel.translationKeys.frames.size());
                uint32_t rotationFrameCount = static_cast<uint32_t>(channel.rotationKeys.frames.size());
                uint32_t scaleFrameCountFrameCount = static_cast<uint32_t>(channel.scaleKeys.frames.size());

                // write total frame data size for validation
                uint32_t framesDataSize =
                    translationFrameCount * sizeof(KeyFrame<glm::vec3>)
                    + rotationFrameCount * sizeof(KeyFrame<glm::quat>)
                    + scaleFrameCountFrameCount * sizeof(KeyFrame<glm::vec3>);

                AppendRaw(buffer, framesDataSize);

                // Write Translation frames
                AppendRaw(buffer, translationFrameCount);

                for (const auto &frame : channel.translationKeys.frames)
                {
                    AppendRaw(buffer, frame.Value);
                    AppendRaw(buffer, frame.Timestamp);
                }

                // Write Rotation frames
                AppendRaw(buffer, rotationFrameCount);

                for (const auto &frame : channel.rotationKeys.frames)
                {
                    AppendRaw(buffer, frame.Value);
                    AppendRaw(buffer, frame.Timestamp);
                }

                // Write Scale frames
                AppendRaw(buffer, scaleFrameCountFrameCount);

                for (const auto &frame : channel.scaleKeys.frames)
                {
                    AppendRaw(buffer, frame.Value);
                    AppendRaw(buffer, frame.Timestamp);
                }
            }

            AppendRaw(buffer, (uint64_t)anim->GetSkeletonHandle());

            // Optional trailing event chunk. Older readers safely ignore it and
            // older files simply end after the skeleton handle.
            constexpr uint32_t kTimelineEventMagic = 0x544E5645; // "EVNT"
            AppendRaw(buffer, kTimelineEventMagic);
            const uint32_t eventCount = static_cast<uint32_t>(anim->timelineEvents.size());
            AppendRaw(buffer, eventCount);
            for (const AnimationTimelineEvent &event : anim->timelineEvents)
            {
                AppendRaw(buffer, event.normalizedTime);
                const uint8_t action = static_cast<uint8_t>(event.action);
                AppendRaw(buffer, action);
                uint32_t nameSize = 0;
                AppendString(buffer, event.name, nameSize);
                AppendRaw(buffer, static_cast<uint64_t>(event.GetAudioHandle()));
                AppendRaw(buffer, static_cast<uint64_t>(event.GetCallbackAsset()));
            }

            // Append root motion & in place
            AppendRaw(buffer, anim->rootMotion);
            AppendRaw(buffer, anim->inPlace);

            // Optional trailing joint-name chunk (v2): enables index-independent retargeting across rigs.
            constexpr uint32_t kJointNamesMagic = 0x4D544E4A; // "JNTM"
            AppendRaw(buffer, kJointNamesMagic);
            const uint32_t jointNameCount = static_cast<uint32_t>(anim->channels.size());
            AppendRaw(buffer, jointNameCount);
            for (const auto &[jointIndex, channel] : anim->channels)
            {
                AppendRaw(buffer, jointIndex);
                uint32_t nameSize = 0;
                AppendString(buffer, channel.jointName, nameSize);
            }

            // Optional trailing notify-extension chunk (v3): bone-attached audio fields + AnimNotifyState ranges.
            constexpr uint32_t kNotifyExtMagic = 0x5845544E; // "NTEX"
            AppendRaw(buffer, kNotifyExtMagic);
            const uint32_t extEventCount = static_cast<uint32_t>(anim->timelineEvents.size());
            AppendRaw(buffer, extEventCount);
            for (const AnimationTimelineEvent &event : anim->timelineEvents)
            {
                uint32_t sockSize = 0;
                AppendString(buffer, event.socketOrBoneName, sockSize);
                AppendRaw(buffer, event.volumeMultiplier);
                AppendRaw(buffer, event.pitchVariance);
                AppendRaw(buffer, event.surfaceLookup);
            }
            const uint32_t notifyStateCount = static_cast<uint32_t>(anim->notifyStates.size());
            AppendRaw(buffer, notifyStateCount);
            for (const auto &[nsName, ns] : anim->notifyStates)
            {
                uint32_t nsSize = 0;
                AppendString(buffer, nsName, nsSize);
                AppendRaw(buffer, ns.startTime);
                AppendRaw(buffer, ns.endTime);
            }

            return WriteIgniteBinaryAtomic(filepath, AssetType::SkeletalAnimation, anim->handle, buffer, 1, IGN_ASSET_FLAG_NONE);
        }

        static Ref<SkeletalAnimation> DeserializeSkeletalAnimation(const std::filesystem::path &filepath)
        {
            std::ifstream inFile(filepath, std::ios::binary);

            if (!inFile)
            {
                throw std::runtime_error("Cannot open animation file " + filepath.string());
            }

            IgniteAssetHeader hdr{};
            if (!ReadAndValidateHeader(inFile, AssetType::SkeletalAnimation, hdr))
            {
                return nullptr;
            }

            Ref<SkeletalAnimation> anim = CreateRef<SkeletalAnimation>();
            anim->handle = AssetHandle(hdr.assetHandle);

            // read animation duration and ticks per second
            ReadRaw(inFile, &anim->duration);
            ReadRaw(inFile, &anim->ticksPerSeconds);

            // read animation name size and the name
            uint32_t animationNameSize = 0;
            ReadRaw(inFile, &animationNameSize);
            anim->name = ReadString(inFile, animationNameSize);

            // read channel count
            uint32_t channelCount = 0;
            ReadRaw(inFile, &channelCount);

            anim->channels.reserve(channelCount);

            for (uint32_t channelIdx = 0; channelIdx < channelCount; ++channelIdx)
            {
                // read joint index
                int jointIndex = -1;
                ReadRaw(inFile, &jointIndex);

                AnimationChannel channel{};

                // read total frame data in bytes (translation + rotation + scale) for validation
                uint32_t expectedTotalSize = 0;
                ReadRaw(inFile, &expectedTotalSize);

                uint32_t totalChannelByteSize = 0;

                // process translation keys
                uint32_t translationFrameCount = 0;
                ReadRaw(inFile, &translationFrameCount);

                channel.translationKeys.frames.reserve(translationFrameCount);
                for (uint32_t frameIdx = 0; frameIdx < translationFrameCount; ++frameIdx)
                {
                    KeyFrame<glm::vec3> frame{};

                    ReadRaw(inFile, &frame.Value);
                    ReadRaw(inFile, &frame.Timestamp);

                    totalChannelByteSize += sizeof(frame);

                    channel.translationKeys.frames.push_back(frame);
                }

                // process rotation keys
                uint32_t rotationFrameCount = 0;
                ReadRaw(inFile, &rotationFrameCount);

                channel.rotationKeys.frames.reserve(rotationFrameCount);
                for (uint32_t frameIdx = 0; frameIdx < rotationFrameCount; ++frameIdx)
                {
                    KeyFrame<glm::quat> frame{};

                    ReadRaw(inFile, &frame.Value);
                    ReadRaw(inFile, &frame.Timestamp);

                    totalChannelByteSize += sizeof(frame);

                    channel.rotationKeys.frames.push_back(frame);
                }

                // process scale keys
                uint32_t scaleFrameCount = 0;
                ReadRaw(inFile, &scaleFrameCount);

                channel.scaleKeys.frames.reserve(scaleFrameCount);
                for (uint32_t frameIdx = 0; frameIdx < scaleFrameCount; ++frameIdx)
                {
                    KeyFrame<glm::vec3> frame{};

                    ReadRaw(inFile, &frame.Value);
                    ReadRaw(inFile, &frame.Timestamp);

                    totalChannelByteSize += sizeof(frame);

                    channel.scaleKeys.frames.push_back(frame);
                }

                LOG_ASSERT(expectedTotalSize == totalChannelByteSize,
                    "Corrupt animation data expected channel size {}, got {}",
                    expectedTotalSize, totalChannelByteSize);

                anim->channels[jointIndex] = channel;
            }

            uint64_t skeletonHandle = 0;
            if (ReadRaw(inFile, &skeletonHandle) && skeletonHandle != 0)
            {
                anim->SetSkeletonHandle(AssetHandle(skeletonHandle));
            }

            constexpr uint32_t kTimelineEventMagic = 0x544E5645; // "EVNT"
            uint32_t eventMagic = 0;
            if (ReadRaw(inFile, &eventMagic) && eventMagic == kTimelineEventMagic)
            {
                uint32_t eventCount = 0;
                if (!ReadRaw(inFile, &eventCount) || eventCount > 65536)
                    throw std::runtime_error("Corrupt animation timeline event data");
                anim->timelineEvents.reserve(eventCount);
                for (uint32_t i = 0; i < eventCount; ++i)
                {
                    AnimationTimelineEvent event;
                    uint8_t action = 0;
                    uint32_t nameSize = 0;
                    uint64_t audioHandle = 0, callbackHandle = 0;
                    if (!ReadRaw(inFile, &event.normalizedTime) || !ReadRaw(inFile, &action) || !ReadRaw(inFile, &nameSize))
                        throw std::runtime_error("Corrupt animation timeline event entry");
                    event.name = ReadString(inFile, nameSize);
                    if (!ReadRaw(inFile, &audioHandle) || !ReadRaw(inFile, &callbackHandle))
                        throw std::runtime_error("Corrupt animation timeline event handles");
                    event.action = static_cast<AnimationTimelineEvent::Action>(action);
                    event.SetAudioHandle(AssetHandle(audioHandle));
                    event.SetCallbackAsset(AssetHandle(callbackHandle));
                    event.normalizedTime = std::clamp(event.normalizedTime, 0.0f, 1.0f);
                    anim->timelineEvents.push_back(std::move(event));
                }
            }

            bool rootMotion = false;
            if (ReadRaw(inFile, &rootMotion, sizeof(rootMotion)))
            {
                anim->rootMotion = rootMotion;
            }

            bool inPlace = false;
            if (ReadRaw(inFile, &inPlace, sizeof(inPlace)))
            {
                anim->inPlace = inPlace;
            }

            // Optional trailing joint-name chunk (v2).
            constexpr uint32_t kJointNamesMagic = 0x4D544E4A; // "JNTM"
            uint32_t jointNamesMagic = 0;
            if (ReadRaw(inFile, &jointNamesMagic) && jointNamesMagic == kJointNamesMagic)
            {
                uint32_t jointNameCount = 0;
                if (ReadRaw(inFile, &jointNameCount) && jointNameCount <= 65536)
                {
                    for (uint32_t i = 0; i < jointNameCount; ++i)
                    {
                        int chJointIndex = -1;
                        uint32_t nameSize = 0;
                        if (!ReadRaw(inFile, &chJointIndex) || !ReadRaw(inFile, &nameSize) || nameSize > 4096)
                            break;
                        std::string jName = ReadString(inFile, nameSize);
                        if (auto it = anim->channels.find(chJointIndex); it != anim->channels.end())
                        {
                            it->second.jointName = std::move(jName);
                        }
                    }
                }
            }

            // Optional trailing notify-extension chunk (v3).
            constexpr uint32_t kNotifyExtMagic = 0x5845544E; // "NTEX"
            uint32_t notifyExtMagic = 0;
            if (ReadRaw(inFile, &notifyExtMagic) && notifyExtMagic == kNotifyExtMagic)
            {
                uint32_t extEventCount = 0;
                if (ReadRaw(inFile, &extEventCount) && extEventCount <= 65536)
                {
                    for (uint32_t i = 0; i < extEventCount; ++i)
                    {
                        uint32_t sockSize = 0;
                        if (!ReadRaw(inFile, &sockSize) || sockSize > 4096) break;
                        std::string sock = ReadString(inFile, sockSize);
                        float vol = 1.0f, pitchVar = 0.0f;
                        bool surf = false;
                        if (!ReadRaw(inFile, &vol) || !ReadRaw(inFile, &pitchVar) || !ReadRaw(inFile, &surf))
                            break;
                        if (i < anim->timelineEvents.size())
                        {
                            anim->timelineEvents[i].socketOrBoneName = std::move(sock);
                            anim->timelineEvents[i].volumeMultiplier = vol;
                            anim->timelineEvents[i].pitchVariance = pitchVar;
                            anim->timelineEvents[i].surfaceLookup = surf;
                        }
                    }
                }
                uint32_t notifyStateCount = 0;
                if (ReadRaw(inFile, &notifyStateCount) && notifyStateCount <= 65536)
                {
                    for (uint32_t i = 0; i < notifyStateCount; ++i)
                    {
                        uint32_t nsSize = 0;
                        if (!ReadRaw(inFile, &nsSize) || nsSize > 4096) break;
                        std::string nsName = ReadString(inFile, nsSize);
                        float startT = 0.0f, endT = 0.0f;
                        if (!ReadRaw(inFile, &startT) || !ReadRaw(inFile, &endT))
                            break;
                        if (!nsName.empty())
                            anim->notifyStates[nsName] = AnimNotif(std::clamp(startT, 0.0f, 1.0f), std::clamp(endT, 0.0f, 1.0f));
                    }
                }
            }

            inFile.close();

            return anim;
        }

        static std::vector<std::byte> SerializeSkeleton(Skeleton *skeleton, const std::filesystem::path &filepath)
        {
            std::vector<std::byte> buffer;

            // write joint count
            uint32_t jointCount = static_cast<uint32_t>(skeleton->joints.size());
            AppendRaw(buffer, jointCount);

            // build the string table and map: joint name -> offset in string table
            std::string stringTable;
            std::unordered_map<std::string, uint32_t> nameOffsets;

            for (const Joint &joint : skeleton->joints)
            {
                if (!nameOffsets.contains(joint.name))
                {
                    uint32_t offset = static_cast<uint32_t>(stringTable.size());
                    nameOffsets[joint.name] = offset;
                    stringTable += joint.name;
                    stringTable += '\0'; // Null-terminate
                }
            }

            for (const JointSocket &socket : skeleton->sockets)
            {
                if (!nameOffsets.contains(socket.name))
                {
                    uint32_t offset = static_cast<uint32_t>(stringTable.size());
                    nameOffsets[socket.name] = offset;
                    stringTable += socket.name;
                    stringTable += '\0';
                }
            }

            for (const Joint &joint : skeleton->joints)
            {
                DiskJoint dj{};
                dj.nameOffset = nameOffsets[joint.name];
                dj.id = joint.id;
                dj.parentId = joint.parentJointId;

                // store inverse bindpose in column-major order
                std::memcpy(dj.inverseBindPose, &joint.inverseBindPose[0].x, sizeof(float) * 16);
                std::memcpy(dj.localTransform, &joint.localTransform[0].x, sizeof(float) * 16);

                AppendRaw(buffer, dj);
            }

            // write string table size and data
            uint32_t stringSize = static_cast<uint32_t>(stringTable.size());
            AppendRaw(buffer, stringSize);

            AppendBytes(buffer, stringTable.data(), stringSize);

            // sockets
            uint32_t socketCount = static_cast<uint32_t>(skeleton->sockets.size());
            AppendRaw(buffer, socketCount);
            for (const JointSocket &socket : skeleton->sockets)
            {
                DiskSocket ds{};
                ds.nameOffset = nameOffsets[socket.name];
                ds.parentId = socket.parentJointId;

                ds.translation[0] = socket.local.translation.x;
                ds.translation[1] = socket.local.translation.y;
                ds.translation[2] = socket.local.translation.z;

                ds.rotation[0] = socket.local.rotation.x;
                ds.rotation[1] = socket.local.rotation.y;
                ds.rotation[2] = socket.local.rotation.z;
                ds.rotation[3] = socket.local.rotation.w;

                ds.scale[0] = socket.local.scale.x;
                ds.scale[1] = socket.local.scale.y;
                ds.scale[2] = socket.local.scale.z;

                AppendRaw(buffer, ds);
            }

            return WriteIgniteBinaryAtomic(filepath, AssetType::Skeleton, skeleton->handle, buffer, 1, IGN_ASSET_FLAG_NONE);
        }

        static Ref<Skeleton> DeserializeSkeleton(const std::filesystem::path &filepath)
        {
            std::ifstream inFile(filepath, std::ios::binary);

            if (!inFile)
            {
                throw std::runtime_error("Cannot open skeleton file " + filepath.string());
            }

            IgniteAssetHeader hdr{};
            if (!ReadAndValidateHeader(inFile, AssetType::Skeleton, hdr))
            {
                return nullptr;
            }

            Ref<Skeleton> skeleton = CreateRef<Skeleton>();
            skeleton->handle = AssetHandle(hdr.assetHandle);

            // read joint count
            uint32_t jointCount = 0;
            if (!ReadRaw(inFile, &jointCount) || !HasRemainingBytes(inFile, jointCount * sizeof(DiskJoint)))
            {
                throw std::runtime_error("Corrupt file: invalid joint count");
            }

            // read disk joint array
            std::vector<DiskJoint> diskJoints(jointCount);
			ReadRaw(inFile, diskJoints.data(), sizeof(DiskJoint) * jointCount);

            // read string table
            uint32_t stringTableSize = 0;
            ReadRaw(inFile, &stringTableSize);

            std::vector<char> stringTable(stringTableSize); // owns the bytes
            ReadRaw(inFile, stringTable.data(), stringTableSize);

            skeleton->joints.reserve(jointCount);

            for (const DiskJoint &dj : diskJoints)
            {
                if (dj.nameOffset >= stringTableSize)
                {
                    throw std::runtime_error("Corrupt file: nameOffset out of range");
                }

                const char *namePtr = stringTable.data() + dj.nameOffset;
                size_t maxLen = (size_t)(stringTableSize - dj.nameOffset);
                size_t actualLen = 0;
                while (actualLen < maxLen && namePtr[actualLen] != '\0')
                {
                    actualLen++;
                }
                if (actualLen == maxLen)
                {
                    throw std::runtime_error("Corrupt file: string in table is not null-terminated");
                }

                std::string jointName = std::string(namePtr, actualLen);

                Joint joint{};
                joint.name = jointName;
                joint.id = dj.id;
                joint.parentJointId = dj.parentId;
                joint.globalTransform = glm::mat4(1.0f);

                std::memcpy(&joint.inverseBindPose[0].x, dj.inverseBindPose, sizeof(float) * 16);
                std::memcpy(&joint.localTransform[0].x, dj.localTransform, sizeof(float) * 16);
                Transform::Decompose(joint.localTransform, joint.defaultTransform);
                skeleton->joints.push_back(std::move(joint));

                skeleton->nameToJointMap[jointName] = joint.id;
            }

            uint32_t socketCount = 0;
            ReadRaw(inFile, &socketCount);

            std::vector<DiskSocket> diskSockets(socketCount);
            if (socketCount > 0)
            {
                ReadRaw(inFile, diskSockets.data(), sizeof(DiskSocket) * socketCount);
            }

            skeleton->sockets.reserve(socketCount);
            for (const DiskSocket &ds : diskSockets)
            {
                if (ds.nameOffset >= stringTableSize)
                {
                    continue;
                }

                const char *socketNamePtr = stringTable.data() + ds.nameOffset;
                JointSocket socket{};
                socket.name = std::string(socketNamePtr);
                socket.parentJointId = ds.parentId;
                socket.local.translation = glm::vec3(ds.translation[0], ds.translation[1], ds.translation[2]);
                socket.local.rotation = glm::quat(ds.rotation[3], ds.rotation[0], ds.rotation[1], ds.rotation[2]);
                socket.local.scale = glm::vec3(ds.scale[0], ds.scale[1], ds.scale[2]);

                skeleton->socketNameToIndex[socket.name] = static_cast<int32_t>(skeleton->sockets.size());
                skeleton->sockets.push_back(std::move(socket));
            }

            skeleton->UpdateGlobalTransforms();
            inFile.close();

            return skeleton;
        }

        static bool SerializeThumbnail(const ThumbnailBinaryData &data, const std::filesystem::path &filepath)
        {
            if (filepath.empty() || data.width == 0 || data.height == 0 || data.channels == 0)
                return false;

            const size_t expectedPixelBytes = static_cast<size_t>(data.width) * static_cast<size_t>(data.height) * static_cast<size_t>(data.channels);
            if (data.pixels.size() != expectedPixelBytes)
                return false;

            std::error_code ec;
            if (filepath.has_parent_path())
            {
                std::filesystem::create_directories(filepath.parent_path(), ec);
                if (ec)
                    return false;
            }

            static constexpr char kMagic[4] = { 'T', 'H', 'M', 'B' };
            static constexpr uint32_t kVersion = 1;

            std::vector<std::byte> buffer;
            buffer.reserve(4 + sizeof(uint32_t) * 5 + sizeof(int64_t) + sizeof(uint64_t) + expectedPixelBytes);

            AppendBytes(buffer, kMagic, sizeof(kMagic));
            AppendRaw(buffer, kVersion);
            AppendRaw(buffer, data.width);
            AppendRaw(buffer, data.height);
            AppendRaw(buffer, data.channels);
            AppendRaw(buffer, data.sourceTimestamp);
            AppendRaw(buffer, data.assetHandle);

            const uint32_t pixelByteSize = static_cast<uint32_t>(expectedPixelBytes);
            AppendRaw(buffer, pixelByteSize);
            AppendBytes(buffer, data.pixels.data(), expectedPixelBytes);

            std::filesystem::path tempPath = filepath;
            tempPath += ".tmp";

            {
                std::ofstream of(tempPath, std::ios::binary | std::ios::trunc);
                if (!of.is_open())
                    return false;

                of.write(reinterpret_cast<const char *>(buffer.data()), static_cast<std::streamsize>(buffer.size()));
                if (!of.good())
                {
                    of.close();
                    std::filesystem::remove(tempPath, ec);
                    return false;
                }
            }

            std::filesystem::rename(tempPath, filepath, ec);
            if (ec)
            {
                // On Windows, rename fails if target exists; replace via remove + rename fallback
                std::error_code removeEc;
                std::filesystem::remove(filepath, removeEc);
                ec.clear();
                std::filesystem::rename(tempPath, filepath, ec);
                if (ec)
                {
                    std::filesystem::remove(tempPath, removeEc);
                    return false;
                }
            }

            return true;
        }

        static bool DeserializeThumbnail(const std::filesystem::path &filepath, ThumbnailBinaryData &outData)
        {
            outData = {};
            if (filepath.empty())
                return false;

            std::error_code ec;
            if (!std::filesystem::exists(filepath, ec) || ec)
                return false;

            std::ifstream inFile(filepath, std::ios::binary);
            if (!inFile.is_open())
                return false;

            char magic[4] = {};
            if (!ReadRaw(inFile, magic, sizeof(magic)) || std::memcmp(magic, "THMB", 4) != 0)
                return false;

            uint32_t version = 0;
            if (!ReadRaw(inFile, &version) || version != 1)
                return false;

            ThumbnailBinaryData parsed{};
            uint32_t pixelByteSize = 0;
            if (!ReadRaw(inFile, &parsed.width) ||
                !ReadRaw(inFile, &parsed.height) ||
                !ReadRaw(inFile, &parsed.channels) ||
                !ReadRaw(inFile, &parsed.sourceTimestamp) ||
                !ReadRaw(inFile, &parsed.assetHandle) ||
                !ReadRaw(inFile, &pixelByteSize))
            {
                return false;
            }

            if (parsed.width == 0 || parsed.height == 0 || parsed.width > 2048 || parsed.height > 2048 || parsed.channels != 4)
                return false;

            const size_t expectedPixelBytes = static_cast<size_t>(parsed.width) * static_cast<size_t>(parsed.height) * static_cast<size_t>(parsed.channels);
            if (pixelByteSize != expectedPixelBytes || !HasRemainingBytes(inFile, expectedPixelBytes))
                return false;

            parsed.pixels.resize(expectedPixelBytes);
            if (!ReadRaw(inFile, parsed.pixels.data(), expectedPixelBytes))
                return false;

            outData = std::move(parsed);
            return true;
        }
    };
}

#endif
