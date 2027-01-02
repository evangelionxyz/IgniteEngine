// Copyright (c) 2026 Evangelion Manuhutu

#include <gtest/gtest.h>
#include "ignite/scene/scene.hpp"
#include "ignite/scene/entity.hpp"
#include "ignite/scene/component.hpp"
#include "ignite/terrain/terrain.hpp"
#include "ignite/terrain/terrain_builder.hpp"
#include "ignite/terrain/terrain_renderer.hpp"
#include "ignite/terrain/terrain_editor.hpp"
#include "ignite/terrain/terrain_material.hpp"
#include "ignite/terrain/terrain_tile_streamer.hpp"
#include "ignite/terrain/terrain_culling.hpp"
#include "ignite/terrain/terrain_foliage.hpp"
#include "ignite/serializer/binary_serializer.hpp"
#include "ignite/serializer/entity_serializer.hpp"
#include "ignite/serializer/serializer.hpp"
#include "ignite/physics/3d/jolt/jolt_physics.hpp"
#include "ignite/project/project.hpp"
#include <filesystem>
#include <fstream>

using namespace ignite;

TEST(TerrainSystem, FlatInitializationAndSampling)
{
    TerrainComponent comp;
    comp.resolution = 32;
    comp.worldSize = 100.0f;
    comp.maxHeight = 40.0f;

    comp.data = CreateRef<TerrainData>();
    comp.data->InitFlat(comp.resolution, comp.worldSize, comp.maxHeight);

    EXPECT_EQ(comp.data->resolution, 32u);
    EXPECT_EQ(comp.data->heightmap.size(), 32u * 32u);
    EXPECT_FLOAT_EQ(comp.data->GetHeight(0, 0), 0.0f);
    EXPECT_FLOAT_EQ(comp.data->SampleHeight(0.0f, 0.0f), 0.0f);

    glm::vec3 normal = comp.data->SampleNormal(0.0f, 0.0f);
    EXPECT_NEAR(normal.x, 0.0f, 1e-4f);
    EXPECT_NEAR(normal.y, 1.0f, 1e-4f);
    EXPECT_NEAR(normal.z, 0.0f, 1e-4f);
}

TEST(TerrainSystem, ProceduralNoiseGeneration)
{
    TerrainComponent comp;
    comp.resolution = 64;
    comp.worldSize = 100.0f;
    comp.maxHeight = 50.0f;

    TerrainBuilder::GenerateProcedural(comp, 0.05f, 1337);

    ASSERT_NE(comp.data, nullptr);
    EXPECT_EQ(comp.data->heightmap.size(), 64u * 64u);
    EXPECT_TRUE(comp.data->dirty);
    EXPECT_FALSE(comp.gpuInitialized);

    float minVal = 1e9f;
    float maxVal = -1e9f;

    for (float h : comp.data->heightmap)
    {
        minVal = std::min(minVal, h);
        maxVal = std::max(maxVal, h);
        EXPECT_GE(h, 0.0f);
        EXPECT_LE(h, 1.0f);
    }

    // Verify terrain has actual height variation (not flat)
    EXPECT_GT(maxVal - minVal, 0.1f);

    float centerHeight = comp.data->SampleHeight(0.0f, 0.0f);
    EXPECT_GE(centerHeight, 0.0f);
    EXPECT_LE(centerHeight, 50.0f);

    glm::vec3 normal = comp.data->SampleNormal(0.0f, 0.0f);
    EXPECT_NEAR(glm::length(normal), 1.0f, 1e-3f);
}

TEST(TerrainSystem, ChunkedMeshBuilding)
{
    TerrainComponent comp;
    comp.resolution = 65;
    comp.worldSize = 100.0f;
    comp.maxHeight = 50.0f;
    comp.chunkCount = 2;

    TerrainBuilder::GenerateProcedural(comp, 0.03f, 42);

    TerrainRenderer renderer;
    renderer.RebuildMesh(nullptr, comp, glm::mat4(1.0f));

    EXPECT_TRUE(comp.gpuInitialized);
    EXPECT_EQ(comp.chunks.size(), 4u);

    for (const auto &chunk : comp.chunks)
    {
        EXPECT_FALSE(chunk.gpuBuffersDirty);
        EXPECT_NE(chunk.primitive, nullptr);
        EXPECT_GT(chunk.primitive->vertices.size(), 0u);
        EXPECT_GT(chunk.primitive->indices.size(), 0u);
        EXPECT_LE(chunk.bounds.min.x, chunk.bounds.max.x);
        EXPECT_LE(chunk.bounds.min.y, chunk.bounds.max.y);
        EXPECT_LE(chunk.bounds.min.z, chunk.bounds.max.z);
    }
}

