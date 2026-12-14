// Copyright (c) 2026 Evangelion Manuhutu

#include <gtest/gtest.h>

#include "ignite/scene/icamera.hpp"
#include "ignite/scene/component.hpp"
#include "ignite/graphics/renderer/clustered_light_grid.hpp"
#include "ignite/graphics/renderer/decal_system.hpp"
#include "ignite/graphics/renderer/volumetric_fog.hpp"
#include "ignite/graphics/renderer/volumetric_clouds.hpp"
#include "ignite/graphics/auto_exposure.hpp"
#include "ignite/graphics/fsr_upscaler.hpp"
#include "ignite/graphics/renderer/scene_renderer.hpp"
#include "ignite/graphics/renderer/asset_scene_renderer.hpp"
#include "ignite/graphics/objects/mesh_builder.hpp"
#include "ignite/graphics/renderer.hpp"
#include "ignite/graphics/render_target.hpp"
#include "ignite/graphics/bindless_system.hpp"
#include "ignite/graphics/gpu_upload_sync.hpp"
#include "ignite/core/device/device_manager.hpp"

#include <glm/gtc/matrix_transform.hpp>
#include <chrono>
#include <cstring>
#include <thread>

using namespace ignite;

TEST(M4ColorGradingTest, PostProcessingDefaultsAndTonemapModes)
{
    PostProcessing pp;
    EXPECT_EQ(pp.tonemapMode, TonemapMode::Filmic);
    EXPECT_EQ(pp.upscalingMode, UpscalingMode::Off);
    EXPECT_TRUE(pp.colorGrading.enabled);
    EXPECT_FLOAT_EQ(pp.colorGrading.exposure, 1.0f);
    EXPECT_FLOAT_EQ(pp.colorGrading.gamma, 2.2f);
    EXPECT_FLOAT_EQ(pp.colorGrading.contrast, 1.0f);
    EXPECT_FLOAT_EQ(pp.colorGrading.saturation, 1.0f);
    EXPECT_FALSE(pp.autoExposure.enabled);

    pp.tonemapMode = TonemapMode::AgX;
    EXPECT_EQ(static_cast<int>(pp.tonemapMode), 3);
    pp.tonemapMode = TonemapMode::PBRNeutral;
    EXPECT_EQ(static_cast<int>(pp.tonemapMode), 4);
}

TEST(M4ClusteredLightingTest, FroxelGridCulls256PointLightsAccurately)
{
    ClusteredLightGrid grid;
    const glm::mat4 proj = glm::perspective(glm::radians(60.0f), 16.0f / 9.0f, 0.1f, 200.0f);
    const glm::mat4 view = glm::lookAt(glm::vec3(0.0f, 2.0f, 0.0f), glm::vec3(0.0f, 2.0f, -10.0f), glm::vec3(0.0f, 1.0f, 0.0f));
    grid.BuildClusterBounds(glm::inverse(proj), 1280, 720, 0.1f, 200.0f);
    EXPECT_EQ(grid.GetClusterAABBs().size(), ClusteredLightGrid::kTotalClusters);

    // Populate 256 point lights: 1 right in front of camera, 255 far behind camera
    std::vector<ClusteredPointLight> lights;
    lights.reserve(256);
    lights.push_back({ glm::vec4(0.0f, 2.0f, -10.0f, 3.0f), glm::vec4(1.0f, 0.8f, 0.6f, 5.0f) });
    for (int i = 1; i < 256; ++i)
    {
        lights.push_back({ glm::vec4(0.0f, 2.0f, 50.0f + static_cast<float>(i), 2.0f), glm::vec4(1.0f) });
    }

    grid.CullLights(view, lights, {});

    const uint32_t centerCluster = grid.ComputeClusterIndex(glm::vec2(0.5f, 0.5f), 10.0f, 0.1f, 200.0f);
    const auto &slice = grid.GetClusterSlices()[centerCluster];
    EXPECT_EQ(slice.pointCount, 1u);
    EXPECT_EQ(grid.GetLightIndexList()[slice.offset], 0u);
}

