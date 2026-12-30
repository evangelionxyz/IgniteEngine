// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_SAVE_GAME_HPP
#define IGN_SAVE_GAME_HPP

#include "ignite/core/base.hpp"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

namespace ignite
{
    class Scene;

    struct IGN_API SaveSlotHeader
    {
        uint32_t schemaVersion = 1;
        uint8_t compression = 0; // 0 = None, 1 = Zlib
        int64_t timestampUtc = 0;
        double playtimeSeconds = 0.0;
        uint64_t sceneHandle = 0;
        std::string sceneName;
        std::string slotId;
        std::string slotLabel;
        std::vector<uint8_t> thumbnailPng;
    };

    class IGN_API SaveGameManager
    {
    public:
        using MigrationFn = std::function<bool(std::string &ioPayloadJson)>;

        static SaveGameManager &Get();

        void SetSaveDirectory(const std::filesystem::path &dir);
        std::filesystem::path GetSaveDirectory() const;

        void RegisterMigration(uint32_t fromVersion, uint32_t toVersion, MigrationFn fn);
        void ClearMigrations();

        bool SaveSlot(
            const std::string &slotId,
            const std::string &label,
            Scene *scene,
            const std::string &customPayloadJson = "{}",
            bool compressZlib = true,
            uint32_t schemaVersion = 1,
            const std::vector<uint8_t> &thumbnailPng = {});

        bool LoadSlot(
            const std::string &slotId,
            SaveSlotHeader &outHeader,
            std::string &outCustomPayloadJson,
            Scene *targetScene = nullptr,
            uint32_t targetSchemaVersion = 1);

        bool GetSlotMeta(const std::string &slotId, SaveSlotHeader &outHeader) const;
        bool SlotExists(const std::string &slotId) const;
        bool DeleteSlot(const std::string &slotId);

        std::vector<SaveSlotHeader> ListSlots() const;
        std::string ListSlotsJson() const;
        std::string GetSlotMetaJson(const std::string &slotId) const;

    private:
        SaveGameManager() = default;
        std::filesystem::path ResolveSlotPath(const std::string &slotId, const char *ext = ".ixsave") const;
        bool ReadContainer(const std::filesystem::path &path, SaveSlotHeader &outHeader, std::string *outPayloadJson) const;

        mutable std::mutex m_Mutex;
        std::filesystem::path m_SaveDir;
        struct MigrationEdge
        {
            uint32_t fromVersion = 0;
            uint32_t toVersion = 0;
            MigrationFn fn;
        };
        std::vector<MigrationEdge> m_Migrations;
    };
}

#endif