TEST(TerrainSystem, GPUResourceRelease)
{
    TerrainComponent comp;
    comp.resolution = 16;
    comp.chunkCount = 1;

    comp.data = CreateRef<TerrainData>();
    comp.data->InitFlat(16, 50.0f, 10.0f);

    TerrainRenderer renderer;
    renderer.RebuildMesh(nullptr, comp, glm::mat4(1.0f));

    EXPECT_EQ(comp.chunks.size(), 1u);
    EXPECT_NE(comp.chunks[0].primitive, nullptr);

    comp.ReleaseGPU();

    EXPECT_EQ(comp.chunks.size(), 0u);
    EXPECT_FALSE(comp.gpuInitialized);
}

TEST(TerrainSystem, SerializationRoundtrip)
{
    TerrainComponent comp;
    comp.resolution = 64;
    comp.worldSize = 200.0f;
    comp.maxHeight = 75.0f;
    comp.chunkCount = 4;
    comp.lodLevels = 2;

    TerrainBuilder::GenerateProcedural(comp, 0.02f, 999);

    nlohmann::ordered_json out;
    out["Terrain"]["Resolution"] = comp.resolution;
    out["Terrain"]["WorldSize"] = comp.worldSize;
    out["Terrain"]["MaxHeight"] = comp.maxHeight;
    out["Terrain"]["ChunkCount"] = comp.chunkCount;
    out["Terrain"]["LodLevels"] = comp.lodLevels;
    out["Terrain"]["HeightmapHandle"] = static_cast<uint64_t>(comp.heightmapHandle);

    std::string jsonStr = out.dump();
    JsonNode rootNode = JsonNode::Parse(jsonStr);
    ASSERT_TRUE(rootNode.IsValid());

    JsonNode terrainNode = rootNode["Terrain"];
    ASSERT_TRUE(terrainNode.IsValid());

    EXPECT_EQ(terrainNode["Resolution"].as<uint32_t>(), 64u);
    EXPECT_FLOAT_EQ(terrainNode["WorldSize"].as<float>(), 200.0f);
    EXPECT_FLOAT_EQ(terrainNode["MaxHeight"].as<float>(), 75.0f);
    EXPECT_EQ(terrainNode["ChunkCount"].as<uint32_t>(), 4u);
    EXPECT_EQ(terrainNode["LodLevels"].as<uint32_t>(), 2u);
}

TEST(Physics3D, HeightFieldColliderCreationAndRaycast)
{
    physics::Physics3DSettings pSettings;
    auto physics3D = physics::Physics3D::Create(physics::Physics3DType::Jolt);
    ASSERT_NE(physics3D, nullptr);
    physics3D->SimulationStart(pSettings);

    physics::HeightFieldColliderDesc desc;
    desc.sampleCount = 4;
    desc.center = glm::vec3(-5.0f, 0.0f, -5.0f);
    desc.scale = glm::vec3(3.333f, 10.0f, 3.333f);
    desc.heights = {
        0.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 1.0f, 0.0f,
        0.0f, 1.0f, 1.0f, 0.0f,
        0.0f, 0.0f, 0.0f, 0.0f
    };

    auto hfCollider = physics3D->CreateHeightFieldCollider(desc);
    ASSERT_NE(hfCollider, nullptr);
    EXPECT_EQ(hfCollider->GetColliderType(), physics::ColliderType::HeightField);
    EXPECT_EQ(hfCollider->GetSampleCount(), 4u);
    EXPECT_EQ(hfCollider->GetHeights().size(), 16u);

    AABB bounds;
    hfCollider->CalculateAABB(bounds);
    EXPECT_LE(bounds.min.x, bounds.max.x);
    EXPECT_LE(bounds.min.y, bounds.max.y);

    physics3D->SimulationStop();
}

