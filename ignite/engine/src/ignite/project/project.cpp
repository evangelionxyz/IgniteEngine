// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"

#include "project.hpp"
#include "ignite/asset/asset_worker.hpp"
#include "ignite/core/string_utils.hpp"
#include "ignite/core/signals/signals.hpp"
#include "ignite/core/logger.hpp"
#include "ignite/scripting/script_engine.hpp"
#include "ignite/scripting/scriptable_object.hpp"
#include "ignite/core/platform_utils.hpp"
#include "ignite/core/application.hpp"
#include "ignite/core/path_validator.hpp"
#include "ignite/core/vfs/pack_file_system.hpp"

#include "ignite/core/time.hpp"
#include "ignite/physics/3d/physics_3d.hpp"

#include "ignite/core/asset_header.hpp"
#include "ignite/serializer/serializer.hpp"
#include "ignite/scene/scene.hpp"
#include "ignite/scene/scene_manager.hpp"
#include "ignite/scene/component.hpp"
#include "ignite/serializer/scene_serializer.hpp"

namespace ignite
{
    static bool FilesHaveIdenticalContent(const std::filesystem::path &lhs, const std::filesystem::path &rhs)
    {
        std::error_code ec;
        if (!std::filesystem::exists(lhs, ec) || !std::filesystem::exists(rhs, ec))
            return false;

        const auto lhsSize = std::filesystem::file_size(lhs, ec);
        if (ec) return false;
        const auto rhsSize = std::filesystem::file_size(rhs, ec);
        if (ec || lhsSize != rhsSize)
            return false;

        std::ifstream a(lhs, std::ios::binary);
        std::ifstream b(rhs, std::ios::binary);
        if (!a.is_open() || !b.is_open())
            return false;

        std::array<char, 65536> bufA{};
        std::array<char, 65536> bufB{};
        while (a && b)
        {
            a.read(bufA.data(), static_cast<std::streamsize>(bufA.size()));
            b.read(bufB.data(), static_cast<std::streamsize>(bufB.size()));
            const std::streamsize countA = a.gcount();
            const std::streamsize countB = b.gcount();
            if (countA != countB)
                return false;
            if (countA > 0 && std::memcmp(bufA.data(), bufB.data(), static_cast<size_t>(countA)) != 0)
                return false;
        }
        return a.eof() && b.eof();
    }

    static bool WriteTextFileIfDifferent(const std::filesystem::path &path, const std::string &content)
    {
        std::error_code ec;
        if (std::filesystem::exists(path, ec))
        {
            std::ifstream in(path, std::ios::binary);
            if (in.is_open())
            {
                std::string existing((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
                if (existing == content)
                    return true;
            }
        }

        std::filesystem::create_directories(path.parent_path(), ec);
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        if (!out.is_open())
            return false;

        out.write(content.data(), static_cast<std::streamsize>(content.size()));
        return out.good();
    }

    static std::filesystem::path FindAuthoritativeLuaStubPath()
    {
        std::error_code ec;
        std::vector<std::filesystem::path> candidates;

        const std::filesystem::path exeDir = vfs::GetExecutableDirectory();
        if (!exeDir.empty())
        {
            candidates.push_back(exeDir / "resources" / "lua" / "ignite.d.lua");
            std::filesystem::path cur = exeDir;
            for (int i = 0; i < 4 && !cur.empty(); ++i)
            {
                candidates.push_back(cur / "ignite" / "editor" / "resources" / "lua" / "ignite.d.lua");
                cur = cur.parent_path();
            }
        }

        std::filesystem::path cwd = std::filesystem::current_path(ec);
        for (int i = 0; i < 4 && !cwd.empty(); ++i)
        {
            candidates.push_back(cwd / "resources" / "lua" / "ignite.d.lua");
            candidates.push_back(cwd / "ignite" / "editor" / "resources" / "lua" / "ignite.d.lua");
            cwd = cwd.parent_path();
        }

        for (const auto &candidate : candidates)
        {
            if (std::filesystem::exists(candidate, ec) && std::filesystem::is_regular_file(candidate, ec))
            {
                return candidate;
            }
        }
        return {};
    }

    const char *Project::ConfigurationToString(ProjectConfiguration config)
    {
        switch (config)
        {
            case ProjectConfiguration::Release:  return "Release";
            case ProjectConfiguration::Shipping: return "Shipping";
            case ProjectConfiguration::Debug:
            default:                             return "Debug";
        }
    }

    static std::string SanitizeCSharpIdentifier(std::string_view name)
    {
        std::string safe;
        safe.reserve(name.size());
        for (unsigned char c : name)
        {
            if (std::isalnum(c) || c == '_')
                safe.push_back(static_cast<char>(c));
            else if (std::isspace(c) || c == '-')
                safe.push_back('_');
        }
        if (safe.empty() || std::isdigit(static_cast<unsigned char>(safe[0])))
            safe.insert(safe.begin(), '_');
        return safe;
    }

    static std::string s_CSSharpScriptTemplate =
R"(using Ignite;
using System;

namespace {PROJECT_NAME};
public class {CLASS_NAME} : Entity
{
    public override void OnCreate()
    {
        // Called when entity created
        Console.WriteLine("Hello From C#!");
    }

    public override void OnDestroy()
    {
        // Called when entity destroyed
    }

    public override void OnUpdate(float deltaTime)
    {
        // Update loop
    }

    public override void OnFixedUpdate()
    {
        // Physics 1/60 loop
    }
}
)";

    static std::string s_LuaScriptTemplate =
R"(-- Ignite Lua Script: {SCRIPT_NAME}
local script = {}

function script.on_create(entity)
end

function script.on_update(entity, delta_time)
end

function script.on_fixed_update(entity)
end

function script.on_destroy(entity)
end

return script
)";

    static std::string s_SlnxTemplate =
R"(<Solution Description="Visual Studio slnx" Version="1.4">
  <Configurations>
    <BuildType Name="Debug" />
    <BuildType Name="Release" />
    <BuildType Name="Shipping" />
    <Platform Name="x64" />
  </Configurations>
  <Project Path="{PROJECT_NAME}.csproj" Id="{GENERATED_GUID}" />
</Solution>
)";

    static std::string s_CSProjTemplate =
R"(<Project Sdk="Microsoft.NET.Sdk">
  <PropertyGroup>
    <OutputType>Library</OutputType>
    <AppDesignerFolder>Properties</AppDesignerFolder>
    <TargetFramework>net10.0</TargetFramework>
    <Configurations>Debug;Release;Shipping</Configurations>
    <EnableDefaultCompileItems>false</EnableDefaultCompileItems>
  </PropertyGroup>
  <PropertyGroup Condition=" '$(Configuration)|$(Platform)' == 'Debug|x64' ">
    <PlatformTarget>x64</PlatformTarget>
    <DebugType>pdbonly</DebugType>
    <DebugSymbols>true</DebugSymbols>
    <Optimize>false</Optimize>
    <OutputPath>Bin\$(Configuration)\</OutputPath>
    <IntermediateOutputPath>Bin\Objs\$(MSBuildProjectName)\</IntermediateOutputPath>
    <DefineConstants></DefineConstants>
    <ErrorReport>prompt</ErrorReport>
    <WarningLevel>4</WarningLevel>
    <AppendTargetFrameworkToOutputPath>false</AppendTargetFrameworkToOutputPath>
    <CopyLocalLockFileAssemblies>true</CopyLocalLockFileAssemblies>
    <EnableDynamicLoading>true</EnableDynamicLoading>
    <ImplicitUsing>enable</ImplicitUsing>
    <Nullable>disable</Nullable>
  </PropertyGroup>
  <PropertyGroup Condition=" '$(Configuration)|$(Platform)' == 'Release|x64' ">
    <PlatformTarget>x64</PlatformTarget>
    <DebugType>none</DebugType>
    <DebugSymbols>false</DebugSymbols>
    <Optimize>true</Optimize>
    <OutputPath>Bin\$(Configuration)\</OutputPath>
    <IntermediateOutputPath>Bin\Objs\$(MSBuildProjectName)\</IntermediateOutputPath>
    <DefineConstants></DefineConstants>
    <ErrorReport>prompt</ErrorReport>
    <WarningLevel>4</WarningLevel>
    <AppendTargetFrameworkToOutputPath>false</AppendTargetFrameworkToOutputPath>
    <CopyLocalLockFileAssemblies>true</CopyLocalLockFileAssemblies>
    <EnableDynamicLoading>true</EnableDynamicLoading>
    <ImplicitUsing>enable</ImplicitUsing>
    <Nullable>disable</Nullable>
  </PropertyGroup>
  <PropertyGroup Condition=" '$(Configuration)|$(Platform)' == 'Shipping|x64' ">
    <PlatformTarget>x64</PlatformTarget>
    <DebugType>none</DebugType>
    <DebugSymbols>false</DebugSymbols>
    <Optimize>true</Optimize>
    <OutputPath>Bin\$(Configuration)\</OutputPath>
    <IntermediateOutputPath>Bin\Objs\$(MSBuildProjectName)\</IntermediateOutputPath>
    <DefineConstants></DefineConstants>
    <ErrorReport>prompt</ErrorReport>
    <WarningLevel>4</WarningLevel>
    <AppendTargetFrameworkToOutputPath>false</AppendTargetFrameworkToOutputPath>
    <CopyLocalLockFileAssemblies>true</CopyLocalLockFileAssemblies>
    <EnableDynamicLoading>true</EnableDynamicLoading>
    <ImplicitUsing>enable</ImplicitUsing>
    <Nullable>disable</Nullable>
  </PropertyGroup>
  <ItemGroup>
    <Compile Include="Scripts\Game.cs" />
  </ItemGroup>
  <ItemGroup>
    <Reference Include="Ignite.ScriptEngine">
      <HintPath>$(SolutionDir)\Bin\Ignite.ScriptEngine.dll</HintPath>
    </Reference>
  </ItemGroup>
</Project>
)";

    static std::string s_BuildProps =
R"(<Project>
    <PropertyGroup>
        <AppendTargetFrameworkToOutputPath>false</AppendTargetFrameworkToOutputPath>
        <BaseOutputPath>$(MSBuildProjectDirectory)\Bin\</BaseOutputPath>
        <IntermediateOutputPath>$(MSBuildProjectDirectory)\Bin\Objs\$(MSBuildProjectName)\</IntermediateOutputPath>
        <GenerateRuntimeConfigurationFiles>true</GenerateRuntimeConfigurationFiles>
    </PropertyGroup>
