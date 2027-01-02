// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"

#include "serializer.hpp"

#include "ignite/asset/asset_importer.hpp"
#include "ignite/core/vfs/pack_file_system.hpp"
#include "ignite/scene/scene.hpp"

#include <zlib.h>
#include <cstring>
#include <limits>
#include <vector>

namespace ignite
{    
    namespace
    {
        constexpr size_t kMaxSerializerDecompressedBytes = 256ull * 1024ull * 1024ull;

        bool WriteFileAtomic(const std::filesystem::path &filepath, const void *data, size_t size)
        {
            if (filepath.empty())
                return false;

            std::error_code ec;
            if (filepath.has_parent_path())
                std::filesystem::create_directories(filepath.parent_path(), ec);

            std::filesystem::path tempPath = filepath;
            tempPath += ".tmp";
            {
                std::ofstream outFile(tempPath, std::ios::binary | std::ios::trunc);
                if (!outFile.is_open())
                    return false;
                if (data && size > 0)
                    outFile.write(static_cast<const char *>(data), static_cast<std::streamsize>(size));
                outFile.flush();
                if (!outFile.good())
                    return false;
            }

            ec.clear();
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
                    return false;
                }
            }
            return true;
        }

        JsonNode ParseSerializedBuffer(const uint8_t *data, size_t size, const std::filesystem::path &filepath)
        {
            if (!data || size == 0)
            {
                LOG_ERROR("[Serializer] File is empty: {}", filepath.string());
                return JsonNode();
            }

            if (IsIgniteBinaryBuffer(data, size))
            {
                if (size < sizeof(IgniteAssetHeader))
                {
                    LOG_ERROR("[Serializer] Truncated IGNA header in '{}'", filepath.string());
                    return JsonNode();
                }

                IgniteAssetHeader hdr{};
                std::memcpy(&hdr, data, sizeof(hdr));

                std::string headerError;
                if (!ValidateAssetHeader(hdr, AssetType::Auto, &headerError))
                {
                    LOG_ERROR("[Serializer] Invalid IGNA header in '{}': {}", filepath.string(), headerError);
                    return JsonNode();
                }

                if ((hdr.flags & IGN_ASSET_FLAG_CBOR_PAYLOAD) == 0)
                {
                    LOG_ERROR("[Serializer] IGNA file '{}' does not contain a CBOR payload", filepath.string());
                    return JsonNode();
                }

                if (hdr.payloadOffset > size || hdr.payloadSize > size - hdr.payloadOffset)
                {
                    LOG_ERROR("[Serializer] IGNA payload out of bounds in '{}'", filepath.string());
                    return JsonNode();
                }

                const uint8_t *payload = data + hdr.payloadOffset;
                const size_t payloadSize = static_cast<size_t>(hdr.payloadSize);

                if (hdr.payloadChecksum != 0)
                {
                    const uint32_t actualCrc = ComputeCRC32(payload, payloadSize);
                    if (actualCrc != hdr.payloadChecksum)
                    {
                        LOG_ERROR("[Serializer] IGNA CRC32 mismatch in '{}' (expected {}, got {})",
                            filepath.string(), hdr.payloadChecksum, actualCrc);
                        return JsonNode();
                    }
                }

                try
                {
                    if ((hdr.flags & IGN_ASSET_FLAG_ZLIB_COMPRESSED) != 0)
                    {
                        if (hdr.uncompressedSize > kMaxSerializerDecompressedBytes ||
                            hdr.uncompressedSize > static_cast<uint64_t>(std::numeric_limits<uLongf>::max()) ||
                            payloadSize > static_cast<size_t>(std::numeric_limits<uLong>::max()))
                        {
                            LOG_ERROR("[Serializer] IGNA uncompressed payload exceeds limits in '{}'", filepath.string());
                            return JsonNode();
                        }

                        std::vector<uint8_t> raw(static_cast<size_t>(hdr.uncompressedSize));
                        uLongf destLen = static_cast<uLongf>(raw.size());
                        if (hdr.uncompressedSize > 0)
                        {
                            const int zRes = uncompress(
                                reinterpret_cast<Bytef *>(raw.data()), &destLen,
                                reinterpret_cast<const Bytef *>(payload), static_cast<uLong>(payloadSize));
                            if (zRes != Z_OK)
                            {
                                LOG_ERROR("[Serializer] Zlib decompression failed for '{}' (code {})", filepath.string(), zRes);
                                return JsonNode();
                            }
                            raw.resize(destLen);
                        }

                        auto storage = std::make_shared<nlohmann::ordered_json>(
                            nlohmann::ordered_json::from_cbor(raw));
                        return JsonNode(std::move(storage));
                    }

                    auto storage = std::make_shared<nlohmann::ordered_json>(
                        nlohmann::ordered_json::from_cbor(payload, payload + payloadSize));
                    return JsonNode(std::move(storage));
                }
                catch (const std::exception &e)
                {
                    LOG_ERROR("[Serializer] Failed to decode CBOR payload in '{}': {}", filepath.string(), e.what());
                    return JsonNode();
                }
            }

            try
            {
                auto storage = std::make_shared<nlohmann::ordered_json>(
                    nlohmann::ordered_json::parse(data, data + size));
                return JsonNode(std::move(storage));
            }
            catch (const std::exception &e)
            {
                LOG_ERROR("[Serializer] Failed to parse JSON file '{}': {}", filepath.string(), e.what());
                return JsonNode();
            }
        }
    }

    Serializer::Serializer(const std::filesystem::path &filepath)
        : m_Filepath(filepath)
    {
    }

    void Serializer::Serialize() const
    {
        std::error_code ec;
        if (m_Filepath.has_parent_path())
            std::filesystem::create_directories(m_Filepath.parent_path(), ec);

        std::ofstream outFile(m_Filepath);
        if (!outFile.is_open())
        {
            LOG_ERROR("[Serializer] Failed to open file for writing: {}", m_Filepath.string());
            return;
        }
        outFile << m_Root.dump(4);
        outFile.close();
        LOG_INFO("[Serializer] Serialized to {}", m_Filepath.string());
    }

    void Serializer::Serialize(const std::filesystem::path &filepath)
    {
        m_Filepath = filepath;
        Serialize();
    }

    bool Serializer::SerializeBinaryWithMagic(const char typeMagic[4], AssetType type, AssetHandle handle, uint16_t formatVersion, bool compress) const
    {
        if (m_Filepath.empty())
        {
            LOG_ERROR("[Serializer] SerializeBinary called with empty filepath");
            return false;
        }

        if (!typeMagic)
        {
            LOG_ERROR("[Serializer] SerializeBinaryWithMagic called with null typeMagic");
            return false;
        }

        std::vector<uint8_t> cbor;
        try
        {
            cbor = nlohmann::ordered_json::to_cbor(m_Root);
        }
        catch (const std::exception &e)
        {
            LOG_ERROR("[Serializer] Failed to encode CBOR for '{}': {}", m_Filepath.string(), e.what());
            return false;
        }

        uint32_t flags = IGN_ASSET_FLAG_CBOR_PAYLOAD;
        const std::vector<uint8_t> *payload = &cbor;
        std::vector<uint8_t> compressed;

        if (compress && !cbor.empty() && cbor.size() <= static_cast<size_t>(std::numeric_limits<uLong>::max()))
        {
            uLongf bound = compressBound(static_cast<uLong>(cbor.size()));
            compressed.resize(bound);
            const int zRes = compress2(
                reinterpret_cast<Bytef *>(compressed.data()), &bound,
                reinterpret_cast<const Bytef *>(cbor.data()), static_cast<uLong>(cbor.size()),
                Z_BEST_SPEED);
            if (zRes == Z_OK && bound < cbor.size())
            {
                compressed.resize(bound);
                flags |= IGN_ASSET_FLAG_ZLIB_COMPRESSED;
                payload = &compressed;
            }
        }

        IgniteAssetHeader hdr = MakeAssetHeader(type, handle, formatVersion, flags);
        std::memcpy(hdr.typeMagic, typeMagic, 4);
        hdr.payloadOffset = sizeof(IgniteAssetHeader);
        hdr.payloadSize = static_cast<uint64_t>(payload->size());
        hdr.uncompressedSize = static_cast<uint64_t>(cbor.size());
        hdr.payloadChecksum = payload->empty() ? 0u : ComputeCRC32(payload->data(), payload->size());

        std::vector<uint8_t> fileBytes(sizeof(IgniteAssetHeader) + payload->size());
        std::memcpy(fileBytes.data(), &hdr, sizeof(IgniteAssetHeader));
        if (!payload->empty())
            std::memcpy(fileBytes.data() + sizeof(IgniteAssetHeader), payload->data(), payload->size());

        if (!WriteFileAtomic(m_Filepath, fileBytes.data(), fileBytes.size()))
        {
            LOG_ERROR("[Serializer] Failed to write binary asset '{}'", m_Filepath.string());
            return false;
        }

        LOG_INFO("[Serializer] Serialized binary IGNA ({}) to {}", std::string(hdr.typeMagic, 4), m_Filepath.string());
        return true;
    }

    bool Serializer::SerializeBinaryWithMagic(const std::filesystem::path &filepath, const char typeMagic[4], AssetType type, AssetHandle handle, uint16_t formatVersion, bool compress)
    {
        m_Filepath = filepath;
        return SerializeBinaryWithMagic(typeMagic, type, handle, formatVersion, compress);
    }

    bool Serializer::SerializeBinary(AssetType type, AssetHandle handle, uint16_t formatVersion, bool compress) const
    {
        return SerializeBinaryWithMagic(GetAssetTypeMagic(type), type, handle, formatVersion, compress);
    }

    bool Serializer::SerializeBinary(const std::filesystem::path &filepath, AssetType type, AssetHandle handle, uint16_t formatVersion, bool compress)
    {
        m_Filepath = filepath;
        return SerializeBinary(type, handle, formatVersion, compress);
    }

    void Serializer::BeginMap()
    {
        if (m_Stack.empty())
        {
            m_Root = nlohmann::ordered_json::object();
            m_Stack.push_back(&m_Root);
        }
        else if (m_Stack.back()->is_array())
        {
            m_Stack.back()->push_back(nlohmann::ordered_json::object());
            m_Stack.push_back(&m_Stack.back()->back());
        }
        else if (m_Stack.back()->is_object())
        {
            m_Stack.push_back(m_Stack.back());
        }
    }

    void Serializer::BeginMap(const std::string &mapName)
    {
        if (m_Stack.empty())
        {
            m_Root = nlohmann::ordered_json::object();
            m_Root[mapName] = nlohmann::ordered_json::object();
            m_Stack.push_back(&m_Root[mapName]);
        }
        else if (m_Stack.back()->is_object())
        {
            (*m_Stack.back())[mapName] = nlohmann::ordered_json::object();
            m_Stack.push_back(&(*m_Stack.back())[mapName]);
        }
        else if (m_Stack.back()->is_array())
        {
            nlohmann::ordered_json obj = nlohmann::ordered_json::object();
            obj[mapName] = nlohmann::ordered_json::object();
            m_Stack.back()->push_back(std::move(obj));
            m_Stack.push_back(&m_Stack.back()->back()[mapName]);
        }
    }

    void Serializer::EndMap()
    {
        if (!m_Stack.empty())
        {
            m_Stack.pop_back();
        }
    }

    void Serializer::BeginSequence()
    {
        if (m_Stack.empty())
        {
            m_Root = nlohmann::ordered_json::array();
            m_Stack.push_back(&m_Root);
        }
        else if (m_Stack.back()->is_array())
        {
            m_Stack.back()->push_back(nlohmann::ordered_json::array());
            m_Stack.push_back(&m_Stack.back()->back());
        }
    }

    void Serializer::BeginSequence(const std::string &sequenceName)
    {
        if (m_Stack.empty())
        {
            m_Root = nlohmann::ordered_json::object();
            m_Root[sequenceName] = nlohmann::ordered_json::array();
            m_Stack.push_back(&m_Root[sequenceName]);
        }
        else if (m_Stack.back()->is_object())
        {
            (*m_Stack.back())[sequenceName] = nlohmann::ordered_json::array();
            m_Stack.push_back(&(*m_Stack.back())[sequenceName]);
        }
    }

    void Serializer::EndSequence()
    {
        if (!m_Stack.empty())
        {
            m_Stack.pop_back();
        }
    }

    JsonNode Serializer::Deserialize(const std::filesystem::path &filepath)
    {
        std::error_code ec;
        if (std::filesystem::exists(filepath, ec) && !ec)
        {
            std::ifstream inFile(filepath, std::ios::binary | std::ios::ate);
            if (inFile.is_open())
            {
                const std::streampos endPos = inFile.tellg();
                if (endPos < 0)
                {
                    LOG_ERROR("[Serializer] Failed to determine file size: {}", filepath.string());
                    return JsonNode();
                }

                const size_t fileSize = static_cast<size_t>(endPos);
                std::vector<uint8_t> bytes(fileSize);
                inFile.seekg(0, std::ios::beg);
                if (fileSize > 0)
                    inFile.read(reinterpret_cast<char *>(bytes.data()), static_cast<std::streamsize>(fileSize));
                inFile.close();

                return ParseSerializedBuffer(bytes.data(), bytes.size(), filepath);
            }
            LOG_ERROR("[Serializer] Could not open file: {}", filepath.string());
            return JsonNode();
        }

        std::vector<uint8_t> vfsBytes;
        if (vfs::VfsReadFileBytes(filepath, vfsBytes))
        {
            return ParseSerializedBuffer(vfsBytes.data(), vfsBytes.size(), filepath);
        }

        LOG_ERROR("[Serializer] File does not exist: {}", filepath.string());
        return JsonNode();
    }
}
