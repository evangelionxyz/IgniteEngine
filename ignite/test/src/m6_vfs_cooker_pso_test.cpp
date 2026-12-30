// Copyright (c) 2026 Evangelion Manuhutu

#include <gtest/gtest.h>

#include "ignite/asset/asset_manager.hpp"
#include "ignite/core/device/device_manager_vk.hpp"
#include "ignite/core/vfs/pack_file_system.hpp"
#include "ignite/project/asset_cooker.hpp"
#include "ignite/project/asset_packager.hpp"
#include "ignite/project/project.hpp"
#include "ignite/serializer/serializer.hpp"

#include <cstring>
#include <filesystem>
#include <fstream>
#include <vector>

namespace
{
    std::filesystem::path MakeTempDir(const char *tag)
    {
        const auto dir = std::filesystem::temp_directory_path() / ("ignite_m6_" + std::string(tag));
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
        std::filesystem::create_directories(dir, ec);
        return dir;
    }

    void WriteText(const std::filesystem::path &path, const std::string &content)
    {
        std::error_code ec;
        std::filesystem::create_directories(path.parent_path(), ec);
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        out.write(content.data(), static_cast<std::streamsize>(content.size()));
    }
}

TEST(M6VfsPackMountTests, WriteMountReadWithoutExtraction)
{
    const auto dir = MakeTempDir("vfs_mount");
    const auto srcDir = dir / "src";
    const auto packPath = dir / "game.ignpak";

    WriteText(srcDir / "Assets" / "hello.json", R"({"greeting":"hello-vfs","value":42})");
    WriteText(srcDir / "Assets" / "data.bin", "BINARY_PAYLOAD_1234567890_ABCDEF");

    ignite::AssetPackBuildConfig cfg;
    cfg.outputPackPath = packPath;
    cfg.compress = true;

    std::vector<ignite::AssetPackager::SourceFile> files = {
        { "Assets/hello.json", srcDir / "Assets" / "hello.json", 1234567ull, 1 },
        { "Assets/data.bin", srcDir / "Assets" / "data.bin", 7654321ull, 2 }
    };
    const ignite::AssetPackBuildResult buildRes = ignite::AssetPackager::WritePack(files, cfg);
    ASSERT_TRUE(buildRes.success) << buildRes.errorMessage;
    EXPECT_EQ(buildRes.entryCount, 2u);

    ignite::vfs::UnmountAllPacks();
    ASSERT_TRUE(ignite::vfs::MountPack(packPath));
    EXPECT_TRUE(ignite::vfs::HasMountedPacks());
    EXPECT_TRUE(ignite::vfs::VfsFileExists("Assets/hello.json"));
    EXPECT_FALSE(ignite::vfs::VfsFileExists("Assets/missing.json"));

    std::string text;
    ASSERT_TRUE(ignite::vfs::VfsReadTextFile("Assets/hello.json", text));
    EXPECT_NE(text.find("hello-vfs"), std::string::npos);

    std::vector<uint8_t> bytes;
    ASSERT_TRUE(ignite::vfs::VfsReadFileBytes("Assets/data.bin", bytes));
    EXPECT_EQ(std::string(bytes.begin(), bytes.end()), "BINARY_PAYLOAD_1234567890_ABCDEF");

    // Serializer::Deserialize must read directly from the mounted .ignpak without loose disk files.
    const ignite::JsonNode node = ignite::Serializer::Deserialize("Assets/hello.json");
    ASSERT_TRUE(node);
    EXPECT_EQ(node["greeting"].as<std::string>(), "hello-vfs");
    EXPECT_EQ(node["value"].as<int>(), 42);

    // Ensure no .ignpak_cache extraction directory was created.
    std::error_code ec;
    EXPECT_FALSE(std::filesystem::exists(dir / ".ignpak_cache", ec));

    ignite::vfs::UnmountAllPacks();
    EXPECT_FALSE(ignite::vfs::HasMountedPacks());
    std::filesystem::remove_all(dir, ec);
}

