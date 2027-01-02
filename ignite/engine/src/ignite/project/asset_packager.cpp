// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"
#include "asset_packager.hpp"

#include "project.hpp"
#include "ignite/asset/asset_manager.hpp"
#include "ignite/core/device/device_manager.hpp"
#include "ignite/core/logger.hpp"
#include "ignite/core/vfs/pack_file_system.hpp"
#include "ignite/graphics/ixtex_format.hpp"
#include "ignite/graphics/shader.hpp"

#include <zlib.h>

#include <algorithm>
#include <cctype>
#include <cstring>
#include <fstream>
#include <unordered_map>
#include <unordered_set>

namespace ignite
{
    namespace
    {
        std::string Lower(std::string s)
        {
            std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return s;
        }

        bool IsAlreadyCompressedExtension(const std::string &ext)
        {
            static const std::unordered_set<std::string> kExts = {
                ".png", ".jpg", ".jpeg", ".ogg", ".mp3", ".zip", ".bank", ".webp", ".mp4", ".ktx2", ".ixtex"
            };
            return kExts.contains(ext);
        }

        bool IsDevOnlyPackFile(const std::filesystem::path &path)
        {
            const std::string ext = Lower(path.extension().string());
            const std::string name = Lower(path.filename().string());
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
            for (const auto &part : path)
            {
                const std::string seg = Lower(part.string());
                if (seg == ".vscode" || seg == ".zed" || seg == ".ignite" || seg == ".cache" ||
                    seg == ".vs" || seg == ".git" || seg == "obj" || seg == "objs" || seg == "build")
                {
                    return true;
                }
            }
            return false;
        }

        bool ReadWholeFile(const std::filesystem::path &path, std::vector<uint8_t> &out)
        {
            std::ifstream f(path, std::ios::binary | std::ios::ate);
            if (!f.is_open())
                return false;
            const std::streamsize size = f.tellg();
            if (size < 0)
                return false;
            f.seekg(0, std::ios::beg);
            out.resize(static_cast<size_t>(size));
            if (size > 0)
                f.read(reinterpret_cast<char *>(out.data()), size);
            return f.good() || f.eof();
        }

        template <typename T>
        void Append(std::vector<uint8_t> &buf, const T &value)
        {
            const auto *p = reinterpret_cast<const uint8_t *>(&value);
            buf.insert(buf.end(), p, p + sizeof(T));
        }

        void CollectDirectory(const std::filesystem::path &srcDir,
            const std::string &virtualRoot,
            const std::filesystem::path &excludeFile,
            const std::function<bool(const std::filesystem::path &)> &filter,
            std::vector<AssetPackager::SourceFile> &out)
        {
            std::error_code ec;
            if (!std::filesystem::is_directory(srcDir, ec))
                return;

            const bool excludeExists = !excludeFile.empty() && std::filesystem::exists(excludeFile, ec);
            ec.clear();

            for (const auto &entry : std::filesystem::recursive_directory_iterator(srcDir, std::filesystem::directory_options::skip_permission_denied, ec))
            {
                if (ec)
                    break;

                std::error_code itemEc;
                if (!entry.is_regular_file(itemEc) || itemEc)
                    continue;
                if (excludeExists && std::filesystem::equivalent(entry.path(), excludeFile, itemEc) && !itemEc)
                    continue;
                if (filter && !filter(entry.path()))
                    continue;

                const std::filesystem::path rel = std::filesystem::relative(entry.path(), srcDir, itemEc);
                if (itemEc)
                    continue;

                AssetPackager::SourceFile f;
                f.virtualPath = vfs::NormalizePackPath(std::filesystem::path(virtualRoot) / rel);
                f.diskPath = entry.path();
                out.push_back(std::move(f));
            }
        }
    }

