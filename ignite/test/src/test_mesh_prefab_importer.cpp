// Copyright (c) 2026 Evangelion Manuhutu

#include <gtest/gtest.h>

#include "ignite/asset/asset.hpp"
#include "ignite/asset/asset_importer.hpp"
#include "ignite/asset/asset_manager.hpp"
#include "ignite/core/application.hpp"
#include "ignite/core/command.hpp"
#include "ignite/core/vfs/vfs.hpp"
#include "ignite/graphics/objects/mesh.hpp"
#include "ignite/graphics/renderer.hpp"
#include "ignite/graphics/renderer/scene_renderer.hpp"
#include "ignite/graphics/texture.hpp"
#include "ignite/imgui/ui/ui_theme.hpp"
#include "ignite/project/project.hpp"
#include "ignite/scene/component.hpp"
#include "ignite/scene/entity.hpp"
#include "ignite/scene/prefab.hpp"
#include "ignite/scene/scene.hpp"
#include "ignite/scene/scene_manager.hpp"
#include "ignite/serializer/scene_serializer.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <limits>
#include <string>
#include <vector>

using namespace ignite;

namespace
{
    const std::filesystem::path kModelsRoot = "E:/3D Models";
    const std::filesystem::path kFoxGlb = kModelsRoot / "glTF-Sample-Models/2.0/Fox/glTF-Binary/Fox.glb";
    const std::filesystem::path kMilkTruckGlb = kModelsRoot / "glTF-Sample-Models/2.0/CesiumMilkTruck/glTF-Binary/CesiumMilkTruck.glb";
    const std::filesystem::path kChestFbx = kModelsRoot / "KayKit_Dungeon_Pack/Assets/fbx/chest.fbx";

