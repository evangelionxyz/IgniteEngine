// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"

#include "asset_json_exporter.hpp"

#include "ignite/core/asset_types.hpp"
#include "ignite/core/vfs/pack_file_system.hpp"
#include "ignite/graphics/ixtex_format.hpp"
#include "ignite/serializer/binary_serializer.hpp"
#include "ignite/terrain/terrain.hpp"

#include <zlib.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <limits>
#include <vector>

namespace ignite
{
    namespace
    {
        constexpr const char *kExportSchema = "ignite.asset.export.v1";
        constexpr size_t kMaxExportDecompressedBytes = 256ull * 1024ull * 1024ull;

        void SetError(std::string *outError, const std::string &msg)
        {
            if (outError)
                *outError = msg;
        }

        const char *TextureUsageToString(TextureUsage usage) noexcept
        {
            switch (usage)
            {
                case TextureUsage::DefaultColor: return "DefaultColor";
                case TextureUsage::ColorAlpha:   return "ColorAlpha";
                case TextureUsage::NormalMap:    return "NormalMap";
                case TextureUsage::MaskLinear:   return "MaskLinear";
                case TextureUsage::ORMPacked:    return "ORMPacked";
                case TextureUsage::HDR:          return "HDR";
                case TextureUsage::UI2D:         return "UI2D";
                default:                         return "Unknown";
            }
        }

        const char *TextureQualityToString(TextureCompressionQuality q) noexcept
        {
            switch (q)
            {
                case TextureCompressionQuality::Fast:   return "Fast";
                case TextureCompressionQuality::Normal: return "Normal";
                case TextureCompressionQuality::High:   return "High";
                default:                                return "Unknown";
            }
        }

        struct ByteCursor
        {
            const uint8_t *data = nullptr;
            size_t size = 0;
            size_t offset = 0;

            size_t Remaining() const noexcept
            {
                return offset <= size ? size - offset : 0;
            }

            template <typename T>
            bool Read(T &out) noexcept
            {
                if (sizeof(T) > Remaining())
                    return false;
                std::memcpy(&out, data + offset, sizeof(T));
                offset += sizeof(T);
                return true;
            }

            bool ReadBytes(void *dst, size_t count) noexcept
            {
                if (count > Remaining())
                    return false;
                if (count > 0 && dst)
                    std::memcpy(dst, data + offset, count);
                offset += count;
                return true;
            }

            bool Skip(size_t count) noexcept
            {
                if (count > Remaining())
                    return false;
                offset += count;
                return true;
            }

            bool ReadLengthPrefixedString(std::string &out)
            {
                uint32_t strSize = 0;
                if (!Read(strSize))
                    return false;
                if (strSize == 0)
                {
                    out.clear();
                    return true;
                }
                if (strSize > 1024u * 1024u || strSize > Remaining())
                    return false;
                const char *src = reinterpret_cast<const char *>(data + offset);
                size_t len = 0;
                while (len < strSize && src[len] != '\0')
                    ++len;
                out.assign(src, len);
                offset += strSize;
                return true;
            }
        };

        bool ReadAssetBytes(const std::filesystem::path &assetPath, std::vector<uint8_t> &outBytes, std::string *outError)
        {
            std::error_code ec;
            if (std::filesystem::exists(assetPath, ec) && !ec)
            {
                std::ifstream inFile(assetPath, std::ios::binary | std::ios::ate);
                if (!inFile.is_open())
                {
                    SetError(outError, "Failed to open asset file: " + assetPath.string());
                    return false;
                }
                const std::streampos endPos = inFile.tellg();
                if (endPos < 0)
                {
                    SetError(outError, "Failed to determine file size: " + assetPath.string());
                    return false;
                }
                const size_t fileSize = static_cast<size_t>(endPos);
                outBytes.resize(fileSize);
                inFile.seekg(0, std::ios::beg);
                if (fileSize > 0)
                    inFile.read(reinterpret_cast<char *>(outBytes.data()), static_cast<std::streamsize>(fileSize));
                if (!inFile.good() && fileSize > 0)
                {
                    SetError(outError, "Failed to read asset file: " + assetPath.string());
                    return false;
                }
                return true;
            }

            if (vfs::VfsReadFileBytes(assetPath, outBytes))
                return true;

            SetError(outError, "Asset file does not exist: " + assetPath.string());
            return false;
        }