TEST(TerrainSystem, RaycastHeightfieldFlatAndSloped)
{
    TerrainData data;
    data.InitFlat(33, 100.0f, 50.0f);

    // Ray straight down onto flat terrain at y=0
    Ray ray;
    ray.origin = glm::vec3(10.0f, 25.0f, -15.0f);
    ray.direction = glm::vec3(0.0f, -1.0f, 0.0f);
    RaycastHit hit;
    ASSERT_TRUE(data.RaycastHeightfield(ray, 200.0f, hit));
    EXPECT_NEAR(hit.hitPoint.x, 10.0f, 0.1f);
    EXPECT_NEAR(hit.hitPoint.y, 0.0f, 0.05f);
    EXPECT_NEAR(hit.hitPoint.z, -15.0f, 0.1f);
    EXPECT_NEAR(hit.hitNormal.y, 1.0f, 1e-3f);

    // Raise a peak in the center and raycast diagonally
    data.SetHeight(16, 16, 0.8f); // height = 40.0f at (0,0)
    Ray diagRay;
    diagRay.origin = glm::vec3(-20.0f, 60.0f, 0.0f);
    diagRay.direction = glm::normalize(glm::vec3(1.0f, -1.5f, 0.0f));
    ASSERT_TRUE(data.RaycastHeightfield(diagRay, 200.0f, hit));
    EXPECT_GT(hit.hitPoint.y, 0.0f);

    // Ray pointing away from above terrain should miss
    Ray missRay;
    missRay.origin = glm::vec3(0.0f, 60.0f, 0.0f);
    missRay.direction = glm::vec3(0.0f, 1.0f, 0.0f);
    EXPECT_FALSE(data.RaycastHeightfield(missRay, 200.0f, hit));
}

TEST(TerrainSystem, DirtyRegionAndChunkMetrics)
{
    TerrainComponent comp;
    comp.resolution = 65;
    comp.worldSize = 100.0f;
    comp.maxHeight = 50.0f;
    comp.chunkCount = 2;
    comp.lodLevels = 3;

    comp.data = CreateRef<TerrainData>();
    comp.data->InitFlat(comp.resolution, comp.worldSize, comp.maxHeight);

    TerrainRenderer renderer;
    renderer.SyncGPU(nullptr, comp, glm::mat4(1.0f));
    EXPECT_TRUE(comp.gpuInitialized);
    EXPECT_FALSE(comp.data->dirtyHeightRect.valid);
    EXPECT_EQ(comp.chunks.size(), 4u);

    // Modify only a vertex in chunk (0, 0)
    comp.data->SetHeight(8, 8, 0.6f);
    EXPECT_TRUE(comp.data->dirtyHeightRect.valid);
    EXPECT_EQ(comp.data->dirtyHeightRect.minX, 8u);
    EXPECT_EQ(comp.data->dirtyHeightRect.maxX, 8u);

    renderer.SyncGPU(nullptr, comp, glm::mat4(1.0f));
    EXPECT_FALSE(comp.data->dirtyHeightRect.valid);
    EXPECT_NEAR(comp.chunks[0].bounds.max.y, 30.0f, 1e-3f);
    EXPECT_NEAR(comp.chunks[3].bounds.max.y, 0.0f, 1e-3f);
    EXPECT_GT(comp.chunks[0].lodGeometricError[1], 0.0f);
}

TEST(TerrainSystem, SplatNormalizationAndFoliageMask)
{
    TerrainData data;
    data.InitFlat(32, 100.0f, 20.0f);

    EXPECT_EQ(data.GetSplatWeight(5, 5, 0), 255u);
    EXPECT_EQ(data.GetSplatWeight(5, 5, 1), 0u);
    EXPECT_EQ(data.GetFoliageMask(5, 5), 255u);

    data.SetSplatWeight(5, 5, 1, 128u);
    data.NormalizeSplatAt(5, 5, 1);

    uint32_t sum = 0;
    for (uint32_t l = 0; l < kMaxTerrainLayers; ++l)
    {
        sum += data.GetSplatWeight(5, 5, l);
    }
    EXPECT_EQ(sum, 255u);
    EXPECT_EQ(data.GetSplatWeight(5, 5, 1), 128u);

    data.SetFoliageMask(5, 5, 64u);
    EXPECT_EQ(data.GetFoliageMask(5, 5), 64u);
}

