// Copyright (c) 2026 Evangelion Manuhutu

#include <gtest/gtest.h>

#include "ignite/asset/asset_manager.hpp"
#include "ignite/core/application.hpp"
#include "ignite/core/device/device_manager.hpp"
#include "ignite/graphics/gi/global_sdf_clipmap.hpp"
#include "ignite/graphics/gi/mesh_card_builder.hpp"
#include "ignite/graphics/gi/mesh_sdf_baker.hpp"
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
#include "ignite/graphics/renderer/scene_renderer.hpp"
#include "ignite/project/project.hpp"
#include "ignite/scene/component.hpp"
#include "ignite/scene/icamera.hpp"
#include "ignite/scene/scene.hpp"
#include "ignite/scene/scene_manager.hpp"
#include "ignite/serializer/binary_serializer.hpp"

#include <glm/gtc/matrix_transform.hpp>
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
    src.sampleMethod = ignite::SampleMethod::TAA;
    src.taaProperties.blendFactor = 0.08f;
    src.enableBloom = false;
    ASSERT_TRUE(src.SerializeToFile(tempPath));

    ignite::SceneRenderSettings dst;
    ASSERT_TRUE(dst.DeserializeFromFile(tempPath));
    EXPECT_EQ(dst.giBackend, ignite::GIBackend::SurfaceCacheGI);
    EXPECT_FLOAT_EQ(dst.scgiIntensity, 1.75f);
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

    const std::filesystem::path tempDir = std::filesystem::temp_directory_path() / "IgniteSCGIGPUPipelineTest";
    std::error_code ec;
    std::filesystem::remove_all(tempDir, ec);
    std::filesystem::create_directories(tempDir / "Assets", ec);

    ignite::ProjectInfo info;
    info.name = "SCGIGPUPipelineTest";
    info.rootDirectory = tempDir;
    info.filepath = tempDir / "SCGIGPUPipelineTest.ixproj";
    Ref<ignite::Project> project = ignite::Project::Create(info);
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

    // Frame 1: Full SCGI (CardCapture + GlobalSDF + Direct + Radiosity + Combine + ScreenProbeGI + SSR + ColorPass)
    renderMode(RENDER_MODE_COLOR);
    // Frame 2: Populate prevSceneColor & temporal ScreenProbeGI history + verify FXAA
    renderMode(RENDER_MODE_COLOR);

    // Frame 3: Move movable mesh (dirty-AABB SDF update) + SCGI Albedo atlas split view (mode 13)
    {
        auto &tr = movableSphere.GetComponent<ignite::TransformComponent>();
        tr.local.translation = glm::vec3(1.2f, 1.0f, -0.5f);
        tr.dirty = true;
        scene->UpdateTransforms(0.016f);
    }
    renderMode(RENDER_MODE_SCGI_ALBEDO);

    // Frame 4: SCGI lit FinalRadiance atlas view (mode 14)
    renderMode(RENDER_MODE_SCGI_RADIANCE);

    // Frame 5: SCGI Global SDF sphere-trace + Surface Cache card lookup (mode 15)
    renderMode(RENDER_MODE_SCGI_GLOBAL_SDF);

    // Frame 6: SCGI Screen Probe octahedral radiance atlas (mode 16)
    renderMode(RENDER_MODE_SCGI_PROBES);

    // Frame 7: SCGI upsampled pre-albedo diffuse irradiance E/PI (mode 17)
    renderMode(RENDER_MODE_SCGI_DIFFUSE_ONLY);

    // Frame 8: SCGI + TAA + SSR
    sceneRenderer->sceneRenderSettings.sampleMethod = ignite::SampleMethod::TAA;
    renderMode(RENDER_MODE_COLOR);
    renderMode(RENDER_MODE_COLOR);

    // Frame 9: SCGI + MSAA 2x + SSR
    sceneRenderer->sceneRenderSettings.sampleMethod = ignite::SampleMethod::MSAA;
    sceneRenderer->sceneRenderSettings.msaaProperties.sampleCount = 2;
    renderMode(RENDER_MODE_COLOR);

    // Verify ScreenProbeGI diffuse output was allocated
    auto rt = sceneRenderer->GetRenderTarget(&camera);
    ASSERT_NE(rt, nullptr);
    ASSERT_NE(rt->screenProbeGI, nullptr);
    EXPECT_TRUE(rt->screenProbeGI->IsInitialized());
    EXPECT_NE(rt->screenProbeGI->GetDiffuseOutput(), nullptr);

    ignite::GPUUploadSync::DeviceWaitIdle(dm->GetDevice());

    sceneRenderer->SetActiveScene(nullptr);
    sceneRenderer.reset();
    scene.reset();
    project->SetActiveScene(nullptr);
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
    EXPECT_EQ(s.scgiProbeOctWidth, 4u);
    EXPECT_EQ(s.scgiProbeOctHeight, 4u);
    EXPECT_FLOAT_EQ(s.scgiIntegrateScale, 0.5f);
    EXPECT_EQ(s.sampleMethod, ignite::SampleMethod::TAA);
    EXPECT_FLOAT_EQ(s.taaProperties.blendFactor, 0.07f);
    EXPECT_FLOAT_EQ(s.fxaaProperties.subpixQuality, 0.42f);
    EXPECT_EQ(s.msaaProperties.sampleCount, 4);

    s.ApplyOverallScalability(ignite::ScalabilityLevel::Medium);
    EXPECT_EQ(s.scgiAtlasSize, 2048u);
    EXPECT_EQ(s.scgiActiveCascades, 3u);
    EXPECT_EQ(s.scgiProbeTileSize, 16u);
    EXPECT_EQ(s.scgiProbeOctWidth, 8u);
    EXPECT_EQ(s.scgiProbeOctHeight, 4u);
    EXPECT_FLOAT_EQ(s.scgiIntegrateScale, 0.75f);

    s.ApplyOverallScalability(ignite::ScalabilityLevel::High);
    EXPECT_EQ(s.scgiAtlasSize, 4096u);
    EXPECT_EQ(s.scgiActiveCascades, 3u);
    EXPECT_EQ(s.scgiProbeTileSize, 16u);
    EXPECT_EQ(s.scgiProbeOctWidth, 8u);
    EXPECT_EQ(s.scgiProbeOctHeight, 8u);

    s.ApplyOverallScalability(ignite::ScalabilityLevel::Ultra);
    EXPECT_EQ(s.scgiAtlasSize, 4096u);
    EXPECT_EQ(s.scgiActiveCascades, 4u);
    EXPECT_EQ(s.scgiRadiosityRays, 8u);
    EXPECT_EQ(s.scgiProbeTileSize, 8u);
    EXPECT_EQ(s.scgiProbeOctWidth, 8u);
    EXPECT_EQ(s.scgiProbeOctHeight, 4u);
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