        bool ExportCborAsset(
            const IgniteAssetHeader &hdr,
            const std::vector<uint8_t> &fileBytes,
            nlohmann::json &outDoc,
            std::string *outError)
        {
            if (hdr.payloadOffset > fileBytes.size() || hdr.payloadSize > fileBytes.size() - hdr.payloadOffset)
            {
                SetError(outError, "IGNA CBOR payload bounds exceed file size");
                return false;
            }

            const uint8_t *payload = fileBytes.data() + hdr.payloadOffset;
            const size_t payloadSize = static_cast<size_t>(hdr.payloadSize);

            if (hdr.payloadChecksum != 0)
            {
                const uint32_t actualCrc = ComputeCRC32(payload, payloadSize);
                if (actualCrc != hdr.payloadChecksum)
                {
                    SetError(outError, "IGNA CBOR payload CRC32 mismatch");
                    return false;
                }
            }

            try
            {
                nlohmann::json decoded;
                if ((hdr.flags & IGN_ASSET_FLAG_ZLIB_COMPRESSED) != 0)
                {
                    if (hdr.uncompressedSize > kMaxExportDecompressedBytes ||
                        hdr.uncompressedSize > static_cast<uint64_t>(std::numeric_limits<uLongf>::max()) ||
                        payloadSize > static_cast<size_t>(std::numeric_limits<uLong>::max()))
                    {
                        SetError(outError, "IGNA CBOR uncompressed payload exceeds safety limit");
                        return false;
                    }

                    std::vector<uint8_t> raw(static_cast<size_t>(hdr.uncompressedSize));
                    uLongf destLen = static_cast<uLongf>(raw.size());
                    if (hdr.uncompressedSize > 0)
                    {
                        if (uncompress(reinterpret_cast<Bytef *>(raw.data()), &destLen,
                                       reinterpret_cast<const Bytef *>(payload), static_cast<uLong>(payloadSize)) != Z_OK)
                        {
                            SetError(outError, "Zlib decompression failed for IGNA CBOR payload");
                            return false;
                        }
                        raw.resize(destLen);
                    }
                    decoded = nlohmann::json::from_cbor(raw);
                }
                else
                {
                    decoded = nlohmann::json::from_cbor(payload, payload + payloadSize);
                }

                outDoc["sourceFormat"] = "igna-cbor";
                outDoc["header"] = AssetJsonExporter::HeaderToJson(hdr);
                outDoc["payload"] = std::move(decoded);
                return true;
            }
            catch (const std::exception &e)
            {
                SetError(outError, std::string("Failed to decode CBOR payload: ") + e.what());
                return false;
            }
        }

