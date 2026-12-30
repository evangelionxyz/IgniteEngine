// Copyright (c) 2026 Evangelion Manuhutu

#include "pch.hpp"

#include <ignite/entry_point.hpp>
#include <ignite/asset/asset_manager.hpp>
#include <ignite/core/application.hpp>
#include <ignite/project/asset_cooker.hpp>
#include <ignite/project/game_packager.hpp>
#include <ignite/project/project.hpp>
#include "runtime_layer.hpp"

#include <filesystem>
#include <string>
#include <string_view>

class RuntimeApp final : public ignite::Application
{
public:
    explicit RuntimeApp(const ignite::ApplicationCreateInfo &createInfo)
        : Application(createInfo)
    {
        PushLayer(new ignite::RuntimeLayer("Ignite Runtime Layer", createInfo.cmdLineArgs));
    }
};

namespace ignite
{
    namespace
    {
        int RunHeadlessCli(const ApplicationCommandLineArgs &args, bool isCook, bool isPackage)
        {
            std::filesystem::path projectPath;
            std::filesystem::path outDir;
            bool packAssets = true;
            bool reachableOnly = false;
            bool strict = false;
            bool includeServer = false;
            bool includePdbs = false;
            bool buildScripts = true;
            ProjectConfiguration cfgOverride = ProjectConfiguration::Release;
            bool hasCfgOverride = false;

            for (int i = 1; i < args.count; ++i)
            {
                const std::string_view arg(args[i]);
                if ((arg == "--cook" || arg == "--package") && i + 1 < args.count)
                {
                    projectPath = args[++i];
                }
                else if (arg == "--out" && i + 1 < args.count)
                {
                    outDir = args[++i];
                }
                else if (arg.starts_with("--out="))
                {
                    outDir = std::string(arg.substr(6));
                }
                else if (arg == "--no-pack")
                {
                    packAssets = false;
                }
                else if (arg == "--reachable-only")
                {
                    reachableOnly = true;
                }
                else if (arg == "--strict")
                {
                    strict = true;
                }
                else if (arg == "--server")
                {
                    includeServer = true;
                }
                else if (arg == "--pdb")
                {
                    includePdbs = true;
                }
                else if (arg == "--no-script-build")
                {
                    buildScripts = false;
                }
                else if (arg == "--config" && i + 1 < args.count)
                {
                    const std::string_view cfg(args[++i]);
                    if (cfg == "Debug") { cfgOverride = ProjectConfiguration::Debug; hasCfgOverride = true; }
                    else if (cfg == "Release") { cfgOverride = ProjectConfiguration::Release; hasCfgOverride = true; }
                    else if (cfg == "Shipping") { cfgOverride = ProjectConfiguration::Shipping; hasCfgOverride = true; }
                }
            }

            if (projectPath.empty())
            {
                LOG_ERROR("[CLI] Missing .ixproj path for {}", isCook ? "--cook" : "--package");
                return 1;
            }
            if (outDir.empty())
            {
                LOG_ERROR("[CLI] Missing --out <dir> for {}", isCook ? "--cook" : "--package");
                return 1;
            }

            Scope<AssetManager> am = CreateScope<AssetManager>();
            am->Init();

            int exitCode = 0;
            Ref<Project> project = Project::Deserialize(projectPath, ProjectOpenMode::Runtime);
            if (!project)
            {
                LOG_ERROR("[CLI] Failed to load project '{}'", projectPath.string());
                exitCode = 1;
            }
            else
            {
                if (hasCfgOverride)
                    project->GetInfo().configuration = cfgOverride;
                Project::SetActive(project);

                std::error_code ec;
                std::filesystem::path resourcesSrc = vfs::GetExecutableDirectory() / "resources";
                if (!std::filesystem::is_directory(resourcesSrc, ec))
                    resourcesSrc.clear();

                if (isCook)
                {
                    AssetCookConfig cookCfg;
                    cookCfg.outputDirectory = outDir;
                    cookCfg.engineResourcesDir = resourcesSrc;
                    cookCfg.includeEngineResources = !resourcesSrc.empty();
                    cookCfg.packToIgnpak = packAssets;
                    cookCfg.includeOnlyReachableAssets = reachableOnly;
                    cookCfg.stripDevFiles = true;
                    cookCfg.validateReferences = true;

                    const AssetCookReport report = AssetCooker::CookProject(project.get(), cookCfg);
                    for (const std::string &w : report.warnings)
                        LOG_WARN("[CLI/Cook] {}", w);
                    for (const std::string &b : report.brokenReferences)
                        LOG_WARN("[CLI/Cook] Broken ref: {}", b);

                    if (!report.success)
                    {
                        LOG_ERROR("[CLI/Cook] Failed: {}", report.errorMessage);
                        exitCode = 1;
                    }
                    else if (strict && !report.brokenReferences.empty())
                    {
                        LOG_ERROR("[CLI/Cook] Strict mode failed with {} broken reference(s).", report.brokenReferences.size());
                        exitCode = 1;
                    }
                }
                else if (isPackage)
                {
                    PackageBuildConfig pkgCfg;
                    pkgCfg.targetPlatform = PackageTargetPlatform::Windows;
                    pkgCfg.outputDirectory = outDir;
                    pkgCfg.runtimeBinaryDirectory = vfs::GetExecutableDirectory();
                    pkgCfg.packAssets = packAssets;
                    pkgCfg.includeDedicatedServer = includeServer;
                    pkgCfg.includePdbs = includePdbs;
                    pkgCfg.buildScriptAssembly = buildScripts;
                    pkgCfg.autoBuildMissingRuntime = false;

                    const PackageBuildResult pkgRes = GamePackager::PackageProject(project.get(), pkgCfg);
                    if (!pkgRes.success)
                    {
                        LOG_ERROR("[CLI/Package] Failed: {}", pkgRes.errorMessage);
                        exitCode = 1;
                    }
                }

                Project::CloseActive();
                project.reset();
            }

            am->Shutdown();
            am.reset();
            return exitCode;
        }
    }

