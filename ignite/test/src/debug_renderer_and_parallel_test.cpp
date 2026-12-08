// Copyright (c) 2026 Evangelion Manuhutu

#include <gtest/gtest.h>

#include "ignite/graphics/renderer/debug/debug_renderer.hpp"
#include "ignite/graphics/renderer/frame_packet.hpp"
#include "ignite/math/frustum.hpp"
#include "ignite/terrain/terrain.hpp"
#include "ignite/terrain/terrain_builder.hpp"
#include "ignite/terrain/terrain_renderer.hpp"
#include "ignite/serializer/binary_serializer.hpp"

#include <filesystem>
#include <thread>
#include <vector>

TEST(DebugRendererAndParallelTest, ThreadSafeDebugDrawsAndLifetime)
{
    ignite::DebugRenderer dbg;

    constexpr int kThreads = 4;
    constexpr int kLinesPerThread = 50;
    std::vector<std::thread> workers;
    for (int t = 0; t < kThreads; ++t)
    {
        workers.emplace_back([&dbg, t]()
        {
            for (int i = 0; i < kLinesPerThread; ++i)
            {
                dbg.DrawLine(
                    glm::vec3(static_cast<float>(t), 0.0f, static_cast<float>(i)),
                    glm::vec3(static_cast<float>(t), 1.0f, static_cast<float>(i)),
                    glm::vec4(1.0f),
                    i == 0 ? 0.5f : 0.0f,
                    false);
            }
        });
    }
    for (auto &w : workers)
        w.join();

    EXPECT_EQ(dbg.GetLineCount(), static_cast<size_t>(kThreads * kLinesPerThread));

    dbg.Update(0.1f);
    dbg.BeginFrame();
    EXPECT_EQ(dbg.GetLineCount(), static_cast<size_t>(kThreads));

    dbg.Update(1.0f);
    dbg.BeginFrame();
    EXPECT_EQ(dbg.GetLineCount(), 0u);
}

TEST(DebugRendererAndParallelTest, ParallelAABBFrustumCullingMatchesSequential)
{
    const glm::mat4 proj = glm::perspective(glm::radians(60.0f), 16.0f / 9.0f, 0.1f, 500.0f);
    const glm::mat4 view = glm::lookAt(glm::vec3(0.0f, 5.0f, 20.0f), glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f));
    ignite::Frustum frustum;
    frustum.Update(proj * view);

    constexpr size_t kCount = 2000;
    std::vector<ignite::AABB> aabbs(kCount);
    for (size_t i = 0; i < kCount; ++i)
    {
        const float x = static_cast<float>(static_cast<int>(i % 50) - 25) * 4.0f;
        const float z = static_cast<float>(static_cast<int>(i / 50) - 20) * 6.0f;
        aabbs[i] = ignite::AABB(glm::vec3(x - 1.0f, -1.0f, z - 1.0f), glm::vec3(x + 1.0f, 1.0f, z + 1.0f));
    }

    std::vector<uint8_t> seqVisible;
    ignite::FramePacket::CullAABBsParallel(frustum, aabbs, seqVisible, static_cast<uint32_t>(kCount + 1));

    std::vector<uint8_t> parVisible;
    ignite::FramePacket::CullAABBsParallel(frustum, aabbs, parVisible, 64);

    ASSERT_EQ(seqVisible.size(), kCount);
    ASSERT_EQ(parVisible.size(), kCount);
    EXPECT_EQ(seqVisible, parVisible);
}

TEST(DebugRendererAndParallelTest, TerrainHolesStitchingSkirtsAndSerialization)
{
    ignite::TerrainData data;
    data.InitFlat(33, 64.0f, 10.0f);

    ignite::TerrainBrush brush;
    brush.radius = 6.0f;
    ASSERT_TRUE(ignite::TerrainBuilder::ApplyHoleBrush(data, brush, glm::vec2(0.0f, 0.0f), false));
    EXPECT_TRUE(data.IsHole(16, 16));

    // Ray straight down into the center hole should pass through
    ignite::Ray ray;
    ray.origin = glm::vec3(0.0f, 20.0f, 0.0f);
    ray.direction = glm::vec3(0.0f, -1.0f, 0.0f);
    ignite::RaycastHit hit;
    EXPECT_FALSE(data.RaycastHeightfield(ray, 100.0f, hit));

    // Ray outside hole should hit
    ray.origin = glm::vec3(24.0f, 20.0f, 24.0f);
    EXPECT_TRUE(data.RaycastHeightfield(ray, 100.0f, hit));

    // Build indices with and without holes & skirts & coarse neighbor stitching
    std::vector<uint32_t> noHoleIndices;
    ignite::TerrainData emptyData;
    emptyData.InitFlat(33, 64.0f, 10.0f);
    ignite::TerrainRenderer::BuildChunkLODIndices(33, 33, 0, noHoleIndices, 0, &emptyData, 0, 0, false);

    std::vector<uint32_t> holeIndices;
    ignite::TerrainRenderer::BuildChunkLODIndices(33, 33, 0, holeIndices, 0, &data, 0, 0, false);
    EXPECT_LT(holeIndices.size(), noHoleIndices.size());

    std::vector<uint32_t> stitchedSkirtIndices;
    ignite::TerrainRenderer::BuildChunkLODIndices(
        33, 33, 0, stitchedSkirtIndices,
        ignite::TerrainEdge_North | ignite::TerrainEdge_East,
        &data, 0, 0, true);
    EXPECT_GT(stitchedSkirtIndices.size(), holeIndices.size());

    const uint32_t maxExpectedVert = 33u * 33u + 4u * 33u;
    for (uint32_t idx : stitchedSkirtIndices)
    {
        EXPECT_LT(idx, maxExpectedVert);
    }

    // RelaxChunkLODs enforces max delta of 1 between neighbors
    std::vector<uint32_t> lods = { 0, 3, 2, 0, 3, 1, 2, 2, 0 };
    ignite::TerrainRenderer::RelaxChunkLODs(lods, 3);
    for (uint32_t z = 0; z < 3; ++z)
    {
        for (uint32_t x = 0; x < 3; ++x)
        {
            const uint32_t c = lods[z * 3 + x];
            if (x > 0) EXPECT_LE(std::abs(static_cast<int>(c) - static_cast<int>(lods[z * 3 + x - 1])), 1);
            if (z > 0) EXPECT_LE(std::abs(static_cast<int>(c) - static_cast<int>(lods[(z - 1) * 3 + x])), 1);
        }
    }

    // .ter round-trip with "THOL" tail chunk
    const std::filesystem::path terPath = std::filesystem::temp_directory_path() / "ignite_terrain_hole_test.ter";
    std::error_code ec;
    std::filesystem::remove(terPath, ec);
    ignite::BinarySerializer::SerializeTerrain(&data, terPath);
    ASSERT_TRUE(std::filesystem::exists(terPath));

    auto loaded = ignite::BinarySerializer::DeserializeTerrain(terPath);
    std::filesystem::remove(terPath, ec);
    ASSERT_NE(loaded, nullptr);
    EXPECT_TRUE(loaded->IsHole(16, 16));
    EXPECT_FALSE(loaded->IsHole(0, 0));
}