        bool ExportIxTexAsset(
            const IgniteAssetHeader &hdr,
            const std::vector<uint8_t> &fileBytes,
            nlohmann::json &outDoc,
            std::string *outError)
        {
            IgniteAssetHeader parsedHdr{};
            IxTexMetadataHeader meta{};
            std::vector<IxTexMipEntry> mipTable;
            std::vector<MipLevelData> tailMips;

            if (!IxTexIO::ReadHeaderAndTailFromMemory(
                    fileBytes.data(), fileBytes.size(),
                    parsedHdr, meta, mipTable, tailMips, outError))
            {
                return false;
            }

            nlohmann::json textureJson = {
                { "addressU", meta.addressU },
                { "addressV", meta.addressV },
                { "addressW", meta.addressW },
                { "arraySize", meta.arraySize },
                { "blockSizeBytes", meta.blockSizeBytes },
                { "depth", meta.depth },
                { "dimension", meta.dimension },
                { "editorFooterOffset", meta.editorFooterOffset },
                { "editorFooterSize", meta.editorFooterSize },
                { "filterLinear", meta.filterLinear != 0 },
                { "format", meta.nriFormat },
                { "height", meta.height },
                { "isCubeMap", meta.isCubeMap != 0 },
                { "isSRGB", meta.isSRGB != 0 },
                { "mipCount", meta.mipCount },
                { "tailBlobOffset", meta.tailBlobOffset },
                { "tailBlobSize", meta.tailBlobSize },
                { "tailMipOffset", meta.tailMipOffset },
                { "usage", TextureUsageToString(static_cast<TextureUsage>(meta.usage)) },
                { "width", meta.width },
            };

            nlohmann::json mipsJson = nlohmann::json::array();
            for (size_t i = 0; i < mipTable.size(); ++i)
            {
                const IxTexMipEntry &entry = mipTable[i];
                uint32_t mipCrc = 0;
                if (entry.diskSize > 0)
                {
                    if (entry.fileOffset > fileBytes.size() || entry.diskSize > fileBytes.size() - entry.fileOffset)
                    {
                        SetError(outError, "IxTex mip entry offset/size out of bounds");
                        return false;
                    }
                    mipCrc = ComputeCRC32(fileBytes.data() + entry.fileOffset, entry.diskSize);
                }

                mipsJson.push_back({
                    { "crc32", mipCrc },
                    { "diskSize", entry.diskSize },
                    { "flags", entry.flags },
                    { "height", entry.height },
                    { "index", i },
                    { "rawSize", entry.rawSize },
                    { "rowPitch", entry.rowPitch },
                    { "slicePitch", entry.slicePitch },
                    { "width", entry.width },
                });
            }

            outDoc["sourceFormat"] = "igna-ixtex";
            outDoc["header"] = AssetJsonExporter::HeaderToJson(hdr);
            outDoc["texture"] = std::move(textureJson);
            outDoc["mips"] = std::move(mipsJson);

            if ((hdr.flags & IGN_ASSET_FLAG_HAS_EDITOR_META) != 0 && meta.editorFooterSize > 0)
            {
                IxTexEditorFooter footer;
                if (IxTexIO::ReadEditorFooterFromMemory(fileBytes.data(), fileBytes.size(), footer, nullptr))
                {
                    outDoc["editorFooter"] = {
                        { "flip", footer.flip != 0 },
                        { "isSRGB", footer.isSRGB != 0 },
                        { "maxDim", footer.maxDim },
                        { "quality", TextureQualityToString(footer.quality) },
                        { "sourceHash", footer.sourceHash },
                        { "sourcePath", footer.sourcePath },
                        { "usage", TextureUsageToString(footer.usage) },
                    };
                }
            }

            return true;
        }