TEST(M4DecalTest, DecalOBBProjectionAndSortOrder)
{
    Decal_GPUData decal;
    decal.worldMatrix = glm::translate(glm::mat4(1.0f), glm::vec3(5.0f, 0.0f, 0.0f)) * glm::scale(glm::mat4(1.0f), glm::vec3(2.0f, 2.0f, 2.0f));
    decal.invWorldMatrix = glm::inverse(decal.worldMatrix);

    glm::vec2 uv(0.0f);
    EXPECT_TRUE(DecalSystem::ProjectPointToDecalUV(decal, glm::vec3(5.0f, 0.0f, 0.0f), uv));
    EXPECT_NEAR(uv.x, 0.5f, 1e-4f);
    EXPECT_NEAR(uv.y, 0.5f, 1e-4f);

    EXPECT_FALSE(DecalSystem::ProjectPointToDecalUV(decal, glm::vec3(10.0f, 0.0f, 0.0f), uv));
}

TEST(M4VolumetricFogTest, HenyeyGreensteinAndLogarithmicSlices)
{
    // Forward scattering (g > 0) should peak at cosTheta = 1.0
    const float forwardVal = VolumetricFogSystem::HenyeyGreenstein(1.0f, 0.6f);
    const float backVal = VolumetricFogSystem::HenyeyGreenstein(-1.0f, 0.6f);
    EXPECT_GT(forwardVal, backVal * 10.0f);

    // Slice depth round-trip
    const float d32 = VolumetricFogSystem::SliceToLinearDepth(32, 0.1f, 120.0f);
    const float uv = VolumetricFogSystem::LinearDepthToSliceUV(d32, 0.1f, 120.0f);
    EXPECT_NEAR(uv, 0.5f, 1e-4f);

    WorldEnvironment::VolumetricFogSettings settings;
    settings.enabled = true;
    settings.density = 0.04f;
    settings.lightShaftIntensity = 2.5f;
    const auto gpu = VolumetricFogSystem::BuildGPUData(
        settings, glm::mat4(1.0f), glm::mat4(1.0f),
        glm::vec3(0.0f), glm::vec3(0.0f, -1.0f, 0.0f), glm::vec3(1.0f), 3.0f, 0.1f, 5u);
    EXPECT_FLOAT_EQ(gpu.fogAlbedoDensity.w, 0.04f);
    EXPECT_FLOAT_EQ(gpu.sunColorShafts.w, 2.5f);
}

TEST(M4VolumetricFogTest, FroxelFogGPUDispatchesCleanly)
{
    auto *dm = DeviceManager::GetInstance();
    ASSERT_NE(dm, nullptr);
    ASSERT_NE(dm->GetDevice(), nullptr);
    const auto &nri = dm->GetCoreInterface();

    Ref<VolumetricFogSystem> fog = VolumetricFogSystem::Create();
    fog->EnsureResources();
    ASSERT_NE(fog->GetAccumulatedTexture(), nullptr);

    ICamera cam;
    cam.position = glm::vec3(0.0f, 5.0f, 10.0f);
    cam.UpdateProjection(320, 180);
    cam.UpdateView();

    WorldEnvironment::VolumetricFogSettings settings;
    settings.enabled = true;
    settings.density = 0.03f;

    nri::CommandAllocator *alloc = nullptr;
    nri::CommandBuffer *cmd = nullptr;
    nri::Fence *fence = nullptr;
    ASSERT_EQ(nri.CreateCommandAllocator(*dm->GetGraphicsQueue(), alloc), nri::Result::SUCCESS);
    ASSERT_EQ(nri.CreateCommandBuffer(*alloc, cmd), nri::Result::SUCCESS);
    nri::FenceDesc fDesc{};
    ASSERT_EQ(nri.CreateFence(*dm->GetDevice(), fDesc, fence), nri::Result::SUCCESS);

    ASSERT_EQ(nri.BeginCommandBuffer(*cmd, BindlessSystem::GetDescriptorPool()), nri::Result::SUCCESS);
    EXPECT_TRUE(fog->Build(cmd, settings, &cam, cam.GetProjection() * cam.GetView(), true,
        glm::vec3(0.3f, -0.8f, 0.4f), glm::vec3(1.0f, 0.96f, 0.9f), 3.0f, nullptr, nullptr, nullptr));
    ASSERT_EQ(nri.EndCommandBuffer(*cmd), nri::Result::SUCCESS);

    {
        std::lock_guard<std::mutex> lock(GPUUploadSync::GetQueueMutex());
        nri::FenceSubmitDesc signal = { fence, 1 };
        nri::QueueSubmitDesc submit{};
        submit.commandBuffers = &cmd;
        submit.commandBufferNum = 1;
        submit.signalFences = &signal;
        submit.signalFenceNum = 1;
        nri.QueueSubmit(*dm->GetGraphicsQueue(), submit);
        nri.Wait(*fence, 1);
    }

    nri.DestroyCommandBuffer(cmd);
    nri.DestroyCommandAllocator(alloc);
    nri.DestroyFence(fence);
    GPUUploadSync::DeviceWaitIdle(dm->GetDevice());
    EXPECT_EQ(fog->GetAccumulatedTexture()->GetWidth(), VolumetricFogSystem::kFroxelWidth);
    EXPECT_EQ(fog->GetAccumulatedTexture()->GetDepth(), VolumetricFogSystem::kFroxelDepth);
}

