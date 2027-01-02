// Copyright (c) 2026 Evangelion Manuhutu

#include "shared_test_project.hpp"
#include <gtest/gtest.h>

#include "ignite/asset/asset_manager.hpp"
#include "ignite/core/application.hpp"
#include "ignite/core/device/device_manager.hpp"
#include "ignite/graphics/gi/global_sdf_clipmap.hpp"
#include "ignite/graphics/gi/mesh_card_builder.hpp"
#include "ignite/graphics/gi/mesh_sdf_baker.hpp"
#include "ignite/graphics/gi/scgi_hlbvh.hpp"
#include "ignite/graphics/gi/scgi_system.hpp"
#include "ignite/graphics/gi/scgi_types.hpp"
#include "ignite/graphics/gi/screen_probe_gi.hpp"
#include "ignite/graphics/gi/surface_cache_allocator.hpp"
#include "ignite/graphics/gi/surface_cache_lighting.hpp"
#include "ignite/graphics/gpu_upload_sync.hpp"
#include "ignite/graphics/render_graph.hpp"
#include "ignite/graphics/objects/material.hpp"
#include "ignite/graphics/objects/mesh.hpp"
#include "ignite/graphics/objects/mesh_builder.hpp"
#include "ignite/graphics/renderer.hpp"
#include "ignite/graphics/renderer/iscene_renderer.hpp"
#ifndef RENDER_MODE_SCGI_PATCHES
#define RENDER_MODE_SCGI_PATCHES 13
#define RENDER_MODE_SCGI_IRRADIANCE 14
#define RENDER_MODE_SCGI_CASCADES 15
#define RENDER_MODE_SCGI_RAY_HITS 16
#define RENDER_MODE_SCGI_DIFFUSE 17
#endif
#include "ignite/graphics/renderer/scene_renderer.hpp"
#include "ignite/project/project.hpp"
#include "ignite/scene/component.hpp"
#include "ignite/scene/icamera.hpp"
#include "ignite/scene/scene.hpp"
#include "ignite/scene/scene_manager.hpp"
#include "ignite/serializer/binary_serializer.hpp"
#include "ignite/serializer/scene_serializer.hpp"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/packing.hpp>
#include <glm/gtc/quaternion.hpp>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <unordered_set>
#include <vector>

namespace
{
    int8_t SampleVoxelNearest(const ignite::MeshSDFData &sdf, const glm::vec3 &localPos)
    {
        const glm::vec3 size = sdf.header.localBoundsMax - sdf.header.localBoundsMin;
        const glm::vec3 uvw = glm::clamp((localPos - sdf.header.localBoundsMin) / size, glm::vec3(0.0f), glm::vec3(0.9999f));
        const uint32_t res = sdf.header.resolution;
        const uint32_t x = static_cast<uint32_t>(uvw.x * static_cast<float>(res));
        const uint32_t y = static_cast<uint32_t>(uvw.y * static_cast<float>(res));
        const uint32_t z = static_cast<uint32_t>(uvw.z * static_cast<float>(res));
        return sdf.voxels[(static_cast<size_t>(z) * res + y) * res + x];
    }

    float DecodeSDF(const ignite::MeshSDFData &sdf, const glm::vec3 &localPos)
    {
        return (static_cast<float>(SampleVoxelNearest(sdf, localPos)) / 127.0f) * sdf.header.maxDistance;
    }

    uint64_t PackVoxelKey(const glm::ivec3 &v)
    {
        return (static_cast<uint64_t>(v.x & 0xFFFFF) << 40)
            | (static_cast<uint64_t>(v.y & 0xFFFFF) << 20)
            | static_cast<uint64_t>(v.z & 0xFFFFF);
    }
}

TEST(SCGIMeshCardsAndSDFTests, AABBCardsAndDegeneratePlaneSkipping)
{
    // Full 3D box -> 6 outward cards
    const ignite::AABB box = ignite::AABB::FromMinMax(glm::vec3(-1.0f, -2.0f, -3.0f), glm::vec3(1.0f, 2.0f, 3.0f));
    const auto boxCards = ignite::MeshCardBuilder::BuildCardsAABB(box);
    EXPECT_EQ(boxCards.size(), 6u);
    uint32_t mask = 0u;
    for (const auto &c : boxCards)
    {
        mask |= c.directionMask;
        EXPECT_NEAR(glm::length(c.localAxisX), 1.0f, 1e-4f);
        EXPECT_NEAR(glm::length(c.localAxisY), 1.0f, 1e-4f);
        EXPECT_NEAR(glm::length(c.localAxisZ), 1.0f, 1e-4f);
        EXPECT_NEAR(glm::dot(c.localAxisX, c.localAxisZ), 0.0f, 1e-4f);
        EXPECT_NEAR(glm::dot(c.localAxisY, c.localAxisZ), 0.0f, 1e-4f);
    }
    EXPECT_EQ(mask, 0x3Fu);

    // Thin flat plane in XZ -> skips +/-X and +/-Z zero-area faces, keeps +/-Y
    const ignite::AABB plane = ignite::AABB::FromMinMax(glm::vec3(-5.0f, 0.0f, -5.0f), glm::vec3(5.0f, 0.0f, 5.0f));
    const auto planeCards = ignite::MeshCardBuilder::BuildCardsAABB(plane);
    EXPECT_EQ(planeCards.size(), 2u);
}

TEST(SCGIMeshCardsAndSDFTests, AnalyticCubeAndSphereSDFSignAndDistance)
{
    // Unit cube [-0.5, 0.5]^3
    {
        ignite::MeshBuilder mb = ignite::MeshBuilder::CreateCube(glm::vec3(1.0f));
        Ref<ignite::StaticMesh> cube = mb.BuildStaticMesh("SCGITestCube", ignite::AssetHandle(0), false);
        ASSERT_NE(cube, nullptr);
        ASSERT_TRUE(ignite::MeshSDFBaker::BakeForStaticMesh(*cube, 24u));
        EXPECT_EQ(cube->GetSurfaceCacheCards().size(), 6u);

        const auto &sdf = cube->GetMeshSDF();
        ASSERT_TRUE(sdf.IsValid());
        EXPECT_LT(DecodeSDF(sdf, glm::vec3(0.0f)), -0.35f);
        EXPECT_NEAR(DecodeSDF(sdf, glm::vec3(0.5f, 0.0f, 0.0f)), 0.0f, 0.10f);
        EXPECT_GT(DecodeSDF(sdf, glm::vec3(0.65f, 0.0f, 0.0f)), 0.05f);
    }

    // Sphere radius 0.5
    {
        ignite::MeshBuilder mb = ignite::MeshBuilder::CreateSphere(0.5f, 16, 24);
        Ref<ignite::StaticMesh> sphere = mb.BuildStaticMesh("SCGITestSphere", ignite::AssetHandle(0), false);
        ASSERT_NE(sphere, nullptr);
        ASSERT_TRUE(ignite::MeshSDFBaker::BakeForStaticMesh(*sphere, 24u));

        const auto &sdf = sphere->GetMeshSDF();
        ASSERT_TRUE(sdf.IsValid());
        EXPECT_LT(DecodeSDF(sdf, glm::vec3(0.0f)), -0.35f);
        EXPECT_NEAR(DecodeSDF(sdf, glm::vec3(0.5f, 0.0f, 0.0f)), 0.0f, 0.10f);
        EXPECT_GT(DecodeSDF(sdf, glm::vec3(0.65f, 0.0f, 0.0f)), 0.05f);
    }
}

TEST(SCGIMeshSerializationTests, MSCGRoundTripAndLegacyAndUnknownVersionSkip)
{
    const std::filesystem::path tempDir = std::filesystem::temp_directory_path() / "ignite_scgi_tests";
    std::filesystem::create_directories(tempDir);
    const std::filesystem::path mscgPath = tempDir / "cube_mscg.mesh";
    const std::filesystem::path legacyPath = tempDir / "cube_legacy.mesh";
    const std::filesystem::path unknownVerPath = tempDir / "cube_unknown_mscg.mesh";

    ignite::MeshBuilder mb = ignite::MeshBuilder::CreateCube(glm::vec3(1.0f));
    Ref<ignite::StaticMesh> mesh = mb.BuildStaticMesh("RoundTripCube", ignite::AssetHandle(0), false);
    ASSERT_NE(mesh, nullptr);

    // 1. Legacy .mesh without MSCG tail chunk loads cleanly
    ASSERT_TRUE(mesh->Serialize(legacyPath));
    Ref<ignite::StaticMesh> legacyLoaded = ignite::StaticMesh::Deserialize(legacyPath);
    ASSERT_NE(legacyLoaded, nullptr);
    EXPECT_FALSE(legacyLoaded->HasSurfaceCacheData());

    // 2. Bake cards + SDF and round-trip via MSCG chunk
    ASSERT_TRUE(ignite::MeshSDFBaker::BakeForStaticMesh(*mesh, 16u));
    ASSERT_TRUE(mesh->Serialize(mscgPath));
    Ref<ignite::StaticMesh> loaded = ignite::StaticMesh::Deserialize(mscgPath);
    ASSERT_NE(loaded, nullptr);
    ASSERT_EQ(loaded->GetSurfaceCacheCards().size(), mesh->GetSurfaceCacheCards().size());
    ASSERT_TRUE(loaded->GetMeshSDF().IsValid());
    EXPECT_EQ(loaded->GetMeshSDF().header.resolution, 16u);
    EXPECT_EQ(loaded->GetMeshSDF().voxels, mesh->GetMeshSDF().voxels);

    // 3. Unknown future MSCG chunk version is cleanly skipped
    {
        std::filesystem::copy_file(legacyPath, unknownVerPath, std::filesystem::copy_options::overwrite_existing);
        std::ofstream out(unknownVerPath, std::ios::binary | std::ios::app);
        const uint32_t magic = ignite::kMeshSCGIMagic;
        const uint32_t version = 99u;
        const uint32_t payloadBytes = 12u;
        const uint8_t junk[12] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12 };
        out.write(reinterpret_cast<const char *>(&magic), sizeof(magic));
        out.write(reinterpret_cast<const char *>(&version), sizeof(version));
        out.write(reinterpret_cast<const char *>(&payloadBytes), sizeof(payloadBytes));
        out.write(reinterpret_cast<const char *>(junk), sizeof(junk));
    }
    Ref<ignite::StaticMesh> skipped = ignite::StaticMesh::Deserialize(unknownVerPath);
    ASSERT_NE(skipped, nullptr);
    EXPECT_FALSE(skipped->HasSurfaceCacheData());

    std::error_code ec;
    std::filesystem::remove_all(tempDir, ec);
}

TEST(SCGIBuddyAtlasAllocatorTests, SplitCoalesceNonOverlapAndLRUEviction)
{
    ignite::SurfaceCachePageAllocator alloc(256u, 32u, 128u);
    EXPECT_TRUE(alloc.ValidateIntegrity());

    // Allocate mixed 128, 64, and 32 tiles filling the 256x256 atlas completely
    ignite::SurfaceCachePage p{};
    ASSERT_TRUE(alloc.Allocate(1, 128u, 1, p));
    ASSERT_TRUE(alloc.Allocate(2, 64u, 1, p));
    ASSERT_TRUE(alloc.Allocate(3, 64u, 1, p));
    ASSERT_TRUE(alloc.Allocate(4, 32u, 1, p));
    ASSERT_TRUE(alloc.Allocate(5, 32u, 1, p));
    EXPECT_TRUE(alloc.ValidateIntegrity());

    // Freeing all pages must coalesce cleanly back to 0 allocated texels
    EXPECT_TRUE(alloc.Free(4));
    EXPECT_TRUE(alloc.Free(5));
    EXPECT_TRUE(alloc.Free(2));
    EXPECT_TRUE(alloc.Free(3));
    EXPECT_TRUE(alloc.Free(1));
    EXPECT_EQ(alloc.GetAllocatedPageCount(), 0u);
    EXPECT_EQ(alloc.GetAllocatedTexels(), 0u);
    EXPECT_TRUE(alloc.ValidateIntegrity());

    // Fill 4 root 128x128 blocks at frames 1..4, then allocate a 5th -> evicts LRU (key 10)
    ASSERT_TRUE(alloc.Allocate(10, 128u, 1, p));
    ASSERT_TRUE(alloc.Allocate(11, 128u, 2, p));
    ASSERT_TRUE(alloc.Allocate(12, 128u, 3, p));
    ASSERT_TRUE(alloc.Allocate(13, 128u, 4, p));
    ASSERT_TRUE(alloc.Allocate(14, 128u, 5, p));
    EXPECT_EQ(alloc.Find(10), nullptr);
    EXPECT_NE(alloc.Find(14), nullptr);
    EXPECT_TRUE(alloc.ValidateIntegrity());

    // UV rect must stay strictly inside [0, 1] and inset from tile border
    glm::vec2 uvMin, uvSize;
    alloc.ComputeTileUVRect(*alloc.Find(14), uvMin, uvSize);
    EXPECT_GE(uvMin.x, 0.0f);
    EXPECT_GE(uvMin.y, 0.0f);
    EXPECT_LE(uvMin.x + uvSize.x, 1.0f);
    EXPECT_LE(uvMin.y + uvSize.y, 1.0f);
}

TEST(SCGIGlobalSDFScrollTests, NonOverlappingSlabsAndTeleportRebuild)
{
    constexpr int32_t kDim = 16;
    std::vector<ignite::VoxelBox> boxes;

    // 1. No shift -> no dirty boxes
    ignite::GlobalSDFClipmap::ComputeScrollDirtyRegions({ 0, 0, 0 }, { 0, 0, 0 }, kDim, boxes);
    EXPECT_TRUE(boxes.empty());

    // 2. 1-axis shift (+3 X) -> 1 slab of width 3
    ignite::GlobalSDFClipmap::ComputeScrollDirtyRegions({ 0, 0, 0 }, { 3, 0, 0 }, kDim, boxes);
    ASSERT_EQ(boxes.size(), 1u);
    EXPECT_EQ(boxes[0].minVoxel, glm::ivec3(16, 0, 0));
    EXPECT_EQ(boxes[0].sizeVoxel, glm::ivec3(3, 16, 16));

    // 3. 3-axis shift (+2, -3, +1) -> exact non-overlapping union covering all newly exposed voxels
    const glm::ivec3 prev(0, 0, 0);
    const glm::ivec3 curr(2, -3, 1);
    ignite::GlobalSDFClipmap::ComputeScrollDirtyRegions(prev, curr, kDim, boxes);
    ASSERT_EQ(boxes.size(), 3u);

    std::unordered_set<uint64_t> covered;
    for (const auto &b : boxes)
    {
        for (int z = b.minVoxel.z; z < b.minVoxel.z + b.sizeVoxel.z; ++z)
            for (int y = b.minVoxel.y; y < b.minVoxel.y + b.sizeVoxel.y; ++y)
                for (int x = b.minVoxel.x; x < b.minVoxel.x + b.sizeVoxel.x; ++x)
                    EXPECT_TRUE(covered.insert(PackVoxelKey({ x, y, z })).second) << "Overlapping voxel in scroll slabs!";
    }

    size_t expectedNew = 0;
    for (int z = curr.z; z < curr.z + kDim; ++z)
    {
        for (int y = curr.y; y < curr.y + kDim; ++y)
        {
            for (int x = curr.x; x < curr.x + kDim; ++x)
            {
                const bool wasInside = (x >= prev.x && x < prev.x + kDim)
                    && (y >= prev.y && y < prev.y + kDim)
                    && (z >= prev.z && z < prev.z + kDim);
                if (!wasInside)
                {
                    ++expectedNew;
                    EXPECT_TRUE(covered.contains(PackVoxelKey({ x, y, z })));
                }
            }
        }
    }
    EXPECT_EQ(covered.size(), expectedNew);

    // 4. Large teleport -> single full rebuild box
    ignite::GlobalSDFClipmap::ComputeScrollDirtyRegions({ 0, 0, 0 }, { 12, 0, 0 }, kDim, boxes);
    ASSERT_EQ(boxes.size(), 1u);
    EXPECT_EQ(boxes[0].minVoxel, glm::ivec3(12, 0, 0));
    EXPECT_EQ(boxes[0].sizeVoxel, glm::ivec3(kDim));
}

TEST(SCGISettingsIsolationTests, GIBackendRoundTripAndAAIsolation)
{
    const std::filesystem::path tempPath = std::filesystem::temp_directory_path() / "ignite_scgi_settings_test.ign";

    ignite::SceneRenderSettings src;
    src.giBackend = ignite::GIBackend::SurfaceCacheGI;
    src.scgiIntensity = 1.75f;
    src.scgiBounceCount = 3;
    src.scgiTemporalStability = 0.95f;
    src.scgiRaysPerPatch = 8u;
    src.scgiBaseCellSize = 0.18f;
    src.scgiTraceBackend = 2;
    src.scgiEnableRIS = false;
    src.scgiPatchWarping = true;
    src.scgiResolveHalfRes = true;
    src.sampleMethod = ignite::SampleMethod::TAA;
    src.taaProperties.blendFactor = 0.08f;
    src.enableBloom = false;
    ASSERT_TRUE(src.SerializeToFile(tempPath));

    ignite::SceneRenderSettings dst;
    ASSERT_TRUE(dst.DeserializeFromFile(tempPath));
    EXPECT_EQ(dst.giBackend, ignite::GIBackend::SurfaceCacheGI);
    EXPECT_FLOAT_EQ(dst.scgiIntensity, 1.75f);
    EXPECT_EQ(dst.scgiBounceCount, 3);
    EXPECT_FLOAT_EQ(dst.scgiTemporalStability, 0.95f);
    EXPECT_EQ(dst.scgiRaysPerPatch, 8u);
    EXPECT_FLOAT_EQ(dst.scgiBaseCellSize, 0.18f);
    EXPECT_EQ(dst.scgiTraceBackend, 2);
    EXPECT_FALSE(dst.scgiEnableRIS);
    EXPECT_TRUE(dst.scgiPatchWarping);
    EXPECT_TRUE(dst.scgiResolveHalfRes);
    EXPECT_EQ(dst.sampleMethod, ignite::SampleMethod::TAA);
    EXPECT_NEAR(dst.taaProperties.blendFactor, 0.08f, 1e-4f);
    EXPECT_FALSE(dst.enableBloom);

    std::error_code ec;
    std::filesystem::remove(tempPath, ec);
}

