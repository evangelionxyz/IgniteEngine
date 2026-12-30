// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_ASSET_COOKER_HPP
#define IGN_ASSET_COOKER_HPP

#include "ignite/core/base.hpp"
#include "ignite/asset/asset.hpp"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace ignite
{
    class Project;

    struct IGN_API AssetCookConfig
    {
        std::filesystem::path outputDirectory;
        std::filesystem::path engineResourcesDir;
        bool packToIgnpak = true;
        bool validateReferences = true;
        bool stripDevFiles = true;
        bool compressPack = true;
        bool includeOnlyReachableAssets = false;
        bool includeEngineResources = true;
        bool includeShaderSources = false;
        bool includeScripts = true;
        bool includeBaked = true;
        std::vector<AssetHandle> extraSeedScenes;
    };

    struct IGN_API AssetCookReport
    {
        bool success = false;
        std::string errorMessage;
        size_t totalRegistryAssets = 0;
        size_t reachableAssetCount = 0;
        size_t cookedFileCount = 0;
        size_t strippedDevFileCount = 0;
        std::vector<uint64_t> missingHandles;
        std::vector<std::string> brokenReferences;
        std::vector<std::string> warnings;
        std::filesystem::path outputPackPath;
    };

    class IGN_API AssetCooker
    {
    public:
        static bool IsDevOnlyPath(const std::filesystem::path &relativePath);

        static AssetCookReport AnalyzeDependencies(
            Project *project,
            const std::vector<AssetHandle> &extraSeeds = {});

        static AssetCookReport CookProject(
            Project *project,
            const AssetCookConfig &config);
    };
}

#endif