        bool ExportTerrainAsset(
            const IgniteAssetHeader &hdr,
            const std::vector<uint8_t> &fileBytes,
            nlohmann::json &outDoc,
            std::string *outError)
        {
            if (hdr.payloadOffset > fileBytes.size() || hdr.payloadSize > fileBytes.size() - hdr.payloadOffset)
            {
                SetError(outError, "IGNA terrain payload bounds exceed file size");
                return false;
            }

            ByteCursor cur{
                fileBytes.data() + hdr.payloadOffset,
                static_cast<size_t>(hdr.payloadSize),
                0
            };

            uint32_t res = 0, splatRes = 0, tileSize = 0;
            float worldSize = 0.0f, maxHeight = 0.0f;
            uint64_t heightmapTextureHandle = 0;
            uint32_t layerCount = 0, foliageCount = 0, persistentMipRes = 0;

            if (!cur.Read(res) || !cur.Read(splatRes) || !cur.Read(tileSize) ||
                !cur.Read(worldSize) || !cur.Read(maxHeight) || !cur.Read(heightmapTextureHandle) ||
                !cur.Read(layerCount) || !cur.Read(foliageCount) || !cur.Read(persistentMipRes))
            {
                SetError(outError, "Truncated terrain metadata header");
                return false;
            }

            nlohmann::json layersJson = nlohmann::json::array();
            for (uint32_t i = 0; i < layerCount; ++i)
            {
                std::string name;
                uint64_t albedoHandle = 0, normalHandle = 0, ormHandle = 0;
                glm::vec4 tint{};
                float uvScale = 0.0f, triplanarThreshold = 0.0f, heightContrast = 0.0f;
                TerrainLayerRule rule{};

                if (!cur.ReadLengthPrefixedString(name) ||
                    !cur.Read(albedoHandle) || !cur.Read(normalHandle) || !cur.Read(ormHandle) ||
                    !cur.Read(tint) || !cur.Read(uvScale) || !cur.Read(triplanarThreshold) ||
                    !cur.Read(heightContrast) || !cur.Read(rule))
                {
                    SetError(outError, "Truncated terrain layer metadata");
                    return false;
                }

                layersJson.push_back({
                    { "albedoHandle", albedoHandle },
                    { "heightContrast", heightContrast },
                    { "name", name },
                    { "normalHandle", normalHandle },
                    { "ormHandle", ormHandle },
                    { "rule", {
                        { "heightBlend", rule.heightBlend },
                        { "maxHeightNorm", rule.maxHeightNorm },
                        { "maxSlopeDeg", rule.maxSlopeDeg },
                        { "minHeightNorm", rule.minHeightNorm },
                        { "minSlopeDeg", rule.minSlopeDeg },
                        { "noiseBreakup", rule.noiseBreakup },
                        { "priority", rule.priority },
                        { "ruleWeight", rule.ruleWeight },
                        { "slopeBlendDeg", rule.slopeBlendDeg },
                    }},
                    { "tint", { tint.x, tint.y, tint.z, tint.w } },
                    { "triplanarThreshold", triplanarThreshold },
                    { "uvScale", uvScale },
                });
            }

            nlohmann::json foliageJson = nlohmann::json::array();
            for (uint32_t i = 0; i < foliageCount; ++i)
            {
                std::string name;
                uint32_t scatterMode = 0;
                uint64_t meshHandles[3]{};
                float lodDistances[3]{};
                float maxDrawDistance = 0.0f;
                uint64_t materialHandle = 0;
                float densityPerSqMeter = 0.0f, minScale = 0.0f, maxScale = 0.0f, alignToNormal = 0.0f;
                uint8_t randomYaw = 0;
                float randomPitchDeg = 0.0f;
                uint32_t allowedSplatMask = 0;
                float minSplatWeight = 0.0f, minSlopeDeg = 0.0f, maxSlopeDeg = 0.0f;
                float minHeightNorm = 0.0f, maxHeightNorm = 0.0f;
                float clusterNoiseScale = 0.0f, clusterThreshold = 0.0f;
                float windStrength = 0.0f, windSpeed = 0.0f, windGustScale = 0.0f;
                glm::vec4 subsurfaceTint{};
                float terrainColorBlend = 0.0f;
                uint8_t castShadows = 0;

                if (!cur.ReadLengthPrefixedString(name) ||
                    !cur.Read(scatterMode) ||
                    !cur.Read(meshHandles) ||
                    !cur.Read(lodDistances) ||
                    !cur.Read(maxDrawDistance) ||
                    !cur.Read(materialHandle) ||
                    !cur.Read(densityPerSqMeter) || !cur.Read(minScale) || !cur.Read(maxScale) || !cur.Read(alignToNormal) ||
                    !cur.Read(randomYaw) || !cur.Read(randomPitchDeg) ||
                    !cur.Read(allowedSplatMask) || !cur.Read(minSplatWeight) ||
                    !cur.Read(minSlopeDeg) || !cur.Read(maxSlopeDeg) ||
                    !cur.Read(minHeightNorm) || !cur.Read(maxHeightNorm) ||
                    !cur.Read(clusterNoiseScale) || !cur.Read(clusterThreshold) ||
                    !cur.Read(windStrength) || !cur.Read(windSpeed) || !cur.Read(windGustScale) ||
                    !cur.Read(subsurfaceTint) || !cur.Read(terrainColorBlend) || !cur.Read(castShadows))
                {
                    SetError(outError, "Truncated terrain foliage metadata");
                    return false;
                }

                foliageJson.push_back({
                    { "alignToNormal", alignToNormal },
                    { "allowedSplatMask", allowedSplatMask },
                    { "castShadows", castShadows != 0 },
                    { "clusterNoiseScale", clusterNoiseScale },
                    { "clusterThreshold", clusterThreshold },
                    { "densityPerSqMeter", densityPerSqMeter },
                    { "lodDistances", { lodDistances[0], lodDistances[1], lodDistances[2] } },
                    { "materialHandle", materialHandle },
                    { "maxDrawDistance", maxDrawDistance },
                    { "maxHeightNorm", maxHeightNorm },
                    { "maxScale", maxScale },
                    { "maxSlopeDeg", maxSlopeDeg },
                    { "meshHandles", { meshHandles[0], meshHandles[1], meshHandles[2] } },
                    { "minHeightNorm", minHeightNorm },
                    { "minScale", minScale },
                    { "minSlopeDeg", minSlopeDeg },
                    { "minSplatWeight", minSplatWeight },
                    { "name", name },
                    { "randomPitchDeg", randomPitchDeg },
                    { "randomYaw", randomYaw != 0 },
                    { "scatterMode", scatterMode },
                    { "subsurfaceTint", { subsurfaceTint.x, subsurfaceTint.y, subsurfaceTint.z, subsurfaceTint.w } },
                    { "terrainColorBlend", terrainColorBlend },
                    { "windGustScale", windGustScale },
                    { "windSpeed", windSpeed },
                    { "windStrength", windStrength },
                });
            }

            uint32_t mipUncomp = 0, mipComp = 0;
            if (!cur.Read(mipUncomp) || !cur.Read(mipComp) || !cur.Skip(mipComp))
            {
                SetError(outError, "Truncated terrain persistent base mip");
                return false;
            }

            const uint32_t safeRes = std::max(2u, res);
            const uint32_t safeTileSize = std::max(1u, tileSize);
            const uint32_t tilesX = (safeRes + safeTileSize - 1u) / safeTileSize;
            const uint32_t tilesZ = (safeRes + safeTileSize - 1u) / safeTileSize;
            const uint64_t totalTiles64 = static_cast<uint64_t>(tilesX) * static_cast<uint64_t>(tilesZ);
            if (totalTiles64 > cur.Remaining() / sizeof(TerrainTileDirectoryEntry))
            {
                SetError(outError, "Truncated terrain tile directory");
                return false;
            }
            const size_t totalTiles = static_cast<size_t>(totalTiles64);

            nlohmann::json tilesJson = nlohmann::json::array();
            uint64_t maxTileEndOffset = hdr.payloadOffset + cur.offset + totalTiles * sizeof(TerrainTileDirectoryEntry);
            for (size_t i = 0; i < totalTiles; ++i)
            {
                TerrainTileDirectoryEntry entry{};
                if (!cur.Read(entry))
                {
                    SetError(outError, "Failed reading terrain tile directory entry");
                    return false;
                }
                const uint32_t tx = static_cast<uint32_t>(i % tilesX);
                const uint32_t tz = static_cast<uint32_t>(i / tilesX);
                maxTileEndOffset = std::max(maxTileEndOffset, entry.fileOffset + static_cast<uint64_t>(entry.compressedBytes));

                tilesJson.push_back({
                    { "compressedBytes", entry.compressedBytes },
                    { "fileOffset", entry.fileOffset },
                    { "flags", entry.flags },
                    { "index", i },
                    { "maxH", entry.maxH },
                    { "minH", entry.minH },
                    { "tileX", tx },
                    { "tileZ", tz },
                    { "uncompressedBytes", entry.uncompressedBytes },
                });
            }

            bool hasHoleMask = false;
            uint32_t holeMaskBytes = 0;
            if (maxTileEndOffset >= hdr.payloadOffset)
            {
                const size_t tailLocalOffset = static_cast<size_t>(maxTileEndOffset - hdr.payloadOffset);
                if (tailLocalOffset + sizeof(uint32_t) * 2 <= cur.size)
                {
                    ByteCursor tailCur{ cur.data, cur.size, tailLocalOffset };
                    uint32_t tailMagic = 0;
                    if (tailCur.Read(tailMagic) && tailMagic == 0x4C4F4854u)
                    {
                        uint32_t count = 0;
                        if (tailCur.Read(count))
                        {
                            hasHoleMask = true;
                            holeMaskBytes = count;
                        }
                    }
                }
            }

            outDoc["sourceFormat"] = "igna-terrain";
            outDoc["header"] = AssetJsonExporter::HeaderToJson(hdr);
            outDoc["terrain"] = {
                { "foliageTypes", std::move(foliageJson) },
                { "hasHoleMask", hasHoleMask },
                { "heightmapTextureHandle", heightmapTextureHandle },
                { "holeMaskBytes", holeMaskBytes },
                { "layers", std::move(layersJson) },
                { "maxHeight", maxHeight },
                { "persistentMipRes", persistentMipRes },
                { "resolution", res },
                { "splatResolution", splatRes },
                { "tileCount", totalTiles },
                { "tileSize", tileSize },
                { "tiles", std::move(tilesJson) },
                { "tilesX", tilesX },
                { "tilesZ", tilesZ },
                { "worldSize", worldSize },
            };

            return true;
        }
    }

