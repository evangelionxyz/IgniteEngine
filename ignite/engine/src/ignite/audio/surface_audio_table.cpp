// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"
#include "surface_audio_table.hpp"

#include <nlohmann/json.hpp>
#include <fstream>

namespace ignite
{
    namespace
    {
        Ref<SurfaceAudioTable> s_ActiveSurfaceTable;
    }

    void SurfaceAudioTable::SetEntry(const std::string &surfaceName, const SurfaceAudioEntry &entry)
    {
        if (surfaceName.empty())
            return;
        m_Entries[surfaceName] = entry;
    }

    const SurfaceAudioEntry *SurfaceAudioTable::Resolve(const std::string &surfaceName) const
    {
        if (auto it = m_Entries.find(surfaceName); it != m_Entries.end())
            return &it->second;
        if (auto defIt = m_Entries.find("Default"); defIt != m_Entries.end())
            return &defIt->second;
        return nullptr;
    }

    bool SurfaceAudioTable::Serialize(const std::filesystem::path &filepath)
    {
        try
        {
            nlohmann::json root = nlohmann::json::object();
            nlohmann::json surfaces = nlohmann::json::object();
            for (const auto &[name, e] : m_Entries)
            {
                surfaces[name] = {
                    { "cuePath", e.cuePath },
                    { "volume", e.volume },
                    { "pitchMin", e.pitchMin },
                    { "pitchMax", e.pitchMax }
                };
            }
            root["surfaces"] = std::move(surfaces);

            std::error_code ec;
            if (filepath.has_parent_path())
                std::filesystem::create_directories(filepath.parent_path(), ec);

            std::ofstream ofs(filepath);
            if (!ofs.is_open())
                return false;
            ofs << root.dump(2);
            return true;
        }
        catch (...)
        {
            return false;
        }
    }

    bool SurfaceAudioTable::Deserialize(const std::filesystem::path &filepath)
    {
        std::ifstream ifs(filepath);
        if (!ifs.is_open())
            return false;
        try
        {
            const nlohmann::json root = nlohmann::json::parse(ifs);
            m_Entries.clear();
            if (root.contains("surfaces") && root["surfaces"].is_object())
            {
                for (auto &[k, v] : root["surfaces"].items())
                {
                    if (!v.is_object()) continue;
                    SurfaceAudioEntry entry;
                    entry.cuePath = v.value("cuePath", "");
                    entry.volume = v.value("volume", 1.0f);
                    entry.pitchMin = v.value("pitchMin", 0.95f);
                    entry.pitchMax = v.value("pitchMax", 1.05f);
                    m_Entries[k] = std::move(entry);
                }
            }
            SetSourcePath(filepath);
            return true;
        }
        catch (...)
        {
            return false;
        }
    }

    Ref<SurfaceAudioTable> SurfaceAudioTable::CreateFromFile(const std::filesystem::path &filepath)
    {
        auto table = CreateRef<SurfaceAudioTable>();
        if (!table->Deserialize(filepath))
            return nullptr;
        return table;
    }

    void SurfaceAudioTable::SetActive(const Ref<SurfaceAudioTable> &table)
    {
        s_ActiveSurfaceTable = table;
    }

    Ref<SurfaceAudioTable> SurfaceAudioTable::GetActive()
    {
        return s_ActiveSurfaceTable;
    }
}
