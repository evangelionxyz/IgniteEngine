// Copyright (c) 2026 Evangelion Manuhutu

#include <gtest/gtest.h>

#include "shared_test_project.hpp"
#include "ignite/animation/skeletal_animation.hpp"
#include "ignite/animation/skeleton.hpp"
#include "ignite/api/engine_api.h"
#include "ignite/graphics/texture_compressor.hpp"
#include "ignite/scene/prefab.hpp"
#include "ignite/asset/asset.hpp"
#include "ignite/asset/asset_importer.hpp"
#include "ignite/asset/asset_manager.hpp"
#include "ignite/core/application.hpp"
#include "ignite/core/command.hpp"
#include "ignite/core/vfs/vfs.hpp"
#include "ignite/graphics/objects/material.hpp"
#include "ignite/graphics/objects/mesh.hpp"
#include "ignite/graphics/renderer.hpp"
#include "ignite/graphics/texture.hpp"
#include "ignite/graphics/ui/widget_canvas.hpp"
#include "ignite/project/project.hpp"
#include "ignite/scene/component.hpp"
#include "ignite/scene/entity.hpp"
#include "ignite/scene/entity_command_manager.hpp"
#include "ignite/scene/entity_destroy_command.hpp"
#include "ignite/scene/entity_rename_command.hpp"
#include "ignite/scene/entity_reparent_command.hpp"
#include "ignite/scene/scene.hpp"
#include "ignite/scene/scene_manager.hpp"
#include "ignite/core/asset_header.hpp"
#include "ignite/serializer/asset_json_exporter.hpp"
#include "ignite/serializer/scene_serializer.hpp"

#include <nlohmann/json.hpp>
#include <filesystem>
#include <fstream>
#include <string>
#include <unordered_set>
#include <vector>

using namespace ignite;

namespace
{
    Ref<Project> CreateDestructiveTempProject(const std::string &name, std::filesystem::path &outDir)
    {
        outDir = ignite::test::MakeTempDir(name);

        ProjectInfo info{};
        info.name = name;
        info.filepath = outDir / (name + ".ixproj");
        info.rootDirectory = outDir;
        info.assetDirectory = "Assets";
        info.scriptsDirectory = "Scripts";
        info.assetRegistryFilepath = "AssetRegistry.ixreg";
        info.configuration = ProjectConfiguration::Debug;
        info.generateCSharpProject = false;

        Ref<Project> project = Project::Create(info);
        if (project)
        {
            AssetManager::GetInstance()->SetActiveProject(project);
        }
        return project;
    }

    Ref<Project> CreateTempTestProject(const std::string &name, std::filesystem::path &outDir)
    {
        Ref<Project> project = ignite::test::SharedTestProjectManager::EnsureProject(
            ignite::test::AssetAndSceneTestTag::Name,
            ignite::test::AssetAndSceneTestTag::GenerateCSharpProject);
        outDir = ignite::test::SharedTestProjectManager::GetSubdir(
            ignite::test::AssetAndSceneTestTag::Name, name, true);
        if (project)
        {
            AssetManager::GetInstance()->SetActiveProject(project);
        }
        return project;
    }

    void PumpMainThreadAndTextures()
    {
        if (auto *app = Application::GetInstance())
        {
            app->ProcessMainThreadSubmissions();
        }
        Texture::ProcessAsyncUploads(8, 32 * 1024 * 1024);
    }

    void WriteEmbeddedTwoTextureGltf(const std::filesystem::path &gltfPath)
    {
        std::filesystem::create_directories(gltfPath.parent_path());
        std::ofstream out(gltfPath, std::ios::trunc);
        ASSERT_TRUE(out.is_open());

        out << R"JSON({
  "asset": { "version": "2.0" },
  "scene": 0,
  "scenes": [{ "nodes": [0] }],
  "nodes": [{ "mesh": 0, "name": "TriNode" }],
  "meshes": [{
    "name": "TriMesh",
    "primitives": [{
      "attributes": { "POSITION": 0 },
      "indices": 1,
      "material": 0
    }]
  }],
  "materials": [{
    "name": "MatEmbedded",
    "pbrMetallicRoughness": {
      "baseColorTexture": { "index": 0 },
      "metallicFactor": 0.0,
      "roughnessFactor": 0.5
    },
    "normalTexture": { "index": 1 }
  }],
  "textures": [
    { "source": 0 },
    { "source": 1 }
  ],
  "images": [
    { "uri": "data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR4nGP43+DwHwAHAAK/K9fH4gAAAABJRU5ErkJggg==" },
    { "uri": "data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR4nGP43+DwHwAHAAK/K9fH4gAAAABJRU5ErkJggg==" }
  ],
  "buffers": [{
    "uri": "data:application/octet-stream;base64,AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAAAAABAAIA",
    "byteLength": 42
  }],
  "bufferViews": [
    { "buffer": 0, "byteOffset": 0, "byteLength": 36, "target": 34962 },
    { "buffer": 0, "byteOffset": 36, "byteLength": 6, "target": 34963 }
  ],
  "accessors": [
    { "bufferView": 0, "componentType": 5126, "count": 3, "type": "VEC3", "min": [0, 0, 0], "max": [1, 1, 0] },
    { "bufferView": 1, "componentType": 5123, "count": 3, "type": "SCALAR" }
  ]
})JSON";
        out.close();
    }
}

TEST(AssetImporterUniqueNaming, BuildUniqueAssetPathDeduplicatesDiskAndReserved)
{
    const std::filesystem::path dir = ignite::test::SharedTestProjectManager::GetSubdir(
        ignite::test::AssetAndSceneTestTag::Name, "UniquePathTest", true);
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
    std::filesystem::create_directories(dir, ec);

    const std::string matExt = GetAssetExtensionFromType(AssetType::Material);

    const std::filesystem::path p0 = AssetImporter::BuildUniqueAssetPath(dir, "Wood", matExt);
    EXPECT_EQ(p0.filename().string(), "Wood" + matExt);
    std::ofstream(p0) << "{}";

    const std::filesystem::path p1 = AssetImporter::BuildUniqueAssetPath(dir, "Wood", matExt);
    EXPECT_EQ(p1.filename().string(), "Wood_1" + matExt);
    std::ofstream(p1) << "{}";

    const std::filesystem::path p2 = AssetImporter::BuildUniqueAssetPath(dir, "Wood", matExt);
    EXPECT_EQ(p2.filename().string(), "Wood_2" + matExt);

    // When checkExisting == false (hot-reload mode), disk files are allowed to be overwritten in place,
    // while reservedLowerPaths still prevents intra-import collisions.
    std::unordered_set<std::string> reserved;
    const std::filesystem::path hot0 = AssetImporter::BuildUniqueAssetPath(dir, "Wood", matExt, nullptr, &reserved, false);
    const std::filesystem::path hot1 = AssetImporter::BuildUniqueAssetPath(dir, "Wood", matExt, nullptr, &reserved, false);
    EXPECT_EQ(hot0.filename().string(), "Wood" + matExt);
    EXPECT_EQ(hot1.filename().string(), "Wood_1" + matExt);
}

TEST(AssetImporterUniqueNaming, EmbeddedGltfTexturesUseMeshStemAndMaterialTypeWithoutOverwriting)
{
    Application::GetCommandManager()->ClearAll();

    std::filesystem::path projectDir;
    Ref<Project> project = CreateTempTestProject("EmbeddedGltfUnique", projectDir);
    ASSERT_NE(project, nullptr);

    AssetManager *am = AssetManager::GetInstance();
    ASSERT_NE(am, nullptr);

    const std::filesystem::path sourceGltf = projectDir / "ExternalSources" / "TestBox.gltf";
    WriteEmbeddedTwoTextureGltf(sourceGltf);

    const std::filesystem::path targetDir = project->GetAssetDirectory() / "Meshes";
    std::error_code ec;
    std::filesystem::remove_all(targetDir, ec);
    std::filesystem::create_directories(targetDir, ec);

    const std::string meshExt = GetAssetExtensionFromType(AssetType::StaticMesh);
    const std::string matExt = GetAssetExtensionFromType(AssetType::Material);

    // Import #1
    StaticMeshImportPayload payload1{};
    payload1.targetDirectory = targetDir;
    payload1.importMaterials = true;
    payload1.forceRebuild = true;
    payload1.overwriteExisting = false;

    const AssetHandle handle1 = AssetHandle();
    AssetMetaData meta1{ sourceGltf, AssetType::StaticMesh };
    Ref<StaticMesh> mesh1 = AssetImporter::ImportStaticMesh(handle1, meta1, am, payload1);
    PumpMainThreadAndTextures();
    ASSERT_NE(mesh1, nullptr);

    const std::filesystem::path expectedMesh1 = targetDir / ("TestBox" + meshExt);
    const std::filesystem::path expectedMat1 = targetDir / ("MatEmbedded" + matExt);
    const std::filesystem::path expectedBaseTex1 = targetDir / "TestBox_BaseColor_texture.ixtex";
    const std::filesystem::path expectedNormalTex1 = targetDir / "TestBox_Normal_texture.ixtex";

    EXPECT_TRUE(std::filesystem::exists(expectedMesh1));
    EXPECT_TRUE(std::filesystem::exists(expectedMat1));
    EXPECT_TRUE(std::filesystem::exists(expectedBaseTex1));
    EXPECT_TRUE(std::filesystem::exists(expectedNormalTex1));

    // Import #2 into the SAME directory without overwrite: must produce unique _1 names!
    StaticMeshImportPayload payload2{};
    payload2.targetDirectory = targetDir;
    payload2.importMaterials = true;
    payload2.forceRebuild = true;
    payload2.overwriteExisting = false;

    const AssetHandle handle2 = AssetHandle();
    AssetMetaData meta2{ sourceGltf, AssetType::StaticMesh };
    Ref<StaticMesh> mesh2 = AssetImporter::ImportStaticMesh(handle2, meta2, am, payload2);
    PumpMainThreadAndTextures();
    ASSERT_NE(mesh2, nullptr);
    EXPECT_NE(mesh1->handle, mesh2->handle);

    const std::filesystem::path expectedMesh2 = targetDir / ("TestBox_1" + meshExt);
    const std::filesystem::path expectedMat2 = targetDir / ("MatEmbedded_1" + matExt);
    const std::filesystem::path expectedBaseTex2 = targetDir / "TestBox_BaseColor_texture_1.ixtex";
    const std::filesystem::path expectedNormalTex2 = targetDir / "TestBox_Normal_texture_1.ixtex";

    EXPECT_TRUE(std::filesystem::exists(expectedMesh2));
    EXPECT_TRUE(std::filesystem::exists(expectedMat2));
    EXPECT_TRUE(std::filesystem::exists(expectedBaseTex2));
    EXPECT_TRUE(std::filesystem::exists(expectedNormalTex2));

    // Import #3 (hot-reload overwrite of handle1): must update in-place without creating _2 files!
    StaticMeshImportPayload payloadOverwrite{};
    payloadOverwrite.targetDirectory = targetDir;
    payloadOverwrite.importMaterials = true;
    payloadOverwrite.forceRebuild = true;
    payloadOverwrite.overwriteExisting = true;
    payloadOverwrite.outputMeshPath = expectedMesh1;

    Ref<StaticMesh> reloaded = AssetImporter::ImportStaticMesh(handle1, meta1, am, payloadOverwrite);
    PumpMainThreadAndTextures();
    ASSERT_NE(reloaded, nullptr);
    EXPECT_FALSE(std::filesystem::exists(targetDir / ("TestBox_2" + meshExt)));
    EXPECT_FALSE(std::filesystem::exists(targetDir / "TestBox_BaseColor_texture_2.ixtex"));

    Application::GetCommandManager()->ClearAll();
    mesh1.reset();
    mesh2.reset();
    reloaded.reset();
    Project::CloseActive();
    project.reset();
}