    nlohmann::json AssetJsonExporter::HeaderToJson(const IgniteAssetHeader &hdr)
    {
        nlohmann::json flagNames = nlohmann::json::array();
        if (hdr.flags & IGN_ASSET_FLAG_ZLIB_COMPRESSED) flagNames.push_back("ZLIB_COMPRESSED");
        if (hdr.flags & IGN_ASSET_FLAG_CBOR_PAYLOAD)    flagNames.push_back("CBOR_PAYLOAD");
        if (hdr.flags & IGN_ASSET_FLAG_HAS_EDITOR_META) flagNames.push_back("HAS_EDITOR_META");
        if (hdr.flags & IGN_ASSET_FLAG_STREAMING_MIPS)  flagNames.push_back("STREAMING_MIPS");

        return nlohmann::json{
            { "assetHandle", hdr.assetHandle },
            { "assetType", hdr.assetType },
            { "assetTypeName", AssetTypeToString(static_cast<AssetType>(hdr.assetType)) },
            { "engineVersion", hdr.engineVersion },
            { "fileMagic", std::string(hdr.fileMagic, 4) },
            { "flagNames", std::move(flagNames) },
            { "flags", hdr.flags },
            { "formatVersion", hdr.formatVersion },
            { "headerSize", hdr.headerSize },
            { "payloadChecksum", hdr.payloadChecksum },
            { "payloadOffset", hdr.payloadOffset },
            { "payloadSize", hdr.payloadSize },
            { "reserved", hdr.reserved },
            { "typeMagic", std::string(hdr.typeMagic, 4) },
            { "uncompressedSize", hdr.uncompressedSize },
        };
    }

