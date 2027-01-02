// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_TEST_PATHS_HPP
#define IGN_TEST_PATHS_HPP

#include "ignite_test_paths.hpp"

#include <cstdlib>
#include <filesystem>
#include <string_view>

namespace ignite::test
{
    inline std::filesystem::path GetEnvOrDefault(const char *envVar, const char *fallback)
    {
        if (const char *val = std::getenv(envVar); val && *val)
            return std::filesystem::path(val).lexically_normal();
        return std::filesystem::path(fallback).lexically_normal();
    }

    inline std::filesystem::path RepoRoot()          { return GetEnvOrDefault("IGNITE_REPO_ROOT", IGNITE_REPO_ROOT_DIR); }
    inline std::filesystem::path ProjectsDir()       { return GetEnvOrDefault("IGNITE_PROJECTS_DIR", IGNITE_PROJECTS_DIR); }
    inline std::filesystem::path TestProjectsDir()   { return GetEnvOrDefault("IGNITE_TEST_PROJECTS_DIR", IGNITE_TEST_PROJECTS_DIR); }
    inline std::filesystem::path ExternalAssetsDir() { return GetEnvOrDefault("IGNITE_EXTERNAL_ASSETS_DIR", IGNITE_EXTERNAL_ASSETS_DIR); }

    inline std::filesystem::path TestProject(std::string_view projectName)     { return TestProjectsDir() / projectName; }
    inline std::filesystem::path CoreFixture(std::string_view relPath)         { return TestProjectsDir() / "CoreFixtures" / relPath; }
    inline std::filesystem::path StarterProjectDir(std::string_view name)      { return ProjectsDir() / "StarterProjects" / name; }
    inline std::filesystem::path BistroDir()                                   { return ProjectsDir() / "Bistro"; }

    // Scratch folder strictly for tests that must create/destroy fresh project directories
    inline std::filesystem::path MakeTempDir(std::string_view testName, bool cleanFirst = true)
    {
        std::filesystem::path dir = TestProjectsDir() / ".temp" / testName;
        std::error_code ec;
        if (cleanFirst && std::filesystem::exists(dir, ec))
            std::filesystem::remove_all(dir, ec);
        std::filesystem::create_directories(dir, ec);
        return dir;
    }
}

#define IGNITE_REQUIRE_TEST_PATH(pathExpr)                                              \
    do {                                                                                \
        const std::filesystem::path _ignReqPath = (pathExpr);                           \
        if (!std::filesystem::exists(_ignReqPath)) {                                    \
            GTEST_SKIP() << "Required test asset not present: " << _ignReqPath.string();\
        }                                                                               \
    } while (0)

#endif