    AssetPackBuildResult AssetPackager::WritePack(const std::vector<SourceFile> &files, const AssetPackBuildConfig &config)
    {
        AssetPackBuildResult result;
        result.outputPackPath = config.outputPackPath;

        if (config.outputPackPath.empty())
        {
            result.errorMessage = "Pack output path must not be empty.";
            return result;
        }

        std::error_code ec;
        std::filesystem::create_directories(config.outputPackPath.parent_path(), ec);

        std::ofstream out(config.outputPackPath, std::ios::binary | std::ios::trunc);
        if (!out.is_open())
        {
            result.errorMessage = "Failed to open pack for writing: " + config.outputPackPath.string();
            return result;
        }

        vfs::PackHeader header{};
        std::memcpy(header.magic, vfs::kPackMagic, sizeof(header.magic));
        header.version = vfs::kPackVersion;
        out.write(reinterpret_cast<const char *>(&header), sizeof(header));
        uint64_t cursor = sizeof(header);

        std::vector<vfs::PackEntry> entries;
        entries.reserve(files.size());
        std::unordered_set<std::string> seen;

        const int level = std::clamp(config.compressionLevel, 1, 9);
        std::vector<uint8_t> raw, packed;
        for (const SourceFile &src : files)
        {
            if (src.virtualPath.empty() || !seen.insert(src.virtualPath).second)
                continue; // skip duplicates (first wins)

            raw.clear();
            if (!ReadWholeFile(src.diskPath, raw))
            {
                result.warnings.push_back("Could not read '" + src.diskPath.string() + "', skipped");
                continue;
            }

            const std::string srcExt = Lower(src.diskPath.extension().string());
            if (srcExt == ".ixtex")
            {
                std::string stripErr;
                if (!IxTexIO::StripEditorFooterInMemory(raw, &stripErr))
                {
                    result.warnings.push_back("Could not strip editor footer from '" + src.diskPath.string() + "': " + stripErr);
                }
            }

            vfs::PackEntry e;
            e.path = src.virtualPath;
            e.assetHandle = src.assetHandle;
            e.assetType = src.assetType;
            e.uncompressedSize = raw.size();
            e.crc32 = raw.empty() ? 0u : static_cast<uint32_t>(crc32(0L, raw.data(), static_cast<uInt>(raw.size())));

            const uint8_t *payload = raw.data();
            uint64_t payloadSize = raw.size();
            e.compression = vfs::PackCompression::None;

            const bool tryCompress = config.compress && raw.size() > 64 &&
                !IsAlreadyCompressedExtension(srcExt);
            if (tryCompress)
            {
                uLongf bound = compressBound(static_cast<uLong>(raw.size()));
                packed.resize(bound);
                if (compress2(packed.data(), &bound, raw.data(), static_cast<uLong>(raw.size()), level) == Z_OK && bound < raw.size())
                {
                    payload = packed.data();
                    payloadSize = bound;
                    e.compression = vfs::PackCompression::Zlib;
                }
            }

            e.compressedSize = payloadSize;
            e.dataOffset = cursor;
            if (payloadSize > 0)
                out.write(reinterpret_cast<const char *>(payload), static_cast<std::streamsize>(payloadSize));
            cursor += payloadSize;

            result.uncompressedBytes += e.uncompressedSize;
            entries.push_back(std::move(e));
        }

        // TOC
        std::vector<uint8_t> toc;
        for (const vfs::PackEntry &e : entries)
        {
            Append<uint16_t>(toc, static_cast<uint16_t>(e.path.size()));
            toc.insert(toc.end(), e.path.begin(), e.path.end());
            Append(toc, e.assetHandle);
            Append(toc, e.assetType);
            Append<uint8_t>(toc, static_cast<uint8_t>(e.compression));
            Append(toc, e.uncompressedSize);
            Append(toc, e.compressedSize);
            Append(toc, e.dataOffset);
            Append(toc, e.crc32);
        }
        out.write(reinterpret_cast<const char *>(toc.data()), static_cast<std::streamsize>(toc.size()));

        header.entryCount = entries.size();
        header.tocOffset = cursor;
        header.tocSize = toc.size();
        out.seekp(0, std::ios::beg);
        out.write(reinterpret_cast<const char *>(&header), sizeof(header));
        out.flush();
        if (!out.good())
        {
            result.errorMessage = "I/O error while writing pack.";
            return result;
        }
        out.close();

        result.entryCount = entries.size();
        result.packedBytes = cursor + toc.size();
        result.success = true;
        return result;
    }

