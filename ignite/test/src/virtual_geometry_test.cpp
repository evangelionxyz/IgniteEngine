// Copyright (c) 2026 Evangelion Manuhutu

#include "shared_test_project.hpp"
#include <gtest/gtest.h>

#include "ignite/asset/asset_manager.hpp"
#include "ignite/core/application.hpp"
#include "ignite/core/device/device_manager.hpp"
#include "ignite/graphics/bindless_system.hpp"
#include "ignite/graphics/gpu_upload_sync.hpp"
#include "ignite/graphics/objects/material.hpp"
#include "ignite/graphics/objects/mesh.hpp"
#include "ignite/graphics/objects/mesh_builder.hpp"
#include "ignite/graphics/objects/mesh_optimizer.hpp"
#include "ignite/graphics/renderer.hpp"
#include "ignite/graphics/renderer/scene_renderer.hpp"
#include "ignite/graphics/texture.hpp"
#include "ignite/graphics/virtual_geometry_pool.hpp"
#include "ignite/project/project.hpp"
#include "ignite/scene/component.hpp"
#include "ignite/scene/icamera.hpp"
#include "ignite/scene/scene.hpp"
#include "ignite/scene/scene_manager.hpp"
#include "ignite/serializer/binary_serializer.hpp"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/packing.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <vector>

namespace
{
    Ref<ignite::MeshPrimitive<ignite::VertexMeshStatic>> CreateBumpyGridPrimitive(uint32_t gridSize = 32u)
    {
        std::vector<ignite::VertexMeshStatic> verts;
        std::vector<uint32_t> indices;
        verts.reserve(static_cast<size_t>(gridSize + 1u) * (gridSize + 1u));

        for (uint32_t z = 0; z <= gridSize; ++z)
        {
            for (uint32_t x = 0; x <= gridSize; ++x)
            {
                ignite::VertexMeshStatic v{};
                const float fx = static_cast<float>(x) / static_cast<float>(gridSize);
                const float fz = static_cast<float>(z) / static_cast<float>(gridSize);
                const float h = std::sin(fx * 12.0f) * std::cos(fz * 10.0f) * 0.6f
                    + std::sin((fx + fz) * 20.0f) * 0.15f;
                v.position = glm::vec3((fx - 0.5f) * 10.0f, h, (fz - 0.5f) * 10.0f);
                v.normal = glm::vec3(0.0f, 1.0f, 0.0f);
                v.tangent = glm::vec3(1.0f, 0.0f, 0.0f);
                v.bitangent = glm::vec3(0.0f, 0.0f, 1.0f);
                v.uv = glm::vec2(fx, fz);
                v.color = glm::vec4(1.0f);
                verts.push_back(v);
            }
        }

        const uint32_t stride = gridSize + 1u;
        for (uint32_t z = 0; z < gridSize; ++z)
        {
            for (uint32_t x = 0; x < gridSize; ++x)
            {
                const uint32_t i0 = z * stride + x;
                const uint32_t i1 = i0 + 1u;
                const uint32_t i2 = i0 + stride + 1u;
                const uint32_t i3 = i0 + stride;
                // CCW outward (+Y)
                indices.push_back(i0);
                indices.push_back(i2);
                indices.push_back(i1);
                indices.push_back(i0);
                indices.push_back(i3);
                indices.push_back(i2);
            }
        }

        auto prim = ignite::MeshPrimitive<ignite::VertexMeshStatic>::Create(verts, indices);
        return prim;
    }

    float ProjectErrorToPixelsCPU(const glm::vec3 &camPos, float projScaleY, const glm::vec3 &center, float radius, float err)
    {
        if (err <= 0.0f)
            return 0.0f;
        if (err >= 1e30f)
            return 1e30f;
        const float dist = std::max(glm::length(center - camPos) - radius, 0.001f);
        return (err * projScaleY) / dist;
    }

