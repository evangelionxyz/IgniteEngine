// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"
#include "asset_cooker.hpp"

#include "asset_packager.hpp"
#include "project.hpp"
#include "ignite/asset/asset_manager.hpp"
#include "ignite/core/logger.hpp"
#include "ignite/core/vfs/pack_file_system.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <fstream>
#include <queue>
#include <unordered_map>
#include <unordered_set>

namespace ignite
{
    namespace
    {
        std::string ToLowerStr(std::string s)
        {
            std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return s;
        }

        bool IsJsonAssetExtension(const std::string &extLower)
        {
            static const std::unordered_set<std::string> kExts = {
                ".ixscene", ".ixworld", ".ixprefab", ".ixmat", ".ixanim",
                ".ixvfx", ".ixsurface", ".ixmixer", ".ixso", ".ixcontroller",
                ".ixblend", ".ixinput", ".ixctx", ".ixbt"
            };
            return kExts.contains(extLower);
        }

        bool KeyLooksLikeHandle(const std::string &keyLower)
        {
            return keyLower.find("handle") != std::string::npos ||
                   keyLower == "subscene" ||
                   keyLower == "scene" ||
                   keyLower == "asset";
        }

        void CollectHandlesFromJson(
            const nlohmann::json &node,
            const std::string &parentKeyLower,
            std::unordered_set<uint64_t> &outHandles)
        {
            if (node.is_object())
            {
                for (const auto &[key, value] : node.items())
                {
                    const std::string keyLower = ToLowerStr(key);
                    if (value.is_number_unsigned() || value.is_number_integer())
                    {
                        if (KeyLooksLikeHandle(keyLower))
                        {
                            const int64_t signedVal = value.is_number_unsigned() ? 1 : value.get<int64_t>();
                            if (signedVal > 0)
                            {
                                const uint64_t h = value.is_number_unsigned()
                                    ? value.get<uint64_t>()
                                    : static_cast<uint64_t>(signedVal);
                                if (h != 0)
                                    outHandles.insert(h);
                            }
                        }
                    }
                    else if (value.is_array() || value.is_object())
                    {
                        CollectHandlesFromJson(value, keyLower, outHandles);
                    }
                }
            }
            else if (node.is_array())
            {
                const bool parentIsHandleList = KeyLooksLikeHandle(parentKeyLower) ||
                                                parentKeyLower == "subscenes" ||
                                                parentKeyLower == "materials" ||
                                                parentKeyLower == "textures";
                for (const auto &elem : node)
                {
                    if ((elem.is_number_unsigned() || elem.is_number_integer()) && parentIsHandleList)
                    {
                        const int64_t signedVal = elem.is_number_unsigned() ? 1 : elem.get<int64_t>();
                        if (signedVal > 0)
                        {
                            const uint64_t h = elem.is_number_unsigned()
                                ? elem.get<uint64_t>()
                                : static_cast<uint64_t>(signedVal);
                            if (h != 0)
                                outHandles.insert(h);
                        }
                    }
                    else if (elem.is_object() || elem.is_array())
                    {
                        CollectHandlesFromJson(elem, parentKeyLower, outHandles);
                    }
                }
            }
        }

        bool IsKnownHandleCandidate(uint64_t val)
        {
            // Ignite AssetHandles are 64-bit random UUIDs (never tiny small enum ints like 1..1000).
            return val >= 100000ull;
        }
    }

    bool AssetCooker::IsDevOnlyPath(const std::filesystem::path &relativePath)
    {
        const std::string ext = ToLowerStr(relativePath.extension().string());
        const std::string name = ToLowerStr(relativePath.filename().string());

        if (ext == ".meta" || ext == ".csproj" || ext == ".slnx" || ext == ".pdb" ||
            ext == ".xml" || ext == ".idb" || ext == ".lib" || ext == ".exp" ||
            ext == ".tmp" || ext == ".bak")
        {
            return true;
        }
        if (name == ".luarc.json" || name == "directory.build.props" || name == "imgui.ini" ||
            name == "xmlgoogletestresults.xml")
        {
            return true;
        }

        for (const auto &part : relativePath)
        {
            const std::string seg = ToLowerStr(part.string());
            if (seg == ".vscode" || seg == ".zed" || seg == ".ignite" || seg == ".cache" ||
                seg == ".vs" || seg == ".git" || seg == "obj" || seg == "objs" || seg == "build")
            {
                return true;
            }
        }
        return false;
    }