TEST(SCGIGPUPipelineTests, CardCaptureGlobalSDFAndDebugViews)
{
    auto *dm = ignite::DeviceManager::GetInstance();
    if (!dm || !dm->GetDevice())
    {
        GTEST_SKIP() << "No active GPU device available";
    }

    const std::filesystem::path tempDir = ignite::test::SharedTestProjectManager::GetSubdir(
        ignite::test::RenderingAndGITestTag::Name, "IgniteSCGIGPUPipelineTest");
    std::error_code ec;
    std::filesystem::create_directories(tempDir / "Assets", ec);

    Ref<ignite::Project> project = ignite::test::SharedTestProjectManager::EnsureProject(
        ignite::test::RenderingAndGITestTag::Name,
        ignite::test::RenderingAndGITestTag::GenerateCSharpProject);
    ASSERT_NE(project, nullptr);

    ignite::AssetManager *assetManager = ignite::AssetManager::GetInstance();
    ASSERT_NE(assetManager, nullptr);
    assetManager->SetActiveProject(project);

    Ref<ignite::Scene> scene = CreateRef<ignite::Scene>(project.get());
    project->SetActiveScene(scene);

    Ref<ignite::Material> mat = CreateRef<ignite::Material>();
    mat->name = "SCGITestMat";
    mat->gpuData.baseColorFactor = glm::vec4(0.8f, 0.3f, 0.25f, 1.0f);
    mat->gpuData.roughnessFactor = 0.8f;
    mat->SetType(ignite::MaterialType::Opaque);
    mat->SetReadyFlag(true);
    mat->SetDirtyFlag(true);
    const ignite::AssetHandle matHandle(9700001ULL);
    assetManager->AssignAsset(matHandle, mat);

    auto addPrim = [&](const std::string &name, ignite::EMeshType type, const glm::vec3 &pos, const glm::vec3 &scale, ignite::EntityMobility mobility) -> ignite::Entity
    {
        ignite::Entity e = ignite::SceneManager::CreateEntity(scene.get(), name, ignite::EntityType_Node);
        auto &tr = e.GetComponent<ignite::TransformComponent>();
        tr.local.translation = pos;
        tr.local.scale = scale;
        tr.world = tr.local;
        tr.dirty = true;

        auto &rc = e.GetComponent<ignite::RenderingComponent>();
        rc.visible = true;
        rc.contributeGI = true;
        rc.receiveGI = true;
        rc.mobility = mobility;

        auto &smc = e.AddComponent<ignite::StaticMeshComponent>();
        smc.handle = ignite::Renderer::GetDefaultMeshHandle(type);
        smc.materialOverrides.push_back(matHandle);
        return e;
    };

    addPrim("StaticFloor", ignite::EMeshType::CUBE, glm::vec3(0.0f, -0.5f, 0.0f), glm::vec3(10.0f, 1.0f, 10.0f), ignite::EntityMobility::Static);
    ignite::Entity movableSphere = addPrim("MovableSphere", ignite::EMeshType::SPHERE, glm::vec3(0.0f, 1.0f, 0.0f), glm::vec3(1.5f), ignite::EntityMobility::Movable);

    {
        Ref<ignite::Material> emMat = CreateRef<ignite::Material>();
        emMat->name = "SCGIEmissiveMat";
        emMat->gpuData.baseColorFactor = glm::vec4(0.9f, 0.85f, 0.7f, 1.0f);
        emMat->gpuData.emissiveFactor = glm::vec4(1.0f, 0.5f, 0.15f, 2.0f);
        emMat->gpuData.emissionLuminance = 2.0f;
        emMat->SetType(ignite::MaterialType::Opaque);
        emMat->SetReadyFlag(true);
        emMat->SetDirtyFlag(true);
        const ignite::AssetHandle emHandle(9700002ULL);
        assetManager->AssignAsset(emHandle, emMat);

        ignite::Entity emCube = addPrim("EmissiveCube", ignite::EMeshType::CUBE, glm::vec3(-2.5f, 1.0f, -1.0f), glm::vec3(1.0f), ignite::EntityMobility::Static);
        emCube.GetComponent<ignite::StaticMeshComponent>().materialOverrides[0] = emHandle;

        ignite::Entity ptEnt = ignite::SceneManager::CreateEntity(scene.get(), "TestPointLight", ignite::EntityType_Node);
        auto &ptr = ptEnt.GetComponent<ignite::TransformComponent>();
        ptr.local.translation = glm::vec3(2.0f, 2.5f, 1.0f);
        ptr.world = ptr.local;
        ptr.dirty = true;
        auto &pl = ptEnt.AddComponent<ignite::PointLightComponent>();
        pl.color = glm::vec4(0.4f, 0.7f, 1.0f, 1.0f);
        pl.intensity = 6.0f;
        pl.range = 12.0f;
        pl.castShadow = false;
    }

    {
        ignite::Entity lightEnt = ignite::SceneManager::CreateEntity(scene.get(), "Sun", ignite::EntityType_Node);
        auto &ltr = lightEnt.GetComponent<ignite::TransformComponent>();
        ltr.local.rotation = glm::angleAxis(glm::radians(-45.0f), glm::vec3(1.0f, 0.0f, 0.0f));
        ltr.world = ltr.local;
        ltr.dirty = true;
        auto &dl = lightEnt.AddComponent<ignite::DirectionalLightComponent>();
        dl.color = glm::vec4(1.0f);
        dl.intensity = 2.5f;
        dl.cascadeShadow = false;
    }

    scene->UpdateTransforms(0.016f);

    ignite::ICamera camera;
    camera.fov = 55.0f;
    camera.nearPlane = 0.1f;
    camera.farPlane = 100.0f;
    camera.position = glm::vec3(0.0f, 2.5f, 5.0f);
    camera.SetView(glm::lookAt(camera.position, glm::vec3(0.0f, 0.5f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f)));
    camera.UpdateProjection(320, 240);

    Ref<ignite::SceneRenderer> sceneRenderer = CreateRef<ignite::SceneRenderer>();
    sceneRenderer->SetActiveScene(scene);
    sceneRenderer->sceneRenderSettings.giBackend = ignite::GIBackend::SurfaceCacheGI;
    sceneRenderer->sceneRenderSettings.enableSSR = true;
    sceneRenderer->sceneRenderSettings.enableDepthPrepass = true;
    sceneRenderer->sceneRenderSettings.sampleMethod = ignite::SampleMethod::FXAA;
    sceneRenderer->ResizeFramebuffer(&camera, 320, 240);

    ignite::Renderer *renderer = ignite::Application::GetInstance()->GetRenderer();
    ASSERT_NE(renderer, nullptr);

    uint64_t frameIdx = 1;
    auto renderMode = [&](int mode)
    {
        sceneRenderer->SetRenderMode(mode);
        renderer->BeginFrame(frameIdx++);
        sceneRenderer->BeginFrame();
        sceneRenderer->Render(&camera, ignite::Renderer::GetCurrentFrameContext(), false);
    };

    // Frame 1: Full 5D Patch SCGI (Auto / RayQuery if supported) + bounceCount=1
    sceneRenderer->sceneRenderSettings.scgiTraceBackend = 0;
    sceneRenderer->sceneRenderSettings.scgiBounceCount = 1;
    renderMode(RENDER_MODE_COLOR);
    renderMode(RENDER_MODE_COLOR);

    // Frame 3..7: Move movable mesh + bounceCount=3 + debug modes 13..17
    {
        auto &tr = movableSphere.GetComponent<ignite::TransformComponent>();
        tr.local.translation = glm::vec3(1.2f, 1.0f, -0.5f);
        tr.dirty = true;
        scene->UpdateTransforms(0.016f);
    }
    sceneRenderer->sceneRenderSettings.scgiBounceCount = 3;
    renderMode(RENDER_MODE_SCGI_PATCHES);
    renderMode(RENDER_MODE_SCGI_IRRADIANCE);
    renderMode(RENDER_MODE_SCGI_CASCADES);
    renderMode(RENDER_MODE_SCGI_RAY_HITS);
    renderMode(RENDER_MODE_SCGI_DIFFUSE);

    // Frame 8..9: Force Compute HLBVH fallback backend + bounceCount=3 + TAA + SSR
    sceneRenderer->sceneRenderSettings.scgiTraceBackend = 2;
    sceneRenderer->sceneRenderSettings.sampleMethod = ignite::SampleMethod::TAA;
    renderMode(RENDER_MODE_COLOR);
    renderMode(RENDER_MODE_COLOR);
    renderMode(RENDER_MODE_SCGI_RAY_HITS);

    // Frame 10: SCGI + MSAA 2x + SSR
    sceneRenderer->sceneRenderSettings.sampleMethod = ignite::SampleMethod::MSAA;
    sceneRenderer->sceneRenderSettings.msaaProperties.sampleCount = 2;
    renderMode(RENDER_MODE_COLOR);

    // Verify 5D Patch SCGIViewState diffuse output was allocated
    auto rt = sceneRenderer->GetRenderTarget(&camera);
    ASSERT_NE(rt, nullptr);
    ASSERT_NE(rt->scgiViewState, nullptr);
    EXPECT_TRUE(rt->scgiViewState->IsInitialized());
    EXPECT_NE(rt->scgiViewState->diffuseOutput, nullptr);

    ignite::GPUUploadSync::DeviceWaitIdle(dm->GetDevice());

    sceneRenderer->SetActiveScene(nullptr);
    sceneRenderer.reset();
    scene.reset();
    project->SetActiveScene(nullptr);
    assetManager->Reset();
    ignite::Texture::ClearRetiredStagingBuffers(0, true);
    project.reset();
    ignite::Project::CloseActive();
    std::filesystem::remove_all(tempDir, ec);
}

TEST(SCGILightingWorkItemTests, MixedTileSizesAndRoundRobinCoverage)
{
    std::vector<ignite::GPUCardDesc> cards(4);
    cards[0].atlasPagePacked = ignite::PackAtlasPage(true, ignite::TileSizeToTier(32u), 0u, 0u);
    cards[1].atlasPagePacked = ignite::PackAtlasPage(true, ignite::TileSizeToTier(64u), 32u, 0u);
    cards[2].atlasPagePacked = ignite::PackAtlasPage(true, ignite::TileSizeToTier(128u), 128u, 0u);
    cards[3].atlasPagePacked = 0u; // non-resident, must be skipped

    uint32_t cursor = 0u;
    std::vector<ignite::SurfaceCacheBlockItem> fullBlocks;
    std::vector<ignite::SurfaceCacheBlockItem> radBlocks;

    // Newly captured card 2 (128x128) + budget 2 -> card 2 prioritized (flag bit 0), then round-robin picks card 0 (32x32)
    ignite::SurfaceCacheLighting::BuildTileBlockLists(cards, { 2u }, 2u, cursor, fullBlocks, radBlocks);
    // 128x128 = 16x16 = 256 full blocks, 4x4 = 16 rad blocks? Wait: 128/4 = 32 probes / 8 = 4x4 = 16 rad blocks!
    // 32x32   = 4x4   = 16 full blocks,  32/4  = 8 probes / 8  = 1x1 = 1 rad block!
    EXPECT_EQ(fullBlocks.size(), 256u + 16u);
    EXPECT_EQ(radBlocks.size(), 16u + 1u);
    EXPECT_EQ(fullBlocks.front().cardIndex, 2u);
    EXPECT_EQ(fullBlocks.front().flags & 1u, 1u);
    EXPECT_EQ(fullBlocks.back().cardIndex, 0u);
    EXPECT_EQ(fullBlocks.back().flags & 1u, 0u);

    // Next frame with no newly captured cards picks card 1 (64x64 = 64 full, 4 rad) and wraps around to card 2
    ignite::SurfaceCacheLighting::BuildTileBlockLists(cards, {}, 1u, cursor, fullBlocks, radBlocks);
    EXPECT_EQ(fullBlocks.size(), 64u);
    EXPECT_EQ(radBlocks.size(), 4u);
    EXPECT_EQ(fullBlocks.front().cardIndex, 1u);
    EXPECT_EQ(fullBlocks.front().flags & 1u, 0u);
}

TEST(SCGIScreenProbeSHTests, HemisphereWhiteFurnaceAndCosineLobe)
{
    auto evalSH = [](const glm::vec4 coeff[9], const glm::vec3 &dir) -> glm::vec3
    {
        const glm::vec3 n = glm::normalize(dir);
        float b[9];
        b[0] = 0.28209479f;
        b[1] = 0.48860251f * n.y;
        b[2] = 0.48860251f * n.z;
        b[3] = 0.48860251f * n.x;
        b[4] = 1.09254843f * n.x * n.y;
        b[5] = 1.09254843f * n.y * n.z;
        b[6] = 0.31539157f * (3.0f * n.z * n.z - 1.0f);
        b[7] = 1.09254843f * n.x * n.z;
        b[8] = 0.54627422f * (n.x * n.x - n.y * n.y);
        glm::vec3 sum(0.0f);
        for (int i = 0; i < 9; ++i)
            sum += glm::vec3(coeff[i]) * b[i];
        return glm::max(sum, glm::vec3(0.0f));
    };

    constexpr uint32_t kW = 16u;
    constexpr uint32_t kH = 16u;
    std::vector<glm::vec3> uniformRad(kW * kH, glm::vec3(1.0f));
    const glm::vec3 N(0.0f, 1.0f, 0.0f);
    glm::vec4 coeff[9]{};
    ignite::ScreenProbeGI::ProjectHemisphereToSHL2(uniformRad, kW, kH, N, coeff);

    const glm::vec3 irrUp = evalSH(coeff, N);
    EXPECT_NEAR(irrUp.r, 1.0f, 0.03f);
    EXPECT_NEAR(irrUp.g, 1.0f, 0.03f);
    EXPECT_NEAR(irrUp.b, 1.0f, 0.03f);

    // Directional lobe concentrated near the pole must yield higher irradiance along +N than perpendicular
    std::vector<glm::vec3> poleRad(kW * kH, glm::vec3(0.0f));
    for (uint32_t y = 0u; y < kH; ++y)
    {
        for (uint32_t x = 0u; x < kW; ++x)
        {
            const float u = (static_cast<float>(x) + 0.5f) / static_cast<float>(kW) * 2.0f - 1.0f;
            const float v = (static_cast<float>(y) + 0.5f) / static_cast<float>(kH) * 2.0f - 1.0f;
            const float lx = (u + v) * 0.5f;
            const float ly = (u - v) * 0.5f;
            const float lz = std::max(1.0f - std::abs(lx) - std::abs(ly), 0.0f);
            if (lz > 0.7f)
                poleRad[y * kW + x] = glm::vec3(2.0f, 1.0f, 0.5f);
        }
    }
    ignite::ScreenProbeGI::ProjectHemisphereToSHL2(poleRad, kW, kH, N, coeff);
    const glm::vec3 eTop = evalSH(coeff, N);
    const glm::vec3 eSide = evalSH(coeff, glm::vec3(1.0f, 0.0f, 0.0f));
    EXPECT_GT(eTop.r, eSide.r * 1.5f);
    EXPECT_GT(eTop.r, eTop.g);
}

TEST(SCGIScalabilityPresetTests, PresetsRespectAAAndBloomIsolation)
{
    ignite::SceneRenderSettings s;
    s.sampleMethod = ignite::SampleMethod::TAA;
    s.taaProperties.blendFactor = 0.07f;
    s.fxaaProperties.subpixQuality = 0.42f;
    s.msaaProperties.sampleCount = 4;

    s.ApplyOverallScalability(ignite::ScalabilityLevel::Low);
    EXPECT_EQ(s.scgiAtlasSize, 1024u);
    EXPECT_EQ(s.scgiMaxTileSize, 64u);
    EXPECT_EQ(s.scgiActiveCascades, 2u);
    EXPECT_EQ(s.scgiBounceCount, 1);
    EXPECT_EQ(s.scgiRaysPerPatch, 2u);
    EXPECT_FALSE(s.scgiEnableRIS);
    EXPECT_FALSE(s.scgiResolveHalfRes);
    EXPECT_EQ(s.sampleMethod, ignite::SampleMethod::TAA);
    EXPECT_FLOAT_EQ(s.taaProperties.blendFactor, 0.07f);
    EXPECT_FLOAT_EQ(s.fxaaProperties.subpixQuality, 0.42f);
    EXPECT_EQ(s.msaaProperties.sampleCount, 4);

    s.ApplyOverallScalability(ignite::ScalabilityLevel::Medium);
    EXPECT_EQ(s.scgiAtlasSize, 2048u);
    EXPECT_EQ(s.scgiActiveCascades, 3u);
    EXPECT_EQ(s.scgiBounceCount, 1);
    EXPECT_EQ(s.scgiRaysPerPatch, 4u);
    EXPECT_TRUE(s.scgiEnableRIS);

    s.ApplyOverallScalability(ignite::ScalabilityLevel::High);
    EXPECT_EQ(s.scgiAtlasSize, 4096u);
    EXPECT_EQ(s.scgiActiveCascades, 4u);
    EXPECT_EQ(s.scgiBounceCount, 2);
    EXPECT_TRUE(s.scgiBouncePatchAlloc);

    s.ApplyOverallScalability(ignite::ScalabilityLevel::Ultra);
    EXPECT_EQ(s.scgiAtlasSize, 4096u);
    EXPECT_EQ(s.scgiActiveCascades, 4u);
    EXPECT_EQ(s.scgiBounceCount, 3);
    EXPECT_EQ(s.scgiRaysPerPatch, 8u);
    EXPECT_TRUE(s.scgiResolveHalfRes);
    EXPECT_EQ(s.sampleMethod, ignite::SampleMethod::TAA);

    ignite::PostProcessing pp;
    pp.enableBloom = true;
    s.enableBloom = false;
    s.SyncToScene(nullptr, nullptr);
    EXPECT_TRUE(pp.enableBloom);
}

TEST(SCGIAsyncComputeScheduleTests, FourPhaseForkOverlapJoin)
{
    ignite::RenderGraph rg;
    ignite::RGTextureDesc desc{};
    desc.width = 64;
    desc.height = 64;
    desc.format = nri::Format::RGBA16_SFLOAT;
    desc.isUAV = true;

    const auto csm = rg.CreateTexture("CSM", desc);
    const auto atlasAlb = rg.CreateTexture("AtlasAlbedo", desc);
    const auto sdf = rg.CreateTexture("GlobalSDF", desc);
    const auto direct = rg.CreateTexture("Direct", desc);
    const auto indirect = rg.CreateTexture("Indirect", desc);
    const auto finalRad = rg.CreateTexture("FinalRad", desc);
    const auto prepassDepth = rg.CreateTexture("PrepassDepth", desc);
    const auto minZ = rg.CreateTexture("MinZ", desc);
    const auto ssr = rg.CreateTexture("SSR", desc);
    const auto scgiDiff = rg.CreateTexture("SCGIDiff", desc);
    const auto sceneOut = rg.CreateTexture("SceneOut", desc);
    const auto conflictBuf = rg.CreateTexture("ConflictOut", desc);

    const uint32_t pShadow = rg.AddPass("Shadow", ignite::RGPassType::Graphics,
        [&](ignite::RGPassBuilder &b) { b.WriteDepth(csm); }, nullptr);
    const uint32_t pCard = rg.AddPass("CardCapture", ignite::RGPassType::Graphics,
        [&](ignite::RGPassBuilder &b) { b.WriteColor(atlasAlb); }, nullptr);
    const uint32_t pSdf = rg.AddPass("GlobalSDF", ignite::RGPassType::Compute,
        [&](ignite::RGPassBuilder &b) { b.UseAsyncCompute(true); b.WriteStorageTexture(sdf); }, nullptr);
    const uint32_t pDirect = rg.AddPass("Direct", ignite::RGPassType::Compute,
        [&](ignite::RGPassBuilder &b) { b.UseAsyncCompute(true); b.ReadDepthTexture(csm); b.ReadTexture(sdf); b.WriteStorageTexture(direct); }, nullptr);
    const uint32_t pRad = rg.AddPass("Radiosity", ignite::RGPassType::Compute,
        [&](ignite::RGPassBuilder &b) { b.UseAsyncCompute(true); b.ReadTexture(sdf); b.WriteStorageTexture(indirect); }, nullptr);
    const uint32_t pCombine = rg.AddPass("Combine", ignite::RGPassType::Compute,
        [&](ignite::RGPassBuilder &b) { b.UseAsyncCompute(true); b.ReadTexture(atlasAlb); b.ReadTexture(direct); b.ReadTexture(indirect); b.WriteStorageTexture(finalRad); }, nullptr);

    const uint32_t pPrepass = rg.AddPass("DepthPrepass", ignite::RGPassType::Graphics,
        [&](ignite::RGPassBuilder &b) { b.WriteDepth(prepassDepth); }, nullptr);
    const uint32_t pMinZ = rg.AddPass("MinZ", ignite::RGPassType::Compute,
        [&](ignite::RGPassBuilder &b) { b.ReadDepthTexture(prepassDepth); b.WriteStorageTexture(minZ); }, nullptr);
    const uint32_t pSSR = rg.AddPass("SSR", ignite::RGPassType::Compute,
        [&](ignite::RGPassBuilder &b) { b.ReadTexture(minZ); b.WriteStorageTexture(ssr); }, nullptr);

    // Independent pass that writes atlasAlb (WAR conflict with Async Combine reading atlasAlb) must be demoted to PostAsyncGraphics
    const uint32_t pConflict = rg.AddPass("AtlasMutate", ignite::RGPassType::Graphics,
        [&](ignite::RGPassBuilder &b) { b.WriteColor(atlasAlb); b.WriteColor(conflictBuf); b.HasSideEffects(); }, nullptr);

    const uint32_t pProbes = rg.AddPass("ScreenProbes", ignite::RGPassType::Compute,
        [&](ignite::RGPassBuilder &b) { b.ReadTexture(sdf); b.ReadTexture(finalRad); b.ReadDepthTexture(prepassDepth); b.WriteStorageTexture(scgiDiff); }, nullptr);
    const uint32_t pColor = rg.AddPass("ColorPass", ignite::RGPassType::Graphics,
        [&](ignite::RGPassBuilder &b) { b.ReadTexture(ssr); b.ReadTexture(scgiDiff); b.WriteColor(sceneOut); }, nullptr);

    rg.MarkOutput(sceneOut);
    rg.Compile(nullptr);

    EXPECT_TRUE(rg.HasAsyncComputeWork());
    EXPECT_EQ(rg.GetStats().asyncComputeWaves, 1u);
    EXPECT_EQ(rg.GetPassPhase(pShadow), ignite::RGExecutionPhase::PreAsyncGraphics);
    EXPECT_EQ(rg.GetPassPhase(pCard), ignite::RGExecutionPhase::PreAsyncGraphics);
    EXPECT_EQ(rg.GetPassPhase(pSdf), ignite::RGExecutionPhase::AsyncCompute);
    EXPECT_EQ(rg.GetPassPhase(pDirect), ignite::RGExecutionPhase::AsyncCompute);
    EXPECT_EQ(rg.GetPassPhase(pRad), ignite::RGExecutionPhase::AsyncCompute);
    EXPECT_EQ(rg.GetPassPhase(pCombine), ignite::RGExecutionPhase::AsyncCompute);
    EXPECT_EQ(rg.GetPassPhase(pPrepass), ignite::RGExecutionPhase::OverlappedGraphics);
    EXPECT_EQ(rg.GetPassPhase(pMinZ), ignite::RGExecutionPhase::OverlappedGraphics);
    EXPECT_EQ(rg.GetPassPhase(pSSR), ignite::RGExecutionPhase::OverlappedGraphics);
    EXPECT_EQ(rg.GetPassPhase(pConflict), ignite::RGExecutionPhase::PostAsyncGraphics);
    EXPECT_EQ(rg.GetPassPhase(pProbes), ignite::RGExecutionPhase::PostAsyncGraphics);
    EXPECT_EQ(rg.GetPassPhase(pColor), ignite::RGExecutionPhase::PostAsyncGraphics);
}