    void ValidateDAGInvariants(const ignite::VirtualGeometryData &vg, const char *label)
    {
        SCOPED_TRACE(label);
        ASSERT_TRUE(vg.IsValid());
        EXPECT_GE(vg.maxLodLevel, 1u);
        EXPECT_GT(vg.leafClusterCount, 0u);
        EXPECT_EQ(vg.clusterTriangles.size() % 4u, 0u);

        uint32_t rootCount = 0u;
        for (size_t i = 0; i < vg.clusters.size(); ++i)
        {
            const auto &c = vg.clusters[i];
            EXPECT_GT(c.triangleCount, 0u);
            EXPECT_LE(c.triangleCount, 128u);
            EXPECT_LE(c.vertexCount, 64u);
            EXPECT_GT(c.boundRadius, 0.0f);
            EXPECT_GT(c.lodBoundRadius, 0.0f);
            EXPECT_EQ(c.meshMaxLod, vg.maxLodLevel);

            if (c.lodLevel == 0u)
            {
                EXPECT_FLOAT_EQ(c.lodError, 0.0f);
            }

            if (c.parentError >= 1e30f)
            {
                ++rootCount;
            }
            else
            {
                EXPECT_GT(c.parentError, c.lodError);
                const float dist = glm::length(c.parentBoundCenter - c.lodBoundCenter);
                EXPECT_LE(dist + c.lodBoundRadius, c.parentBoundRadius + 1e-2f);
            }
        }
        EXPECT_GT(rootCount, 0u);

        // Simulate the GPU crack-free two-sphere cut across 25 camera distances.
        constexpr float kProjScaleY = 500.0f;
        constexpr float kThresholdPx = 1.0f;
        double prevAvgLod = -1.0;
        double firstAvgLod = 0.0;
        double lastAvgLod = 0.0;

        for (int step = 0; step < 25; ++step)
        {
            const float t = static_cast<float>(step) / 24.0f;
            const float dist = 0.5f * std::pow(1000.0f, t); // 0.5 .. 500.0
            const glm::vec3 camPos(0.0f, 0.0f, dist);

            uint32_t selectedCount = 0u;
            double lodSum = 0.0;
            for (const auto &c : vg.clusters)
            {
                const float selfErr = ProjectErrorToPixelsCPU(camPos, kProjScaleY, c.lodBoundCenter, c.lodBoundRadius, c.lodError);
                const float parentErr = ProjectErrorToPixelsCPU(camPos, kProjScaleY, c.parentBoundCenter, c.parentBoundRadius, c.parentError);
                if (selfErr <= kThresholdPx && parentErr > kThresholdPx)
                {
                    ++selectedCount;
                    lodSum += static_cast<double>(c.lodLevel);
                }
            }
            EXPECT_GT(selectedCount, 0u) << "Empty DAG cut at distance " << dist;
            const double avgLod = (selectedCount > 0u) ? (lodSum / static_cast<double>(selectedCount)) : 0.0;
            if (prevAvgLod >= 0.0)
            {
                EXPECT_GE(avgLod + 1e-4, prevAvgLod) << "LOD regressed at distance " << dist;
            }
            if (step == 0) firstAvgLod = avgLod;
            if (step == 24) lastAvgLod = avgLod;
            prevAvgLod = avgLod;
        }

        EXPECT_NEAR(firstAvgLod, 0.0, 1e-4);
        EXPECT_GE(lastAvgLod, firstAvgLod);
    }

    bool ReadbackTexture(
        const Ref<ignite::Texture> &tex,
        uint32_t &outW, uint32_t &outH, uint32_t &outRowPitch,
        nri::Format &outFmt, std::vector<uint8_t> &out)
    {
        auto *dm = ignite::DeviceManager::GetInstance();
        if (!dm || !dm->GetDevice() || !tex || !tex->GetHandle())
            return false;
        nri::Device *device = dm->GetDevice();
        const auto &nri = dm->GetCoreInterface();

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
    }

    float DecodeUFloat(uint32_t bits, uint32_t mantissaBits)
    {
        const uint32_t exp = bits >> mantissaBits;
        const uint32_t mant = bits & ((1u << mantissaBits) - 1u);
        if (exp == 0u)
            return std::ldexp(static_cast<float>(mant), -14 - static_cast<int>(mantissaBits));
        if (exp == 31u)
            return (mant == 0u) ? std::numeric_limits<float>::infinity() : std::numeric_limits<float>::quiet_NaN();
        return std::ldexp(1.0f + static_cast<float>(mant) / static_cast<float>(1u << mantissaBits), static_cast<int>(exp) - 15);
    }

    glm::vec3 DecodePixelRGB(const uint8_t *row, uint32_t x, nri::Format fmt)
    {
        if (fmt == nri::Format::R11_G11_B10_UFLOAT)
        {
            uint32_t p = 0u;
            std::memcpy(&p, row + x * 4u, 4u);
            return glm::vec3(
                DecodeUFloat(p & 0x7FFu, 6u),
                DecodeUFloat((p >> 11u) & 0x7FFu, 6u),
                DecodeUFloat((p >> 22u) & 0x3FFu, 5u));
        }
        if (fmt == nri::Format::RGBA16_SFLOAT)
        {
            uint16_t h4[4]{};
            std::memcpy(h4, row + x * 8u, 8u);
            return glm::vec3(glm::unpackHalf1x16(h4[0]), glm::unpackHalf1x16(h4[1]), glm::unpackHalf1x16(h4[2]));
        }
        return glm::vec3(row[x * 4u + 0u] / 255.0f, row[x * 4u + 1u] / 255.0f, row[x * 4u + 2u] / 255.0f);
    }
}

