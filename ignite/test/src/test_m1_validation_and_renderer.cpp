// Copyright (c) 2026 Evangelion Manuhutu

#include <gtest/gtest.h>

#include "ignite/core/path_validator.hpp"
#include "ignite/core/input/input_system.hpp"
#include "ignite/asset/asset_types.hpp"
#include "ignite/asset/asset_importer.hpp"
#include "ignite/scripting/csharp_script.hpp"
#include "ignite/graphics/gi/gi_baker.hpp"
#include "ignite/api/engine_api.h"
#include "ignite/graphics/renderer/iscene_renderer.hpp"
#include "ignite/scene/scene.hpp"
#include "ignite/scene/scene_manager.hpp"
#include "ignite/scene/component.hpp"
#include "ignite/project/project.hpp"

#include <filesystem>
#include <fstream>
#include <string>

namespace
{
    TEST(PathValidatorAndExtensionTests, ProjectNameValidationRules)
    {
        std::string err;
        EXPECT_TRUE(ignite::validation::ValidateProjectName("MyGame", &err));
        EXPECT_TRUE(ignite::validation::ValidateProjectName("Project_01", &err));
        EXPECT_TRUE(ignite::validation::ValidateProjectName("A1", &err));

        EXPECT_FALSE(ignite::validation::ValidateProjectName("", &err));
        EXPECT_FALSE(ignite::validation::ValidateProjectName("a", &err));
        EXPECT_FALSE(ignite::validation::ValidateProjectName("My Game", &err));
        EXPECT_FALSE(ignite::validation::ValidateProjectName("My-Game", &err));
        EXPECT_FALSE(ignite::validation::ValidateProjectName("123Game", &err));
        EXPECT_FALSE(ignite::validation::ValidateProjectName("_Game", &err));
        EXPECT_FALSE(ignite::validation::ValidateProjectName("My$Game", &err));
        EXPECT_FALSE(ignite::validation::ValidateProjectName("foo/bar", &err));
        EXPECT_FALSE(ignite::validation::ValidateProjectName("CON", &err));
        EXPECT_FALSE(ignite::validation::ValidateProjectName("nul", &err));
        EXPECT_FALSE(ignite::validation::ValidateProjectName("com1", &err));
    }

    TEST(PathValidatorAndExtensionTests, ExtensionValidationIsCaseInsensitive)
    {
        EXPECT_TRUE(ignite::validation::HasAllowedExtension("scene.ixscene", { ".ixscene" }));
        EXPECT_TRUE(ignite::validation::HasAllowedExtension("SCENE.IXSCENE", { ".ixscene" }));
        EXPECT_TRUE(ignite::validation::HasAllowedExtension("proj.IxProj", { ".ixproj" }));
        EXPECT_FALSE(ignite::validation::HasAllowedExtension("scene.txt", { ".ixscene" }));
        EXPECT_FALSE(ignite::validation::HasAllowedExtension("no_extension", { ".ixscene" }));

        EXPECT_EQ(ignite::GetAssetTypeFromExtension(".PNG"), ignite::AssetType::Texture);
        EXPECT_EQ(ignite::GetAssetTypeFromExtension(".FBX"), ignite::AssetType::Mesh);
        EXPECT_EQ(ignite::GetAssetTypeFromExtension(".LUA"), ignite::AssetType::LuaScript);
        EXPECT_EQ(ignite::GetAssetTypeFromExtension(".CS"), ignite::AssetType::CSharpScript);
        EXPECT_EQ(ignite::GetAssetTypeFromExtension(".IXSCENE"), ignite::AssetType::Scene);

        const ignite::AssetType createdTypes[] = {
            ignite::AssetType::Material,
            ignite::AssetType::Material2D,
            ignite::AssetType::SpriteSheet,
            ignite::AssetType::Animation2D,
            ignite::AssetType::AnimatorController2D,
            ignite::AssetType::AnimatorController,
            ignite::AssetType::BlendSpace,
            ignite::AssetType::AnimationMontage,
            ignite::AssetType::LocomotionController,
            ignite::AssetType::Terrain,
            ignite::AssetType::Widget,
            ignite::AssetType::Scene,
            ignite::AssetType::LuaScript,
            ignite::AssetType::CSharpScript,
        };
        for (ignite::AssetType type : createdTypes)
        {
            const std::string ext = ignite::GetAssetExtensionFromType(type);
            EXPECT_NE(ext, ".invalid");
            EXPECT_EQ(ignite::GetAssetTypeFromExtension(ext), type) << "Mismatch for extension " << ext;
        }
    }