TEST(TerrainBrushTests, SculptRaiseLowerFlattenSmoothAndStrokeUndo)
{
    TerrainComponent comp;
    comp.resolution = 65;
    comp.worldSize = 100.0f;
    comp.maxHeight = 50.0f;
    comp.data = CreateRef<TerrainData>();
    comp.data->InitFlat(comp.resolution, comp.worldSize, comp.maxHeight);

    TerrainEditor editor;
    editor.SetToolMode(TerrainToolMode::Sculpt);
    editor.brush.mode = BrushMode::Raise;
    editor.brush.shape = BrushShape::Circle;
    editor.brush.radius = 12.0f;
    editor.brush.strength = 20.0f;
    editor.brush.fallOff = 0.5f;

    Ray downRay;
    downRay.origin = glm::vec3(0.0f, 50.0f, 0.0f);
    downRay.direction = glm::vec3(0.0f, -1.0f, 0.0f);
    ASSERT_TRUE(editor.UpdateHover(downRay, comp, glm::mat4(1.0f)));

    auto *cmdMgr = CommandManager::GetInstance();
    ASSERT_NE(cmdMgr, nullptr);
    cmdMgr->Clear();
    editor.BeginStroke(comp, glm::mat4(1.0f));
    EXPECT_TRUE(editor.ContinueStroke(comp, glm::mat4(1.0f), 0.1f, false));
    editor.EndStroke(nullptr, ignite::UUID(0), comp);

    const float raisedCenter = comp.data->SampleHeight(0.0f, 0.0f);
    EXPECT_GT(raisedCenter, 0.5f);
    EXPECT_TRUE(cmdMgr->CanUndo());

    // Undo should restore flat terrain
    cmdMgr->Undo();
    EXPECT_NEAR(comp.data->SampleHeight(0.0f, 0.0f), 0.0f, 1e-4f);

    // Redo should restore sculpted hill
    cmdMgr->Redo();
    EXPECT_NEAR(comp.data->SampleHeight(0.0f, 0.0f), raisedCenter, 1e-4f);

    // Lower half-way with invert=true
    TerrainBrush lowerBrush = editor.brush;
    EXPECT_TRUE(TerrainBuilder::ApplySculptBrush(*comp.data, lowerBrush, glm::vec2(0.0f), 0.05f, 0.0f, true));
    EXPECT_LT(comp.data->SampleHeight(0.0f, 0.0f), raisedCenter);

    // Smooth
    TerrainBrush smoothBrush = editor.brush;
    smoothBrush.mode = BrushMode::Smooth;
    smoothBrush.strength = 10.0f;
    EXPECT_TRUE(TerrainBuilder::ApplySculptBrush(*comp.data, smoothBrush, glm::vec2(0.0f), 0.1f, 0.0f, false));

    // Flatten to 0.5 normalized
    TerrainBrush flatBrush = editor.brush;
    flatBrush.mode = BrushMode::Flatten;
    flatBrush.strength = 20.0f;
    EXPECT_TRUE(TerrainBuilder::ApplySculptBrush(*comp.data, flatBrush, glm::vec2(0.0f), 0.2f, 0.5f, false));
    EXPECT_NEAR(comp.data->SampleHeight(0.0f, 0.0f), 25.0f, 1.0f);

    cmdMgr->Clear();
}

TEST(TerrainBrushTests, PaintBrushNormalizesAllEightLayers)
{
    TerrainData data;
    data.InitFlat(33, 100.0f, 20.0f);

    TerrainBrush brush;
    brush.mode = BrushMode::Paint;
    brush.shape = BrushShape::Circle;
    brush.radius = 15.0f;
    brush.strength = 5.0f;
    brush.fallOff = 0.5f;

    ASSERT_TRUE(TerrainBuilder::ApplyPaintBrush(data, brush, glm::vec2(0.0f), 2u, 0.2f, false));
    const uint32_t cx = data.splatResolution / 2u;
    const uint32_t cz = data.splatResolution / 2u;
    EXPECT_GT(data.GetSplatWeight(cx, cz, 2u), 0u);

    uint32_t sum = 0;
    for (uint32_t l = 0; l < kMaxTerrainLayers; ++l)
    {
        sum += data.GetSplatWeight(cx, cz, l);
    }
    EXPECT_EQ(sum, 255u);
}