TEST(SCGIPatchHashTests, CascadesNormalBinsAndSentinelGuards)
{
    const glm::vec3 cam(0.0f, 0.0f, 0.0f);
    EXPECT_EQ(ignite::SelectSCGICascadeCPU(glm::vec3(1.0f, 0.0f, 0.0f), cam, 8.0f, 4u), 0u);
    EXPECT_EQ(ignite::SelectSCGICascadeCPU(glm::vec3(12.0f, 0.0f, 0.0f), cam, 8.0f, 4u), 1u);
    EXPECT_EQ(ignite::SelectSCGICascadeCPU(glm::vec3(24.0f, 0.0f, 0.0f), cam, 8.0f, 4u), 2u);
    EXPECT_EQ(ignite::SelectSCGICascadeCPU(glm::vec3(500.0f, 0.0f, 0.0f), cam, 8.0f, 4u), 3u);

    // 6 cardinal directions map to distinct bins [0..5]
    EXPECT_EQ(ignite::QuantizeNormal14CPU(glm::vec3(1.0f, 0.0f, 0.0f)), 0u);
    EXPECT_EQ(ignite::QuantizeNormal14CPU(glm::vec3(-1.0f, 0.0f, 0.0f)), 1u);
    EXPECT_EQ(ignite::QuantizeNormal14CPU(glm::vec3(0.0f, 1.0f, 0.0f)), 2u);
    EXPECT_EQ(ignite::QuantizeNormal14CPU(glm::vec3(0.0f, -1.0f, 0.0f)), 3u);
    EXPECT_EQ(ignite::QuantizeNormal14CPU(glm::vec3(0.0f, 0.0f, 1.0f)), 4u);
    EXPECT_EQ(ignite::QuantizeNormal14CPU(glm::vec3(0.0f, 0.0f, -1.0f)), 5u);

    // Diagonal directions map to [6..13]
    const uint32_t diagPos = ignite::QuantizeNormal14CPU(glm::normalize(glm::vec3(1.0f, 1.0f, 1.0f)));
    const uint32_t diagNeg = ignite::QuantizeNormal14CPU(glm::normalize(glm::vec3(-1.0f, -1.0f, -1.0f)));
    EXPECT_GE(diagPos, 6u);
    EXPECT_LE(diagPos, 13u);
    EXPECT_GE(diagNeg, 6u);
    EXPECT_LE(diagNeg, 13u);
    EXPECT_NE(diagPos, diagNeg);

    // Single 32-bit packed key never emits empty (0) or tombstone (0xFFFFFFFF) sentinels
    for (int i = -10; i <= 10; ++i)
    {
        uint32_t keyLo = 0u, keyHi = 0u, casc = 0u, nbin = 0u;
        const glm::vec3 p(static_cast<float>(i) * 3.7f, static_cast<float>(-i) * 1.3f, static_cast<float>(i) * 5.1f);
        ignite::PackSCGIPatchKeyCPU(p, glm::vec3(0.0f, 1.0f, 0.0f), cam, 8.0f, 0.25f, 4u, keyLo, keyHi, casc, nbin);
        EXPECT_NE(keyLo, 0u);
        EXPECT_NE(keyLo, 0xFFFFFFFFu);
        EXPECT_EQ(keyHi, 0u);
        const uint32_t packedBin = (keyLo >> 28u) & 0xFu;
        EXPECT_GE(packedBin, 1u);
        EXPECT_LE(packedBin, 14u);
    }

    // Normal boundary nudge prevents Z-fighting on exact cell boundary planes (y = 0)
    {
        uint32_t kPos = 0u, kNeg = 0u, hi = 0u, c = 0u, nb = 0u;
        ignite::PackSCGIPatchKeyCPU(glm::vec3(1.1f,  1e-5f, 2.1f), glm::vec3(0.0f, 1.0f, 0.0f), cam, 8.0f, 0.25f, 4u, kPos, hi, c, nb);
        ignite::PackSCGIPatchKeyCPU(glm::vec3(1.1f, -1e-5f, 2.1f), glm::vec3(0.0f, 1.0f, 0.0f), cam, 8.0f, 0.25f, 4u, kNeg, hi, c, nb);
        EXPECT_EQ(kPos, kNeg);
    }
}

TEST(SCGIHLBVHTests, SAHBLASAndEmissiveCDF)
{
    // Cube geometry -> valid root covering [-0.5, 0.5]^3 and every triangle covered by leaves
    std::vector<ignite::SCGIVertex> verts = {
        { { -0.5f, -0.5f, -0.5f }, 0.0f, { 0.0f, 0.0f, -1.0f }, 0.0f },
        { {  0.5f, -0.5f, -0.5f }, 1.0f, { 0.0f, 0.0f, -1.0f }, 0.0f },
        { {  0.5f,  0.5f, -0.5f }, 1.0f, { 0.0f, 0.0f, -1.0f }, 1.0f },
        { { -0.5f,  0.5f, -0.5f }, 0.0f, { 0.0f, 0.0f, -1.0f }, 1.0f },
        { { -0.5f, -0.5f,  0.5f }, 0.0f, { 0.0f, 0.0f,  1.0f }, 0.0f },
        { {  0.5f, -0.5f,  0.5f }, 1.0f, { 0.0f, 0.0f,  1.0f }, 0.0f },
        { {  0.5f,  0.5f,  0.5f }, 1.0f, { 0.0f, 0.0f,  1.0f }, 1.0f },
        { { -0.5f,  0.5f,  0.5f }, 0.0f, { 0.0f, 0.0f,  1.0f }, 1.0f },
    };
    std::vector<uint32_t> indices = {
        0, 1, 2, 0, 2, 3, 4, 6, 5, 4, 7, 6,
        0, 4, 5, 0, 5, 1, 2, 6, 7, 2, 7, 3,
        0, 3, 7, 0, 7, 4, 1, 5, 6, 1, 6, 2
    };
    std::vector<ignite::SCGIBVHNode> nodes;
    std::vector<uint32_t> triIdx;
    ignite::SCGIHLBVH::BuildMeshBLAS(verts, indices, nodes, triIdx);
    ASSERT_FALSE(nodes.empty());
    EXPECT_EQ(triIdx.size(), 12u);
    EXPECT_LE(nodes[0].boundsMin.x, -0.499f);
    EXPECT_GE(nodes[0].boundsMax.x, 0.499f);

    uint32_t leafTriSum = 0u;
    for (const auto &n : nodes)
        leafTriSum += n.triCount;
    EXPECT_EQ(leafTriSum, 12u);

    // Emissive CDF monotonic and normalized to 1.0
    std::vector<ignite::SCGIEmissiveTriGPU> emTris(2);
    emTris[0].area = 2.0f;
    emTris[0].radiance = glm::vec3(1.0f, 1.0f, 1.0f);
    emTris[1].area = 6.0f;
    emTris[1].radiance = glm::vec3(1.0f, 1.0f, 1.0f);
    const float totalPow = ignite::SCGIHLBVH::BuildEmissiveCDF(emTris);
    EXPECT_GT(totalPow, 7.9f);
    EXPECT_NEAR(emTris[0].pdf, 0.25f, 1e-4f);
    EXPECT_NEAR(emTris[1].pdf, 0.75f, 1e-4f);
    EXPECT_NEAR(emTris[0].cdf, 0.25f, 1e-4f);
    EXPECT_NEAR(emTris[1].cdf, 1.0f, 1e-4f);
}

TEST(SCGIPatchSHTests, UniformHemisphereL1CosineConvolutionIsExact)
{
    const glm::vec3 N(0.0f, 1.0f, 0.0f);
    glm::vec4 cR(0.0f), cG(0.0f), cB(0.0f);
    constexpr int kSteps = 64;
    constexpr float kTwoPi = 6.28318530718f;
    const int totalSamples = kSteps * kSteps;
    const float w = kTwoPi / static_cast<float>(totalSamples);

    for (int iz = 0; iz < kSteps; ++iz)
    {
        const float z = (static_cast<float>(iz) + 0.5f) / static_cast<float>(kSteps);
        const float r = std::sqrt(std::max(0.0f, 1.0f - z * z));
        for (int ip = 0; ip < kSteps; ++ip)
        {
            const float phi = kTwoPi * (static_cast<float>(ip) + 0.5f) / static_cast<float>(kSteps);
            const glm::vec3 d(r * std::cos(phi), z, r * std::sin(phi));
            const glm::vec4 vb(0.28209479f, 0.48860251f * d.y, 0.48860251f * d.z, 0.48860251f * d.x);
            cR += vb * (1.0f * w);
            cG += vb * (0.5f * w);
            cB += vb * (0.25f * w);
        }
    }

    const glm::vec4 kConv(1.0f, 2.0f / 3.0f, 2.0f / 3.0f, 2.0f / 3.0f);
    cR *= kConv; cG *= kConv; cB *= kConv;
    const glm::vec4 vbN(0.28209479f, 0.48860251f * N.y, 0.48860251f * N.z, 0.48860251f * N.x);
    EXPECT_NEAR(glm::dot(cR, vbN), 1.0f, 0.01f);
    EXPECT_NEAR(glm::dot(cG, vbN), 0.5f, 0.01f);
    EXPECT_NEAR(glm::dot(cB, vbN), 0.25f, 0.01f);
}

TEST(SCGIGPUPipelineTests, NonZeroBounceRadiancePointLightAndSun)
{
    auto *dm = ignite::DeviceManager::GetInstance();
    if (!dm || !dm->GetDevice())
    {
        GTEST_SKIP() << "No active GPU device available";
    }

    const std::filesystem::path tempDir = ignite::test::SharedTestProjectManager::GetSubdir(
        ignite::test::RenderingAndGITestTag::Name, "IgniteSCGIRadianceReadbackTest");
    std::error_code ec;
    std::filesystem::create_directories(tempDir / "Assets", ec);

    Ref<ignite::Project> project = ignite::test::SharedTestProjectManager::EnsureProject(
        ignite::test::RenderingAndGITestTag::Name,
        ignite::test::RenderingAndGITestTag::GenerateCSharpProject);
    ASSERT_NE(project, nullptr);

    ignite::AssetManager *assetManager = ignite::AssetManager::GetInstance();
    ASSERT_NE(assetManager, nullptr);
    assetManager->SetActiveProject(project);

    Ref<ignite::Scene> scene = CreateRef<ignite::Scene>(project.get());
    project->SetActiveScene(scene);

    auto makeMat = [&](const char *name, const glm::vec3 &albedo, ignite::AssetHandle handle)
    {
        Ref<ignite::Material> mat = CreateRef<ignite::Material>();
        mat->name = name;
        mat->gpuData.baseColorFactor = glm::vec4(albedo, 1.0f);
        mat->gpuData.roughnessFactor = 0.85f;
        mat->SetType(ignite::MaterialType::Opaque);
        mat->SetReadyFlag(true);
        mat->SetDirtyFlag(true);
        assetManager->AssignAsset(handle, mat);
        return handle;
    };

    const ignite::AssetHandle whiteMat = makeMat("White", glm::vec3(0.85f, 0.85f, 0.85f), ignite::AssetHandle(9800001ULL));
    const ignite::AssetHandle redMat   = makeMat("Red",   glm::vec3(0.85f, 0.08f, 0.08f), ignite::AssetHandle(9800002ULL));
    const ignite::AssetHandle greenMat = makeMat("Green", glm::vec3(0.10f, 0.85f, 0.10f), ignite::AssetHandle(9800003ULL));
    const ignite::AssetHandle blueMat  = makeMat("Blue",  glm::vec3(0.35f, 0.15f, 0.90f), ignite::AssetHandle(9800004ULL));

    auto addBox = [&](const std::string &name, const glm::vec3 &pos, const glm::vec3 &scale, ignite::AssetHandle matHandle)
    {
        ignite::Entity e = ignite::SceneManager::CreateEntity(scene.get(), name, ignite::EntityType_Node);
        auto &tr = e.GetComponent<ignite::TransformComponent>();
        tr.local.translation = pos;
        tr.local.scale = scale;
        tr.world = tr.local;
        tr.dirty = true;

        auto &rc = e.GetComponent<ignite::RenderingComponent>();
        rc.visible = true;
        rc.contributeGI = true;
        rc.receiveGI = true;
        rc.mobility = ignite::EntityMobility::Static;

        auto &smc = e.AddComponent<ignite::StaticMeshComponent>();
        smc.handle = ignite::Renderer::GetDefaultMeshHandle(ignite::EMeshType::CUBE);
        smc.materialOverrides.push_back(matHandle);
        return e;
    };

    // Closed Cornell Box mirroring SCGI_Test.ixscene (floor top at y=+0.125 so (0,0,0) is INSIDE solid floor)
    addBox("Floor",     glm::vec3(0.0f, -0.125f, 1.5f), glm::vec3(6.0f, 0.5f, 7.5f), whiteMat);
    addBox("Ceiling",   glm::vec3(0.0f,  4.75f, 1.5f), glm::vec3(6.0f, 0.5f, 7.5f), whiteMat);
    addBox("LeftWall",  glm::vec3(-2.75f, 2.25f, 1.5f), glm::vec3(0.5f, 5.0f, 7.5f), redMat);
    addBox("RightWall", glm::vec3( 2.75f, 2.25f, 1.5f), glm::vec3(0.5f, 5.0f, 7.5f), blueMat);
    addBox("BackWall",  glm::vec3(0.0f,  2.25f, 5.0f), glm::vec3(6.0f, 5.0f, 0.5f), greenMat);
    addBox("CenterCube", glm::vec3(-0.7f, 0.7f, 0.8f), glm::vec3(1.1f, 1.4f, 1.1f), whiteMat);
    addBox("SmallCube",  glm::vec3( 1.0f, 0.5f, 1.2f), glm::vec3(0.9f, 1.0f, 0.9f), whiteMat);

    // Ceiling point light (NO DirectionalLight, NO WorldEnvironment)
    {
        ignite::Entity ptEnt = ignite::SceneManager::CreateEntity(scene.get(), "CeilingPointLight", ignite::EntityType_Node);
        auto &ptr = ptEnt.GetComponent<ignite::TransformComponent>();
        ptr.local.translation = glm::vec3(0.0f, 4.0f, 1.3f);
        ptr.world = ptr.local;
        ptr.dirty = true;
        auto &pl = ptEnt.AddComponent<ignite::PointLightComponent>();
        pl.color = glm::vec4(1.0f, 0.94f, 0.85f, 1.0f);
        pl.intensity = 14.0f;
        pl.range = 14.0f;
        pl.constantAttenuation = 1.0f;
        pl.linearAttenuation = 0.22f;
        pl.quadraticAttenuation = 0.20f;
        pl.castShadow = true;
    }

    scene->UpdateTransforms(0.016f);

    ignite::ICamera camera;
    camera.fov = 55.0f;
    camera.nearPlane = 0.1f;
    camera.farPlane = 200.0f;
    camera.position = glm::vec3(0.0f, 2.25f, -5.2f);
    camera.SetView(glm::lookAt(camera.position, glm::vec3(0.0f, 2.0f, 1.5f), glm::vec3(0.0f, 1.0f, 0.0f)));
    camera.UpdateProjection(320, 240);

    Ref<ignite::SceneRenderer> sceneRenderer = CreateRef<ignite::SceneRenderer>();
    sceneRenderer->SetActiveScene(scene);
    sceneRenderer->sceneRenderSettings.giBackend = ignite::GIBackend::SurfaceCacheGI;
    sceneRenderer->sceneRenderSettings.enableDepthPrepass = true;
    sceneRenderer->sceneRenderSettings.enableSSR = false;
    sceneRenderer->sceneRenderSettings.sampleMethod = ignite::SampleMethod::FXAA;
    sceneRenderer->sceneRenderSettings.scgiBounceCount = 3;
    sceneRenderer->sceneRenderSettings.scgiRaysPerPatch = 8u;
    sceneRenderer->sceneRenderSettings.scgiBaseCellSize = 0.25f;
    sceneRenderer->sceneRenderSettings.scgiEnableRIS = true;
    sceneRenderer->sceneRenderSettings.scgiEnableEmissiveMIS = true;
    sceneRenderer->sceneRenderSettings.scgiBouncePatchAlloc = true;
    sceneRenderer->sceneRenderSettings.scgiSpatialFilter = true;
    sceneRenderer->sceneRenderSettings.scgiPatchWarping = true;
    sceneRenderer->sceneRenderSettings.scgiResolveHalfRes = true;
    sceneRenderer->ResizeFramebuffer(&camera, 320, 240);

    ignite::Renderer *renderer = ignite::Application::GetInstance()->GetRenderer();
    ASSERT_NE(renderer, nullptr);

    const auto &nri = dm->GetCoreInterface();
    nri::Device *device = dm->GetDevice();

    auto readbackBuffer = [&](nri::Buffer *src, uint64_t bytes, std::vector<uint8_t> &out) -> bool
    {
        if (!src || bytes == 0)
            return false;
        nri::BufferDesc rbDesc{};
        rbDesc.size = bytes;
        rbDesc.usage = nri::BufferUsageBits::NONE;
        nri::Buffer *rb = nullptr;
        if (nri.CreateCommittedBuffer(*device, nri::MemoryLocation::HOST_READBACK, 1.0f, rbDesc, rb) != nri::Result::SUCCESS)
            return false;

        nri::CommandAllocator *alloc = nullptr;
        nri::CommandBuffer *cmd = nullptr;
        nri::Fence *fence = nullptr;
        bool ok = false;
        if (nri.CreateCommandAllocator(*dm->GetGraphicsQueue(), alloc) == nri::Result::SUCCESS
            && nri.CreateCommandBuffer(*alloc, cmd) == nri::Result::SUCCESS
            && nri.CreateFence(*device, {}, fence) == nri::Result::SUCCESS)
        {
            nri.BeginCommandBuffer(*cmd, nullptr);
            nri::BufferBarrierDesc pre{};
            pre.buffer = src;
            pre.before = { nri::AccessBits::SHADER_RESOURCE | nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER };
            pre.after = { nri::AccessBits::COPY_SOURCE, nri::StageBits::COPY };
            nri::BarrierDesc bd{};
            bd.buffers = &pre;
            bd.bufferNum = 1;
            nri.CmdBarrier(*cmd, bd);

            nri.CmdCopyBuffer(*cmd, *rb, 0, *src, 0, bytes);

            nri::BufferBarrierDesc post{};
            post.buffer = src;
            post.before = { nri::AccessBits::COPY_SOURCE, nri::StageBits::COPY };
            post.after = { nri::AccessBits::SHADER_RESOURCE | nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER };
            bd.buffers = &post;
            nri.CmdBarrier(*cmd, bd);
            nri.EndCommandBuffer(*cmd);

            {
                std::lock_guard<std::mutex> lock(ignite::GPUUploadSync::GetQueueMutex());
                nri::FenceSubmitDesc signal = { fence, 1 };
                nri::QueueSubmitDesc submit{};
                submit.commandBuffers = &cmd;
                submit.commandBufferNum = 1;
                submit.signalFences = &signal;
                submit.signalFenceNum = 1;
                nri.QueueSubmit(*dm->GetGraphicsQueue(), submit);
                nri.Wait(*fence, 1);
            }

            if (const void *mapped = nri.MapBuffer(*rb, 0, bytes))
            {
                out.resize(bytes);
                std::memcpy(out.data(), mapped, bytes);
                nri.UnmapBuffer(*rb);
                ok = true;
            }
        }
        if (fence) nri.DestroyFence(fence);
        if (cmd) nri.DestroyCommandBuffer(cmd);
        if (alloc) nri.DestroyCommandAllocator(alloc);
        nri.DestroyBuffer(rb);
        return ok;
    };

    uint64_t frameIdx = 1;
    auto inspectBackend = [&](int32_t backendPref, const char *label)
    {
        sceneRenderer->sceneRenderSettings.scgiTraceBackend = backendPref;
        if (auto *sys = sceneRenderer->GetSCGISystem())
            sys->ResetWorldCache();

        for (int f = 0; f < 4; ++f)
        {
            sceneRenderer->SetRenderMode(RENDER_MODE_COLOR);
            renderer->BeginFrame(frameIdx++);
            sceneRenderer->BeginFrame();
            sceneRenderer->Render(&camera, ignite::Renderer::GetCurrentFrameContext(), false);
        }
        ignite::GPUUploadSync::DeviceWaitIdle(device);

        const auto *sys = sceneRenderer->GetSCGISystem();
        ASSERT_NE(sys, nullptr);
        const auto &cache = sys->GetPatchCache();
        const auto &accel = sys->GetSceneAccel();

        std::vector<uint8_t> cntBytes, listBytes, metaBytes, rawBytes, sh0Bytes, sh1Bytes, hashBytes, stampBytes;
        ASSERT_TRUE(readbackBuffer(cache.GetActiveCountBuffer(), 16, cntBytes));
        uint32_t activeCount = 0;
        std::memcpy(&activeCount, cntBytes.data(), sizeof(uint32_t));

        ASSERT_TRUE(readbackBuffer(cache.GetActiveListBuffer(), uint64_t(ignite::kSCGIMaxPatches) * sizeof(uint32_t), listBytes));
        ASSERT_TRUE(readbackBuffer(cache.GetPatchMetaBuffer(), uint64_t(ignite::kSCGIMaxPatches) * sizeof(ignite::SCGIPatchMeta), metaBytes));
        ASSERT_TRUE(readbackBuffer(cache.GetPatchSHRawBuffer(), uint64_t(ignite::kSCGIMaxPatches) * sizeof(ignite::SCGIPatchSHL1), rawBytes));
        ASSERT_TRUE(readbackBuffer(cache.GetPatchSHBuffer(0), uint64_t(ignite::kSCGIMaxPatches) * sizeof(ignite::SCGIPatchSHL1), sh0Bytes));
        ASSERT_TRUE(readbackBuffer(cache.GetPatchSHBuffer(1), uint64_t(ignite::kSCGIMaxPatches) * sizeof(ignite::SCGIPatchSHL1), sh1Bytes));
        ASSERT_TRUE(readbackBuffer(cache.GetHashTableBuffer(), uint64_t(ignite::kSCGIHashCapacity) * sizeof(ignite::SCGIPatchHashSlot), hashBytes));
        ASSERT_TRUE(readbackBuffer(cache.GetActiveStampBuffer(), uint64_t(ignite::kSCGIMaxPatches) * sizeof(uint32_t), stampBytes));

        const auto *activeList = reinterpret_cast<const uint32_t *>(listBytes.data());
        const auto *metas = reinterpret_cast<const ignite::SCGIPatchMeta *>(metaBytes.data());
        const auto *raws = reinterpret_cast<const ignite::SCGIPatchSHL1 *>(rawBytes.data());
        const auto *sh0 = reinterpret_cast<const ignite::SCGIPatchSHL1 *>(sh0Bytes.data());
        const auto *sh1 = reinterpret_cast<const ignite::SCGIPatchSHL1 *>(sh1Bytes.data());
        const auto *hashes = reinterpret_cast<const ignite::SCGIPatchHashSlot *>(hashBytes.data());
        const auto *stamps = reinterpret_cast<const uint32_t *>(stampBytes.data());

        uint32_t nonEmptyHash = 0, nonZeroStamp = 0, nonZeroPos = 0, nonZeroLF = 0;
        for (uint32_t i = 0; i < ignite::kSCGIMaxPatches; ++i)
        {
            if (hashes[i].keyLo != 0u && hashes[i].keyLo != 0xFFFFFFFFu) ++nonEmptyHash;
            if (stamps[i] != 0u) ++nonZeroStamp;
            if (glm::dot(metas[i].worldPos, metas[i].worldPos) > 1e-6f) ++nonZeroPos;
            if (metas[i].lastFrameSeen != 0u) ++nonZeroLF;
        }
        std::unordered_set<uint32_t> uniqActive;
        for (uint32_t i = 0; i < std::min(activeCount, ignite::kSCGIMaxPatches); ++i)
            uniqActive.insert(activeList[i]);
        std::printf("\n[SCGI META STATS %s] nonEmptyHash=%u nonZeroStamp=%u nonZeroPos=%u nonZeroLF=%u uniqueActive=%zu\n",
            label, nonEmptyHash, nonZeroStamp, nonZeroPos, nonZeroLF, uniqActive.size());

        uint32_t rawNanInf = 0, sh0NanInf = 0, sh1NanInf = 0;
        uint32_t rawPosCount = 0, sh0PosCount = 0, sh1PosCount = 0;
        float maxRaw = 0.0f, maxSH0 = 0.0f, maxSH1 = 0.0f;
        uint32_t sampleCount = std::min(activeCount, ignite::kSCGIMaxPatches);

        auto checkSH = [](const ignite::SCGIPatchSHL1 &sh, uint32_t &nanInf, uint32_t &posCount, float &maxVal)
        {
            const float vals[16] = {
                sh.cR.x, sh.cR.y, sh.cR.z, sh.cR.w,
                sh.cG.x, sh.cG.y, sh.cG.z, sh.cG.w,
                sh.cB.x, sh.cB.y, sh.cB.z, sh.cB.w,
                sh.meta.x, sh.meta.y, sh.meta.z, sh.meta.w
            };
            bool bad = false;
            for (float v : vals)
            {
                if (!std::isfinite(v))
                    bad = true;
            }
            if (bad)
            {
                ++nanInf;
                return;
            }
            const float dc = sh.cR.x + sh.cG.x + sh.cB.x;
            if (dc > 1e-3f)
                ++posCount;
            maxVal = std::max(maxVal, dc);
        };

        for (uint32_t i = 0; i < sampleCount; ++i)
        {
            uint32_t idx = activeList[i];
            if (idx >= ignite::kSCGIMaxPatches)
                continue;
            checkSH(raws[idx], rawNanInf, rawPosCount, maxRaw);
            checkSH(sh0[idx], sh0NanInf, sh0PosCount, maxSH0);
            checkSH(sh1[idx], sh1NanInf, sh1PosCount, maxSH1);
        }

        std::printf("\n[SCGI READBACK %s] lastUsedRQ=%d instCount=%u activeCount=%u currSH=%u\n",
            label, sys->IsLastFrameRayQuery() ? 1 : 0, accel.GetInstanceCount(), activeCount, cache.GetCurrSHIndex());
        std::printf("  RawSH: pos=%u maxDC=%.5f nanInf=%u\n", rawPosCount, maxRaw, rawNanInf);
        std::printf("  SH[0]: pos=%u maxDC=%.5f nanInf=%u\n", sh0PosCount, maxSH0, sh0NanInf);
        std::printf("  SH[1]: pos=%u maxDC=%.5f nanInf=%u\n", sh1PosCount, maxSH1, sh1NanInf);
        for (uint32_t i = 0; i < std::min(sampleCount, 8u); ++i)
        {
            uint32_t idx = activeList[i];
            if (idx >= ignite::kSCGIMaxPatches) continue;
            const auto &m = metas[idx];
            const auto &r = raws[idx];
            const auto &s0 = sh0[idx];
            const auto &s1 = sh1[idx];
            std::printf("  [%u] patch=%u pos=(%.2f,%.2f,%.2f) n=(%.2f,%.2f,%.2f) sc=%u lf=%u | rawDC=(%.4f,%.4f,%.4f) m=(%.2f,%.2f,%.1f,%.1f) | sh0DC=(%.4f,%.4f,%.4f) m=(%.2f,%.2f,%.1f) | sh1DC=(%.4f,%.4f,%.4f) m=(%.2f,%.2f,%.1f)\n",
                i, idx, m.worldPos.x, m.worldPos.y, m.worldPos.z, m.worldNormal.x, m.worldNormal.y, m.worldNormal.z, m.sampleCount, m.lastFrameSeen,
                r.cR.x, r.cG.x, r.cB.x, r.meta.x, r.meta.y, r.meta.z, r.meta.w,
                s0.cR.x, s0.cG.x, s0.cB.x, s0.meta.x, s0.meta.y, s0.meta.z,
                s1.cR.x, s1.cG.x, s1.cB.x, s1.meta.x, s1.meta.y, s1.meta.z);
        }
        std::fflush(stdout);

        EXPECT_GT(activeCount, 0u) << label;
        EXPECT_EQ(activeCount, static_cast<uint32_t>(uniqActive.size())) << label;
        EXPECT_GE(nonZeroStamp, static_cast<uint32_t>(uniqActive.size())) << label;
        EXPECT_GE(nonZeroPos, static_cast<uint32_t>(uniqActive.size())) << label;
        EXPECT_GE(nonZeroLF, static_cast<uint32_t>(uniqActive.size())) << label;
        EXPECT_EQ(rawNanInf, 0u) << label;
        EXPECT_EQ(sh0NanInf, 0u) << label;
        EXPECT_EQ(sh1NanInf, 0u) << label;
        EXPECT_GT(rawPosCount, 0u) << label;
        EXPECT_GT(std::max(sh0PosCount, sh1PosCount), 0u) << label;
    };

    inspectBackend(0, "Auto/RayQuery");
    inspectBackend(2, "ComputeHLBVH");

    sceneRenderer->SetActiveScene(nullptr);
    sceneRenderer.reset();
    scene.reset();
    project->SetActiveScene(nullptr);
    assetManager->Reset();
    ignite::Texture::ClearRetiredStagingBuffers(0, true);
    project.reset();
    ignite::Project::CloseActive();
    std::filesystem::remove_all(tempDir, ec);
}

