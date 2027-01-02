// Copyright (c) 2026 Evangelion Manuhutu

#include "test_paths.hpp"
#include <gtest/gtest.h>

#include "ignite/core/agent_controller.hpp"
#include "ignite/core/vfs/vfs.hpp"
#include "ignite/core/vfs/pack_file_system.hpp"
#include "ignite/project/asset_packager.hpp"
#include "ignite/project/game_packager.hpp"
#include "ignite/project/project.hpp"
#include "ignite/scene/scene.hpp"
#include "ignite/scene/entity.hpp"
#include "ignite/scene/component.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <thread>

using namespace ignite;

TEST(AgentAndPackager, AgentCommandsBuildSimulateRaycastAndSerializeScene)
{
    const std::filesystem::path tempDir = std::filesystem::temp_directory_path() / "IgniteAgentFeatureTest";
    std::error_code ec;
    std::filesystem::remove_all(tempDir, ec);
    std::filesystem::create_directories(tempDir / "Assets" / "Scenes", ec);

    ProjectInfo info;
    info.name = "AgentTestGame";
    info.rootDirectory = tempDir;
    info.filepath = tempDir / "AgentTestGame.ixproj";
    Ref<Project> project = Project::Create(info);

    Ref<Scene> scene = CreateRef<Scene>(project.get());
    project->SetActiveScene(scene);

    AgentExecutionContext ctx;
    ctx.scene = scene.get();
    ctx.project = project.get();
    ctx.onSceneReplaced = [&](const Ref<Scene> &s)
    {
        scene = s;
        ctx.scene = scene.get();
        project->SetActiveScene(s);
    };

    // 1. Ping status
    {
        const auto res = AgentController::ExecuteCommand({ { "command", "ping" } }, ctx);
        ASSERT_TRUE(res.value("ok", false));
        EXPECT_TRUE(res["data"].value("has_scene", false));
        EXPECT_EQ(res["data"].value("project_name", ""), "AgentTestGame");
    }

    // 2. Create floor plane with static physics collider + hero cube
    {
        const auto floorRes = AgentController::ExecuteCommand({
            { "command", "create_entity" },
            { "name", "GroundPlane" },
            { "primitive", "Plane" },
            { "position", { 0.0f, 0.0f, 0.0f } },
            { "scale", { 2.0f, 1.0f, 2.0f } }
        }, ctx);
        ASSERT_TRUE(floorRes.value("ok", false)) << floorRes.dump();

        ASSERT_TRUE(AgentController::ExecuteCommand({
            { "command", "add_component" },
            { "entity", "GroundPlane" },
            { "type", "Rigidbody" },
            { "properties", { { "body_type", "static" } } }
        }, ctx).value("ok", false));

        ASSERT_TRUE(AgentController::ExecuteCommand({
            { "command", "add_component" },
            { "entity", "GroundPlane" },
            { "type", "BoxCollider" },
            { "properties", { { "size", { 20.0f, 0.5f, 20.0f } }, { "center", { 0.0f, -0.25f, 0.0f } } } }
        }, ctx).value("ok", false));

        const auto cubeRes = AgentController::ExecuteCommand({
            { "command", "create_entity" },
            { "name", "PlayerCube" },
            { "primitive", "Cube" },
            { "position", { 0.0f, 3.0f, 0.0f } }
        }, ctx);
        ASSERT_TRUE(cubeRes.value("ok", false));

        ASSERT_TRUE(AgentController::ExecuteCommand({
            { "command", "add_component" },
            { "entity", "PlayerCube" },
            { "type", "PointLight" },
            { "properties", { { "color", { 1.0f, 0.7f, 0.3f } }, { "intensity", 4.0f }, { "radius", 12.0f } } }
        }, ctx).value("ok", false));

        ASSERT_TRUE(AgentController::ExecuteCommand({
            { "command", "add_component" },
            { "entity", "PlayerCube" },
            { "type", "Camera" },
            { "properties", { { "primary", true }, { "fov", 65.0f } } }
        }, ctx).value("ok", false));
    }

    // 3. Duplicate, rename, destroy entity check
    {
        const auto dup = AgentController::ExecuteCommand({
            { "command", "duplicate_entity" },
            { "entity", "PlayerCube" }
        }, ctx);
        ASSERT_TRUE(dup.value("ok", false));
        const uint64_t dupId = dup["data"].value("id", uint64_t{ 0 });
        ASSERT_NE(dupId, 0ULL);

        ASSERT_TRUE(AgentController::ExecuteCommand({
            { "command", "rename_entity" },
            { "entity", dupId },
            { "new_name", "TempClone" }
        }, ctx).value("ok", false));

        ASSERT_TRUE(AgentController::ExecuteCommand({
            { "command", "destroy_entity" },
            { "entity", "TempClone" }
        }, ctx).value("ok", false));
    }

    // 4. Start simulation via AgentController, step frames, test raycast + run_lua
    scene->OnStart(ESceneState::Simulate);
    {
        const auto stepRes = AgentController::ExecuteCommand({
            { "command", "step_frames" },
            { "frames", 5 },
            { "dt", 1.0f / 60.0f }
        }, ctx);
        EXPECT_TRUE(stepRes.value("ok", false));

        const auto rayRes = AgentController::ExecuteCommand({
            { "command", "physics_raycast" },
            { "origin", { 0.0f, 5.0f, 0.0f } },
            { "direction", { 0.0f, -1.0f, 0.0f } },
            { "max_distance", 50.0f }
        }, ctx);
        ASSERT_TRUE(rayRes.value("ok", false));
        EXPECT_TRUE(rayRes["data"].value("hit", false)) << rayRes.dump();
        EXPECT_EQ(rayRes["data"].value("entity_name", ""), "GroundPlane");

        const auto luaRes = AgentController::ExecuteCommand({
            { "command", "run_lua" },
            { "code", "local c = Ignite.FindEntityByName('PlayerCube'); return c and c:get_component('Transform').position.y or -1" }
        }, ctx);
        ASSERT_TRUE(luaRes.value("ok", false)) << luaRes.dump();
        EXPECT_NEAR(std::stof(luaRes["data"].value("result", "0")), 3.0f, 0.01f);
    }
    scene->OnStop();

    // 5. Save and reload scene roundtrip
    const std::filesystem::path sceneFile = tempDir / "Assets" / "Scenes" / "Arena.ixscene";
    {
        const auto saveRes = AgentController::ExecuteCommand({
            { "command", "save_scene" },
            { "path", sceneFile.string() }
        }, ctx);
        ASSERT_TRUE(saveRes.value("ok", false));
        EXPECT_TRUE(std::filesystem::exists(sceneFile));

        const auto loadRes = AgentController::ExecuteCommand({
            { "command", "load_scene" },
            { "path", sceneFile.string() }
        }, ctx);
        ASSERT_TRUE(loadRes.value("ok", false));
        auto findByName = [&](std::string_view n) -> Entity
        {
            auto view = scene->registry->view<IDComponent>();
            for (entt::entity e : view)
            {
                if (view.get<IDComponent>(e).name == n)
                    return Entity{ e, scene.get() };
            }
            return {};
        };
        EXPECT_TRUE(static_cast<bool>(findByName("GroundPlane")));
        EXPECT_TRUE(static_cast<bool>(findByName("PlayerCube")));
    }

    std::filesystem::remove_all(tempDir, ec);
}