TEST(M4VolumetricCloudsTest, CloudsGPUDispatchesCleanly)
{
    auto *dm = DeviceManager::GetInstance();
    ASSERT_NE(dm, nullptr);
    ASSERT_NE(dm->GetDevice(), nullptr);
    const auto &nri = dm->GetCoreInterface();

    Ref<VolumetricClouds> clouds = VolumetricClouds::Create();
    clouds->EnsureResources(320, 180);
    ASSERT_NE(clouds->GetOutputTexture(), nullptr);

    ICamera cam;
    cam.position = glm::vec3(0.0f, 20.0f, 0.0f);
    cam.UpdateProjection(320, 180);
    cam.UpdateView();

    WorldEnvironment::VolumetricCloudSettings settings;
    settings.enabled = true;
    settings.coverage = 0.55f;

    nri::CommandAllocator *alloc = nullptr;
    nri::CommandBuffer *cmd = nullptr;
    nri::Fence *fence = nullptr;
    ASSERT_EQ(nri.CreateCommandAllocator(*dm->GetGraphicsQueue(), alloc), nri::Result::SUCCESS);
    ASSERT_EQ(nri.CreateCommandBuffer(*alloc, cmd), nri::Result::SUCCESS);
    nri::FenceDesc fDesc{};
    ASSERT_EQ(nri.CreateFence(*dm->GetDevice(), fDesc, fence), nri::Result::SUCCESS);

    ASSERT_EQ(nri.BeginCommandBuffer(*cmd, BindlessSystem::GetDescriptorPool()), nri::Result::SUCCESS);
    EXPECT_TRUE(clouds->Build(cmd, settings, &cam, cam.GetProjection() * cam.GetView(), true,
        glm::vec3(0.3f, -0.8f, 0.4f), glm::vec3(1.0f, 0.96f, 0.9f), 3.0f, nullptr));
    ASSERT_EQ(nri.EndCommandBuffer(*cmd), nri::Result::SUCCESS);

    {
        std::lock_guard<std::mutex> lock(GPUUploadSync::GetQueueMutex());
        nri::FenceSubmitDesc signal = { fence, 1 };
        nri::QueueSubmitDesc submit{};
        submit.commandBuffers = &cmd;
        submit.commandBufferNum = 1;
        submit.signalFences = &signal;
        submit.signalFenceNum = 1;
        nri.QueueSubmit(*dm->GetGraphicsQueue(), submit);
        nri.Wait(*fence, 1);
    }

    nri.DestroyCommandBuffer(cmd);
    nri.DestroyCommandAllocator(alloc);
    nri.DestroyFence(fence);
    GPUUploadSync::DeviceWaitIdle(dm->GetDevice());
    EXPECT_EQ(clouds->GetOutputTexture()->GetWidth(), 160u);
    EXPECT_EQ(clouds->GetOutputTexture()->GetHeight(), 90u);
}

