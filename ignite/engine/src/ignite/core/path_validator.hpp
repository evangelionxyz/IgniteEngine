// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_PATH_VALIDATOR_HPP
#define IGN_PATH_VALIDATOR_HPP

#include "ignite/core/base.hpp"

#include <filesystem>
#include <initializer_list>
#include <string>
#include <string_view>

#include <glm/vec3.hpp>

namespace ignite::validation
{
    /// Lowercases ASCII characters without locale dependence.
    IGN_API std::string ToLowerAscii(std::string_view input);

    /// Validates a project name for clean C# namespaces, `.csproj`, and `.slnx` generation.
    /// Enforces `^[A-Za-z][A-Za-z0-9_]{1,63}$` and rejects Windows reserved device names.
    IGN_API bool ValidateProjectName(std::string_view name, std::string *outError = nullptr);

    /// Checks whether `path`'s extension matches any entry in `allowedExts` (case-insensitive).
    /// Entries should include the leading dot, e.g. `".ixscene"`.
    IGN_API bool HasAllowedExtension(const std::filesystem::path &path,
                                     std::initializer_list<std::string_view> allowedExts);

    /// Verifies `candidate` resolves inside `rootDir` (or equals `rootDir`),
    /// blocking `..` traversal and prefix-collision attacks (`C:/Proj` vs `C:/Proj2`).
    IGN_API bool IsPathContainedIn(const std::filesystem::path &candidate,
                                   const std::filesystem::path &rootDir);

    /// Returns true if `value` is neither NaN nor infinite.
    IGN_API bool IsFiniteFloat(float value);

    /// Returns true if `value` is finite and within `[minValue, maxValue]`.
    IGN_API bool IsFiniteInRange(float value, float minValue, float maxValue);

    /// Returns true if all components of `value` are finite.
    IGN_API bool IsFiniteVec3(const glm::vec3 &value);
}

#endif // IGN_PATH_VALIDATOR_HPP
