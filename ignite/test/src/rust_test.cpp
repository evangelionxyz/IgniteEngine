// Copyright (c) 2026 Evangelion Manuhutu


#include "ignite/core/rust.hpp"



#include "ignite/core/logger.hpp"

#include <gtest/gtest.h>
#include <vector>
#include <string>
#include <filesystem>

// -------------------------------------------------
// Rust FFI Interop & Engine Lifecycle Tests
// -------------------------------------------------

TEST(RustInterop, TestConnection)
{
    int connectionResult = ::ignite::rust::Core::TestConnection();
    EXPECT_EQ(connectionResult, 0x52555354); // RUST magic number
}

TEST(RustInterop, ResultProtocol)
{
    EXPECT_STREQ(::ignite::rust::Result::ToString(IgniteResult_Ok), "Ok");
    EXPECT_STREQ(::ignite::rust::Result::ToString(IgniteResult_ErrNullPointer), "ErrNullPointer");
    EXPECT_STREQ(::ignite::rust::Result::ToString(IgniteResult_ErrInvalidHandle), "ErrInvalidHandle");
    EXPECT_STREQ(::ignite::rust::Result::ToString(IgniteResult_ErrInvalidParam), "ErrInvalidParam");
    EXPECT_STREQ(::ignite::rust::Result::ToString(IgniteResult_ErrNotFound), "ErrNotFound");
    EXPECT_STREQ(::ignite::rust::Result::ToString(IgniteResult_ErrAlreadyExists), "ErrAlreadyExists");
    EXPECT_STREQ(::ignite::rust::Result::ToString(IgniteResult_ErrOperationFailed), "ErrOperationFailed");
    EXPECT_STREQ(::ignite::rust::Result::ToString(IgniteResult_ErrUnknown), "ErrUnknown");
}

TEST(RustInterop, EngineLifecycle)
{
    // The engine is initialized by Application startup
    bool isInit = ::ignite::rust::Core::IsInitialized();
    if (!isInit)
    {
        EXPECT_TRUE(::ignite::rust::Core::Init());
        EXPECT_TRUE(::ignite::rust::Core::IsInitialized());
    }

    // Calling init again when already initialized should return false
    EXPECT_FALSE(::ignite::rust::Core::Init());

    // Test shutdown and re-initialization
    EXPECT_TRUE(::ignite::rust::Core::Shutdown());
    EXPECT_FALSE(::ignite::rust::Core::IsInitialized());

    // Re-initialize for Application lifetime
    EXPECT_TRUE(::ignite::rust::Core::Init());
    EXPECT_TRUE(::ignite::rust::Core::IsInitialized());
}

TEST(RustInterop, AssetHandleAndTypes)
{
    // Test Rust AssetHandle creation and validation
    uint64_t nullHandle = ::ignite::rust::Asset::CreateHandle(0);
    EXPECT_EQ(nullHandle, 0u);
    EXPECT_FALSE(::ignite::rust::Asset::IsHandleValid(nullHandle));

    uint64_t validHandle = ::ignite::rust::Asset::CreateHandle(0x123456789ABCDEF0ULL);
    EXPECT_EQ(validHandle, 0x123456789ABCDEF0ULL);
    EXPECT_TRUE(::ignite::rust::Asset::IsHandleValid(validHandle));

    // Test Rust AssetType enum to string FFI conversion
    const char *textureStr = ::ignite::rust::Asset::TypeToString(Ignite_AssetType::Texture);
    ASSERT_NE(textureStr, nullptr);
    EXPECT_STREQ(textureStr, "Texture");

    const char *sceneStr = ::ignite::rust::Asset::TypeToString(Ignite_AssetType::Scene);
    ASSERT_NE(sceneStr, nullptr);
    EXPECT_STREQ(sceneStr, "Scene");

    const char *meshStr = ::ignite::rust::Asset::TypeToString(Ignite_AssetType::Mesh);
    ASSERT_NE(meshStr, nullptr);
    EXPECT_STREQ(meshStr, "Mesh");

    const char *prefabStr = ::ignite::rust::Asset::TypeToString(Ignite_AssetType::Prefab);
    ASSERT_NE(prefabStr, nullptr);
    EXPECT_STREQ(prefabStr, "Prefab");

    const char *terrainStr = ::ignite::rust::Asset::TypeToString(Ignite_AssetType::Terrain);
    ASSERT_NE(terrainStr, nullptr);
    EXPECT_STREQ(terrainStr, "Terrain");

    // Test reverse string to Ignite_AssetType
    EXPECT_EQ(::ignite::rust::Asset::TypeFromString("Texture"), Ignite_AssetType::Texture);
    EXPECT_EQ(::ignite::rust::Asset::TypeFromString("Scene"), Ignite_AssetType::Scene);
    EXPECT_EQ(::ignite::rust::Asset::TypeFromString("Terrain"), Ignite_AssetType::Terrain);
    EXPECT_EQ(::ignite::rust::Asset::TypeFromString("NonExistent"), Ignite_AssetType::Invalid);
}