TEST(AgentAndPackager, PackageProjectExportsSelfContainedDirectory)
{
    EXPECT_EQ(GamePackager::SanitizeExecutableName("My Cool Game!"), "My_Cool_Game");

    const std::filesystem::path runtimeBinDir = GamePackager::FindRuntimeBinaryDirectory();
    if (runtimeBinDir.empty() || !std::filesystem::exists(runtimeBinDir / "Ignite.Runtime.exe"))
    {
        GTEST_SKIP() << "Ignite.Runtime.exe not built yet in runtime binary directory";
    }

    const std::filesystem::path baseDir = std::filesystem::temp_directory_path() / "IgnitePackagerUnitTest";
    const std::filesystem::path projDir = baseDir / "SampleGame";
    const std::filesystem::path outDir = baseDir / "Dist";

    std::error_code ec;
    std::filesystem::remove_all(baseDir, ec);
    std::filesystem::create_directories(projDir / "Assets" / "Scenes", ec);
    std::filesystem::create_directories(projDir / "Scripts", ec);

    {
        std::ofstream(projDir / "Assets" / "Scenes" / "Start.ixscene") << "Scene: Start\n";
        std::ofstream(projDir / "Scripts" / "main.lua") << "return {}\n";
    }

    ProjectInfo info;
    info.name = "My Cool Game!";
    info.rootDirectory = projDir;
    info.filepath = projDir / "SampleGame.ixproj";
    Ref<Project> project = Project::Create(info);
    project->Serialize(info.filepath);

    PackageBuildConfig cfg;
    cfg.outputDirectory = outDir;
    cfg.runtimeBinaryDirectory = runtimeBinDir;
    cfg.includeDedicatedServer = true;

    const PackageBuildResult result = GamePackager::PackageProject(project.get(), cfg);
    ASSERT_TRUE(result.success) << result.errorMessage;
    EXPECT_TRUE(std::filesystem::exists(result.executablePath));
    EXPECT_EQ(result.executablePath.filename().string(), "My_Cool_Game.exe");
    EXPECT_TRUE(std::filesystem::exists(outDir / "SampleGame.ixproj"));
    EXPECT_TRUE(std::filesystem::exists(outDir / "Assets" / "Scenes" / "Start.ixscene"));
    EXPECT_TRUE(std::filesystem::exists(outDir / "Scripts" / "main.lua"));
    EXPECT_FALSE(std::filesystem::exists(outDir / "Ignite.Editor.exe"));

    std::filesystem::remove_all(baseDir, ec);
}