TEST(M4AutoExposureTest, HistogramAndAdaptationSlidesExposure)
{
    auto *dm = DeviceManager::GetInstance();
    ASSERT_NE(dm, nullptr);
    ASSERT_NE(dm->GetDevice(), nullptr);
    const auto &nri = dm->GetCoreInterface();

    auto makeSolidHDR = [](float r, float g, float b) -> Ref<Texture>
    {
        TextureCreateInfo ci{};
        ci.width = 16;
        ci.height = 16;
        ci.format = nri::Format::RGBA32_SFLOAT;
        ci.bindless = false;
        ci.initialLayout = nri::Layout::SHADER_RESOURCE;
        ci.initialAccess = nri::AccessBits::SHADER_RESOURCE;
        ci.initialStages = nri::StageBits::COMPUTE_SHADER;
        ci.keepInitialState = true;
        Ref<Texture> tex = Texture::Create(ci, "[Test] AE HDR Input");
        std::vector<float> pixels(16 * 16 * 4);
        for (size_t i = 0; i < 16 * 16; ++i)
        {
            pixels[i * 4 + 0] = r;
            pixels[i * 4 + 1] = g;
            pixels[i * 4 + 2] = b;
            pixels[i * 4 + 3] = 1.0f;
        }
        EXPECT_TRUE(tex->UploadRawData(pixels.data(), 16 * 16, 16 * 16 * 16));
        return tex;
    };

    Ref<Texture> darkTex = makeSolidHDR(0.02f, 0.02f, 0.02f);
    Ref<Texture> brightTex = makeSolidHDR(4.0f, 4.0f, 4.0f);

    Ref<AutoExposure> ae = AutoExposure::Create();
    ae->EnsureResources();

    AutoExposureSettings settings;
    settings.enabled = true;
    settings.minEV = -4.0f;
    settings.maxEV = 8.0f;
    settings.adaptSpeedUp = 2.0f;
    settings.adaptSpeedDown = 2.0f;
    settings.exposureCompensation = 0.0f;

    auto dispatchAndReadExposure = [&](const Ref<Texture> &inputTex) -> float
    {
        nri::CommandAllocator *alloc = nullptr;
        nri::CommandBuffer *cmd = nullptr;
        nri::Fence *fence = nullptr;
        EXPECT_EQ(nri.CreateCommandAllocator(*dm->GetGraphicsQueue(), alloc), nri::Result::SUCCESS);
        EXPECT_EQ(nri.CreateCommandBuffer(*alloc, cmd), nri::Result::SUCCESS);
        nri::FenceDesc fDesc{};
        EXPECT_EQ(nri.CreateFence(*dm->GetDevice(), fDesc, fence), nri::Result::SUCCESS);

        EXPECT_EQ(nri.BeginCommandBuffer(*cmd, BindlessSystem::GetDescriptorPool()), nri::Result::SUCCESS);
        ae->Build(cmd, inputTex, settings);
        EXPECT_EQ(nri.EndCommandBuffer(*cmd), nri::Result::SUCCESS);

        {
            std::lock_guard<std::mutex> lock(GPUUploadSync::GetQueueMutex());
            nri::FenceSubmitDesc signal = { fence, 1 };
            nri::QueueSubmitDesc submit{};
            submit.commandBuffers = &cmd;
            submit.commandBufferNum = 1;
            submit.signalFences = &signal;
            submit.signalFenceNum = 1;
            nri.QueueSubmit(*dm->GetGraphicsQueue(), submit);
            nri.Wait(*fence, 1);
        }

        nri.DestroyCommandBuffer(cmd);
        nri.DestroyCommandAllocator(alloc);
        nri.DestroyFence(fence);

        std::vector<uint8_t> bytes;
        uint32_t rowPitch = 0, slicePitch = 0;
        EXPECT_TRUE(Texture::ReadbackTextureSubresource(ae->GetExposureTexture(), 0, 0, bytes, rowPitch, slicePitch));
        float val = 0.0f;
        if (bytes.size() >= sizeof(float))
            std::memcpy(&val, bytes.data(), sizeof(float));
        return val;
    };

    // Frame 0 on dark scene initializes near target (~9.0)
    const float darkExp = dispatchAndReadExposure(darkTex);
    EXPECT_GT(darkExp, 2.0f);

    // Switch immediately to bright scene; first few steps must slide gradually down toward ~0.045
    std::this_thread::sleep_for(std::chrono::milliseconds(25));
    const float brightStep1 = dispatchAndReadExposure(brightTex);
    EXPECT_LT(brightStep1, darkExp);
    EXPECT_GT(brightStep1, 0.25f); // Has NOT snapped all the way down yet

    float brightStep2 = brightStep1;
    for (int i = 0; i < 6; ++i)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(25));
        brightStep2 = dispatchAndReadExposure(brightTex);
    }
    EXPECT_LT(brightStep2, brightStep1); // Continuously sliding toward target

    GPUUploadSync::DeviceWaitIdle(dm->GetDevice());
    ae.reset();
    darkTex.reset();
    brightTex.reset();
}