TEST(AssetRegistryPersistence, MoveAndCopyHandlesSurviveProjectReload)
{
    std::filesystem::path projectDir;
    Ref<Project> project = CreateDestructiveTempProject("AssetRegistryMoveCopy", projectDir);
    ASSERT_NE(project, nullptr);
    Project::SetActive(project);

    AssetManager *am = AssetManager::GetInstance();
    ASSERT_NE(am, nullptr);

    const std::filesystem::path assetsDir = project->GetAssetDirectory();
    const std::filesystem::path sourceDir = assetsDir / "Source";
    const std::filesystem::path movedDir = assetsDir / "Moved";
    const std::filesystem::path copiedDir = assetsDir / "Copied";
    std::filesystem::create_directories(sourceDir);
    std::filesystem::create_directories(movedDir);
    std::filesystem::create_directories(copiedDir);

    const std::filesystem::path sourcePath = sourceDir / "Attached.lua";
    std::ofstream(sourcePath) << "-- registry move/copy round-trip test\nreturn {}\n";

    const AssetHandle sourceHandle;
    AssetMetaData sourceMetadata;
    sourceMetadata.filepath = project->GetProjectRelativeFilepath(sourcePath);
    sourceMetadata.type = AssetType::LuaScript;
    am->AssignMetaData(sourceHandle, sourceMetadata);

    const std::string movedDirString = movedDir.string();
    ASSERT_TRUE(Ignite_Asset_Move(static_cast<uint64_t>(sourceHandle), movedDirString.c_str()));
    const std::filesystem::path movedPath = movedDir / sourcePath.filename();
    EXPECT_EQ(am->GetMetaData(sourceHandle).filepath, project->GetProjectRelativeFilepath(movedPath));

    const uint64_t copiedRawHandle = Ignite_Asset_Duplicate(static_cast<uint64_t>(sourceHandle));
    ASSERT_NE(copiedRawHandle, 0u);
    const AssetHandle copiedHandle(copiedRawHandle);
    ASSERT_NE(copiedHandle, sourceHandle);
    const std::filesystem::path copiedSourcePath = project->GetProjectFilepath(am->GetMetaData(copiedHandle).filepath);
    ASSERT_TRUE(std::filesystem::exists(copiedSourcePath));

    const std::string copiedDirString = copiedDir.string();
    ASSERT_TRUE(Ignite_Asset_Move(copiedRawHandle, copiedDirString.c_str()));
    const std::filesystem::path copiedPath = copiedDir / copiedSourcePath.filename();
    EXPECT_EQ(am->GetMetaData(copiedHandle).filepath, project->GetProjectRelativeFilepath(copiedPath));

    const std::filesystem::path projectFile = project->GetFilepath();
    ASSERT_TRUE(Project::SaveActive());
    Project::CloseActive();
    project.reset();

    Ref<Project> reloaded = Project::Open(projectFile);
    ASSERT_NE(reloaded, nullptr);
    am = AssetManager::GetInstance();
    ASSERT_NE(am, nullptr);
    EXPECT_TRUE(am->IsAssetHandleValid(sourceHandle));
    EXPECT_TRUE(am->IsAssetHandleValid(copiedHandle));
    EXPECT_EQ(am->GetMetaData(sourceHandle).filepath, reloaded->GetProjectRelativeFilepath(movedPath));
    EXPECT_EQ(am->GetMetaData(copiedHandle).filepath, reloaded->GetProjectRelativeFilepath(copiedPath));

    Project::CloseActive();
    reloaded.reset();
}

TEST(AssetRegistryPersistence, ValidationPrunesStalePathsAndRegistersDiscoveredAssets)
{
    std::filesystem::path projectDir;
    Ref<Project> project = CreateDestructiveTempProject("AssetRegistryValidation", projectDir);
    ASSERT_NE(project, nullptr);
    Project::SetActive(project);

    AssetManager *am = AssetManager::GetInstance();
    ASSERT_NE(am, nullptr);

    const std::filesystem::path assetsDir = project->GetAssetDirectory();
    const std::filesystem::path modelsDir = assetsDir / "Models";
    const std::filesystem::path ignoredBinDir = projectDir / "Bin";
    std::filesystem::create_directories(modelsDir);
    std::filesystem::create_directories(ignoredBinDir);

    const std::filesystem::path discoveredPath = modelsDir / "Y Bot.skmesh";
    const std::filesystem::path sidecarPath = discoveredPath.string() + ".meta";
    const std::filesystem::path ignoredPath = ignoredBinDir / "Ignored.skmesh";
    std::ofstream(discoveredPath, std::ios::binary) << "skeletal mesh fixture";
    std::ofstream(sidecarPath) << "{}";
    std::ofstream(ignoredPath, std::ios::binary) << "build output";

    const AssetHandle staleHandle;
    AssetMetaData staleMetadata;
    staleMetadata.filepath = "Assets/Deleted/Ghost.skmesh";
    staleMetadata.type = AssetType::SkeletalMesh;
    am->AssignMetaData(staleHandle, staleMetadata);

    const AssetHandle existingHandle;
    const std::filesystem::path existingPath = modelsDir / "Keep.skmesh";
    std::ofstream(existingPath, std::ios::binary) << "registered skeletal mesh";
    AssetMetaData existingMetadata;
    existingMetadata.filepath = project->GetProjectRelativeFilepath(existingPath);
    existingMetadata.type = AssetType::SkeletalMesh;
    am->AssignMetaData(existingHandle, existingMetadata);

    const std::filesystem::path projectFile = project->GetInfo().filepath;
    ASSERT_TRUE(project->Serialize(projectFile));
    Project::CloseActive();
    project.reset();
    project = Project::Open(projectFile);
    ASSERT_NE(project, nullptr);
    am = AssetManager::GetInstance();

    EXPECT_FALSE(am->IsAssetHandleValid(staleHandle));
    EXPECT_EQ(am->GetAssetHandle(existingMetadata.filepath), existingHandle);

    const AssetHandle discoveredHandle = am->GetAssetHandle(project->GetProjectRelativeFilepath(discoveredPath));
    ASSERT_NE(discoveredHandle, AssetHandle(0));
    EXPECT_NE(discoveredHandle, staleHandle);
    EXPECT_EQ(am->GetMetaData(discoveredHandle).filepath, project->GetProjectRelativeFilepath(discoveredPath));
    EXPECT_EQ(am->GetMetaData(discoveredHandle).type, AssetType::SkeletalMesh);
    EXPECT_EQ(am->GetAssetHandle(project->GetProjectRelativeFilepath(ignoredPath)), AssetHandle(0));
    EXPECT_EQ(am->GetAssetHandle(project->GetProjectRelativeFilepath(sidecarPath)), AssetHandle(0));

    // Revalidation keeps UUIDs for paths that are already registered.
    project->ValidateAssetRegistry();
    EXPECT_EQ(am->GetAssetHandle(project->GetProjectRelativeFilepath(discoveredPath)), discoveredHandle);

    const std::filesystem::path registryPath = projectDir / "AssetRegistry.ixreg";
    EXPECT_TRUE(IsIgniteBinaryFile(registryPath));
    std::string registryContents;
    std::string exportErr;
    ASSERT_TRUE(AssetJsonExporter::ExportToJson(registryPath, registryContents, &exportErr)) << exportErr;
    EXPECT_NE(registryContents.find("Assets/Models/Y Bot.skmesh"), std::string::npos);
    EXPECT_EQ(registryContents.find("Assets/Deleted/Ghost.skmesh"), std::string::npos);

    std::filesystem::remove(discoveredPath);
    project->ValidateAssetRegistry();
    EXPECT_FALSE(am->IsAssetHandleValid(discoveredHandle));
    EXPECT_EQ(am->GetAssetHandle(project->GetProjectRelativeFilepath(discoveredPath)), AssetHandle(0));

    Project::CloseActive();
    project.reset();
}

