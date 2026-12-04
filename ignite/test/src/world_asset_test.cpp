#include <gtest/gtest.h>

#include "ignite/world/world_asset.hpp"

#include <fstream>

using namespace ignite;

namespace
{
    std::filesystem::path MakeWorldTestPath()
    {
        return std::filesystem::temp_directory_path()
            / (std::string("ignite_world_asset_") + std::to_string(static_cast<uint64_t>(ignite::UUID())) + ".ixworld");
    }
}

TEST(WorldAsset, VersionedRoundTripPreservesCellCoordinatesAndReferences)
{
    WorldAsset world;
    world.worldId = ignite::UUID(1001);
    world.persistentSceneHandle = AssetHandle(2001);
    world.worldOrigin = glm::vec3(125.0f, 10.0f, -250.0f);
    world.cellSize = glm::vec2(512.0f, 256.0f);

    WorldCellDescriptor firstCell;
    firstCell.id = ignite::UUID(3001);
    firstCell.coordinateXZ = glm::ivec2(-2, 4);
    firstCell.payloadHandle = AssetHandle(4001);
    firstCell.priority = 7;
    firstCell.alwaysLoaded = true;
    world.cells.push_back(firstCell);

    const auto path = MakeWorldTestPath();
    ASSERT_TRUE(world.Serialize(path));

    Ref<WorldAsset> loaded = WorldAsset::Deserialize(path);
    std::filesystem::remove(path);

    ASSERT_NE(loaded, nullptr);
    EXPECT_EQ(static_cast<uint64_t>(loaded->worldId), 1001u);
    EXPECT_EQ(static_cast<uint64_t>(loaded->persistentSceneHandle), 2001u);
    EXPECT_EQ(loaded->worldOrigin, world.worldOrigin);
    EXPECT_EQ(loaded->cellSize, world.cellSize);
    ASSERT_EQ(loaded->cells.size(), 1u);
    EXPECT_EQ(static_cast<uint64_t>(loaded->cells[0].id), 3001u);
    EXPECT_EQ(loaded->cells[0].coordinateXZ, glm::ivec2(-2, 4));
    EXPECT_EQ(static_cast<uint64_t>(loaded->cells[0].payloadHandle), 4001u);
    EXPECT_EQ(loaded->cells[0].priority, 7);
    EXPECT_TRUE(loaded->cells[0].alwaysLoaded);

    const auto [boundsMin, boundsMax] = loaded->GetCellBoundsXZ(loaded->cells[0]);
    EXPECT_EQ(boundsMin, glm::vec2(-899.0f, 774.0f));
    EXPECT_EQ(boundsMax, glm::vec2(-387.0f, 1030.0f));
}

TEST(WorldAsset, RejectsDuplicateCoordinatesAndMalformedManifests)
{
    WorldAsset world;
    world.worldId = ignite::UUID(5001);

    WorldCellDescriptor firstCell;
    firstCell.id = ignite::UUID(5002);
    firstCell.coordinateXZ = glm::ivec2(1, -3);
    WorldCellDescriptor secondCell;
    secondCell.id = ignite::UUID(5003);
    secondCell.coordinateXZ = firstCell.coordinateXZ;
    world.cells = { firstCell, secondCell };

    EXPECT_FALSE(world.Validate().empty());

    const auto path = MakeWorldTestPath();
    {
        std::ofstream file(path);
        file << R"({"World":{"FormatVersion":999}})";
    }
    EXPECT_EQ(WorldAsset::Deserialize(path), nullptr);

    {
        std::ofstream file(path);
        file << R"({"World":{"FormatVersion":1,"WorldId":1,"PersistentSceneHandle":0,"WorldOrigin":[0,0,0],"CellSize":[1,1],"Cells":[{"Id":2,"CoordinateXZ":[1],"PayloadHandle":3,"Priority":0,"AlwaysLoaded":false}]}})";
    }
    EXPECT_EQ(WorldAsset::Deserialize(path), nullptr);
    std::filesystem::remove(path);
}
