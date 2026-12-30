// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"
#include "world_partition.hpp"

#include "ignite/asset/asset_manager.hpp"
#include "ignite/project/project.hpp"
#include "ignite/scene/scene.hpp"
#include "ignite/scene/component.hpp"
#include "ignite/terrain/terrain_tile_streamer.hpp"

#include <algorithm>
#include <cmath>

namespace ignite
{
    WorldPartition::~WorldPartition()
    {
        Shutdown();
    }

    void WorldPartition::Initialize(const Ref<WorldAsset> &world, const Ref<Scene> &targetScene, Project *project, const WorldPartitionConfig &config)
    {
        Shutdown();
        m_WorldAsset = world;
        m_TargetScene = targetScene;
        m_Project = project;
        m_Config = config;

        if (m_Config.unloadingRadius < m_Config.loadingRadius)
            m_Config.unloadingRadius = m_Config.loadingRadius;

        if (!m_WorldAsset)
            return;

        m_Cells.reserve(m_WorldAsset->cells.size());
        for (size_t i = 0; i < m_WorldAsset->cells.size(); ++i)
        {
            CellRuntime rt;
            rt.desc = m_WorldAsset->cells[i];
            rt.state = WorldCellState::Unloaded;
            m_CellIndexById[rt.desc.id] = i;
            m_Cells.push_back(std::move(rt));
        }
    }

    void WorldPartition::Shutdown()
    {
        if (m_TargetScene)
        {
            for (const auto &cell : m_Cells)
            {
                if (cell.state == WorldCellState::Loaded)
                {
                    m_TargetScene->UnloadSubScene(cell.desc.id);
                }
            }
        }
        m_Cells.clear();
        m_CellIndexById.clear();
        m_TestCellScenes.clear();
        m_WorldAsset.reset();
        m_TargetScene.reset();
        m_Project = nullptr;
    }

    float WorldPartition::ComputeDistanceXZ(const WorldCellDescriptor &cell, const glm::vec3 &origin) const
    {
        if (!m_WorldAsset)
            return 1e9f;

        const auto [bMin, bMax] = m_WorldAsset->GetCellBoundsXZ(cell);
        const float cx = std::clamp(origin.x, bMin.x, bMax.x);
        const float cz = std::clamp(origin.z, bMin.y, bMax.y);
        const float dx = origin.x - cx;
        const float dz = origin.z - cz;
        return std::sqrt(dx * dx + dz * dz);
    }

    void WorldPartition::BeginCellLoad(CellRuntime &cell)
    {
        if (cell.state != WorldCellState::Unloaded)
            return;

        if (auto it = m_TestCellScenes.find(cell.desc.payloadHandle); it != m_TestCellScenes.end())
        {
            cell.pendingScene = it->second;
            cell.state = WorldCellState::Loading;
            return;
        }

        AssetManager *am = AssetManager::GetInstance();
        if (am && cell.desc.payloadHandle != AssetHandle(0))
        {
            cell.pendingScene = am->GetAsset<Scene>(cell.desc.payloadHandle);
            if (cell.pendingScene)
                cell.pendingScene->PreloadReferencedAssets();
            cell.state = WorldCellState::Loading;
        }
    }

    bool WorldPartition::TryMountCell(CellRuntime &cell)
    {
        if (!m_TargetScene || !cell.pendingScene)
            return false;

        if (m_TestCellScenes.find(cell.desc.payloadHandle) == m_TestCellScenes.end() && !cell.pendingScene->IsReadyToPlay())
            return false;

        m_TargetScene->MergeSubScene(cell.pendingScene, cell.desc.id);
        cell.pendingScene.reset();
        cell.state = WorldCellState::Loaded;
        return true;
    }