TEST(SceneHierarchy, ReorderFolderUndoAndSerializationRoundTrip)
{
    Application::GetCommandManager()->ClearAll();

    std::filesystem::path projectDir;
    Ref<Project> project = CreateTempTestProject("SceneHierarchyTest", projectDir);
    ASSERT_NE(project, nullptr);

    Ref<Scene> scene = Scene::Create(project.get());
    ASSERT_NE(scene, nullptr);

    Entity eA = SceneManager::CreateEmptyEntity(scene.get(), "Alpha");
    Entity eB = SceneManager::CreateEmptyEntity(scene.get(), "Beta");
    Entity eC = SceneManager::CreateEmptyEntity(scene.get(), "Charlie");
    Entity folder = SceneManager::CreateFolder(scene.get(), "Environment");
    ASSERT_TRUE(folder.GetComponent<IDComponent>().IsInType(EntityType_Folder));

    const ignite::UUID uA = eA.GetUUID();
    const ignite::UUID uB = eB.GetUUID();
    const ignite::UUID uC = eC.GetUUID();
    const ignite::UUID uF = folder.GetUUID();

    ASSERT_EQ(scene->rootEntityOrder, (std::vector<ignite::UUID>{ uA, uB, uC, uF }));

    // Reorder C Above A -> [C, A, B, F]
    EXPECT_TRUE(SceneManager::ReorderRelativeTo(scene.get(), uC, uA, HierarchyDropPosition::Above));
    EXPECT_EQ(scene->rootEntityOrder, (std::vector<ignite::UUID>{ uC, uA, uB, uF }));

    // Reparent A Inside Folder -> [C, B, F], F.children = [A]
    EXPECT_TRUE(SceneManager::ReorderRelativeTo(scene.get(), uA, uF, HierarchyDropPosition::Inside));
    EXPECT_EQ(scene->rootEntityOrder, (std::vector<ignite::UUID>{ uC, uB, uF }));
    EXPECT_EQ(folder.GetComponent<IDComponent>().children, (std::vector<ignite::UUID>{ uA }));
    EXPECT_EQ(eA.GetParentUUID(), uF);

    // Move B Above A (so inside Folder, before A) -> [C, F], F.children = [B, A]
    {
        const ignite::UUID oldParent = eB.GetParentUUID();
        const size_t oldIdx = SceneManager::GetSiblingIndex(scene.get(), uB);
        EXPECT_TRUE(SceneManager::ReorderRelativeTo(scene.get(), uB, uA, HierarchyDropPosition::Above));
        const ignite::UUID newParent = eB.GetParentUUID();
        const size_t newIdx = SceneManager::GetSiblingIndex(scene.get(), uB);

        EXPECT_EQ(scene->rootEntityOrder, (std::vector<ignite::UUID>{ uC, uF }));
        EXPECT_EQ(folder.GetComponent<IDComponent>().children, (std::vector<ignite::UUID>{ uB, uA }));

        // Verify EntityHierarchyMoveCommand Undo & Redo
        EntityHierarchyMoveCommand moveCmd(scene.get(), { { uB, oldParent, oldIdx, newParent, newIdx } });
        moveCmd.Undo();
        EXPECT_EQ(scene->rootEntityOrder, (std::vector<ignite::UUID>{ uC, uB, uF }));
        EXPECT_EQ(folder.GetComponent<IDComponent>().children, (std::vector<ignite::UUID>{ uA }));
        moveCmd.Execute();
        EXPECT_EQ(scene->rootEntityOrder, (std::vector<ignite::UUID>{ uC, uF }));
        EXPECT_EQ(folder.GetComponent<IDComponent>().children, (std::vector<ignite::UUID>{ uB, uA }));
    }

    // Reject self-parenting and cycles through a descendant.
    EXPECT_FALSE(SceneManager::MoveEntity(scene.get(), uA, uA));
    EXPECT_FALSE(SceneManager::MoveEntity(scene.get(), uF, uA));

    // Serialize & Deserialize round-trip preserves exact Folder flag, root order, and child order
    const std::filesystem::path scenePath = project->GetAssetDirectory() / "HierarchyTest.ixscene";
    SceneSerializer serializer(scene, project.get());
    ASSERT_TRUE(serializer.Serialize(scenePath));

    Ref<Scene> loaded = SceneSerializer::Deserialize(scenePath, project.get());
    ASSERT_NE(loaded, nullptr);
    EXPECT_EQ(loaded->rootEntityOrder, (std::vector<ignite::UUID>{ uC, uF }));

    Entity loadedFolder = SceneManager::GetEntity(loaded.get(), uF);
    ASSERT_TRUE(loadedFolder.IsValid());
    EXPECT_TRUE(loadedFolder.GetComponent<IDComponent>().IsInType(EntityType_Folder));
    EXPECT_EQ(loadedFolder.GetComponent<IDComponent>().children, (std::vector<ignite::UUID>{ uB, uA }));

    Application::GetCommandManager()->ClearAll();
    loaded.reset();
    scene.reset();
    Project::CloseActive();
    project.reset();
}

TEST(SceneDuplication, UniqueNamesAndSingleUndoForSubtree)
{
    Application::GetCommandManager()->ClearAll();

    std::filesystem::path projectDir;
    Ref<Project> project = CreateTempTestProject("SceneDuplicationTest", projectDir);
    ASSERT_NE(project, nullptr);

    Ref<Scene> scene = Scene::Create(project.get());
    ASSERT_NE(scene, nullptr);

    Entity cube = SceneManager::CreatePrimitive(scene.get(), EMeshType::CUBE, "Cube");
    Entity child = SceneManager::CreatePrimitive(scene.get(), EMeshType::SPHERE, "ChildMesh");
    SceneManager::MoveEntity(scene.get(), child.GetUUID(), cube.GetUUID());

    // Clear initial creation commands to isolate Duplicate undo test
    Application::GetCommandManager()->ClearSceneHistory();

    Entity dup1 = SceneManager::DuplicateEntity(scene.get(), cube, true, true);
    ASSERT_TRUE(dup1.IsValid());
    EXPECT_EQ(dup1.GetName(), "Cube (1)");
    ASSERT_EQ(dup1.GetComponent<IDComponent>().children.size(), 1u);
    Entity dup1Child = SceneManager::GetEntity(scene.get(), dup1.GetComponent<IDComponent>().children[0]);
    ASSERT_TRUE(dup1Child.IsValid());
    EXPECT_EQ(dup1Child.GetName(), "ChildMesh");
    EXPECT_NE(dup1Child.GetUUID(), child.GetUUID());

    // Duplicating "Cube (1)" must yield "Cube (2)", not "Cube (1) (1)"
    Entity dup2 = SceneManager::DuplicateEntity(scene.get(), dup1, true, true);
    ASSERT_TRUE(dup2.IsValid());
    EXPECT_EQ(dup2.GetName(), "Cube (2)");

    // Expected root order: Cube, Cube (1), Cube (2)
    EXPECT_EQ(scene->rootEntityOrder, (std::vector<ignite::UUID>{ cube.GetUUID(), dup1.GetUUID(), dup2.GetUUID() }));

    // One Undo must destroy dup2 AND its child cleanly
    const ignite::UUID dup2UUID = dup2.GetUUID();
    const ignite::UUID dup2ChildUUID = dup2.GetComponent<IDComponent>().children[0];
    EXPECT_TRUE(Application::GetCommandManager()->Undo());
    EXPECT_FALSE(SceneManager::GetEntity(scene.get(), dup2UUID).IsValid());
    EXPECT_FALSE(SceneManager::GetEntity(scene.get(), dup2ChildUUID).IsValid());
    EXPECT_EQ(scene->rootEntityOrder, (std::vector<ignite::UUID>{ cube.GetUUID(), dup1.GetUUID() }));

    // One Redo restores dup2 AND its child + StaticMeshComponent
    EXPECT_TRUE(Application::GetCommandManager()->Redo());
    Entity restoredDup2 = SceneManager::GetEntity(scene.get(), dup2UUID);
    ASSERT_TRUE(restoredDup2.IsValid());
    EXPECT_TRUE(restoredDup2.HasComponent<StaticMeshComponent>());
    Entity restoredDup2Child = SceneManager::GetEntity(scene.get(), dup2ChildUUID);
    ASSERT_TRUE(restoredDup2Child.IsValid());
    EXPECT_TRUE(restoredDup2Child.HasComponent<StaticMeshComponent>());

    Application::GetCommandManager()->ClearAll();
    scene.reset();
    Project::CloseActive();
    project.reset();
}

