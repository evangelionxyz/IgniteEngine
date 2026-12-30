// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"
#include "vfx_effect.hpp"

#include <nlohmann/json.hpp>
#include <fstream>

namespace ignite
{
    static std::string ToLowerExt(const std::filesystem::path &p)
    {
        std::string ext = p.extension().string();
        for (char &c : ext)
            if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        return ext;
    }

    static bool ReadBinaryFile(const std::filesystem::path &filepath, std::vector<uint8_t> &out)
    {
        std::ifstream ifs(filepath, std::ios::binary | std::ios::ate);
        if (!ifs.is_open())
            return false;
        const std::streamsize sz = ifs.tellg();
        if (sz <= 0)
            return false;
        ifs.seekg(0, std::ios::beg);
        out.resize(static_cast<size_t>(sz));
        return static_cast<bool>(ifs.read(reinterpret_cast<char *>(out.data()), sz));
    }

    bool VfxEffect::LoadFromFile(const std::filesystem::path &filepath)
    {
        std::error_code ec;
        if (!std::filesystem::exists(filepath, ec))
            return false;

        SetSourcePath(filepath);
        const std::string ext = ToLowerExt(filepath);

        if (ext == ".ixvfx")
        {
            std::ifstream ifs(filepath);
            if (!ifs.is_open())
                return false;
            try
            {
                nlohmann::json j = nlohmann::json::parse(ifs);
                if (j.contains("source") && j["source"].is_string())
                {
                    std::filesystem::path src = j["source"].get<std::string>();
                    if (src.is_relative())
                        src = filepath.parent_path() / src;
                    m_EffectPath = src.lexically_normal();
                }
                if (j.contains("magnification") && j["magnification"].is_number())
                    m_Magnification = j["magnification"].get<float>();
                if (j.contains("speed") && j["speed"].is_number())
                    m_DefaultSpeed = j["speed"].get<float>();
                if (j.contains("tint") && j["tint"].is_array() && j["tint"].size() == 4)
                {
                    m_DefaultTint = glm::vec4(
                        j["tint"][0].get<float>(),
                        j["tint"][1].get<float>(),
                        j["tint"][2].get<float>(),
                        j["tint"][3].get<float>());
                }
            }
            catch (...)
            {
                return false;
            }
            if (!m_EffectPath.empty() && std::filesystem::exists(m_EffectPath, ec))
                return ReadBinaryFile(m_EffectPath, m_RawBytes);
            return false;
        }

        m_EffectPath = filepath;
        return ReadBinaryFile(filepath, m_RawBytes);
    }

    bool VfxEffect::Serialize(const std::filesystem::path &filepath)
    {
        try
        {
            nlohmann::json j;
            j["source"] = m_EffectPath.generic_string();
            j["magnification"] = m_Magnification;
            j["speed"] = m_DefaultSpeed;
            j["tint"] = { m_DefaultTint.r, m_DefaultTint.g, m_DefaultTint.b, m_DefaultTint.a };

            std::error_code ec;
            if (filepath.has_parent_path())
                std::filesystem::create_directories(filepath.parent_path(), ec);

            std::ofstream ofs(filepath);
            if (!ofs.is_open())
                return false;
            ofs << j.dump(2);
            return true;
        }
        catch (...)
        {
            return false;
        }
    }

    Ref<VfxEffect> VfxEffect::CreateFromFile(const std::filesystem::path &filepath)
    {
        auto effect = CreateRef<VfxEffect>();
        if (!effect->LoadFromFile(filepath))
            return nullptr;
        return effect;
    }
}