TEST(AgentAndPackager, CrossDrivePathGuardAndLuaToolingAndFastOpen)
{
    // 1. Cross-drive path containment checks must not confuse different roots with project root
    const std::string cDrive(1, 'C');
    const std::string dDrive(1, 'D');
    EXPECT_FALSE(GamePackager::IsPathEqualOrSubdir(cDrive + ":\\PackagedGame\\Out", dDrive + ":\\Dev\\Ignite\\example"));
    EXPECT_FALSE(GamePackager::IsPathEqualOrSubdir(cDrive + ":\\Dev\\Ignite\\example", dDrive + ":\\Dev\\Ignite\\example"));
    EXPECT_TRUE(GamePackager::IsPathEqualOrSubdir(dDrive + ":\\Dev\\Ignite\\example\\Assets\\Export", dDrive + ":\\Dev\\Ignite\\example\\Assets"));
    EXPECT_FALSE(GamePackager::IsPathEqualOrSubdir(dDrive + ":\\Dev\\Ignite\\example\\AssetsBackup", dDrive + ":\\Dev\\Ignite\\example\\Assets"));

    // 2. Lua tooling sync + zero-recompile fast project open
    const std::filesystem::path baseDir = ignite::test::MakeTempDir("FastOpenLuaProject");
    std::error_code ec;

    ProjectInfo info;
    info.name = "FastOpenLuaProject";
    info.rootDirectory = baseDir;
    info.filepath = baseDir / "FastOpenLuaProject.ixproj";

    Ref<Project> created = Project::Create(info);
    ASSERT_NE(created, nullptr);
    created->Serialize(info.filepath);

    // Lua tooling must be present inside the created project directory
    EXPECT_TRUE(std::filesystem::exists(baseDir / ".luarc.json"));
    EXPECT_TRUE(std::filesystem::exists(baseDir / ".vscode" / "extensions.json"));
    EXPECT_TRUE(std::filesystem::exists(baseDir / ".vscode" / "settings.json"));
    EXPECT_TRUE(std::filesystem::exists(baseDir / ".zed" / "settings.json"));
    EXPECT_TRUE(std::filesystem::exists(baseDir / ".ignite" / "lua" / "ignite.d.lua"));

    ASSERT_TRUE(created->BuildSolution(false));
    const std::filesystem::path dllPath = created->GetScriptModulePath();
    ASSERT_TRUE(std::filesystem::exists(dllPath));
    const auto dllTimeAfterBuild = std::filesystem::last_write_time(dllPath, ec);
    ASSERT_FALSE(ec);

    // Re-opening the existing project should preserve the compiled script DLL timestamp without rebuilding
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    Project::CloseActive();
    Ref<Project> reopened = Project::Open(info.filepath);
    ASSERT_NE(reopened, nullptr);
    reopened->InitScriptEngine();
    ASSERT_NE(reopened->GetScriptEngine(), nullptr);

    const auto dllTimeAfterReopen = std::filesystem::last_write_time(dllPath, ec);
    ASSERT_FALSE(ec);
    EXPECT_EQ(dllTimeAfterBuild, dllTimeAfterReopen) << "Reopening project unexpectedly recompiled up-to-date C# assembly";

    Project::CloseActive();
    std::filesystem::remove_all(baseDir, ec);
}