    Application *CreateApplication(const ApplicationCommandLineArgs args)
    {
        bool isCook = false;
        bool isPackage = false;
        for (int i = 1; i < args.count; ++i)
        {
            const std::string_view arg(args[i]);
            if (arg == "--cook") isCook = true;
            else if (arg == "--package") isPackage = true;
        }
        if (isCook || isPackage)
        {
            Application::SetHeadlessCliExitCode(RunHeadlessCli(args, isCook, isPackage));
            return nullptr;
        }

        ApplicationCreateInfo createInfo {};

        // Engine Versioning
        createInfo.version = version::MakeVersion(0, 1, 0);

        createInfo.cmdLineArgs = args;
        createInfo.name = "Ignite Runtime";
        createInfo.width = 1640;
        createInfo.height = 940;
#ifdef _DEBUG
        createInfo.useGui = true;
#else
        // Release standalone disables ImGui overlay overhead by default unless explicitly requested.
        createInfo.useGui = false;
#endif
        createInfo.maximized = true;

        for (int i = 1; i < args.count; i++)
        {
            const std::string_view arg(args[i]);
            if (arg == "--nogui" || arg == "--headless")
            {
                createInfo.useGui = false;
                createInfo.offscreen = true;
            }
            else if (arg == "--dev-overlay" || arg == "--show-overlay")
            {
                createInfo.useGui = true;
            }
            else if (arg == "--offscreen")
            {
                createInfo.offscreen = true;
            }
            else if (arg == "--windowed")
            {
                createInfo.maximized = false;
            }
        }

        // vulkan by default
        createInfo.graphicsApi = nri::GraphicsAPI::VK;
        return new RuntimeApp(createInfo);
    }
}
