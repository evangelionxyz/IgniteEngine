// Copyright (c) 2026 Evangelion Manuhutu

#include <gtest/gtest.h>

#include "ignite/graphics/objects/mesh.hpp"
#include "ignite/graphics/objects/mesh_optimizer.hpp"
#include "ignite/serializer/binary_serializer.hpp"

#include <filesystem>
#include <vector>

namespace
{
    Ref<ignite::MeshPrimitive<ignite::VertexMeshStatic>> CreateGridPrimitive(uint32_t gridSize = 16)
    {
        std::vector<ignite::VertexMeshStatic> verts;
        std::vector<uint32_t> indices;
        verts.reserve(static_cast<size_t>(gridSize + 1) * (gridSize + 1));

        for (uint32_t z = 0; z <= gridSize; ++z)
        {
            for (uint32_t x = 0; x <= gridSize; ++x)
            {
                ignite::VertexMeshStatic v{};
                const float fx = static_cast<float>(x) / static_cast<float>(gridSize);
                const float fz = static_cast<float>(z) / static_cast<float>(gridSize);
                v.position = glm::vec3((fx - 0.5f) * 10.0f, std::sin(fx * 6.0f) * std::cos(fz * 6.0f) * 0.5f, (fz - 0.5f) * 10.0f);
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
                indices.push_back(i0);
                indices.push_back(i2);
                indices.push_back(i1);
                indices.push_back(i0);
                indices.push_back(i3);
                indices.push_back(i2);
            }
        }

        return ignite::MeshPrimitive<ignite::VertexMeshStatic>::Create(verts, indices);
    }
}

TEST(MeshLODTest, OptimizePrimitivePreservesTrianglesAndImprovesCache)
{
    auto prim = CreateGridPrimitive(16);
    ASSERT_NE(prim, nullptr);

    ignite::MeshOptimizerStats stats;
    ASSERT_TRUE(ignite::MeshOptimizer::OptimizePrimitive(*prim, &stats));
    EXPECT_EQ(stats.trianglesBefore, 16u * 16u * 2u);
    EXPECT_EQ(stats.trianglesAfter, stats.trianglesBefore);
    EXPECT_GT(stats.verticesAfter, 0u);
    EXPECT_LE(stats.acmrAfter, stats.acmrBefore + 0.05f);
}

TEST(MeshLODTest, GenerateLODsMonotonicReductionAndSelection)
{
    auto prim = CreateGridPrimitive(24);
    ASSERT_NE(prim, nullptr);

    ignite::MeshLODSettings settings = ignite::MeshLODSettings::Default();
    settings.lodCount = 4;
    ignite::MeshOptimizer::GenerateLODs(*prim, settings);

    ASSERT_EQ(prim->lods.size(), 3u);
    EXPECT_LT(prim->lods[0].GetTriangleCount(), 24u * 24u * 2u);
    for (size_t i = 1; i < prim->lods.size(); ++i)
    {
        EXPECT_LE(prim->lods[i].GetTriangleCount(), prim->lods[i - 1].GetTriangleCount());
        EXPECT_GT(prim->lods[i].GetTriangleCount(), 0u);
    }
    EXPECT_LT(prim->lods.back().GetTriangleCount(), prim->lods[0].GetTriangleCount());

    std::vector<float> thresholds;
    for (const auto &l : prim->lods)
        thresholds.push_back(l.screenSizeThreshold);

    const uint32_t totalLodCount = 1u + static_cast<uint32_t>(prim->lods.size());
    EXPECT_EQ(ignite::MeshOptimizer::SelectLOD(settings, totalLodCount, thresholds, 0.9f), 0u);
    EXPECT_GE(ignite::MeshOptimizer::SelectLOD(settings, totalLodCount, thresholds, 0.01f), 2u);

    settings.forcedLOD = 2;
    EXPECT_EQ(ignite::MeshOptimizer::SelectLOD(settings, totalLodCount, thresholds, 0.9f), 2u);
}

TEST(MeshLODTest, SelectLODHysteresisPreventsBoundaryOscillation)
{
    ignite::MeshLODSettings settings = ignite::MeshLODSettings::Default();
    const std::vector<float> thresholds = { 0.35f, 0.15f, 0.05f };

    // Starting at LOD 0, dipping slightly below 0.35 (within 8% deadband: 0.322..0.378) stays at LOD 0
    EXPECT_EQ(ignite::MeshOptimizer::SelectLOD(settings, 4u, thresholds, 0.34f, 0.0f, -1, 0.0f, 0, 0.08f), 0u);
    // Dropping clearly below 0.35 * 0.92 (= 0.322) transitions to LOD 1
    EXPECT_EQ(ignite::MeshOptimizer::SelectLOD(settings, 4u, thresholds, 0.31f, 0.0f, -1, 0.0f, 0, 0.08f), 1u);

    // Once at LOD 1, rising slightly above 0.35 (within deadband) stays at LOD 1
    EXPECT_EQ(ignite::MeshOptimizer::SelectLOD(settings, 4u, thresholds, 0.36f, 0.0f, -1, 0.0f, 1, 0.08f), 1u);
    // Rising clearly above 0.35 * 1.08 (= 0.378) transitions back to LOD 0
    EXPECT_EQ(ignite::MeshOptimizer::SelectLOD(settings, 4u, thresholds, 0.39f, 0.0f, -1, 0.0f, 1, 0.08f), 0u);
}

TEST(MeshLODTest, BinarySerializationRoundTripWithMLODChunk)
{
    auto prim = CreateGridPrimitive(16);
    auto mesh = ignite::StaticMesh::Create();
    ASSERT_NE(mesh, nullptr);

    ignite::MeshLODSettings settings = ignite::MeshLODSettings::Default();
    settings.lodCount = 4;
    mesh->SetLODSettings(settings);

    auto instance = ignite::StaticMeshInstance::Create("GridMesh", prim);
    mesh->AddMeshInstance(instance);
    mesh->GenerateLODs(&settings);

    const std::filesystem::path tmpFile = std::filesystem::temp_directory_path() / "ignite_mesh_lod_roundtrip.mesh";
    std::error_code ec;
    std::filesystem::remove(tmpFile, ec);

    ignite::BinarySerializer::SerializeMesh<ignite::StaticMesh, ignite::VertexMeshStatic>(mesh.get(), tmpFile);
    ASSERT_TRUE(std::filesystem::exists(tmpFile));

    auto loaded = ignite::BinarySerializer::DeserializeMesh<ignite::StaticMesh, ignite::VertexMeshStatic>(tmpFile);
    std::filesystem::remove(tmpFile, ec);

    ASSERT_NE(loaded, nullptr);
    ASSERT_EQ(loaded->GetMeshInstances().size(), 1u);

    const auto &loadedPrim = loaded->GetMeshInstances()[0]->GetPrimitive();
    ASSERT_NE(loadedPrim, nullptr);
    ASSERT_EQ(loadedPrim->lods.size(), prim->lods.size());
    for (size_t i = 0; i < prim->lods.size(); ++i)
    {
        EXPECT_EQ(loadedPrim->lods[i].GetTriangleCount(), prim->lods[i].GetTriangleCount());
    }
}