TEST(SceneDuplication, BatchDuplicateReparentAndDeleteUseSingleUndoableOperations)
{
    Application::GetCommandManager()->ClearAll();

    std::filesystem::path projectDir;
    Ref<Project> project = CreateTempTestProject("SceneBatchUndoTest", projectDir);
    ASSERT_NE(project, nullptr);

    Ref<Scene> scene = Scene::Create(project.get());
    ASSERT_NE(scene, nullptr);
    Project::SetActive(project);
    project->SetActiveScene(scene);

    Entity first = SceneManager::CreateEmptyEntity(scene.get(), "First");
    Entity firstChild = SceneManager::CreateEmptyEntity(scene.get(), "FirstChild");
    ASSERT_TRUE(SceneManager::MoveEntity(scene.get(), firstChild.GetUUID(), first.GetUUID()));
    Entity second = SceneManager::CreateEmptyEntity(scene.get(), "Second");
    Entity destination = SceneManager::CreateFolder(scene.get(), "Destination");

    const ignite::UUID firstId = first.GetUUID();
    const ignite::UUID childId = firstChild.GetUUID();
    const ignite::UUID secondId = second.GetUUID();
    const ignite::UUID destinationId = destination.GetUUID();
    const uint64_t selected[] = {
        static_cast<uint64_t>(firstId),
        static_cast<uint64_t>(childId),
        static_cast<uint64_t>(secondId),
    };
    Application::GetCommandManager()->ClearSceneHistory();

    // A selected ancestor and child produce only one cloned subtree, with new UUIDs.
    uint64_t copies[3]{};
    ASSERT_EQ(Ignite_Entity_DuplicateBatch(selected, 3, copies, 3), 2u);
    ASSERT_NE(copies[0], 0u);
    ASSERT_NE(copies[1], 0u);
    EXPECT_NE(copies[0], static_cast<uint64_t>(firstId));
    EXPECT_NE(copies[1], static_cast<uint64_t>(secondId));
    Entity firstCopy = SceneManager::GetEntity(scene.get(), ignite::UUID(copies[0]));
    ASSERT_TRUE(firstCopy.IsValid());
    ASSERT_EQ(firstCopy.GetComponent<IDComponent>().children.size(), 1u);
    const ignite::UUID firstCopyChildId = firstCopy.GetComponent<IDComponent>().children.front();
    EXPECT_NE(firstCopyChildId, childId);
    EXPECT_EQ(Application::GetCommandManager()->GetSceneHistory().GetUndoCount(), 1u);
    EXPECT_TRUE(Application::GetCommandManager()->Undo());
    EXPECT_FALSE(SceneManager::GetEntity(scene.get(), ignite::UUID(copies[0])).IsValid());
    EXPECT_FALSE(SceneManager::GetEntity(scene.get(), ignite::UUID(firstCopyChildId)).IsValid());
    EXPECT_FALSE(SceneManager::GetEntity(scene.get(), ignite::UUID(copies[1])).IsValid());
    EXPECT_TRUE(Application::GetCommandManager()->Redo());
    EXPECT_TRUE(SceneManager::GetEntity(scene.get(), ignite::UUID(copies[0])).IsValid());
    EXPECT_TRUE(SceneManager::GetEntity(scene.get(), ignite::UUID(firstCopyChildId)).IsValid());
    EXPECT_TRUE(SceneManager::GetEntity(scene.get(), ignite::UUID(copies[1])).IsValid());

    // Batch reparent filters the selected child and rejects self/descendant cycles.
    ASSERT_TRUE(Ignite_Scene_ReorderBatchRelativeTo(
        selected, 3, static_cast<uint64_t>(destinationId), static_cast<int>(HierarchyDropPosition::Inside)));
    EXPECT_EQ(destination.GetComponent<IDComponent>().children,
        (std::vector<ignite::UUID>{ firstId, secondId }));
    EXPECT_EQ(first.GetParentUUID(), destinationId);
    EXPECT_EQ(firstChild.GetParentUUID(), firstId);
    const uint64_t self[] = { static_cast<uint64_t>(firstId) };
    EXPECT_FALSE(Ignite_Scene_ReorderBatchRelativeTo(
        self, 1, static_cast<uint64_t>(firstId), static_cast<int>(HierarchyDropPosition::Inside)));
    const uint64_t cycle[] = { static_cast<uint64_t>(destinationId) };
    EXPECT_FALSE(Ignite_Scene_ReorderBatchRelativeTo(
        cycle, 1, static_cast<uint64_t>(firstId), static_cast<int>(HierarchyDropPosition::Inside)));
    EXPECT_EQ(Application::GetCommandManager()->GetSceneHistory().GetUndoCount(), 2u);
    EXPECT_TRUE(Application::GetCommandManager()->Undo());
    EXPECT_EQ(first.GetParentUUID(), ignite::UUID(0));
    EXPECT_EQ(second.GetParentUUID(), ignite::UUID(0));
    EXPECT_TRUE(Application::GetCommandManager()->Redo());
    EXPECT_EQ(first.GetParentUUID(), destinationId);
    EXPECT_EQ(second.GetParentUUID(), destinationId);

    // Parent+child selections delete the subtree once and restore it with one undo.
    EXPECT_TRUE(Ignite_Entity_DeleteBatch(selected, 3));
    EXPECT_FALSE(SceneManager::GetEntity(scene.get(), firstId).IsValid());
    EXPECT_FALSE(SceneManager::GetEntity(scene.get(), childId).IsValid());
    EXPECT_FALSE(SceneManager::GetEntity(scene.get(), secondId).IsValid());
    EXPECT_EQ(Application::GetCommandManager()->GetSceneHistory().GetUndoCount(), 3u);
    EXPECT_TRUE(Application::GetCommandManager()->Undo());
    EXPECT_TRUE(SceneManager::GetEntity(scene.get(), firstId).IsValid());
    EXPECT_TRUE(SceneManager::GetEntity(scene.get(), childId).IsValid());
    EXPECT_TRUE(SceneManager::GetEntity(scene.get(), secondId).IsValid());
    EXPECT_TRUE(Application::GetCommandManager()->Redo());
    EXPECT_FALSE(SceneManager::GetEntity(scene.get(), firstId).IsValid());
    EXPECT_FALSE(SceneManager::GetEntity(scene.get(), childId).IsValid());
    EXPECT_FALSE(SceneManager::GetEntity(scene.get(), secondId).IsValid());

    Application::GetCommandManager()->ClearAll();
    scene.reset();
    Project::CloseActive();
    project.reset();
}

TEST(UndoRedoSystem, HistoryLimitMemoryEstimateTransactionsAndFullEntityRestore)
{
    // 1. History default 200, trimming & memory estimation
    CommandHistory history;
    EXPECT_EQ(history.GetMaxHistory(), 200u);

    int counter = 0;
    for (int i = 0; i < 215; ++i)
    {
        history.ExecuteCommand(CreateScope<LambdaCommand>(
            "Step",
            [&counter]() { ++counter; },
            [&counter]() { --counter; },
            128));
    }
    EXPECT_EQ(counter, 215);
    EXPECT_EQ(history.GetUndoCount(), 200u);
    EXPECT_GT(history.GetEstimatedMemoryUsage(), 200u * 128u);

    history.SetMaxHistory(50);
    EXPECT_EQ(history.GetUndoCount(), 50u);

    // 2. ScopedCommandTransaction groups commands into 1 undo step and reverts in reverse
    std::filesystem::path projectDir;
    Ref<Project> project = CreateTempTestProject("UndoSystemTest", projectDir);
    ASSERT_NE(project, nullptr);

    Application::GetCommandManager()->ClearAll();
    std::vector<std::string> ops;
    {
        ScopedCommandTransaction tx("Batch Op");
        CommandManager::ExecuteCommand(CreateScope<LambdaCommand>(
            "A", [&ops]() { ops.push_back("doA"); }, [&ops]() { ops.push_back("undoA"); }));
        CommandManager::ExecuteCommand(CreateScope<LambdaCommand>(
            "B", [&ops]() { ops.push_back("doB"); }, [&ops]() { ops.push_back("undoB"); }));
    }
    EXPECT_EQ(ops, (std::vector<std::string>{ "doA", "doB" }));
    EXPECT_EQ(Application::GetCommandManager()->GetSceneHistory().GetUndoCount(), 1u);
    EXPECT_TRUE(Application::GetCommandManager()->Undo());
    EXPECT_EQ(ops, (std::vector<std::string>{ "doA", "doB", "undoB", "undoA" }));
    EXPECT_TRUE(Application::GetCommandManager()->Redo());
    EXPECT_EQ(ops, (std::vector<std::string>{ "doA", "doB", "undoB", "undoA", "doA", "doB" }));

    // 3. EntityDestroyCommand full-component + subtree + sibling order restore
    Application::GetCommandManager()->ClearSceneHistory();
    Ref<Scene> scene = Scene::Create(project.get());
    Entity anchor = SceneManager::CreateEmptyEntity(scene.get(), "Anchor");
    Entity target = SceneManager::CreatePrimitive(scene.get(), EMeshType::CUBE, "RichEntity");
    auto &ptLight = target.AddComponent<PointLightComponent>();
    ptLight.intensity = 7.5f;
    ptLight.range = 22.0f;
    Entity camChild = SceneManager::CreateCamera(scene.get(), "CamChild");
    SceneManager::MoveEntity(scene.get(), camChild.GetUUID(), target.GetUUID());
    Entity tail = SceneManager::CreateEmptyEntity(scene.get(), "Tail");

    const ignite::UUID targetUUID = target.GetUUID();
    const ignite::UUID camChildUUID = camChild.GetUUID();

    Application::GetCommandManager()->ClearSceneHistory();
    CommandManager::ExecuteCommand(CreateScope<EntityDestroyCommand>(scene.get(), target));

    EXPECT_FALSE(SceneManager::GetEntity(scene.get(), targetUUID).IsValid());
    EXPECT_FALSE(SceneManager::GetEntity(scene.get(), camChildUUID).IsValid());
    EXPECT_EQ(scene->rootEntityOrder, (std::vector<ignite::UUID>{ anchor.GetUUID(), tail.GetUUID() }));

    EXPECT_TRUE(Application::GetCommandManager()->Undo());
    EXPECT_EQ(scene->rootEntityOrder, (std::vector<ignite::UUID>{ anchor.GetUUID(), targetUUID, tail.GetUUID() }));

    Entity restoredTarget = SceneManager::GetEntity(scene.get(), targetUUID);
    ASSERT_TRUE(restoredTarget.IsValid());
    EXPECT_TRUE(restoredTarget.HasComponent<StaticMeshComponent>());
    ASSERT_TRUE(restoredTarget.HasComponent<PointLightComponent>());
    EXPECT_FLOAT_EQ(restoredTarget.GetComponent<PointLightComponent>().intensity, 7.5f);
    EXPECT_FLOAT_EQ(restoredTarget.GetComponent<PointLightComponent>().range, 22.0f);

    Entity restoredChild = SceneManager::GetEntity(scene.get(), camChildUUID);
    ASSERT_TRUE(restoredChild.IsValid());
    EXPECT_TRUE(restoredChild.HasComponent<CameraComponent>());
    EXPECT_EQ(restoredChild.GetParentUUID(), targetUUID);

    // 4. Project EditorSettings serialization round-trip
    project->GetInfo().editorSettings.undoHistoryLimit = 350;
    project->GetInfo().editorSettings.recordSelectionUndo = false;
    ASSERT_TRUE(project->Serialize(project->GetFilepath()));

    Ref<Project> reopened = Project::Open(project->GetFilepath());
    ASSERT_NE(reopened, nullptr);
    EXPECT_EQ(reopened->GetInfo().editorSettings.undoHistoryLimit, 350u);
    EXPECT_FALSE(reopened->GetInfo().editorSettings.recordSelectionUndo);

    Application::GetCommandManager()->ClearAll();
    scene.reset();
    Project::CloseActive();
    reopened.reset();
    project.reset();
}