    TEST(PathValidatorAndExtensionTests, PathContainmentBlocksTraversalAndPrefixAttacks)
    {
        const std::filesystem::path tempBase = std::filesystem::temp_directory_path() / "ignite_m1_contain_test";
        const std::filesystem::path projRoot = tempBase / "Proj";
        const std::filesystem::path siblingPrefix = tempBase / "Proj2";
        const std::filesystem::path child = projRoot / "Assets" / "test.ixmat";
        const std::filesystem::path traversal = projRoot / "Assets" / ".." / ".." / "outside.txt";

        EXPECT_TRUE(ignite::validation::IsPathContainedIn(projRoot, projRoot));
        EXPECT_TRUE(ignite::validation::IsPathContainedIn(child, projRoot));
        EXPECT_FALSE(ignite::validation::IsPathContainedIn(siblingPrefix, projRoot));
        EXPECT_FALSE(ignite::validation::IsPathContainedIn(traversal, projRoot));
    }

    TEST(InputDeltaPreservationTests, FloatDeltaPreservedUntilReset)
    {
        ignite::EditorInputSystem input;
        ignite::InputSystem *prev = ignite::InputSystem::GetActiveSystem();
        ignite::InputSystem::SetActiveSystem(&input);

        input.ResetMouseDelta();
        input.AddMouseDelta(1.25f, -0.75f);
        input.AddMouseDelta(0.5f, 0.25f);

        const glm::vec2 delta = ignite::InputSystem::GetMouseDelta();
        EXPECT_NEAR(delta.x, 1.75f, 1e-5f);
        EXPECT_NEAR(delta.y, -0.5f, 1e-5f);

        input.ResetMouseDelta();
        const glm::vec2 afterReset = ignite::InputSystem::GetMouseDelta();
        EXPECT_FLOAT_EQ(afterReset.x, 0.0f);
        EXPECT_FLOAT_EQ(afterReset.y, 0.0f);

        input.SetMousePosition(10.5f, 20.75f);
        const glm::vec2 fpos = ignite::InputSystem::GetMousePositionFloat();
        EXPECT_NEAR(fpos.x, 10.5f, 1e-5f);
        EXPECT_NEAR(fpos.y, 20.75f, 1e-5f);

        ignite::InputSystem::SetActiveSystem(prev);
    }

    TEST(SceneRenderSettingsIsolationTests, SyncToSceneDoesNotOverwriteBloomAndPropagatesAA)
    {
        ignite::PostProcessing defaultPP{};
        EXPECT_FALSE(defaultPP.enableBloom);

        ignite::SceneRenderSettings settings;
        settings.enableBloom = true;
        settings.sampleMethod = ignite::SampleMethod::TAA;
        settings.taaProperties.blendFactor = 0.25f;
        settings.renderScale = 0.85f;

        ignite::Scene scene(nullptr);
        ignite::Entity camEntity = ignite::SceneManager::CreateCamera(&scene, "Cam");
        auto &cc = camEntity.GetComponent<ignite::CameraComponent>();
        cc.camera.postProcessing.enableBloom = false;
        cc.camera.postProcessing.sampleMethod = ignite::SampleMethod::FXAA;

        settings.SyncToScene(&scene, nullptr);

        EXPECT_FALSE(cc.camera.postProcessing.enableBloom);
        EXPECT_EQ(cc.camera.postProcessing.sampleMethod, ignite::SampleMethod::TAA);
        EXPECT_NEAR(cc.camera.postProcessing.taaProperties.blendFactor, 0.25f, 1e-5f);
        EXPECT_NEAR(cc.camera.postProcessing.renderScale, 0.85f, 1e-5f);
    }