TEST(SCGIGPUPipelineTests, RealSCGITestSceneAndDebugReadback)
{
    auto *dm = ignite::DeviceManager::GetInstance();
    if (!dm || !dm->GetDevice())
    {
        GTEST_SKIP() << "No active GPU device available";
    }

    const std::filesystem::path projPath = ignite::test::StarterProjectDir("Hello") / "Hello.ixproj";
    const std::filesystem::path scenePath = ignite::test::StarterProjectDir("Hello") / "Assets/Scenes/SCGI_Test.ixscene";
    std::error_code ec;
    if (!std::filesystem::exists(projPath, ec) || !std::filesystem::exists(scenePath, ec))
    {
        GTEST_SKIP() << "Real Hello project / SCGI_Test.ixscene not found";
    }

    Ref<ignite::Project> project = ignite::Project::Deserialize(projPath);
    ASSERT_NE(project, nullptr);

    ignite::AssetManager *assetManager = ignite::AssetManager::GetInstance();
    ASSERT_NE(assetManager, nullptr);
    assetManager->SetActiveProject(project);

    Ref<ignite::Scene> scene = ignite::SceneSerializer::Deserialize(scenePath, project.get());
    ASSERT_NE(scene, nullptr);
    project->SetActiveScene(scene);

    // Ensure all static mesh and material assets referenced by SCGI_Test.ixscene are loaded before rendering
    if (scene->registry)
    {
        auto smView = scene->registry->view<ignite::StaticMeshComponent>();
        for (entt::entity e : smView)
        {
            const auto &smc = smView.get<ignite::StaticMeshComponent>(e);
            if (smc.handle != ignite::AssetHandle(0) && !ignite::Renderer::IsDefaultMeshHandle(smc.handle))
                assetManager->LoadAssetImmediate(smc.handle);
            for (const auto &mh : smc.materialOverrides)
            {
                if (mh != ignite::AssetHandle(0))
                    assetManager->LoadAssetImmediate(mh);
            }
        }
    }
    scene->UpdateTransforms(0.016f);

    constexpr uint32_t kWidth = 640u;
    constexpr uint32_t kHeight = 360u;

    ignite::ICamera camera;
    camera.fov = 55.0f;
    camera.nearPlane = 0.1f;
    camera.farPlane = 200.0f;
    camera.position = glm::vec3(0.36f, 2.25f, 8.2f);
    camera.SetView(glm::lookAt(camera.position, glm::vec3(0.36f, 2.0f, 1.8f), glm::vec3(0.0f, 1.0f, 0.0f)));
    camera.UpdateProjection(kWidth, kHeight);

    Ref<ignite::SceneRenderer> sceneRenderer = CreateRef<ignite::SceneRenderer>();
    sceneRenderer->SetActiveScene(scene);
    // Match StarterProjects/Hello/GameSettings.ign
    auto &rs = sceneRenderer->sceneRenderSettings;
    rs.giBackend = ignite::GIBackend::SurfaceCacheGI;
    rs.sampleMethod = ignite::SampleMethod::TAA;
    rs.enableDepthPrepass = true;
    rs.enableGPUCulling = true;
    rs.enableSSR = true;
    rs.enableAsyncCompute = true;
    rs.aoModeOverride = 2; // GTAO
    rs.scgiIntensity = 1.0f;
    rs.scgiBounceCount = 3;
    rs.scgiTemporalStability = 0.85f;
    rs.scgiRaysPerPatch = 8u;
    rs.scgiBaseCellSize = 0.25f;
    rs.scgiBaseHalfExtent = 10.0f;
    rs.scgiEnableRIS = true;
    rs.scgiEnableEmissiveMIS = true;
    rs.scgiBouncePatchAlloc = true;
    rs.scgiSpatialFilter = true;
    rs.scgiPatchWarping = true;
    rs.scgiResolveHalfRes = true;
    sceneRenderer->ResizeFramebuffer(&camera, kWidth, kHeight);

    ignite::Renderer *renderer = ignite::Application::GetInstance()->GetRenderer();
    ASSERT_NE(renderer, nullptr);

    const auto &nri = dm->GetCoreInterface();
    nri::Device *device = dm->GetDevice();

    auto readbackBuffer = [&](nri::Buffer *src, uint64_t bytes, std::vector<uint8_t> &out) -> bool
    {
        if (!src || bytes == 0)
            return false;
        nri::BufferDesc rbDesc{};
        rbDesc.size = bytes;
        rbDesc.usage = nri::BufferUsageBits::NONE;
        nri::Buffer *rb = nullptr;
        if (nri.CreateCommittedBuffer(*device, nri::MemoryLocation::HOST_READBACK, 1.0f, rbDesc, rb) != nri::Result::SUCCESS)
            return false;

        nri::CommandAllocator *alloc = nullptr;
        nri::CommandBuffer *cmd = nullptr;
        nri::Fence *fence = nullptr;
        bool ok = false;
        if (nri.CreateCommandAllocator(*dm->GetGraphicsQueue(), alloc) == nri::Result::SUCCESS
            && nri.CreateCommandBuffer(*alloc, cmd) == nri::Result::SUCCESS
            && nri.CreateFence(*device, {}, fence) == nri::Result::SUCCESS)
        {
            nri.BeginCommandBuffer(*cmd, nullptr);
            nri::BufferBarrierDesc pre{};
            pre.buffer = src;
            pre.before = { nri::AccessBits::SHADER_RESOURCE | nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER };
            pre.after = { nri::AccessBits::COPY_SOURCE, nri::StageBits::COPY };
            nri::BarrierDesc bd{};
            bd.buffers = &pre;
            bd.bufferNum = 1;
            nri.CmdBarrier(*cmd, bd);

            nri.CmdCopyBuffer(*cmd, *rb, 0, *src, 0, bytes);

            nri::BufferBarrierDesc post{};
            post.buffer = src;
            post.before = { nri::AccessBits::COPY_SOURCE, nri::StageBits::COPY };
            post.after = { nri::AccessBits::SHADER_RESOURCE | nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER };
            bd.buffers = &post;
            nri.CmdBarrier(*cmd, bd);
            nri.EndCommandBuffer(*cmd);

            {
                std::lock_guard<std::mutex> lock(ignite::GPUUploadSync::GetQueueMutex());
                nri::FenceSubmitDesc signal = { fence, 1 };
                nri::QueueSubmitDesc submit{};
                submit.commandBuffers = &cmd;
                submit.commandBufferNum = 1;
                submit.signalFences = &signal;
                submit.signalFenceNum = 1;
                nri.QueueSubmit(*dm->GetGraphicsQueue(), submit);
                nri.Wait(*fence, 1);
            }

            if (const void *mapped = nri.MapBuffer(*rb, 0, bytes))
            {
                out.resize(bytes);
                std::memcpy(out.data(), mapped, bytes);
                nri.UnmapBuffer(*rb);
                ok = true;
            }
        }
        if (fence) nri.DestroyFence(fence);
        if (cmd) nri.DestroyCommandBuffer(cmd);
        if (alloc) nri.DestroyCommandAllocator(alloc);
        nri.DestroyBuffer(rb);
        return ok;
    };

    auto readbackTexture = [&](const Ref<ignite::Texture> &tex, uint32_t &outW, uint32_t &outH, uint32_t &outRowPitch, nri::Format &outFmt, std::vector<uint8_t> &out) -> bool
    {
        if (!tex || !tex->GetHandle())
            return false;
        outW = static_cast<uint32_t>(std::max(tex->GetWidth(), 1));
        outH = static_cast<uint32_t>(std::max(tex->GetHeight(), 1));
        outFmt = tex->GetFormat();
        uint32_t bpp = 4u;
        if (outFmt == nri::Format::RGBA16_SFLOAT) bpp = 8u;
        else if (outFmt == nri::Format::R11_G11_B10_UFLOAT || outFmt == nri::Format::RGBA8_UNORM || outFmt == nri::Format::RGBA8_SRGB) bpp = 4u;
        else return false;

        outRowPitch = ((outW * bpp) + 255u) & ~255u;
        const uint64_t totalBytes = static_cast<uint64_t>(outRowPitch) * outH;

        nri::BufferDesc rbDesc{};
        rbDesc.size = totalBytes;
        rbDesc.usage = nri::BufferUsageBits::NONE;
        nri::Buffer *rb = nullptr;
        if (nri.CreateCommittedBuffer(*device, nri::MemoryLocation::HOST_READBACK, 1.0f, rbDesc, rb) != nri::Result::SUCCESS)
            return false;

        nri::CommandAllocator *alloc = nullptr;
        nri::CommandBuffer *cmd = nullptr;
        nri::Fence *fence = nullptr;
        bool ok = false;
        if (nri.CreateCommandAllocator(*dm->GetGraphicsQueue(), alloc) == nri::Result::SUCCESS
            && nri.CreateCommandBuffer(*alloc, cmd) == nri::Result::SUCCESS
            && nri.CreateFence(*device, {}, fence) == nri::Result::SUCCESS)
        {
            const nri::Layout curLayout = tex->GetCurrentLayout();
            const nri::AccessBits curAccess = tex->GetCurrentAccess();
            const nri::StageBits curStages = tex->GetCurrentStages();

            nri.BeginCommandBuffer(*cmd, nullptr);
            nri::TextureBarrierDesc pre{};
            pre.texture = tex->GetHandle();
            pre.before = { curAccess, curLayout, curStages };
            pre.after = { nri::AccessBits::COPY_SOURCE, nri::Layout::COPY_SOURCE, nri::StageBits::COPY };
            pre.mipOffset = 0; pre.mipNum = 1; pre.layerOffset = 0; pre.layerNum = 1; pre.planes = nri::PlaneBits::ALL;
            nri::BarrierDesc bd{};
            bd.textures = &pre; bd.textureNum = 1;
            nri.CmdBarrier(*cmd, bd);

            nri::TextureDataLayoutDesc dstLayout{};
            dstLayout.offset = 0;
            dstLayout.rowPitch = outRowPitch;
            dstLayout.slicePitch = static_cast<uint32_t>(totalBytes);
            nri::TextureRegionDesc srcRegion{};
            srcRegion.width = static_cast<nri::Dim_t>(outW);
            srcRegion.height = static_cast<nri::Dim_t>(outH);
            srcRegion.depth = 1;
            nri.CmdReadbackTextureToBuffer(*cmd, *rb, dstLayout, *tex->GetHandle(), srcRegion);

            nri::TextureBarrierDesc post = pre;
            post.before = pre.after;
            post.after = { curAccess, curLayout, curStages };
            bd.textures = &post;
            nri.CmdBarrier(*cmd, bd);
            nri.EndCommandBuffer(*cmd);

            {
                std::lock_guard<std::mutex> lock(ignite::GPUUploadSync::GetQueueMutex());
                nri::FenceSubmitDesc signal = { fence, 1 };
                nri::QueueSubmitDesc submit{};
                submit.commandBuffers = &cmd;
                submit.commandBufferNum = 1;
                submit.signalFences = &signal;
                submit.signalFenceNum = 1;
                nri.QueueSubmit(*dm->GetGraphicsQueue(), submit);
                nri.Wait(*fence, 1);
            }

            if (const void *mapped = nri.MapBuffer(*rb, 0, totalBytes))
            {
                out.resize(totalBytes);
                std::memcpy(out.data(), mapped, totalBytes);
                nri.UnmapBuffer(*rb);
                ok = true;
            }
        }
        if (fence) nri.DestroyFence(fence);
        if (cmd) nri.DestroyCommandBuffer(cmd);
        if (alloc) nri.DestroyCommandAllocator(alloc);
        nri.DestroyBuffer(rb);
        return ok;
    };

    auto decodeUFloat = [](uint32_t bits, uint32_t mantissaBits) -> float
    {
        const uint32_t exp = bits >> mantissaBits;
        const uint32_t mant = bits & ((1u << mantissaBits) - 1u);
        if (exp == 0u)
            return std::ldexp(static_cast<float>(mant), -14 - static_cast<int>(mantissaBits));
        if (exp == 31u)
            return (mant == 0u) ? std::numeric_limits<float>::infinity() : std::numeric_limits<float>::quiet_NaN();
        return std::ldexp(1.0f + static_cast<float>(mant) / static_cast<float>(1u << mantissaBits), static_cast<int>(exp) - 15);
    };

    auto decodeR11G11B10 = [&](uint32_t packed) -> glm::vec3
    {
        return glm::vec3(
            decodeUFloat(packed & 0x7FFu, 6u),
            decodeUFloat((packed >> 11u) & 0x7FFu, 6u),
            decodeUFloat((packed >> 22u) & 0x3FFu, 5u));
    };

    auto sampleRGBStats = [&](const std::vector<uint8_t> &bytes, uint32_t w, uint32_t h, uint32_t rowPitch, nri::Format fmt,
        bool centerOnly, uint32_t &outNonZero, uint32_t &outNanInf, glm::vec3 &outMaxRGB, glm::vec3 &outAvgRGB)
    {
        outNonZero = 0u;
        outNanInf = 0u;
        outMaxRGB = glm::vec3(0.0f);
        glm::dvec3 sum(0.0);
        uint32_t total = 0u;
        const uint32_t x0 = centerOnly ? (w / 4u) : 0u;
        const uint32_t x1 = centerOnly ? ((w * 3u) / 4u) : w;
        const uint32_t y0 = centerOnly ? (h / 4u) : 0u;
        const uint32_t y1 = centerOnly ? ((h * 3u) / 4u) : h;

        for (uint32_t y = y0; y < y1; ++y)
        {
            const uint8_t *row = bytes.data() + static_cast<size_t>(y) * rowPitch;
            for (uint32_t x = x0; x < x1; ++x)
            {
                glm::vec3 rgb(0.0f);
                if (fmt == nri::Format::R11_G11_B10_UFLOAT)
                {
                    uint32_t p = 0u;
                    std::memcpy(&p, row + x * 4u, 4u);
                    rgb = decodeR11G11B10(p);
                }
                else if (fmt == nri::Format::RGBA16_SFLOAT)
                {
                    uint16_t h4[4]{};
                    std::memcpy(h4, row + x * 8u, 8u);
                    rgb = glm::vec3(glm::unpackHalf1x16(h4[0]), glm::unpackHalf1x16(h4[1]), glm::unpackHalf1x16(h4[2]));
                }
                else
                {
                    rgb = glm::vec3(row[x * 4u + 0u] / 255.0f, row[x * 4u + 1u] / 255.0f, row[x * 4u + 2u] / 255.0f);
                }
                ++total;
                if (!std::isfinite(rgb.r) || !std::isfinite(rgb.g) || !std::isfinite(rgb.b))
                {
                    ++outNanInf;
                    continue;
                }
                if (rgb.r > 0.005f || rgb.g > 0.005f || rgb.b > 0.005f)
                    ++outNonZero;
                outMaxRGB = glm::max(outMaxRGB, rgb);
                sum += glm::dvec3(rgb);
            }
        }
        outAvgRGB = (total > 0u) ? glm::vec3(sum / static_cast<double>(total)) : glm::vec3(0.0f);
    };

    uint64_t frameIdx = 1;
    auto inspectRealScene = [&](int32_t backendPref, const char *label)
    {
        rs.scgiTraceBackend = backendPref;
        if (auto *sys = sceneRenderer->GetSCGISystem())
            sys->ResetWorldCache();

        for (int f = 0; f < 70; ++f)
        {
            sceneRenderer->SetRenderMode(RENDER_MODE_COLOR);
            renderer->BeginFrame(frameIdx++);
            sceneRenderer->BeginFrame();
            sceneRenderer->Render(&camera, ignite::Renderer::GetCurrentFrameContext(), false);
        }
        ignite::GPUUploadSync::DeviceWaitIdle(device);

        const auto *sys = sceneRenderer->GetSCGISystem();
        ASSERT_NE(sys, nullptr);
        const auto &cache = sys->GetPatchCache();
        const auto &accel = sys->GetSceneAccel();

        std::vector<uint8_t> cntBytes, listBytes, rawBytes, sh0Bytes, sh1Bytes;
        ASSERT_TRUE(readbackBuffer(cache.GetActiveCountBuffer(), 16, cntBytes));
        uint32_t activeCount = 0;
        std::memcpy(&activeCount, cntBytes.data(), sizeof(uint32_t));
        ASSERT_TRUE(readbackBuffer(cache.GetActiveListBuffer(), uint64_t(ignite::kSCGIMaxPatches) * sizeof(uint32_t), listBytes));
        ASSERT_TRUE(readbackBuffer(cache.GetPatchSHRawBuffer(), uint64_t(ignite::kSCGIMaxPatches) * sizeof(ignite::SCGIPatchSHL1), rawBytes));
        ASSERT_TRUE(readbackBuffer(cache.GetPatchSHBuffer(0), uint64_t(ignite::kSCGIMaxPatches) * sizeof(ignite::SCGIPatchSHL1), sh0Bytes));
        ASSERT_TRUE(readbackBuffer(cache.GetPatchSHBuffer(1), uint64_t(ignite::kSCGIMaxPatches) * sizeof(ignite::SCGIPatchSHL1), sh1Bytes));

        const auto *activeList = reinterpret_cast<const uint32_t *>(listBytes.data());
        const auto *raws = reinterpret_cast<const ignite::SCGIPatchSHL1 *>(rawBytes.data());
        const auto *sh0 = reinterpret_cast<const ignite::SCGIPatchSHL1 *>(sh0Bytes.data());
        const auto *sh1 = reinterpret_cast<const ignite::SCGIPatchSHL1 *>(sh1Bytes.data());

        std::unordered_set<uint32_t> uniqActive;
        uint32_t rawNanInf = 0, sh0NanInf = 0, sh1NanInf = 0;
        uint32_t rawPosCount = 0, sh0PosCount = 0, sh1PosCount = 0;
        float maxRaw = 0.0f, maxSH0 = 0.0f, maxSH1 = 0.0f;
        const uint32_t sampleCount = std::min(activeCount, ignite::kSCGIMaxPatches);

        auto checkSH = [](const ignite::SCGIPatchSHL1 &sh, uint32_t &nanInf, uint32_t &posCount, float &maxVal)
        {
            const float vals[16] = {
                sh.cR.x, sh.cR.y, sh.cR.z, sh.cR.w,
                sh.cG.x, sh.cG.y, sh.cG.z, sh.cG.w,
                sh.cB.x, sh.cB.y, sh.cB.z, sh.cB.w,
                sh.meta.x, sh.meta.y, sh.meta.z, sh.meta.w
            };
            for (float v : vals)
            {
                if (!std::isfinite(v)) { ++nanInf; return; }
            }
            const float dc = sh.cR.x + sh.cG.x + sh.cB.x;
            if (dc > 1e-3f) ++posCount;
            maxVal = std::max(maxVal, dc);
        };

        for (uint32_t i = 0; i < sampleCount; ++i)
        {
            uint32_t idx = activeList[i];
            if (idx >= ignite::kSCGIMaxPatches) continue;
            uniqActive.insert(idx);
            checkSH(raws[idx], rawNanInf, rawPosCount, maxRaw);
            checkSH(sh0[idx], sh0NanInf, sh0PosCount, maxSH0);
            checkSH(sh1[idx], sh1NanInf, sh1PosCount, maxSH1);
        }

        auto rt = sceneRenderer->GetRenderTarget(&camera);
        ASSERT_NE(rt, nullptr);
        ASSERT_NE(rt->scgiViewState, nullptr);
        ASSERT_NE(rt->scgiViewState->diffuseOutput, nullptr);

        uint32_t dw = 0, dh = 0, dPitch = 0, dNonZero = 0, dNanInf = 0;
        nri::Format dFmt = nri::Format::UNKNOWN;
        glm::vec3 dMax(0.0f), dAvg(0.0f);
        std::vector<uint8_t> dBytes;
        ASSERT_TRUE(readbackTexture(rt->scgiViewState->diffuseOutput, dw, dh, dPitch, dFmt, dBytes));
        sampleRGBStats(dBytes, dw, dh, dPitch, dFmt, false, dNonZero, dNanInf, dMax, dAvg);

        std::printf("\n[REAL SCGI_TEST %s] inst=%u emTris=%u emPow=%.3f lastRQ=%d active=%u uniq=%zu\n",
            label, accel.GetInstanceCount(), accel.GetEmissiveTriCount(), accel.GetEmissiveTotalPower(),
            sys->IsLastFrameRayQuery() ? 1 : 0, activeCount, uniqActive.size());
        std::printf("  RawSH: pos=%u maxDC=%.5f nanInf=%u\n", rawPosCount, maxRaw, rawNanInf);
        std::printf("  SH[0]: pos=%u maxDC=%.5f nanInf=%u\n", sh0PosCount, maxSH0, sh0NanInf);
        std::printf("  SH[1]: pos=%u maxDC=%.5f nanInf=%u\n", sh1PosCount, maxSH1, sh1NanInf);
        std::printf("  DiffuseOutput(%ux%u fmt=%u): nonZero=%u nanInf=%u max=(%.4f,%.4f,%.4f) avg=(%.4f,%.4f,%.4f)\n",
            dw, dh, static_cast<unsigned>(dFmt), dNonZero, dNanInf, dMax.r, dMax.g, dMax.b, dAvg.r, dAvg.g, dAvg.b);

        auto checkDebugComposite = [&](int mode, const char *modeName)
        {
            for (int f = 0; f < 2; ++f)
            {
                sceneRenderer->SetRenderMode(mode);
                renderer->BeginFrame(frameIdx++);
                sceneRenderer->BeginFrame();
                sceneRenderer->Render(&camera, ignite::Renderer::GetCurrentFrameContext(), false);
            }
            ignite::GPUUploadSync::DeviceWaitIdle(device);

            uint32_t cw = 0, ch = 0, cPitch = 0, cNonZero = 0, cNanInf = 0;
            nri::Format cFmt = nri::Format::UNKNOWN;
            glm::vec3 cMax(0.0f), cAvg(0.0f);
            std::vector<uint8_t> cBytes;
            ASSERT_TRUE(readbackTexture(rt->compositeRT->GetColorAttachment(0), cw, ch, cPitch, cFmt, cBytes));
            sampleRGBStats(cBytes, cw, ch, cPitch, cFmt, true, cNonZero, cNanInf, cMax, cAvg);
            std::printf("  Composite[%s](%ux%u fmt=%u): nonBlackCenter=%u nanInf=%u max=(%.4f,%.4f,%.4f) avgCenter=(%.4f,%.4f,%.4f)\n",
                modeName, cw, ch, static_cast<unsigned>(cFmt), cNonZero, cNanInf, cMax.r, cMax.g, cMax.b, cAvg.r, cAvg.g, cAvg.b);
            std::fflush(stdout);
            EXPECT_GT(cNonZero, 0u) << label << " " << modeName;
            EXPECT_EQ(cNanInf, 0u) << label << " " << modeName;
        };

        std::fflush(stdout);
        EXPECT_GT(activeCount, 0u) << label;
        EXPECT_GT(rawPosCount, 0u) << label;
        EXPECT_GT(std::max(sh0PosCount, sh1PosCount), 0u) << label;
        EXPECT_EQ(rawNanInf, 0u) << label;
        EXPECT_EQ(sh0NanInf, 0u) << label;
        EXPECT_EQ(sh1NanInf, 0u) << label;
        EXPECT_GT(dNonZero, 0u) << label;
        EXPECT_EQ(dNanInf, 0u) << label;

        checkDebugComposite(RENDER_MODE_SCGI_IRRADIANCE, "SCGI_IRRAD");
        checkDebugComposite(RENDER_MODE_SCGI_DIFFUSE, "SCGI_DIFF");
    };

    inspectRealScene(0, "Auto/RayQuery");
    inspectRealScene(2, "ComputeHLBVH");

    sceneRenderer->SetActiveScene(nullptr);
    sceneRenderer.reset();
    scene.reset();
    project->SetActiveScene(nullptr);
    assetManager->Reset();
    ignite::Texture::ClearRetiredStagingBuffers(0, true);
    project.reset();
    ignite::Project::CloseActive();
}