TEST(RustInterop, UUIDPrimitives)
{
    uint64_t randomUuid = ::ignite::rust::Core::NewUuid();
    EXPECT_NE(randomUuid, 0u);

    uint64_t customUuid = ::ignite::rust::Core::UuidFromU64(12345ULL);
    EXPECT_EQ(customUuid, 12345ULL);
}

// -------------------------------------------------
// Logging Bridge Test
// -------------------------------------------------

static std::vector<std::pair<IgniteLogLevel, std::string>> g_CapturedLogs;

static void TestLogCallback(IgniteLogLevel level, const char* message)
{
    if (message)
    {
        g_CapturedLogs.push_back({ level, std::string(message) });
    }
}

TEST(RustInterop, LoggingBridge)
{
    g_CapturedLogs.clear();

    // Register log callback
    IgniteResult regResult = ::ignite::rust::Log::RegisterCallback(TestLogCallback);
    EXPECT_EQ(regResult, IgniteResult_Ok);

    // Send log messages across FFI
    EXPECT_EQ(::ignite::rust::Log::Write(IgniteLogLevel_Info, "Hello from C++ FFI Test!"), IgniteResult_Ok);
    EXPECT_EQ(::ignite::rust::Log::Write(IgniteLogLevel_Warn, "Warning event from Rust FFI!"), IgniteResult_Ok);
    EXPECT_EQ(::ignite::rust::Log::Write(IgniteLogLevel_Error, "Error event from Rust FFI!"), IgniteResult_Ok);

    // Test null message error safety
    EXPECT_EQ(::ignite::rust::Log::Write(IgniteLogLevel_Info, nullptr), IgniteResult_ErrNullPointer);

    // Verify received log calls
    ASSERT_EQ(g_CapturedLogs.size(), 3u);
    EXPECT_EQ(g_CapturedLogs[0].first, IgniteLogLevel_Info);
    EXPECT_STREQ(g_CapturedLogs[0].second.c_str(), "Hello from C++ FFI Test!");

    EXPECT_EQ(g_CapturedLogs[1].first, IgniteLogLevel_Warn);
    EXPECT_STREQ(g_CapturedLogs[1].second.c_str(), "Warning event from Rust FFI!");

    EXPECT_EQ(g_CapturedLogs[2].first, IgniteLogLevel_Error);
    EXPECT_STREQ(g_CapturedLogs[2].second.c_str(), "Error event from Rust FFI!");

    // Unregister callback
    EXPECT_EQ(::ignite::rust::Log::UnregisterCallback(), IgniteResult_Ok);

    // Calling log after unregistering should return ErrNotFound
    EXPECT_EQ(::ignite::rust::Log::Write(IgniteLogLevel_Info, "Should fail"), IgniteResult_ErrNotFound);
}

// -------------------------------------------------
// Memory Allocation Safety Test
// -------------------------------------------------