TEST(M4FidelityFXTest, FSR3SupportedAndDispatchesCleanly)
{
    auto *dm = DeviceManager::GetInstance();
    ASSERT_NE(dm, nullptr);
    ASSERT_NE(dm->GetDevice(), nullptr);
    ASSERT_TRUE(dm->HasUpscalerInterface());
    ASSERT_TRUE(dm->IsUpscalerSupported(nri::UpscalerType::FSR));

    Ref<FSRUpscaler> fsr = FSRUpscaler::Create();
    ASSERT_TRUE(fsr->EnsureResources(320, 180, 640, 360, 0.5f));

    TextureCreateInfo colorCI{};
    colorCI.width = 320;
    colorCI.height = 180;
    colorCI.format = nri::Format::RGBA16_SFLOAT;
    colorCI.bindless = false;
    colorCI.initialLayout = nri::Layout::SHADER_RESOURCE;
    colorCI.initialAccess = nri::AccessBits::SHADER_RESOURCE;
    colorCI.initialStages = nri::StageBits::COMPUTE_SHADER;
    colorCI.keepInitialState = true;
    Ref<Texture> inColor = Texture::Create(colorCI, "[Test] FSR3 Color");
    std::vector<uint16_t> colorHalf(320 * 180 * 4, 0x3C00); // 1.0 in IEEE half
    ASSERT_TRUE(inColor->UploadRawData(colorHalf.data(), 320 * 8, 320 * 180 * 8));

    TextureCreateInfo depthCI{};
    depthCI.width = 320;
    depthCI.height = 180;
    depthCI.format = nri::Format::R32_SFLOAT;
    depthCI.bindless = false;
    depthCI.initialLayout = nri::Layout::SHADER_RESOURCE;
    depthCI.initialAccess = nri::AccessBits::SHADER_RESOURCE;
    depthCI.initialStages = nri::StageBits::COMPUTE_SHADER;
    depthCI.keepInitialState = true;
    Ref<Texture> inDepth = Texture::Create(depthCI, "[Test] FSR3 Depth");
    std::vector<float> depthData(320 * 180, 0.5f);
    ASSERT_TRUE(inDepth->UploadRawData(depthData.data(), 320 * 4, 320 * 180 * 4));

    ICamera cam;
    cam.UpdateProjection(320, 180);
    cam.UpdateView();

    CameraRenderTarget target;
    target.currUnjitteredViewProj = cam.GetProjection() * cam.GetView();
    target.taaPrevUnjitteredViewProj = target.currUnjitteredViewProj;
    target.taaHistoryValid = true;

    PostProcessing pp;
    pp.upscalingMode = UpscalingMode::FSR3;
    pp.renderScale = 0.5f;
    pp.upscaleSharpness = 0.5f;

    const auto &nri = dm->GetCoreInterface();
    nri::CommandAllocator *alloc = nullptr;
    nri::CommandBuffer *cmd = nullptr;
    nri::Fence *fence = nullptr;
    ASSERT_EQ(nri.CreateCommandAllocator(*dm->GetGraphicsQueue(), alloc), nri::Result::SUCCESS);
    ASSERT_EQ(nri.CreateCommandBuffer(*alloc, cmd), nri::Result::SUCCESS);
    nri::FenceDesc fDesc{};
    ASSERT_EQ(nri.CreateFence(*dm->GetDevice(), fDesc, fence), nri::Result::SUCCESS);

    ASSERT_EQ(nri.BeginCommandBuffer(*cmd, BindlessSystem::GetDescriptorPool()), nri::Result::SUCCESS);
    EXPECT_TRUE(fsr->Build(cmd, inColor, inDepth, &cam, target, pp));
    ASSERT_EQ(nri.EndCommandBuffer(*cmd), nri::Result::SUCCESS);

    {
        std::lock_guard<std::mutex> lock(GPUUploadSync::GetQueueMutex());
        nri::FenceSubmitDesc signal = { fence, 1 };
        nri::QueueSubmitDesc submit{};
        submit.commandBuffers = &cmd;
        submit.commandBufferNum = 1;
        submit.signalFences = &signal;
        submit.signalFenceNum = 1;
        nri.QueueSubmit(*dm->GetGraphicsQueue(), submit);
        nri.Wait(*fence, 1);
    }

    nri.DestroyCommandBuffer(cmd);
    nri.DestroyCommandAllocator(alloc);
    nri.DestroyFence(fence);
    GPUUploadSync::DeviceWaitIdle(dm->GetDevice());

    ASSERT_NE(fsr->GetOutputTexture(), nullptr);
    EXPECT_EQ(fsr->GetOutputTexture()->GetWidth(), 640);
    EXPECT_EQ(fsr->GetOutputTexture()->GetHeight(), 360);

    // Selecting FSR3 with a non-preset renderScale (or before Apply resizes the input RT)
    // must dispatch cleanly without ffxDispatch() failing on renderSize > maxRenderSize.
    ASSERT_TRUE(fsr->EnsureResources(640, 360, 640, 360, 0.75f));
    TextureCreateInfo fullColorCI = colorCI;
    fullColorCI.width = 640;
    fullColorCI.height = 360;
    Ref<Texture> fullInColor = Texture::Create(fullColorCI, "[Test] FSR3 Full Color");
    std::vector<uint16_t> fullColorHalf(640 * 360 * 4, 0x3C00);
    ASSERT_TRUE(fullInColor->UploadRawData(fullColorHalf.data(), 640 * 8, 640 * 360 * 8));

    TextureCreateInfo fullDepthCI = depthCI;
    fullDepthCI.width = 640;
    fullDepthCI.height = 360;
    Ref<Texture> fullInDepth = Texture::Create(fullDepthCI, "[Test] FSR3 Full Depth");
    std::vector<float> fullDepthData(640 * 360, 0.5f);
    ASSERT_TRUE(fullInDepth->UploadRawData(fullDepthData.data(), 640 * 4, 640 * 360 * 4));

    pp.renderScale = 0.75f;
    ASSERT_EQ(nri.CreateCommandAllocator(*dm->GetGraphicsQueue(), alloc), nri::Result::SUCCESS);
    ASSERT_EQ(nri.CreateCommandBuffer(*alloc, cmd), nri::Result::SUCCESS);
    ASSERT_EQ(nri.CreateFence(*dm->GetDevice(), fDesc, fence), nri::Result::SUCCESS);

    ASSERT_EQ(nri.BeginCommandBuffer(*cmd, BindlessSystem::GetDescriptorPool()), nri::Result::SUCCESS);
    EXPECT_TRUE(fsr->Build(cmd, fullInColor, fullInDepth, &cam, target, pp));
    ASSERT_EQ(nri.EndCommandBuffer(*cmd), nri::Result::SUCCESS);

    {
        std::lock_guard<std::mutex> lock(GPUUploadSync::GetQueueMutex());
        nri::FenceSubmitDesc signal = { fence, 1 };
        nri::QueueSubmitDesc submit{};
        submit.commandBuffers = &cmd;
        submit.commandBufferNum = 1;
        submit.signalFences = &signal;
        submit.signalFenceNum = 1;
        nri.QueueSubmit(*dm->GetGraphicsQueue(), submit);
        nri.Wait(*fence, 1);
    }

    nri.DestroyCommandBuffer(cmd);
    nri.DestroyCommandAllocator(alloc);
    nri.DestroyFence(fence);
    GPUUploadSync::DeviceWaitIdle(dm->GetDevice());

    fullInColor.reset();
    fullInDepth.reset();
    fsr.reset();
    inColor.reset();
    inDepth.reset();
}