TEST(VirtualGeometryDAG, InvariantsAndCrackFreeCut)
{
    // 1. 32x32 bumpy heightfield grid (2,048 triangles)
    {
        auto gridPrim = CreateBumpyGridPrimitive(32u);
        ASSERT_NE(gridPrim, nullptr);
        ignite::VirtualGeometryData vg;
        ASSERT_TRUE(ignite::MeshOptimizer::BuildVirtualGeometry(*gridPrim, vg));
        ValidateDAGInvariants(vg, "BumpyGrid32x32");
    }

    // 2. High-subdivision sphere (~3,000 triangles)
    {
        ignite::MeshBuilder mb = ignite::MeshBuilder::CreateSphere(1.0f, 32u, 48u);
        Ref<ignite::StaticMesh> sphere = mb.BuildStaticMesh("VGeomTestSphere", ignite::AssetHandle(0), false);
        ASSERT_NE(sphere, nullptr);
        ASSERT_FALSE(sphere->GetMeshInstances().empty());
        auto prim = sphere->GetMeshInstances()[0]->GetPrimitive();
        ASSERT_NE(prim, nullptr);

        ignite::VirtualGeometryData vg;
        ASSERT_TRUE(ignite::MeshOptimizer::BuildVirtualGeometry(*prim, vg));
        ValidateDAGInvariants(vg, "Sphere32x48");
    }
}

TEST(VirtualGeometryDAG, BinarySerializationVGEORoundTrip)
{
    const std::filesystem::path tempDir = std::filesystem::temp_directory_path() / "ignite_vgeom_tests";
    std::filesystem::create_directories(tempDir);
    const std::filesystem::path legacyPath = tempDir / "grid_legacy.mesh";
    const std::filesystem::path vgeoPath = tempDir / "grid_vgeo.mesh";
    const std::filesystem::path unknownVerPath = tempDir / "grid_unknown_vgeo.mesh";

    auto prim = CreateBumpyGridPrimitive(32u);
    auto mesh = ignite::StaticMesh::Create();
    ASSERT_NE(mesh, nullptr);
    mesh->AddMeshInstance(ignite::StaticMeshInstance::Create("BumpyGrid", prim));

    // 1. Legacy mesh without VGEO chunk loads cleanly
    ignite::BinarySerializer::SerializeMesh<ignite::StaticMesh, ignite::VertexMeshStatic>(mesh.get(), legacyPath);
    ASSERT_TRUE(std::filesystem::exists(legacyPath));
    auto legacyLoaded = ignite::BinarySerializer::DeserializeMesh<ignite::StaticMesh, ignite::VertexMeshStatic>(legacyPath);
    ASSERT_NE(legacyLoaded, nullptr);
    EXPECT_FALSE(legacyLoaded->HasVirtualGeometry());

    // 2. Build VGEO and verify bit-for-bit round-trip
    ASSERT_TRUE(mesh->BuildVirtualGeometry());
    ASSERT_TRUE(mesh->HasVirtualGeometry());
    ignite::BinarySerializer::SerializeMesh<ignite::StaticMesh, ignite::VertexMeshStatic>(mesh.get(), vgeoPath);
    ASSERT_TRUE(std::filesystem::exists(vgeoPath));

    auto loaded = ignite::BinarySerializer::DeserializeMesh<ignite::StaticMesh, ignite::VertexMeshStatic>(vgeoPath);
    ASSERT_NE(loaded, nullptr);
    ASSERT_TRUE(loaded->HasVirtualGeometry());
    ASSERT_EQ(loaded->GetMeshInstances().size(), 1u);

    const auto &srcVG = mesh->GetMeshInstances()[0]->GetPrimitive()->virtualGeometry;
    const auto &dstVG = loaded->GetMeshInstances()[0]->GetPrimitive()->virtualGeometry;

    ASSERT_EQ(dstVG.clusters.size(), srcVG.clusters.size());
    EXPECT_EQ(std::memcmp(dstVG.clusters.data(), srcVG.clusters.data(), srcVG.clusters.size() * sizeof(ignite::VirtualClusterGPU)), 0);
    EXPECT_EQ(dstVG.clusterVertices, srcVG.clusterVertices);
    EXPECT_EQ(dstVG.clusterTriangles, srcVG.clusterTriangles);
    EXPECT_EQ(dstVG.maxLodLevel, srcVG.maxLodLevel);
    EXPECT_EQ(dstVG.leafClusterCount, srcVG.leafClusterCount);

    // 3. Unknown future VGEO chunk version is cleanly skipped
    {
        std::filesystem::copy_file(legacyPath, unknownVerPath, std::filesystem::copy_options::overwrite_existing);
        std::ofstream out(unknownVerPath, std::ios::binary | std::ios::app);
        const uint32_t magic = ignite::kMeshVGeomMagic;
        const uint32_t version = 99u;
        const uint32_t payloadBytes = 12u;
        const uint8_t junk[12] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12 };
        out.write(reinterpret_cast<const char *>(&magic), sizeof(magic));
        out.write(reinterpret_cast<const char *>(&version), sizeof(version));
        out.write(reinterpret_cast<const char *>(&payloadBytes), sizeof(payloadBytes));
        out.write(reinterpret_cast<const char *>(junk), sizeof(junk));
    }
    auto skipped = ignite::BinarySerializer::DeserializeMesh<ignite::StaticMesh, ignite::VertexMeshStatic>(unknownVerPath);
    ASSERT_NE(skipped, nullptr);
    EXPECT_FALSE(skipped->HasVirtualGeometry());

    std::error_code ec;
    std::filesystem::remove_all(tempDir, ec);
}