TEST(RustInterop, MemoryBoundary)
{
    uint64_t handle = 0;
    const uint8_t* ptr = nullptr;
    const size_t bufferSize = 1024;
    const uint8_t fillValue = 0xAB;

    // Test allocating buffer in Rust (Rust owns memory)
    IgniteResult allocResult = ::ignite::rust::Memory::AllocBuffer(bufferSize, fillValue, &handle, &ptr);
    EXPECT_EQ(allocResult, IgniteResult_Ok);
    EXPECT_NE(handle, 0u);
    ASSERT_NE(ptr, nullptr);

    // Verify C++ can read the memory allocated by Rust
    EXPECT_EQ(ptr[0], fillValue);
    EXPECT_EQ(ptr[512], fillValue);
    EXPECT_EQ(ptr[1023], fillValue);

    // Free buffer via Rust handle
    IgniteResult freeResult = ::ignite::rust::Memory::FreeBuffer(handle);
    EXPECT_EQ(freeResult, IgniteResult_Ok);

    // Double free should fail safely with ErrNotFound
    EXPECT_EQ(::ignite::rust::Memory::FreeBuffer(handle), IgniteResult_ErrNotFound);

    // Invalid handle (0) should fail with ErrInvalidHandle
    EXPECT_EQ(::ignite::rust::Memory::FreeBuffer(0), IgniteResult_ErrInvalidHandle);

    // Null output parameters error safety
    EXPECT_EQ(::ignite::rust::Memory::AllocBuffer(bufferSize, fillValue, nullptr, &ptr), IgniteResult_ErrNullPointer);
    EXPECT_EQ(::ignite::rust::Memory::AllocBuffer(bufferSize, fillValue, &handle, nullptr), IgniteResult_ErrNullPointer);
    EXPECT_EQ(::ignite::rust::Memory::AllocBuffer(0, fillValue, &handle, &ptr), IgniteResult_ErrInvalidParam);
}

// -------------------------------------------------
// Phase 1: Core Utilities FFI Tests
// -------------------------------------------------

TEST(RustInterop, Phase1StringUtils)
{
    EXPECT_TRUE(::ignite::rust::String::EndsWith("texture.png", ".png"));
    EXPECT_FALSE(::ignite::rust::String::EndsWith("texture.png", ".jpg"));
    EXPECT_FALSE(::ignite::rust::String::EndsWith(nullptr, ".png"));
    EXPECT_FALSE(::ignite::rust::String::EndsWith("texture.png", nullptr));

    char lowerBuf[64] = {0};
    size_t lowerLen = ::ignite::rust::String::ToLower("IGNITE ENGINE 2026", lowerBuf, sizeof(lowerBuf));
    EXPECT_EQ(lowerLen, 18u);
    EXPECT_STREQ(lowerBuf, "ignite engine 2026");

    char trimBuf[64] = {0};
    size_t trimLen = ::ignite::rust::String::Trim("   Hello Ignite   \t", trimBuf, sizeof(trimBuf));
    EXPECT_EQ(trimLen, 12u);
    EXPECT_STREQ(trimBuf, "Hello Ignite");
}

TEST(RustInterop, Phase1Hashing)
{
    uint64_t hash1 = ::ignite::rust::Hash::String("Ignite");
    uint64_t hash2 = ::ignite::rust::Hash::String("Ignite");
    uint64_t hash3 = ::ignite::rust::Hash::String("Engine");

    EXPECT_NE(hash1, 0u);
    EXPECT_EQ(hash1, hash2);
    EXPECT_NE(hash1, hash3);
    EXPECT_EQ(::ignite::rust::Hash::String(nullptr), 0u);

    uint64_t combined = ::ignite::rust::Hash::Combine(100, 200);
    EXPECT_NE(combined, 100u);
    EXPECT_NE(combined, 200u);
}

TEST(RustInterop, Phase1Timers)
{
    uint64_t timerId = ::ignite::rust::Timer::Create();
    EXPECT_NE(timerId, 0u);

    float elapsed = ::ignite::rust::Timer::ElapsedSeconds(timerId);
    EXPECT_GE(elapsed, 0.0f);

    EXPECT_TRUE(::ignite::rust::Timer::Reset(timerId));
    EXPECT_TRUE(::ignite::rust::Timer::Destroy(timerId));
    EXPECT_FALSE(::ignite::rust::Timer::Destroy(timerId)); // Already destroyed
}

TEST(RustInterop, Phase1SignalBus)
{
    EXPECT_EQ(::ignite::rust::Signal::Publish("on_test_signal", nullptr, 0), IgniteResult_Ok);
    EXPECT_EQ(::ignite::rust::Signal::Publish(nullptr, nullptr, 0), IgniteResult_ErrNullPointer);
}

// -------------------------------------------------
// Phase 2: Asset System & Pinning FFI Tests
// -------------------------------------------------