TEST(SCGIGPUPipelineTests, RealSponzaDefaultSceneReadback)
{
    auto *dm = ignite::DeviceManager::GetInstance();
    if (!dm || !dm->GetDevice())
    {
        GTEST_SKIP() << "No active GPU device available";
    }

    const std::filesystem::path projPath = ignite::test::StarterProjectDir("Hello") / "Hello.ixproj";
    const std::filesystem::path scenePath = ignite::test::StarterProjectDir("Hello") / "Assets/Scenes/Default.ixscene";
    std::error_code ec;
    if (!std::filesystem::exists(projPath, ec) || !std::filesystem::exists(scenePath, ec))
    {
        GTEST_SKIP() << "Real Hello project / Default.ixscene (Sponza) not found";
    }

    Ref<ignite::Project> project = ignite::Project::Deserialize(projPath);
    ASSERT_NE(project, nullptr);

    ignite::AssetManager *assetManager = ignite::AssetManager::GetInstance();
    ASSERT_NE(assetManager, nullptr);
    assetManager->SetActiveProject(project);

    Ref<ignite::Scene> scene = ignite::SceneSerializer::Deserialize(scenePath, project.get());
    ASSERT_NE(scene, nullptr);
    project->SetActiveScene(scene);

    if (scene->registry)
    {
        auto smView = scene->registry->view<ignite::StaticMeshComponent>();
        for (entt::entity e : smView)
        {
            const auto &smc = smView.get<ignite::StaticMeshComponent>(e);
            if (smc.handle != ignite::AssetHandle(0) && !ignite::Renderer::IsDefaultMeshHandle(smc.handle))
                assetManager->LoadAssetImmediate(smc.handle);
            for (const auto &mh : smc.materialOverrides)
            {
                if (mh != ignite::AssetHandle(0))
                    assetManager->LoadAssetImmediate(mh);
            }
        }
    }
    scene->UpdateTransforms(0.016f);

    constexpr uint32_t kWidth = 640u;
    constexpr uint32_t kHeight = 360u;

    ignite::ICamera camera;
    camera.fov = 60.0f;
    camera.nearPlane = 0.1f;
    camera.farPlane = 500.0f;
    camera.position = glm::vec3(31.37f, 10.90f, 8.85f);
    glm::vec3 camTarget = glm::vec3(4.5f, 8.0f, 9.75f);
    if (scene->registry)
    {
        auto camView = scene->registry->view<ignite::TransformComponent, ignite::CameraComponent>();
        for (entt::entity e : camView)
        {
            const auto &[tr, cc] = camView.get<ignite::TransformComponent, ignite::CameraComponent>(e);
            if (cc.primary)
            {
                camera.fov = cc.camera.fov;
                camera.nearPlane = cc.camera.nearPlane;
                camera.farPlane = cc.camera.farPlane;
                camera.position = tr.world.translation;
                const glm::vec3 fwd = glm::normalize(tr.world.rotation * glm::vec3(0.0f, 0.0f, -1.0f));
                camTarget = camera.position + fwd * 10.0f;
                break;
            }
        }
    }
    camera.SetView(glm::lookAt(camera.position, camTarget, glm::vec3(0.0f, 1.0f, 0.0f)));
    camera.UpdateProjection(kWidth, kHeight);

    Ref<ignite::SceneRenderer> sceneRenderer = CreateRef<ignite::SceneRenderer>();
    sceneRenderer->SetActiveScene(scene);
    auto &rs = sceneRenderer->sceneRenderSettings;
    rs.giBackend = ignite::GIBackend::SurfaceCacheGI;
    rs.sampleMethod = ignite::SampleMethod::TAA;
    rs.enableDepthPrepass = true;
    rs.enableGPUCulling = true;
    rs.enableSSR = true;
    rs.enableAsyncCompute = true;
    rs.aoModeOverride = 2; // GTAO
    rs.scgiIntensity = 1.0f;
    rs.scgiBounceCount = 2;
    rs.scgiTemporalStability = 0.96f;
    rs.scgiRaysPerPatch = 8u;
    rs.scgiBaseCellSize = 0.25f;
    rs.scgiBaseHalfExtent = 10.0f;
    rs.scgiEnableRIS = true;
    rs.scgiEnableEmissiveMIS = true;
    rs.scgiBouncePatchAlloc = true;
    rs.scgiSpatialFilter = true;
    rs.scgiPatchWarping = true;
    rs.scgiResolveHalfRes = true;
    sceneRenderer->ResizeFramebuffer(&camera, kWidth, kHeight);

    ignite::Renderer *renderer = ignite::Application::GetInstance()->GetRenderer();
    ASSERT_NE(renderer, nullptr);

    const auto &nri = dm->GetCoreInterface();
    nri::Device *device = dm->GetDevice();

    auto readbackBuffer = [&](nri::Buffer *src, uint64_t bytes, std::vector<uint8_t> &out) -> bool
    {
        if (!src || bytes == 0)
            return false;
        nri::BufferDesc rbDesc{};
        rbDesc.size = bytes;
        rbDesc.usage = nri::BufferUsageBits::NONE;
        nri::Buffer *rb = nullptr;
        if (nri.CreateCommittedBuffer(*device, nri::MemoryLocation::HOST_READBACK, 1.0f, rbDesc, rb) != nri::Result::SUCCESS)
            return false;

        nri::CommandAllocator *alloc = nullptr;
        nri::CommandBuffer *cmd = nullptr;
        nri::Fence *fence = nullptr;
        bool ok = false;
        if (nri.CreateCommandAllocator(*dm->GetGraphicsQueue(), alloc) == nri::Result::SUCCESS
            && nri.CreateCommandBuffer(*alloc, cmd) == nri::Result::SUCCESS
            && nri.CreateFence(*device, {}, fence) == nri::Result::SUCCESS)
        {
            nri.BeginCommandBuffer(*cmd, nullptr);
            nri::BufferBarrierDesc pre{};
            pre.buffer = src;
            pre.before = { nri::AccessBits::SHADER_RESOURCE | nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER };
            pre.after = { nri::AccessBits::COPY_SOURCE, nri::StageBits::COPY };
            nri::BarrierDesc bd{};
            bd.buffers = &pre;
            bd.bufferNum = 1;
            nri.CmdBarrier(*cmd, bd);

            nri.CmdCopyBuffer(*cmd, *rb, 0, *src, 0, bytes);

            nri::BufferBarrierDesc post{};
            post.buffer = src;
            post.before = { nri::AccessBits::COPY_SOURCE, nri::StageBits::COPY };
            post.after = { nri::AccessBits::SHADER_RESOURCE | nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER };
            bd.buffers = &post;
            nri.CmdBarrier(*cmd, bd);
            nri.EndCommandBuffer(*cmd);

            {
                std::lock_guard<std::mutex> lock(ignite::GPUUploadSync::GetQueueMutex());
                nri::FenceSubmitDesc signal = { fence, 1 };
                nri::QueueSubmitDesc submit{};
                submit.commandBuffers = &cmd;
                submit.commandBufferNum = 1;
                submit.signalFences = &signal;
                submit.signalFenceNum = 1;
                nri.QueueSubmit(*dm->GetGraphicsQueue(), submit);
                nri.Wait(*fence, 1);
            }

            if (const void *mapped = nri.MapBuffer(*rb, 0, bytes))
            {
                out.resize(bytes);
                std::memcpy(out.data(), mapped, bytes);
                nri.UnmapBuffer(*rb);
                ok = true;
            }
        }
        if (fence) nri.DestroyFence(fence);
        if (cmd) nri.DestroyCommandBuffer(cmd);
        if (alloc) nri.DestroyCommandAllocator(alloc);
        nri.DestroyBuffer(rb);
        return ok;
    };

    auto readbackTexture = [&](const Ref<ignite::Texture> &tex, uint32_t &outW, uint32_t &outH, uint32_t &outRowPitch, nri::Format &outFmt, std::vector<uint8_t> &out) -> bool
    {
        if (!tex || !tex->GetHandle())
            return false;
        outW = static_cast<uint32_t>(std::max(tex->GetWidth(), 1));
        outH = static_cast<uint32_t>(std::max(tex->GetHeight(), 1));
        outFmt = tex->GetFormat();
        uint32_t bpp = 4u;
        if (outFmt == nri::Format::RGBA16_SFLOAT) bpp = 8u;
        else if (outFmt == nri::Format::R11_G11_B10_UFLOAT || outFmt == nri::Format::RGBA8_UNORM || outFmt == nri::Format::RGBA8_SRGB) bpp = 4u;
        else return false;

        outRowPitch = ((outW * bpp) + 255u) & ~255u;
        const uint64_t totalBytes = static_cast<uint64_t>(outRowPitch) * outH;

        nri::BufferDesc rbDesc{};
        rbDesc.size = totalBytes;
        rbDesc.usage = nri::BufferUsageBits::NONE;
        nri::Buffer *rb = nullptr;
        if (nri.CreateCommittedBuffer(*device, nri::MemoryLocation::HOST_READBACK, 1.0f, rbDesc, rb) != nri::Result::SUCCESS)
            return false;

        nri::CommandAllocator *alloc = nullptr;
        nri::CommandBuffer *cmd = nullptr;
        nri::Fence *fence = nullptr;
        bool ok = false;
        if (nri.CreateCommandAllocator(*dm->GetGraphicsQueue(), alloc) == nri::Result::SUCCESS
            && nri.CreateCommandBuffer(*alloc, cmd) == nri::Result::SUCCESS
            && nri.CreateFence(*device, {}, fence) == nri::Result::SUCCESS)
        {
            const nri::Layout curLayout = tex->GetCurrentLayout();
            const nri::AccessBits curAccess = tex->GetCurrentAccess();
            const nri::StageBits curStages = tex->GetCurrentStages();

            nri.BeginCommandBuffer(*cmd, nullptr);
            nri::TextureBarrierDesc pre{};
            pre.texture = tex->GetHandle();
            pre.before = { curAccess, curLayout, curStages };
            pre.after = { nri::AccessBits::COPY_SOURCE, nri::Layout::COPY_SOURCE, nri::StageBits::COPY };
            pre.mipOffset = 0; pre.mipNum = 1; pre.layerOffset = 0; pre.layerNum = 1; pre.planes = nri::PlaneBits::ALL;
            nri::BarrierDesc bd{};
            bd.textures = &pre; bd.textureNum = 1;
            nri.CmdBarrier(*cmd, bd);

            nri::TextureDataLayoutDesc dstLayout{};
            dstLayout.offset = 0;
            dstLayout.rowPitch = outRowPitch;
            dstLayout.slicePitch = static_cast<uint32_t>(totalBytes);
            nri::TextureRegionDesc srcRegion{};
            srcRegion.width = static_cast<nri::Dim_t>(outW);
            srcRegion.height = static_cast<nri::Dim_t>(outH);
            srcRegion.depth = 1;
            nri.CmdReadbackTextureToBuffer(*cmd, *rb, dstLayout, *tex->GetHandle(), srcRegion);

            nri::TextureBarrierDesc post = pre;
            post.before = pre.after;
            post.after = { curAccess, curLayout, curStages };
            bd.textures = &post;
            nri.CmdBarrier(*cmd, bd);
            nri.EndCommandBuffer(*cmd);

            {
                std::lock_guard<std::mutex> lock(ignite::GPUUploadSync::GetQueueMutex());
                nri::FenceSubmitDesc signal = { fence, 1 };
                nri::QueueSubmitDesc submit{};
                submit.commandBuffers = &cmd;
                submit.commandBufferNum = 1;
                submit.signalFences = &signal;
                submit.signalFenceNum = 1;
                nri.QueueSubmit(*dm->GetGraphicsQueue(), submit);
                nri.Wait(*fence, 1);
            }

            if (const void *mapped = nri.MapBuffer(*rb, 0, totalBytes))
            {
                out.resize(totalBytes);
                std::memcpy(out.data(), mapped, totalBytes);
                nri.UnmapBuffer(*rb);
                ok = true;
            }
        }
        if (fence) nri.DestroyFence(fence);
        if (cmd) nri.DestroyCommandBuffer(cmd);
        if (alloc) nri.DestroyCommandAllocator(alloc);
        nri.DestroyBuffer(rb);
        return ok;
    };

    auto decodeUFloat = [](uint32_t bits, uint32_t mantissaBits) -> float
    {
        const uint32_t exp = bits >> mantissaBits;
        const uint32_t mant = bits & ((1u << mantissaBits) - 1u);
        if (exp == 0u)
            return std::ldexp(static_cast<float>(mant), -14 - static_cast<int>(mantissaBits));
        if (exp == 31u)
            return (mant == 0u) ? std::numeric_limits<float>::infinity() : std::numeric_limits<float>::quiet_NaN();
        return std::ldexp(1.0f + static_cast<float>(mant) / static_cast<float>(1u << mantissaBits), static_cast<int>(exp) - 15);
    };

    auto decodeR11G11B10 = [&](uint32_t packed) -> glm::vec3
    {
        return glm::vec3(
            decodeUFloat(packed & 0x7FFu, 6u),
            decodeUFloat((packed >> 11u) & 0x7FFu, 6u),
            decodeUFloat((packed >> 22u) & 0x3FFu, 5u));
    };

    auto sampleRGBStats = [&](const std::vector<uint8_t> &bytes, uint32_t w, uint32_t h, uint32_t rowPitch, nri::Format fmt,
        bool centerOnly, uint32_t &outNonZero, uint32_t &outNanInf, glm::vec3 &outMaxRGB, glm::vec3 &outAvgRGB)
    {
        outNonZero = 0u;
        outNanInf = 0u;
        outMaxRGB = glm::vec3(0.0f);
        glm::dvec3 sum(0.0);
        uint32_t total = 0u;
        const uint32_t x0 = centerOnly ? (w / 4u) : 0u;
        const uint32_t x1 = centerOnly ? ((w * 3u) / 4u) : w;
        const uint32_t y0 = centerOnly ? (h / 4u) : 0u;
        const uint32_t y1 = centerOnly ? ((h * 3u) / 4u) : h;

        for (uint32_t y = y0; y < y1; ++y)
        {
            const uint8_t *row = bytes.data() + static_cast<size_t>(y) * rowPitch;
            for (uint32_t x = x0; x < x1; ++x)
            {
                glm::vec3 rgb(0.0f);
                if (fmt == nri::Format::R11_G11_B10_UFLOAT)
                {
                    uint32_t p = 0u;
                    std::memcpy(&p, row + x * 4u, 4u);
                    rgb = decodeR11G11B10(p);
                }
                else if (fmt == nri::Format::RGBA16_SFLOAT)
                {
                    uint16_t h4[4]{};
                    std::memcpy(h4, row + x * 8u, 8u);
                    rgb = glm::vec3(glm::unpackHalf1x16(h4[0]), glm::unpackHalf1x16(h4[1]), glm::unpackHalf1x16(h4[2]));
                }
                else
                {
                    rgb = glm::vec3(row[x * 4u + 0u] / 255.0f, row[x * 4u + 1u] / 255.0f, row[x * 4u + 2u] / 255.0f);
                }
                ++total;
                if (!std::isfinite(rgb.r) || !std::isfinite(rgb.g) || !std::isfinite(rgb.b))
                {
                    ++outNanInf;
                    continue;
                }
                if (rgb.r > 0.005f || rgb.g > 0.005f || rgb.b > 0.005f)
                    ++outNonZero;
                outMaxRGB = glm::max(outMaxRGB, rgb);
                sum += glm::dvec3(rgb);
            }
        }
        outAvgRGB = (total > 0u) ? glm::vec3(sum / static_cast<double>(total)) : glm::vec3(0.0f);
    };

    uint64_t frameIdx = 1;
    auto inspectSponza = [&](int32_t backendPref, int32_t bounceCount, const char *label)
    {
        rs.scgiTraceBackend = backendPref;
        rs.scgiBounceCount = bounceCount;
        if (auto *sys = sceneRenderer->GetSCGISystem())
            sys->ResetWorldCache();

        for (int f = 0; f < 40; ++f)
        {
            sceneRenderer->SetRenderMode(RENDER_MODE_COLOR);
            renderer->BeginFrame(frameIdx++);
            sceneRenderer->BeginFrame();
            sceneRenderer->Render(&camera, ignite::Renderer::GetCurrentFrameContext(), false);
        }
        ignite::GPUUploadSync::DeviceWaitIdle(device);

        const auto *sys = sceneRenderer->GetSCGISystem();
        ASSERT_NE(sys, nullptr);
        const auto &cache = sys->GetPatchCache();
        const auto &accel = sys->GetSceneAccel();

        std::vector<uint8_t> cntBytes, listBytes, rawBytes, sh0Bytes, sh1Bytes;
        ASSERT_TRUE(readbackBuffer(cache.GetActiveCountBuffer(), 16, cntBytes));
        uint32_t activeCount = 0;
        std::memcpy(&activeCount, cntBytes.data(), sizeof(uint32_t));
        ASSERT_TRUE(readbackBuffer(cache.GetActiveListBuffer(), uint64_t(ignite::kSCGIMaxPatches) * sizeof(uint32_t), listBytes));
        ASSERT_TRUE(readbackBuffer(cache.GetPatchSHRawBuffer(), uint64_t(ignite::kSCGIMaxPatches) * sizeof(ignite::SCGIPatchSHL1), rawBytes));
        ASSERT_TRUE(readbackBuffer(cache.GetPatchSHBuffer(0), uint64_t(ignite::kSCGIMaxPatches) * sizeof(ignite::SCGIPatchSHL1), sh0Bytes));
        ASSERT_TRUE(readbackBuffer(cache.GetPatchSHBuffer(1), uint64_t(ignite::kSCGIMaxPatches) * sizeof(ignite::SCGIPatchSHL1), sh1Bytes));

        const auto *activeList = reinterpret_cast<const uint32_t *>(listBytes.data());
        const auto *raws = reinterpret_cast<const ignite::SCGIPatchSHL1 *>(rawBytes.data());
        const auto *sh0 = reinterpret_cast<const ignite::SCGIPatchSHL1 *>(sh0Bytes.data());
        const auto *sh1 = reinterpret_cast<const ignite::SCGIPatchSHL1 *>(sh1Bytes.data());

        uint32_t rawNanInf = 0, sh0NanInf = 0, sh1NanInf = 0;
        uint32_t rawPosCount = 0, sh0PosCount = 0, sh1PosCount = 0;
        float maxRaw = 0.0f, maxSH0 = 0.0f, maxSH1 = 0.0f;
        const uint32_t sampleCount = std::min(activeCount, ignite::kSCGIMaxPatches);

        auto checkSH = [](const ignite::SCGIPatchSHL1 &sh, uint32_t &nanInf, uint32_t &posCount, float &maxVal)
        {
            const float vals[16] = {
                sh.cR.x, sh.cR.y, sh.cR.z, sh.cR.w,
                sh.cG.x, sh.cG.y, sh.cG.z, sh.cG.w,
                sh.cB.x, sh.cB.y, sh.cB.z, sh.cB.w,
                sh.meta.x, sh.meta.y, sh.meta.z, sh.meta.w
            };
            for (float v : vals)
            {
                if (!std::isfinite(v)) { ++nanInf; return; }
            }
            const float dc = sh.cR.x + sh.cG.x + sh.cB.x;
            if (dc > 1e-3f) ++posCount;
            maxVal = std::max(maxVal, dc);
        };

        for (uint32_t i = 0; i < sampleCount; ++i)
        {
            uint32_t idx = activeList[i];
            if (idx >= ignite::kSCGIMaxPatches) continue;
            checkSH(raws[idx], rawNanInf, rawPosCount, maxRaw);
            checkSH(sh0[idx], sh0NanInf, sh0PosCount, maxSH0);
            checkSH(sh1[idx], sh1NanInf, sh1PosCount, maxSH1);
        }

        auto rt = sceneRenderer->GetRenderTarget(&camera);
        ASSERT_NE(rt, nullptr);
        ASSERT_NE(rt->scgiViewState, nullptr);
        ASSERT_NE(rt->scgiViewState->diffuseOutput, nullptr);

        uint32_t dw = 0, dh = 0, dPitch = 0, dNonZero = 0, dNanInf = 0;
        nri::Format dFmt = nri::Format::UNKNOWN;
        glm::vec3 dMax(0.0f), dAvg(0.0f);
        std::vector<uint8_t> dBytes;
        ASSERT_TRUE(readbackTexture(rt->scgiViewState->diffuseOutput, dw, dh, dPitch, dFmt, dBytes));
        sampleRGBStats(dBytes, dw, dh, dPitch, dFmt, false, dNonZero, dNanInf, dMax, dAvg);

        std::printf("\n[REAL SPONZA %s b=%d] inst=%u lastRQ=%d active=%u\n",
            label, bounceCount, accel.GetInstanceCount(), sys->IsLastFrameRayQuery() ? 1 : 0, activeCount);
        std::printf("  RawSH: pos=%u maxDC=%.5f nanInf=%u\n", rawPosCount, maxRaw, rawNanInf);
        std::printf("  SH[0]: pos=%u maxDC=%.5f nanInf=%u\n", sh0PosCount, maxSH0, sh0NanInf);
        std::printf("  SH[1]: pos=%u maxDC=%.5f nanInf=%u\n", sh1PosCount, maxSH1, sh1NanInf);
        std::printf("  DiffuseOutput(%ux%u fmt=%u): nonZero=%u nanInf=%u max=(%.4f,%.4f,%.4f) avg=(%.4f,%.4f,%.4f)\n",
            dw, dh, static_cast<unsigned>(dFmt), dNonZero, dNanInf, dMax.r, dMax.g, dMax.b, dAvg.r, dAvg.g, dAvg.b);

        auto checkDebugComposite = [&](int mode, const char *modeName)
        {
            for (int f = 0; f < 2; ++f)
            {
                sceneRenderer->SetRenderMode(mode);
                renderer->BeginFrame(frameIdx++);
                sceneRenderer->BeginFrame();
                sceneRenderer->Render(&camera, ignite::Renderer::GetCurrentFrameContext(), false);
            }
            ignite::GPUUploadSync::DeviceWaitIdle(device);

            uint32_t cw = 0, ch = 0, cPitch = 0, cNonZero = 0, cNanInf = 0;
            nri::Format cFmt = nri::Format::UNKNOWN;
            glm::vec3 cMax(0.0f), cAvg(0.0f);
            std::vector<uint8_t> cBytes;
            ASSERT_TRUE(readbackTexture(rt->compositeRT->GetColorAttachment(0), cw, ch, cPitch, cFmt, cBytes));
            sampleRGBStats(cBytes, cw, ch, cPitch, cFmt, true, cNonZero, cNanInf, cMax, cAvg);
            std::printf("  Composite[%s](%ux%u fmt=%u): nonBlackCenter=%u nanInf=%u max=(%.4f,%.4f,%.4f) avgCenter=(%.4f,%.4f,%.4f)\n",
                modeName, cw, ch, static_cast<unsigned>(cFmt), cNonZero, cNanInf, cMax.r, cMax.g, cMax.b, cAvg.r, cAvg.g, cAvg.b);
            std::fflush(stdout);
            EXPECT_GT(cNonZero, 1000u) << label << " b=" << bounceCount << " " << modeName;
            EXPECT_EQ(cNanInf, 0u) << label << " b=" << bounceCount << " " << modeName;
        };

        std::fflush(stdout);
        EXPECT_GT(accel.GetInstanceCount(), 50u) << label << " b=" << bounceCount;
        EXPECT_GT(activeCount, 100u) << label << " b=" << bounceCount;
        EXPECT_GT(std::max(sh0PosCount, sh1PosCount), 50u) << label << " b=" << bounceCount;
        EXPECT_GT(std::max(maxSH0, maxSH1), 0.05f) << label << " b=" << bounceCount;
        EXPECT_EQ(rawNanInf, 0u) << label << " b=" << bounceCount;
        EXPECT_EQ(sh0NanInf, 0u) << label << " b=" << bounceCount;
        EXPECT_EQ(sh1NanInf, 0u) << label << " b=" << bounceCount;
        EXPECT_GT(dNonZero, 1000u) << label << " b=" << bounceCount;
        EXPECT_EQ(dNanInf, 0u) << label << " b=" << bounceCount;

        checkDebugComposite(RENDER_MODE_SCGI_IRRADIANCE, "SCGI_IRRAD");
        checkDebugComposite(RENDER_MODE_SCGI_DIFFUSE, "SCGI_DIFF");
    };

    inspectSponza(0, 1, "Auto/RayQuery");
    inspectSponza(0, 2, "Auto/RayQuery");
    inspectSponza(2, 2, "ComputeHLBVH");

    sceneRenderer->SetActiveScene(nullptr);
    sceneRenderer.reset();
    scene.reset();
    project->SetActiveScene(nullptr);
    assetManager->Reset();
    ignite::Texture::ClearRetiredStagingBuffers(0, true);
    project.reset();
    ignite::Project::CloseActive();
}

