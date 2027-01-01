// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_CSHARP_SCRIPT_HPP
#define IGN_CSHARP_SCRIPT_HPP

#include "ignite/asset/asset.hpp"
#include "ignite/core/base.hpp"
#include "ignite/core/logger.hpp"

#include <cctype>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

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

        /// Extracts the primary `Namespace.ClassName` (or `ClassName`) declared inside C# source.
        /// Prefers classes deriving from `Entity` or `ScriptableObject`, falling back to the first class.
        static std::string ExtractClassNameFromSource(const std::string &source, const std::string &fallbackStem = "")
        {
            // Strip line (//) and block (/* */) comments while preserving string literals.
            std::string clean;
            clean.reserve(source.size());
            const size_t len = source.size();
            for (size_t i = 0; i < len;)
            {
                if (source[i] == '"' && (i == 0 || source[i - 1] != '\\'))
                {
                    clean.push_back(' ');
                    ++i;
                    while (i < len)
                    {
                        if (source[i] == '\\' && i + 1 < len) { i += 2; continue; }
                        if (source[i] == '"') { ++i; break; }
                        ++i;
                    }
                    continue;
                }
                if (i + 1 < len && source[i] == '/' && source[i + 1] == '/')
                {
                    i += 2;
                    while (i < len && source[i] != '\n') ++i;
                    continue;
                }
                if (i + 1 < len && source[i] == '/' && source[i + 1] == '*')
                {
                    i += 2;
                    while (i + 1 < len && !(source[i] == '*' && source[i + 1] == '/'))
                    {
                        if (source[i] == '\n') clean.push_back('\n');
                        ++i;
                    }
                    i = (i + 1 < len) ? i + 2 : len;
                    continue;
                }
                clean.push_back(source[i++]);
            }

            auto isIdentChar = [](unsigned char c) { return std::isalnum(c) || c == '_'; };
            auto isIdentStart = [](unsigned char c) { return std::isalpha(c) || c == '_'; };
            auto skipWS = [&](size_t &p)
            {
                while (p < clean.size() && std::isspace(static_cast<unsigned char>(clean[p]))) ++p;
            };
            auto readIdent = [&](size_t &p) -> std::string
            {
                skipWS(p);
                size_t start = p;
                if (p < clean.size() && isIdentStart(static_cast<unsigned char>(clean[p])))
                {
                    ++p;
                    while (p < clean.size() && isIdentChar(static_cast<unsigned char>(clean[p]))) ++p;
                }
                return clean.substr(start, p - start);
            };
            auto readQualified = [&](size_t &p) -> std::string
            {
                std::string out = readIdent(p);
                while (!out.empty())
                {
                    size_t save = p;
                    skipWS(p);
                    if (p < clean.size() && clean[p] == '.')
                    {
                        ++p;
                        std::string next = readIdent(p);
                        if (next.empty()) { p = save; break; }
                        out += ".";
                        out += next;
                    }
                    else
                    {
                        p = save;
                        break;
                    }
                }
                return out;
            };

            std::string activeNamespace;
            std::string firstClass;
            std::string preferredClass;
            int braceDepth = 0;
            std::vector<std::pair<int, std::string>> nsStack;

            size_t p = 0;
            while (p < clean.size())
            {
                char ch = clean[p];
                if (ch == '{')
                {
                    ++braceDepth;
                    ++p;
                    continue;
                }
                if (ch == '}')
                {
                    while (!nsStack.empty() && nsStack.back().first >= braceDepth)
                        nsStack.pop_back();
                    activeNamespace = nsStack.empty() ? std::string{} : nsStack.back().second;
                    if (braceDepth > 0) --braceDepth;
                    ++p;
                    continue;
                }
                if (isIdentStart(static_cast<unsigned char>(ch)))
                {
                    size_t wordStart = p;
                    std::string word = readIdent(p);
                    if (word == "namespace")
                    {
                        std::string ns = readQualified(p);
                        skipWS(p);
                        if (!ns.empty())
                        {
                            if (p < clean.size() && clean[p] == ';')
                            {
                                activeNamespace = ns;
                                nsStack.clear();
                                ++p;
                                continue;
                            }
                            if (p < clean.size() && clean[p] == '{')
                            {
                                ++braceDepth;
                                nsStack.push_back({ braceDepth, nsStack.empty() ? ns : (nsStack.back().second + "." + ns) });
                                activeNamespace = nsStack.back().second;
                                ++p;
                                continue;
                            }
                        }
                        continue;
                    }
                    if (word == "class")
                    {
                        // Ignore generic constraint "where T : class"
                        size_t back = wordStart;
                        while (back > 0 && std::isspace(static_cast<unsigned char>(clean[back - 1]))) --back;
                        if (back > 0 && clean[back - 1] == ':')
                            continue;

                        std::string clsName = readIdent(p);
                        if (!clsName.empty())
                        {
                            std::string fullName = activeNamespace.empty() ? clsName : (activeNamespace + "." + clsName);
                            if (firstClass.empty())
                                firstClass = fullName;

                            // Check base list for Entity / ScriptableObject / GameInstance
                            size_t scan = p;
                            skipWS(scan);
                            if (scan < clean.size() && clean[scan] == '<')
                            {
                                int d = 1; ++scan;
                                while (scan < clean.size() && d > 0)
                                {
                                    if (clean[scan] == '<') ++d;
                                    else if (clean[scan] == '>') --d;
                                    ++scan;
                                }
                                skipWS(scan);
                            }
                            if (scan < clean.size() && clean[scan] == ':')
                            {
                                ++scan;
                                while (scan < clean.size() && clean[scan] != '{' && clean[scan] != ';')
                                {
                                    std::string base = readQualified(scan);
                                    if (base == "Entity" || base == "Ignite.Entity" ||
                                        base == "ScriptableObject" || base == "Ignite.ScriptableObject")
                                    {
                                        preferredClass = fullName;
                                        break;
                                    }
                                    skipWS(scan);
                                    if (scan < clean.size() && clean[scan] == ',') ++scan;
                                    else if (scan < clean.size() && isIdentStart(static_cast<unsigned char>(clean[scan]))) continue;
                                    else break;
                                }
                            }
                            if (!preferredClass.empty())
                                return preferredClass;
                        }
                    }
                    continue;
                }
                ++p;
            }

            if (!preferredClass.empty()) return preferredClass;
            if (!firstClass.empty()) return firstClass;
            return fallbackStem;
        }

    private:
        std::filesystem::path m_Filepath;
        std::string m_Source;
    };
}

#endif // IGN_CSHARP_SCRIPT_HPP