    Ref<Project> CreateTempProject(const std::string &name, std::filesystem::path &outDir)
    {
        const std::filesystem::path testResourcesRoot = vfs::GetExecutableDirectory() / "test-resources";
        outDir = testResourcesRoot / "temp" / name;

        std::error_code ec;
        if (std::filesystem::exists(outDir, ec))
        {
            std::filesystem::remove_all(outDir, ec);
        }
        std::filesystem::create_directories(outDir, ec);

        ProjectInfo info{};
        info.name = name;
        info.filepath = outDir / (name + ".ixproj");
        info.rootDirectory = outDir;
        info.assetDirectory = "Assets";
        info.scriptsDirectory = "Scripts";
        info.assetRegistryFilepath = "AssetRegistry.ixreg";
        info.configuration = ProjectConfiguration::Debug;

        Ref<Project> project = Project::Create(info);
        if (project)
        {
            Project::SetActive(project);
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

    void CollectSubmeshBoundsRecursive(Scene *scene, Entity entity, AssetManager *am, glm::vec3 &outMin, glm::vec3 &outMax, int &outMeshEntities)
    {
        if (!entity.IsValid())
            return;

        if (entity.HasComponent<StaticMeshComponent>())
        {
            const auto &smc = entity.GetComponent<StaticMeshComponent>();
            if (Ref<StaticMesh> partMesh = am->GetAssetImmediate<StaticMesh>(smc.handle))
            {
                const glm::mat4 worldMat = entity.GetComponent<TransformComponent>().world.GetMatrix();
                for (const auto &inst : partMesh->GetMeshInstances())
                {
                    if (!inst || !inst->GetPrimitive())
                        continue;
                    const glm::mat4 fullMat = worldMat * inst->global;
                    for (const auto &v : inst->GetPrimitive()->vertices)
                    {
                        const glm::vec3 wp = glm::vec3(fullMat * glm::vec4(v.position, 1.0f));
                        outMin = glm::min(outMin, wp);
                        outMax = glm::max(outMax, wp);
                    }
                    ++outMeshEntities;
                }
            }
        }

        const auto &idComp = entity.GetComponent<IDComponent>();
        for (ignite::UUID childUUID : idComp.children)
        {
            CollectSubmeshBoundsRecursive(scene, SceneManager::GetEntity(scene, childUUID), am, outMin, outMax, outMeshEntities);
        }
    }
}

TEST(MeshPrefabImporter, InspectFileReportsRealSubmeshNamesAndAnimations)
{
    if (!std::filesystem::exists(kFoxGlb) || !std::filesystem::exists(kMilkTruckGlb) || !std::filesystem::exists(kChestFbx))
    {
        GTEST_SKIP() << "E:/3D Models sample assets not present.";
    }

    AssetManager *am = AssetManager::GetInstance();
    ASSERT_NE(am, nullptr);

    const MeshAssetInspection foxInfo = MeshLoader::InspectFile(kFoxGlb.generic_string(), am);
    EXPECT_TRUE(foxInfo.valid);
    EXPECT_EQ(foxInfo.sourceFormat, "GLB");
    EXPECT_TRUE(foxInfo.isSkinned);
    EXPECT_TRUE(foxInfo.hasSkeleton);
    EXPECT_GT(foxInfo.boneCount, 0);
    EXPECT_GE(foxInfo.animations.size(), 3u);
    ASSERT_FALSE(foxInfo.submeshNames.empty());
    for (const std::string &name : foxInfo.submeshNames)
    {
        EXPECT_FALSE(name.empty());
        EXPECT_EQ(name.find("Submesh "), std::string::npos);
    }

    const MeshAssetInspection truckInfo = MeshLoader::InspectFile(kMilkTruckGlb.generic_string(), am);
    EXPECT_TRUE(truckInfo.valid);
    EXPECT_GT(truckInfo.nodeCount, 2);
    EXPECT_GT(truckInfo.submeshCount, 1);
    EXPECT_GT(truckInfo.materialCount, 0);
    EXPECT_TRUE(truckInfo.animations.empty() || truckInfo.nodeCount > 0);
    for (const std::string &name : truckInfo.submeshNames)
    {
        EXPECT_FALSE(name.empty());
        EXPECT_EQ(name.find("Submesh "), std::string::npos);
    }

    const MeshAssetInspection chestInfo = MeshLoader::InspectFile(kChestFbx.generic_string(), am);
    EXPECT_TRUE(chestInfo.valid);
    EXPECT_EQ(chestInfo.sourceFormat, "FBX");
    EXPECT_GT(chestInfo.submeshCount, 0);
    for (const std::string &name : chestInfo.submeshNames)
    {
        EXPECT_FALSE(name.empty());
        EXPECT_EQ(name.find("Submesh "), std::string::npos);
    }
}

TEST(MeshPrefabImporter, ImportMultiPartStaticMeshGeneratesPrefabAndParts)
{
    if (!std::filesystem::exists(kMilkTruckGlb))
    {
        GTEST_SKIP() << "CesiumMilkTruck.glb not present.";
    }

    Application::GetCommandManager()->ClearAll();
    std::filesystem::path projectDir;
    Ref<Project> project = CreateTempProject("StaticMeshPrefabTest", projectDir);
    ASSERT_NE(project, nullptr);

    AssetManager *am = AssetManager::GetInstance();
    ASSERT_NE(am, nullptr);

    const std::filesystem::path targetDir = project->GetAssetDirectory() / "Vehicles";
    std::filesystem::create_directories(targetDir);

    AssetHandle generatedPrefabHandle = AssetHandle(0);
    StaticMeshImportPayload payload{};
    payload.targetDirectory = targetDir;
    payload.importMaterials = true;
    payload.importTextures = true;
    payload.combineMeshes = false;
    payload.generatePrefab = true;
    payload.outGeneratedPrefabHandle = &generatedPrefabHandle;

    AssetMetaData meta{};
    meta.filepath = kMilkTruckGlb;
    meta.type = AssetType::StaticMesh;

    AssetHandle meshHandle = AssetHandle(ignite::UUID());
    Ref<StaticMesh> mesh = AssetImporter::ImportStaticMesh(meshHandle, meta, am, payload);
    PumpMainThreadAndTextures();

    ASSERT_NE(mesh, nullptr);
    EXPECT_NE(generatedPrefabHandle, AssetHandle(0));
    EXPECT_EQ(mesh->GetPrefabHandle(), generatedPrefabHandle);
    EXPECT_GT(mesh->GetMeshInstances().size(), 1u);
    EXPECT_FALSE(mesh->GetHierarchyNodes().empty());

    for (const auto &inst : mesh->GetMeshInstances())
    {
        ASSERT_NE(inst, nullptr);
        EXPECT_FALSE(inst->GetName().empty());
        EXPECT_EQ(inst->GetName().find("Submesh "), std::string::npos);
    }

    const std::filesystem::path partsDir = targetDir / "CesiumMilkTruck_Parts";
    const std::filesystem::path prefabFile = targetDir / ("CesiumMilkTruck" + GetAssetExtensionFromType(AssetType::Prefab));
    const std::filesystem::path meshFile = targetDir / ("CesiumMilkTruck" + GetAssetExtensionFromType(AssetType::StaticMesh));
    EXPECT_TRUE(std::filesystem::exists(partsDir));
    EXPECT_TRUE(std::filesystem::exists(prefabFile));
    EXPECT_TRUE(std::filesystem::exists(meshFile));

    // Verify HMSH hierarchy & prefabHandle round-trip via binary serialization
    Ref<StaticMesh> diskMesh = StaticMesh::Deserialize(meshFile);
    ASSERT_NE(diskMesh, nullptr);
    EXPECT_EQ(diskMesh->GetPrefabHandle(), generatedPrefabHandle);
    EXPECT_EQ(diskMesh->GetHierarchyNodes().size(), mesh->GetHierarchyNodes().size());

    // Instantiate prefab and verify world bounds of parts match combined localAABB closely
    Ref<Prefab> prefab = am->GetAssetImmediate<Prefab>(generatedPrefabHandle);
    ASSERT_NE(prefab, nullptr);

    Ref<Scene> scene = Scene::Create(project.get());
    Entity instanceRoot = SceneManager::InstantiatePrefab(scene.get(), prefab);
    ASSERT_TRUE(instanceRoot.IsValid());
    scene->UpdateTransforms(0.0f);

    EXPECT_TRUE(instanceRoot.HasComponent<PrefabComponent>());
    EXPECT_TRUE(instanceRoot.GetComponent<PrefabComponent>().isRoot);
    EXPECT_FALSE(SceneManager::IsPrefabChild(scene.get(), instanceRoot));

    const auto &rootChildren = instanceRoot.GetComponent<IDComponent>().children;
    ASSERT_FALSE(rootChildren.empty());
    Entity firstChild = SceneManager::GetEntity(scene.get(), rootChildren[0]);
    ASSERT_TRUE(firstChild.IsValid());
    EXPECT_TRUE(SceneManager::IsPrefabChild(scene.get(), firstChild));
    EXPECT_EQ(SceneManager::FindPrefabInstanceRoot(scene.get(), firstChild), instanceRoot);

    glm::vec3 partMin((std::numeric_limits<float>::max)());
    glm::vec3 partMax(std::numeric_limits<float>::lowest());
    int partCount = 0;
    CollectSubmeshBoundsRecursive(scene.get(), instanceRoot, am, partMin, partMax, partCount);
    EXPECT_GT(partCount, 1);

    const AABB &combinedAABB = mesh->localAABB;
    EXPECT_NEAR(partMin.x, combinedAABB.min.x, 0.005f);
    EXPECT_NEAR(partMin.y, combinedAABB.min.y, 0.005f);
    EXPECT_NEAR(partMin.z, combinedAABB.min.z, 0.005f);
    EXPECT_NEAR(partMax.x, combinedAABB.max.x, 0.005f);
    EXPECT_NEAR(partMax.y, combinedAABB.max.y, 0.005f);
    EXPECT_NEAR(partMax.z, combinedAABB.max.z, 0.005f);

    Application::GetCommandManager()->ClearAll();
    scene.reset();
    prefab.reset();
    diskMesh.reset();
    mesh.reset();
    Project::CloseActive();
    project.reset();
}

TEST(MeshPrefabImporter, ImportSkeletalMeshGeneratesPrefabAndSelectiveAnimations)
{
    if (!std::filesystem::exists(kFoxGlb))
    {
        GTEST_SKIP() << "Fox.glb not present.";
    }

    Application::GetCommandManager()->ClearAll();
    std::filesystem::path projectDir;
    Ref<Project> project = CreateTempProject("SkeletalPrefabSelectiveAnim", projectDir);
    ASSERT_NE(project, nullptr);

    AssetManager *am = AssetManager::GetInstance();
    ASSERT_NE(am, nullptr);

    const std::filesystem::path targetDir = project->GetAssetDirectory() / "Characters";
    std::filesystem::create_directories(targetDir);

    AssetHandle generatedPrefabHandle = AssetHandle(0);
    SkeletalMeshImportPayload payload{};
    payload.targetDirectory = targetDir;
    payload.importMesh = true;
    payload.importMaterials = true;
    payload.importTextures = true;
    payload.importSkeleton = true;
    payload.importAnimations = true;
    payload.combineMeshes = false;
    payload.generatePrefab = true;
    payload.meshOptions.importAllAnimations = false;
    payload.meshOptions.selectedAnimationIndices = { 0 };
    payload.outGeneratedPrefabHandle = &generatedPrefabHandle;

    AssetMetaData meta{};
    meta.filepath = kFoxGlb;
    meta.type = AssetType::SkeletalMesh;

    AssetHandle meshHandle = AssetHandle(ignite::UUID());
    Ref<SkeletalMesh> skelMesh = AssetImporter::ImportSkeletalMesh(meshHandle, meta, am, payload);
    PumpMainThreadAndTextures();

    ASSERT_NE(skelMesh, nullptr);
    EXPECT_NE(generatedPrefabHandle, AssetHandle(0));
    EXPECT_EQ(skelMesh->GetPrefabHandle(), generatedPrefabHandle);
    EXPECT_NE(skelMesh->GetSkeletonHandle(), AssetHandle(0));

    // Only 1 animation file should have been exported because selectedAnimationIndices == { 0 }
    int animFileCount = 0;
    const std::string animExt = GetAssetExtensionFromType(AssetType::SkeletalAnimation);
    for (const auto &entry : std::filesystem::directory_iterator(targetDir))
    {
        if (entry.is_regular_file() && entry.path().extension() == animExt)
        {
            ++animFileCount;
        }
    }
    EXPECT_EQ(animFileCount, 1);

    const std::filesystem::path skelPartsDir = targetDir / "Fox_Parts";
    EXPECT_TRUE(std::filesystem::exists(skelPartsDir));
    EXPECT_TRUE(std::filesystem::exists(targetDir / "Fox.ixprefab"));

    Application::GetCommandManager()->ClearAll();
    skelMesh.reset();
    Project::CloseActive();
    project.reset();
}

TEST(MeshPrefabImporter, PrefabLockingUnpackAndMeshDecompose)
{
    if (!std::filesystem::exists(kMilkTruckGlb))
    {
        GTEST_SKIP() << "CesiumMilkTruck.glb not present.";
    }

    Application::GetCommandManager()->ClearAll();
    std::filesystem::path projectDir;
    Ref<Project> project = CreateTempProject("UnpackAndDecomposeTest", projectDir);
    ASSERT_NE(project, nullptr);

    AssetManager *am = AssetManager::GetInstance();
    ASSERT_NE(am, nullptr);

    const std::filesystem::path targetDir = project->GetAssetDirectory() / "Combined";
    std::filesystem::create_directories(targetDir);

    // Import combined mesh without prefab to test Path B decomposition as well as UnpackPrefab
    StaticMeshImportPayload combinedPayload{};
    combinedPayload.targetDirectory = targetDir;
    combinedPayload.combineMeshes = true;
    combinedPayload.generatePrefab = false;
    combinedPayload.meshOptions.bakeNodeTransforms = true;

    AssetMetaData meta{};
    meta.filepath = kMilkTruckGlb;
    meta.type = AssetType::StaticMesh;

    AssetHandle combinedHandle = AssetHandle(ignite::UUID());
    Ref<StaticMesh> combinedMesh = AssetImporter::ImportStaticMesh(combinedHandle, meta, am, combinedPayload);
    PumpMainThreadAndTextures();

    ASSERT_NE(combinedMesh, nullptr);
    EXPECT_EQ(combinedMesh->GetPrefabHandle(), AssetHandle(0));
    EXPECT_GT(combinedMesh->GetMeshInstances().size(), 1u);

    Ref<Scene> scene = Scene::Create(project.get());
    Entity meshEntity = SceneManager::CreateMesh(scene.get(), "CombinedTruck");
    meshEntity.AddOrReplaceComponent<StaticMeshComponent>().handle = combinedHandle;

    std::vector<Entity> createdChildren;
    ASSERT_TRUE(SceneManager::DecomposeMeshEntity(scene.get(), meshEntity, project.get(), &createdChildren));
    EXPECT_FALSE(meshEntity.HasComponent<StaticMeshComponent>());
    EXPECT_GT(createdChildren.size(), 1u);

    // Also test Prefab Unpack removes lock on children
    StaticMeshImportPayload prefabPayload{};
    prefabPayload.targetDirectory = project->GetAssetDirectory() / "PrefabTruck";
    prefabPayload.combineMeshes = false;
    prefabPayload.generatePrefab = true;
    AssetHandle prefabHandle = AssetHandle(0);
    prefabPayload.outGeneratedPrefabHandle = &prefabHandle;

    AssetHandle splitMeshHandle = AssetHandle(ignite::UUID());
    Ref<StaticMesh> splitMesh = AssetImporter::ImportStaticMesh(splitMeshHandle, meta, am, prefabPayload);
    PumpMainThreadAndTextures();
    ASSERT_NE(splitMesh, nullptr);
    ASSERT_NE(prefabHandle, AssetHandle(0));

    Ref<Prefab> prefab = am->GetAssetImmediate<Prefab>(prefabHandle);
    ASSERT_NE(prefab, nullptr);
    Entity prefabInstance = SceneManager::InstantiatePrefab(scene.get(), prefab);
    ASSERT_TRUE(prefabInstance.IsValid());
    Entity prefabChild = SceneManager::GetEntity(scene.get(), prefabInstance.GetComponent<IDComponent>().children.front());
    ASSERT_TRUE(prefabChild.IsValid());
    EXPECT_TRUE(SceneManager::IsPrefabChild(scene.get(), prefabChild));

    ASSERT_TRUE(SceneManager::UnpackPrefab(scene.get(), prefabInstance));
    EXPECT_FALSE(prefabInstance.HasComponent<PrefabComponent>());
    EXPECT_FALSE(prefabChild.HasComponent<PrefabComponent>());
    EXPECT_FALSE(SceneManager::IsPrefabChild(scene.get(), prefabChild));

    Application::GetCommandManager()->ClearAll();
    scene.reset();
    prefab.reset();
    combinedMesh.reset();
    splitMesh.reset();
    Project::CloseActive();
    project.reset();
}

TEST(MeshPrefabImporter, PrefabSaveAutoSyncsAllScenesInMemoryAndOnDisk)
{
    Application::GetCommandManager()->ClearAll();
    std::filesystem::path projectDir;
    Ref<Project> project = CreateTempProject("PrefabAutoSyncAllScenes", projectDir);
    ASSERT_NE(project, nullptr);

    AssetManager *am = AssetManager::GetInstance();
    ASSERT_NE(am, nullptr);

    // Build a simple Prefab in memory and serialize it
    Ref<Prefab> prefab = CreateRef<Prefab>(project.get());
    Entity pRoot = SceneManager::CreateEmptyEntity(prefab->GetPrefabScene().get(), "PropRoot");
    Entity pChild = SceneManager::CreateEmptyEntity(prefab->GetPrefabScene().get(), "ChildOldName");
    pChild.GetComponent<TransformComponent>().local.translation = glm::vec3(1.0f, 0.0f, 0.0f);
    SceneManager::AddChild(prefab->GetPrefabScene().get(), pRoot, pChild);
    prefab->SetRootEntityUUID(pRoot.GetUUID());
    prefab->GetPrefabScene()->UpdateTransforms(0.0f);

    const std::filesystem::path prefabPath = project->GetAssetDirectory() / "Prefabs" / "PropRoot.ixprefab";
    std::filesystem::create_directories(prefabPath.parent_path());
    AssetHandle prefabHandle = AssetHandle(ignite::UUID());
    prefab->handle = prefabHandle;
    am->SuppressWatchPath(prefabPath);
    ASSERT_TRUE(prefab->Serialize(prefabPath));
    am->AssignMetaData(prefabHandle, { project->GetProjectRelativeFilepath(prefabPath), AssetType::Prefab });
    am->AssignAsset(prefabHandle, prefab);

    // Open Scene in memory + two separate .ixscene files on disk
    Ref<Scene> openScene = Scene::Create(project.get());
    Entity openInst = SceneManager::InstantiatePrefab(openScene.get(), prefab);
    openInst.GetComponent<TransformComponent>().local.translation = glm::vec3(10.0f, 0.0f, 0.0f);

    const std::filesystem::path scenesDir = project->GetAssetDirectory() / "Scenes";
    std::filesystem::create_directories(scenesDir);

    auto writeSceneWithPrefab = [&](const std::string &filename, const glm::vec3 &pos) -> std::filesystem::path
    {
        Ref<Scene> s = Scene::Create(project.get());
        Entity inst = SceneManager::InstantiatePrefab(s.get(), prefab);
        inst.GetComponent<TransformComponent>().local.translation = pos;
        s->UpdateTransforms(0.0f);

        const std::filesystem::path scenePath = scenesDir / filename;
        AssetHandle sh = AssetHandle(ignite::UUID());
        s->handle = sh;
        am->SuppressWatchPath(scenePath);
        SceneSerializer serializer(s, project.get());
        EXPECT_TRUE(serializer.Serialize(scenePath));
        am->AssignMetaData(sh, { project->GetProjectRelativeFilepath(scenePath), AssetType::Scene });
        return scenePath;
    };

    const std::filesystem::path levelAPath = writeSceneWithPrefab("LevelA.ixscene", glm::vec3(20.0f, 0.0f, 0.0f));
    const std::filesystem::path levelBPath = writeSceneWithPrefab("LevelB.ixscene", glm::vec3(30.0f, 0.0f, 0.0f));

    // Edit prefab template and save, then trigger project-wide sync
    pChild.GetComponent<IDComponent>().name = "ChildRenamedUpdated";
    pChild.GetComponent<TransformComponent>().local.translation = glm::vec3(5.0f, 2.0f, 0.0f);
    prefab->GetPrefabScene()->UpdateTransforms(0.0f);
    am->SuppressWatchPath(prefabPath);
    ASSERT_TRUE(prefab->Serialize(prefabPath));

    const size_t syncedCount = SceneManager::SyncAllPrefabInstancesAcrossProject(project.get(), prefabHandle, { openScene.get() }, prefab);
    EXPECT_GE(syncedCount, 3u);

    auto verifySceneUpdated = [&](Scene *s, const glm::vec3 &expectedRootPos)
    {
        ASSERT_NE(s, nullptr);
        Entity foundRoot;
        auto view = s->registry->view<PrefabComponent>();
        for (entt::entity e : view)
        {
            const auto &pc = view.get<PrefabComponent>(e);
            if (pc.prefabHandle == prefabHandle && pc.isRoot)
            {
                foundRoot = Entity{ e, s };
                break;
            }
        }
        ASSERT_TRUE(foundRoot.IsValid());
        EXPECT_NEAR(foundRoot.GetComponent<TransformComponent>().local.translation.x, expectedRootPos.x, 0.001f);
        const auto &children = foundRoot.GetComponent<IDComponent>().children;
        ASSERT_EQ(children.size(), 1u);
        Entity syncedChild = SceneManager::GetEntity(s, children[0]);
        ASSERT_TRUE(syncedChild.IsValid());
        EXPECT_EQ(syncedChild.GetName(), "ChildRenamedUpdated");
        EXPECT_NEAR(syncedChild.GetComponent<TransformComponent>().local.translation.x, 5.0f, 0.001f);
        EXPECT_NEAR(syncedChild.GetComponent<TransformComponent>().local.translation.y, 2.0f, 0.001f);
    };

    verifySceneUpdated(openScene.get(), glm::vec3(10.0f, 0.0f, 0.0f));

    Ref<Scene> diskLevelA = SceneSerializer::Deserialize(levelAPath, project.get());
    Ref<Scene> diskLevelB = SceneSerializer::Deserialize(levelBPath, project.get());
    verifySceneUpdated(diskLevelA.get(), glm::vec3(20.0f, 0.0f, 0.0f));
    verifySceneUpdated(diskLevelB.get(), glm::vec3(30.0f, 0.0f, 0.0f));

    Application::GetCommandManager()->ClearAll();
    openScene.reset();
    diskLevelA.reset();
    diskLevelB.reset();
    prefab.reset();
    Project::CloseActive();
    project.reset();
}

TEST(MeshPrefabImporter, SelectionOutlineColorDefaultsAndSupportsPrefabCyan)
{
    Ref<SceneRenderer> renderer = CreateRef<SceneRenderer>();
    ASSERT_NE(renderer, nullptr);

    const glm::vec4 defaultCol = renderer->GetSelectionOutlineColor();
    EXPECT_NEAR(defaultCol.r, 1.0f, 0.001f);
    EXPECT_NEAR(defaultCol.g, 0.5f, 0.001f);
    EXPECT_NEAR(defaultCol.b, 0.1f, 0.001f);

    renderer->SetSelectionOutlineColor(UI::Accent::Prefab);
    const glm::vec4 cyanCol = renderer->GetSelectionOutlineColor();
    EXPECT_NEAR(cyanCol.r, UI::Accent::Prefab.r, 0.001f);
    EXPECT_NEAR(cyanCol.g, UI::Accent::Prefab.g, 0.001f);
    EXPECT_NEAR(cyanCol.b, UI::Accent::Prefab.b, 0.001f);
    EXPECT_GT(cyanCol.b, cyanCol.r);

    renderer.reset();
}

TEST(MeshPrefabImporter, RawSourceModelsAreRejectedByRegistryAndNeverCopiedOnImport)
{
    Application::GetCommandManager()->ClearAll();
    std::filesystem::path projectDir;
    Ref<Project> project = CreateTempProject("NativeBinaryOnlyImport", projectDir);
    ASSERT_NE(project, nullptr);

    AssetManager *am = AssetManager::GetInstance();
    ASSERT_NE(am, nullptr);

    // 1. Raw source extensions must be rejected by AssetManager::ImportAsset
    EXPECT_TRUE(IsRawMeshSourceExtension(".fbx"));
    EXPECT_TRUE(IsRawMeshSourceExtension(".GLTF"));
    EXPECT_TRUE(IsRawMeshSourceExtension(".glb"));
    EXPECT_TRUE(IsRawMeshSourceExtension(".OBJ"));
    EXPECT_FALSE(IsRawMeshSourceExtension(".mesh"));
    EXPECT_FALSE(IsRawMeshSourceExtension(".skmesh"));

    const std::filesystem::path fakeFbx = project->GetAssetDirectory() / "raw_model.fbx";
    const std::filesystem::path fakeObj = project->GetAssetDirectory() / "raw_model.obj";
    std::filesystem::create_directories(fakeFbx.parent_path());
    {
        std::ofstream(fakeFbx) << "not-a-real-fbx";
        std::ofstream(fakeObj) << "v 0 0 0";
    }

    EXPECT_EQ(am->ImportAsset(fakeFbx), AssetHandle(0));
    EXPECT_EQ(am->ImportAsset(fakeObj), AssetHandle(0));

    // 2. ValidateAssetRegistry must skip and prune any raw source entries
    const AssetHandle staleRawHandle = AssetHandle(ignite::UUID());
    am->AssignMetaData(staleRawHandle, { project->GetProjectRelativeFilepath(fakeFbx), AssetType::Mesh });
    ASSERT_TRUE(am->IsAssetHandleValid(staleRawHandle));
    project->ValidateAssetRegistry();
    EXPECT_FALSE(am->IsAssetHandleValid(staleRawHandle));
    EXPECT_EQ(am->GetAssetHandle(fakeFbx), AssetHandle(0));
    EXPECT_EQ(am->GetAssetHandle(fakeObj), AssetHandle(0));

    std::error_code ec;
    std::filesystem::remove(fakeFbx, ec);
    std::filesystem::remove(fakeObj, ec);

    // 3. Importing an external model with default trackSourceAsset = false emits self-contained binaries
    //    and never copies the source model into destDir or watches it.
    if (std::filesystem::exists(kMilkTruckGlb))
    {
        const std::filesystem::path externalDir = projectDir / "ExternalSource";
        std::filesystem::create_directories(externalDir);
        const std::filesystem::path externalCopy = externalDir / "TruckSrc.glb";
        std::filesystem::copy_file(kMilkTruckGlb, externalCopy, std::filesystem::copy_options::overwrite_existing);

        const std::filesystem::path destDir = project->GetAssetDirectory() / "ImportedTruck";
        std::filesystem::create_directories(destDir);

        StaticMeshImportPayload payload{};
        payload.targetDirectory = destDir;
        payload.importMaterials = true;
        payload.importTextures = true;
        payload.combineMeshes = true;
        payload.generatePrefab = false;
        EXPECT_FALSE(payload.trackSourceAsset);

        AssetMetaData srcMeta{ externalCopy, AssetType::StaticMesh };
        const AssetHandle meshHandle = AssetHandle(ignite::UUID());
        Ref<StaticMesh> mesh = AssetImporter::ImportStaticMesh(meshHandle, srcMeta, am, payload);
        PumpMainThreadAndTextures();
        ASSERT_NE(mesh, nullptr);

        EXPECT_TRUE(mesh->GetSourcePath().empty());
        EXPECT_FALSE(am->IsMeshSourceWatched(meshHandle));

        bool foundNativeMesh = false;
        for (const auto &entry : std::filesystem::recursive_directory_iterator(destDir))
        {
            if (!entry.is_regular_file())
                continue;
            const std::string ext = entry.path().extension().string();
            EXPECT_FALSE(IsRawMeshSourceExtension(ext)) << "Raw source file leaked into destDir: " << entry.path();
            if (ext == ".mesh")
                foundNativeMesh = true;
        }
        EXPECT_TRUE(foundNativeMesh);

        // Delete the external source and verify the native .mesh deserializes self-contained
        std::filesystem::remove(externalCopy, ec);
        const std::filesystem::path nativeMeshPath = project->GetProjectFilepath(am->GetFilepath(meshHandle));
        Ref<StaticMesh> reloaded = StaticMesh::Deserialize(nativeMeshPath);
        ASSERT_NE(reloaded, nullptr);
        EXPECT_FALSE(reloaded->GetMeshInstances().empty());
        mesh.reset();
        reloaded.reset();
    }

    Application::GetCommandManager()->ClearAll();
    Project::CloseActive();
    project.reset();
}