TEST(TerrainSerializationTests, LegacyV0AndV2ZlibRandomAccessRoundTrip)
{
    const std::filesystem::path tempDir = std::filesystem::temp_directory_path() / "ignite_terrain_ser_tests";
    std::filesystem::create_directories(tempDir);

    // 1. Legacy v0 compatibility
    const std::filesystem::path v0Path = tempDir / "legacy_v0.ter";
    {
        std::vector<std::byte> raw;
        uint32_t res = 16;
        float ws = 80.0f;
        float mh = 25.0f;
        uint64_t hTex = 0;
        uint32_t count = res * res;
        std::vector<float> heights(count, 0.42f);
        BinarySerializer::AppendRaw(raw, res);
        BinarySerializer::AppendRaw(raw, ws);
        BinarySerializer::AppendRaw(raw, mh);
        BinarySerializer::AppendRaw(raw, hTex);
        BinarySerializer::AppendRaw(raw, count);
        BinarySerializer::AppendBytes(raw, heights.data(), count * sizeof(float));
        std::ofstream of(v0Path, std::ios::binary);
        of.write(reinterpret_cast<const char *>(raw.data()), static_cast<std::streamsize>(raw.size()));
    }
    Ref<TerrainData> loadedV0 = BinarySerializer::DeserializeTerrain(v0Path);
    EXPECT_EQ(loadedV0, nullptr); // Legacy raw v0 without IGNA/TERR header is rejected

    // 2. IGNA/TERR round-trip + random-access tile read
    const std::filesystem::path v2Path = tempDir / "tiled_v2.ter";
    TerrainData src;
    src.InitFlat(128, 256.0f, 60.0f);
    src.tileSize = 64;
    src.SetHeight(70, 75, 0.75f);
    src.SetSplatWeight(70, 75, 1u, 200u);
    src.NormalizeSplatAt(70, 75, 1);
    src.SetFoliageMask(70, 75, 111u);

    FoliageSparseInstance inst;
    inst.localPos = glm::vec3(15.0f, 45.0f, 20.0f);
    inst.scale = 1.25f;
    inst.yaw = 1.5f;
    inst.typeIndex = 0;
    inst.seed = 99;
    src.sparseFoliage.push_back(inst);

    ASSERT_FALSE(BinarySerializer::SerializeTerrain(&src, v2Path).empty());
    IgniteAssetHeader terHdr{};
    ASSERT_TRUE(PeekAssetHeader(v2Path, terHdr));
    EXPECT_EQ(std::memcmp(terHdr.typeMagic, "TERR", 4), 0);
    Ref<TerrainData> loadedV2 = BinarySerializer::DeserializeTerrain(v2Path);
    ASSERT_NE(loadedV2, nullptr);
    EXPECT_EQ(loadedV2->resolution, 128u);
    EXPECT_EQ(loadedV2->tileSize, 64u);
    EXPECT_NEAR(loadedV2->GetHeight(70, 75), 0.75f, 1e-4f);
    EXPECT_EQ(loadedV2->GetSplatWeight(70, 75, 1u), 200u);
    EXPECT_EQ(loadedV2->GetFoliageMask(70, 75), 111u);
    ASSERT_EQ(loadedV2->sparseFoliage.size(), 1u);
    EXPECT_FLOAT_EQ(loadedV2->sparseFoliage[0].scale, 1.25f);

    // Random-access tile (1, 1) contains (70, 75) -> local (6, 11)
    TerrainTilePayload tile;
    ASSERT_TRUE(BinarySerializer::ReadTerrainTile(v2Path, 1, 1, tile));
    EXPECT_EQ(tile.width, 64u);
    EXPECT_EQ(tile.height, 64u);
    const size_t localIdx = 11u * tile.width + 6u;
    EXPECT_NEAR(static_cast<float>(tile.heightsQ16[localIdx]) / 65535.0f, 0.75f, 1e-4f);
    EXPECT_EQ(tile.foliageMask[localIdx], 111u);

    std::error_code ec;
    std::filesystem::remove_all(tempDir, ec);
}

TEST(TerrainSplatTests, SlopeAndHeightAutoRulesEvaluateAndBake)
{
    TerrainData data;
    data.InitFlat(65, 100.0f, 50.0f);
    data.InitDefaultLayers();

    // Build a linear ramp along X from height 0 (sand/low) -> mid (grass) -> steep cliff (rock) -> peak (snow)
    for (uint32_t z = 0; z < data.resolution; ++z)
    {
        for (uint32_t x = 0; x < data.resolution; ++x)
        {
            float h = 0.0f;
            if (x < 16)
                h = 0.02f; // Low flat shore -> Sand (layer 2)
            else if (x < 32)
                h = 0.35f; // Mid flat plateau -> Grass (layer 0)
            else if (x < 48)
                h = 0.35f + (static_cast<float>(x - 32) / 16.0f) * 0.55f; // Steep slope -> Rock (layer 1)
            else
                h = 0.92f; // High flat peak -> Snow (layer 3)
            data.SetHeight(x, z, h);
        }
    }

    // Check dominant layers across the 4 zones
    EXPECT_EQ(TerrainMaterialUtils::GetDominantLayerCPU(data, -38.0f, 0.0f, 1.0f), 2u); // Sand
    EXPECT_EQ(TerrainMaterialUtils::GetDominantLayerCPU(data, -12.0f, 0.0f, 1.0f), 0u); // Grass
    EXPECT_EQ(TerrainMaterialUtils::GetDominantLayerCPU(data,  12.0f, 0.0f, 1.0f), 1u); // Rock (steep slope)
    EXPECT_EQ(TerrainMaterialUtils::GetDominantLayerCPU(data,  38.0f, 0.0f, 1.0f), 3u); // Snow (high flat)

    // Bake auto rules to splat map and verify normalization
    TerrainBuilder::BakeAutoRulesToSplat(data);
    for (uint32_t z = 0; z < data.splatResolution; z += 8)
    {
        for (uint32_t x = 0; x < data.splatResolution; x += 8)
        {
            uint32_t sum = 0;
            for (uint32_t l = 0; l < kMaxTerrainLayers; ++l)
                sum += data.GetSplatWeight(x, z, l);
            EXPECT_EQ(sum, 255u);
        }
    }
}