</Project>
)";

    Project::Project(const ProjectInfo &info)
        : m_Info(info)
    {
        if (m_Info.openMode == ProjectOpenMode::Editor)
        {
            GenerateProject();
        }
        m_Physics2D = CreateScope<physics::Physics2D>();
        m_Physics3D = physics::Physics3D::Create(m_Info.physics3DType);
    }

    void Project::InitScriptEngine()
    {
        if (m_ScriptEngine)
        {
            delete m_ScriptEngine;
            m_ScriptEngine = nullptr;
        }
        m_ScriptEngine = new ScriptEngine(this);
    }

    Project::~Project()
    {
        m_CoreDependencyWatchers.clear();
        if (m_ScriptEngine)
        {
            delete m_ScriptEngine;
            m_ScriptEngine = nullptr;
        }
    }

    std::filesystem::path Project::GetProjectFilepath(const std::filesystem::path &filepath) const
    {
        if (filepath.empty())
        {
            return {};
        }

        if (filepath.is_absolute())
        {
            return filepath.lexically_normal();
        }

        return (m_Info.rootDirectory / filepath).lexically_normal();
    }

    std::filesystem::path Project::GetProjectRelativeFilepath(const std::filesystem::path &filepath) const
    {
        if (filepath.empty())
        {
            return {};
        }

        const std::filesystem::path normalizedRoot = m_Info.rootDirectory.lexically_normal();
        const std::filesystem::path normalizedPath = filepath.lexically_normal();

        if (!normalizedPath.is_absolute())
        {
            return normalizedPath;
        }

        const std::filesystem::path relativePath = normalizedPath.lexically_relative(normalizedRoot);
        if (!relativePath.empty())
        {
            const auto firstComponent = relativePath.begin();
            if (*firstComponent != "..")
            {
                return relativePath;
            }
        }

#ifdef _WIN32
        // std::filesystem::path::lexically_relative is case-sensitive on Windows, so handle
        // mismatched drive-letter or directory casing (e.g. "d:/..." vs "D:/...") explicitly.
        std::string rootStr = normalizedRoot.generic_string();
        std::string pathStr = normalizedPath.generic_string();
        while (rootStr.size() > 1 && rootStr.back() == '/')
        {
            if (rootStr.size() == 3 && rootStr[1] == ':')
                break;
            rootStr.pop_back();
        }
        const std::string lowerRoot = stringutils::ToLower(rootStr);
        const std::string lowerPath = stringutils::ToLower(pathStr);
        if (lowerPath == lowerRoot)
        {
            return {};
        }
        if (lowerPath.size() > lowerRoot.size() && lowerPath.compare(0, lowerRoot.size(), lowerRoot) == 0)
        {
            if (lowerRoot.back() == '/')
            {
                return std::filesystem::path(pathStr.substr(lowerRoot.size())).lexically_normal();
            }
            if (lowerPath[lowerRoot.size()] == '/')
            {
                return std::filesystem::path(pathStr.substr(lowerRoot.size() + 1)).lexically_normal();
            }
        }
#endif

        return normalizedPath;
    }

    void Project::SetActiveScene(const Ref<Scene> &scene)
    {
        m_ActiveScene = scene;
    }

    void Project::SetDefaultScene(AssetHandle handle)
    {
        m_Info.defaultSceneHandle = handle;
    }

    std::vector<std::pair<AssetHandle, AssetMetaData>> Project::ValidateAssetRegistry()
    {
        std::vector<std::pair<AssetHandle, AssetMetaData>> invalidRegistry;
        AssetManager *assetManager = AssetManager::GetInstance();
        if (!assetManager)
            return invalidRegistry;

        const auto normalizeKey = [](const std::filesystem::path &path) -> std::string
        {
            std::string key = stringutils::ToLower(path.lexically_normal().generic_string());
            while (key.size() > 1 && key.back() == '/')
                key.pop_back();
            return key;
        };

        const auto excludedDirectory = [](const std::string &name)
        {
            const std::string lower = stringutils::ToLower(name);
            return lower == "bin" || lower == "obj" || lower == "build" || lower == ".vs"
                || lower == ".git" || lower == ".cache";
        };
        const auto excludedFile = [](const std::filesystem::path &path)
        {
            const std::string filename = stringutils::ToLower(path.filename().string());
            const std::string extension = stringutils::ToLower(path.extension().string());
            return filename == "assetregistry.ixreg" || filename == "premake5.lua"
                || extension == ".meta" || extension == ".slnx" || extension == ".ixproj";
        };

        // Pass 1: Scan disk FIRST before removing any missing entries from the registry.
        struct DiskAsset
        {
            std::filesystem::path relativePath;
            std::filesystem::path absPath;
            AssetType assetType = AssetType::Invalid;
            std::string lowerRelKey;
            std::string lowerFilename;
        };

        std::vector<DiskAsset> diskAssets;
        std::unordered_map<std::string, size_t> diskIndexByKey;

        std::error_code scanError;
        std::vector<std::filesystem::directory_iterator> directories;
        directories.emplace_back(GetDirectory(), std::filesystem::directory_options::skip_permission_denied, scanError);
        if (scanError)
            directories.clear();

        while (!directories.empty())
        {
            auto &directory = directories.back();
            if (directory == std::filesystem::directory_iterator{})
            {
                directories.pop_back();
                continue;
            }

            const std::filesystem::directory_entry entry = *directory;
            std::error_code incrementError;
            directory.increment(incrementError);
            if (incrementError)
                directory = std::filesystem::directory_iterator{};

            const std::filesystem::path path = entry.path();
            std::error_code entryError;
            const std::filesystem::file_status status = entry.status(entryError);
            std::error_code symlinkError;
            const std::filesystem::file_status linkStatus = entry.symlink_status(symlinkError);

            if (!entryError && !symlinkError && std::filesystem::is_directory(status)
                && !std::filesystem::is_symlink(linkStatus))
            {
                if (!excludedDirectory(path.filename().string()))
                {
                    std::error_code childError;
                    std::filesystem::directory_iterator child(
                        path, std::filesystem::directory_options::skip_permission_denied, childError);
                    if (!childError && child != std::filesystem::directory_iterator{})
                        directories.push_back(std::move(child));
                }
            }
            else if (!entryError && std::filesystem::is_regular_file(status) && !excludedFile(path))
            {
                const std::filesystem::path relativePath = GetProjectRelativeFilepath(path).lexically_normal();
                if (!relativePath.empty() && !relativePath.is_absolute()
                    && (relativePath.begin() == relativePath.end() || *relativePath.begin() != ".."))
                {
                    const std::string extension = stringutils::ToLower(relativePath.extension().string());
                    const AssetType assetType = GetAssetTypeFromExtension(extension);
                    if (assetType != AssetType::Invalid
                        && assetType != AssetType::Metadata
                        && assetType != AssetType::Project
                        && !IsRawMeshSourceType(assetType)
                        && !IsRawMeshSourceExtension(extension))
                    {
                        DiskAsset da;
                        da.relativePath = relativePath;
                        da.absPath = path;
                        da.assetType = assetType;
                        da.lowerRelKey = normalizeKey(relativePath);
                        da.lowerFilename = stringutils::ToLower(relativePath.filename().string());

                        const size_t idx = diskAssets.size();
                        if (diskIndexByKey.emplace(da.lowerRelKey, idx).second)
                        {
                            diskAssets.push_back(std::move(da));
                        }
                    }
                }
            }
        }

        // Pass 2: Classify existing registry entries BEFORE removing anything.
        bool changed = false;
        const AssetRegistry registrySnapshot = assetManager->GetAssetAssetRegistry();
        std::unordered_set<AssetHandle> keptHandles;
        std::unordered_set<size_t> matchedDiskIndices;
        std::map<AssetHandle, AssetMetaData> missingByHandle;

        for (const auto &[handle, metadata] : registrySnapshot)
        {
            const std::string ext = metadata.filepath.extension().string();
            const bool isInvalidType = metadata.filepath.empty()
                || IsRawMeshSourceType(metadata.type)
                || IsRawMeshSourceExtension(ext);
            if (isInvalidType)
            {
                missingByHandle.emplace(handle, metadata);
                continue;
            }

            const std::filesystem::path rel = GetProjectRelativeFilepath(metadata.filepath).lexically_normal();
            const std::string relKey = normalizeKey(rel);
            const auto diskIt = diskIndexByKey.find(relKey);
            if (diskIt != diskIndexByKey.end())
            {
                const size_t idx = diskIt->second;
                keptHandles.insert(handle);
                matchedDiskIndices.insert(idx);

                const DiskAsset &da = diskAssets[idx];
                if (metadata.filepath.lexically_normal() != da.relativePath || metadata.type != da.assetType)
                {
                    AssetMetaData corrected = metadata;
                    corrected.filepath = da.relativePath;
                    corrected.type = da.assetType;
                    assetManager->AssignMetaData(handle, corrected);
                    changed = true;
                }
            }
            else
            {
                missingByHandle.emplace(handle, metadata);
            }
        }

        // Pass 3: Resolve unregistered disk files with handle recovery.
        std::unordered_set<AssetHandle> claimedHandles = keptHandles;
        std::map<std::pair<std::string, std::string>, size_t> dirRenameVotes;

        const auto recordDirRename = [&](const std::filesystem::path &oldRel, const std::filesystem::path &newRel)
        {
            std::filesystem::path oldDir = oldRel.lexically_normal().parent_path();
            std::filesystem::path newDir = newRel.lexically_normal().parent_path();
            while (!oldDir.empty() && !newDir.empty())
            {
                const std::string oldDirKey = normalizeKey(oldDir);
                const std::string newDirKey = normalizeKey(newDir);
                if (oldDirKey == newDirKey || oldDirKey.empty() || newDirKey.empty())
                    break;

                dirRenameVotes[{ oldDirKey, newDirKey }]++;

                const std::string oldLeaf = stringutils::ToLower(oldDir.filename().string());
                const std::string newLeaf = stringutils::ToLower(newDir.filename().string());
                if (oldLeaf != newLeaf)
                    break;

                oldDir = oldDir.parent_path();
                newDir = newDir.parent_path();
            }
        };

        std::vector<size_t> remainingUnmatched;
        std::unordered_set<size_t> duplicateClaimedDiskIndices;

        // Sub-pass 3a: Recover handles from IGNA headers and legacy .meta sidecars.
        for (size_t idx = 0; idx < diskAssets.size(); ++idx)
        {
            if (matchedDiskIndices.contains(idx))
                continue;

            const DiskAsset &da = diskAssets[idx];
            AssetHandle candidate = AssetHandle(0);

            IgniteAssetHeader hdr{};
            if (PeekAssetHeader(da.absPath, hdr) && hdr.assetHandle != 0)
            {
                candidate = AssetHandle(hdr.assetHandle);
            }
            else
            {
                std::error_code ec;
                const std::filesystem::path metaPath = da.absPath.string() + ".meta";
                if (std::filesystem::exists(metaPath, ec) && !ec)
                {
                    JsonNode metaNode = Serializer::Deserialize(metaPath);
                    if (metaNode && metaNode["ASSET_HANDLE"])
                    {
                        candidate = AssetHandle(metaNode["ASSET_HANDLE"].as<uint64_t>(0));
                    }
                }
            }

            if (candidate != AssetHandle(0))
            {
                if (!claimedHandles.contains(candidate))
                {
                    AssetMetaData updated;
                    if (auto missingIt = missingByHandle.find(candidate); missingIt != missingByHandle.end())
                    {
                        updated = missingIt->second;
                        recordDirRename(missingIt->second.filepath, da.relativePath);
                        missingByHandle.erase(missingIt);
                    }
                    updated.filepath = da.relativePath;
                    updated.type = da.assetType;
                    assetManager->AssignMetaData(candidate, updated);
                    claimedHandles.insert(candidate);
                    changed = true;
                    continue;
                }
                else
                {
                    // Duplicate copy of an already-kept/claimed binary asset: mint a fresh handle in 3c.
                    duplicateClaimedDiskIndices.insert(idx);
                }
            }

            remainingUnmatched.push_back(idx);
        }

        // Sub-pass 3b: Recover non-IGNA files via inferred directory-rename mappings, then unique (type, filename).
        if (!remainingUnmatched.empty() && !missingByHandle.empty())
        {
            struct DirRenameRule
            {
                std::string oldDir;
                std::string newDir;
                size_t votes = 0;
            };
            std::vector<DirRenameRule> rules;
            rules.reserve(dirRenameVotes.size());
            for (const auto &[pair, votes] : dirRenameVotes)
                rules.push_back({ pair.first, pair.second, votes });

            std::sort(rules.begin(), rules.end(), [](const DirRenameRule &a, const DirRenameRule &b)
            {
                if (a.votes != b.votes)
                    return a.votes > b.votes;
                return a.oldDir.size() > b.oldDir.size();
            });

            // Build lookup from normalized missing relative path -> handle (excluding invalid/raw mesh source).
            std::unordered_map<std::string, AssetHandle> missingByKey;
            for (const auto &[h, meta] : missingByHandle)
            {
                if (meta.filepath.empty()
                    || IsRawMeshSourceType(meta.type)
                    || IsRawMeshSourceExtension(meta.filepath.extension().string()))
                {
                    continue;
                }
                const std::string key = normalizeKey(GetProjectRelativeFilepath(meta.filepath));
                missingByKey.emplace(key, h);
            }

            std::vector<size_t> afterDirMatch;
            afterDirMatch.reserve(remainingUnmatched.size());

            for (size_t idx : remainingUnmatched)
            {
                if (duplicateClaimedDiskIndices.contains(idx))
                {
                    afterDirMatch.push_back(idx);
                    continue;
                }

                const DiskAsset &da = diskAssets[idx];
                bool matched = false;
                for (const DirRenameRule &rule : rules)
                {
                    const std::string newPrefix = rule.newDir + "/";
                    if (da.lowerRelKey.rfind(newPrefix, 0) != 0)
                        continue;

                    const std::string expectedOldKey = rule.oldDir + da.lowerRelKey.substr(rule.newDir.size());
                    const auto missKeyIt = missingByKey.find(expectedOldKey);
                    if (missKeyIt == missingByKey.end())
                        continue;

                    const AssetHandle h = missKeyIt->second;
                    const auto missingIt = missingByHandle.find(h);
                    if (missingIt == missingByHandle.end() || missingIt->second.type != da.assetType || claimedHandles.contains(h))
                        continue;

                    AssetMetaData updated = missingIt->second;
                    updated.filepath = da.relativePath;
                    updated.type = da.assetType;
                    assetManager->AssignMetaData(h, updated);
                    claimedHandles.insert(h);
                    missingByKey.erase(missKeyIt);
                    missingByHandle.erase(missingIt);
                    changed = true;
                    matched = true;
                    break;
                }

                if (!matched)
                    afterDirMatch.push_back(idx);
            }

            // Fallback: unique (assetType, lowercaseFilename) match across remaining missing vs unmatched disk files.
            using NameKey = std::pair<int, std::string>;
            std::map<NameKey, std::vector<AssetHandle>> missingByTypeName;
            for (const auto &[h, meta] : missingByHandle)
            {
                if (meta.filepath.empty()
                    || IsRawMeshSourceType(meta.type)
                    || IsRawMeshSourceExtension(meta.filepath.extension().string()))
                {
                    continue;
                }
                const std::string fname = stringutils::ToLower(meta.filepath.filename().string());
                missingByTypeName[{ static_cast<int>(meta.type), fname }].push_back(h);
            }

            std::map<NameKey, size_t> diskCountByTypeName;
            for (size_t idx : afterDirMatch)
            {
                if (duplicateClaimedDiskIndices.contains(idx))
                    continue;
                const DiskAsset &da = diskAssets[idx];
                diskCountByTypeName[{ static_cast<int>(da.assetType), da.lowerFilename }]++;
            }

            std::vector<size_t> afterUniqueMatch;
            afterUniqueMatch.reserve(afterDirMatch.size());
            for (size_t idx : afterDirMatch)
            {
                if (duplicateClaimedDiskIndices.contains(idx))
                {
                    afterUniqueMatch.push_back(idx);
                    continue;
                }

                const DiskAsset &da = diskAssets[idx];
                const NameKey nameKey{ static_cast<int>(da.assetType), da.lowerFilename };
                const auto missVecIt = missingByTypeName.find(nameKey);
                if (missVecIt != missingByTypeName.end()
                    && missVecIt->second.size() == 1
                    && diskCountByTypeName[nameKey] == 1)
                {
                    const AssetHandle h = missVecIt->second.front();
                    const auto missingIt = missingByHandle.find(h);
                    if (missingIt != missingByHandle.end() && !claimedHandles.contains(h))
                    {
                        AssetMetaData updated = missingIt->second;
                        recordDirRename(missingIt->second.filepath, da.relativePath);
                        updated.filepath = da.relativePath;
                        updated.type = da.assetType;
                        assetManager->AssignMetaData(h, updated);
                        claimedHandles.insert(h);
                        missingByHandle.erase(missingIt);
                        changed = true;
                        continue;
                    }
                }

                afterUniqueMatch.push_back(idx);
            }

            remainingUnmatched.swap(afterUniqueMatch);
        }

        // Sub-pass 3c: Mint fresh handles for truly new files and duplicate copies.
        for (size_t idx : remainingUnmatched)
        {
            const DiskAsset &da = diskAssets[idx];
            AssetHandle newHandle;
            do
            {
                newHandle = AssetHandle();
            } while (newHandle == AssetHandle(0) || claimedHandles.contains(newHandle) || assetManager->IsAssetHandleValid(newHandle));

            AssetMetaData metadata;
            metadata.type = da.assetType;
            metadata.filepath = da.relativePath;
            assetManager->AssignMetaData(newHandle, metadata);
            claimedHandles.insert(newHandle);
            changed = true;
        }

        // Pass 4: Prune ONLY genuinely deleted or invalid entries remaining in missingByHandle.
        for (const auto &[handle, metadata] : missingByHandle)
        {
            invalidRegistry.emplace_back(handle, metadata);
            assetManager->RemoveAsset(handle);
            changed = true;
        }

        if (changed)
            SerializeAssetRegistry();

        return invalidRegistry;
    }

    void Project::SerializeAssetRegistry() const
    {
        AssetManager *assetManager = AssetManager::GetInstance();
        if (!assetManager || m_Info.assetRegistryFilepath.empty())
            return;

        const std::filesystem::path registryPath = m_Info.rootDirectory / m_Info.assetRegistryFilepath;
        Serializer assetSr(registryPath);
        assetSr.BeginMap();
        assetSr.BeginMap("AssetRegistry");
        assetSr.BeginSequence("Assets");
        for (const auto &[handle, metadata] : assetManager->GetAssetAssetRegistry())
        {
            if (metadata.type == AssetType::Invalid || metadata.filepath.empty())
                continue;

            assetSr.BeginMap();
            assetSr.AddKeyValue("Handle", static_cast<uint64_t>(handle));
            assetSr.AddKeyValue("Type", AssetTypeToString(metadata.type));
            assetSr.AddKeyValue("Filepath", GetProjectRelativeFilepath(metadata.filepath).generic_string());
            assetSr.EndMap();
        }
        assetSr.EndSequence();
        assetSr.EndMap();
        assetSr.SerializeBinaryWithMagic(kIgniteAssetRegistryTypeMagic, AssetType::Metadata, AssetHandle(0), 1, true);
    }

    const std::string Project::GetAssetDisplayName(AssetHandle handle) const
    {
        return AssetManager::GetInstance()->GetAssetDisplayName(handle);
    }

    bool Project::Serialize(const std::filesystem::path &filepath)
    {
        if (!validation::HasAllowedExtension(filepath, { ".ixproj" }))
        {
            LOG_ERROR("[Project] Refusing to serialize project metadata to non-.ixproj file: {}", filepath.generic_string());
            return false;
        }

        Serializer projectSr(filepath);

        projectSr.BeginMap(); // START

        {
            projectSr.BeginMap("Project");

            projectSr.AddKeyValue("Version", Application::GetVersion());
            projectSr.AddKeyValue("Name", m_Info.name);
            projectSr.AddKeyValue("AssetPath", m_Info.assetDirectory.generic_string());
            projectSr.AddKeyValue("ScriptsPath", m_Info.scriptsDirectory.generic_string());
            projectSr.AddKeyValue("AssetRegistry", m_Info.assetRegistryFilepath.generic_string());
            projectSr.AddKeyValue("DefaultSceneHandle", m_Info.defaultSceneHandle);
            projectSr.AddKeyValue("DefaultWorldHandle", m_Info.defaultWorldHandle);
            if (!m_Info.gameInstanceClass.empty())
                projectSr.AddKeyValue("GameInstanceClass", m_Info.gameInstanceClass);

            std::string configStr = "Debug";
            if (m_Info.configuration == ProjectConfiguration::Release) configStr = "Release";
            else if (m_Info.configuration == ProjectConfiguration::Shipping) configStr = "Shipping";
            projectSr.AddKeyValue("Configuration", configStr);

            projectSr.BeginMap("Physics");
            projectSr.AddKeyValue("Gravity", m_Info.physicsSettings.gravity);
            projectSr.AddKeyValue("LayerCount", m_Info.physicsSettings.layerCount);
            projectSr.BeginSequence("LayerNames");
            for (uint32_t i = 0; i < physics::MAX_PHYSICS_LAYERS; ++i)
            {
                projectSr.AddValue(m_Info.physicsSettings.layerNames[i]);
            }
            projectSr.EndSequence();
            projectSr.BeginSequence("CollisionMasks");
            for (uint32_t i = 0; i < physics::MAX_PHYSICS_LAYERS; ++i)
            {
                projectSr.AddValue(m_Info.physicsSettings.collisionMasks[i]);
            }
            projectSr.EndSequence();
            projectSr.EndMap();

            projectSr.BeginMap("Server");
            projectSr.AddKeyValue("Port", m_Info.serverSettings.port);
            projectSr.AddKeyValue("TickRate", m_Info.serverSettings.tickRate);
            projectSr.AddKeyValue("SnapshotRate", m_Info.serverSettings.snapshotRate);
            projectSr.AddKeyValue("MaxClients", m_Info.serverSettings.maxClients);
            projectSr.AddKeyValue("HandshakeTimeout", m_Info.serverSettings.handshakeTimeoutSec);
            projectSr.AddKeyValue("ChatMinInterval", m_Info.serverSettings.chatMinIntervalSec);
            projectSr.AddKeyValue("AutoStart", m_Info.serverSettings.autoStart);
            if (!m_Info.serverSettings.defaultScene.empty())
                projectSr.AddKeyValue("DefaultScene", m_Info.serverSettings.defaultScene);
            projectSr.EndMap();

            projectSr.BeginMap("Editor");
            projectSr.AddKeyValue("UndoHistoryLimit", m_Info.editorSettings.undoHistoryLimit);
            projectSr.AddKeyValue("RecordSelectionUndo", m_Info.editorSettings.recordSelectionUndo);
            projectSr.EndMap();

            projectSr.BeginMap("Navigation");
            projectSr.AddKeyValue("DefaultLayerMask", m_Info.navigationSettings.defaultLayerMask);
            projectSr.AddKeyValue("StaticOnly", m_Info.navigationSettings.staticOnly);
            projectSr.AddKeyValue("SkipSensors", m_Info.navigationSettings.skipSensors);
            projectSr.AddKeyValue("IncludeWithoutRigidbody", m_Info.navigationSettings.includeWithoutRigidbody);
            projectSr.EndMap();

            projectSr.EndMap();
        }

        projectSr.EndMap(); // END
        projectSr.Serialize();
        // set dirty flags
        this->SetDirtyFlag(false);

        SerializeAssetRegistry();

        // Save dirty assets
        auto &loadedAssets = AssetManager::GetInstance()->GetLoadedAssets();
        for (auto &[handle, metadata] : AssetManager::GetInstance()->GetAssetAssetRegistry())
        {
            auto it = loadedAssets.find(handle);
            if (it != loadedAssets.end())
            {
                if (it->second && it->second->IsDirty())
                {
                    const std::filesystem::path absPath = GetProjectFilepath(metadata.filepath);
                    if (!absPath.empty())
                    {
                        it->second->Serialize(absPath);
                        it->second->SetDirtyFlag(false);
                    }
                }
            }
        }

        return true;
    }

    bool Project::ParseProjectInfo(const std::filesystem::path &filepath, ProjectInfo &outInfo)
    {
        std::error_code ec;
        if ((!std::filesystem::exists(filepath, ec) || ec) && !vfs::VfsFileExists(filepath))
        {
            LOG_ERROR("[Project Serializer] File does not exists {}", filepath.string());
            return false;
        }

        // Check extension (case-insensitive)
        if (!validation::HasAllowedExtension(filepath, { ".ixproj" }))
        {
            LOG_ERROR("[Project Serializer] Invalid project file: {}", filepath.generic_string());
            return false;
        }

        JsonNode projectFileNode = Serializer::Deserialize(filepath);
        JsonNode projectNode = projectFileNode["Project"];
        if (!projectNode || !projectNode["Name"] || !projectNode["AssetPath"] ||
            !projectNode["AssetRegistry"] || !projectNode["DefaultSceneHandle"])
        {
            LOG_ERROR("[Project Serializer] Invalid or incomplete project schema: {}", filepath.generic_string());
            return false;
        }

        ProjectInfo info;
        info.name = projectNode["Name"].as<std::string>();
        info.filepath = filepath;
        info.rootDirectory = filepath.parent_path();
        info.assetDirectory = projectNode["AssetPath"].as<std::string>();
        info.scriptsDirectory = projectNode["ScriptsPath"]
            ? projectNode["ScriptsPath"].as<std::string>()
            : "Scripts";
        info.assetRegistryFilepath = projectNode["AssetRegistry"].as<std::string>();
        info.defaultSceneHandle = AssetHandle(projectNode["DefaultSceneHandle"].as<uint64_t>());
        if (projectNode["DefaultWorldHandle"])
            info.defaultWorldHandle = AssetHandle(projectNode["DefaultWorldHandle"].as<uint64_t>());
        if (projectNode["GameInstanceClass"])
            info.gameInstanceClass = projectNode["GameInstanceClass"].as<std::string>();

        if (projectNode["Configuration"])
        {
            std::string configStr = projectNode["Configuration"].as<std::string>();
            if (configStr == "Debug") info.configuration = ProjectConfiguration::Debug;
            else if (configStr == "Release") info.configuration = ProjectConfiguration::Release;
            else if (configStr == "Shipping") info.configuration = ProjectConfiguration::Shipping;
        }
        else
        {
            info.configuration = ProjectConfiguration::Debug;
        }

        if (JsonNode physNode = projectNode["Physics"])
        {
            if (auto n = physNode["Gravity"]) info.physicsSettings.gravity = n.as<glm::vec3>();
            if (auto n = physNode["LayerCount"]) info.physicsSettings.layerCount = n.as<uint32_t>();
            if (JsonNode namesNode = physNode["LayerNames"])
            {
                uint32_t idx = 0;
                for (JsonNode nameNode : namesNode)
                {
                    if (idx < physics::MAX_PHYSICS_LAYERS)
                    {
                        info.physicsSettings.layerNames[idx++] = nameNode.as<std::string>();
                    }
                }
            }
            if (JsonNode masksNode = physNode["CollisionMasks"])
            {
                uint32_t idx = 0;
                for (JsonNode maskNode : masksNode)
                {
                    if (idx < physics::MAX_PHYSICS_LAYERS)
                    {
                        info.physicsSettings.collisionMasks[idx++] = maskNode.as<uint32_t>();
                    }
                }
            }
        }

        if (JsonNode serverNode = projectNode["Server"])
        {
            if (auto n = serverNode["Port"]) info.serverSettings.port = n.as<uint16_t>();
            if (auto n = serverNode["TickRate"]) info.serverSettings.tickRate = n.as<uint16_t>();
            if (auto n = serverNode["SnapshotRate"]) info.serverSettings.snapshotRate = n.as<uint16_t>();
            if (auto n = serverNode["MaxClients"]) info.serverSettings.maxClients = n.as<uint32_t>();
            if (auto n = serverNode["HandshakeTimeout"]) info.serverSettings.handshakeTimeoutSec = n.as<double>();
            if (auto n = serverNode["ChatMinInterval"]) info.serverSettings.chatMinIntervalSec = n.as<double>();
            if (auto n = serverNode["AutoStart"]) info.serverSettings.autoStart = n.as<bool>();
            if (auto n = serverNode["DefaultScene"]) info.serverSettings.defaultScene = n.as<std::string>();
        }

        if (JsonNode editorNode = projectNode["Editor"])
        {
            if (auto n = editorNode["UndoHistoryLimit"])
                info.editorSettings.undoHistoryLimit = std::clamp<uint32_t>(n.as<uint32_t>(200u), 1u, 10000u);
            if (auto n = editorNode["RecordSelectionUndo"])
                info.editorSettings.recordSelectionUndo = n.as<bool>(true);
        }

        if (JsonNode navNode = projectNode["Navigation"])
        {
            if (auto n = navNode["DefaultLayerMask"])
                info.navigationSettings.defaultLayerMask = n.as<uint32_t>(0xFFFFFFFFu);
            if (auto n = navNode["StaticOnly"])
                info.navigationSettings.staticOnly = n.as<bool>(true);
            if (auto n = navNode["SkipSensors"])
                info.navigationSettings.skipSensors = n.as<bool>(true);
            if (auto n = navNode["IncludeWithoutRigidbody"])
                info.navigationSettings.includeWithoutRigidbody = n.as<bool>(true);
        }

        outInfo = std::move(info);
        return true;
    }

    static Ref<Project> LoadRegistryIntoProject(const ProjectInfo &info)
    {
        Ref<Project> project = Project::Create(info);
        if (!project)
            return nullptr;

        auto assetManager = AssetManager::GetInstance();
        if (assetManager && !info.assetRegistryFilepath.empty())
        {
            std::filesystem::path assetRegFilepath = info.rootDirectory / info.assetRegistryFilepath;
            JsonNode assetRegFileNode = Serializer::Deserialize(assetRegFilepath);
            JsonNode assetRegNode = assetRegFileNode["AssetRegistry"];

            assetManager->SetActiveProject(project);

            const JsonNode assetNodes = assetRegNode["Assets"];

            Timer timer;
            LOG_WARN("[Project] Deserializing Asset Registries {} items...", assetNodes.size());
            for (const auto &assetNode : assetNodes)
            {
                AssetHandle handle = AssetHandle(assetNode["Handle"].as<uint64_t>());
                AssetMetaData metadata;
                metadata.type = AssetTypeFromString(assetNode["Type"].as<std::string>());
                metadata.filepath = assetNode["Filepath"].as<std::string>();

                if (metadata.type == AssetType::Invalid)
                    continue;

                assetManager->AssignMetaData(handle, metadata);
            }
            LOG_WARN("[Project] Deserializing Asset Registries took {}s", timer.Elapsed());
            timer.Reset();
        }
        return project;
    }

    Ref<Project> Project::LoadProjectCoreOnWorker(
        const ProjectInfo &info,
        Ref<Scene> &outLoadedScene,
        std::filesystem::path &outScenePath,
        AssetHandle &outSceneHandle)
    {
        outLoadedScene.reset();
        outScenePath.clear();
        outSceneHandle = AssetHandle(0);

        AssetWorker::ReportStatus("Preparing project files...", 0.15f);
        Ref<Project> project = LoadRegistryIntoProject(info);
        if (!project)
            return nullptr;

        AssetWorker::ReportStatus("Validating asset registry...", 0.40f);
        project->ValidateAssetRegistry();

        AssetHandle defSceneHandle = project->GetInfo().defaultSceneHandle;
        if (AssetManager *am = AssetManager::GetInstance())
        {
            if (defSceneHandle != AssetHandle(0))
            {
                const AssetMetaData meta = am->GetMetaData(defSceneHandle);
                if (!meta.filepath.empty())
                {
                    const std::filesystem::path scenePath = project->GetProjectFilepath(meta.filepath);
                    std::error_code ec;
                    if (std::filesystem::exists(scenePath, ec) && std::filesystem::is_regular_file(scenePath, ec))
                    {
                        AssetWorker::ReportStatus("Loading default scene...", 0.70f);
                        Ref<Scene> loaded = SceneSerializer::Deserialize(scenePath, project.get());
                        if (loaded)
                        {
                            loaded->handle = defSceneHandle;
                            loaded->SetDirtyFlag(false);
                            outLoadedScene = loaded;
                            outScenePath = scenePath;
                            outSceneHandle = defSceneHandle;
                        }
                    }
                }
            }
        }

        AssetWorker::ReportStatus("Finalizing project...", 0.90f);
        return project;
    }

    Ref<Project> Project::CreateProjectCoreOnWorker(
        const std::string &name,
        const std::filesystem::path &parentDirectory,
        Ref<Scene> &outLoadedScene,
        std::filesystem::path &outScenePath,
        AssetHandle &outSceneHandle)
    {
        outLoadedScene.reset();
        outScenePath.clear();
        outSceneHandle = AssetHandle(0);

        const std::string cleanName = name;
        std::error_code ec;
        std::filesystem::path projectRoot = parentDirectory / cleanName;
        if (!std::filesystem::create_directories(projectRoot, ec) || ec)
        {
            LOG_ERROR("[Project] Could not create project directory '{}': {}", projectRoot.generic_string(), ec.message());
            return nullptr;
        }

        AssetWorker::ReportStatus("Generating project structure...", 0.25f);
        std::filesystem::path projectFile = projectRoot / (cleanName + ".ixproj");

        ProjectInfo info;
        info.name = cleanName;
        info.filepath = projectFile;
        info.rootDirectory = projectRoot;
        info.assetDirectory = "Assets";
        info.scriptsDirectory = "Scripts";
        info.assetRegistryFilepath = "AssetRegistry.ixreg";
        info.configuration = ProjectConfiguration::Debug;

        Ref<Project> project = Project::Create(info);
        if (!project)
        {
            LOG_ERROR("[Project] Failed to create project '{}'", cleanName);
            return nullptr;
        }

        AssetWorker::ReportStatus("Creating default scene...", 0.60f);
        Ref<Scene> defaultScene = Scene::Create(project.get());
        if (defaultScene)
        {
            Entity camEntity = SceneManager::CreateCamera(defaultScene.get(), "Main Camera");
            auto &cam = camEntity.GetComponent<CameraComponent>();
            cam.primary = true;
            cam.camera.projectionType = ProjectionType::Orthographic;
            cam.camera.orthoSize = 10.0f;
            cam.camera.nearPlane = 0.1f;
            cam.camera.farPlane = 500.0f;
            camEntity.GetComponent<TransformComponent>().local.translation = glm::vec3(0.0f, 0.0f, 5.0f);

            Entity quadEntity = SceneManager::CreateSprite(defaultScene.get(), "Quad 2D");
            auto &sc = quadEntity.GetComponent<Sprite2DComponent>();
            sc.color = glm::vec4(0.2f, 0.6f, 1.0f, 1.0f);
            auto &tc = quadEntity.GetComponent<TransformComponent>();
            tc.local.scale = glm::vec3(2.0f, 2.0f, 1.0f);

            defaultScene->OnUpdateEdit(0.0f);

            std::filesystem::path scenesDir = project->GetAssetDirectory() / "Scenes";
            std::filesystem::create_directories(scenesDir);
            std::filesystem::path scenePath = scenesDir / "Default.ixscene";

            SceneSerializer serializer(defaultScene, project.get());
            serializer.Serialize(scenePath);

            if (AssetManager *am = AssetManager::GetInstance())
            {
                am->SetActiveProject(project);
                AssetHandle sceneHandle = am->ImportAsset(scenePath);
                project->SetDefaultScene(sceneHandle);
                defaultScene->handle = sceneHandle;
                outSceneHandle = sceneHandle;
            }
            defaultScene->SetDirtyFlag(false);
            outLoadedScene = defaultScene;
            outScenePath = scenePath;
            project->SetActiveScene(defaultScene);
        }

        AssetWorker::ReportStatus("Saving project file...", 0.85f);
        project->Serialize(projectFile);
        LOG_INFO("[Project] Created project '{}' at '{}'", cleanName, projectFile.generic_string());
        return project;
    }

    Ref<Project> Project::Deserialize(const std::filesystem::path &filepath, ProjectOpenMode openMode)
    {
        ProjectInfo info;
        if (!ParseProjectInfo(filepath, info))
            return nullptr;
        info.openMode = openMode;

        // Now safe to unload previous project
        CloseActive();

        return LoadRegistryIntoProject(info);
    }

    Ref<Project> Project::Create(const ProjectInfo &info)
    {
        return CreateRef<Project>(info);
    }

    Ref<Project> Project::GetActive()
    {
        if (!s_ActiveProject)
        {
            if (AssetManager *am = AssetManager::GetInstance())
            {
                s_ActiveProject = am->LockActiveProject();
            }
        }
        return s_ActiveProject;
    }

    void Project::SetActive(const Ref<Project> &project)
    {
        s_ActiveProject = project;
        if (AssetManager *am = AssetManager::GetInstance())
        {
            am->SetActiveProject(project);
        }
    }

    Ref<Project> Project::New(const std::string &name, const std::filesystem::path &parentDirectory)
    {
        std::string validationError;
        if (!validation::ValidateProjectName(name, &validationError))
        {
            LOG_ERROR("[Project] Invalid project name '{}': {}", name, validationError);
            return nullptr;
        }

        std::error_code ec;
        if (parentDirectory.empty() || !std::filesystem::exists(parentDirectory, ec) ||
            !std::filesystem::is_directory(parentDirectory, ec))
        {
            LOG_ERROR("[Project] Parent directory does not exist: '{}'", parentDirectory.generic_string());
            return nullptr;
        }

        std::filesystem::path projectRoot = parentDirectory / name;
        if (std::filesystem::exists(projectRoot, ec))
        {
            LOG_ERROR("[Project] Refusing to overwrite existing directory: '{}'", projectRoot.generic_string());
            return nullptr;
        }

        if (!std::filesystem::create_directories(projectRoot, ec) || ec)
        {
            LOG_ERROR("[Project] Could not create project directory '{}': {}", projectRoot.generic_string(), ec.message());
            return nullptr;
        }

        // Close any active project only after validation & directory creation succeed.
        CloseActive();

        const std::string cleanName = name;
        std::filesystem::path projectFile = projectRoot / (cleanName + ".ixproj");

        ProjectInfo info;
        info.name = cleanName;
        info.filepath = projectFile;
        info.rootDirectory = projectRoot;
        info.assetDirectory = "Assets";
        info.scriptsDirectory = "Scripts";
        info.assetRegistryFilepath = "AssetRegistry.ixreg";
        info.configuration = ProjectConfiguration::Debug;

        Ref<Project> project = Project::Create(info);
        if (!project)
        {
            LOG_ERROR("[Project] Failed to create project '{}'", cleanName);
            return nullptr;
        }

        SetActive(project);
        project->InitScriptEngine();

        // Create default scene with camera and 2D quad
        Ref<Scene> defaultScene = Scene::Create(project.get());
        if (defaultScene)
        {
            // Primary camera
            Entity camEntity = SceneManager::CreateCamera(defaultScene.get(), "Main Camera");
            auto &cam = camEntity.GetComponent<CameraComponent>();
            cam.primary = true;
            cam.camera.projectionType = ProjectionType::Orthographic;
            cam.camera.orthoSize = 10.0f;
            cam.camera.nearPlane = 0.1f;
            cam.camera.farPlane = 500.0f;
            camEntity.GetComponent<TransformComponent>().local.translation = glm::vec3(0.0f, 0.0f, 5.0f);

            // 2D Quad Sprite
            Entity quadEntity = SceneManager::CreateSprite(defaultScene.get(), "Quad 2D");
            auto &sc = quadEntity.GetComponent<Sprite2DComponent>();
            sc.color = glm::vec4(0.2f, 0.6f, 1.0f, 1.0f);
            auto &tc = quadEntity.GetComponent<TransformComponent>();
            tc.local.scale = glm::vec3(2.0f, 2.0f, 1.0f);

            defaultScene->OnUpdateEdit(0.0f);

            std::filesystem::path scenesDir = project->GetAssetDirectory() / "Scenes";
            std::filesystem::create_directories(scenesDir);
            std::filesystem::path scenePath = scenesDir / "Default.ixscene";

            SceneSerializer serializer(defaultScene, project.get());
            serializer.Serialize(scenePath);

            if (AssetManager *am = AssetManager::GetInstance())
            {
                AssetHandle sceneHandle = am->ImportAsset(scenePath);
                project->SetDefaultScene(sceneHandle);
            }

            project->SetActiveScene(defaultScene);
        }

        project->Serialize(projectFile);
        LOG_INFO("[Project] Created project '{}' at '{}'", cleanName, projectFile.generic_string());
        return project;
    }

    Ref<Project> Project::Open(const std::filesystem::path &filepath, ProjectOpenMode openMode)
    {
        Ref<Project> project = Project::Deserialize(filepath, openMode);

        if (!project)
        {
            LOG_ERROR("[Project] Failed to deserialize project: {}", filepath.generic_string());
            return nullptr;
        }

        SetActive(project);
        project->InitScriptEngine();
        if (openMode == ProjectOpenMode::Editor)
        {
            project->ValidateAssetRegistry();
        }

        AssetHandle defSceneHandle = project->GetInfo().defaultSceneHandle;
        Ref<Scene> activeScene = nullptr;
        if (AssetManager *am = AssetManager::GetInstance())
        {
            if (defSceneHandle != AssetHandle(0))
            {
                activeScene = am->GetAssetImmediate<Scene>(defSceneHandle);
            }
        }

        if (!activeScene)
        {
            activeScene = Scene::Create(project.get());
            Entity camEntity = SceneManager::CreateCamera(activeScene.get(), "Main Camera");
            auto &cam = camEntity.GetComponent<CameraComponent>();
            cam.primary = true;
            cam.camera.projectionType = ProjectionType::Orthographic;
            cam.camera.orthoSize = 10.0f;
            camEntity.GetComponent<TransformComponent>().local.translation = glm::vec3(0.0f, 0.0f, 5.0f);

            Entity quadEntity = SceneManager::CreateSprite(activeScene.get(), "Quad 2D");
            auto &sc = quadEntity.GetComponent<Sprite2DComponent>();
            sc.color = glm::vec4(0.2f, 0.6f, 1.0f, 1.0f);
            auto &tc = quadEntity.GetComponent<TransformComponent>();
            tc.local.scale = glm::vec3(2.0f, 2.0f, 1.0f);

            activeScene->OnUpdateEdit(0.0f);
        }

        project->SetActiveScene(activeScene);
        LOG_INFO("[Project] Opened project '{}' from '{}'", project->GetInfo().name, filepath.generic_string());
        return project;
    }

    bool Project::SaveActive()
    {
        Ref<Project> active = GetActive();
        if (!active)
            return false;

        if (Ref<Scene> scene = active->LockActiveScene())
        {
            if (AssetManager *am = AssetManager::GetInstance())
            {
                const auto &meta = am->GetMetaData(scene->handle);
                if (!meta.filepath.empty())
                {
                    std::filesystem::path scenePath = active->GetProjectFilepath(meta.filepath);
                    SceneSerializer serializer(scene, active.get());
                    serializer.Serialize(scenePath);
                }
            }
        }

        return active->Serialize(active->GetFilepath());
    }

    void Project::CloseActive()
    {
        Ref<Project> active = s_ActiveProject;
        if (!active)
        {
            if (AssetManager *am = AssetManager::GetInstance())
            {
                active = am->LockActiveProject();
            }
        }

        if (!active)
            return;

        if (Ref<Scene> scene = active->LockActiveScene())
        {
            scene->OnStop();
            active->SetActiveScene(nullptr);
        }

        if (AssetManager *am = AssetManager::GetInstance())
        {
            am->Reset();
            am->SetActiveProject(nullptr);
        }

        s_ActiveProject.reset();
    }

    bool Project::IsCoreDependenciesUpToDate()
    {
        if (!m_Info.generateCSharpProject)
            return true;
#ifdef IGN_PLATFORM_ANDROID
        return true;
#endif
        static std::array<std::string, 5> coreDeps =
        {
            "Ignite.ScriptEngine.dll",
            "Ignite.ScriptEngine.deps.json",
            "MochiSharp.Managed.dll",
            "MochiSharp.Managed.deps.json",
            "MochiSharp.Managed.runtimeconfig.json"
        };

        // Candidate source directories to search for dependencies. Prefer the executable directory.
        const std::filesystem::path exeDir = vfs::GetExecutableDirectory();
        const std::filesystem::path projectBinDir = GetScriptBinDirectory();

        std::lock_guard<std::mutex> lock(m_CoreDependencyMutex);

        bool isUpToDate = true;
        for (auto &dep : coreDeps)
        {
            const std::filesystem::path targetDepFilename = projectBinDir / dep;
            const std::filesystem::path depFilename = exeDir / dep;

            m_CoreDependenciesPending[dep] = true;
            if (!std::filesystem::exists(depFilename))
            {
                const bool targetExists = std::filesystem::exists(targetDepFilename);
                m_CoreDependencies[dep] = targetExists;
                if (!targetExists)
                    isUpToDate = false;
                continue;
            }

            if (!std::filesystem::exists(targetDepFilename))
            {
                isUpToDate = false;
                m_CoreDependencies[dep] = false;
                continue;
            }

            const auto srcTime = std::filesystem::last_write_time(depFilename.string());
            const auto dstTime = std::filesystem::last_write_time(targetDepFilename.string());

            bool sameOrNewer = (srcTime <= dstTime);
            if (!sameOrNewer)
            {
                // If an unrelated engine C++ build updated file timestamps without changing binary bytes,
                // keep the project dependency intact so opening does not trigger an unnecessary C# rebuild.
                sameOrNewer = FilesHaveIdenticalContent(depFilename, targetDepFilename);
            }

            m_CoreDependencies[dep] = sameOrNewer;
            if (!sameOrNewer)
                isUpToDate = false;
        }

        // copy if not up to date
        if (!isUpToDate)
        {
            CopyCoreDependencies();
        }

        StartCoreDependencyWatchers();
        return isUpToDate;
    }

    bool Project::BuildSolution(bool forceRebuild) const
    {
        std::string unusedLog;
        return BuildSolutionWithLog(forceRebuild, unusedLog);
    }

    bool Project::BuildSolutionWithLog(bool forceRebuild, std::string &outLog) const
    {
        outLog.clear();
        if (!m_Info.generateCSharpProject)
        {
            outLog = "C# project generation is disabled for this project.";
            return false;
        }
#ifdef IGN_PLATFORM_ANDROID
        (void)forceRebuild;
        return std::filesystem::exists(GetScriptModulePath());
#else
        const std::filesystem::path modulePath = GetScriptModulePath();
        const std::filesystem::path solutionPath = GetSolutionFilepath();
        bool buildSuccess = !std::filesystem::exists(solutionPath) && std::filesystem::exists(modulePath);

        const char *configStr = ConfigurationToString(m_Info.configuration);

        auto runBuildCapture = [&outLog](const std::string &cmd) -> int
        {
            const std::string fullCmd = cmd + " 2>&1";
#if defined(_WIN32)
            FILE *pipe = _popen(fullCmd.c_str(), "r");
#else
            FILE *pipe = popen(fullCmd.c_str(), "r");
#endif
            if (!pipe)
            {
                outLog += "Failed to launch build command: " + cmd + "\n";
                return -1;
            }
            char buf[512];
            while (fgets(buf, sizeof(buf), pipe) != nullptr)
            {
                outLog += buf;
            }
#if defined(_WIN32)
            return _pclose(pipe);
#else
            return pclose(pipe);
#endif
        };

        if (std::filesystem::exists(solutionPath))
        {
            std::error_code ec;
            const std::filesystem::path objAssets = GetDirectory() / "obj" / "project.assets.json";
            const std::filesystem::path binObjAssets = GetDirectory() / "Bin" / "Objs" / m_Info.name / "project.assets.json";
            const bool hasRestoredAssets = std::filesystem::exists(objAssets, ec) || std::filesystem::exists(binObjAssets, ec);

            AssetWorker::ReportStatus("Building Solution...", 0.6f);

            int rc = -1;
            if (!forceRebuild && hasRestoredAssets)
            {
                const std::string fastCmd = std::format("dotnet build \"{}\" -c \"{}\" --no-restore --nologo",
                    solutionPath.generic_string(), configStr);
                rc = runBuildCapture(fastCmd);
            }

            if (rc != 0)
            {
                outLog.clear();
                const std::string restoreBuildCmd = std::format("dotnet build \"{}\" -c \"{}\" {} --nologo",
                    solutionPath.generic_string(), configStr, forceRebuild ? "--no-incremental" : "");
                rc = runBuildCapture(restoreBuildCmd);
            }

            if (rc != 0)
            {
                const std::string fallbackCmd = std::format("msbuild \"{}\" /t:Build /p:Configuration=\"{}\" /p:Platform=\"x64\" /v:minimal /nologo",
                    solutionPath.generic_string(), configStr);
                outLog += "\n--- msbuild fallback ---\n";
                rc = runBuildCapture(fallbackCmd);
            }

            buildSuccess = (rc == 0) && std::filesystem::exists(modulePath);
        }

        // Notify script engine that the build finished; the script engine will
        // load the assembly and then emit SignalType::Project for the editor layer.
        SignalBus::Emit(SuccessResultSignal{ buildSuccess, SignalType::ScriptEngine });
        AssetWorker::ReportStatus("Ready", 1.0f);

        if (!buildSuccess)
        {
            LOG_ERROR("[Project] Failed to build Solution '{}' for configuration '{}'\n{}",
                solutionPath.generic_string(), configStr, outLog);
        }
        else if (!outLog.empty())
        {
            LOG_INFO("[Project] Build succeeded for '{}'\n{}", solutionPath.filename().generic_string(), outLog);
        }
        return buildSuccess;
#endif
    }

    void Project::CreateCSharpScript(const std::filesystem::path &filepath)
    {
        if (std::filesystem::exists(filepath))
            return;

        std::error_code ec;
        if (filepath.has_parent_path())
            std::filesystem::create_directories(filepath.parent_path(), ec);

        std::string scriptTemplate = s_CSSharpScriptTemplate;
        stringutils::ReplaceWith(scriptTemplate, "{PROJECT_NAME}", SanitizeCSharpIdentifier(m_Info.name));

        std::string className = SanitizeCSharpIdentifier(filepath.stem().string());
        stringutils::ReplaceWith(scriptTemplate, "{CLASS_NAME}", className);

        std::ofstream out(filepath, std::ios::out);
        out << scriptTemplate;
        out.close();

        RegenerateCSharpProject();

        if (auto *assetManager = AssetManager::GetInstance())
        {
            assetManager->ImportAsset(filepath);
        }
    }

    void Project::CreateLuaScript(const std::filesystem::path &filepath)
    {
        if (std::filesystem::exists(filepath))
            return;

        std::error_code ec;
        if (filepath.has_parent_path())
            std::filesystem::create_directories(filepath.parent_path(), ec);

        std::string scriptTemplate = s_LuaScriptTemplate;
        std::string scriptName = filepath.stem().string();
        stringutils::ReplaceWith(scriptTemplate, "{SCRIPT_NAME}", scriptName);

        std::ofstream out(filepath, std::ios::out);
        out << scriptTemplate;
        out.close();

        if (auto *assetManager = AssetManager::GetInstance())
        {
            assetManager->ImportAsset(filepath);
        }

        SyncLuaTooling();
    }

    void Project::CreateScriptableObject(const std::string &className, const std::string &fileName, const std::filesystem::path &targetDirectory)
    {
        // Build output path: <targetDirectory>/<fileName>.ixso
        const std::string safeFileName = fileName.empty() ? className : fileName;
        const std::filesystem::path filepath = targetDirectory / (safeFileName + GetAssetExtensionFromType(AssetType::ScriptableObject));

        // Avoid overwriting - generate a unique name
        std::filesystem::path outPath = filepath;
        {
            uint32_t suffix = 1;
            while (std::filesystem::exists(outPath))
            {
                outPath = targetDirectory / std::format("{}_{}{}", safeFileName, suffix, GetAssetExtensionFromType(AssetType::ScriptableObject));
                ++suffix;
            }
        }

        // Create and immediately serialize a default ScriptableObject
        auto so = ScriptableObject::Create(className);
        so->Serialize(outPath);
        so->SetReadyFlag(true);

        // Register it in the asset manager
        const auto relPath = GetProjectRelativeFilepath(outPath);
        AssetHandle handle = AssetManager::GetInstance()->GetAssetHandle(relPath);
        if (handle == AssetHandle(0))
        {
            handle = AssetHandle(); // new UUID
        }
        so->handle = handle;

        AssetMetaData metadata;
        metadata.filepath = relPath;
        metadata.type = AssetType::ScriptableObject;
        AssetManager::GetInstance()->AssignAsset(handle, so);
        AssetManager::GetInstance()->AssignMetaData(handle, metadata);

        LOG_INFO("[Project] Created ScriptableObject '{}' at '{}'", className, outPath.generic_string());
    }

    void Project::RegenerateCSharpProject() const
    {
        if (!m_Info.generateCSharpProject)
        {
            LOG_TRACE("[Project] Skipping C# project regeneration for '{}' (generateCSharpProject = false).", m_Info.name);
            return;
        }

        std::filesystem::path scriptsDir = GetScriptsDirectory();

        std::string compileItems;
        if (std::filesystem::exists(scriptsDir))
        {
            for (auto &p : std::filesystem::recursive_directory_iterator(scriptsDir.string()))
            {
                if (!p.is_regular_file())
                    continue;

                if (p.path().extension() == ".cs")
                {
                    std::filesystem::path rel = std::filesystem::relative(p.path().string(), GetDirectory());
                    std::string includepath = rel.generic_string();
#if defined(PLATFORM_WINDOWS)
                    std::replace(includepath.begin(), includepath.end(), '/', '\\');
#endif
                    compileItems += "    <Compile Include=\"" + includepath + "\" />\n";
                }
            }
        }

        std::string csproj = s_CSProjTemplate;
        size_t pos = csproj.find("  <ItemGroup>\n    <Compile Include=\"Scripts\\Game.cs\" />\n  </ItemGroup>");
        if (pos != std::string::npos)
        {
            std::string newItemGroup = "  <ItemGroup>\n" + compileItems + "  </ItemGroup>";
            csproj.replace(pos, std::string("  <ItemGroup>\n    <Compile Include=\"Scripts\\Game.cs\" />\n  </ItemGroup>").length(), newItemGroup);
        }

        // C# Project
        std::ofstream out(GetDirectory() / (m_Info.name + ".csproj"), std::ios::out);
        out << csproj;
        out.close();

        // Build props
        out = std::ofstream(GetDirectory() / "Directory.Build.props", std::ios::out);
        out << s_BuildProps;
        out.close();

        // Invalidate compiled DLL so BuildSolution triggers a rebuild
        std::error_code ec;
        std::filesystem::remove(GetScriptModulePath(), ec);
    }

    void Project::CreateDirectories() const
    {
        // Create root directory
        if (!std::filesystem::exists(m_Info.rootDirectory))
            std::filesystem::create_directories(m_Info.rootDirectory);

        // Create script bin only when C# project scaffolding is enabled
        if (m_Info.generateCSharpProject)
        {
            std::filesystem::path projectBinDir = GetScriptBinDirectory();
            if (!std::filesystem::exists(projectBinDir))
                std::filesystem::create_directories(projectBinDir);
        }

        // Create asset directory
        std::filesystem::path assetDirectory = GetAssetDirectory();
        if (!std::filesystem::exists(assetDirectory))
            std::filesystem::create_directories(assetDirectory);

        // Create script directory
        std::filesystem::path scriptDirectory = GetScriptsDirectory();
        if (!std::filesystem::exists(scriptDirectory))
            std::filesystem::create_directories(scriptDirectory);
    }

    void Project::CopyCoreDependencies()
    {
#ifdef IGN_PLATFORM_ANDROID
        return;
#endif
        const std::filesystem::path projectBinDir = GetScriptBinDirectory();

        // copy Ignite.ScriptEngine.dll to project dir
        // Candidate source directories to search for dependencies. Prefer the executable directory.
        const std::filesystem::path exeDir = vfs::GetExecutableDirectory();

        bool depAvailable = false;
        for (auto &[dep, upToDate] : m_CoreDependencies)
        {
            const std::filesystem::path targetDepFilename = projectBinDir / dep;
            const std::filesystem::path depFilename = exeDir / dep;
            if (!std::filesystem::exists(depFilename))
                continue;

            // Skip copy if the target is newer or equal
            if (upToDate)
            {
                LOG_INFO("[Project] Dependency \"{}\" is up to date.", dep);
                depAvailable = true;
                continue;
            }

            try
            {
                AssetWorker::ReportStatus(std::format("Copying Dependency {}", dep));

                LOG_WARN("[Project] Copying script dependency \"{}\".", dep);
                std::filesystem::copy_file(depFilename.string(), targetDepFilename.string(), std::filesystem::copy_options::overwrite_existing);
                depAvailable = true;
            }
            catch (...) { }
        }

        LOG_ASSERT(depAvailable, "[Project] Failed to copy script dependencies");
    }

    void Project::OnCoreDependencyChanged(const std::string &path, const filewatch::Event eventType)
    {
        if (eventType != filewatch::Event::added && eventType != filewatch::Event::modified)
            return;

        {
            std::lock_guard lock(m_CoreDependencyMutex);
            const auto it = m_CoreDependenciesPending.find(path);
            if (it == m_CoreDependenciesPending.end() || !it->second)
                return;
            it->second = false;
        }

        using namespace std::chrono_literals;

        const std::filesystem::path exeDir = vfs::GetExecutableDirectory();
        const std::filesystem::path sourcePath = exeDir / path;
        if (!std::filesystem::exists(sourcePath))
        {
            LOG_ERROR("[Project] Dependency {} is not found!", sourcePath.generic_string());
            std::lock_guard lock(m_CoreDependencyMutex);
            m_CoreDependenciesPending[path] = true;
            return;
        }

        const std::filesystem::path targetPath = GetScriptBinDirectory() / sourcePath.filename();

        for (int i = 0; i < 80; ++i)
        {
            std::error_code ec;
            if (!std::filesystem::exists(sourcePath.string(), ec) || ec)
            {
                std::this_thread::sleep_for(25ms);
                continue;
            }

            const auto fileSize = std::filesystem::file_size(sourcePath.string(), ec);
            if (ec)
            {
                std::this_thread::sleep_for(25ms);
                continue;
            }

            std::ifstream stream(sourcePath.string(), std::ios::binary);
            if (!stream.good())
            {
                std::this_thread::sleep_for(25ms);
                continue;
            }

            std::this_thread::sleep_for(25ms);
            std::error_code ecAfter;
            const auto fileSizeAfter = std::filesystem::file_size(sourcePath.string(), ecAfter);
            if (!ecAfter && fileSize == fileSizeAfter)
            {
                break;
            }
        }

        if (FilesHaveIdenticalContent(sourcePath, targetPath))
        {
            std::lock_guard lock(m_CoreDependencyMutex);
            m_CoreDependenciesPending[path] = true;
            return;
        }

        bool success = false;
        try
        {
            std::filesystem::copy_file(sourcePath.string(), targetPath.string(), std::filesystem::copy_options::overwrite_existing);
            LOG_TRACE("[Project] Dependency {} available", sourcePath.generic_string());
            success = true;
        }
        catch (...)
        {
            // Failed to copy
        }

        {
            std::lock_guard lock(m_CoreDependencyMutex);
            m_CoreDependenciesPending[path] = true;
        }

        if (!success)
            return;

        auto checkPendingDeps = [this]() -> bool
        {
            std::lock_guard lock(m_CoreDependencyMutex);
            for (const auto &ready : m_CoreDependenciesPending | std::views::values)
            {
                if (!ready)
                    return false;
            }

            return true;
        };

        // Check every dependencies update
        if (checkPendingDeps())
        {
            LOG_TRACE("[Project] Dependencies are up to date.");
            BuildSolution(false);
        }
    }

    void Project::StartCoreDependencyWatchers()
    {
        m_CoreDependencyWatchers.clear();
#ifndef IGN_PLATFORM_ANDROID
        const std::filesystem::path exeDir = vfs::GetExecutableDirectory();
        for (const auto &depFilepath : m_CoreDependencies | std::views::keys)
        {
            const std::filesystem::path depFilename = exeDir / depFilepath;
            if (!std::filesystem::exists(depFilename))
                continue;

            m_CoreDependencyWatchers.push_back(vfs::WatchFile(depFilename,
                [this](const std::string &path, const filewatch::Event eventType) {
                OnCoreDependencyChanged(path, eventType);
            }));
        }
#endif
    }

    void Project::SyncLuaTooling() const
    {
        if (m_Info.rootDirectory.empty())
            return;

        std::error_code ec;
        const std::filesystem::path projectDir = GetDirectory();
        if (!std::filesystem::exists(projectDir, ec))
            return;

        // Sync LuaCATS API definition stub into <ProjectDir>/.ignite/lua/ignite.d.lua
        const std::filesystem::path stubSrc = FindAuthoritativeLuaStubPath();
        const std::filesystem::path stubDstDir = projectDir / ".ignite" / "lua";
        const std::filesystem::path stubDst = stubDstDir / "ignite.d.lua";
        if (!stubSrc.empty())
        {
            std::filesystem::create_directories(stubDstDir, ec);
            if (!FilesHaveIdenticalContent(stubSrc, stubDst))
            {
                std::filesystem::copy_file(stubSrc, stubDst, std::filesystem::copy_options::overwrite_existing, ec);
            }
        }

        // .luarc.json for lua-language-server (VSCode sumneko.lua & Zed)
        {
            nlohmann::ordered_json luarc = nlohmann::ordered_json::object();
            const std::filesystem::path luarcPath = projectDir / ".luarc.json";
            if (std::filesystem::exists(luarcPath, ec))
            {
                try
                {
                    std::ifstream in(luarcPath);
                    if (in.is_open())
                        luarc = nlohmann::ordered_json::parse(in);
                }
                catch (...) { luarc = nlohmann::ordered_json::object(); }
            }

            if (!luarc.is_object())
                luarc = nlohmann::ordered_json::object();

            luarc["$schema"] = "https://raw.githubusercontent.com/LuaLS/vscode-lua/master/setting/schema.json";
            luarc["runtime.version"] = "Lua 5.4";
            luarc["workspace.library"] = nlohmann::ordered_json::array({ ".ignite/lua" });
            luarc["workspace.checkThirdParty"] = false;
            luarc["diagnostics.globals"] = nlohmann::ordered_json::array({ "Ignite" });
            luarc["diagnostics.disable"] = nlohmann::ordered_json::array({ "lowercase-global" });
            if (!luarc.contains("hint.enable"))
                luarc["hint.enable"] = true;
            if (!luarc.contains("completion.callSnippet"))
                luarc["completion.callSnippet"] = "Replace";

            WriteTextFileIfDifferent(luarcPath, luarc.dump(4) + "\n");
        }

        // .vscode/extensions.json & .vscode/settings.json
        {
            const std::filesystem::path vscodeDir = projectDir / ".vscode";
            std::filesystem::create_directories(vscodeDir, ec);

            const std::filesystem::path extPath = vscodeDir / "extensions.json";
            if (!std::filesystem::exists(extPath, ec))
            {
                nlohmann::ordered_json ext = nlohmann::ordered_json::object();
                ext["recommendations"] = nlohmann::ordered_json::array({ "sumneko.lua" });
                WriteTextFileIfDifferent(extPath, ext.dump(4) + "\n");
            }

            const std::filesystem::path settingsPath = vscodeDir / "settings.json";
            nlohmann::ordered_json settings = nlohmann::ordered_json::object();
            if (std::filesystem::exists(settingsPath, ec))
            {
                try
                {
                    std::ifstream in(settingsPath);
                    if (in.is_open())
                        settings = nlohmann::ordered_json::parse(in);
                }
                catch (...) { settings = nlohmann::ordered_json::object(); }
            }
            if (!settings.is_object())
                settings = nlohmann::ordered_json::object();

            if (!settings.contains("files.associations") || !settings["files.associations"].is_object())
                settings["files.associations"] = nlohmann::ordered_json::object();
            settings["files.associations"]["*.lua"] = "lua";
            settings["Lua.runtime.version"] = "Lua 5.4";
            settings["Lua.workspace.library"] = nlohmann::ordered_json::array({ ".ignite/lua" });
            settings["Lua.workspace.checkThirdParty"] = false;
            settings["Lua.diagnostics.globals"] = nlohmann::ordered_json::array({ "Ignite" });

            WriteTextFileIfDifferent(settingsPath, settings.dump(4) + "\n");
        }

        // .zed/settings.json
        {
            const std::filesystem::path zedDir = projectDir / ".zed";
            std::filesystem::create_directories(zedDir, ec);

            const std::filesystem::path zedPath = zedDir / "settings.json";
            nlohmann::ordered_json zed = nlohmann::ordered_json::object();
            if (std::filesystem::exists(zedPath, ec))
            {
                try
                {
                    std::ifstream in(zedPath);
                    if (in.is_open())
                        zed = nlohmann::ordered_json::parse(in);
                }
                catch (...) { zed = nlohmann::ordered_json::object(); }
            }
            if (!zed.is_object())
                zed = nlohmann::ordered_json::object();

            auto &lsp = zed["lsp"];
            if (!lsp.is_object()) lsp = nlohmann::ordered_json::object();
            auto &luaLs = lsp["lua-language-server"];
            if (!luaLs.is_object()) luaLs = nlohmann::ordered_json::object();
            auto &lsSettings = luaLs["settings"];
            if (!lsSettings.is_object()) lsSettings = nlohmann::ordered_json::object();
            auto &lua = lsSettings["Lua"];
            if (!lua.is_object()) lua = nlohmann::ordered_json::object();

            lua["runtime"] = nlohmann::ordered_json({ { "version", "Lua 5.4" } });
            lua["workspace"] = nlohmann::ordered_json({
                { "library", nlohmann::ordered_json::array({ ".ignite/lua" }) },
                { "checkThirdParty", false }
            });
            lua["diagnostics"] = nlohmann::ordered_json({
                { "globals", nlohmann::ordered_json::array({ "Ignite" }) },
                { "disable", nlohmann::ordered_json::array({ "lowercase-global" }) }
            });

            WriteTextFileIfDifferent(zedPath, zed.dump(4) + "\n");
        }
    }

    void Project::GenerateProject()
    {
        CreateDirectories();
        if (!m_Info.generateCSharpProject)
        {
            return;
        }
#ifdef IGN_PLATFORM_ANDROID
        return;
#endif

        // Packaged runtime builds already ship the compiled script module without a .slnx
        std::filesystem::path solutionFilepath = GetSolutionFilepath();
        if (!std::filesystem::exists(solutionFilepath) && std::filesystem::exists(GetScriptModulePath()))
        {
            IsCoreDependenciesUpToDate();
            return;
        }

        // Generate the Visual Studio project if there is no solution file
        if (!std::filesystem::exists(solutionFilepath))
        {
            // Create visual studio .slnx
            {
                std::string slnx = s_SlnxTemplate;
                std::string guidStr = "{00000000-0000-0000-0000-000000000000}";
#ifdef PLATFORM_WINDOWS
                GUID gidReference;
                HRESULT hCreateGuid = CoCreateGuid(&gidReference);
                std::stringstream guidStream;
                if (SUCCEEDED(hCreateGuid))
                {
                    guidStream << std::uppercase << std::hex << std::setfill('0')
                        << std::setw(8) << gidReference.Data1 << "-"
                        << std::setw(4) << gidReference.Data2 << "-"
                        << std::setw(4) << gidReference.Data3 << "-"
                        << std::setw(2) << static_cast<unsigned short>(gidReference.Data4[0])
                        << std::setw(2) << static_cast<unsigned short>(gidReference.Data4[1]) << "-";
                    for (int i = 2; i < 8; ++i)
                        guidStream << std::setw(2) << static_cast<unsigned short>(gidReference.Data4[i]);
                    guidStr = guidStream.str();
                }
#endif
                stringutils::ReplaceWith(slnx, "{GENERATED_GUID}", guidStr);
                stringutils::ReplaceWith(slnx, "{PROJECT_NAME}", m_Info.name);
                std::ofstream slnOut(solutionFilepath, std::ios::out);
                slnOut << slnx;
                slnOut.close();

                LOG_TRACE("[Project] Generate C# Project GUID {}", guidStr);
            }

            // Create .csproj
            {
                // Build ItemGroup for all .cs files under Scripts directory
                std::filesystem::path scriptsDir = GetScriptsDirectory();
                std::string compileItems;

                for (auto &p : std::filesystem::recursive_directory_iterator(scriptsDir.string()))
                {
                    if (!p.is_regular_file())
                        continue;

                    if (p.path().extension() == ".cs")
                    {
                        // compute path relative to project directory
                        std::filesystem::path rel = std::filesystem::relative(p.path().string(), GetDirectory());
                        std::string includepath = rel.generic_string();
                        // convert forward slashes to backslashes for csproj
                        std::replace(includepath.begin(), includepath.end(), '/', '\\');
                        compileItems += "  <Compile Include=\"" + includepath + "\" />\n";

                        LOG_TRACE("[Project] Add file {} to C# Project", includepath);
                    }
                }

                // If no .cs files found, create Game.cs using template but do not overwrite if exists
                if (compileItems.empty())
                {
                    std::filesystem::path defaultCSharpScriptFilepath = scriptsDir / "Game.cs";
                    if (!std::filesystem::exists(defaultCSharpScriptFilepath) || std::filesystem::is_empty(scriptsDir.string()))
                    {
                        std::string csharpScriptTemplate = s_CSSharpScriptTemplate;
                        stringutils::ReplaceWith(csharpScriptTemplate, "{PROJECT_NAME}", SanitizeCSharpIdentifier(m_Info.name));
                        stringutils::ReplaceWith(csharpScriptTemplate, "{CLASS_NAME}", "Game");
                        std::ofstream out(defaultCSharpScriptFilepath, std::ios::out);
                        out << csharpScriptTemplate;
                        out.close();
                        std::string includepath = (m_Info.scriptsDirectory / "Game.cs").generic_string();
                        std::replace(includepath.begin(), includepath.end(), '/', '\\');
                        compileItems += "    <Compile Include=\"" + includepath + "\" />\n";
                    }
                }

                std::string csproj = s_CSProjTemplate;
                // Insert compile items into the first ItemGroup (the one without condition)
                size_t pos = csproj.find("  <ItemGroup>\n    <Compile Include=\"Scripts\\Game.cs\" />\n  </ItemGroup>");
                if (pos != std::string::npos)
                {
                    std::string newItemGroup = "  <ItemGroup>\n" + compileItems + "  </ItemGroup>";
                    csproj.replace(pos, std::string("  <ItemGroup>\n    <Compile Include=\"Scripts\\Game.cs\" />\n  </ItemGroup>").length(), newItemGroup);
                }

                // C# Project
                std::ofstream out(GetDirectory() / (m_Info.name + ".csproj"), std::ios::out);
                out << csproj;
                out.close();

                // Build props
                out = std::ofstream(GetDirectory() / "Directory.Build.props", std::ios::out);
                out << s_BuildProps;
                out.close();
            }

            // Create dummy c# script when there is no scripts (new project)
            std::filesystem::path defaultCSharpScriptFilepath = GetScriptsDirectory() / "Game.cs";
            if (!std::filesystem::exists(defaultCSharpScriptFilepath) || std::filesystem::is_empty(GetScriptsDirectory().string()))
            {
                LOG_WARN("[Project] Creating default C# script {}", defaultCSharpScriptFilepath.filename().generic_string());

                std::string csharpScriptTemplate = s_CSSharpScriptTemplate;
                stringutils::ReplaceWith(csharpScriptTemplate, "{PROJECT_NAME}", SanitizeCSharpIdentifier(m_Info.name));
                stringutils::ReplaceWith(csharpScriptTemplate, "{CLASS_NAME}", "Game");
                std::fstream outfile = std::fstream(defaultCSharpScriptFilepath, std::ios::out);
                outfile << csharpScriptTemplate;
                outfile.close();
            }
        }

        SyncLuaTooling();

        // Auto-heal missing or corrupted .csproj files (e.g., accidentally overwritten with JSON).
        const std::filesystem::path csprojPath = GetDirectory() / (m_Info.name + ".csproj");
        bool csprojValid = false;
        if (std::filesystem::exists(csprojPath))
        {
            std::ifstream in(csprojPath, std::ios::binary);
            if (in.is_open())
            {
                std::string head(256, '\0');
                in.read(head.data(), static_cast<std::streamsize>(head.size()));
                head.resize(static_cast<size_t>(in.gcount()));
                size_t idx = 0;
                // Skip optional UTF-8 BOM
                if (head.size() >= 3 &&
                    static_cast<unsigned char>(head[0]) == 0xEF &&
                    static_cast<unsigned char>(head[1]) == 0xBB &&
                    static_cast<unsigned char>(head[2]) == 0xBF)
                {
                    idx = 3;
                }
                while (idx < head.size() && std::isspace(static_cast<unsigned char>(head[idx])))
                {
                    ++idx;
                }
                csprojValid = (idx < head.size() && head[idx] == '<');
            }
        }
        if (!csprojValid)
        {
            LOG_WARN("[Project] '{}' is missing or corrupted; regenerating C# project file.", csprojPath.generic_string());
            RegenerateCSharpProject();
        }

        // Check core dependencies; C# solution compilation is dispatched asynchronously
        // on AssetWorker by ScriptEngine::EnsureAppAssembly so project open never freezes the UI.
        IsCoreDependenciesUpToDate();
    }
}
