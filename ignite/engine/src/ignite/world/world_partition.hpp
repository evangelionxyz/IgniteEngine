// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_WORLD_PARTITION_HPP
#define IGN_WORLD_PARTITION_HPP

#include "ignite/core/base.hpp"
#include "ignite/world/world_asset.hpp"

#include <glm/glm.hpp>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace ignite
{
    class Scene;
    class Project;

    enum class WorldCellState : uint8_t
    {
        Unloaded = 0,
        Loading,
        Loaded,
        Unloading
    };

    struct IGN_API WorldPartitionConfig
    {
        float loadingRadius = 1500.0f;
        float unloadingRadius = 1800.0f;
        uint32_t maxLoadsPerFrame = 2;
        uint32_t maxMountsPerFrame = 1;
    };

    class IGN_API WorldPartition
    {
    public:
        WorldPartition() = default;
        ~WorldPartition();

        void Initialize(const Ref<WorldAsset> &world, const Ref<Scene> &targetScene, Project *project, const WorldPartitionConfig &config = {});
        void Shutdown();

        void Update(const glm::vec3 &streamingOrigin);
        void SyncTerrainStreaming(const glm::vec3 &streamingOrigin);

        bool ForceLoadCell(UUID cellId);
        bool ForceUnloadCell(UUID cellId);

        WorldCellState GetCellState(UUID cellId) const;
        uint32_t GetLoadedCellCount() const;
        uint32_t GetLoadingCellCount() const;

        void RegisterTestCellScene(AssetHandle handle, const Ref<Scene> &scene);

    private:
        struct CellRuntime
        {
            WorldCellDescriptor desc;
            WorldCellState state = WorldCellState::Unloaded;
            Ref<Scene> pendingScene;
            bool forceLoaded = false;
        };

        float ComputeDistanceXZ(const WorldCellDescriptor &cell, const glm::vec3 &origin) const;
        void BeginCellLoad(CellRuntime &cell);
        bool TryMountCell(CellRuntime &cell);

        Ref<WorldAsset> m_WorldAsset;
        Ref<Scene> m_TargetScene;
        Project *m_Project = nullptr;
        WorldPartitionConfig m_Config{};

        std::vector<CellRuntime> m_Cells;
        std::unordered_map<UUID, size_t> m_CellIndexById;
        std::unordered_map<AssetHandle, Ref<Scene>> m_TestCellScenes;
    };
}

#endif
