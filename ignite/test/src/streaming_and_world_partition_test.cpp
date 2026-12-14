// Copyright (c) 2026 Evangelion Manuhutu

#include <gtest/gtest.h>

#include "ignite/graphics/texture.hpp"
#include "ignite/graphics/texture_streamer.hpp"
#include "ignite/scene/scene.hpp"
#include "ignite/scene/scene_manager.hpp"
#include "ignite/scene/entity.hpp"
#include "ignite/scene/component.hpp"
#include "ignite/world/world_asset.hpp"
#include "ignite/world/world_partition.hpp"

namespace
{
    Ref<ignite::Texture> CreateStreamingTestTexture(const std::string &name, uint32_t size, uint32_t mips)
    {
        ignite::TextureCreateInfo ci{};
        ci.width = size;
        ci.height = size;
        ci.mipLevels = mips;
        ci.format = nri::Format::RGBA8_UNORM;
        ci.deferGpuCreate = true;
        ci.keepInitialState = true;
        auto tex = ignite::Texture::Create(ci, name);
        if (tex)
            tex->InitializeStreamingMetadata();
        return tex;
    }
}

TEST(StreamingAndWorldPartitionTest, TextureMipStreamingPriorityAndBudgetDemotion)
{
    ignite::TextureStreamer::ResetForTest();

    ignite::TextureStreamerConfig cfg;
    cfg.vramBudgetBytes = 5 * 1024 * 1024; // Tight 5 MB budget
    cfg.maxUploadsPerFrame = 8;
    cfg.maxUploadBytesPerFrame = 32 * 1024 * 1024;
    cfg.mipDistanceScale = 10.0f;
    ignite::TextureStreamer::SetConfig(cfg);

    // 1024x1024 RGBA8 with mip chain (~5.3 MB full res)
    auto nearTex = CreateStreamingTestTexture("NearTex", 1024, 5);
    auto farTex = CreateStreamingTestTexture("FarTex", 1024, 5);
    ASSERT_NE(nearTex, nullptr);
    ASSERT_NE(farTex, nullptr);

    ignite::TextureStreamer::RequestTexture(nearTex, 2.0f, 1.0f);
    ignite::TextureStreamer::RequestTexture(farTex, 200.0f, 0.05f);
    ignite::TextureStreamer::ProcessFrame();

    EXPECT_LE(nearTex->GetResidentMipOffset(), farTex->GetResidentMipOffset());
    EXPECT_LE(ignite::TextureStreamer::GetTrackedVRAMBytes(), cfg.vramBudgetBytes);

    ignite::TextureStreamer::ResetForTest();
}

TEST(StreamingAndWorldPartitionTest, WorldPartitionHysteresisAndAlwaysLoadedCells)
{
    auto mainScene = ignite::Scene::Create(nullptr);
    auto world = CreateRef<ignite::WorldAsset>();
    world->cellSize = glm::vec2(100.0f, 100.0f);
    world->worldOrigin = glm::vec3(-50.0f, 0.0f, -50.0f);

    ignite::WorldCellDescriptor cellNear;
    cellNear.id = ignite::UUID(1001);
    cellNear.coordinateXZ = glm::ivec2(0, 0); // bounds [-50..50] x [-50..50]
    cellNear.payloadHandle = ignite::AssetHandle(2001);
    cellNear.alwaysLoaded = false;

    ignite::WorldCellDescriptor cellAlways;
    cellAlways.id = ignite::UUID(1002);
    cellAlways.coordinateXZ = glm::ivec2(20, 20); // bounds [1950..2050] x [1950..2050]
    cellAlways.payloadHandle = ignite::AssetHandle(2002);
    cellAlways.alwaysLoaded = true;

    world->cells.push_back(cellNear);
    world->cells.push_back(cellAlways);

    auto subSceneNear = ignite::Scene::Create(nullptr);
    ignite::SceneManager::CreateEntity(subSceneNear.get(), "SubNearEntity", ignite::EntityType_Node);

    auto subSceneAlways = ignite::Scene::Create(nullptr);
    ignite::SceneManager::CreateEntity(subSceneAlways.get(), "SubAlwaysEntity", ignite::EntityType_Node);

    ignite::WorldPartitionConfig wpCfg;
    wpCfg.loadingRadius = 100.0f;
    wpCfg.unloadingRadius = 150.0f;
    wpCfg.maxLoadsPerFrame = 4;
    wpCfg.maxMountsPerFrame = 4;

    ignite::WorldPartition partition;
    partition.Initialize(world, mainScene, nullptr, wpCfg);
    partition.RegisterTestCellScene(cellNear.payloadHandle, subSceneNear);
    partition.RegisterTestCellScene(cellAlways.payloadHandle, subSceneAlways);

    // Origin near (0,0,0): both cellNear and cellAlways should load & mount
    partition.Update(glm::vec3(0.0f, 0.0f, 0.0f));
    EXPECT_EQ(partition.GetCellState(cellNear.id), ignite::WorldCellState::Loaded);
    EXPECT_EQ(partition.GetCellState(cellAlways.id), ignite::WorldCellState::Loaded);
    EXPECT_TRUE(mainScene->IsCellMounted(cellNear.id));
    EXPECT_TRUE(mainScene->IsCellMounted(cellAlways.id));

    // Move to 120m (between loadingRadius 100 and unloadingRadius 150): hysteresis keeps cellNear loaded
    partition.Update(glm::vec3(170.0f, 0.0f, 0.0f)); // distance to [-50..50] is 120m
    EXPECT_EQ(partition.GetCellState(cellNear.id), ignite::WorldCellState::Loaded);

    // Move beyond unloadingRadius (>150m from [-50..50] => x=250 => dist=200m): cellNear unloads, cellAlways stays
    partition.Update(glm::vec3(250.0f, 0.0f, 0.0f));
    EXPECT_EQ(partition.GetCellState(cellNear.id), ignite::WorldCellState::Unloaded);
    EXPECT_FALSE(mainScene->IsCellMounted(cellNear.id));
    EXPECT_EQ(partition.GetCellState(cellAlways.id), ignite::WorldCellState::Loaded);

    partition.Shutdown();
}