    AssetPackBuildResult AssetPackager::BuildPack(Project *project, const AssetPackBuildConfig &config)
    {
        if (!project)
        {
            AssetPackBuildResult r;
            r.errorMessage = "No project provided to pack.";
            return r;
        }

        const ProjectInfo &info = project->GetInfo();
        const std::filesystem::path projectDir = project->GetDirectory();
        std::error_code ec;

        std::vector<SourceFile> files;

        // Registry lookup: normalized relative path -> (handle, type)
        std::unordered_map<std::string, std::pair<uint64_t, uint16_t>> registryLookup;
        if (auto *am = AssetManager::GetInstance())
        {
            for (const auto &[handle, meta] : am->GetAssetAssetRegistry())
            {
                if (meta.type == AssetType::Invalid)
                    continue;
                const std::string rel = vfs::NormalizePackPath(project->GetProjectRelativeFilepath(meta.filepath));
                registryLookup[rel] = { static_cast<uint64_t>(handle), static_cast<uint16_t>(meta.type) };
            }
        }

        // Project manifest / registry / settings
        auto addProjectFile = [&](const std::filesystem::path &abs)
        {
            if (!std::filesystem::is_regular_file(abs, ec))
                return;
            SourceFile f;
            f.virtualPath = vfs::NormalizePackPath(std::filesystem::relative(abs, projectDir, ec));
            f.diskPath = abs;
            files.push_back(std::move(f));
        };
        addProjectFile(project->GetFilepath());
        addProjectFile(projectDir / info.assetRegistryFilepath);
        addProjectFile(projectDir / "GameSettings.ign");

        // Project content (Assets/, Scripts/, Baked/)
        const auto devFilter = config.stripDevFiles
            ? std::function<bool(const std::filesystem::path &)>([](const std::filesystem::path &p) { return !IsDevOnlyPackFile(p); })
            : std::function<bool(const std::filesystem::path &)>{};

        const size_t assetsBegin = files.size();
        CollectDirectory(project->GetAssetDirectory(), info.assetDirectory.generic_string(), config.outputPackPath, devFilter, files);
        for (size_t i = assetsBegin; i < files.size(); ++i)
        {
            if (auto it = registryLookup.find(files[i].virtualPath); it != registryLookup.end())
            {
                files[i].assetHandle = it->second.first;
                files[i].assetType = it->second.second;
            }
        }
        if (config.includeScripts)
            CollectDirectory(project->GetScriptsDirectory(), info.scriptsDirectory.generic_string(), config.outputPackPath, devFilter, files);
        if (config.includeBaked)
            CollectDirectory(projectDir / "Baked", "Baked", config.outputPackPath, devFilter, files);

        // Optional extra directories (e.g. staged .NET BCL + MochiSharp.Managed + Ignite.ScriptEngine under "Bin")
        for (const auto &[virtualRoot, diskPath] : config.extraDirectories)
        {
            CollectDirectory(diskPath, virtualRoot, config.outputPackPath,
                [](const std::filesystem::path &p)
                {
                    const std::string ext = Lower(p.extension().string());
                    return ext != ".pdb" && ext != ".xml";
                },
                files);
        }

        if (config.includeScriptBinaries && std::filesystem::is_directory(project->GetScriptBinDirectory(), ec))
        {
            CollectDirectory(project->GetScriptBinDirectory(), "Bin", config.outputPackPath,
                [](const std::filesystem::path &p)
                {
                    const std::string ext = Lower(p.extension().string());
                    return ext != ".pdb" && ext != ".xml";
                },
                files);
        }

        AssetPackBuildResult shaderReport;

        // Engine resources (+ pre-compiled SPIR-V from resources/shaders/bin)
        if (config.includeEngineResources && !config.engineResourcesDir.empty())
        {
#ifndef IGN_PLATFORM_ANDROID
            // Auto-precompile any missing .spirv shaders on the host before collecting files
            const std::filesystem::path shaderDir = config.engineResourcesDir / "shaders";
            if (std::filesystem::is_directory(shaderDir, ec) && DeviceManager::GetInstance())
            {
                const std::filesystem::path binDir = shaderDir / "bin";
                std::filesystem::create_directories(binDir, ec);

                for (const auto &entry : std::filesystem::directory_iterator(shaderDir, ec))
                {
                    if (ec)
                        break;

                    std::error_code itemEc;
                    if (!entry.is_regular_file(itemEc) || itemEc)
                        continue;
                    const std::string fname = Lower(entry.path().filename().string());
                    if (!fname.ends_with(".hlsl"))
                        continue;
                    if (std::filesystem::file_size(entry.path(), itemEc) == 0 || itemEc)
                        continue; // skip empty placeholder shader files (e.g. ssao.vertex.hlsl)

                    const std::filesystem::path spv = binDir / entry.path().filename().replace_extension(".spirv");
                    if (std::filesystem::is_regular_file(spv, itemEc) && !itemEc)
                        continue;

                    UMBRA_ShaderType stage = UMBRA_SHADER_TYPE_VERTEX;
                    bool knownStage = false;
                    if (fname.ends_with(".vertex.hlsl"))        { stage = UMBRA_SHADER_TYPE_VERTEX; knownStage = true; }
                    else if (fname.ends_with(".pixel.hlsl"))    { stage = UMBRA_SHADER_TYPE_PIXEL; knownStage = true; }
                    else if (fname.ends_with(".compute.hlsl"))  { stage = UMBRA_SHADER_TYPE_COMPUTE; knownStage = true; }
                    else if (fname.ends_with(".geometry.hlsl")) { stage = UMBRA_SHADER_TYPE_GEOMETRY; knownStage = true; }

                    if (knownStage)
                    {
                        const std::vector<uint8_t> bytecode = Shader::CompileOrGetShader(entry.path(), stage, false, "main");
                        if (!bytecode.empty() && !std::filesystem::is_regular_file(spv, itemEc))
                        {
                            std::ofstream spvOut(spv, std::ios::binary | std::ios::trunc);
                            if (spvOut.is_open())
                                spvOut.write(reinterpret_cast<const char *>(bytecode.data()), static_cast<std::streamsize>(bytecode.size()));
                        }
                    }

                    if (!std::filesystem::is_regular_file(spv, itemEc))
                        shaderReport.warnings.push_back("Shader '" + entry.path().filename().string() + "' could not be pre-compiled to .spirv");
                }
            }
#endif

            const bool includeSources = config.includeShaderSources;
            CollectDirectory(config.engineResourcesDir, "resources", config.outputPackPath,
                [&](const std::filesystem::path &p)
                {
                    const std::string ext = Lower(p.extension().string());
                    const std::string name = Lower(p.filename().string());
                    if (name == "imgui.ini" || ext == ".pdb")
                        return false;
                    if (!includeSources && (ext == ".hlsl" || ext == ".hlsli"))
                        return false;
                    if (ext == ".dxil")
                        return false; // Vulkan/Android only needs SPIR-V
                    return true;
                },
                files);
        }

        AssetPackBuildResult result = WritePack(files, config);
        result.warnings.insert(result.warnings.end(), shaderReport.warnings.begin(), shaderReport.warnings.end());
        if (result.success)
        {
            LOG_INFO("[AssetPackager] Wrote '{}' ({} entries, {:.2f} MB -> {:.2f} MB)",
                config.outputPackPath.string(), result.entryCount,
                static_cast<double>(result.uncompressedBytes) / (1024.0 * 1024.0),
                static_cast<double>(result.packedBytes) / (1024.0 * 1024.0));
        }
        for (const auto &w : result.warnings)
            LOG_WARN("[AssetPackager] {}", w);
        return result;
    }
}