    TEST(PathValidatorAndExtensionTests, ProjectNewRejectsInvalidNamesAndExistingDir)
    {
        const std::filesystem::path tempParent = std::filesystem::temp_directory_path() / "ignite_m1_proj_validation";
        std::error_code ec;
        std::filesystem::remove_all(tempParent, ec);
        std::filesystem::create_directories(tempParent, ec);

        EXPECT_EQ(ignite::Project::New("Bad Name", tempParent), nullptr);
        EXPECT_EQ(ignite::Project::New("Bad-Name", tempParent), nullptr);
        EXPECT_EQ(ignite::Project::New("CON", tempParent), nullptr);

        const std::filesystem::path existing = tempParent / "ExistingProj";
        std::filesystem::create_directories(existing, ec);
        EXPECT_EQ(ignite::Project::New("ExistingProj", tempParent), nullptr);

        ignite::Project::CloseActive();
        std::filesystem::remove_all(tempParent, ec);
    }

    TEST(PathValidatorAndExtensionTests, CSharpScriptImportLoadsSourceAndType)
    {
        const std::filesystem::path tempDir = std::filesystem::temp_directory_path() / "ignite_cs_import_test";
        std::error_code ec;
        std::filesystem::remove_all(tempDir, ec);
        std::filesystem::create_directories(tempDir, ec);

        const std::filesystem::path scriptPath = tempDir / "Game.cs";
        const std::string expectedSource = "namespace TestProj\n{\n    public class Game {}\n}\n";
        {
            std::ofstream out(scriptPath, std::ios::binary | std::ios::trunc);
            ASSERT_TRUE(out.is_open());
            out << expectedSource;
        }

        ignite::AssetMetaData meta;
        meta.filepath = scriptPath;
        meta.type = ignite::AssetType::CSharpScript;

        Ref<ignite::CSharpScript> script =
            ignite::AssetImporter::ImportCSharpScript(ignite::AssetHandle(42), meta, nullptr);
        ASSERT_NE(script, nullptr);
        EXPECT_EQ(script->GetAssetType(), ignite::AssetType::CSharpScript);
        EXPECT_TRUE(script->IsReady());
        EXPECT_FALSE(script->IsDirty());
        EXPECT_NE(script->GetSource().find("public class Game"), std::string::npos);

        std::filesystem::remove_all(tempDir, ec);
    }

    TEST(PathValidatorAndExtensionTests, EngineVersionMacrosAndDefaultValue)
    {
        EXPECT_EQ(IGN_ENGINE_VERSION, 4096u);
        EXPECT_EQ(ignite::version::GetMajor(IGN_ENGINE_VERSION), 0u);
        EXPECT_EQ(ignite::version::GetMinor(IGN_ENGINE_VERSION), 1u);
        EXPECT_EQ(ignite::version::GetPatch(IGN_ENGINE_VERSION), 0u);
        const uint32_t ver = IGN_MAKE_VERSION(1, 2, 345);
        EXPECT_EQ(IGN_VERSION_MAJOR(ver), 1u);
        EXPECT_EQ(IGN_VERSION_MINOR(ver), 2u);
        EXPECT_EQ(IGN_VERSION_PATCH(ver), 345u);
        EXPECT_EQ(ignite::version::GetPatch(ver), 345u);
    }