TEST(VirtualGeometryGPU, CullRasterResolveAndDebugViews)
{
    auto *dm = ignite::DeviceManager::GetInstance();
    auto *app = ignite::Application::GetInstance();
    if (!dm || !dm->GetDevice() || !app || !app->GetRenderer())
    {
        GTEST_SKIP() << "Headless GPU device/renderer unavailable";
    }

    auto *assetManager = ignite::AssetManager::GetInstance();
    ASSERT_NE(assetManager, nullptr);

    const std::filesystem::path tempDir = ignite::test::SharedTestProjectManager::GetSubdir(
        ignite::test::RenderingAndGITestTag::Name, "ignite_vgeom_gpu_test");
    std::error_code ec;
    std::filesystem::create_directories(tempDir / "Assets", ec);

    Ref<ignite::Project> project = ignite::test::SharedTestProjectManager::EnsureProject(
        ignite::test::RenderingAndGITestTag::Name,
        ignite::test::RenderingAndGITestTag::GenerateCSharpProject);
    ASSERT_NE(project, nullptr);
    assetManager->SetActiveProject(project);

    Ref<ignite::StaticMesh> nearSphere = ignite::MeshBuilder::CreateSphere(1.5f, 32u, 48u).BuildStaticMesh("VGeomNearSphere", ignite::AssetHandle(0), false);
    Ref<ignite::StaticMesh> farSphere = ignite::MeshBuilder::CreateSphere(0.3f, 24u, 32u).BuildStaticMesh("VGeomFarSphere", ignite::AssetHandle(0), false);
    ASSERT_NE(nearSphere, nullptr);
    ASSERT_NE(farSphere, nullptr);
    ASSERT_TRUE(nearSphere->BuildVirtualGeometry());
    ASSERT_TRUE(farSphere->BuildVirtualGeometry());

    const ignite::AssetHandle nearHandle(990001001ULL);
    const ignite::AssetHandle farHandle(990001002ULL);
    assetManager->AssignMetaData(nearHandle, ignite::AssetMetaData("Assets/vgeom_near.mesh", ignite::AssetType::StaticMesh));
    assetManager->AssignAsset(nearHandle, nearSphere);
    assetManager->AssignMetaData(farHandle, ignite::AssetMetaData("Assets/vgeom_far.mesh", ignite::AssetType::StaticMesh));
    assetManager->AssignAsset(farHandle, farSphere);

    Ref<ignite::Scene> scene = CreateRef<ignite::Scene>(project.get());
    project->SetActiveScene(scene);
    {
        ignite::Entity e = ignite::SceneManager::CreateEntity(scene.get(), "NearSphere", ignite::EntityType_Mesh);
        auto &tr = e.GetComponent<ignite::TransformComponent>();
        tr.local.translation = glm::vec3(0.0f, 0.0f, -5.0f);
        tr.world = tr.local;
        tr.dirty = true;
        auto &smc = e.AddComponent<ignite::StaticMeshComponent>();
        smc.handle = nearHandle;
    }
    {
        ignite::Entity e = ignite::SceneManager::CreateEntity(scene.get(), "FarSphere", ignite::EntityType_Mesh);
        auto &tr = e.GetComponent<ignite::TransformComponent>();
        tr.local.translation = glm::vec3(2.5f, 0.0f, -35.0f);
        tr.world = tr.local;
        tr.dirty = true;
        auto &smc = e.AddComponent<ignite::StaticMeshComponent>();
        smc.handle = farHandle;
    }
    {
        ignite::Entity lightEnt = ignite::SceneManager::CreateEntity(scene.get(), "Sun", ignite::EntityType_Node);
        auto &ltr = lightEnt.GetComponent<ignite::TransformComponent>();
        ltr.local.rotation = glm::angleAxis(glm::radians(-35.0f), glm::vec3(1.0f, 0.0f, 0.0f));
        ltr.world = ltr.local;
        ltr.dirty = true;
        auto &dl = lightEnt.AddComponent<ignite::DirectionalLightComponent>();
        dl.color = glm::vec4(1.0f);
        dl.intensity = 3.0f;
        dl.cascadeShadow = false;
    }
    scene->UpdateTransforms(0.016f);

    constexpr uint32_t kWidth = 320u;
    constexpr uint32_t kHeight = 180u;

    ignite::ICamera camera;
    camera.fov = 55.0f;
    camera.nearPlane = 0.1f;
    camera.farPlane = 200.0f;
    camera.position = glm::vec3(0.0f, 0.0f, 0.0f);
    camera.SetView(glm::lookAt(camera.position, glm::vec3(0.0f, 0.0f, -10.0f), glm::vec3(0.0f, 1.0f, 0.0f)));
    camera.UpdateProjection(kWidth, kHeight);

    Ref<ignite::SceneRenderer> sceneRenderer = CreateRef<ignite::SceneRenderer>();
    sceneRenderer->SetActiveScene(scene);
    auto &rs = sceneRenderer->sceneRenderSettings;
    rs.enableVirtualGeometry = true;
    rs.vgeomEnableHiZ = true;
    rs.vgeomTwoPassHiZ = true;
    rs.vgeomEnableSWRaster = true;
    rs.vgeomSWMaxRectPx = 64.0f;
    rs.enableDepthPrepass = true;
    rs.enableGPUCulling = true;
    rs.sampleMethod = ignite::SampleMethod::NONE;
    sceneRenderer->ResizeFramebuffer(&camera, kWidth, kHeight);

    ignite::Renderer *renderer = app->GetRenderer();
    uint64_t frameIdx = 1u;

    auto analyzeComposite = [&](uint32_t &outNonZero, uint32_t &outNanInf, uint32_t &outBlueHW, uint32_t &outOrangeSW)
    {
        outNonZero = 0u;
        outNanInf = 0u;
        outBlueHW = 0u;
        outOrangeSW = 0u;

        auto rt = sceneRenderer->GetRenderTarget(&camera);
        ASSERT_NE(rt, nullptr);
        ASSERT_NE(rt->compositeRT, nullptr);
        auto colorTex = rt->compositeRT->GetColorAttachment(0);
        ASSERT_NE(colorTex, nullptr);

        uint32_t w = 0u, h = 0u, rowPitch = 0u;
        nri::Format fmt = nri::Format::UNKNOWN;
        std::vector<uint8_t> bytes;
        ASSERT_TRUE(ReadbackTexture(colorTex, w, h, rowPitch, fmt, bytes));

        for (uint32_t y = 0; y < h; ++y)
        {
            const uint8_t *row = bytes.data() + static_cast<size_t>(y) * rowPitch;
            for (uint32_t x = 0; x < w; ++x)
            {
                const glm::vec3 rgb = DecodePixelRGB(row, x, fmt);
                if (!std::isfinite(rgb.r) || !std::isfinite(rgb.g) || !std::isfinite(rgb.b))
                {
                    ++outNanInf;
                    continue;
                }
                if (rgb.r > 0.005f || rgb.g > 0.005f || rgb.b > 0.005f)
                    ++outNonZero;
                if (rgb.b > rgb.r + 0.1f && rgb.b > 0.25f)
                    ++outBlueHW;
                if (rgb.r > rgb.b + 0.1f && rgb.r > 0.35f)
                    ++outOrangeSW;
            }
        }
    };

    // Render 2 warmup frames in Lit mode (0) so Frame 1 builds Hi-Z and Frame 2 exercises Two-Pass Hi-Z.
    sceneRenderer->SetRenderMode(RENDER_MODE_COLOR);
    for (int f = 0; f < 2; ++f)
    {
        renderer->BeginFrame(frameIdx++);
        sceneRenderer->BeginFrame();
        sceneRenderer->Render(&camera, ignite::Renderer::GetCurrentFrameContext(), false);
    }
    ignite::GPUUploadSync::DeviceWaitIdle(dm->GetDevice());

    ASSERT_NE(sceneRenderer->GetVirtualGeometryPool(), nullptr);
    EXPECT_GT(sceneRenderer->GetVirtualGeometryPool()->GetTotalClusterCount(), 0u);
    EXPECT_GT(sceneRenderer->GetVGeomLastCandidateCount(), 0u);

    {
        uint32_t nonZero = 0u, nanInf = 0u, blueHW = 0u, orangeSW = 0u;
        analyzeComposite(nonZero, nanInf, blueHW, orangeSW);
        EXPECT_GT(nonZero, 100u) << "Mode 0 (Lit) rendered too few lit pixels";
        EXPECT_EQ(nanInf, 0u) << "Mode 0 (Lit) produced NaN/Inf pixels";
    }

    // Exercise all 6 VGeom debug views (18..23).
    for (int mode = RENDER_MODE_VGEOM_CLUSTERS; mode <= RENDER_MODE_VGEOM_OVERDRAW; ++mode)
    {
        sceneRenderer->SetRenderMode(mode);
        renderer->BeginFrame(frameIdx++);
        sceneRenderer->BeginFrame();
        sceneRenderer->Render(&camera, ignite::Renderer::GetCurrentFrameContext(), false);
        ignite::GPUUploadSync::DeviceWaitIdle(dm->GetDevice());

        uint32_t nonZero = 0u, nanInf = 0u, blueHW = 0u, orangeSW = 0u;
        analyzeComposite(nonZero, nanInf, blueHW, orangeSW);
        EXPECT_GT(nonZero, 100u) << "VGeom debug mode " << mode << " rendered too few non-zero pixels";
        EXPECT_EQ(nanInf, 0u) << "VGeom debug mode " << mode << " produced NaN/Inf pixels";

        if (mode == RENDER_MODE_VGEOM_RASTER_PATH)
        {
            EXPECT_GT(blueHW, 50u) << "Expected HW Indirect blue pixels in Raster Path debug mode";
        }
    }

    ignite::GPUUploadSync::DeviceWaitIdle(dm->GetDevice());
    sceneRenderer.reset();
    scene.reset();
    assetManager->SetActiveProject(nullptr);
    project.reset();
    ignite::Project::CloseActive();
    std::filesystem::remove_all(tempDir, ec);
}