TEST(RustInterop, Phase2AssetRegistryAndMetadata)
{
    const uint64_t handle = 0xABCD12345678ULL;
    const char* path = "Assets/Textures/player.png";

    // Assign metadata in Rust asset registry
    IgniteResult assignRes = ::ignite::rust::Asset::AssignMetadata(handle, path, Ignite_AssetType::Texture);
    EXPECT_EQ(assignRes, IgniteResult_Ok);

    // Retrieve metadata
    char outBuf[128] = {0};
    Ignite_AssetType outType = Ignite_AssetType::Invalid;
    IgniteResult getRes = ::ignite::rust::Asset::GetMetadata(handle, outBuf, sizeof(outBuf), &outType);
    EXPECT_EQ(getRes, IgniteResult_Ok);
    EXPECT_STREQ(outBuf, path);
    EXPECT_EQ(outType, Ignite_AssetType::Texture);

    // Remove metadata
    IgniteResult removeRes = ::ignite::rust::Asset::RemoveMetadata(handle);
    EXPECT_EQ(removeRes, IgniteResult_Ok);

    // Get after remove should return ErrNotFound
    EXPECT_EQ(::ignite::rust::Asset::GetMetadata(handle, outBuf, sizeof(outBuf), &outType), IgniteResult_ErrNotFound);
}


// -------------------------------------------------
// Phase 3: Serialization FFI Tests (serde & bincode)
// -------------------------------------------------

TEST(RustInterop, Phase3YamlSerialization)
{
    const uint64_t handle = 0x555544443333ULL;
    const char* path = "Assets/Scenes/Level1.ixscene";

    char yamlBuf[256] = {0};
    IgniteResult serRes = ::ignite::rust::Serial::SerializeMetadataYaml(handle, path, Ignite_AssetType::Scene, yamlBuf, sizeof(yamlBuf));
    EXPECT_EQ(serRes, IgniteResult_Ok);
    EXPECT_NE(strstr(yamlBuf, "filepath"), nullptr);
    EXPECT_NE(strstr(yamlBuf, "Scene"), nullptr);

    // Deserialize back from YAML
    char outPathBuf[256] = {0};
    Ignite_AssetType outType = Ignite_AssetType::Invalid;
    IgniteResult deserRes = ::ignite::rust::Serial::DeserializeMetadataYaml(yamlBuf, outPathBuf, sizeof(outPathBuf), &outType);
    EXPECT_EQ(deserRes, IgniteResult_Ok);
    EXPECT_STREQ(outPathBuf, path);
    EXPECT_EQ(outType, Ignite_AssetType::Scene);
}

TEST(RustInterop, Phase3BinarySerialization)
{
    const uint64_t handle = 0x777766665555ULL;
    const char* path = "Assets/Models/knight.mesh";

    uint64_t bufHandle = 0;
    const uint8_t* ptr = nullptr;
    size_t len = 0;

    IgniteResult serRes = ::ignite::rust::Serial::SerializeMetadataBinary(handle, path, Ignite_AssetType::Mesh, &bufHandle, &ptr, &len);
    EXPECT_EQ(serRes, IgniteResult_Ok);
    EXPECT_NE(bufHandle, 0u);
    ASSERT_NE(ptr, nullptr);
    EXPECT_GT(len, 0u);
}

// -------------------------------------------------
// Phase 4: ECS & Scene FFI Tests
// -------------------------------------------------

TEST(RustInterop, Phase4EcsSceneLifecycle)
{
    uint64_t sceneHandle = ::ignite::rust::Scene::Create("TestScene_Rust");
    EXPECT_NE(sceneHandle, 0u);

    uint64_t entityId = ::ignite::rust::Scene::CreateEntity(sceneHandle, "PlayerEntity");
    EXPECT_NE(entityId, 0u);

    char nameBuf[64] = {0};
    IgniteResult nameRes = ::ignite::rust::Entity::GetName(sceneHandle, entityId, nameBuf, sizeof(nameBuf));
    EXPECT_EQ(nameRes, IgniteResult_Ok);
    EXPECT_STREQ(nameBuf, "PlayerEntity");

    float pos[3] = { 1.0f, 2.0f, 3.0f };
    float rot[3] = { 0.0f, 0.0f, 0.0f };
    float scale[3] = { 1.0f, 1.0f, 1.0f };

    IgniteResult setTransformRes = ::ignite::rust::Entity::SetTransform(sceneHandle, entityId, pos, rot, scale);
    EXPECT_EQ(setTransformRes, IgniteResult_Ok);

    float outPos[3] = {0};
    float outRot[3] = {0};
    float outScale[3] = {0};
    IgniteResult getTransformRes = ::ignite::rust::Entity::GetTransform(sceneHandle, entityId, outPos, outRot, outScale);
    EXPECT_EQ(getTransformRes, IgniteResult_Ok);
    EXPECT_FLOAT_EQ(outPos[0], 1.0f);
    EXPECT_FLOAT_EQ(outPos[1], 2.0f);
    EXPECT_FLOAT_EQ(outPos[2], 3.0f);

    EXPECT_EQ(::ignite::rust::Scene::DestroyEntity(sceneHandle, entityId), IgniteResult_Ok);
    EXPECT_EQ(::ignite::rust::Scene::Destroy(sceneHandle), IgniteResult_Ok);
}