TEST(TerrainTileStreamerTests, PriorityAndLRUEvictionUnderCap)
{
    TerrainData data;
    data.InitFlat(256, 512.0f, 50.0f);
    data.tileSize = 64; // 4x4 = 16 tiles

    TerrainTileStreamer streamer;
    TerrainStreamingConfig cfg;
    cfg.maxPhysicalPages = 4; // Force eviction when camera moves
    cfg.maxUploadsPerFrame = 4;
    cfg.maxUploadBytesPerFrame = 64 * 1024 * 1024;
    cfg.streamRadius = 600.0f;
    streamer.Configure(cfg, 4, 4);

    // Frame 1: camera at (-200, 0, -200) -> tile (0,0) and neighbors become resident
    streamer.Update(data, {}, glm::vec3(-200.0f, 10.0f, -200.0f), nullptr);
    EXPECT_EQ(streamer.GetStats().residentTiles, 4u);
    EXPECT_TRUE(streamer.IsTileResident(0, 0));

    // Frame 2: camera jumps to (+200, 0, +200) -> LRU evicts old tiles
    streamer.Update(data, {}, glm::vec3(200.0f, 10.0f, 200.0f), nullptr);
    EXPECT_EQ(streamer.GetStats().residentTiles, 4u);
    EXPECT_GT(streamer.GetStats().evictionsThisFrame, 0u);
    EXPECT_TRUE(streamer.IsTileResident(3, 3));

    // Priority near brush should beat distant tiles
    const float nearBrushScore = TerrainTileStreamer::ComputeTilePriority(3, 3, 4, 4, 512.0f, glm::vec3(-200.0f, 0.0f, -200.0f), nullptr);
    glm::vec2 brushAt33(192.0f, 192.0f);
    const float boostedScore = TerrainTileStreamer::ComputeTilePriority(3, 3, 4, 4, 512.0f, glm::vec3(-200.0f, 0.0f, -200.0f), &brushAt33);
    EXPECT_GT(boostedScore, nearBrushScore);
}

TEST(TerrainLodTests, IndexCountsDecreaseAndScreenErrorSelectsCoarserFarLOD)
{
    std::vector<uint32_t> idx0, idx1, idx2;
    TerrainRenderer::BuildChunkLODIndices(33, 33, 0, idx0);
    TerrainRenderer::BuildChunkLODIndices(33, 33, 1, idx1);
    TerrainRenderer::BuildChunkLODIndices(33, 33, 2, idx2);

    EXPECT_GT(idx0.size(), idx1.size());
    EXPECT_GT(idx1.size(), idx2.size());
    EXPECT_EQ(idx0.size() % 3u, 0u);
    EXPECT_EQ(idx1.size() % 3u, 0u);
    EXPECT_EQ(idx2.size() % 3u, 0u);

    TerrainChunk chunk;
    chunk.bounds.min = glm::vec3(-10.0f, 0.0f, -10.0f);
    chunk.bounds.max = glm::vec3(10.0f, 20.0f, 10.0f);
    chunk.lodGeometricError = { 0.0f, 0.4f, 1.5f, 4.0f, 10.0f };

    const uint32_t nearLod = TerrainRenderer::SelectChunkLOD(chunk, glm::mat4(1.0f), glm::vec3(0.0f, 5.0f, 12.0f), 1080.0f, glm::radians(60.0f), 2.0f, 0.0f, 4u, 0u);
    const uint32_t farLod = TerrainRenderer::SelectChunkLOD(chunk, glm::mat4(1.0f), glm::vec3(0.0f, 50.0f, 2500.0f), 1080.0f, glm::radians(60.0f), 2.0f, 0.0f, 4u, 0u);
    EXPECT_LE(nearLod, farLod);
    EXPECT_EQ(farLod, 3u);
}