TEST(WidgetCanvasUndo, DeterministicStringRoundTrip)
{
    Ref<WidgetCanvas> canvas = CreateRef<WidgetCanvas>(nullptr);
    canvas->SetName("MainHUD");
    canvas->SetScaleMode(WidgetScaleMode::ScaleToReferenceResolution);
    canvas->SetReferenceResolution({ 1280, 720 });
    canvas->SetRmlSource("<rml><body><button id=\"start_btn\">Start</button></body></rml>");
    canvas->SetRmlStyleSheet("#start_btn { color: #ffffff; }");

    const std::string snapBefore = canvas->SerializeToString();
    ASSERT_FALSE(snapBefore.empty());

    // Mutate canvas
    canvas->SetScaleMode(WidgetScaleMode::ConstantPixelSize);
    canvas->SetReferenceResolution({ 1920, 1080 });
    canvas->SetRmlSource("<rml><body><button id=\"resume_btn\">Resume</button></body></rml>");
    canvas->GetChildWidgets().push_back({ AssetHandle(999ULL), true, false });
    const std::string snapAfter = canvas->SerializeToString();
    EXPECT_NE(snapBefore, snapAfter);

    // Restore snapBefore (Undo)
    ASSERT_TRUE(canvas->DeserializeFromString(snapBefore));
    EXPECT_EQ(canvas->GetScaleMode(), WidgetScaleMode::ScaleToReferenceResolution);
    EXPECT_EQ(canvas->GetReferenceResolution(), glm::uvec2(1280, 720));
    EXPECT_TRUE(canvas->GetChildWidgets().empty());
    EXPECT_TRUE(canvas->HasRmlElementId("start_btn"));

    // Restore snapAfter (Redo)
    ASSERT_TRUE(canvas->DeserializeFromString(snapAfter));
    EXPECT_EQ(canvas->GetScaleMode(), WidgetScaleMode::ConstantPixelSize);
    EXPECT_EQ(canvas->GetReferenceResolution(), glm::uvec2(1920, 1080));
    EXPECT_EQ(canvas->GetChildWidgets().size(), 1u);
    EXPECT_TRUE(canvas->HasRmlElementId("resume_btn"));
}

TEST(AssetImporterUniqueNaming, BatchImportSessionCollisionPolicies)
{
    Application::GetCommandManager()->ClearAll();

    std::filesystem::path projectDir;
    Ref<Project> project = CreateTempTestProject("BatchSessionPolicies", projectDir);
    ASSERT_NE(project, nullptr);

    AssetManager *am = AssetManager::GetInstance();
    ASSERT_NE(am, nullptr);

    const std::filesystem::path sourceGltf = projectDir / "ExternalSources" / "TestBox.gltf";
    WriteEmbeddedTwoTextureGltf(sourceGltf);

    const std::filesystem::path targetDir = project->GetAssetDirectory() / "BatchMeshes";
    std::error_code ec;
    std::filesystem::remove_all(targetDir, ec);
    std::filesystem::create_directories(targetDir, ec);

    const std::string matExt = GetAssetExtensionFromType(AssetType::Material);

    // Batch 1: two imports sharing a BatchImportSession with ReuseExisting for same-batch
    auto session1 = std::make_shared<BatchImportSession>();
    StaticMeshImportPayload p1{};
    p1.targetDirectory = targetDir;
    p1.importMaterials = true;
    p1.forceRebuild = true;
    p1.overwriteExisting = false;
    p1.batchSession = session1;
    p1.batchMaterialCollision = ImportCollisionPolicy::ReuseExisting;
    p1.existingMaterialCollision = ImportCollisionPolicy::CreateSeparate;

    AssetMetaData meta{ sourceGltf, AssetType::StaticMesh };
    Ref<StaticMesh> m1 = AssetImporter::ImportStaticMesh(AssetHandle(), meta, am, p1);
    PumpMainThreadAndTextures();
    ASSERT_NE(m1, nullptr);
    ASSERT_FALSE(m1->GetMeshInstances().empty());

    StaticMeshImportPayload p2 = p1;
    Ref<StaticMesh> m2 = AssetImporter::ImportStaticMesh(AssetHandle(), meta, am, p2);
    PumpMainThreadAndTextures();
    ASSERT_NE(m2, nullptr);
    ASSERT_FALSE(m2->GetMeshInstances().empty());

    // Both meshes in Batch 1 must share the exact same material handle and NOT create MatEmbedded_1.ixmat
    EXPECT_EQ(m1->GetMeshInstances()[0]->GetMaterialAssetHandle(), m2->GetMeshInstances()[0]->GetMaterialAssetHandle());
    EXPECT_TRUE(std::filesystem::exists(targetDir / ("MatEmbedded" + matExt)));
    EXPECT_FALSE(std::filesystem::exists(targetDir / ("MatEmbedded_1" + matExt)));

    // Batch 2 (new session): existingMaterialCollision = ReuseExisting reuses MatEmbedded.ixmat
    auto session2 = std::make_shared<BatchImportSession>();
    StaticMeshImportPayload p3{};
    p3.targetDirectory = targetDir;
    p3.importMaterials = true;
    p3.forceRebuild = true;
    p3.overwriteExisting = false;
    p3.batchSession = session2;
    p3.batchMaterialCollision = ImportCollisionPolicy::ReuseExisting;
    p3.existingMaterialCollision = ImportCollisionPolicy::ReuseExisting;

    Ref<StaticMesh> m3 = AssetImporter::ImportStaticMesh(AssetHandle(), meta, am, p3);
    PumpMainThreadAndTextures();
    ASSERT_NE(m3, nullptr);
    ASSERT_FALSE(m3->GetMeshInstances().empty());
    EXPECT_EQ(m3->GetMeshInstances()[0]->GetMaterialAssetHandle(), m1->GetMeshInstances()[0]->GetMaterialAssetHandle());
    EXPECT_FALSE(std::filesystem::exists(targetDir / ("MatEmbedded_1" + matExt)));

    // Batch 3 (new session): existingMaterialCollision = CreateSeparate creates MatEmbedded_1.ixmat,
    // and second mesh in Batch 3 with ReuseExisting reuses MatEmbedded_1.ixmat!
    auto session3 = std::make_shared<BatchImportSession>();
    StaticMeshImportPayload p4{};
    p4.targetDirectory = targetDir;
    p4.importMaterials = true;
    p4.forceRebuild = true;
    p4.overwriteExisting = false;
    p4.batchSession = session3;
    p4.batchMaterialCollision = ImportCollisionPolicy::ReuseExisting;
    p4.existingMaterialCollision = ImportCollisionPolicy::CreateSeparate;

    Ref<StaticMesh> m4 = AssetImporter::ImportStaticMesh(AssetHandle(), meta, am, p4);
    PumpMainThreadAndTextures();
    ASSERT_NE(m4, nullptr);
    StaticMeshImportPayload p5 = p4;
    Ref<StaticMesh> m5 = AssetImporter::ImportStaticMesh(AssetHandle(), meta, am, p5);
    PumpMainThreadAndTextures();
    ASSERT_NE(m5, nullptr);

    EXPECT_TRUE(std::filesystem::exists(targetDir / ("MatEmbedded_1" + matExt)));
    EXPECT_FALSE(std::filesystem::exists(targetDir / ("MatEmbedded_2" + matExt)));
    EXPECT_NE(m4->GetMeshInstances()[0]->GetMaterialAssetHandle(), m1->GetMeshInstances()[0]->GetMaterialAssetHandle());
    EXPECT_EQ(m4->GetMeshInstances()[0]->GetMaterialAssetHandle(), m5->GetMeshInstances()[0]->GetMaterialAssetHandle());

    project.reset();
    Project::CloseActive();
}