// -------------------------------------------------
// Phase 5: Project Management & MochiSharp Scripting Bridge FFI Tests
// -------------------------------------------------

static int g_ScriptTickCount = 0;
static void MockMochiSharpScriptTick(float dt)
{
    g_ScriptTickCount++;
}

TEST(RustInterop, Phase5ProjectAndScriptingBridge)
{
    // Test Rust Project Creation FFI
    uint64_t projHandle = ::ignite::rust::Project::Create("DemoProject", "D:/Projects/Demo");
    EXPECT_NE(projHandle, 0u);

    char projName[64] = {0};
    EXPECT_EQ(::ignite::rust::Project::GetName(projHandle, projName, sizeof(projName)), IgniteResult_Ok);
    EXPECT_STREQ(projName, "DemoProject");

    char assetDir[256] = {0};
    EXPECT_EQ(::ignite::rust::Project::GetAssetDirectory(projHandle, assetDir, sizeof(assetDir)), IgniteResult_Ok);
    EXPECT_NE(strstr(assetDir, "Assets"), nullptr);

    EXPECT_EQ(::ignite::rust::Project::Destroy(projHandle), IgniteResult_Ok);

    // Test MochiSharp C# Scripting Bridge Callback FFI
    g_ScriptTickCount = 0;
    EXPECT_EQ(::ignite::rust::Script::RegisterTickCallback(MockMochiSharpScriptTick), IgniteResult_Ok);
    EXPECT_TRUE(::ignite::rust::Script::TriggerTick(0.016f));
    EXPECT_EQ(g_ScriptTickCount, 1);

    EXPECT_EQ(::ignite::rust::Script::UnregisterTickCallback(), IgniteResult_Ok);
    EXPECT_FALSE(::ignite::rust::Script::TriggerTick(0.016f));
}

TEST(RustInterop, Phase3SceneJsonSerialization)
{
    // Locate Test_Scene.ixscene
    std::filesystem::path scenePath = "test-resources/Test_Scene.ixscene";
    if (!std::filesystem::exists(scenePath))
    {
        scenePath = "ignite/test/test-resources/Test_Scene.ixscene";
    }
    if (!std::filesystem::exists(scenePath))
    {
        scenePath = "../../ignite/test/test-resources/Test_Scene.ixscene";
    }
    if (!std::filesystem::exists(scenePath))
    {
        GTEST_SKIP() << "Test_Scene.ixscene not found";
    }

    // 1. Load scene using Rust serde_json FFI
    uint64_t sceneHandle = ::ignite::rust::Serial::LoadSceneFile(scenePath.string().c_str());
    ASSERT_NE(sceneHandle, 0u);

    // 2. Verify version and entity count
    uint32_t version = ::ignite::rust::Serial::GetSceneVersion(sceneHandle);
    EXPECT_EQ(version, 4096u);

    size_t entityCount = ::ignite::rust::Serial::GetSceneEntityCount(sceneHandle);
    EXPECT_EQ(entityCount, 20u);

    // 3. Test roundtrip saving to temp directory
    std::filesystem::path tempOutDir = "test-resources/temp";
    if (!std::filesystem::exists(tempOutDir))
    {
        std::filesystem::create_directories(tempOutDir);
    }
    std::filesystem::path tempOutPath = tempOutDir / "Test_Scene_RustOut.ixscene";
    IgniteResult saveRes = ::ignite::rust::Serial::SaveSceneFile(sceneHandle, tempOutPath.string().c_str());
    EXPECT_EQ(saveRes, IgniteResult_Ok);
    ASSERT_TRUE(std::filesystem::exists(tempOutPath));

    // 4. Load back saved scene and verify
    uint64_t reloadHandle = ::ignite::rust::Serial::LoadSceneFile(tempOutPath.string().c_str());
    EXPECT_NE(reloadHandle, 0u);
    EXPECT_EQ(::ignite::rust::Serial::GetSceneVersion(reloadHandle), 4096u);
    EXPECT_EQ(::ignite::rust::Serial::GetSceneEntityCount(reloadHandle), 20u);

    // 5. Test hierarchy JSON extraction
    std::vector<char> hierarchyBuf(1024 * 1024);
    IgniteResult hierRes = ::ignite::rust::Serial::DeserializeSceneHierarchyJson(scenePath.string().c_str(), hierarchyBuf.data(), hierarchyBuf.size());
    EXPECT_EQ(hierRes, IgniteResult_Ok);
    EXPECT_NE(strstr(hierarchyBuf.data(), "Box A"), nullptr);
    EXPECT_NE(strstr(hierarchyBuf.data(), "Main Camera"), nullptr);

    // 6. Clean up handles
    EXPECT_EQ(::ignite::rust::Serial::ReleaseScene(sceneHandle), IgniteResult_Ok);
    EXPECT_EQ(::ignite::rust::Serial::ReleaseScene(reloadHandle), IgniteResult_Ok);
}