TEST(TerrainCullingTests, HorizonAndConservativeMaxZHiZ)
{
    AABB bounds;
    bounds.min = glm::vec3(-10.0f, 0.0f, -10.0f);
    bounds.max = glm::vec3(10.0f, 5.0f, 10.0f);

    // Cone pointing +Y with narrow 15 deg half-angle
    const glm::vec3 axis(0.0f, 1.0f, 0.0f);
    const float sin15 = std::sin(glm::radians(15.0f));
    EXPECT_TRUE(TerrainCulling::IsHorizonVisible(bounds, axis, sin15, glm::vec3(0.0f, 30.0f, 0.0f)));
    EXPECT_FALSE(TerrainCulling::IsHorizonVisible(bounds, axis, sin15, glm::vec3(0.0f, -30.0f, 0.0f)));

    // Conservative Max-Z Hi-Z test (standard Z [0,1]: 0=near, 1=far)
    TerrainHiZDepthBufferCPU hiz;
    hiz.width = 4;
    hiz.height = 4;
    hiz.maxDepth.assign(16, 0.5f); // Occluder wall at depth 0.5

    const glm::mat4 vp = glm::perspective(glm::radians(60.0f), 1.0f, 1.0f, 100.0f)
        * glm::lookAt(glm::vec3(0.0f, 2.0f, 20.0f), glm::vec3(0.0f, 2.0f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f));

    // Box behind occluder (farther from camera -> depth > 0.5) should be culled
    AABB farBox;
    farBox.min = glm::vec3(-2.0f, 0.0f, -50.0f);
    farBox.max = glm::vec3(2.0f, 4.0f, -40.0f);
    EXPECT_FALSE(TerrainCulling::IsHiZVisibleCPU(farBox, vp, hiz));

    // Box in front of occluder (dist ~1.5 from camera, near=1.0 -> depth < 0.5) should be visible
    AABB nearBox;
    nearBox.min = glm::vec3(-0.5f, 1.0f, 18.2f);
    nearBox.max = glm::vec3(0.5f, 3.0f, 18.8f);
    EXPECT_TRUE(TerrainCulling::IsHiZVisibleCPU(nearBox, vp, hiz));
}

TEST(TerrainFoliageTests, DeterministicProceduralScatterAndFiltering)
{
    TerrainComponent comp;
    comp.resolution = 65;
    comp.worldSize = 100.0f;
    comp.maxHeight = 50.0f;
    comp.chunkCount = 2;
    comp.data = CreateRef<TerrainData>();
    comp.data->InitFlat(comp.resolution, comp.worldSize, comp.maxHeight);

    // Mid plateau at y=0.35 -> Grass layer (index 0)
    for (uint32_t z = 0; z < comp.resolution; ++z)
    {
        for (uint32_t x = 0; x < comp.resolution; ++x)
        {
            comp.data->SetHeight(x, z, (x < 32) ? 0.35f : 0.90f);
        }
    }

    TerrainRenderer renderer;
    renderer.SyncGPU(nullptr, comp, glm::mat4(1.0f));

    FoliageType grass;
    grass.name = "MeadowGrass";
    grass.scatterMode = FoliageScatterMode::ProceduralDense;
    grass.densityPerSqMeter = 1.0f;
    grass.allowedSplatMask = 0x1u; // Grass only
    grass.minSplatWeight = 0.5f;
    grass.minSlopeDeg = 0.0f;
    grass.maxSlopeDeg = 30.0f;
    grass.clusterThreshold = 0.0f;

    std::vector<FoliageInstanceGPU> pass1, pass2;
    TerrainFoliageSystem::GenerateChunkFoliageCPU(*comp.data, comp.chunks[0], grass, 0u, 1.0f, pass1);
    TerrainFoliageSystem::GenerateChunkFoliageCPU(*comp.data, comp.chunks[0], grass, 0u, 1.0f, pass2);

    EXPECT_GT(pass1.size(), 10u);
    ASSERT_EQ(pass1.size(), pass2.size());
    EXPECT_FLOAT_EQ(pass1[0].posAndScale.x, pass2[0].posAndScale.x);

    // Sparse painted spacing test
    EXPECT_TRUE(TerrainFoliageSystem::TryAddSparseInstance(*comp.data, glm::vec2(5.0f, 5.0f), 1u, 3.0f, 0.8f, 1.2f));
    EXPECT_FALSE(TerrainFoliageSystem::TryAddSparseInstance(*comp.data, glm::vec2(6.0f, 5.0f), 1u, 3.0f, 0.8f, 1.2f));
    EXPECT_EQ(comp.data->sparseFoliage.size(), 1u);
}

