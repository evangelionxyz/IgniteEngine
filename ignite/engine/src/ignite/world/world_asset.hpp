// Copyright (c) 2026 Evangelion Manuhutu
#pragma once
#ifndef IGN_WORLD_ASSET_HPP
#define IGN_WORLD_ASSET_HPP

#include "ignite/asset/asset.hpp"

#include <glm/glm.hpp>

#include <string>
#include <utility>
#include <vector>

namespace ignite
{
    struct WorldCellDescriptor
    {
        UUID id;
        glm::ivec2 coordinateXZ{ 0 };
        AssetHandle payloadHandle = AssetHandle(0);
        int32_t priority = 0;
        bool alwaysLoaded = false;
    };

    class IGN_API WorldAsset final : public Asset
    {
    public:
        static constexpr uint32_t kCurrentFormatVersion = 1;

        UUID worldId;
        AssetHandle persistentSceneHandle = AssetHandle(0);
        glm::vec3 worldOrigin{ 0.0f };
        glm::vec2 cellSize{ 1000.0f };
        std::vector<WorldCellDescriptor> cells;

        std::pair<glm::vec2, glm::vec2> GetCellBoundsXZ(const WorldCellDescriptor &cell) const;
        std::vector<std::string> Validate() const;

        static AssetType GetStaticType() { return AssetType::World; }
        AssetType GetAssetType() override { return GetStaticType(); }

        bool Serialize(const std::filesystem::path &filepath) override;
        static Ref<WorldAsset> Deserialize(const std::filesystem::path &filepath);
    };
}

#endif
