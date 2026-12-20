// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"
#include "path_validator.hpp"

#include <algorithm>
#include <cmath>

namespace ignite::validation
{
    namespace
    {
        bool IsWindowsReservedName(std::string_view lowerName)
        {
            static constexpr std::string_view kReserved[] = {
                "con", "prn", "aux", "nul",
                "com1", "com2", "com3", "com4", "com5", "com6", "com7", "com8", "com9",
                "lpt1", "lpt2", "lpt3", "lpt4", "lpt5", "lpt6", "lpt7", "lpt8", "lpt9"
            };
            for (std::string_view reserved : kReserved)
            {
                if (lowerName == reserved)
                    return true;
            }
            return false;
        }

        std::string NormalizeForContainment(const std::filesystem::path &path)
        {
            std::error_code ec;
            std::filesystem::path resolved = std::filesystem::weakly_canonical(path, ec);
            if (ec || resolved.empty())
            {
                resolved = path.lexically_normal();
            }

            std::string normalized = resolved.generic_string();
#ifdef _WIN32
            normalized = ToLowerAscii(normalized);
#endif
            while (normalized.size() > 1 && normalized.back() == '/')
            {
                // Preserve drive roots such as "c:/".
                if (normalized.size() == 3 && normalized[1] == ':')
                    break;
                normalized.pop_back();
            }
            return normalized;
        }
    }

    std::string ToLowerAscii(std::string_view input)
    {
        std::string out;
        out.reserve(input.size());
        for (unsigned char ch : input)
        {
            if (ch >= 'A' && ch <= 'Z')
                out.push_back(static_cast<char>(ch - 'A' + 'a'));
            else
                out.push_back(static_cast<char>(ch));
        }
        return out;
    }

    bool ValidateProjectName(std::string_view name, std::string *outError)
    {
        auto fail = [&](std::string_view msg) -> bool
        {
            if (outError)
                *outError = std::string(msg);
            return false;
        };

        if (name.empty())
            return fail("Project name cannot be empty.");
        if (name.size() < 2)
            return fail("Project name must be at least 2 characters long.");
        if (name.size() > 64)
            return fail("Project name cannot exceed 64 characters.");

        const unsigned char first = static_cast<unsigned char>(name.front());
        const bool firstIsLetter = (first >= 'A' && first <= 'Z') || (first >= 'a' && first <= 'z');
        if (!firstIsLetter)
            return fail("Project name must start with an ASCII letter (A-Z, a-z).");

        for (unsigned char ch : name)
        {
            const bool ok =
                (ch >= 'A' && ch <= 'Z') ||
                (ch >= 'a' && ch <= 'z') ||
                (ch >= '0' && ch <= '9') ||
                ch == '_';
            if (!ok)
                return fail("Project name may only contain letters, digits, and underscores (no spaces or special characters).");
        }

        if (IsWindowsReservedName(ToLowerAscii(name)))
            return fail("Project name cannot be a reserved Windows device name.");

        if (outError)
            outError->clear();
        return true;
    }

    bool HasAllowedExtension(const std::filesystem::path &path,
                             std::initializer_list<std::string_view> allowedExts)
    {
        if (path.empty())
            return false;

        const std::string ext = ToLowerAscii(path.extension().string());
        if (ext.empty())
            return false;

        for (std::string_view allowed : allowedExts)
        {
            if (ext == ToLowerAscii(allowed))
                return true;
        }
        return false;
    }

    bool IsPathContainedIn(const std::filesystem::path &candidate,
                           const std::filesystem::path &rootDir)
    {
        if (candidate.empty() || rootDir.empty())
            return false;

        const std::string normCandidate = NormalizeForContainment(candidate);
        const std::string normRoot = NormalizeForContainment(rootDir);
        if (normCandidate.empty() || normRoot.empty())
            return false;

        if (normCandidate == normRoot)
            return true;

        if (normCandidate.size() <= normRoot.size())
            return false;

        if (normCandidate.compare(0, normRoot.size(), normRoot) != 0)
            return false;

        if (normRoot.back() == '/')
            return true;

        return normCandidate[normRoot.size()] == '/';
    }

    bool IsFiniteFloat(float value)
    {
        return std::isfinite(value);
    }

    bool IsFiniteInRange(float value, float minValue, float maxValue)
    {
        return std::isfinite(value) && value >= minValue && value <= maxValue;
    }

    bool IsFiniteVec3(const glm::vec3 &value)
    {
        return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
    }
}
