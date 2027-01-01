// Copyright (c) Evangelion Manuhutu


#pragma once

#include <array>
#include <cctype>
#include <charconv>
#include <optional>
#include <string>
#include <vector>

#include "ignite/core/rust/core_utils.hpp"

namespace ignite::stringutils
{
    static std::u16string Utf8ToU16(const std::string &utf8)
    {
        std::u16string out;
        out.reserve(utf8.size());
        size_t i = 0;
        while (i < utf8.size())
        {
            const uint8_t c = static_cast<uint8_t>(utf8[i]);
            if (c < 0x80u)
            {
                out.push_back(static_cast<char16_t>(c));
                ++i;
            }
            else if ((c & 0xE0u) == 0xC0u && i + 1 < utf8.size())
            {
                uint32_t cp = ((c & 0x1Fu) << 6) | (static_cast<uint8_t>(utf8[i + 1]) & 0x3Fu);
                out.push_back(static_cast<char16_t>(cp));
                i += 2;
            }
            else if ((c & 0xF0u) == 0xE0u && i + 2 < utf8.size())
            {
                uint32_t cp = ((c & 0x0Fu) << 12) | ((static_cast<uint8_t>(utf8[i + 1]) & 0x3Fu) << 6) |
                    (static_cast<uint8_t>(utf8[i + 2]) & 0x3Fu);
                out.push_back(static_cast<char16_t>(cp));
                i += 3;
            }
            else
            {
                ++i;
            }
        }
        return out;
    }

    static std::string U16ToUtf8(const char16_t *u16)
    {
        if (!u16) return { };
        std::string out;
        for (const char16_t *p = u16; *p != 0; ++p)
        {
            const uint32_t cp = static_cast<uint32_t>(*p);
            if (cp < 0x80u)
            {
                out.push_back(static_cast<char>(cp));
            }
            else if (cp < 0x800u)
            {
                out.push_back(static_cast<char>(0xC0u | (cp >> 6)));
                out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
            }
            else
            {
                out.push_back(static_cast<char>(0xE0u | (cp >> 12)));
                out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
                out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
            }
        }
        return out;
    }

    inline bool StartsWith(std::string_view const& value, std::string_view const& starting)
    {
        std::string v(value);
        std::string s(starting);
        return v.starts_with(s.c_str());
    }

    inline bool EndsWith(std::string_view const &value, std::string_view const &ending)
    {
        std::string v(value);
        std::string e(ending);
        return v.ends_with(e.c_str());
    }

    static std::string ToLower(const std::string &str)
    {
        std::string result(str.size(), '\0');
        size_t len = ::ignite::rust::String::ToLower(str.c_str(), result.data(), result.size() + 1);
        result.resize(len);
        return result;
    }

    static void ReplaceWith(std::string &outStr, const std::string &targetKey, const std::string &replaceKey)
    {
        while (outStr.find(targetKey) != std::string::npos)
        {
            size_t targetPos = outStr.find(targetKey);
            outStr.replace(targetPos, targetKey.size(), replaceKey);
        }
    }

    inline std::string Trim(const std::string &s)
    {
        std::string result(s.size(), '\0');
        size_t len = ::ignite::rust::String::Trim(s.c_str(), result.data(), result.size() + 1);
        result.resize(len);
        return result;
    }

    inline std::vector<std::string> SplitString(const std::string &str, char delimiter)
    {
        std::vector<std::string> result;
        size_t start = 0;
        size_t end = str.find(delimiter);
        while (end != std::string::npos)
        {
            result.push_back(str.substr(start, end - start));
            start = end + 1;
            end = str.find(delimiter, start);
        }
        result.push_back(str.substr(start));
        return result;
    }
}