TEST(M4AssetPreviewTest, StaticMeshPreviewCompositePipelineBuildsAndRendersCleanly)
{
    auto *dm = DeviceManager::GetInstance();
    ASSERT_NE(dm, nullptr);
    ASSERT_NE(dm->GetDevice(), nullptr);

    MeshBuilder box = MeshBuilder::CreateCube(glm::vec3(1.0f));
    Ref<StaticMesh> mesh = box.BuildStaticMesh("TestPreviewCube", AssetHandle(0), true);
    ASSERT_NE(mesh, nullptr);

    RenderTargetCreateInfo sceneRTInfo{};
    sceneRTInfo.width = 64;
    sceneRTInfo.height = 64;
    sceneRTInfo.attachments = {
        FramebufferAttachments{ "[Test] Preview Scene Color", nri::Format::RGBA16_SFLOAT, nri::Layout::COLOR_ATTACHMENT },
        FramebufferAttachments{ "[Test] Preview Scene ObjectID", nri::Format::R32_UINT, nri::Layout::COLOR_ATTACHMENT },
        FramebufferAttachments{ "[Test] Preview Scene Depth", nri::Format::D32_SFLOAT_S8_UINT, nri::Layout::DEPTH_STENCIL_ATTACHMENT },
    };
    Ref<RenderTarget> sceneRT = RenderTarget::Create(sceneRTInfo, "[Test] Preview Scene RT");

    RenderTargetCreateInfo uiRTInfo{};
    uiRTInfo.width = 64;
    uiRTInfo.height = 64;
    uiRTInfo.attachments = {
        FramebufferAttachments{ "[Test] Preview UI Color", nri::Format::RGBA8_UNORM, nri::Layout::COLOR_ATTACHMENT },
        FramebufferAttachments{ "[Test] Preview UI ObjectID", nri::Format::R32_UINT, nri::Layout::COLOR_ATTACHMENT },
        FramebufferAttachments{ "[Test] Preview UI Depth", nri::Format::D32_SFLOAT_S8_UINT, nri::Layout::DEPTH_STENCIL_ATTACHMENT },
    };
    Ref<RenderTarget> uiRT = RenderTarget::Create(uiRTInfo, "[Test] Preview UI RT");

    RenderTargetCreateInfo compRTInfo{};
    compRTInfo.width = 64;
    compRTInfo.height = 64;
    compRTInfo.attachments = {
        FramebufferAttachments{ "[Test] Preview Composite", nri::Format::RGBA8_UNORM, nri::Layout::COLOR_ATTACHMENT },
    };
    Ref<RenderTarget> compositeRT = RenderTarget::Create(compRTInfo, "[Test] Preview Composite RT");

    ASSERT_NE(sceneRT, nullptr);
    ASSERT_NE(uiRT, nullptr);
    ASSERT_NE(compositeRT, nullptr);

    FrameContext *frameContext = Renderer::GetCurrentFrameContext();
    ASSERT_NE(frameContext, nullptr);

    ICamera cam;
    cam.position = glm::vec3(0.0f, 1.0f, 3.0f);
    cam.UpdateProjection(64, 64);
    cam.UpdateView();

    AssetSceneRenderer previewRenderer;
    previewRenderer.SetPreviewStaticMesh(mesh);
    previewRenderer.BeginFrame();
    previewRenderer.Render(&cam, frameContext, sceneRT, uiRT, compositeRT);
    GPUUploadSync::DeviceWaitIdle(dm->GetDevice());

    ASSERT_NE(compositeRT->GetColorAttachment(0), nullptr);
    EXPECT_NE(compositeRT->GetColorAttachment(0)->GetHandle(), nullptr);
    EXPECT_GT(previewRenderer.GetLastPreviewTriangleCount(), 0u);
}