TEST(RustInterop, Phase3ProjectJsonSerialization)
{
    std::filesystem::path tempOutDir = "test-resources/temp";
    if (!std::filesystem::exists(tempOutDir))
    {
        std::filesystem::create_directories(tempOutDir);
    }

    std::filesystem::path projPath = tempOutDir / "SampleTestProject.ixproj";
    {
        std::ofstream out(projPath);
        out << R"json({
  "Project": {
    "Version": "1.0.0",
    "Name": "SampleArena",
    "AssetPath": "Assets",
    "AssetRegistry": "AssetRegistry.ixreg",
    "DefaultSceneHandle": 9999,
    "Configuration": "Debug",
    "Physics": {
      "Gravity": [0.0, -9.81, 0.0],
      "LayerCount": 2,
      "LayerNames": ["Default", "Player"],
      "CollisionMasks": [4294967295, 4294967295]
    },
    "Server": {
      "Port": 7788,
      "TickRate": 64,
      "SnapshotRate": 32,
      "MaxClients": 16,
      "HandshakeTimeout": 6.0,
      "ChatMinInterval": 0.5,
      "AutoStart": true
    }
  }
})json";
    }

    ASSERT_TRUE(std::filesystem::exists(projPath));

    // 1. Load project file using Rust serializer FFI
    uint64_t projHandle = ::ignite::rust::Serial::LoadProjectFile(projPath.string().c_str());
    ASSERT_NE(projHandle, 0u);

    // 2. Validate fields
    char nameBuf[64] = { 0 };
    EXPECT_EQ(::ignite::rust::Serial::GetProjectFileName(projHandle, nameBuf, sizeof(nameBuf)), IgniteResult_Ok);
    EXPECT_STREQ(nameBuf, "SampleArena");

    EXPECT_EQ(::ignite::rust::Serial::GetProjectFileServerPort(projHandle), 7788);
    EXPECT_EQ(::ignite::rust::Serial::GetProjectFileServerTickRate(projHandle), 64);

    // 3. Save to another file
    std::filesystem::path savePath = tempOutDir / "SampleTestProject_Saved.ixproj";
    EXPECT_EQ(::ignite::rust::Serial::SaveProjectFile(projHandle, savePath.string().c_str()), IgniteResult_Ok);
    ASSERT_TRUE(std::filesystem::exists(savePath));

    // 4. Reload saved file
    uint64_t reloadHandle = ::ignite::rust::Serial::LoadProjectFile(savePath.string().c_str());
    ASSERT_NE(reloadHandle, 0u);
    char reloadName[64] = { 0 };
    EXPECT_EQ(::ignite::rust::Serial::GetProjectFileName(reloadHandle, reloadName, sizeof(reloadName)), IgniteResult_Ok);
    EXPECT_STREQ(reloadName, "SampleArena");
    EXPECT_EQ(::ignite::rust::Serial::GetProjectFileServerPort(reloadHandle), 7788);
    EXPECT_EQ(::ignite::rust::Serial::GetProjectFileServerTickRate(reloadHandle), 64);

    // 5. Cleanup
    EXPECT_EQ(::ignite::rust::Serial::ReleaseProjectFile(projHandle), IgniteResult_Ok);
    EXPECT_EQ(::ignite::rust::Serial::ReleaseProjectFile(reloadHandle), IgniteResult_Ok);
}