    TEST(PathValidatorAndExtensionTests, GIBakeHashIsStableAcrossQuatSignAndFloatJitter)
    {
        ignite::Scene sceneA(nullptr);
        ignite::Entity entA = ignite::SceneManager::CreateEmptyEntity(&sceneA, "StaticCube");
        auto &tcA = entA.GetComponent<ignite::TransformComponent>();
        tcA.world.translation = glm::vec3(1.0f, 2.0f, 3.0f);
        tcA.world.rotation = glm::normalize(glm::quat(0.7071068f, 0.0f, 0.7071068f, 0.0f));
        tcA.world.scale = glm::vec3(1.0f);

        const uint64_t hashA = ignite::ComputeSceneBakeHash(&sceneA);

        // Negate quaternion (identical rotation) and inject tiny YAML text roundtrip jitter.
        tcA.world.translation = glm::vec3(1.000001f, 1.999999f, 3.0000004f);
        tcA.world.rotation = -tcA.world.rotation;
        const uint64_t hashB = ignite::ComputeSceneBakeHash(&sceneA);

        EXPECT_NE(hashA, 0u);
        EXPECT_EQ(hashA, hashB);
    }

    TEST(PathValidatorAndExtensionTests, ScriptExposedFieldsParsesLuaDecorators)
    {
        const std::filesystem::path tempDir = std::filesystem::temp_directory_path() / "ignite_m6_lua_fields";
        std::error_code ec;
        std::filesystem::remove_all(tempDir, ec);
        std::filesystem::create_directories(tempDir, ec);

        const std::filesystem::path scriptPath = tempDir / "Mover.lua";
        {
            std::ofstream out(scriptPath, std::ios::binary | std::ios::trunc);
            ASSERT_TRUE(out.is_open());
            out << "local script = {}\n"
                << "script.speed = Ignite.SerializeField(7.5):min(0.0):max(20.0)\n"
                << "return script\n";
        }

        const char *jsonStr = Ignite_Script_GetExposedFieldsJson(scriptPath.string().c_str());
        ASSERT_NE(jsonStr, nullptr);
        const std::string payload(jsonStr);
        EXPECT_NE(payload.find("\"language\":\"Lua\""), std::string::npos);
        EXPECT_NE(payload.find("\"name\":\"speed\""), std::string::npos);
        EXPECT_NE(payload.find("7.5"), std::string::npos);

        std::filesystem::remove_all(tempDir, ec);
    }

    TEST(PathValidatorAndExtensionTests, ProjectSerializeRejectsNonIxprojPath)
    {
        const std::filesystem::path tempDir = std::filesystem::temp_directory_path() / "ignite_proj_ext_guard";
        std::error_code ec;
        std::filesystem::remove_all(tempDir, ec);
        std::filesystem::create_directories(tempDir, ec);

        const std::filesystem::path csprojPath = tempDir / "GuardTest.csproj";
        const std::string sentinel = "<Project Sdk=\"Microsoft.NET.Sdk\"></Project>";
        {
            std::ofstream out(csprojPath, std::ios::binary | std::ios::trunc);
            ASSERT_TRUE(out.is_open());
            out << sentinel;
        }

        ignite::ProjectInfo info;
        info.name = "GuardTest";
        info.rootDirectory = tempDir;
        info.filepath = tempDir / "GuardTest.ixproj";
        info.assetDirectory = "Assets";
        info.scriptsDirectory = "Scripts";
        info.assetRegistryFilepath = "AssetRegistry.ixreg";

        Ref<ignite::Project> proj = ignite::Project::Create(info);
        ASSERT_NE(proj, nullptr);

        // Write sentinel after Project::Create (which generates the initial .slnx/.csproj).
        {
            std::ofstream out(csprojPath, std::ios::binary | std::ios::trunc);
            ASSERT_TRUE(out.is_open());
            out << sentinel;
        }

        EXPECT_FALSE(proj->Serialize(csprojPath));

        std::ifstream in(csprojPath, std::ios::binary);
        std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        EXPECT_EQ(content, sentinel);

        proj.reset();
        ignite::Project::CloseActive();
        std::filesystem::remove_all(tempDir, ec);
    }
}