TEST(VirtualGeometryGPU, MultiMaterialWaveNo8x8CrossBleed)
{
    auto *dm = ignite::DeviceManager::GetInstance();
    auto *app = ignite::Application::GetInstance();
    if (!dm || !dm->GetDevice() || !app || !app->GetRenderer())
    {
        GTEST_SKIP() << "Headless GPU device/renderer unavailable";
    }

    auto *assetManager = ignite::AssetManager::GetInstance();
    ASSERT_NE(assetManager, nullptr);

    const std::filesystem::path tempDir = ignite::test::SharedTestProjectManager::GetSubdir(
        ignite::test::RenderingAndGITestTag::Name, "ignite_vgeom_wave_test");
    std::error_code ec;
    std::filesystem::create_directories(tempDir / "Assets", ec);

    Ref<ignite::Project> project = ignite::test::SharedTestProjectManager::EnsureProject(
        ignite::test::RenderingAndGITestTag::Name,
        ignite::test::RenderingAndGITestTag::GenerateCSharpProject);
    ASSERT_NE(project, nullptr);
    assetManager->SetActiveProject(project);

    auto makeSolidTexture = [](uint8_t r, uint8_t g, uint8_t b, const char *name) -> Ref<ignite::Texture>
    {
        constexpr uint32_t kSize = 16u;
        ignite::TextureCreateInfo tci{};
        tci.width = kSize;
        tci.height = kSize;
        tci.format = nri::Format::RGBA8_UNORM;
        tci.bindless = true;
        tci.forceBindless = true;
        tci.samplerLinearFiltering = true;
        Ref<ignite::Texture> tex = ignite::Texture::Create(tci, name);
        if (!tex)
            return nullptr;
        std::vector<uint8_t> pixels(static_cast<size_t>(kSize) * kSize * 4u);
        for (size_t i = 0; i < static_cast<size_t>(kSize) * kSize; ++i)
        {
            pixels[i * 4u + 0u] = r;
            pixels[i * 4u + 1u] = g;
            pixels[i * 4u + 2u] = b;
            pixels[i * 4u + 3u] = 255u;
        }
        if (!tex->UploadRawData(pixels.data(), kSize * 4u, kSize * kSize * 4u))
            return nullptr;
        return tex;
    };

    Ref<ignite::Texture> redTex = makeSolidTexture(255u, 0u, 0u, "VGeomTestRed");
    Ref<ignite::Texture> blueTex = makeSolidTexture(0u, 0u, 255u, "VGeomTestBlue");
    ASSERT_NE(redTex, nullptr);
    ASSERT_NE(blueTex, nullptr);
    if (ignite::BindlessSystem::HasPendingWrites())
        ignite::BindlessSystem::FlushPendingWrites();

    const ignite::AssetHandle redTexHandle(990002001ULL);
    const ignite::AssetHandle blueTexHandle(990002002ULL);
    assetManager->AssignMetaData(redTexHandle, ignite::AssetMetaData("Assets/red.png", ignite::AssetType::Texture));
    assetManager->AssignAsset(redTexHandle, redTex);
    assetManager->AssignMetaData(blueTexHandle, ignite::AssetMetaData("Assets/blue.png", ignite::AssetType::Texture));
    assetManager->AssignAsset(blueTexHandle, blueTex);

    auto makeSolidMat = [](ignite::AssetHandle texHandle, const char *name) -> Ref<ignite::Material>
    {
        Ref<ignite::Material> mat = CreateRef<ignite::Material>();
        mat->name = name;
        mat->SetType(ignite::MaterialType::Opaque);
        mat->SetCullMode(nri::CullMode::FRONT);
        mat->baseColorTextureHandle = texHandle;
        mat->gpuData.baseColorFactor = glm::vec4(1.0f);
        mat->gpuData.metallicFactor = 0.0f;
        mat->gpuData.roughnessFactor = 1.0f;
        mat->gpuData.occlusionStrength = 0.0f;
        return mat;
    };

    Ref<ignite::Material> redMat = makeSolidMat(redTexHandle, "VGeomRedMat");
    Ref<ignite::Material> blueMat = makeSolidMat(blueTexHandle, "VGeomBlueMat");
    const ignite::AssetHandle redMatHandle(990002003ULL);
    const ignite::AssetHandle blueMatHandle(990002004ULL);
    assetManager->AssignMetaData(redMatHandle, ignite::AssetMetaData("Assets/red.ixmat", ignite::AssetType::Material));
    assetManager->AssignAsset(redMatHandle, redMat);
    assetManager->AssignMetaData(blueMatHandle, ignite::AssetMetaData("Assets/blue.ixmat", ignite::AssetType::Material));
    assetManager->AssignAsset(blueMatHandle, blueMat);

    Ref<ignite::StaticMesh> wallMesh = ignite::MeshBuilder::CreateCube(glm::vec3(20.0f, 12.0f, 0.2f)).BuildStaticMesh("VGeomBlueWall", ignite::AssetHandle(0), false);
    Ref<ignite::StaticMesh> barMesh = ignite::MeshBuilder::CreateCube(glm::vec3(6.0f, 0.08f, 0.08f)).BuildStaticMesh("VGeomRedBar", ignite::AssetHandle(0), false);
    ASSERT_NE(wallMesh, nullptr);
    ASSERT_NE(barMesh, nullptr);
    ASSERT_TRUE(wallMesh->BuildVirtualGeometry());
    ASSERT_TRUE(barMesh->BuildVirtualGeometry());

    const ignite::AssetHandle wallHandle(990002005ULL);
    const ignite::AssetHandle barHandle(990002006ULL);
    assetManager->AssignMetaData(wallHandle, ignite::AssetMetaData("Assets/wall.mesh", ignite::AssetType::StaticMesh));
    assetManager->AssignAsset(wallHandle, wallMesh);
    assetManager->AssignMetaData(barHandle, ignite::AssetMetaData("Assets/bar.mesh", ignite::AssetType::StaticMesh));
    assetManager->AssignAsset(barHandle, barMesh);

    Ref<ignite::Scene> scene = CreateRef<ignite::Scene>(project.get());
    project->SetActiveScene(scene);
    {
        ignite::Entity wall = ignite::SceneManager::CreateEntity(scene.get(), "BlueWall", ignite::EntityType_Mesh);
        auto &tr = wall.GetComponent<ignite::TransformComponent>();
        tr.local.translation = glm::vec3(0.0f, 0.0f, -10.0f);
        tr.world = tr.local;
        tr.dirty = true;
        auto &smc = wall.AddComponent<ignite::StaticMeshComponent>();
        smc.handle = wallHandle;
        smc.materialOverrides.push_back(blueMatHandle);
    }
    {
        ignite::Entity bar = ignite::SceneManager::CreateEntity(scene.get(), "RedBar", ignite::EntityType_Mesh);
        auto &tr = bar.GetComponent<ignite::TransformComponent>();
        tr.local.translation = glm::vec3(0.0f, 0.0f, -5.0f);
        tr.local.rotation = glm::angleAxis(glm::radians(20.0f), glm::vec3(0.0f, 0.0f, 1.0f));
        tr.world = tr.local;
        tr.dirty = true;
        auto &smc = bar.AddComponent<ignite::StaticMeshComponent>();
        smc.handle = barHandle;
        smc.materialOverrides.push_back(redMatHandle);
    }
    {
        ignite::Entity lightEnt = ignite::SceneManager::CreateEntity(scene.get(), "Sun", ignite::EntityType_Node);
        auto &ltr = lightEnt.GetComponent<ignite::TransformComponent>();
        ltr.local.rotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f); // Shining toward -Z
        ltr.world = ltr.local;
        ltr.dirty = true;
        auto &dl = lightEnt.AddComponent<ignite::DirectionalLightComponent>();
        dl.color = glm::vec4(1.0f);
        dl.intensity = 3.0f;
        dl.cascadeShadow = false;
    }
    scene->UpdateTransforms(0.016f);

    constexpr uint32_t kWidth = 320u;
    constexpr uint32_t kHeight = 180u;

    ignite::ICamera camera;
    camera.fov = 55.0f;
    camera.nearPlane = 0.1f;
    camera.farPlane = 200.0f;
    camera.position = glm::vec3(0.0f, 0.0f, 0.0f);
    camera.SetView(glm::lookAt(camera.position, glm::vec3(0.0f, 0.0f, -10.0f), glm::vec3(0.0f, 1.0f, 0.0f)));
    camera.UpdateProjection(kWidth, kHeight);

    Ref<ignite::SceneRenderer> sceneRenderer = CreateRef<ignite::SceneRenderer>();
    sceneRenderer->SetActiveScene(scene);
    auto &rs = sceneRenderer->sceneRenderSettings;
    rs.enableVirtualGeometry = true;
    rs.vgeomEnableHiZ = true;
    rs.vgeomTwoPassHiZ = true;
    rs.vgeomEnableSWRaster = true;
    rs.vgeomSWMaxRectPx = 64.0f;
    rs.enableDepthPrepass = true;
    rs.enableGPUCulling = true;
    rs.sampleMethod = ignite::SampleMethod::NONE;
    sceneRenderer->ResizeFramebuffer(&camera, kWidth, kHeight);

    ignite::Renderer *renderer = app->GetRenderer();
    uint64_t frameIdx = 1u;

    auto checkMode = [&](int mode, const char *modeName)
    {
        SCOPED_TRACE(modeName);
        sceneRenderer->SetRenderMode(mode);
        for (int f = 0; f < 3; ++f)
        {
            renderer->BeginFrame(frameIdx++);
            sceneRenderer->BeginFrame();
            sceneRenderer->Render(&camera, ignite::Renderer::GetCurrentFrameContext(), false);
        }
        ignite::GPUUploadSync::DeviceWaitIdle(dm->GetDevice());

        auto rt = sceneRenderer->GetRenderTarget(&camera);
        ASSERT_NE(rt, nullptr);
        ASSERT_NE(rt->compositeRT, nullptr);
        auto colorTex = rt->compositeRT->GetColorAttachment(0);
        ASSERT_NE(colorTex, nullptr);

        uint32_t w = 0u, h = 0u, rowPitch = 0u;
        nri::Format fmt = nri::Format::UNKNOWN;
        std::vector<uint8_t> bytes;
        ASSERT_TRUE(ReadbackTexture(colorTex, w, h, rowPitch, fmt, bytes));

        uint32_t nanInf = 0u;
        uint32_t pureRed = 0u;
        uint32_t pureBlue = 0u;
        uint32_t totalRedCentral = 0u;
        uint32_t maxRedPerCol = 0u;
        uint32_t redCols = 0u;

        for (uint32_t y = 0; y < h; ++y)
        {
            const uint8_t *row = bytes.data() + static_cast<size_t>(y) * rowPitch;
            for (uint32_t x = 0; x < w; ++x)
            {
                const glm::vec3 rgb = DecodePixelRGB(row, x, fmt);
                if (!std::isfinite(rgb.r) || !std::isfinite(rgb.g) || !std::isfinite(rgb.b))
                {
                    ++nanInf;
                    continue;
                }
                if (rgb.r > 0.65f && rgb.g < 0.2f && rgb.b < 0.2f)
                    ++pureRed;
                if (rgb.b > 0.65f && rgb.r < 0.2f && rgb.g < 0.2f)
                    ++pureBlue;
            }
        }

        for (uint32_t x = 80u; x <= 240u && x < w; ++x)
        {
            uint32_t redInCol = 0u;
            for (uint32_t y = 30u; y <= 150u && y < h; ++y)
            {
                const uint8_t *row = bytes.data() + static_cast<size_t>(y) * rowPitch;
                const glm::vec3 rgb = DecodePixelRGB(row, x, fmt);
                if (rgb.r > 0.5f && rgb.b < 0.3f)
                    ++redInCol;
            }
            totalRedCentral += redInCol;
            if (redInCol > 0u)
                ++redCols;
            maxRedPerCol = std::max(maxRedPerCol, redInCol);
        }

        EXPECT_EQ(nanInf, 0u);
        EXPECT_GT(pureRed, 50u);
        EXPECT_GT(pureBlue, 5000u);
        EXPECT_GE(redCols, 60u);
        EXPECT_LT(totalRedCentral, 1800u);
        EXPECT_LE(maxRedPerCol, 6u) << "Detected 8x8 wave cross-bleed: vertical red span reached " << maxRedPerCol << "px";
    };

    checkMode(RENDER_MODE_DIFFUSE, "RENDER_MODE_DIFFUSE");
    checkMode(RENDER_MODE_COLOR, "RENDER_MODE_COLOR");

    ignite::GPUUploadSync::DeviceWaitIdle(dm->GetDevice());
    sceneRenderer.reset();
    scene.reset();
    assetManager->SetActiveProject(nullptr);
    project.reset();
    ignite::Project::CloseActive();
    std::filesystem::remove_all(tempDir, ec);
}
