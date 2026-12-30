// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_SURFACE_AUDIO_TABLE_HPP
#define IGN_SURFACE_AUDIO_TABLE_HPP

#include "ignite/asset/asset.hpp"
#include "ignite/core/base.hpp"

#include <filesystem>
#include <string>
#include <unordered_map>

namespace ignite
{
    struct SurfaceAudioEntry
    {
        std::string cuePath;
        float volume = 1.0f;
        float pitchMin = 0.95f;
        float pitchMax = 1.05f;
    };

    class IGN_API SurfaceAudioTable : public Asset
    {
    public:
        SurfaceAudioTable() = default;
        ~SurfaceAudioTable() override = default;

        AssetType GetAssetType() override { return AssetType::SurfaceAudioTable; }

        void SetEntry(const std::string &surfaceName, const SurfaceAudioEntry &entry);
        const SurfaceAudioEntry *Resolve(const std::string &surfaceName) const;
        const std::unordered_map<std::string, SurfaceAudioEntry> &GetEntries() const { return m_Entries; }

        bool Serialize(const std::filesystem::path &filepath) override;
        bool Deserialize(const std::filesystem::path &filepath);

        static Ref<SurfaceAudioTable> CreateFromFile(const std::filesystem::path &filepath);

        static void SetActive(const Ref<SurfaceAudioTable> &table);
        static Ref<SurfaceAudioTable> GetActive();

    private:
        std::unordered_map<std::string, SurfaceAudioEntry> m_Entries;
    };
}

#endif