TEST(SCGIGPUPipelineTests, SponzaCameraMoveAndLightToggle)
{
    auto *dm = ignite::DeviceManager::GetInstance();
    if (!dm || !dm->GetDevice())
    {
        GTEST_SKIP() << "No active GPU device available";
    }

    const std::filesystem::path projPath = ignite::test::StarterProjectDir("Hello") / "Hello.ixproj";
    const std::filesystem::path scenePath = ignite::test::StarterProjectDir("Hello") / "Assets/Scenes/Default.ixscene";
    std::error_code ec;
    if (!std::filesystem::exists(projPath, ec) || !std::filesystem::exists(scenePath, ec))
    {
        GTEST_SKIP() << "Real Hello project / Default.ixscene (Sponza) not found";
    }

    Ref<ignite::Project> project = ignite::Project::Deserialize(projPath);
    ASSERT_NE(project, nullptr);

    ignite::AssetManager *assetManager = ignite::AssetManager::GetInstance();
    ASSERT_NE(assetManager, nullptr);
    assetManager->SetActiveProject(project);

    Ref<ignite::Scene> scene = ignite::SceneSerializer::Deserialize(scenePath, project.get());
    ASSERT_NE(scene, nullptr);
    project->SetActiveScene(scene);

    if (scene->registry)
    {
        auto smView = scene->registry->view<ignite::StaticMeshComponent>();
        for (entt::entity e : smView)
        {
            const auto &smc = smView.get<ignite::StaticMeshComponent>(e);
            if (smc.handle != ignite::AssetHandle(0) && !ignite::Renderer::IsDefaultMeshHandle(smc.handle))
                assetManager->LoadAssetImmediate(smc.handle);
            for (const auto &mh : smc.materialOverrides)
            {
                if (mh != ignite::AssetHandle(0))
                    assetManager->LoadAssetImmediate(mh);
            }
        }
    }
    scene->UpdateTransforms(0.016f);

    constexpr uint32_t kWidth = 640u;
    constexpr uint32_t kHeight = 360u;

    ignite::ICamera camera;
    camera.fov = 60.0f;
    camera.nearPlane = 0.1f;
    camera.farPlane = 500.0f;
    glm::vec3 startPos(31.37f, 10.90f, 8.85f);
    glm::vec3 startFwd(-1.0f, -0.1f, 0.0f);
    if (scene->registry)
    {
        auto camView = scene->registry->view<ignite::TransformComponent, ignite::CameraComponent>();
        for (entt::entity e : camView)
        {
            const auto &[tr, cc] = camView.get<ignite::TransformComponent, ignite::CameraComponent>(e);
            if (cc.primary)
            {
                camera.fov = cc.camera.fov;
                camera.nearPlane = cc.camera.nearPlane;
                camera.farPlane = cc.camera.farPlane;
                startPos = tr.world.translation;
                startFwd = glm::normalize(tr.world.rotation * glm::vec3(0.0f, 0.0f, -1.0f));
                break;
            }
        }
    }
    auto setCam = [&](const glm::vec3 &pos, const glm::vec3 &fwd)
    {
        camera.position = pos;
        camera.SetView(glm::lookAt(pos, pos + glm::normalize(fwd) * 10.0f, glm::vec3(0.0f, 1.0f, 0.0f)));
        camera.UpdateProjection(kWidth, kHeight);
    };
    setCam(startPos, startFwd);

    Ref<ignite::SceneRenderer> sceneRenderer = CreateRef<ignite::SceneRenderer>();
    sceneRenderer->SetActiveScene(scene);
    auto &rs = sceneRenderer->sceneRenderSettings;
    rs.giBackend = ignite::GIBackend::SurfaceCacheGI;
    rs.sampleMethod = ignite::SampleMethod::TAA;
    rs.enableDepthPrepass = true;
    rs.enableGPUCulling = true;
    rs.enableSSR = true;
    rs.enableAsyncCompute = true;
    rs.aoModeOverride = 2;
    rs.scgiTraceBackend = 0; // Auto/RayQuery
    rs.scgiBounceCount = 3;
    rs.scgiIntensity = 1.0f;
    rs.scgiTemporalStability = 0.96f;
    rs.scgiRaysPerPatch = 8u;
    rs.scgiBaseCellSize = 0.25f;
    rs.scgiBaseHalfExtent = 10.0f;
    rs.scgiEnableRIS = true;
    rs.scgiEnableEmissiveMIS = true;
    rs.scgiBouncePatchAlloc = true;
    rs.scgiSpatialFilter = true;
    rs.scgiPatchWarping = true;
    rs.scgiResolveHalfRes = true;
    sceneRenderer->ResizeFramebuffer(&camera, kWidth, kHeight);

    ignite::Renderer *renderer = ignite::Application::GetInstance()->GetRenderer();
    ASSERT_NE(renderer, nullptr);
    const auto &nri = dm->GetCoreInterface();
    nri::Device *device = dm->GetDevice();

    auto readbackBuffer = [&](nri::Buffer *src, uint64_t bytes, std::vector<uint8_t> &out) -> bool
    {
        if (!src || bytes == 0)
            return false;
        nri::BufferDesc rbDesc{};
        rbDesc.size = bytes;
        rbDesc.usage = nri::BufferUsageBits::NONE;
        nri::Buffer *rb = nullptr;
        if (nri.CreateCommittedBuffer(*device, nri::MemoryLocation::HOST_READBACK, 1.0f, rbDesc, rb) != nri::Result::SUCCESS)
            return false;
        nri::CommandAllocator *alloc = nullptr;
        nri::CommandBuffer *cmd = nullptr;
        nri::Fence *fence = nullptr;
        bool ok = false;
        if (nri.CreateCommandAllocator(*dm->GetGraphicsQueue(), alloc) == nri::Result::SUCCESS
            && nri.CreateCommandBuffer(*alloc, cmd) == nri::Result::SUCCESS
            && nri.CreateFence(*device, {}, fence) == nri::Result::SUCCESS)
        {
            nri.BeginCommandBuffer(*cmd, nullptr);
            nri::BufferBarrierDesc pre{};
            pre.buffer = src;
            pre.before = { nri::AccessBits::SHADER_RESOURCE | nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER };
            pre.after = { nri::AccessBits::COPY_SOURCE, nri::StageBits::COPY };
            nri::BarrierDesc bd{}; bd.buffers = &pre; bd.bufferNum = 1;
            nri.CmdBarrier(*cmd, bd);
            nri.CmdCopyBuffer(*cmd, *rb, 0, *src, 0, bytes);
            nri::BufferBarrierDesc post = pre; post.before = pre.after;
            post.after = { nri::AccessBits::SHADER_RESOURCE | nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER };
            bd.buffers = &post;
            nri.CmdBarrier(*cmd, bd);
            nri.EndCommandBuffer(*cmd);
            {
                std::lock_guard<std::mutex> lock(ignite::GPUUploadSync::GetQueueMutex());
                nri::FenceSubmitDesc signal = { fence, 1 };
                nri::QueueSubmitDesc submit{}; submit.commandBuffers = &cmd; submit.commandBufferNum = 1;
                submit.signalFences = &signal; submit.signalFenceNum = 1;
                nri.QueueSubmit(*dm->GetGraphicsQueue(), submit);
                nri.Wait(*fence, 1);
            }
            if (const void *mapped = nri.MapBuffer(*rb, 0, bytes))
            {
                out.resize(bytes);
                std::memcpy(out.data(), mapped, bytes);
                nri.UnmapBuffer(*rb);
                ok = true;
            }
        }
        if (fence) nri.DestroyFence(fence);
        if (cmd) nri.DestroyCommandBuffer(cmd);
        if (alloc) nri.DestroyCommandAllocator(alloc);
        nri.DestroyBuffer(rb);
        return ok;
    };

    auto printSHStats = [&](const char *tag)
    {
        const auto *sys = sceneRenderer->GetSCGISystem();
        if (!sys) return;
        const auto &cache = sys->GetPatchCache();
        const auto &accel = sys->GetSceneAccel();
        std::vector<uint8_t> rawBytes, sh0Bytes, sh1Bytes, cntBytes;
        if (!readbackBuffer(cache.GetActiveCountBuffer(), 16, cntBytes)
            || !readbackBuffer(cache.GetPatchSHRawBuffer(), uint64_t(ignite::kSCGIMaxPatches) * sizeof(ignite::SCGIPatchSHL1), rawBytes)
            || !readbackBuffer(cache.GetPatchSHBuffer(0), uint64_t(ignite::kSCGIMaxPatches) * sizeof(ignite::SCGIPatchSHL1), sh0Bytes)
            || !readbackBuffer(cache.GetPatchSHBuffer(1), uint64_t(ignite::kSCGIMaxPatches) * sizeof(ignite::SCGIPatchSHL1), sh1Bytes))
            return;
        uint32_t activeCnt = 0; std::memcpy(&activeCnt, cntBytes.data(), 4);
        auto stats = [](const std::vector<uint8_t> &b, uint32_t &pos, float &mx)
        {
            pos = 0; mx = 0.0f;
            const auto *arr = reinterpret_cast<const ignite::SCGIPatchSHL1 *>(b.data());
            for (uint32_t i = 0; i < ignite::kSCGIMaxPatches; ++i)
            {
                float dc = arr[i].cR.x + arr[i].cG.x + arr[i].cB.x;
                if (dc > 1e-4f) ++pos;
                if (dc > mx) mx = dc;
            }
        };
        uint32_t rp = 0, s0p = 0, s1p = 0; float rm = 0, s0m = 0, s1m = 0;
        stats(rawBytes, rp, rm); stats(sh0Bytes, s0p, s0m); stats(sh1Bytes, s1p, s1m);
        std::printf("  [SH %s] active=%u emTris=%u emPow=%.3f | Raw pos=%u max=%.5f | SH0 pos=%u max=%.5f | SH1 pos=%u max=%.5f\n",
            tag, activeCnt, accel.GetEmissiveTriCount(), accel.GetEmissiveTotalPower(), rp, rm, s0p, s0m, s1p, s1m);
        std::fflush(stdout);
    };

    auto readbackTexture = [&](const Ref<ignite::Texture> &tex, uint32_t &outW, uint32_t &outH, uint32_t &outRowPitch, nri::Format &outFmt, std::vector<uint8_t> &out) -> bool
    {
        if (!tex || !tex->GetHandle())
            return false;
        outW = static_cast<uint32_t>(std::max(tex->GetWidth(), 1));
        outH = static_cast<uint32_t>(std::max(tex->GetHeight(), 1));
        outFmt = tex->GetFormat();
        uint32_t bpp = (outFmt == nri::Format::RGBA16_SFLOAT) ? 8u : 4u;
        outRowPitch = ((outW * bpp) + 255u) & ~255u;
        const uint64_t totalBytes = static_cast<uint64_t>(outRowPitch) * outH;
        nri::BufferDesc rbDesc{};
        rbDesc.size = totalBytes;
        rbDesc.usage = nri::BufferUsageBits::NONE;
        nri::Buffer *rb = nullptr;
        if (nri.CreateCommittedBuffer(*device, nri::MemoryLocation::HOST_READBACK, 1.0f, rbDesc, rb) != nri::Result::SUCCESS)
            return false;
        nri::CommandAllocator *alloc = nullptr;
        nri::CommandBuffer *cmd = nullptr;
        nri::Fence *fence = nullptr;
        bool ok = false;
        if (nri.CreateCommandAllocator(*dm->GetGraphicsQueue(), alloc) == nri::Result::SUCCESS
            && nri.CreateCommandBuffer(*alloc, cmd) == nri::Result::SUCCESS
            && nri.CreateFence(*device, {}, fence) == nri::Result::SUCCESS)
        {
            const nri::Layout curLayout = tex->GetCurrentLayout();
            const nri::AccessBits curAccess = tex->GetCurrentAccess();
            const nri::StageBits curStages = tex->GetCurrentStages();
            nri.BeginCommandBuffer(*cmd, nullptr);
            nri::TextureBarrierDesc pre{};
            pre.texture = tex->GetHandle();
            pre.before = { curAccess, curLayout, curStages };
            pre.after = { nri::AccessBits::COPY_SOURCE, nri::Layout::COPY_SOURCE, nri::StageBits::COPY };
            pre.mipOffset = 0; pre.mipNum = 1; pre.layerOffset = 0; pre.layerNum = 1; pre.planes = nri::PlaneBits::ALL;
            nri::BarrierDesc bd{}; bd.textures = &pre; bd.textureNum = 1;
            nri.CmdBarrier(*cmd, bd);
            nri::TextureDataLayoutDesc dstLayout{};
            dstLayout.offset = 0; dstLayout.rowPitch = outRowPitch; dstLayout.slicePitch = static_cast<uint32_t>(totalBytes);
            nri::TextureRegionDesc srcRegion{};
            srcRegion.width = static_cast<nri::Dim_t>(outW); srcRegion.height = static_cast<nri::Dim_t>(outH); srcRegion.depth = 1;
            nri.CmdReadbackTextureToBuffer(*cmd, *rb, dstLayout, *tex->GetHandle(), srcRegion);
            nri::TextureBarrierDesc post = pre; post.before = pre.after; post.after = { curAccess, curLayout, curStages };
            bd.textures = &post;
            nri.CmdBarrier(*cmd, bd);
            nri.EndCommandBuffer(*cmd);
            {
                std::lock_guard<std::mutex> lock(ignite::GPUUploadSync::GetQueueMutex());
                nri::FenceSubmitDesc signal = { fence, 1 };
                nri::QueueSubmitDesc submit{}; submit.commandBuffers = &cmd; submit.commandBufferNum = 1;
                submit.signalFences = &signal; submit.signalFenceNum = 1;
                nri.QueueSubmit(*dm->GetGraphicsQueue(), submit);
                nri.Wait(*fence, 1);
            }
            if (const void *mapped = nri.MapBuffer(*rb, 0, totalBytes))
            {
                out.resize(totalBytes);
                std::memcpy(out.data(), mapped, totalBytes);
                nri.UnmapBuffer(*rb);
                ok = true;
            }
        }
        if (fence) nri.DestroyFence(fence);
        if (cmd) nri.DestroyCommandBuffer(cmd);
        if (alloc) nri.DestroyCommandAllocator(alloc);
        nri.DestroyBuffer(rb);
        return ok;
    };

    auto decodeUFloat = [](uint32_t bits, uint32_t mantissaBits) -> float
    {
        const uint32_t exp = bits >> mantissaBits;
        const uint32_t mant = bits & ((1u << mantissaBits) - 1u);
        if (exp == 0u) return std::ldexp(static_cast<float>(mant), -14 - static_cast<int>(mantissaBits));
        if (exp == 31u) return (mant == 0u) ? std::numeric_limits<float>::infinity() : std::numeric_limits<float>::quiet_NaN();
        return std::ldexp(1.0f + static_cast<float>(mant) / static_cast<float>(1u << mantissaBits), static_cast<int>(exp) - 15);
    };

    auto sampleRGBStats = [&](const std::vector<uint8_t> &bytes, uint32_t w, uint32_t h, uint32_t rowPitch, nri::Format fmt,
        bool centerOnly, uint32_t &outNonZero, uint32_t &outNanInf, glm::vec3 &outMaxRGB, glm::vec3 &outAvgRGB)
    {
        outNonZero = 0u; outNanInf = 0u; outMaxRGB = glm::vec3(0.0f);
        glm::dvec3 sum(0.0); uint32_t total = 0u;
        const uint32_t x0 = centerOnly ? (w / 4u) : 0u;
        const uint32_t x1 = centerOnly ? ((w * 3u) / 4u) : w;
        const uint32_t y0 = centerOnly ? (h / 4u) : 0u;
        const uint32_t y1 = centerOnly ? ((h * 3u) / 4u) : h;
        for (uint32_t y = y0; y < y1; ++y)
        {
            const uint8_t *row = bytes.data() + static_cast<size_t>(y) * rowPitch;
            for (uint32_t x = x0; x < x1; ++x)
            {
                glm::vec3 rgb(0.0f);
                if (fmt == nri::Format::R11_G11_B10_UFLOAT)
                {
                    uint32_t p = 0u; std::memcpy(&p, row + x * 4u, 4u);
                    rgb = glm::vec3(decodeUFloat(p & 0x7FFu, 6u), decodeUFloat((p >> 11u) & 0x7FFu, 6u), decodeUFloat((p >> 22u) & 0x3FFu, 5u));
                }
                else if (fmt == nri::Format::RGBA16_SFLOAT)
                {
                    uint16_t h4[4]{}; std::memcpy(h4, row + x * 8u, 8u);
                    rgb = glm::vec3(glm::unpackHalf1x16(h4[0]), glm::unpackHalf1x16(h4[1]), glm::unpackHalf1x16(h4[2]));
                }
                else
                {
                    rgb = glm::vec3(row[x * 4u + 0u] / 255.0f, row[x * 4u + 1u] / 255.0f, row[x * 4u + 2u] / 255.0f);
                }
                ++total;
                if (!std::isfinite(rgb.r) || !std::isfinite(rgb.g) || !std::isfinite(rgb.b)) { ++outNanInf; continue; }
                if (rgb.r > 0.005f || rgb.g > 0.005f || rgb.b > 0.005f) ++outNonZero;
                outMaxRGB = glm::max(outMaxRGB, rgb);
                sum += glm::dvec3(rgb);
            }
        }
        outAvgRGB = (total > 0u) ? glm::vec3(sum / static_cast<double>(total)) : glm::vec3(0.0f);
    };

    uint64_t frameIdx = 1;
    // 1. Warm up 35 frames at initial camera position with Bounces=3 & BouncePatchAlloc=true
    for (int f = 0; f < 35; ++f)
    {
        sceneRenderer->SetRenderMode(RENDER_MODE_COLOR);
        renderer->BeginFrame(frameIdx++);
        sceneRenderer->BeginFrame();
        sceneRenderer->Render(&camera, ignite::Renderer::GetCurrentFrameContext(), false);
    }

    // 2. Move camera 12m forward into Sponza courtyard with a gentle pan across 15 frames (NO ResetWorldCache!)
    for (int f = 1; f <= 15; ++f)
    {
        const float t = static_cast<float>(f) / 15.0f;
        const glm::vec3 pos = startPos + startFwd * (12.0f * t);
        const glm::vec3 fwd = glm::normalize(glm::vec3(glm::rotate(glm::mat4(1.0f), 0.35f * t, glm::vec3(0.0f, 1.0f, 0.0f)) * glm::vec4(startFwd, 0.0f)));
        setCam(pos, fwd);
        sceneRenderer->SetRenderMode(RENDER_MODE_COLOR);
        renderer->BeginFrame(frameIdx++);
        sceneRenderer->BeginFrame();
        sceneRenderer->Render(&camera, ignite::Renderer::GetCurrentFrameContext(), false);
    }

    // Render SCGI Patches debug view at moved camera position
    for (int f = 0; f < 2; ++f)
    {
        sceneRenderer->SetRenderMode(RENDER_MODE_SCGI_PATCHES);
        renderer->BeginFrame(frameIdx++);
        sceneRenderer->BeginFrame();
        sceneRenderer->Render(&camera, ignite::Renderer::GetCurrentFrameContext(), false);
    }
    ignite::GPUUploadSync::DeviceWaitIdle(device);

    auto rt = sceneRenderer->GetRenderTarget(&camera);
    ASSERT_NE(rt, nullptr);
    ASSERT_NE(rt->compositeRT, nullptr);
    ASSERT_NE(rt->scgiViewState, nullptr);

    {
        uint32_t cw = 0, ch = 0, cPitch = 0; nri::Format cFmt = nri::Format::UNKNOWN;
        std::vector<uint8_t> cBytes;
        ASSERT_TRUE(readbackTexture(rt->compositeRT->GetColorAttachment(0), cw, ch, cPitch, cFmt, cBytes));
        uint32_t unallocRed = 0, allocColor = 0;
        for (uint32_t y = ch / 4u; y < (ch * 3u) / 4u; ++y)
        {
            const uint8_t *row = cBytes.data() + static_cast<size_t>(y) * cPitch;
            for (uint32_t x = cw / 4u; x < (cw * 3u) / 4u; ++x)
            {
                const float r = row[x * 4u + 0u] / 255.0f;
                const float g = row[x * 4u + 1u] / 255.0f;
                const float b = row[x * 4u + 2u] / 255.0f;
                // Skip near-black sky pixels
                if (r < 0.05f && g < 0.05f && b < 0.05f) continue;
                // Unallocated debug color is dim red (0.25, 0.02, 0.02) before tone mapping
                if (r > 0.15f && g < 0.06f && b < 0.06f) ++unallocRed;
                else ++allocColor;
            }
        }
        const float allocRatio = (allocColor + unallocRed > 0u)
            ? static_cast<float>(allocColor) / static_cast<float>(allocColor + unallocRed)
            : 0.0f;
        std::printf("\n[SPONZA CAM MOVE] alloc=%u unallocRed=%u ratio=%.4f\n", allocColor, unallocRed, allocRatio);
        std::fflush(stdout);
        EXPECT_GT(allocColor, 1000u);
        EXPECT_GT(allocRatio, 0.90f);
    }

    // 3. Toggle Directional & Point Lights OFF so zero-light check truly has no live lights
    ASSERT_NE(scene->registry, nullptr);
    std::vector<std::pair<entt::entity, bool>> savedPointLights;
    {
        auto pv = scene->registry->view<ignite::PointLightComponent>();
        for (entt::entity e : pv)
        {
            savedPointLights.emplace_back(e, pv.get<ignite::PointLightComponent>(e).enabled);
        }
    }
    auto setDirLightVisible = [&](bool vis)
    {
        auto lv = scene->registry->view<ignite::DirectionalLightComponent>();
        for (entt::entity e : lv)
        {
            auto &rc = scene->registry->get_or_emplace<ignite::RenderingComponent>(e);
            rc.visible = vis;
        }
        for (const auto &[e, wasEnabled] : savedPointLights)
        {
            if (scene->registry->valid(e) && scene->registry->all_of<ignite::PointLightComponent>(e))
            {
                scene->registry->get<ignite::PointLightComponent>(e).enabled = vis ? wasEnabled : false;
            }
        }
    };

    setDirLightVisible(false);
    for (int f = 0; f < 4; ++f)
    {
        sceneRenderer->SetRenderMode(RENDER_MODE_COLOR);
        renderer->BeginFrame(frameIdx++);
        sceneRenderer->BeginFrame();
        sceneRenderer->Render(&camera, ignite::Renderer::GetCurrentFrameContext(), false);
    }
    for (int f = 0; f < 2; ++f)
    {
        sceneRenderer->SetRenderMode(RENDER_MODE_SCGI_IRRADIANCE);
        renderer->BeginFrame(frameIdx++);
        sceneRenderer->BeginFrame();
        sceneRenderer->Render(&camera, ignite::Renderer::GetCurrentFrameContext(), false);
    }
    ignite::GPUUploadSync::DeviceWaitIdle(device);

    {
        uint32_t dw = 0, dh = 0, dPitch = 0, dNonZero = 0, dNanInf = 0;
        nri::Format dFmt = nri::Format::UNKNOWN;
        glm::vec3 dMax(0.0f), dAvg(0.0f);
        std::vector<uint8_t> dBytes;
        ASSERT_TRUE(readbackTexture(rt->scgiViewState->diffuseOutput, dw, dh, dPitch, dFmt, dBytes));
        sampleRGBStats(dBytes, dw, dh, dPitch, dFmt, false, dNonZero, dNanInf, dMax, dAvg);

        uint32_t cw = 0, ch = 0, cPitch = 0, cNonZero = 0, cNanInf = 0;
        nri::Format cFmt = nri::Format::UNKNOWN;
        glm::vec3 cMax(0.0f), cAvg(0.0f);
        std::vector<uint8_t> cBytes;
        ASSERT_TRUE(readbackTexture(rt->compositeRT->GetColorAttachment(0), cw, ch, cPitch, cFmt, cBytes));
        sampleRGBStats(cBytes, cw, ch, cPitch, cFmt, true, cNonZero, cNanInf, cMax, cAvg);

        std::printf("[SPONZA LIGHT OFF] DiffuseOutput avg=(%.5f,%.5f,%.5f) max=(%.5f,%.5f,%.5f) nanInf=%u | Composite[IRRAD] nonBlackCenter=%u avg=(%.5f,%.5f,%.5f)\n",
            dAvg.r, dAvg.g, dAvg.b, dMax.r, dMax.g, dMax.b, dNanInf, cNonZero, cAvg.r, cAvg.g, cAvg.b);
        printSHStats("LIGHT_OFF");
        std::fflush(stdout);
        EXPECT_EQ(dNanInf, 0u);
        EXPECT_LT(dAvg.r, 0.02f);
        EXPECT_LT(dAvg.g, 0.02f);
        EXPECT_LT(dAvg.b, 0.02f);
        EXPECT_LT(cAvg.r, 0.05f);
        EXPECT_EQ(cNanInf, 0u);
    }

    // 3b. Verify ZERO stale cache retention: hide emissive Helmet and re-trigger LIGHT OFF
    auto setHelmetVisible = [&](bool vis)
    {
        auto idv = scene->registry->view<ignite::IDComponent>();
        for (entt::entity e : idv)
        {
            if (idv.get<ignite::IDComponent>(e).name == "Helmet")
            {
                auto &rc = scene->registry->get_or_emplace<ignite::RenderingComponent>(e);
                rc.visible = vis;
            }
        }
    };

    setHelmetVisible(false);
    // Pulse light ON for 1 frame then OFF so SH-only clear flushes Helmet's real emissive bounce too
    setDirLightVisible(true);
    sceneRenderer->SetRenderMode(RENDER_MODE_COLOR);
    renderer->BeginFrame(frameIdx++);
    sceneRenderer->BeginFrame();
    sceneRenderer->Render(&camera, ignite::Renderer::GetCurrentFrameContext(), false);
    setDirLightVisible(false);
    for (int f = 0; f < 4; ++f)
    {
        sceneRenderer->SetRenderMode(RENDER_MODE_COLOR);
        renderer->BeginFrame(frameIdx++);
        sceneRenderer->BeginFrame();
        sceneRenderer->Render(&camera, ignite::Renderer::GetCurrentFrameContext(), false);
    }
    for (int f = 0; f < 2; ++f)
    {
        sceneRenderer->SetRenderMode(RENDER_MODE_SCGI_IRRADIANCE);
        renderer->BeginFrame(frameIdx++);
        sceneRenderer->BeginFrame();
        sceneRenderer->Render(&camera, ignite::Renderer::GetCurrentFrameContext(), false);
    }
    ignite::GPUUploadSync::DeviceWaitIdle(device);

    {
        uint32_t dw = 0, dh = 0, dPitch = 0, dNonZero = 0, dNanInf = 0;
        nri::Format dFmt = nri::Format::UNKNOWN;
        glm::vec3 dMax(0.0f), dAvg(0.0f);
        std::vector<uint8_t> dBytes;
        ASSERT_TRUE(readbackTexture(rt->scgiViewState->diffuseOutput, dw, dh, dPitch, dFmt, dBytes));
        sampleRGBStats(dBytes, dw, dh, dPitch, dFmt, false, dNonZero, dNanInf, dMax, dAvg);

        std::printf("[SPONZA LIGHT+HELMET OFF] DiffuseOutput avg=(%.6f,%.6f,%.6f) max=(%.6f,%.6f,%.6f) nanInf=%u\n",
            dAvg.r, dAvg.g, dAvg.b, dMax.r, dMax.g, dMax.b, dNanInf);
        printSHStats("LIGHT_HELMET_OFF");
        std::fflush(stdout);
        EXPECT_EQ(dNanInf, 0u);
        EXPECT_LT(dAvg.r, 0.001f);
        EXPECT_LT(dAvg.g, 0.001f);
        EXPECT_LT(dAvg.b, 0.001f);
        EXPECT_LT(dMax.r, 0.005f);
    }

    // 4. Toggle Helmet and Directional Light back ON and verify recovery
    setHelmetVisible(true);
    setDirLightVisible(true);
    for (int f = 0; f < 10; ++f)
    {
        sceneRenderer->SetRenderMode(RENDER_MODE_COLOR);
        renderer->BeginFrame(frameIdx++);
        sceneRenderer->BeginFrame();
        sceneRenderer->Render(&camera, ignite::Renderer::GetCurrentFrameContext(), false);
    }
    for (int f = 0; f < 2; ++f)
    {
        sceneRenderer->SetRenderMode(RENDER_MODE_SCGI_IRRADIANCE);
        renderer->BeginFrame(frameIdx++);
        sceneRenderer->BeginFrame();
        sceneRenderer->Render(&camera, ignite::Renderer::GetCurrentFrameContext(), false);
    }
    ignite::GPUUploadSync::DeviceWaitIdle(device);

    {
        uint32_t dw = 0, dh = 0, dPitch = 0, dNonZero = 0, dNanInf = 0;
        nri::Format dFmt = nri::Format::UNKNOWN;
        glm::vec3 dMax(0.0f), dAvg(0.0f);
        std::vector<uint8_t> dBytes;
        ASSERT_TRUE(readbackTexture(rt->scgiViewState->diffuseOutput, dw, dh, dPitch, dFmt, dBytes));
        sampleRGBStats(dBytes, dw, dh, dPitch, dFmt, false, dNonZero, dNanInf, dMax, dAvg);

        uint32_t cw = 0, ch = 0, cPitch = 0, cNonZero = 0, cNanInf = 0;
        nri::Format cFmt = nri::Format::UNKNOWN;
        glm::vec3 cMax(0.0f), cAvg(0.0f);
        std::vector<uint8_t> cBytes;
        ASSERT_TRUE(readbackTexture(rt->compositeRT->GetColorAttachment(0), cw, ch, cPitch, cFmt, cBytes));
        sampleRGBStats(cBytes, cw, ch, cPitch, cFmt, true, cNonZero, cNanInf, cMax, cAvg);

        std::printf("[SPONZA LIGHT ON] DiffuseOutput nonZero=%u avg=(%.4f,%.4f,%.4f) nanInf=%u | Composite[IRRAD] nonBlackCenter=%u avg=(%.4f,%.4f,%.4f)\n",
            dNonZero, dAvg.r, dAvg.g, dAvg.b, dNanInf, cNonZero, cAvg.r, cAvg.g, cAvg.b);
        std::fflush(stdout);
        EXPECT_GT(dNonZero, 1000u);
        EXPECT_EQ(dNanInf, 0u);
        EXPECT_GT(cNonZero, 1000u);
        EXPECT_EQ(cNanInf, 0u);
    }

    sceneRenderer->SetActiveScene(nullptr);
    sceneRenderer.reset();
    scene.reset();
    project->SetActiveScene(nullptr);
    assetManager->Reset();
    ignite::Texture::ClearRetiredStagingBuffers(0, true);
    project.reset();
    ignite::Project::CloseActive();
}

