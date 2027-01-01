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