TEST(TerrainImportExportTests, Raw16RoundTripHoleMaskAndBrushPresets)
{
    const std::filesystem::path tempDir = std::filesystem::temp_directory_path() / "ignite_terrain_io_tests";
    std::filesystem::create_directories(tempDir);

    TerrainData src;
    src.InitFlat(32, 64.0f, 30.0f);
    src.SetHeight(10, 12, 0.625f);
    src.SetHole(4, 4, true);
    EXPECT_TRUE(src.IsHole(4, 4));
    EXPECT_FALSE(src.IsHole(5, 4));

    const std::filesystem::path rawPath = tempDir / "height.r16";
    ASSERT_TRUE(src.ExportRaw16(rawPath));

    TerrainData dst;
    ASSERT_TRUE(dst.ImportRaw16(rawPath, 32));
    EXPECT_EQ(dst.resolution, 32u);
    EXPECT_NEAR(dst.GetHeight(10, 12), 0.625f, 1e-4f);

    const std::filesystem::path pngPath = tempDir / "splat0.png";
    EXPECT_TRUE(src.ExportSplatPNG(pngPath, 0));
    EXPECT_TRUE(std::filesystem::exists(pngPath));

    const TerrainBrush mountain = TerrainBuilder::GetBrushPreset(TerrainBuilder::BrushPreset::Mountain);
    EXPECT_EQ(mountain.mode, BrushMode::Raise);
    EXPECT_EQ(mountain.shape, BrushShape::Noise);

    std::error_code ec;
    std::filesystem::remove_all(tempDir, ec);
}

TEST(TerrainLodTests, GPULodIndexBufferSizesMatchByteSizeAndTextureReady)
{
    auto *dm = DeviceManager::GetInstance();
    if (!dm || !dm->GetDevice())
    {
        GTEST_SKIP() << "No GPU device available";
    }

    TerrainComponent comp;
    comp.resolution = 65;
    comp.worldSize = 100.0f;
    comp.maxHeight = 20.0f;
    comp.chunkCount = 2;
    comp.lodLevels = 3;
    comp.data = CreateRef<TerrainData>();
    comp.data->InitFlat(comp.resolution, comp.worldSize, comp.maxHeight);

    TerrainRenderer renderer;
    nri::CommandAllocator *alloc = nullptr;
    nri::CommandBuffer *cmd = nullptr;
    const auto &nri = dm->GetCoreInterface();
    if (nri.CreateCommandAllocator(*dm->GetGraphicsQueue(), alloc) == nri::Result::SUCCESS &&
        nri.CreateCommandBuffer(*alloc, cmd) == nri::Result::SUCCESS)
    {
        nri.BeginCommandBuffer(*cmd, nullptr);
        renderer.RebuildMesh(cmd, comp, glm::mat4(1.0f));
        nri.EndCommandBuffer(*cmd);

        ASSERT_EQ(comp.chunks.size(), 4u);
        for (const auto &chunk : comp.chunks)
        {
            for (uint32_t lod = 0; lod < comp.lodLevels; ++lod)
            {
                ASSERT_NE(chunk.lodIndexBuffers[lod], nullptr);
                EXPECT_EQ(chunk.lodIndexBuffers[lod]->GetCount(), chunk.lodIndexCounts[lod]);
                EXPECT_EQ(chunk.lodIndexBuffers[lod]->GetByteSize(), static_cast<size_t>(chunk.lodIndexCounts[lod]) * sizeof(uint32_t));
            }
        }

        ASSERT_NE(comp.heightmapTexture, nullptr);
    EXPECT_TRUE(comp.heightmapTexture->IsReady());
    ASSERT_NE(comp.splatTexture0, nullptr);
    EXPECT_TRUE(comp.splatTexture0->IsReady());

    comp.ReleaseGPU();
    nri.DestroyCommandBuffer(cmd);
    }
    if (alloc)
        nri.DestroyCommandAllocator(alloc);
}

TEST(TerrainSerializationTests, ProjectRelativePathResolvesToProjectDirectory)
{
    const std::filesystem::path fakeRoot = std::filesystem::temp_directory_path() / "ignite_proj_terrain_test";
    std::filesystem::create_directories(fakeRoot / "Assets");

    ProjectInfo info;
    info.name = "TestProj";
    info.rootDirectory = fakeRoot;
    info.assetDirectory = "Assets";
    Project proj(info);

    const std::filesystem::path resolved = proj.GetProjectFilepath("Assets/Terrain.ter");
    EXPECT_EQ(resolved, (fakeRoot / "Assets" / "Terrain.ter").lexically_normal());
    EXPECT_NE(resolved, std::filesystem::current_path() / "Assets" / "Terrain.ter");

    TerrainData src;
    src.InitFlat(32, 100.0f, 20.0f);
    src.SetHeight(10, 10, 0.5f);
    ASSERT_TRUE(src.Serialize(resolved));
    EXPECT_TRUE(std::filesystem::exists(resolved));

    Ref<TerrainData> loaded = TerrainData::Deserialize(resolved);
    ASSERT_NE(loaded, nullptr);
    EXPECT_NEAR(loaded->GetHeight(10, 10), 0.5f, 1e-4f);

    std::error_code ec;
    std::filesystem::remove_all(fakeRoot, ec);
}
