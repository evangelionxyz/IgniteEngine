// Copyright (c) 2026 Evangelion Manuhutu
#include "ignite_pch.hpp"
#include "world_asset.hpp"

#include "ignite/core/logger.hpp"
#include "ignite/serializer/serializer.hpp"

#include <cmath>
#include <fstream>
#include <limits>
#include <unordered_set>

namespace ignite
{
    namespace
    {
        bool IsUnsignedInteger(const JsonNode &node)
        {
            const auto &json = node.GetJson();
            return json.is_number_unsigned()
                || (json.is_number_integer() && json.get<int64_t>() >= 0);
        }

        bool IsIntegerInRange(const JsonNode &node, int64_t minValue, int64_t maxValue)
        {
            const auto &json = node.GetJson();
            if (json.is_number_unsigned())
            {
                const uint64_t value = json.get<uint64_t>();
                return maxValue >= 0
                    && (minValue < 0 || value >= static_cast<uint64_t>(minValue))
                    && value <= static_cast<uint64_t>(maxValue);
            }
            if (!json.is_number_integer())
            {
                return false;
            }

            const int64_t value = json.get<int64_t>();
            return value >= minValue && value <= maxValue;
        }

        bool IsNumericSequence(const JsonNode &node, size_t expectedSize)
        {
            if (!node.IsSequence() || node.size() != expectedSize)
            {
                return false;
            }
            for (size_t i = 0; i < expectedSize; ++i)
            {
                if (!node[i].GetJson().is_number())
                {
                    return false;
                }
            }
            return true;
        }

        uint64_t PackCellCoordinate(const glm::ivec2 &coordinate)
        {
            return (static_cast<uint64_t>(static_cast<uint32_t>(coordinate.x)) << 32)
                | static_cast<uint32_t>(coordinate.y);
        }

        bool IsFinite(const glm::vec3 &value)
        {
            return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
        }

        bool IsFinite(const glm::vec2 &value)
        {
            return std::isfinite(value.x) && std::isfinite(value.y);
        }
    }

    std::pair<glm::vec2, glm::vec2> WorldAsset::GetCellBoundsXZ(const WorldCellDescriptor &cell) const
    {
        const glm::vec2 min(
            worldOrigin.x + static_cast<float>(cell.coordinateXZ.x) * cellSize.x,
            worldOrigin.z + static_cast<float>(cell.coordinateXZ.y) * cellSize.y);
        return { min, min + cellSize };
    }

    std::vector<std::string> WorldAsset::Validate() const
    {
        std::vector<std::string> errors;
        if (worldId == UUID(0))
        {
            errors.emplace_back("World ID must be non-zero.");
        }
        if (!IsFinite(worldOrigin))
        {
            errors.emplace_back("World origin must contain finite coordinates.");
        }
        if (!IsFinite(cellSize) || cellSize.x <= 0.0f || cellSize.y <= 0.0f)
        {
            errors.emplace_back("Cell size must contain finite positive X/Z dimensions.");
        }

        std::unordered_set<uint64_t> cellIds;
        std::unordered_set<uint64_t> cellCoordinates;
        for (size_t index = 0; index < cells.size(); ++index)
        {
            const WorldCellDescriptor &cell = cells[index];
            if (cell.id == UUID(0))
            {
                errors.emplace_back("Cell " + std::to_string(index) + " has a zero ID.");
            }
            else if (!cellIds.insert(static_cast<uint64_t>(cell.id)).second)
            {
                errors.emplace_back("Cell IDs must be unique.");
            }

            if (!cellCoordinates.insert(PackCellCoordinate(cell.coordinateXZ)).second)
            {
                errors.emplace_back("Cell grid coordinates must be unique.");
            }

            if (IsFinite(worldOrigin) && IsFinite(cellSize))
            {
                const double minX = static_cast<double>(worldOrigin.x)
                    + static_cast<double>(cell.coordinateXZ.x) * cellSize.x;
                const double minZ = static_cast<double>(worldOrigin.z)
                    + static_cast<double>(cell.coordinateXZ.y) * cellSize.y;
                const double maxX = minX + cellSize.x;
                const double maxZ = minZ + cellSize.y;
                const double maxFloat = std::numeric_limits<float>::max();
                if (!std::isfinite(minX) || !std::isfinite(minZ) || !std::isfinite(maxX) || !std::isfinite(maxZ)
                    || std::abs(minX) > maxFloat || std::abs(minZ) > maxFloat
                    || std::abs(maxX) > maxFloat || std::abs(maxZ) > maxFloat)
                {
                    errors.emplace_back("Cell " + std::to_string(index) + " has non-finite world bounds.");
                }
            }
        }

        return errors;
    }

