// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"
#include "save_game.hpp"
#include "game_instance.hpp"

#include "ignite/project/project.hpp"
#include "ignite/scene/component.hpp"
#include "ignite/scene/entity.hpp"
#include "ignite/scene/scene.hpp"

#include <nlohmann/json.hpp>
#include <zlib.h>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <fstream>

namespace ignite
{
    namespace
    {
        constexpr char kSaveMagic[8] = { 'I', 'G', 'N', 'S', 'A', 'V', 'E', '\0' };

        static std::string Base64Encode(const std::vector<uint8_t> &data)
        {
            static constexpr char kChars[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
            std::string out;
            out.reserve(((data.size() + 2) / 3) * 4);
            size_t i = 0;
            while (i + 2 < data.size())
            {
                const uint32_t n = (static_cast<uint32_t>(data[i]) << 16) | (static_cast<uint32_t>(data[i + 1]) << 8) | data[i + 2];
                out.push_back(kChars[(n >> 18) & 63]);
                out.push_back(kChars[(n >> 12) & 63]);
                out.push_back(kChars[(n >> 6) & 63]);
                out.push_back(kChars[n & 63]);
                i += 3;
            }
            if (i < data.size())
            {
                const uint32_t n = (static_cast<uint32_t>(data[i]) << 16) | ((i + 1 < data.size()) ? (static_cast<uint32_t>(data[i + 1]) << 8) : 0u);
                out.push_back(kChars[(n >> 18) & 63]);
                out.push_back(kChars[(n >> 12) & 63]);
                out.push_back((i + 1 < data.size()) ? kChars[(n >> 6) & 63] : '=');
                out.push_back('=');
            }
            return out;
        }

        static std::vector<uint8_t> Base64Decode(const std::string &in)
        {
            std::vector<int> T(256, -1);
            static constexpr char kChars[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
            for (int i = 0; i < 64; ++i) T[static_cast<uint8_t>(kChars[i])] = i;
            std::vector<uint8_t> out;
            int val = 0, valb = -8;
            for (unsigned char c : in)
            {
                if (T[c] == -1) break;
                val = (val << 6) + T[c];
                valb += 6;
                if (valb >= 0)
                {
                    out.push_back(static_cast<uint8_t>((val >> valb) & 0xFF));
                    valb -= 8;
                }
            }
            return out;
        }

        static nlohmann::json HeaderToJson(const SaveSlotHeader &h)
        {
            nlohmann::json j = {
                { "schemaVersion", h.schemaVersion },
                { "compression", h.compression },
                { "timestampUtc", h.timestampUtc },
                { "playtimeSeconds", h.playtimeSeconds },
                { "sceneHandle", h.sceneHandle },
                { "sceneName", h.sceneName },
                { "slotId", h.slotId },
                { "slotLabel", h.slotLabel }
            };
            if (!h.thumbnailPng.empty())
                j["thumbnailB64"] = Base64Encode(h.thumbnailPng);
            return j;
        }

        static bool JsonToHeader(const nlohmann::json &j, SaveSlotHeader &h)
        {
            if (!j.is_object()) return false;
            h.schemaVersion = j.value("schemaVersion", 1u);
            h.compression = static_cast<uint8_t>(j.value("compression", 0));
            h.timestampUtc = j.value("timestampUtc", int64_t{ 0 });
            h.playtimeSeconds = j.value("playtimeSeconds", 0.0);
            h.sceneHandle = j.value("sceneHandle", uint64_t{ 0 });
            h.sceneName = j.value("sceneName", "");
            h.slotId = j.value("slotId", "");
            h.slotLabel = j.value("slotLabel", "");
            if (j.contains("thumbnailB64") && j["thumbnailB64"].is_string())
                h.thumbnailPng = Base64Decode(j["thumbnailB64"].get<std::string>());
            return true;
        }
    }

    SaveGameManager &SaveGameManager::Get()
    {
        static SaveGameManager s_Instance;
        return s_Instance;
    }

    void SaveGameManager::SetSaveDirectory(const std::filesystem::path &dir)
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        m_SaveDir = dir;
    }

    std::filesystem::path SaveGameManager::GetSaveDirectory() const
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        if (!m_SaveDir.empty())
            return m_SaveDir;
        if (auto proj = Project::GetActive())
            return proj->GetDirectory() / "Saves";
        return std::filesystem::path("Saves");
    }

    std::filesystem::path SaveGameManager::ResolveSlotPath(const std::string &slotId, const char *ext) const
    {
        return GetSaveDirectory() / (slotId + ext);
    }

    void SaveGameManager::RegisterMigration(uint32_t fromVersion, uint32_t toVersion, MigrationFn fn)
    {
        if (!fn || toVersion <= fromVersion)
            return;
        std::lock_guard<std::mutex> lock(m_Mutex);
        m_Migrations.push_back({ fromVersion, toVersion, std::move(fn) });
    }