    AssetCookReport AssetCooker::AnalyzeDependencies(
        Project *project,
        const std::vector<AssetHandle> &extraSeeds)
    {
        AssetCookReport report;
        if (!project)
        {
            report.errorMessage = "No project provided for dependency analysis.";
            return report;
        }

        AssetManager *am = AssetManager::GetInstance();
        if (!am)
        {
            report.errorMessage = "AssetManager instance is not initialized.";
            return report;
        }

        const AssetRegistry &registry = am->GetAssetAssetRegistry();
        report.totalRegistryAssets = registry.size();

        std::unordered_set<uint64_t> visited;
        std::unordered_set<uint64_t> missingSet;
        std::queue<uint64_t> queue;

        auto enqueueSeed = [&](AssetHandle h, const char *label)
        {
            const uint64_t raw = static_cast<uint64_t>(h);
            if (raw == 0)
                return;
            if (!registry.contains(h))
            {
                if (missingSet.insert(raw).second)
                {
                    report.missingHandles.push_back(raw);
                    report.brokenReferences.push_back(std::string(label) + " references missing handle " + std::to_string(raw));
                }
                return;
            }
            if (visited.insert(raw).second)
                queue.push(raw);
        };

        const ProjectInfo &info = project->GetInfo();
        enqueueSeed(info.defaultSceneHandle, "Project.DefaultSceneHandle");
        enqueueSeed(info.defaultWorldHandle, "Project.DefaultWorldHandle");
        for (const AssetHandle h : extraSeeds)
        {
            enqueueSeed(h, "ExtraSeed");
        }

        std::error_code ec;
        while (!queue.empty())
        {
            const uint64_t currentRaw = queue.front();
            queue.pop();
            const AssetHandle currentHandle(currentRaw);

            auto regIt = registry.find(currentHandle);
            if (regIt == registry.end())
                continue;

            const AssetMetaData &meta = regIt->second;
            const std::filesystem::path absPath = project->GetProjectFilepath(meta.filepath);
            if (meta.filepath.empty() || !std::filesystem::exists(absPath, ec) || ec)
            {
                if (missingSet.insert(currentRaw).second)
                {
                    report.missingHandles.push_back(currentRaw);
                    report.brokenReferences.push_back(
                        "Asset handle " + std::to_string(currentRaw) + " points to missing file '" + meta.filepath.generic_string() + "'");
                }
                continue;
            }

            const std::string extLower = ToLowerStr(absPath.extension().string());
            if (!IsJsonAssetExtension(extLower))
                continue;

            std::ifstream in(absPath);
            if (!in.is_open())
                continue;

            nlohmann::json parsed;
            try
            {
                parsed = nlohmann::json::parse(in);
            }
            catch (const std::exception &e)
            {
                report.warnings.push_back("Failed to parse JSON asset '" + meta.filepath.generic_string() + "': " + e.what());
                continue;
            }

            std::unordered_set<uint64_t> refs;
            CollectHandlesFromJson(parsed, "", refs);
            for (const uint64_t refRaw : refs)
            {
                if (!IsKnownHandleCandidate(refRaw))
                    continue;
                const AssetHandle refHandle(refRaw);
                auto refIt = registry.find(refHandle);
                if (refIt == registry.end())
                {
                    if (missingSet.insert(refRaw).second)
                    {
                        report.missingHandles.push_back(refRaw);
                        report.brokenReferences.push_back(
                            meta.filepath.generic_string() + " references unknown handle " + std::to_string(refRaw));
                    }
                    continue;
                }
                if (visited.insert(refRaw).second)
                    queue.push(refRaw);
            }
        }

        report.reachableAssetCount = visited.size();
        report.success = true;
        return report;
    }