    bool WorldAsset::Serialize(const std::filesystem::path &filepath)
    {
        const std::vector<std::string> errors = Validate();
        if (!errors.empty())
        {
            for (const std::string &error : errors)
            {
                LOG_ERROR("[WorldAsset] {}", error);
            }
            return false;
        }

        Serializer serializer(filepath);
        serializer.BeginMap();
        serializer.BeginMap("World");
        serializer.AddKeyValue("FormatVersion", kCurrentFormatVersion);
        serializer.AddKeyValue("WorldId", static_cast<uint64_t>(worldId));
        serializer.AddKeyValue("PersistentSceneHandle", static_cast<uint64_t>(persistentSceneHandle));
        serializer.AddKeyValue("WorldOrigin", worldOrigin);
        serializer.AddKeyValue("CellSize", cellSize);
        serializer.BeginSequence("Cells");
        for (const WorldCellDescriptor &cell : cells)
        {
            serializer.BeginMap();
            serializer.AddKeyValue("Id", static_cast<uint64_t>(cell.id));
            serializer.AddKeyValue("CoordinateXZ", cell.coordinateXZ);
            serializer.AddKeyValue("PayloadHandle", static_cast<uint64_t>(cell.payloadHandle));
            serializer.AddKeyValue("Priority", cell.priority);
            serializer.AddKeyValue("AlwaysLoaded", cell.alwaysLoaded);
            serializer.EndMap();
        }
        serializer.EndSequence();
        serializer.EndMap();
        serializer.EndMap();

        std::ofstream outFile(filepath, std::ios::out | std::ios::trunc);
        if (!outFile.is_open())
        {
            LOG_ERROR("[WorldAsset] Could not open World file for writing: {}", filepath.generic_string());
            return false;
        }
        outFile << serializer.GetRoot().dump(4);
        outFile.flush();
        if (!outFile)
        {
            LOG_ERROR("[WorldAsset] Failed to write World file: {}", filepath.generic_string());
            return false;
        }
        outFile.close();
        if (!outFile)
        {
            LOG_ERROR("[WorldAsset] Failed to close World file: {}", filepath.generic_string());
            return false;
        }

        SetReadyFlag(true);
        SetDirtyFlag(false);
        return true;
    }

    Ref<WorldAsset> WorldAsset::Deserialize(const std::filesystem::path &filepath)
    {
        if (!std::filesystem::exists(filepath))
        {
            LOG_ERROR("[WorldAsset] World file does not exist: {}", filepath.generic_string());
            return nullptr;
        }

        const JsonNode root = Serializer::Deserialize(filepath);
        const JsonNode worldNode = root["World"];
        if (!worldNode.IsMap())
        {
            LOG_ERROR("[WorldAsset] Invalid World document: {}", filepath.generic_string());
            return nullptr;
        }

        const JsonNode formatVersionNode = worldNode["FormatVersion"];
        if (!IsIntegerInRange(formatVersionNode, 1, kCurrentFormatVersion)
            || formatVersionNode.as<uint32_t>() != kCurrentFormatVersion)
        {
            LOG_ERROR("[WorldAsset] Unsupported or missing world format version in {}", filepath.generic_string());
            return nullptr;
        }

        const JsonNode worldIdNode = worldNode["WorldId"];
        const JsonNode persistentSceneHandleNode = worldNode["PersistentSceneHandle"];
        const JsonNode worldOriginNode = worldNode["WorldOrigin"];
        const JsonNode cellSizeNode = worldNode["CellSize"];
        const JsonNode cellsNode = worldNode["Cells"];
        if (!IsUnsignedInteger(worldIdNode) || !IsUnsignedInteger(persistentSceneHandleNode)
            || !IsNumericSequence(worldOriginNode, 3) || !IsNumericSequence(cellSizeNode, 2)
            || !cellsNode.IsSequence())
        {
            LOG_ERROR("[WorldAsset] Missing or malformed required World fields in {}", filepath.generic_string());
            return nullptr;
        }

        auto world = CreateRef<WorldAsset>();
        world->worldId = UUID(worldIdNode.as<uint64_t>());
        world->persistentSceneHandle = UUID(persistentSceneHandleNode.as<uint64_t>());
        world->worldOrigin = worldOriginNode.as<glm::vec3>();
        world->cellSize = cellSizeNode.as<glm::vec2>();
        world->cells.reserve(cellsNode.size());

        for (size_t index = 0; index < cellsNode.size(); ++index)
        {
            const JsonNode cellNode = cellsNode[index];
            const JsonNode idNode = cellNode["Id"];
            const JsonNode coordinateNode = cellNode["CoordinateXZ"];
            const JsonNode payloadNode = cellNode["PayloadHandle"];
            const JsonNode priorityNode = cellNode["Priority"];
            const JsonNode alwaysLoadedNode = cellNode["AlwaysLoaded"];
            if (!cellNode.IsMap() || !IsUnsignedInteger(idNode)
                || !coordinateNode.IsSequence() || coordinateNode.size() != 2
                || !IsIntegerInRange(coordinateNode[0], std::numeric_limits<int32_t>::min(), std::numeric_limits<int32_t>::max())
                || !IsIntegerInRange(coordinateNode[1], std::numeric_limits<int32_t>::min(), std::numeric_limits<int32_t>::max())
                || !IsUnsignedInteger(payloadNode)
                || !IsIntegerInRange(priorityNode, std::numeric_limits<int32_t>::min(), std::numeric_limits<int32_t>::max())
                || !alwaysLoadedNode.GetJson().is_boolean())
            {
                LOG_ERROR("[WorldAsset] Malformed cell descriptor {} in {}", index, filepath.generic_string());
                return nullptr;
            }

            WorldCellDescriptor cell;
            cell.id = UUID(idNode.as<uint64_t>());
            cell.coordinateXZ = coordinateNode.as<glm::ivec2>();
            cell.payloadHandle = UUID(payloadNode.as<uint64_t>());
            cell.priority = cellNode["Priority"].as<int32_t>();
            cell.alwaysLoaded = cellNode["AlwaysLoaded"].as<bool>();
            world->cells.push_back(cell);
        }

        const std::vector<std::string> errors = world->Validate();
        if (!errors.empty())
        {
            for (const std::string &error : errors)
            {
                LOG_ERROR("[WorldAsset] Invalid World document '{}': {}", filepath.generic_string(), error);
            }
            return nullptr;
        }

        world->SetReadyFlag(true);
        world->SetDirtyFlag(false);
        return world;
    }
}