    bool AssetJsonExporter::ExportToJson(
        const std::filesystem::path &assetPath,
        std::string &outJson,
        std::string *outError)
    {
        outJson.clear();

        std::vector<uint8_t> fileBytes;
        if (!ReadAssetBytes(assetPath, fileBytes, outError))
            return false;

        if (fileBytes.empty())
        {
            SetError(outError, "Asset file is empty: " + assetPath.string());
            return false;
        }

        nlohmann::json doc;
        doc["$schema"] = kExportSchema;

        if (IsIgniteBinaryBuffer(fileBytes.data(), fileBytes.size()))
        {
            if (fileBytes.size() < sizeof(IgniteAssetHeader))
            {
                SetError(outError, "Truncated IGNA asset header");
                return false;
            }

            IgniteAssetHeader hdr{};
            std::memcpy(&hdr, fileBytes.data(), sizeof(IgniteAssetHeader));

            std::string hdrErr;
            if (!ValidateAssetHeader(hdr, AssetType::Auto, &hdrErr))
            {
                SetError(outError, "Invalid IGNA header: " + hdrErr);
                return false;
            }

            bool ok = false;
            if ((hdr.flags & IGN_ASSET_FLAG_CBOR_PAYLOAD) != 0)
            {
                ok = ExportCborAsset(hdr, fileBytes, doc, outError);
            }
            else if (std::memcmp(hdr.typeMagic, "ITEX", 4) == 0)
            {
                ok = ExportIxTexAsset(hdr, fileBytes, doc, outError);
            }
            else if (std::memcmp(hdr.typeMagic, "TERR", 4) == 0)
            {
                ok = ExportTerrainAsset(hdr, fileBytes, doc, outError);
            }
            else
            {
                if (hdr.payloadOffset > fileBytes.size() || hdr.payloadSize > fileBytes.size() - hdr.payloadOffset)
                {
                    SetError(outError, "IGNA binary payload bounds exceed file size");
                    return false;
                }
                const uint8_t *payload = fileBytes.data() + hdr.payloadOffset;
                const size_t payloadSize = static_cast<size_t>(hdr.payloadSize);
                const uint32_t crc = payloadSize > 0 ? ComputeCRC32(payload, payloadSize) : 0u;

                doc["sourceFormat"] = "igna-binary";
                doc["header"] = HeaderToJson(hdr);
                doc["binaryPayload"] = {
                    { "crc32", crc },
                    { "sizeBytes", payloadSize },
                };
                ok = true;
            }

            if (!ok)
                return false;
        }
        else
        {
            try
            {
                nlohmann::json parsed = nlohmann::json::parse(fileBytes.begin(), fileBytes.end());
                doc["sourceFormat"] = "json-text";
                doc["payload"] = std::move(parsed);
            }
            catch (const std::exception &e)
            {
                SetError(outError, std::string("Failed to parse JSON asset: ") + e.what());
                return false;
            }
        }

        outJson = doc.dump(2) + "\n";
        return true;
    }