TEST(AssetBatchEditTests, BatchQueryAndPatchMaterials)
{
    Application::GetCommandManager()->ClearAll();

    std::filesystem::path projectDir;
    Ref<Project> project = CreateTempTestProject("BatchEditMats", projectDir);
    ASSERT_NE(project, nullptr);

    AssetManager *am = AssetManager::GetInstance();
    ASSERT_NE(am, nullptr);

    const std::string matExt = GetAssetExtensionFromType(AssetType::Material);
    const std::filesystem::path matDir = project->GetAssetDirectory() / "Materials";
    std::filesystem::create_directories(matDir);

    Ref<Material> matA = CreateRef<Material>();
    matA->name = "MatA";
    matA->gpuData.roughnessFactor = 0.2f;
    matA->gpuData.metallicFactor = 0.5f;
    matA->baseColorTextureHandle = AssetHandle(111111ULL);
    const AssetHandle hA = AssetHandle();
    matA->handle = hA;
    const std::filesystem::path pathA = matDir / ("MatA" + matExt);
    ASSERT_TRUE(matA->Serialize(pathA));
    am->AssignMetaData(hA, { project->GetProjectFilepath(pathA), AssetType::Material });
    am->AssignAsset(hA, matA);

    Ref<Material> matB = CreateRef<Material>();
    matB->name = "MatB";
    matB->gpuData.roughnessFactor = 0.8f;
    matB->gpuData.metallicFactor = 0.5f;
    matB->baseColorTextureHandle = AssetHandle(222222ULL);
    const AssetHandle hB = AssetHandle();
    matB->handle = hB;
    const std::filesystem::path pathB = matDir / ("MatB" + matExt);
    ASSERT_TRUE(matB->Serialize(pathB));
    am->AssignMetaData(hB, { project->GetProjectFilepath(pathB), AssetType::Material });
    am->AssignAsset(hB, matB);

    const uint64_t handles[2] = { static_cast<uint64_t>(hA), static_cast<uint64_t>(hB) };
    const char *queryStr = Ignite_Asset_GetBatchPropertiesJson(handles, 2);
    ASSERT_NE(queryStr, nullptr);
    const nlohmann::json queryJson = nlohmann::json::parse(queryStr);
    EXPECT_EQ(queryJson["assetType"], "Material");
    EXPECT_EQ(queryJson["validCount"], 2);
    ASSERT_TRUE(queryJson["common"].contains("metallic"));
    EXPECT_NEAR(queryJson["common"]["metallic"].get<float>(), 0.5f, 1e-4f);

    bool foundMixedRough = false;
    bool foundMixedTex = false;
    for (const auto &k : queryJson["mixed"])
    {
        if (k == "roughness") foundMixedRough = true;
        if (k == "baseColorTexture") foundMixedTex = true;
    }
    EXPECT_TRUE(foundMixedRough);
    EXPECT_TRUE(foundMixedTex);

    const nlohmann::json patch = {
        { "baseColorTexture", 999999ULL },
        { "roughness", 0.35f }
    };
    const int updated = Ignite_Asset_BatchPatchAndSave(handles, 2, patch.dump().c_str(), true);
    EXPECT_EQ(updated, 2);

    // Reload from disk and verify both materials persisted the batch edit
    Ref<Material> reloadedA = Material::Deserialize(pathA);
    Ref<Material> reloadedB = Material::Deserialize(pathB);
    ASSERT_NE(reloadedA, nullptr);
    ASSERT_NE(reloadedB, nullptr);
    EXPECT_EQ(static_cast<uint64_t>(reloadedA->baseColorTextureHandle), 999999ULL);
    EXPECT_EQ(static_cast<uint64_t>(reloadedB->baseColorTextureHandle), 999999ULL);
    EXPECT_NEAR(reloadedA->gpuData.roughnessFactor, 0.35f, 1e-4f);
    EXPECT_NEAR(reloadedB->gpuData.roughnessFactor, 0.35f, 1e-4f);

    project.reset();
    Project::CloseActive();
}

TEST(AssetBatchEditTests, FindReferencesDetectsMaterialAndMeshUsage)
{
    Application::GetCommandManager()->ClearAll();

    std::filesystem::path projectDir;
    Ref<Project> project = CreateTempTestProject("FindRefsTest", projectDir);
    ASSERT_NE(project, nullptr);

    AssetManager *am = AssetManager::GetInstance();
    ASSERT_NE(am, nullptr);

    const std::filesystem::path texDir = project->GetAssetDirectory() / "Textures";
    const std::filesystem::path matDir = project->GetAssetDirectory() / "Materials";
    std::filesystem::create_directories(texDir);
    std::filesystem::create_directories(matDir);

    const std::filesystem::path texPath = texDir / "SharedAlbedo.png";
    {
        std::ofstream f(texPath, std::ios::binary);
        f << "PNGDATA";
    }
    const AssetHandle hTex = AssetHandle();
    am->AssignMetaData(hTex, { project->GetProjectFilepath(texPath), AssetType::Texture });

    Ref<Material> mat = CreateRef<Material>();
    mat->name = "RefMat";
    mat->baseColorTextureHandle = hTex;
    const AssetHandle hMat = AssetHandle();
    mat->handle = hMat;
    const std::filesystem::path matPath = matDir / ("RefMat" + GetAssetExtensionFromType(AssetType::Material));
    ASSERT_TRUE(mat->Serialize(matPath));
    am->AssignMetaData(hMat, { project->GetProjectFilepath(matPath), AssetType::Material });

    const uint64_t single[1] = { static_cast<uint64_t>(hTex) };
    const char *res1 = Ignite_Asset_FindReferencesJson(single, 1);
    ASSERT_NE(res1, nullptr);
    const nlohmann::json j1 = nlohmann::json::parse(res1);
    EXPECT_EQ(j1["totalReferences"].get<size_t>(), 1u);
    ASSERT_EQ(j1["items"].size(), 1u);
    ASSERT_EQ(j1["items"][0]["referencedBy"].size(), 1u);
    EXPECT_EQ(j1["items"][0]["referencedBy"][0]["name"], matPath.filename().string());

    // When both texture and referencing material are deleted together, no external reference remains
    const uint64_t both[2] = { static_cast<uint64_t>(hTex), static_cast<uint64_t>(hMat) };
    const char *res2 = Ignite_Asset_FindReferencesJson(both, 2);
    ASSERT_NE(res2, nullptr);
    const nlohmann::json j2 = nlohmann::json::parse(res2);
    EXPECT_EQ(j2["totalReferences"].get<size_t>(), 0u);

    project.reset();
    Project::CloseActive();
}

TEST(AssetBatchEditTests, DeleteMaterialDetachesFromMeshAndUnloads)
{
    Application::GetCommandManager()->ClearAll();

    std::filesystem::path projectDir;
    Ref<Project> project = CreateTempTestProject("DeleteMatDetach", projectDir);
    ASSERT_NE(project, nullptr);

    AssetManager *am = AssetManager::GetInstance();
    ASSERT_NE(am, nullptr);

    const std::filesystem::path matDir = project->GetAssetDirectory() / "Materials";
    const std::filesystem::path meshDir = project->GetAssetDirectory() / "Meshes";
    std::filesystem::create_directories(matDir);
    std::filesystem::create_directories(meshDir);

    // Create Material
    Ref<Material> mat = CreateRef<Material>();
    mat->name = "TempMat";
    const AssetHandle hMat = AssetHandle();
    mat->handle = hMat;
    const std::filesystem::path matPath = matDir / ("TempMat" + GetAssetExtensionFromType(AssetType::Material));
    ASSERT_TRUE(mat->Serialize(matPath));
    am->AssignMetaData(hMat, { project->GetProjectFilepath(matPath), AssetType::Material });
    am->AssignAsset(hMat, mat);

    // Create StaticMesh with 1 submesh referencing TempMat
    Ref<StaticMesh> mesh = StaticMesh::Create();
    Ref<MeshPrimitive<VertexMeshStatic>> prim = CreateRef<MeshPrimitive<VertexMeshStatic>>();
    VertexMeshStatic v{};
    prim->vertices = { v, v, v };
    prim->indices = { 0, 1, 2 };
    Ref<StaticMeshInstance> inst = CreateRef<StaticMeshInstance>("Sub0", prim);
    inst->SetMaterial(hMat);
    mesh->AddMeshInstance(inst);

    const AssetHandle hMesh = AssetHandle();
    mesh->handle = hMesh;
    const std::filesystem::path meshPath = meshDir / ("TempMesh" + GetAssetExtensionFromType(AssetType::StaticMesh));
    ASSERT_TRUE(mesh->Serialize(meshPath));
    am->AssignMetaData(hMesh, { project->GetProjectFilepath(meshPath), AssetType::StaticMesh });
    am->AssignAsset(hMesh, mesh);

    // Delete Material -> must unload material and detach mesh to AssetHandle(0) (default white material)
    EXPECT_TRUE(Ignite_Asset_Delete(static_cast<uint64_t>(hMat)));
    EXPECT_EQ(am->TryGetAsset(hMat), nullptr);
    EXPECT_FALSE(std::filesystem::exists(matPath));
    EXPECT_EQ(mesh->GetMeshInstances()[0]->GetMaterialAssetHandle(), AssetHandle(0));

    Ref<StaticMesh> reloaded = StaticMesh::Deserialize(meshPath);
    ASSERT_NE(reloaded, nullptr);
    ASSERT_FALSE(reloaded->GetMeshInstances().empty());
    EXPECT_EQ(reloaded->GetMeshInstances()[0]->GetMaterialAssetHandle(), AssetHandle(0));

    project.reset();
    Project::CloseActive();
}

// =========================================================================
// AssetRegistrySyncTests (Round 3): Rename/Move Handle Preservation
// =========================================================================
namespace
{
    struct CharacterAssetChainFixture
    {
        std::filesystem::path projectDir;
        std::filesystem::path meshDir;
        Ref<Project> project;

        AssetHandle hTex;
        AssetHandle hMat;
        AssetHandle hSkel;
        AssetHandle hAnim;
        AssetHandle hSkMesh;
        AssetHandle hPrefab;
        AssetHandle hScene;
        AssetHandle hLua;

        Ref<Material> mat;
        Ref<Skeleton> skel;
        Ref<SkeletalAnimation> anim;
        Ref<SkeletalMesh> skMesh;
        Ref<Prefab> prefab;
        Ref<Scene> scene;