TEST(AssetPackager, WritePackRoundTripThroughPackFileSystem)
{
    const std::filesystem::path tempDir = std::filesystem::temp_directory_path() / "IgniteAssetPackTest";
    std::error_code ec;
    std::filesystem::remove_all(tempDir, ec);
    std::filesystem::create_directories(tempDir / "src" / "Assets" / "Scenes", ec);
    std::filesystem::create_directories(tempDir / "src" / "shaders" / "bin", ec);

    const std::string sceneText(4096, 'S');
    const std::string spirvText = "\x03\x02\x23\x07tiny";
    {
        std::ofstream(tempDir / "src" / "Assets" / "Scenes" / "Main.ixscene", std::ios::binary) << sceneText;
        std::ofstream(tempDir / "src" / "shaders" / "bin" / "pbr.spirv", std::ios::binary) << spirvText;
    }

    std::vector<AssetPackager::SourceFile> files;
    files.push_back({ "Assets/Scenes/Main.ixscene", tempDir / "src" / "Assets" / "Scenes" / "Main.ixscene", 42, 7 });
    files.push_back({ "resources/shaders/bin/pbr.spirv", tempDir / "src" / "shaders" / "bin" / "pbr.spirv", 0, 0 });

    AssetPackBuildConfig cfg;
    cfg.outputPackPath = tempDir / "out" / "game.ignpak";
    const AssetPackBuildResult built = AssetPackager::WritePack(files, cfg);
    ASSERT_TRUE(built.success) << built.errorMessage;
    EXPECT_EQ(built.entryCount, 2u);
    EXPECT_LT(built.packedBytes, built.uncompressedBytes + 512);

    auto pack = vfs::PackFileSystem::OpenFromFile(cfg.outputPackPath);
    ASSERT_NE(pack, nullptr);
    EXPECT_TRUE(pack->FileExists("Assets/Scenes/Main.ixscene"));
    EXPECT_TRUE(pack->FileExists("./resources\\shaders/bin/pbr.spirv"));
    EXPECT_FALSE(pack->FileExists("Assets/Missing.png"));
    EXPECT_TRUE(pack->DirectoryExists("Assets/Scenes"));
    EXPECT_TRUE(pack->DirectoryExists("resources/shaders"));

    const auto *entry = pack->FindEntry("Assets/Scenes/Main.ixscene");
    ASSERT_NE(entry, nullptr);
    EXPECT_EQ(entry->assetHandle, 42u);
    EXPECT_EQ(entry->assetType, 7u);

    const Buffer scene = pack->ReadFile("Assets/Scenes/Main.ixscene");
    ASSERT_EQ(scene.Size(), sceneText.size());
    EXPECT_EQ(std::memcmp(scene.Data(), sceneText.data(), sceneText.size()), 0);

    int spirvCount = 0;
    pack->EnumerateFiles("resources/shaders/bin", { ".spirv" }, [&](std::string_view name) { EXPECT_EQ(name, "pbr.spirv"); ++spirvCount; });
    EXPECT_EQ(spirvCount, 1);

    // In-memory open (Android AAsset path)
    std::ifstream f(cfg.outputPackPath, std::ios::binary);
    std::vector<uint8_t> blob((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    auto memPack = vfs::PackFileSystem::OpenFromMemory(std::move(blob));
    ASSERT_NE(memPack, nullptr);
    EXPECT_EQ(memPack->ReadFile("resources/shaders/bin/pbr.spirv").Size(), spirvText.size());

    // Extraction (Android runtime path) + stamp-based skip
    const std::filesystem::path extractDir = tempDir / "extracted";
    EXPECT_EQ(memPack->ExtractAll(extractDir), 2);
    EXPECT_TRUE(std::filesystem::exists(extractDir / "Assets" / "Scenes" / "Main.ixscene"));
    EXPECT_EQ(std::filesystem::file_size(extractDir / "Assets" / "Scenes" / "Main.ixscene"), sceneText.size());
    EXPECT_EQ(memPack->ExtractAll(extractDir), 0);
    EXPECT_EQ(memPack->ExtractAll(extractDir, true), 2);

    // Streaming open (Android SDL_IOStream path) + cached stamp skip avoids reading payloads
    const uint64_t packFileSize = std::filesystem::file_size(cfg.outputPackPath, ec);
    ASSERT_FALSE(ec);
    ASSERT_GT(packFileSize, sizeof(vfs::PackHeader));

    auto makeStreamReader = [&](size_t &bytesRead) -> vfs::PackFileSystem::RawReadFn
    {
        auto stream = std::make_shared<std::ifstream>(cfg.outputPackPath, std::ios::binary);
        return [stream, &bytesRead](uint64_t offset, void *dst, uint64_t size) -> bool
        {
            if (!stream || !stream->is_open())
                return false;
            stream->clear();
            stream->seekg(static_cast<std::streamoff>(offset), std::ios::beg);
            stream->read(static_cast<char *>(dst), static_cast<std::streamsize>(size));
            if (!(stream->good() || stream->gcount() == static_cast<std::streamsize>(size)))
                return false;
            bytesRead += static_cast<size_t>(size);
            return true;
        };
    };

    size_t streamBytesRead1 = 0;
    auto streamPack1 = vfs::PackFileSystem::OpenFromStream(packFileSize, makeStreamReader(streamBytesRead1));
    ASSERT_NE(streamPack1, nullptr);
    EXPECT_LT(streamBytesRead1, packFileSize);

    const Buffer streamedScene = streamPack1->ReadFile("Assets/Scenes/Main.ixscene");
    ASSERT_EQ(streamedScene.Size(), sceneText.size());
    EXPECT_EQ(std::memcmp(streamedScene.Data(), sceneText.data(), sceneText.size()), 0);

    const std::filesystem::path streamExtractDir = tempDir / "stream_extracted";
    EXPECT_EQ(streamPack1->ExtractAll(streamExtractDir), 2);

    size_t streamBytesRead2 = 0;
    auto streamPack2 = vfs::PackFileSystem::OpenFromStream(packFileSize, makeStreamReader(streamBytesRead2));
    ASSERT_NE(streamPack2, nullptr);
    EXPECT_EQ(streamPack2->ExtractAll(streamExtractDir), 0);
    EXPECT_LT(streamBytesRead2, packFileSize);

    std::filesystem::remove_all(tempDir, ec);
}

TEST(AssetPackager, AndroidToolchainDiscoveryAndProjectExport)
{
    EXPECT_EQ(GamePackager::SanitizeApplicationId("My Awesome Game!"), "com.ignite.myawesomegame");
    EXPECT_EQ(GamePackager::SanitizeApplicationId("123Test"), "com.ignite.game123test");
    EXPECT_EQ(GamePackager::PlatformToString(PackageTargetPlatform::Windows), "windows");
    EXPECT_EQ(GamePackager::PlatformToString(PackageTargetPlatform::Android), "android");

    const AndroidToolchainPaths tc = GamePackager::DiscoverAndroidToolchain();
    if (!tc.sdkRoot.empty() && std::filesystem::is_directory(tc.sdkRoot))
    {
        EXPECT_FALSE(tc.sdkRoot.empty());
        EXPECT_FALSE(tc.ndkRoot.empty());
        EXPECT_TRUE(std::filesystem::is_regular_file(tc.ndkRoot / "source.properties"));
        EXPECT_FALSE(tc.cmakeExe.empty());
        EXPECT_FALSE(tc.ninjaExe.empty());
        EXPECT_FALSE(tc.adbExe.empty());
        EXPECT_FALSE(tc.jdkRoot.empty());
        EXPECT_FALSE(tc.gradleExe.empty());
        EXPECT_NE(tc.gradleExe.generic_string().find("gradle-8."), std::string::npos) << tc.gradleExe.string();
        EXPECT_FALSE(tc.dotnetExe.empty());

        const std::filesystem::path releaseFile = tc.jdkRoot / "release";
        ASSERT_TRUE(std::filesystem::is_regular_file(releaseFile)) << releaseFile.string();
        std::ifstream relIn(releaseFile);
        std::string line;
        int parsedMajor = 0;
        while (std::getline(relIn, line))
        {
            if (line.starts_with("JAVA_VERSION=\""))
            {
                const std::string verStr = line.substr(14);
                parsedMajor = std::stoi(verStr);
                break;
            }
        }
        EXPECT_GE(parsedMajor, 17);
        EXPECT_LE(parsedMajor, 23);
    }

    const std::filesystem::path tempDir = std::filesystem::temp_directory_path() / "IgniteAndroidExportTest";
    std::error_code ec;
    std::filesystem::remove_all(tempDir, ec);
    std::filesystem::create_directories(tempDir / "Proj" / "Assets" / "Scenes", ec);
    std::filesystem::create_directories(tempDir / "Proj" / "Scripts", ec);

    {
        std::ofstream(tempDir / "Proj" / "Assets" / "Scenes" / "Start.ixscene") << "Scene: Start\n";
        std::ofstream(tempDir / "Proj" / "Scripts" / "main.lua") << "return { on_create = function() end }\n";
    }

    ProjectInfo info;
    info.name = "AndroidTestGame";
    info.rootDirectory = tempDir / "Proj";
    info.filepath = info.rootDirectory / "AndroidTestGame.ixproj";
    Ref<Project> project = Project::Create(info);
    ASSERT_NE(project, nullptr);

    EXPECT_EQ(GamePackager::GetDefaultOutputDirectory(project.get(), PackageTargetPlatform::Windows), project->GetDirectory() / "build" / "windows");
    const std::filesystem::path defaultAndroidOut = GamePackager::GetDefaultOutputDirectory(project.get(), PackageTargetPlatform::Android);
    EXPECT_EQ(defaultAndroidOut, project->GetDirectory() / "build" / "android");

    int progressEvents = 0;
    float lastProgress = 0.0f;
    int logEvents = 0;

    PackageBuildConfig cfg;
    cfg.targetPlatform = PackageTargetPlatform::Android;
    // Leave outputDirectory empty to verify automatic project/build/{platform} resolution
    cfg.android.includeCSharpRuntime = false;
    cfg.android.buildNativeLibraries = false;
    cfg.android.buildApk = false;
    cfg.android.abis = { "arm64-v8a", "x86_64" };
    cfg.progressCallback = [&](std::string_view status, float progress)
    {
        if (!status.empty())
            ++progressEvents;
        lastProgress = progress;
    };
    cfg.logCallback = [&](PackageLogLevel, std::string_view message)
    {
        if (!message.empty())
            ++logEvents;
    };

    const PackageBuildResult res = GamePackager::PackageProject(project.get(), cfg);
    if (!tc.sdkRoot.empty())
    {
        ASSERT_TRUE(res.success) << res.errorMessage;
        EXPECT_TRUE(std::filesystem::equivalent(res.outputDirectory, defaultAndroidOut));
        EXPECT_GT(progressEvents, 0);
        EXPECT_FLOAT_EQ(lastProgress, 1.0f);
        EXPECT_GT(logEvents, 0);
        EXPECT_TRUE(std::filesystem::is_regular_file(res.assetPackPath));
        EXPECT_TRUE(std::filesystem::is_regular_file(res.androidProjectDir / "settings.gradle.kts"));
        EXPECT_TRUE(std::filesystem::is_regular_file(res.androidProjectDir / "local.properties"));
        EXPECT_TRUE(std::filesystem::is_regular_file(res.androidProjectDir / "app" / "build.gradle.kts"));
        if (!tc.ndkRoot.empty())
        {
            std::ifstream gradleIn(res.androidProjectDir / "app" / "build.gradle.kts");
            const std::string gradleContent((std::istreambuf_iterator<char>(gradleIn)), std::istreambuf_iterator<char>());
            EXPECT_NE(gradleContent.find("ndkVersion = \""), std::string::npos);
        }
        const std::filesystem::path manifestPath = res.androidProjectDir / "app" / "src" / "main" / "AndroidManifest.xml";
        EXPECT_TRUE(std::filesystem::is_regular_file(manifestPath));
        {
            std::ifstream manifestIn(manifestPath);
            const std::string manifestContent((std::istreambuf_iterator<char>(manifestIn)), std::istreambuf_iterator<char>());
            EXPECT_NE(manifestContent.find("android.intent.action.MAIN"), std::string::npos);
            EXPECT_NE(manifestContent.find("android.intent.category.LAUNCHER"), std::string::npos);
            EXPECT_NE(manifestContent.find("@drawable/ic_launcher"), std::string::npos);
        }
        EXPECT_TRUE(std::filesystem::is_regular_file(res.androidProjectDir / "app" / "src" / "main" / "res" / "drawable" / "ic_launcher.xml"));
        EXPECT_TRUE(std::filesystem::is_regular_file(res.androidProjectDir / "app" / "src" / "main" / "java" / "com" / "ignite" / "runtime" / "MainActivity.java"));
        EXPECT_TRUE(std::filesystem::is_regular_file(res.androidProjectDir / "app" / "src" / "main" / "jniLibs" / "arm64-v8a" / "libfmod.so"));
        EXPECT_TRUE(std::filesystem::is_regular_file(res.androidProjectDir / "app" / "src" / "main" / "jniLibs" / "x86_64" / "libfmod.so"));

        auto pack = vfs::PackFileSystem::OpenFromFile(res.assetPackPath);
        ASSERT_NE(pack, nullptr);
        EXPECT_TRUE(pack->FileExists("AndroidTestGame.ixproj"));
        EXPECT_TRUE(pack->FileExists("Assets/Scenes/Start.ixscene"));
        EXPECT_TRUE(pack->FileExists("Scripts/main.lua"));

        int spirvCount = 0;
        pack->EnumerateFiles("resources/shaders/bin", { ".spirv" }, [&](std::string_view) { ++spirvCount; });
        EXPECT_GT(spirvCount, 0);
        if (std::filesystem::is_regular_file("resources/shaders/bin/jfa_seed.compute.spirv", ec))
        {
            EXPECT_TRUE(pack->FileExists("resources/shaders/bin/jfa_seed.compute.spirv"));
        }
    }

    Project::CloseActive();
    std::filesystem::remove_all(tempDir, ec);
}
