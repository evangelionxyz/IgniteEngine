// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_ASSET_PACKAGER_HPP
#define IGN_ASSET_PACKAGER_HPP

#include "ignite/core/base.hpp"
#include "ignite/core/types.hpp"

#include <cstdint>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace ignite
{
    class Project;

    struct IGN_API AssetPackBuildConfig
    {
        std::filesystem::path outputPackPath;       // e.g. <out>/game.ignpak
        std::filesystem::path engineResourcesDir;   // optional: engine "resources/" folder to embed under "resources/"
        bool includeEngineResources = true;
        bool includeShaderSources = false;          // embed .hlsl/.hlsli (runtime without a shader compiler does not need them)
        bool compress = true;                       // zlib-compress eligible entries
        bool includeScripts = true;                 // Scripts/ directory (Lua + C#)
        bool includeBaked = true;                   // Baked/ directory (GI bakes)
        bool includeScriptBinaries = false;         // Project Bin/ directory (compiled C# assemblies)
        bool stripDevFiles = true;                  // Omit .meta, .csproj, .slnx, .pdb, .luarc.json, .vscode, .zed, .ignite, obj, build
        int compressionLevel = 6;                   // zlib level 1..9
        std::vector<std::pair<std::string, std::filesystem::path>> extraDirectories; // virtualRoot -> diskPath
    };

    struct IGN_API AssetPackBuildResult
    {
        bool success = false;
        std::string errorMessage;
        std::vector<std::string> warnings;
        std::filesystem::path outputPackPath;
        size_t entryCount = 0;
        uint64_t uncompressedBytes = 0;
        uint64_t packedBytes = 0;
    };

    class IGN_API AssetPackager
    {
    public:
        // Packs project (.ixproj, registry, GameSettings, Assets/, Scripts/, Baked/, optional Bin/)
        // and engine resources (including pre-compiled shaders from resources/shaders/bin/*.spirv)
        // into a single .ignpak archive.
        static AssetPackBuildResult BuildPack(Project *project, const AssetPackBuildConfig &config);

        struct SourceFile
        {
            std::string virtualPath;
            std::filesystem::path diskPath;
            uint64_t assetHandle = 0;
            uint16_t assetType = 0;
        };
        static AssetPackBuildResult WritePack(const std::vector<SourceFile> &files, const AssetPackBuildConfig &config);
    };
}

#endif