        void Build(const std::string &testName)
        {
            project = CreateDestructiveTempProject(testName, projectDir);
            ASSERT_NE(project, nullptr);
            Project::SetActive(project);

            AssetManager *am = AssetManager::GetInstance();
            ASSERT_NE(am, nullptr);
            am->Reset();
            am->SetActiveProject(project);

            meshDir = project->GetAssetDirectory() / "Mesh";
            std::filesystem::create_directories(meshDir);

            // 1. Hero_BaseColor.ixtex
            hTex = AssetHandle();
            const std::filesystem::path texPath = meshDir / "Hero_BaseColor.ixtex";
            std::vector<uint8_t> rgba(16u * 16u * 4u, 200u);
            std::string err;
            ASSERT_TRUE(TextureCompressor::CookFromMemory(
                rgba.data(), rgba.size(), 16u, 16u, false, texPath,
                static_cast<uint64_t>(hTex), TextureUsage::DefaultColor, {}, nullptr, &err)) << err;
            am->AssignMetaData(hTex, { project->GetProjectRelativeFilepath(texPath), AssetType::Texture });

            // 2. Hero_Mat.ixmat (refs Hero_BaseColor.ixtex)
            hMat = AssetHandle();
            mat = CreateRef<Material>();
            mat->name = "Hero_Mat";
            mat->handle = hMat;
            mat->baseColorTextureHandle = hTex;
            const std::filesystem::path matPath = meshDir / "Hero_Mat.ixmat";
            ASSERT_TRUE(mat->Serialize(matPath));
            am->AssignMetaData(hMat, { project->GetProjectRelativeFilepath(matPath), AssetType::Material });
            am->AssignAsset(hMat, mat);

            // 3. Hero.ixskel
            hSkel = AssetHandle();
            skel = CreateRef<Skeleton>();
            skel->handle = hSkel;
            Joint root{};
            root.id = 0;
            root.name = "Root";
            root.parentJointId = -1;
            skel->joints.push_back(root);
            const std::filesystem::path skelPath = meshDir / "Hero.ixskel";
            ASSERT_TRUE(skel->Serialize(skelPath));
            am->AssignMetaData(hSkel, { project->GetProjectRelativeFilepath(skelPath), AssetType::Skeleton });
            am->AssignAsset(hSkel, skel);

            // 4. Hero_Walk.ixanim (refs Hero.ixskel)
            hAnim = AssetHandle();
            anim = CreateRef<SkeletalAnimation>();
            anim->handle = hAnim;
            anim->name = "Hero_Walk";
            anim->duration = 30.0f;
            anim->ticksPerSeconds = 30.0f;
            anim->SetSkeletonHandle(hSkel);
            const std::filesystem::path animPath = meshDir / "Hero_Walk.ixanim";
            ASSERT_TRUE(anim->Serialize(animPath));
            am->AssignMetaData(hAnim, { project->GetProjectRelativeFilepath(animPath), AssetType::SkeletalAnimation });
            am->AssignAsset(hAnim, anim);

            // 5. Hero.skmesh (refs Hero_Mat.ixmat, Hero.ixskel; animator slot takes AnimatorController, not SkeletalAnimation)
            hSkMesh = AssetHandle();
            skMesh = SkeletalMesh::Create();
            skMesh->handle = hSkMesh;
            skMesh->SetSkeleton(hSkel);
            auto prim = CreateRef<MeshPrimitive<VertexMeshAnim>>();
            VertexMeshAnim v{};
            prim->vertices = { v, v, v };
            prim->indices = { 0, 1, 2 };
            auto inst = SkeletalMeshInstance::Create("HeroBody", prim);
            inst->SetMaterial(hMat);
            skMesh->AddMeshInstance(inst);
            const std::filesystem::path skMeshPath = meshDir / "Hero.skmesh";
            ASSERT_TRUE(skMesh->Serialize(skMeshPath));
            am->AssignMetaData(hSkMesh, { project->GetProjectRelativeFilepath(skMeshPath), AssetType::SkeletalMesh });
            am->AssignAsset(hSkMesh, skMesh);

            // 6. Hero.ixprefab (refs Hero.skmesh)
            hPrefab = AssetHandle();
            std::vector<PrefabMeshNodeBuildEntry> entries;
            PrefabMeshNodeBuildEntry node{};
            node.name = "Hero";
            node.parentIndex = -1;
            node.meshHandle = hSkMesh;
            node.isSkeletal = true;
            entries.push_back(node);
            prefab = Prefab::CreateFromMeshHierarchy("Hero", entries, project.get());
            ASSERT_NE(prefab, nullptr);
            prefab->handle = hPrefab;
            const std::filesystem::path prefabPath = meshDir / "Hero.ixprefab";
            ASSERT_TRUE(prefab->Serialize(prefabPath));
            am->AssignMetaData(hPrefab, { project->GetProjectRelativeFilepath(prefabPath), AssetType::Prefab });
            am->AssignAsset(hPrefab, prefab);

            // 7. Main.ixscene (entity with SkeletalMeshComponent ref Hero.skmesh)
            hScene = AssetHandle();
            scene = CreateRef<Scene>(project.get());
            scene->handle = hScene;
            Entity heroEnt = SceneManager::CreateEmptyEntity(scene.get(), "HeroEntity");
            auto &smc = heroEnt.AddComponent<SkeletalMeshComponent>();
            smc.handle = hSkMesh;
            const std::filesystem::path scenePath = meshDir / "Main.ixscene";
            SceneSerializer ser(scene, project.get());
            ASSERT_TRUE(ser.Serialize(scenePath));
            am->AssignMetaData(hScene, { project->GetProjectRelativeFilepath(scenePath), AssetType::Scene });
            am->AssignAsset(hScene, scene);

            // 8. HeroAI.lua (non-IGNA script)
            hLua = AssetHandle();
            const std::filesystem::path luaPath = meshDir / "HeroAI.lua";
            {
                std::ofstream out(luaPath, std::ios::binary | std::ios::trunc);
                ASSERT_TRUE(out.is_open());
                out << "return {}\n";
            }
            am->AssignMetaData(hLua, { project->GetProjectRelativeFilepath(luaPath), AssetType::LuaScript });

            project->SerializeAssetRegistry();
            ASSERT_TRUE(project->Serialize(project->GetInfo().filepath));
        }

        void Cleanup()
        {
            scene.reset();
            prefab.reset();
            skMesh.reset();
            anim.reset();
            skel.reset();
            mat.reset();
            AssetManager::GetInstance()->Reset();
            project.reset();
            Project::CloseActive();
        }
    };
}

TEST(AssetRegistrySyncTests, DirectoryRenamePreservesAllAssignedHandlesAndReferences)
{
    CharacterAssetChainFixture fx;
    fx.Build("RegSyncDirRename");

    AssetManager *am = AssetManager::GetInstance();
    const std::filesystem::path newDir = fx.project->GetAssetDirectory() / "Characters";

    // Externally rename Assets/Mesh -> Assets/Characters
    std::error_code ec;
    std::filesystem::rename(fx.meshDir, newDir, ec);
    ASSERT_FALSE(ec) << ec.message();

    const auto invalid = fx.project->ValidateAssetRegistry();
    EXPECT_TRUE(invalid.empty()) << "Expected no pruned handles after directory rename, got " << invalid.size();

    const std::pair<AssetHandle, const char *> expected[] = {
        { fx.hTex,    "Assets/Characters/Hero_BaseColor.ixtex" },
        { fx.hMat,    "Assets/Characters/Hero_Mat.ixmat" },
        { fx.hSkel,   "Assets/Characters/Hero.ixskel" },
        { fx.hAnim,   "Assets/Characters/Hero_Walk.ixanim" },
        { fx.hSkMesh, "Assets/Characters/Hero.skmesh" },
        { fx.hPrefab, "Assets/Characters/Hero.ixprefab" },
        { fx.hScene,  "Assets/Characters/Main.ixscene" },
        { fx.hLua,    "Assets/Characters/HeroAI.lua" },
    };

    for (const auto &[handle, newRel] : expected)
    {
        EXPECT_TRUE(am->IsAssetHandleValid(handle)) << "Handle lost for " << newRel;
        EXPECT_EQ(am->GetMetaData(handle).filepath.generic_string(), newRel);
        EXPECT_EQ(am->GetAssetHandle(newRel), handle);
    }

    // Old Assets/Mesh/... paths must resolve to 0
    EXPECT_EQ(am->GetAssetHandle("Assets/Mesh/Hero_BaseColor.ixtex"), AssetHandle(0));
    EXPECT_EQ(am->GetAssetHandle("Assets/Mesh/Hero_Mat.ixmat"), AssetHandle(0));
    EXPECT_EQ(am->GetAssetHandle("Assets/Mesh/Hero.skmesh"), AssetHandle(0));
    EXPECT_EQ(am->GetAssetHandle("Assets/Mesh/HeroAI.lua"), AssetHandle(0));

    // Already-loaded assets remain loaded under their original handles
    EXPECT_EQ(am->TryGetAsset(fx.hMat).get(), fx.mat.get());
    EXPECT_EQ(am->TryGetAsset(fx.hSkel).get(), fx.skel.get());
    EXPECT_EQ(am->TryGetAsset(fx.hAnim).get(), fx.anim.get());
    EXPECT_EQ(am->TryGetAsset(fx.hSkMesh).get(), fx.skMesh.get());
    EXPECT_EQ(am->TryGetAsset(fx.hPrefab).get(), fx.prefab.get());
    EXPECT_EQ(am->TryGetAsset(fx.hScene).get(), fx.scene.get());

    // Reloading assets from new paths preserves every internal cross-reference handle
    auto reloadedMat = Material::Deserialize(newDir / "Hero_Mat.ixmat");
    ASSERT_NE(reloadedMat, nullptr);
    EXPECT_EQ(reloadedMat->baseColorTextureHandle, fx.hTex);

    auto reloadedAnim = SkeletalAnimation::Deserialize(newDir / "Hero_Walk.ixanim");
    ASSERT_NE(reloadedAnim, nullptr);
    EXPECT_EQ(reloadedAnim->GetSkeletonHandle(), fx.hSkel);

    auto reloadedSkMesh = SkeletalMesh::Deserialize(newDir / "Hero.skmesh");
    ASSERT_NE(reloadedSkMesh, nullptr);
    EXPECT_EQ(reloadedSkMesh->GetSkeletonHandle(), fx.hSkel);
    ASSERT_FALSE(reloadedSkMesh->GetMeshInstances().empty());
    EXPECT_EQ(reloadedSkMesh->GetMeshInstances()[0]->GetMaterialAssetHandle(), fx.hMat);

    auto reloadedScene = SceneSerializer::Deserialize(newDir / "Main.ixscene", fx.project.get());
    ASSERT_NE(reloadedScene, nullptr);
    Entity heroEnt = SceneManager::GetEntity(reloadedScene.get(), "HeroEntity");
    ASSERT_TRUE(heroEnt.IsValid());
    ASSERT_TRUE(heroEnt.HasComponent<SkeletalMeshComponent>());
    EXPECT_EQ(heroEnt.GetComponent<SkeletalMeshComponent>().handle, fx.hSkMesh);

    // Re-opening project preserves all updated paths & handles from persisted AssetRegistry.ixreg
    const std::filesystem::path projFile = fx.project->GetInfo().filepath;
    reloadedScene.reset();
    reloadedSkMesh.reset();
    reloadedAnim.reset();
    reloadedMat.reset();
    fx.scene.reset();
    fx.prefab.reset();
    fx.skMesh.reset();
    fx.anim.reset();
    fx.skel.reset();
    fx.mat.reset();
    fx.project.reset();
    Project::CloseActive();

    Ref<Project> reopened = Project::Open(projFile);
    ASSERT_NE(reopened, nullptr);
    am = AssetManager::GetInstance();
    for (const auto &[handle, newRel] : expected)
    {
        EXPECT_TRUE(am->IsAssetHandleValid(handle)) << "Persisted handle lost after reopen for " << newRel;
        EXPECT_EQ(am->GetMetaData(handle).filepath.generic_string(), newRel);
        EXPECT_EQ(am->GetAssetHandle(newRel), handle);
    }

    reopened.reset();
    Project::CloseActive();
}