    bool AssetJsonExporter::ExportToJsonFile(
        const std::filesystem::path &assetPath,
        const std::filesystem::path &outJsonPath,
        std::string *outError)
    {
        std::string jsonText;
        if (!ExportToJson(assetPath, jsonText, outError))
            return false;

        if (outJsonPath.empty())
        {
            SetError(outError, "Output JSON path is empty");
            return false;
        }

        std::error_code ec;
        if (outJsonPath.has_parent_path())
            std::filesystem::create_directories(outJsonPath.parent_path(), ec);

        std::filesystem::path tempPath = outJsonPath;
        tempPath += ".tmp";
        {
            std::ofstream outFile(tempPath, std::ios::binary | std::ios::trunc);
            if (!outFile.is_open())
            {
                SetError(outError, "Failed to open output JSON file for writing: " + outJsonPath.string());
                return false;
            }
            outFile.write(jsonText.data(), static_cast<std::streamsize>(jsonText.size()));
            outFile.flush();
            if (!outFile.good())
            {
                SetError(outError, "Failed to write output JSON file: " + outJsonPath.string());
                return false;
            }
        }

        ec.clear();
        std::filesystem::rename(tempPath, outJsonPath, ec);
        if (ec)
        {
            std::error_code rmEc;
            std::filesystem::remove(outJsonPath, rmEc);
            ec.clear();
            std::filesystem::rename(tempPath, outJsonPath, ec);
            if (ec)
            {
                std::filesystem::remove(tempPath, rmEc);
                SetError(outError, "Failed to finalize output JSON file: " + outJsonPath.string());
                return false;
            }
        }

        return true;
    }
}