    void SaveGameManager::ClearMigrations()
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        m_Migrations.clear();
    }

    bool SaveGameManager::SaveSlot(
        const std::string &slotId,
        const std::string &label,
        Scene *scene,
        const std::string &customPayloadJson,
        bool compressZlib,
        uint32_t schemaVersion,
        const std::vector<uint8_t> &thumbnailPng)
    {
        if (slotId.empty())
            return false;

        SaveSlotHeader hdr;
        hdr.schemaVersion = schemaVersion;
        hdr.compression = compressZlib ? 1u : 0u;
        hdr.timestampUtc = std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
        hdr.playtimeSeconds = scene ? static_cast<double>(scene->timeInSeconds) : 0.0;
        hdr.sceneHandle = scene ? static_cast<uint64_t>(scene->handle) : 0ULL;
        hdr.sceneName = scene ? scene->GetSourcePath().stem().string() : "";
        hdr.slotId = slotId;
        hdr.slotLabel = label;
        hdr.thumbnailPng = thumbnailPng;

        nlohmann::json payload;
        payload["gameStore"] = nlohmann::json::parse(PersistentGameStore::Get().ToJson(), nullptr, false);
        try { payload["custom"] = nlohmann::json::parse(customPayloadJson.empty() ? "{}" : customPayloadJson); }
        catch (...) { payload["custom"] = nlohmann::json::object(); }

        nlohmann::json entitiesJson = nlohmann::json::object();
        if (scene && scene->registry)
        {
            auto view = scene->registry->view<IDComponent, TransformComponent, SaveableEntityComponent>();
            for (entt::entity e : view)
            {
                const auto &[idComp, tr, sc] = view.get<IDComponent, TransformComponent, SaveableEntityComponent>(e);
                const std::string key = sc.saveKey.empty() ? std::to_string(static_cast<uint64_t>(idComp.uuid)) : sc.saveKey;
                nlohmann::json ej = nlohmann::json::object();
                if (sc.saveTransform)
                {
                    ej["pos"] = { tr.local.translation.x, tr.local.translation.y, tr.local.translation.z };
                    ej["rot"] = { tr.local.rotation.w, tr.local.rotation.x, tr.local.rotation.y, tr.local.rotation.z };
                    ej["scale"] = { tr.local.scale.x, tr.local.scale.y, tr.local.scale.z };
                }
                if (sc.saveVisibility && scene->registry->any_of<RenderingComponent>(e))
                    ej["visible"] = scene->registry->get<RenderingComponent>(e).visible;
                if (sc.saveTags && scene->registry->any_of<GameplayTagComponent>(e))
                    ej["tags"] = scene->registry->get<GameplayTagComponent>(e).tags;
                if (!sc.customStateJson.empty())
                    ej["customStateJson"] = sc.customStateJson;
                entitiesJson[key] = std::move(ej);
            }
        }
        payload["entities"] = std::move(entitiesJson);

        const std::string headerStr = HeaderToJson(hdr).dump();
        const std::string rawPayloadStr = payload.dump();

        std::vector<uint8_t> storedBytes;
        const uint32_t rawLen = static_cast<uint32_t>(rawPayloadStr.size());
        if (compressZlib && rawLen > 0)
        {
            uLongf bound = compressBound(rawLen);
            storedBytes.resize(bound);
            if (compress2(storedBytes.data(), &bound, reinterpret_cast<const Bytef *>(rawPayloadStr.data()), rawLen, Z_BEST_SPEED) == Z_OK)
            {
                storedBytes.resize(bound);
            }
            else
            {
                hdr.compression = 0u;
                storedBytes.assign(rawPayloadStr.begin(), rawPayloadStr.end());
            }
        }
        else
        {
            hdr.compression = 0u;
            storedBytes.assign(rawPayloadStr.begin(), rawPayloadStr.end());
        }

        const std::string finalHeaderStr = HeaderToJson(hdr).dump();
        const uint32_t headerLen = static_cast<uint32_t>(finalHeaderStr.size());
        const uint32_t storedLen = static_cast<uint32_t>(storedBytes.size());

        std::error_code ec;
        const std::filesystem::path saveDir = GetSaveDirectory();
        std::filesystem::create_directories(saveDir, ec);

        const std::filesystem::path finalPath = saveDir / (slotId + ".ixsave");
        const std::filesystem::path tmpPath = saveDir / (slotId + ".ixsave.tmp");
        const std::filesystem::path bakPath = saveDir / (slotId + ".ixsave.bak");

        {
            std::ofstream ofs(tmpPath, std::ios::binary | std::ios::trunc);
            if (!ofs.is_open())
                return false;
            ofs.write(kSaveMagic, 8);
            ofs.write(reinterpret_cast<const char *>(&headerLen), sizeof(headerLen));
            ofs.write(finalHeaderStr.data(), headerLen);
            ofs.write(reinterpret_cast<const char *>(&rawLen), sizeof(rawLen));
            ofs.write(reinterpret_cast<const char *>(&storedLen), sizeof(storedLen));
            if (storedLen > 0)
                ofs.write(reinterpret_cast<const char *>(storedBytes.data()), storedLen);
            ofs.flush();
            if (!ofs.good())
                return false;
        }

        if (std::filesystem::exists(finalPath, ec))
        {
            std::filesystem::copy_file(finalPath, bakPath, std::filesystem::copy_options::overwrite_existing, ec);
        }
        std::filesystem::rename(tmpPath, finalPath, ec);
        if (ec)
        {
            std::filesystem::copy_file(tmpPath, finalPath, std::filesystem::copy_options::overwrite_existing, ec);
            std::filesystem::remove(tmpPath, ec);
            return !ec;
        }
        return true;
    }

    bool SaveGameManager::ReadContainer(const std::filesystem::path &path, SaveSlotHeader &outHeader, std::string *outPayloadJson) const
    {
        std::ifstream ifs(path, std::ios::binary);
        if (!ifs.is_open())
            return false;

        char magic[8] = {};
        ifs.read(magic, 8);
        if (ifs.gcount() != 8 || std::memcmp(magic, kSaveMagic, 8) != 0)
            return false;

        uint32_t headerLen = 0;
        ifs.read(reinterpret_cast<char *>(&headerLen), sizeof(headerLen));
        if (!ifs.good() || headerLen == 0 || headerLen > (32u * 1024u * 1024u))
            return false;

        std::string headerStr(headerLen, '\0');
        ifs.read(headerStr.data(), headerLen);
        if (!ifs.good())
            return false;

        try
        {
            if (!JsonToHeader(nlohmann::json::parse(headerStr), outHeader))
                return false;
        }
        catch (...)
        {
            return false;
        }

        if (!outPayloadJson)
            return true;

        uint32_t rawLen = 0;
        uint32_t storedLen = 0;
        ifs.read(reinterpret_cast<char *>(&rawLen), sizeof(rawLen));
        ifs.read(reinterpret_cast<char *>(&storedLen), sizeof(storedLen));
        if (!ifs.good() || storedLen > (128u * 1024u * 1024u) || rawLen > (256u * 1024u * 1024u))
            return false;

        std::vector<uint8_t> storedBytes(storedLen);
        if (storedLen > 0)
        {
            ifs.read(reinterpret_cast<char *>(storedBytes.data()), storedLen);
            if (!ifs.good())
                return false;
        }

        if (outHeader.compression == 1u && rawLen > 0)
        {
            std::string raw(rawLen, '\0');
            uLongf destLen = rawLen;
            if (uncompress(reinterpret_cast<Bytef *>(raw.data()), &destLen, storedBytes.data(), storedLen) != Z_OK)
                return false;
            raw.resize(destLen);
            *outPayloadJson = std::move(raw);
        }
        else
        {
            outPayloadJson->assign(reinterpret_cast<const char *>(storedBytes.data()), storedBytes.size());
        }
        return true;
    }

    bool SaveGameManager::LoadSlot(
        const std::string &slotId,
        SaveSlotHeader &outHeader,
        std::string &outCustomPayloadJson,
        Scene *targetScene,
        uint32_t targetSchemaVersion)
    {
        if (slotId.empty())
            return false;

        std::string payloadStr;
        const std::filesystem::path primaryPath = ResolveSlotPath(slotId, ".ixsave");
        const std::filesystem::path bakPath = ResolveSlotPath(slotId, ".ixsave.bak");

        if (!ReadContainer(primaryPath, outHeader, &payloadStr))
        {
            if (!ReadContainer(bakPath, outHeader, &payloadStr))
                return false;
        }

        // Run chained schema migrations if needed
        uint32_t curVer = outHeader.schemaVersion;
        while (curVer < targetSchemaVersion)
        {
            MigrationFn fn;
            uint32_t nextVer = curVer;
            {
                std::lock_guard<std::mutex> lock(m_Mutex);
                for (const auto &edge : m_Migrations)
                {
                    if (edge.fromVersion == curVer && edge.toVersion > nextVer && edge.toVersion <= targetSchemaVersion)
                    {
                        nextVer = edge.toVersion;
                        fn = edge.fn;
                    }
                }
            }
            if (!fn || nextVer == curVer)
                break;
            if (!fn(payloadStr))
                return false;
            curVer = nextVer;
        }
        outHeader.schemaVersion = curVer;

        try
        {
            const nlohmann::json payload = nlohmann::json::parse(payloadStr);
            if (payload.contains("gameStore") && payload["gameStore"].is_object())
                PersistentGameStore::Get().FromJson(payload["gameStore"].dump());

            outCustomPayloadJson = payload.contains("custom") ? payload["custom"].dump() : "{}";

            if (targetScene && targetScene->registry && payload.contains("entities") && payload["entities"].is_object())
            {
                const auto &entitiesJson = payload["entities"];
                auto view = targetScene->registry->view<IDComponent, TransformComponent, SaveableEntityComponent>();
                for (entt::entity e : view)
                {
                    auto [idComp, tr, sc] = view.get<IDComponent, TransformComponent, SaveableEntityComponent>(e);
                    const std::string key = sc.saveKey.empty() ? std::to_string(static_cast<uint64_t>(idComp.uuid)) : sc.saveKey;
                    if (!entitiesJson.contains(key))
                        continue;
                    const auto &ej = entitiesJson[key];
                    if (sc.saveTransform && ej.contains("pos") && ej["pos"].is_array() && ej["pos"].size() == 3)
                    {
                        tr.local.translation = glm::vec3(ej["pos"][0].get<float>(), ej["pos"][1].get<float>(), ej["pos"][2].get<float>());
                        tr.dirty = true;
                    }
                    if (sc.saveTransform && ej.contains("rot") && ej["rot"].is_array() && ej["rot"].size() == 4)
                    {
                        tr.local.rotation = glm::quat(ej["rot"][0].get<float>(), ej["rot"][1].get<float>(), ej["rot"][2].get<float>(), ej["rot"][3].get<float>());
                        tr.dirty = true;
                    }
                    if (sc.saveTransform && ej.contains("scale") && ej["scale"].is_array() && ej["scale"].size() == 3)
                    {
                        tr.local.scale = glm::vec3(ej["scale"][0].get<float>(), ej["scale"][1].get<float>(), ej["scale"][2].get<float>());
                        tr.dirty = true;
                    }
                    if (sc.saveVisibility && ej.contains("visible") && targetScene->registry->any_of<RenderingComponent>(e))
                        targetScene->registry->get<RenderingComponent>(e).visible = ej["visible"].get<bool>();
                    if (sc.saveTags && ej.contains("tags") && ej["tags"].is_array() && targetScene->registry->any_of<GameplayTagComponent>(e))
                    {
                        auto &gt = targetScene->registry->get<GameplayTagComponent>(e);
                        gt.ClearTags();
                        for (const auto &tv : ej["tags"])
                            if (tv.is_string()) gt.AddTag(tv.get<std::string>());
                    }
                    if (ej.contains("customStateJson") && ej["customStateJson"].is_string())
                        sc.customStateJson = ej["customStateJson"].get<std::string>();
                }
            }
            return true;
        }
        catch (...)
        {
            return false;
        }
    }

    bool SaveGameManager::GetSlotMeta(const std::string &slotId, SaveSlotHeader &outHeader) const
    {
        return ReadContainer(ResolveSlotPath(slotId, ".ixsave"), outHeader, nullptr);
    }

    bool SaveGameManager::SlotExists(const std::string &slotId) const
    {
        std::error_code ec;
        return std::filesystem::exists(ResolveSlotPath(slotId, ".ixsave"), ec);
    }

    bool SaveGameManager::DeleteSlot(const std::string &slotId)
    {
        std::error_code ec;
        const bool removed = std::filesystem::remove(ResolveSlotPath(slotId, ".ixsave"), ec);
        std::filesystem::remove(ResolveSlotPath(slotId, ".ixsave.bak"), ec);
        return removed;
    }

    std::vector<SaveSlotHeader> SaveGameManager::ListSlots() const
    {
        std::vector<SaveSlotHeader> out;
        std::error_code ec;
        const std::filesystem::path dir = GetSaveDirectory();
        if (!std::filesystem::exists(dir, ec))
            return out;

        for (const auto &entry : std::filesystem::directory_iterator(dir, ec))
        {
            if (!entry.is_regular_file() || entry.path().extension() != ".ixsave")
                continue;
            SaveSlotHeader hdr;
            if (ReadContainer(entry.path(), hdr, nullptr))
                out.push_back(std::move(hdr));
        }

        std::sort(out.begin(), out.end(), [](const SaveSlotHeader &a, const SaveSlotHeader &b)
        {
            return a.timestampUtc > b.timestampUtc;
        });
        return out;
    }

    std::string SaveGameManager::ListSlotsJson() const
    {
        nlohmann::json arr = nlohmann::json::array();
        for (const auto &h : ListSlots())
            arr.push_back(HeaderToJson(h));
        return arr.dump();
    }

    std::string SaveGameManager::GetSlotMetaJson(const std::string &slotId) const
    {
        SaveSlotHeader h;
        if (!GetSlotMeta(slotId, h))
            return "{}";
        return HeaderToJson(h).dump();
    }
}