TEST(AssetRegistrySyncTests, IgniteAssetRenamePathDirectoryPreservesHandlesAndRejectsEscape)
{
    CharacterAssetChainFixture fx;
    fx.Build("RegSyncRenamePathAPI");

    AssetManager *am = AssetManager::GetInstance();
    const std::filesystem::path newDir = fx.project->GetAssetDirectory() / "Characters";
    const std::filesystem::path outsideDir = fx.projectDir.parent_path() / "EscapedCharacters";

    // Out-of-project rename must be rejected
    EXPECT_FALSE(Ignite_Asset_RenamePath(fx.meshDir.string().c_str(), outsideDir.string().c_str()));
    EXPECT_TRUE(std::filesystem::exists(fx.meshDir));
    EXPECT_FALSE(std::filesystem::exists(outsideDir));

    // In-project directory rename preserves every handle immediately and persists AssetRegistry.ixreg
    ASSERT_TRUE(Ignite_Asset_RenamePath(fx.meshDir.string().c_str(), newDir.string().c_str()));
    EXPECT_FALSE(std::filesystem::exists(fx.meshDir));
    EXPECT_TRUE(std::filesystem::exists(newDir));

    EXPECT_EQ(am->GetAssetHandle("Assets/Characters/Hero_BaseColor.ixtex"), fx.hTex);
    EXPECT_EQ(am->GetAssetHandle("Assets/Characters/Hero_Mat.ixmat"), fx.hMat);
    EXPECT_EQ(am->GetAssetHandle("Assets/Characters/Hero.ixskel"), fx.hSkel);
    EXPECT_EQ(am->GetAssetHandle("Assets/Characters/Hero_Walk.ixanim"), fx.hAnim);
    EXPECT_EQ(am->GetAssetHandle("Assets/Characters/Hero.skmesh"), fx.hSkMesh);
    EXPECT_EQ(am->GetAssetHandle("Assets/Characters/Hero.ixprefab"), fx.hPrefab);
    EXPECT_EQ(am->GetAssetHandle("Assets/Characters/Main.ixscene"), fx.hScene);
    EXPECT_EQ(am->GetAssetHandle("Assets/Characters/HeroAI.lua"), fx.hLua);

    EXPECT_EQ(am->GetAssetHandle("Assets/Mesh/Hero_Mat.ixmat"), AssetHandle(0));
    EXPECT_EQ(am->TryGetAsset(fx.hSkMesh).get(), fx.skMesh.get());

    std::string regJson;
    std::string exportErr;
    ASSERT_TRUE(AssetJsonExporter::ExportToJson(fx.projectDir / "AssetRegistry.ixreg", regJson, &exportErr)) << exportErr;
    EXPECT_NE(regJson.find("Assets/Characters/Hero.skmesh"), std::string::npos);
    EXPECT_EQ(regJson.find("Assets/Mesh/Hero.skmesh"), std::string::npos);

    fx.Cleanup();
}

TEST(AssetRegistrySyncTests, DuplicateBinaryAssetGetsFreshHandleWithoutStealingOriginal)
{
    std::filesystem::path projectDir;
    Ref<Project> project = CreateDestructiveTempProject("RegSyncDuplicateBinary", projectDir);
    ASSERT_NE(project, nullptr);
    Project::SetActive(project);

    AssetManager *am = AssetManager::GetInstance();
    am->Reset();
    am->SetActiveProject(project);

    const std::filesystem::path matsDir = project->GetAssetDirectory() / "Materials";
    std::filesystem::create_directories(matsDir);

    const AssetHandle origHandle;
    Ref<Material> origMat = CreateRef<Material>();
    origMat->name = "OrigMat";
    origMat->handle = origHandle;
    const std::filesystem::path origPath = matsDir / "OrigMat.ixmat";
    ASSERT_TRUE(origMat->Serialize(origPath));
    am->AssignMetaData(origHandle, { project->GetProjectRelativeFilepath(origPath), AssetType::Material });
    am->AssignAsset(origHandle, origMat);
    project->SerializeAssetRegistry();

    // Copy binary file directly so duplicate has the SAME baked IgniteAssetHeader::assetHandle
    const std::filesystem::path dupPath = matsDir / "OrigMat_Copy.ixmat";
    std::filesystem::copy_file(origPath, dupPath, std::filesystem::copy_options::overwrite_existing);

    const auto invalid = project->ValidateAssetRegistry();
    EXPECT_TRUE(invalid.empty());

    const AssetHandle dupHandle = am->GetAssetHandle(project->GetProjectRelativeFilepath(dupPath));
    EXPECT_EQ(am->GetAssetHandle(project->GetProjectRelativeFilepath(origPath)), origHandle);
    EXPECT_EQ(am->GetMetaData(origHandle).filepath, project->GetProjectRelativeFilepath(origPath));
    EXPECT_NE(dupHandle, AssetHandle(0));
    EXPECT_NE(dupHandle, origHandle);

    origMat.reset();
    am->Reset();
    project.reset();
    Project::CloseActive();
}

TEST(AssetRegistrySyncTests, DeletedAssetPrunedWhileRenamedDirectorySiblingsSurvive)
{
    CharacterAssetChainFixture fx;
    fx.Build("RegSyncDeleteAndRename");

    AssetManager *am = AssetManager::GetInstance();

    // Create a sibling asset outside Mesh/ that will be genuinely deleted
    const std::filesystem::path trashPath = fx.project->GetAssetDirectory() / "TrashMat.ixmat";
    const AssetHandle hTrash;
    {
        Ref<Material> trashMat = CreateRef<Material>();
        trashMat->name = "TrashMat";
        trashMat->handle = hTrash;
        ASSERT_TRUE(trashMat->Serialize(trashPath));
    }
    am->AssignMetaData(hTrash, { fx.project->GetProjectRelativeFilepath(trashPath), AssetType::Material });
    fx.project->SerializeAssetRegistry();

    // Simultaneously delete TrashMat.ixmat AND rename Assets/Mesh -> Assets/Characters
    std::error_code ec;
    ASSERT_TRUE(std::filesystem::remove(trashPath, ec));
    const std::filesystem::path newDir = fx.project->GetAssetDirectory() / "Characters";
    std::filesystem::rename(fx.meshDir, newDir, ec);
    ASSERT_FALSE(ec) << ec.message();

    const auto invalid = fx.project->ValidateAssetRegistry();
    ASSERT_EQ(invalid.size(), 1u);
    EXPECT_EQ(invalid[0].first, hTrash);
    EXPECT_FALSE(am->IsAssetHandleValid(hTrash));

    // All moved sibling handles must survive intact
    EXPECT_EQ(am->GetAssetHandle("Assets/Characters/Hero_BaseColor.ixtex"), fx.hTex);
    EXPECT_EQ(am->GetAssetHandle("Assets/Characters/Hero_Mat.ixmat"), fx.hMat);
    EXPECT_EQ(am->GetAssetHandle("Assets/Characters/Hero.ixskel"), fx.hSkel);
    EXPECT_EQ(am->GetAssetHandle("Assets/Characters/Hero_Walk.ixanim"), fx.hAnim);
    EXPECT_EQ(am->GetAssetHandle("Assets/Characters/Hero.skmesh"), fx.hSkMesh);
    EXPECT_EQ(am->GetAssetHandle("Assets/Characters/Hero.ixprefab"), fx.hPrefab);
    EXPECT_EQ(am->GetAssetHandle("Assets/Characters/Main.ixscene"), fx.hScene);
    EXPECT_EQ(am->GetAssetHandle("Assets/Characters/HeroAI.lua"), fx.hLua);

    fx.Cleanup();
}