    AssetCookReport AssetCooker::CookProject(
        Project *project,
        const AssetCookConfig &config)
    {
        AssetCookReport report;
        if (!project)
        {
            report.errorMessage = "No project provided to cook.";
            return report;
        }

        if (config.outputDirectory.empty())
        {
            report.errorMessage = "Cook output directory must not be empty.";
            return report;
        }

        std::error_code ec;
        std::filesystem::create_directories(config.outputDirectory, ec);
        if (ec)
        {
            report.errorMessage = "Failed to create cook output directory: " + ec.message();
            return report;
        }

        if (config.validateReferences || config.includeOnlyReachableAssets)
        {
            report = AnalyzeDependencies(project, config.extraSeedScenes);
            if (!report.success)
                return report;
        }

        const ProjectInfo &info = project->GetInfo();
        const std::filesystem::path projectDir = project->GetDirectory();

        std::unordered_map<std::string, std::pair<uint64_t, uint16_t>> registryLookup;
        std::unordered_set<uint64_t> reachableHandles;
        if (config.includeOnlyReachableAssets && AssetManager::GetInstance())
        {
            AssetCookReport depCheck = AnalyzeDependencies(project, config.extraSeedScenes);
            (void)depCheck;
        }

        if (AssetManager *am = AssetManager::GetInstance())
        {
            const AssetRegistry &reg = am->GetAssetAssetRegistry();
            report.totalRegistryAssets = reg.size();
            for (const auto &[handle, meta] : reg)
            {
                if (meta.type == AssetType::Invalid)
                    continue;
                const std::string rel = vfs::NormalizePackPath(project->GetProjectRelativeFilepath(meta.filepath));
                registryLookup[rel] = { static_cast<uint64_t>(handle), static_cast<uint16_t>(meta.type) };
            }

            if (config.includeOnlyReachableAssets)
            {
                // Re-run BFS to populate reachable set.
                std::queue<uint64_t> q;
                auto push = [&](AssetHandle h)
                {
                    if (h != AssetHandle(0) && reg.contains(h) && reachableHandles.insert(static_cast<uint64_t>(h)).second)
                        q.push(static_cast<uint64_t>(h));
                };
                push(info.defaultSceneHandle);
                push(info.defaultWorldHandle);
                for (const AssetHandle h : config.extraSeedScenes)
                    push(h);

                while (!q.empty())
                {
                    const uint64_t cur = q.front();
                    q.pop();
                    auto it = reg.find(AssetHandle(cur));
                    if (it == reg.end()) continue;
                    const std::filesystem::path abs = project->GetProjectFilepath(it->second.filepath);
                    if (!std::filesystem::exists(abs, ec) || !IsJsonAssetExtension(ToLowerStr(abs.extension().string())))
                        continue;
                    std::ifstream in(abs);
                    if (!in.is_open()) continue;
                    try
                    {
                        const nlohmann::json j = nlohmann::json::parse(in);
                        std::unordered_set<uint64_t> refs;
                        CollectHandlesFromJson(j, "", refs);
                        for (uint64_t r : refs)
                        {
                            if (IsKnownHandleCandidate(r))
                                push(AssetHandle(r));
                        }
                    }
                    catch (...) {}
                }
            }
        }

        std::vector<AssetPackager::SourceFile> files;
        auto addProjectFile = [&](const std::filesystem::path &absPath)
        {
            if (!std::filesystem::is_regular_file(absPath, ec) || ec)
                return;
            const std::filesystem::path rel = std::filesystem::relative(absPath, projectDir, ec);
            if (ec)
                return;
            if (config.stripDevFiles && IsDevOnlyPath(rel))
            {
                ++report.strippedDevFileCount;
                return;
            }
            AssetPackager::SourceFile f;
            f.virtualPath = vfs::NormalizePackPath(rel);
            f.diskPath = absPath;
            if (auto it = registryLookup.find(f.virtualPath); it != registryLookup.end())
            {
                f.assetHandle = it->second.first;
                f.assetType = it->second.second;
            }
            files.push_back(std::move(f));
        };

        auto collectDir = [&](const std::filesystem::path &srcDir, bool filterByReachable)
        {
            if (!std::filesystem::is_directory(srcDir, ec) || ec)
                return;
            for (const auto &entry : std::filesystem::recursive_directory_iterator(
                     srcDir, std::filesystem::directory_options::skip_permission_denied, ec))
            {
                if (ec)
                    break;
                std::error_code itemEc;
                if (!entry.is_regular_file(itemEc) || itemEc)
                    continue;
                const std::filesystem::path rel = std::filesystem::relative(entry.path(), projectDir, itemEc);
                if (itemEc)
                    continue;
                if (config.stripDevFiles && IsDevOnlyPath(rel))
                {
                    ++report.strippedDevFileCount;
                    continue;
                }
                const std::string vpath = vfs::NormalizePackPath(rel);
                if (filterByReachable && config.includeOnlyReachableAssets)
                {
                    auto it = registryLookup.find(vpath);
                    if (it != registryLookup.end() && !reachableHandles.contains(it->second.first))
                        continue;
                }
                AssetPackager::SourceFile f;
                f.virtualPath = vpath;
                f.diskPath = entry.path();
                if (auto it = registryLookup.find(vpath); it != registryLookup.end())
                {
                    f.assetHandle = it->second.first;
                    f.assetType = it->second.second;
                }
                files.push_back(std::move(f));
            }
        };

        addProjectFile(project->GetFilepath());
        addProjectFile(projectDir / info.assetRegistryFilepath);
        addProjectFile(projectDir / "GameSettings.ign");

        collectDir(project->GetAssetDirectory(), true);
        if (config.includeScripts)
            collectDir(project->GetScriptsDirectory(), false);
        if (config.includeBaked)
            collectDir(projectDir / "Baked", false);

        if (config.includeEngineResources && !config.engineResourcesDir.empty() && std::filesystem::is_directory(config.engineResourcesDir, ec))
        {
            for (const auto &entry : std::filesystem::recursive_directory_iterator(
                     config.engineResourcesDir, std::filesystem::directory_options::skip_permission_denied, ec))
            {
                if (ec)
                    break;
                std::error_code itemEc;
                if (!entry.is_regular_file(itemEc) || itemEc)
                    continue;
                const std::filesystem::path rel = std::filesystem::relative(entry.path(), config.engineResourcesDir, itemEc);
                if (itemEc)
                    continue;
                const std::string ext = ToLowerStr(entry.path().extension().string());
                if (config.stripDevFiles && IsDevOnlyPath(rel))
                {
                    ++report.strippedDevFileCount;
                    continue;
                }
                if (!config.includeShaderSources && (ext == ".hlsl" || ext == ".hlsli"))
                    continue;
                if (ext == ".dxil")
                    continue;

                AssetPackager::SourceFile f;
                f.virtualPath = vfs::NormalizePackPath(std::filesystem::path("resources") / rel);
                f.diskPath = entry.path();
                files.push_back(std::move(f));
            }
        }

        report.cookedFileCount = files.size();

        if (config.packToIgnpak)
        {
            AssetPackBuildConfig packCfg;
            packCfg.outputPackPath = config.outputDirectory / "game.ignpak";
            packCfg.compress = config.compressPack;
            packCfg.stripDevFiles = config.stripDevFiles;
            packCfg.includeEngineResources = false; // already collected above

            AssetPackBuildResult packRes = AssetPackager::WritePack(files, packCfg);
            if (!packRes.success)
            {
                report.success = false;
                report.errorMessage = packRes.errorMessage;
                return report;
            }
            report.outputPackPath = packRes.outputPackPath;
            report.warnings.insert(report.warnings.end(), packRes.warnings.begin(), packRes.warnings.end());
        }
        else
        {
            for (const auto &src : files)
            {
                const std::filesystem::path dst = config.outputDirectory / std::filesystem::path(src.virtualPath);
                std::filesystem::create_directories(dst.parent_path(), ec);
                std::filesystem::copy_file(src.diskPath, dst, std::filesystem::copy_options::overwrite_existing, ec);
                if (ec)
                {
                    report.warnings.push_back("Failed to copy '" + src.diskPath.string() + "': " + ec.message());
                    ec.clear();
                }
            }
        }

        report.success = true;
        LOG_INFO("[AssetCooker] Cooked {} files (stripped {} dev files, {} broken refs) -> '{}'",
            report.cookedFileCount,
            report.strippedDevFileCount,
            report.brokenReferences.size(),
            config.packToIgnpak ? report.outputPackPath.string() : config.outputDirectory.string());
        return report;
    }
}
