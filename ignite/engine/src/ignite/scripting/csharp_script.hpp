// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_CSHARP_SCRIPT_HPP
#define IGN_CSHARP_SCRIPT_HPP

#include "ignite/asset/asset.hpp"
#include "ignite/core/base.hpp"
#include "ignite/core/logger.hpp"

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

namespace ignite
{
    /// Lightweight asset wrapper representing a `.cs` source file in the project Scripts folder.
    /// Allows `AssetManager` and `EditorHostLayer` to open, view, hot-reload, and save C# scripts
    /// without failing asset import validation.
    class IGN_API CSharpScript : public Asset
    {
    public:
        CSharpScript() = default;

        explicit CSharpScript(const std::filesystem::path &filepath)
            : m_Filepath(filepath)
        {
            LoadFromFile(filepath);
        }

        virtual AssetType GetAssetType() override { return AssetType::CSharpScript; }

        const std::filesystem::path &GetFilepath() const { return m_Filepath; }
        void SetFilepath(const std::filesystem::path &filepath) { m_Filepath = filepath; }

        const std::string &GetSource() const { return m_Source; }
        void SetSource(const std::string &source) { m_Source = source; }

        bool LoadFromFile(const std::filesystem::path &filepath)
        {
            m_Filepath = filepath;
            if (!std::filesystem::exists(filepath))
            {
                LOG_ERROR("[CSharpScript] File does not exist: {}", filepath.generic_string());
                m_Ready = false;
                return false;
            }

            std::ifstream file(filepath, std::ios::binary);
            if (!file.is_open())
            {
                LOG_ERROR("[CSharpScript] Failed to open file: {}", filepath.generic_string());
                m_Ready = false;
                return false;
            }

            std::stringstream buffer;
            buffer << file.rdbuf();
            m_Source = buffer.str();
            m_Ready = true;
            m_Dirty = false;
            return true;
        }

        bool Reload()
        {
            return LoadFromFile(m_Filepath);
        }

        virtual bool Serialize(const std::filesystem::path &filepath) override
        {
            std::ofstream out(filepath, std::ios::binary | std::ios::trunc);
            if (!out.is_open())
            {
                LOG_ERROR("[CSharpScript] Failed to write file: {}", filepath.generic_string());
                return false;
            }

            out << m_Source;
            const bool ok = out.good();
            if (ok)
            {
                m_Filepath = filepath;
                m_Dirty = false;
            }
            return ok;
        }

        static Ref<CSharpScript> Create(const std::filesystem::path &filepath)
        {
            return CreateRef<CSharpScript>(filepath);
        }

    private:
        std::filesystem::path m_Filepath;
        std::string m_Source;
    };
}

#endif // IGN_CSHARP_SCRIPT_HPP