TEST(M6AssetCookerTests, DependencyWalkStrippingAndRuntimeOpenMode)
{
    const auto dir = MakeTempDir("cooker");
    const auto projPath = dir / "CookTest.ixproj";
    const auto regPath = dir / "AssetRegistry.ixreg";
    const auto scenePath = dir / "Assets" / "Scenes" / "Main.ixscene";
    const auto matPath = dir / "Assets" / "Materials" / "Floor.ixmat";

    const uint64_t kSceneHandle = 100000101ull;
    const uint64_t kMatHandle = 100000202ull;
    const uint64_t kBrokenHandle = 999999999ull;

    WriteText(projPath, R"({
        "Project": {
            "Name": "CookTest",
            "AssetPath": "Assets",
            "ScriptsPath": "Scripts",
            "AssetRegistry": "AssetRegistry.ixreg",
            "DefaultSceneHandle": 100000101,
            "Configuration": "Release"
        }
    })");
    WriteText(regPath, R"({
        "AssetRegistry": {
            "Assets": [
                { "Handle": 100000101, "Type": "Scene", "Filepath": "Assets/Scenes/Main.ixscene" },
                { "Handle": 100000202, "Type": "Material", "Filepath": "Assets/Materials/Floor.ixmat" }
            ]
        }
    })");
    WriteText(scenePath, R"({
        "Entities": [
            { "MaterialHandle": 100000202, "BrokenTextureHandle": 999999999 }
        ]
    })");
    WriteText(matPath, R"({ "Albedo": [1, 1, 1, 1] })");

    // Dev-only files that MUST be stripped from cooked pack
    WriteText(dir / "Assets" / "Materials" / "Floor.ixmat.meta", "dev metadata");
    WriteText(dir / "Assets" / ".vscode" / "settings.json", "{}");
    WriteText(dir / "Scripts" / "test.pdb", "symbols");

    ASSERT_TRUE(ignite::AssetCooker::IsDevOnlyPath("Assets/foo.meta"));
    ASSERT_TRUE(ignite::AssetCooker::IsDevOnlyPath(".vscode/settings.json"));
    ASSERT_TRUE(ignite::AssetCooker::IsDevOnlyPath("foo.csproj"));
    ASSERT_FALSE(ignite::AssetCooker::IsDevOnlyPath("Assets/Scenes/Main.ixscene"));

    bool ownsAm = false;
    Scope<ignite::AssetManager> localAm;
    if (!ignite::AssetManager::GetInstance())
    {
        localAm = CreateScope<ignite::AssetManager>();
        localAm->Init();
        ownsAm = true;
    }

    // Open in Runtime mode: must NOT generate .slnx, .csproj, or .luarc.json!
    Ref<ignite::Project> proj = ignite::Project::Deserialize(projPath, ignite::ProjectOpenMode::Runtime);
    ASSERT_NE(proj, nullptr);
    EXPECT_TRUE(proj->IsRuntimeMode());
    ignite::Project::SetActive(proj);

    std::error_code ec;
    EXPECT_FALSE(std::filesystem::exists(dir / "CookTest.slnx", ec));
    EXPECT_FALSE(std::filesystem::exists(dir / "CookTest.csproj", ec));
    EXPECT_FALSE(std::filesystem::exists(dir / ".luarc.json", ec));

    // Dependency analysis must reach Main.ixscene & Floor.ixmat and report kBrokenHandle
    const ignite::AssetCookReport depReport = ignite::AssetCooker::AnalyzeDependencies(proj.get());
    ASSERT_TRUE(depReport.success);
    EXPECT_EQ(depReport.reachableAssetCount, 2u);
    EXPECT_EQ(depReport.totalRegistryAssets, 2u);
    EXPECT_NE(std::find(depReport.missingHandles.begin(), depReport.missingHandles.end(), kBrokenHandle),
              depReport.missingHandles.end());

    // Cook into game.ignpak and verify dev files are stripped
    ignite::AssetCookConfig cookCfg;
    cookCfg.outputDirectory = dir / "cooked";
    cookCfg.packToIgnpak = true;
    cookCfg.stripDevFiles = true;
    cookCfg.includeEngineResources = false;
    const ignite::AssetCookReport cookReport = ignite::AssetCooker::CookProject(proj.get(), cookCfg);
    ASSERT_TRUE(cookReport.success) << cookReport.errorMessage;
    EXPECT_GE(cookReport.strippedDevFileCount, 3u);
    EXPECT_TRUE(std::filesystem::is_regular_file(cookReport.outputPackPath, ec));

    auto pack = ignite::vfs::PackFileSystem::OpenFromFile(cookReport.outputPackPath);
    ASSERT_NE(pack, nullptr);
    EXPECT_TRUE(pack->FileExists("Assets/Scenes/Main.ixscene"));
    EXPECT_TRUE(pack->FileExists("Assets/Materials/Floor.ixmat"));
    EXPECT_FALSE(pack->FileExists("Assets/Materials/Floor.ixmat.meta"));
    EXPECT_FALSE(pack->FileExists("Assets/.vscode/settings.json"));
    EXPECT_FALSE(pack->FileExists("Scripts/test.pdb"));

    ignite::Project::CloseActive();
    proj.reset();
    if (ownsAm && localAm)
    {
        localAm->Shutdown();
        localAm.reset();
    }
    std::filesystem::remove_all(dir, ec);
}

TEST(M6VulkanPsoCacheTests, HeaderValidationChecksVendorDeviceAndUuid)
{
    uint8_t expectedUuid[VK_UUID_SIZE]{};
    for (uint8_t i = 0; i < VK_UUID_SIZE; ++i)
        expectedUuid[i] = static_cast<uint8_t>(i + 1);

    constexpr uint32_t kVendor = 0x10DE;
    constexpr uint32_t kDevice = 0x2684;

    VkPipelineCacheHeaderVersionOne header{};
    header.headerSize = sizeof(VkPipelineCacheHeaderVersionOne);
    header.headerVersion = VK_PIPELINE_CACHE_HEADER_VERSION_ONE;
    header.vendorID = kVendor;
    header.deviceID = kDevice;
    std::memcpy(header.pipelineCacheUUID, expectedUuid, VK_UUID_SIZE);

    std::vector<uint8_t> blob(sizeof(header) + 16, 0xAB);
    std::memcpy(blob.data(), &header, sizeof(header));

    EXPECT_TRUE(ignite::DeviceManager_VK::ValidatePipelineCacheHeader(blob, kVendor, kDevice, expectedUuid));
    EXPECT_FALSE(ignite::DeviceManager_VK::ValidatePipelineCacheHeader(blob, kVendor + 1, kDevice, expectedUuid));
    EXPECT_FALSE(ignite::DeviceManager_VK::ValidatePipelineCacheHeader(blob, kVendor, kDevice + 1, expectedUuid));

    uint8_t wrongUuid[VK_UUID_SIZE]{};
    std::memcpy(wrongUuid, expectedUuid, VK_UUID_SIZE);
    wrongUuid[0] ^= 0xFF;
    EXPECT_FALSE(ignite::DeviceManager_VK::ValidatePipelineCacheHeader(blob, kVendor, kDevice, wrongUuid));

    std::vector<uint8_t> truncated(sizeof(header) - 4, 0);
    EXPECT_FALSE(ignite::DeviceManager_VK::ValidatePipelineCacheHeader(truncated, kVendor, kDevice, expectedUuid));
}