TEST(SCGIGPUPipelineTests, SponzaMaskedPolesAndBackCorridorSmoothness)
{
    auto *dm = ignite::DeviceManager::GetInstance();
    if (!dm || !dm->GetDevice())
    {
        GTEST_SKIP() << "No active GPU device available";
    }

    const std::filesystem::path projPath = ignite::test::StarterProjectDir("Hello") / "Hello.ixproj";
    const std::filesystem::path scenePath = ignite::test::StarterProjectDir("Hello") / "Assets/Scenes/Default.ixscene";
    std::error_code ec;
    if (!std::filesystem::exists(projPath, ec) || !std::filesystem::exists(scenePath, ec))
    {
        GTEST_SKIP() << "Real Hello project / Default.ixscene (Sponza) not found";
    }

    Ref<ignite::Project> project = ignite::Project::Deserialize(projPath);
    ASSERT_NE(project, nullptr);

    ignite::AssetManager *assetManager = ignite::AssetManager::GetInstance();
    ASSERT_NE(assetManager, nullptr);
    assetManager->SetActiveProject(project);

    Ref<ignite::Scene> scene = ignite::SceneSerializer::Deserialize(scenePath, project.get());
    ASSERT_NE(scene, nullptr);
    project->SetActiveScene(scene);

    if (scene->registry)
    {
        auto smView = scene->registry->view<ignite::StaticMeshComponent>();
        for (entt::entity e : smView)
        {
            const auto &smc = smView.get<ignite::StaticMeshComponent>(e);
            if (smc.handle != ignite::AssetHandle(0) && !ignite::Renderer::IsDefaultMeshHandle(smc.handle))
                assetManager->LoadAssetImmediate(smc.handle);
            for (const auto &mh : smc.materialOverrides)
            {
                if (mh != ignite::AssetHandle(0))
                    assetManager->LoadAssetImmediate(mh);
            }
        }
    }
    scene->UpdateTransforms(0.016f);

    constexpr uint32_t kWidth = 640u;
    constexpr uint32_t kHeight = 360u;

    ignite::ICamera camera;
    camera.fov = 60.0f;
    camera.nearPlane = 0.1f;
    camera.farPlane = 500.0f;
    glm::vec3 startPos(31.37f, 10.90f, 8.85f);
    glm::vec3 startFwd(-1.0f, -0.1f, 0.0f);
    if (scene->registry)
    {
        auto camView = scene->registry->view<ignite::TransformComponent, ignite::CameraComponent>();
        for (entt::entity e : camView)
        {
            const auto &[tr, cc] = camView.get<ignite::TransformComponent, ignite::CameraComponent>(e);
            if (cc.primary)
            {
                camera.fov = cc.camera.fov;
                camera.nearPlane = cc.camera.nearPlane;
                camera.farPlane = cc.camera.farPlane;
                startPos = tr.world.translation;
                startFwd = glm::normalize(tr.world.rotation * glm::vec3(0.0f, 0.0f, -1.0f));
                break;
            }
        }
    }

    auto setCam = [&](const glm::vec3 &pos, const glm::vec3 &fwd)
    {
        camera.position = pos;
        camera.SetView(glm::lookAt(pos, pos + glm::normalize(fwd) * 10.0f, glm::vec3(0.0f, 1.0f, 0.0f)));
        camera.UpdateProjection(kWidth, kHeight);
    };

    setCam(startPos, startFwd);
    Ref<ignite::SceneRenderer> sceneRenderer = CreateRef<ignite::SceneRenderer>();
    sceneRenderer->SetActiveScene(scene);
    auto &rs = sceneRenderer->sceneRenderSettings;
    rs.giBackend = ignite::GIBackend::SurfaceCacheGI;
    rs.sampleMethod = ignite::SampleMethod::TAA;
    rs.enableDepthPrepass = true;
    rs.enableGPUCulling = true;
    rs.enableSSR = true;
    rs.enableAsyncCompute = true;
    rs.aoModeOverride = 2;
    rs.scgiTraceBackend = 0; // Auto/RayQuery
    rs.scgiBounceCount = 2;
    rs.scgiIntensity = 1.0f;
    rs.scgiTemporalStability = 0.96f;
    rs.scgiRaysPerPatch = 16u;
    rs.scgiBaseCellSize = 0.15f;
    rs.scgiBaseHalfExtent = 10.0f;
    rs.scgiEnableRIS = true;
    rs.scgiEnableEmissiveMIS = true;
    rs.scgiBouncePatchAlloc = true;
    rs.scgiSpatialFilter = true;
    rs.scgiPatchWarping = true;
    rs.scgiResolveHalfRes = true;
    sceneRenderer->ResizeFramebuffer(&camera, kWidth, kHeight);

    ignite::Renderer *renderer = ignite::Application::GetInstance()->GetRenderer();
    ASSERT_NE(renderer, nullptr);
    const auto &nri = dm->GetCoreInterface();
    nri::Device *device = dm->GetDevice();

    auto readbackTexture = [&](const Ref<ignite::Texture> &tex, uint32_t &outW, uint32_t &outH, uint32_t &outRowPitch, nri::Format &outFmt, std::vector<uint8_t> &out) -> bool
    {
        if (!tex || !tex->GetHandle())
            return false;
        outW = static_cast<uint32_t>(std::max(tex->GetWidth(), 1));
        outH = static_cast<uint32_t>(std::max(tex->GetHeight(), 1));
        outFmt = tex->GetFormat();
        uint32_t bpp = (outFmt == nri::Format::RGBA16_SFLOAT) ? 8u : 4u;
        outRowPitch = ((outW * bpp) + 255u) & ~255u;
        const uint64_t totalBytes = static_cast<uint64_t>(outRowPitch) * outH;
        nri::BufferDesc rbDesc{};
        rbDesc.size = totalBytes;
        rbDesc.usage = nri::BufferUsageBits::NONE;
        nri::Buffer *rb = nullptr;
        if (nri.CreateCommittedBuffer(*device, nri::MemoryLocation::HOST_READBACK, 1.0f, rbDesc, rb) != nri::Result::SUCCESS)
            return false;
        nri::CommandAllocator *alloc = nullptr;
        nri::CommandBuffer *cmd = nullptr;
        nri::Fence *fence = nullptr;
        bool ok = false;
        if (nri.CreateCommandAllocator(*dm->GetGraphicsQueue(), alloc) == nri::Result::SUCCESS
            && nri.CreateCommandBuffer(*alloc, cmd) == nri::Result::SUCCESS
            && nri.CreateFence(*device, {}, fence) == nri::Result::SUCCESS)
        {
            const nri::Layout curLayout = tex->GetCurrentLayout();
            const nri::AccessBits curAccess = tex->GetCurrentAccess();
            const nri::StageBits curStages = tex->GetCurrentStages();
            nri.BeginCommandBuffer(*cmd, nullptr);
            nri::TextureBarrierDesc pre{};
            pre.texture = tex->GetHandle();
            pre.before = { curAccess, curLayout, curStages };
            pre.after = { nri::AccessBits::COPY_SOURCE, nri::Layout::COPY_SOURCE, nri::StageBits::COPY };
            pre.mipOffset = 0; pre.mipNum = 1; pre.layerOffset = 0; pre.layerNum = 1; pre.planes = nri::PlaneBits::ALL;
            nri::BarrierDesc bd{}; bd.textures = &pre; bd.textureNum = 1;
            nri.CmdBarrier(*cmd, bd);
            nri::TextureDataLayoutDesc dstLayout{};
            dstLayout.offset = 0; dstLayout.rowPitch = outRowPitch; dstLayout.slicePitch = static_cast<uint32_t>(totalBytes);
            nri::TextureRegionDesc srcRegion{};
            srcRegion.width = static_cast<nri::Dim_t>(outW); srcRegion.height = static_cast<nri::Dim_t>(outH); srcRegion.depth = 1;
            nri.CmdReadbackTextureToBuffer(*cmd, *rb, dstLayout, *tex->GetHandle(), srcRegion);
            nri::TextureBarrierDesc post = pre; post.before = pre.after; post.after = { curAccess, curLayout, curStages };
            bd.textures = &post;
            nri.CmdBarrier(*cmd, bd);
            nri.EndCommandBuffer(*cmd);
            {
                std::lock_guard<std::mutex> lock(ignite::GPUUploadSync::GetQueueMutex());
                nri::FenceSubmitDesc signal = { fence, 1 };
                nri::QueueSubmitDesc submit{}; submit.commandBuffers = &cmd; submit.commandBufferNum = 1;
                submit.signalFences = &signal; submit.signalFenceNum = 1;
                nri.QueueSubmit(*dm->GetGraphicsQueue(), submit);
                nri.Wait(*fence, 1);
            }
            if (const void *mapped = nri.MapBuffer(*rb, 0, totalBytes))
            {
                out.resize(totalBytes);
                std::memcpy(out.data(), mapped, totalBytes);
                nri.UnmapBuffer(*rb);
                ok = true;
            }
        }
        if (fence) nri.DestroyFence(fence);
        if (cmd) nri.DestroyCommandBuffer(cmd);
        if (alloc) nri.DestroyCommandAllocator(alloc);
        nri.DestroyBuffer(rb);
        return ok;
    };

    auto decodeUFloat = [](uint32_t bits, uint32_t mantissaBits) -> float
    {
        const uint32_t exp = bits >> mantissaBits;
        const uint32_t mant = bits & ((1u << mantissaBits) - 1u);
        if (exp == 0u) return std::ldexp(static_cast<float>(mant), -14 - static_cast<int>(mantissaBits));
        if (exp == 31u) return (mant == 0u) ? std::numeric_limits<float>::infinity() : std::numeric_limits<float>::quiet_NaN();
        return std::ldexp(1.0f + static_cast<float>(mant) / static_cast<float>(1u << mantissaBits), static_cast<int>(exp) - 15);
    };

    auto computeLocalStats = [&](const Ref<ignite::Texture> &tex, const char *label,
        uint32_t &outNanInf, uint32_t &outBlackCenter, float &outAvgLum, float &outSpikeRatio)
    {
        uint32_t w = 0, h = 0, rowPitch = 0;
        nri::Format fmt = nri::Format::UNKNOWN;
        std::vector<uint8_t> bytes;
        ASSERT_TRUE(readbackTexture(tex, w, h, rowPitch, fmt, bytes));

        std::vector<float> lum(size_t(w) * h, 0.0f);
        outNanInf = 0u;
        for (uint32_t y = 0u; y < h; ++y)
        {
            const uint8_t *row = bytes.data() + size_t(y) * rowPitch;
            for (uint32_t x = 0u; x < w; ++x)
            {
                glm::vec3 rgb(0.0f);
                if (fmt == nri::Format::R11_G11_B10_UFLOAT)
                {
                    uint32_t p = 0u; std::memcpy(&p, row + x * 4u, 4u);
                    rgb = glm::vec3(decodeUFloat(p & 0x7FFu, 6u), decodeUFloat((p >> 11u) & 0x7FFu, 6u), decodeUFloat((p >> 22u) & 0x3FFu, 5u));
                }
                else if (fmt == nri::Format::RGBA16_SFLOAT)
                {
                    uint16_t h4[4]{}; std::memcpy(h4, row + x * 8u, 8u);
                    rgb = glm::vec3(glm::unpackHalf1x16(h4[0]), glm::unpackHalf1x16(h4[1]), glm::unpackHalf1x16(h4[2]));
                }
                if (!std::isfinite(rgb.r) || !std::isfinite(rgb.g) || !std::isfinite(rgb.b))
                {
                    ++outNanInf;
                    continue;
                }
                lum[size_t(y) * w + x] = std::max(0.0f, 0.2126f * rgb.r + 0.7152f * rgb.g + 0.0722f * rgb.b);
            }
        }

        const uint32_t x0 = w / 4u, x1 = (w * 3u) / 4u;
        const uint32_t y0 = h / 4u, y1 = (h * 3u) / 4u;
        double sum = 0.0;
        uint32_t cnt = 0u;
        outBlackCenter = 0u;
        uint32_t spikes = 0u;
        for (uint32_t y = y0 + 16u; y + 16u < y1; ++y)
        {
            for (uint32_t x = x0 + 16u; x + 16u < x1; ++x)
            {
                const float c = lum[size_t(y) * w + x];
                if (c < 0.002f) ++outBlackCenter;
                sum += c;
                ++cnt;
                // Compare against 4-direction 16px neighborhood mean to detect polka-dot spikes
                const float nb = 0.25f * (
                    lum[size_t(y) * w + (x - 16u)] + lum[size_t(y) * w + (x + 16u)]
                    + lum[size_t(y - 16u) * w + x] + lum[size_t(y + 16u) * w + x]);
                if (c > std::max(nb * 2.5f, 0.04f) || nb > std::max(c * 2.5f, 0.04f))
                    ++spikes;
            }
        }
        outAvgLum = (cnt > 0u) ? static_cast<float>(sum / double(cnt)) : 0.0f;
        outSpikeRatio = (cnt > 0u) ? (float(spikes) / float(cnt)) : 0.0f;
        std::printf("[SMOOTHNESS %s] avgLum=%.4f blackCenter=%u/%u spikeRatio=%.4f nanInf=%u\n",
            label, outAvgLum, outBlackCenter, cnt, outSpikeRatio, outNanInf);
        std::fflush(stdout);
    };

    uint64_t frameIdx = 1;
    // View 1: Initial view looking across courtyard, curtains, and vine-covered poles
    setCam(startPos, startFwd);
    for (int f = 0; f < 40; ++f)
    {
        sceneRenderer->SetRenderMode(RENDER_MODE_COLOR);
        renderer->BeginFrame(frameIdx++);
        sceneRenderer->BeginFrame();
        sceneRenderer->Render(&camera, ignite::Renderer::GetCurrentFrameContext(), false);
    }
    ignite::GPUUploadSync::DeviceWaitIdle(device);

    auto rt = sceneRenderer->GetRenderTarget(&camera);
    ASSERT_NE(rt, nullptr);
    ASSERT_NE(rt->scgiViewState, nullptr);
    ASSERT_NE(rt->scgiViewState->diffuseOutput, nullptr);

    {
        uint32_t nanInf = 0, blackCnt = 0; float avgLum = 0, spikeRatio = 0;
        computeLocalStats(rt->scgiViewState->diffuseOutput, "PolesCurtains", nanInf, blackCnt, avgLum, spikeRatio);
        EXPECT_EQ(nanInf, 0u);
        EXPECT_GT(avgLum, 0.05f);
        EXPECT_LT(blackCnt, 200u);
    }

    // View 2: Rotate camera 180 degrees behind into shadowed back corridor
    setCam(startPos, -startFwd);
    for (int f = 0; f < 50; ++f)
    {
        sceneRenderer->SetRenderMode(RENDER_MODE_COLOR);
        renderer->BeginFrame(frameIdx++);
        sceneRenderer->BeginFrame();
        sceneRenderer->Render(&camera, ignite::Renderer::GetCurrentFrameContext(), false);
    }
    ignite::GPUUploadSync::DeviceWaitIdle(device);

    {
        uint32_t nanInf = 0, blackCnt = 0; float avgLum = 0, spikeRatio = 0;
        computeLocalStats(rt->scgiViewState->diffuseOutput, "BackCorridor", nanInf, blackCnt, avgLum, spikeRatio);
        EXPECT_EQ(nanInf, 0u);
        EXPECT_LT(spikeRatio, 0.15f);
    }

    sceneRenderer->SetActiveScene(nullptr);
    sceneRenderer.reset();
    scene.reset();
    project->SetActiveScene(nullptr);
    assetManager->Reset();
    ignite::Texture::ClearRetiredStagingBuffers(0, true);
    project.reset();
    ignite::Project::CloseActive();
}