    void WorldPartition::Update(const glm::vec3 &streamingOrigin)
    {
        if (!m_WorldAsset || !m_TargetScene)
            return;

        struct LoadRequest
        {
            size_t index = 0;
            float distance = 0.0f;
            int32_t priority = 0;
            bool alwaysLoaded = false;
        };
        std::vector<LoadRequest> toLoad;

        // 1. Evaluate unload / keep-loaded / load candidates
        for (size_t i = 0; i < m_Cells.size(); ++i)
        {
            auto &cell = m_Cells[i];
            const float dist = ComputeDistanceXZ(cell.desc, streamingOrigin);
            const bool wantLoaded = cell.forceLoaded || cell.desc.alwaysLoaded || (dist <= m_Config.loadingRadius);
            const bool wantUnloaded = !cell.forceLoaded && !cell.desc.alwaysLoaded && (dist > m_Config.unloadingRadius);

            if (cell.state == WorldCellState::Loaded)
            {
                if (wantUnloaded)
                {
                    cell.state = WorldCellState::Unloading;
                    m_TargetScene->UnloadSubScene(cell.desc.id);
                    cell.state = WorldCellState::Unloaded;
                }
            }
            else if (cell.state == WorldCellState::Loading)
            {
                if (wantUnloaded)
                {
                    cell.pendingScene.reset();
                    cell.state = WorldCellState::Unloaded;
                }
            }
            else if (cell.state == WorldCellState::Unloaded)
            {
                if (wantLoaded)
                {
                    toLoad.push_back({ i, dist, cell.desc.priority, cell.desc.alwaysLoaded });
                }
            }
        }

        // 2. Start async loads prioritized by alwaysLoaded, priority, and distance
        std::sort(toLoad.begin(), toLoad.end(), [](const LoadRequest &a, const LoadRequest &b)
        {
            if (a.alwaysLoaded != b.alwaysLoaded)
                return a.alwaysLoaded > b.alwaysLoaded;
            if (a.priority != b.priority)
                return a.priority > b.priority;
            return a.distance < b.distance;
        });

        uint32_t loadsStarted = 0;
        for (const LoadRequest &req : toLoad)
        {
            if (loadsStarted >= m_Config.maxLoadsPerFrame)
                break;
            BeginCellLoad(m_Cells[req.index]);
            ++loadsStarted;
        }

        // 3. Mount ready loading cells up to maxMountsPerFrame
        uint32_t mountedThisFrame = 0;
        for (auto &cell : m_Cells)
        {
            if (mountedThisFrame >= m_Config.maxMountsPerFrame)
                break;
            if (cell.state == WorldCellState::Loading)
            {
                if (TryMountCell(cell))
                    ++mountedThisFrame;
            }
        }

        // 4. Evaluate StreamingVolumeComponent triggers
        if (m_TargetScene && m_TargetScene->registry)
        {
            auto volView = m_TargetScene->registry->view<TransformComponent, StreamingVolumeComponent>();
            for (entt::entity e : volView)
            {
                const auto &tr = volView.get<TransformComponent>(e);
                auto &sv = volView.get<StreamingVolumeComponent>(e);
                if (sv.targetCellId == UUID(0))
                    continue;
                const float dist = glm::length(streamingOrigin - tr.world.translation);
                const bool inside = dist <= std::max(0.1f, sv.triggerRadius);
                if (inside && !sv.runtimeInside)
                {
                    sv.runtimeInside = true;
                    if (sv.loadOnEnter)
                        ForceLoadCell(sv.targetCellId);
                }
                else if (!inside && sv.runtimeInside)
                {
                    sv.runtimeInside = false;
                    if (sv.unloadOnExit)
                        ForceUnloadCell(sv.targetCellId);
                }
            }
        }

        SyncTerrainStreaming(streamingOrigin);
    }

    void WorldPartition::SyncTerrainStreaming(const glm::vec3 &streamingOrigin)
    {
        if (!m_TargetScene || !m_TargetScene->registry)
            return;

        for (entt::entity e : m_TargetScene->registry->view<TerrainComponent>())
        {
            auto &tc = m_TargetScene->registry->get<TerrainComponent>(e);
            if (!tc.enableTileStreaming || !tc.data)
                continue;

            (void)streamingOrigin;
        }
    }

    bool WorldPartition::ForceLoadCell(UUID cellId)
    {
        auto it = m_CellIndexById.find(cellId);
        if (it == m_CellIndexById.end())
            return false;

        CellRuntime &cell = m_Cells[it->second];
        cell.forceLoaded = true;
        if (cell.state == WorldCellState::Unloaded)
            BeginCellLoad(cell);
        if (cell.state == WorldCellState::Loading)
            TryMountCell(cell);
        return cell.state == WorldCellState::Loaded || cell.state == WorldCellState::Loading;
    }

    bool WorldPartition::ForceUnloadCell(UUID cellId)
    {
        auto it = m_CellIndexById.find(cellId);
        if (it == m_CellIndexById.end())
            return false;

        CellRuntime &cell = m_Cells[it->second];
        cell.forceLoaded = false;
        cell.pendingScene.reset();
        if (cell.state == WorldCellState::Loaded && m_TargetScene)
            m_TargetScene->UnloadSubScene(cell.desc.id);
        cell.state = WorldCellState::Unloaded;
        return true;
    }

    WorldCellState WorldPartition::GetCellState(UUID cellId) const
    {
        auto it = m_CellIndexById.find(cellId);
        if (it == m_CellIndexById.end())
            return WorldCellState::Unloaded;
        return m_Cells[it->second].state;
    }

    uint32_t WorldPartition::GetLoadedCellCount() const
    {
        uint32_t count = 0;
        for (const auto &cell : m_Cells)
        {
            if (cell.state == WorldCellState::Loaded)
                ++count;
        }
        return count;
    }

    uint32_t WorldPartition::GetLoadingCellCount() const
    {
        uint32_t count = 0;
        for (const auto &cell : m_Cells)
        {
            if (cell.state == WorldCellState::Loading)
                ++count;
        }
        return count;
    }

    void WorldPartition::RegisterTestCellScene(AssetHandle handle, const Ref<Scene> &scene)
    {
        m_TestCellScenes[handle] = scene;
    }
}
