// Copyright (c) 2026 Evangelion Manuhutu
#include "ignite_pch.hpp"
#include "terrain_editor.hpp"
#include "ignite/scene/scene.hpp"
#include "ignite/scene/entity.hpp"
#include "ignite/scene/component.hpp"

#include <algorithm>
#include <cmath>

namespace ignite
{
    namespace
    {
        uint64_t MakeTileKey(uint32_t tx, uint32_t tz)
        {
            return (static_cast<uint64_t>(tz) << 32) | static_cast<uint64_t>(tx);
        }

        void RefreshTerrainCollider(Scene *scene, UUID entityUUID)
        {
            if (!scene || !scene->registry)
                return;

            auto it = scene->entities.find(entityUUID);
            if (it == scene->entities.end())
                return;

            const entt::entity e = it->second;
            if (!scene->registry->valid(e) || !scene->registry->any_of<TerrainComponent>(e))
                return;

            auto &tc = scene->registry->get<TerrainComponent>(e);
            tc.collider.reset();
            tc.dirty = true;
            if (scene->registry->any_of<HeightFieldColliderComponent>(e) && tc.data)
            {
                auto &hf = scene->registry->get<HeightFieldColliderComponent>(e);
                hf.sampleCount = tc.data->resolution;
                hf.heights = tc.data->heightmap;
                hf.dirty = true;
            }
        }
    }

    TerrainStrokeCommand::TerrainStrokeCommand(
        std::string name,
        Ref<TerrainData> data,
        Scene *scene,
        UUID entityUUID,
        std::vector<TerrainTileDiff> tileDiffs,
        bool hasSparseDiff,
        std::vector<FoliageSparseInstance> beforeSparse,
        std::vector<FoliageSparseInstance> afterSparse)
        : m_Name(std::move(name))
        , m_Data(std::move(data))
        , m_Scene(scene)
        , m_EntityUUID(entityUUID)
        , m_TileDiffs(std::move(tileDiffs))
        , m_HasSparseDiff(hasSparseDiff)
        , m_BeforeSparse(std::move(beforeSparse))
        , m_AfterSparse(std::move(afterSparse))
    {
    }

    void TerrainStrokeCommand::ApplyTiles(bool useAfter)
    {
        if (!m_Data)
            return;

        const uint32_t ts = std::max(1u, m_Data->tileSize);
        const uint32_t res = m_Data->resolution;
        const uint32_t splatRes = m_Data->splatResolution > 0 ? m_Data->splatResolution : res;

        for (const auto &diff : m_TileDiffs)
        {
            const uint32_t startX = diff.tileX * ts;
            const uint32_t startZ = diff.tileZ * ts;
            const uint32_t endX = std::min(startX + diff.width, res) - 1u;
            const uint32_t endZ = std::min(startZ + diff.height, res) - 1u;

            if (diff.hasHeights && res > 0)
            {
                const auto &src = useAfter ? diff.afterHeights : diff.beforeHeights;
                for (uint32_t lz = 0; lz < diff.height && (startZ + lz) < res; ++lz)
                {
                    for (uint32_t lx = 0; lx < diff.width && (startX + lx) < res; ++lx)
                    {
                        m_Data->heightmap[static_cast<size_t>(startZ + lz) * res + (startX + lx)] =
                            src[static_cast<size_t>(lz) * diff.width + lx];
                    }
                }
                m_Data->MarkHeightDirty(startX, startZ, endX, endZ);
            }

            if (diff.hasSplat && splatRes > 0 && !m_Data->splatMap0.empty() && !m_Data->splatMap1.empty())
            {
                const auto &src0 = useAfter ? diff.afterSplat0 : diff.beforeSplat0;
                const auto &src1 = useAfter ? diff.afterSplat1 : diff.beforeSplat1;
                for (uint32_t lz = 0; lz < diff.height && (startZ + lz) < splatRes; ++lz)
                {
                    for (uint32_t lx = 0; lx < diff.width && (startX + lx) < splatRes; ++lx)
                    {
                        const size_t dstIdx = (static_cast<size_t>(startZ + lz) * splatRes + (startX + lx)) * 4u;
                        const size_t srcIdx = (static_cast<size_t>(lz) * diff.width + lx) * 4u;
                        for (size_t c = 0; c < 4u; ++c)
                        {
                            m_Data->splatMap0[dstIdx + c] = src0[srcIdx + c];
                            m_Data->splatMap1[dstIdx + c] = src1[srcIdx + c];
                        }
                    }
                }
                m_Data->MarkSplatDirty(startX, startZ, std::min(startX + diff.width - 1u, splatRes - 1u),
                                       std::min(startZ + diff.height - 1u, splatRes - 1u));
            }

            if (diff.hasFoliage && splatRes > 0 && !m_Data->foliageMask.empty())
            {
                const auto &src = useAfter ? diff.afterFoliage : diff.beforeFoliage;
                for (uint32_t lz = 0; lz < diff.height && (startZ + lz) < splatRes; ++lz)
                {
                    for (uint32_t lx = 0; lx < diff.width && (startX + lx) < splatRes; ++lx)
                    {
                        m_Data->foliageMask[static_cast<size_t>(startZ + lz) * splatRes + (startX + lx)] =
                            src[static_cast<size_t>(lz) * diff.width + lx];
                    }
                }
                m_Data->MarkFoliageDirty(startX, startZ, std::min(startX + diff.width - 1u, splatRes - 1u),
                                         std::min(startZ + diff.height - 1u, splatRes - 1u));
            }

            if (diff.hasHoles && res > 0)
            {
                if (m_Data->holeMask.size() != static_cast<size_t>(res) * res)
                    m_Data->holeMask.assign(static_cast<size_t>(res) * res, 0u);
                const auto &src = useAfter ? diff.afterHoles : diff.beforeHoles;
                for (uint32_t lz = 0; lz < diff.height && (startZ + lz) < res; ++lz)
                {
                    for (uint32_t lx = 0; lx < diff.width && (startX + lx) < res; ++lx)
                    {
                        m_Data->holeMask[static_cast<size_t>(startZ + lz) * res + (startX + lx)] =
                            src[static_cast<size_t>(lz) * diff.width + lx];
                    }
                }
                m_Data->MarkHeightDirty(startX, startZ, endX, endZ);
            }
        }

        if (m_HasSparseDiff)
        {
            m_Data->sparseFoliage = useAfter ? m_AfterSparse : m_BeforeSparse;
        }

        m_Data->dirty = true;
        RefreshTerrainCollider(m_Scene, m_EntityUUID);
    }

    void TerrainStrokeCommand::Execute()
    {
        ApplyTiles(true);
    }

    void TerrainStrokeCommand::Undo()
    {
        ApplyTiles(false);
    }

    size_t TerrainStrokeCommand::GetMemoryUsage() const
    {
        size_t total = sizeof(*this) + m_Name.capacity();
        for (const auto &d : m_TileDiffs)
        {
            total += d.beforeHeights.size() * sizeof(float) * 2u;
            total += (d.beforeSplat0.size() + d.beforeSplat1.size()) * 2u;
            total += d.beforeFoliage.size() * 2u;
            total += d.beforeHoles.size() * 2u;
        }
        total += (m_BeforeSparse.size() + m_AfterSparse.size()) * sizeof(FoliageSparseInstance);
        return total;
    }

    void TerrainEditor::SetToolMode(TerrainToolMode mode)
    {
        toolMode = mode;
        if (mode == TerrainToolMode::Sculpt)
        {
            if (brush.mode == BrushMode::Paint || brush.mode == BrushMode::Erase)
                brush.mode = BrushMode::Raise;
        }
        else if (mode == TerrainToolMode::Paint || mode == TerrainToolMode::Foliage)
        {
            if (brush.mode != BrushMode::Paint && brush.mode != BrushMode::Erase)
                brush.mode = BrushMode::Paint;
        }
    }

    void TerrainEditor::AdjustRadius(float delta)
    {
        brush.radius = std::clamp(brush.radius + delta, 0.5f, 500.0f);
    }

    bool TerrainEditor::UpdateHover(const Ray &worldRay, const TerrainComponent &comp, const glm::mat4 &worldTransform)
    {
        hasHoverHit = false;
        if (!comp.data || comp.data->resolution < 2)
            return false;

        const glm::mat4 invWorld = glm::inverse(worldTransform);
        Ray localRay;
        localRay.origin = glm::vec3(invWorld * glm::vec4(worldRay.origin, 1.0f));
        localRay.direction = glm::normalize(glm::vec3(invWorld * glm::vec4(worldRay.direction, 0.0f)));

        RaycastHit hit;
        if (comp.data->RaycastHeightfield(localRay, 5000.0f, hit))
        {
            hasHoverHit = true;
            hoverLocalXZ = glm::vec2(hit.hitPoint.x, hit.hitPoint.z);
            hoverWorldPos = glm::vec3(worldTransform * glm::vec4(hit.hitPoint, 1.0f));
            hoverWorldNormal = glm::normalize(glm::mat3(glm::transpose(invWorld)) * hit.hitNormal);
            return true;
        }
        return false;
    }

    void TerrainEditor::CaptureTilesInRadius(const TerrainData &data, glm::vec2 localXZ, float radius)
    {
        const uint32_t res = std::max(2u, data.resolution);
        const uint32_t splatRes = data.splatResolution > 0 ? data.splatResolution : res;
        const uint32_t ts = std::max(1u, data.tileSize);
        const float halfSize = data.worldSize * 0.5f;
        const float cellSize = data.worldSize / static_cast<float>(res - 1u);

        const int minX = std::max(0, static_cast<int>(std::floor(((localXZ.x - radius) + halfSize) / cellSize)));
        const int maxX = std::min(static_cast<int>(res - 1u), static_cast<int>(std::ceil(((localXZ.x + radius) + halfSize) / cellSize)));
        const int minZ = std::max(0, static_cast<int>(std::floor(((localXZ.y - radius) + halfSize) / cellSize)));
        const int maxZ = std::min(static_cast<int>(res - 1u), static_cast<int>(std::ceil(((localXZ.y + radius) + halfSize) / cellSize)));
        if (minX > maxX || minZ > maxZ)
            return;

        const uint32_t tx0 = static_cast<uint32_t>(minX) / ts;
        const uint32_t tx1 = static_cast<uint32_t>(maxX) / ts;
        const uint32_t tz0 = static_cast<uint32_t>(minZ) / ts;
        const uint32_t tz1 = static_cast<uint32_t>(maxZ) / ts;

        for (uint32_t tz = tz0; tz <= tz1; ++tz)
        {
            for (uint32_t tx = tx0; tx <= tx1; ++tx)
            {
                const uint64_t key = MakeTileKey(tx, tz);
                if (m_ActiveTileSnapshots.find(key) != m_ActiveTileSnapshots.end())
                    continue;

                TerrainTileDiff diff;
                diff.tileX = tx;
                diff.tileZ = tz;
                const uint32_t startX = tx * ts;
                const uint32_t startZ = tz * ts;
                diff.width = std::min(ts, res - startX);
                diff.height = std::min(ts, res - startZ);

                if (toolMode == TerrainToolMode::Sculpt)
                {
                    diff.hasHeights = true;
                    diff.beforeHeights.resize(static_cast<size_t>(diff.width) * diff.height);
                    for (uint32_t lz = 0; lz < diff.height; ++lz)
                    {
                        for (uint32_t lx = 0; lx < diff.width; ++lx)
                        {
                            diff.beforeHeights[static_cast<size_t>(lz) * diff.width + lx] =
                                data.GetHeight(startX + lx, startZ + lz);
                        }
                    }
                }
                else if (toolMode == TerrainToolMode::Paint && !data.splatMap0.empty() && !data.splatMap1.empty())
                {
                    diff.hasSplat = true;
                    const uint32_t sW = std::min(ts, splatRes > startX ? splatRes - startX : 0u);
                    const uint32_t sH = std::min(ts, splatRes > startZ ? splatRes - startZ : 0u);
                    diff.width = sW;
                    diff.height = sH;
                    diff.beforeSplat0.resize(static_cast<size_t>(sW) * sH * 4u);
                    diff.beforeSplat1.resize(static_cast<size_t>(sW) * sH * 4u);
                    for (uint32_t lz = 0; lz < sH; ++lz)
                    {
                        for (uint32_t lx = 0; lx < sW; ++lx)
                        {
                            const size_t srcIdx = (static_cast<size_t>(startZ + lz) * splatRes + (startX + lx)) * 4u;
                            const size_t dstIdx = (static_cast<size_t>(lz) * sW + lx) * 4u;
                            for (size_t c = 0; c < 4u; ++c)
                            {
                                diff.beforeSplat0[dstIdx + c] = data.splatMap0[srcIdx + c];
                                diff.beforeSplat1[dstIdx + c] = data.splatMap1[srcIdx + c];
                            }
                        }
                    }
                }
                else if (toolMode == TerrainToolMode::Foliage && !paintSparseFoliage && !data.foliageMask.empty())
                {
                    diff.hasFoliage = true;
                    const uint32_t sW = std::min(ts, splatRes > startX ? splatRes - startX : 0u);
                    const uint32_t sH = std::min(ts, splatRes > startZ ? splatRes - startZ : 0u);
                    diff.width = sW;
                    diff.height = sH;
                    diff.beforeFoliage.resize(static_cast<size_t>(sW) * sH);
                    for (uint32_t lz = 0; lz < sH; ++lz)
                    {
                        for (uint32_t lx = 0; lx < sW; ++lx)
                        {
                            diff.beforeFoliage[static_cast<size_t>(lz) * sW + lx] =
                                data.GetFoliageMask(startX + lx, startZ + lz);
                        }
                    }
                }
                else if (toolMode == TerrainToolMode::Hole && res > 0)
                {
                    diff.hasHoles = true;
                    diff.beforeHoles.resize(static_cast<size_t>(diff.width) * diff.height, 0u);
                    for (uint32_t lz = 0; lz < diff.height; ++lz)
                    {
                        for (uint32_t lx = 0; lx < diff.width; ++lx)
                        {
                            diff.beforeHoles[static_cast<size_t>(lz) * diff.width + lx] =
                                data.IsHole(startX + lx, startZ + lz) ? 255u : 0u;
                        }
                    }
                }

                m_ActiveTileSnapshots.emplace(key, std::move(diff));
            }
        }
    }

    bool TerrainEditor::ApplyStamp(TerrainComponent &comp, glm::vec2 localXZ, float dt, bool invert)
    {
        if (!comp.data)
            return false;

        CaptureTilesInRadius(*comp.data, localXZ, brush.radius);

        if (toolMode == TerrainToolMode::Sculpt)
        {
            return TerrainBuilder::ApplySculptBrush(*comp.data, brush, localXZ, dt, m_FlattenTargetH, invert);
        }
        if (toolMode == TerrainToolMode::Paint)
        {
            return TerrainBuilder::ApplyPaintBrush(*comp.data, brush, localXZ, activePaintLayer, dt, invert);
        }
        if (toolMode == TerrainToolMode::Foliage)
        {
            if (paintSparseFoliage)
            {
                const float r2 = brush.radius * brush.radius;
                if (invert || brush.mode == BrushMode::Erase)
                {
                    auto &vec = comp.data->sparseFoliage;
                    const size_t prevSize = vec.size();
                    vec.erase(std::remove_if(vec.begin(), vec.end(), [&](const FoliageSparseInstance &inst)
                    {
                        const float dx = inst.localPos.x - localXZ.x;
                        const float dz = inst.localPos.z - localXZ.y;
                        return inst.typeIndex == activeFoliageType && (dx * dx + dz * dz) <= r2;
                    }), vec.end());
                    return vec.size() != prevSize;
                }
                else
                {
                    // Place sparse instance with minimum spacing check
                    const float minSpacing = std::max(1.0f, brush.radius * 0.35f);
                    const float minSp2 = minSpacing * minSpacing;
                    for (const auto &inst : comp.data->sparseFoliage)
                    {
                        if (inst.typeIndex != activeFoliageType) continue;
                        const float dx = inst.localPos.x - localXZ.x;
                        const float dz = inst.localPos.z - localXZ.y;
                        if (dx * dx + dz * dz < minSp2)
                            return false;
                    }
                    FoliageSparseInstance inst;
                    inst.localPos = glm::vec3(localXZ.x, comp.data->SampleHeight(localXZ.x, localXZ.y), localXZ.y);
                    inst.typeIndex = activeFoliageType;
                    inst.seed = static_cast<uint32_t>(comp.data->sparseFoliage.size() * 2654435761u + 17u);
                    inst.yaw = static_cast<float>(inst.seed % 360u) * 0.0174532925f;
                    inst.scale = 1.0f;
                    comp.data->sparseFoliage.push_back(inst);
                    comp.data->dirty = true;
                    return true;
                }
            }
            return TerrainBuilder::ApplyFoliageBrush(*comp.data, brush, localXZ, dt, invert);
        }
        if (toolMode == TerrainToolMode::Hole)
        {
            const bool fillRestore = invert || (brush.mode == BrushMode::Erase);
            return TerrainBuilder::ApplyHoleBrush(*comp.data, brush, localXZ, fillRestore);
        }

        return false;
    }

    void TerrainEditor::BeginStroke(TerrainComponent &comp, const glm::mat4 &worldTransform)
    {
        (void)worldTransform;
        if (!IsActive() || !hasHoverHit || !comp.data)
            return;

        m_IsStroking = true;
        m_StrokeData = comp.data;
        m_ActiveTileSnapshots.clear();
        m_LastStampLocalXZ = hoverLocalXZ;
        m_FlattenTargetH = (comp.data->maxHeight > 1e-5f)
            ? std::clamp(comp.data->SampleHeight(hoverLocalXZ.x, hoverLocalXZ.y) / comp.data->maxHeight, 0.0f, 1.0f)
            : 0.0f;

        m_CaptureSparse = (toolMode == TerrainToolMode::Foliage && paintSparseFoliage);
        if (m_CaptureSparse)
            m_BeforeSparse = comp.data->sparseFoliage;
        else
            m_BeforeSparse.clear();
    }

    bool TerrainEditor::ContinueStroke(TerrainComponent &comp, const glm::mat4 &worldTransform, float dt, bool invert)
    {
        (void)worldTransform;
        if (!m_IsStroking || !hasHoverHit || !comp.data)
            return false;

        const float spacing = std::max(0.25f, brush.radius * 0.25f);
        const glm::vec2 delta = hoverLocalXZ - m_LastStampLocalXZ;
        const float dist = glm::length(delta);

        bool anyModified = false;
        if (dist >= spacing)
        {
            const int steps = std::min(16, static_cast<int>(std::floor(dist / spacing)));
            const glm::vec2 dir = delta / dist;
            for (int s = 1; s <= steps; ++s)
            {
                const glm::vec2 stampPos = m_LastStampLocalXZ + dir * (spacing * static_cast<float>(s));
                if (ApplyStamp(comp, stampPos, dt, invert))
                    anyModified = true;
            }
            m_LastStampLocalXZ = m_LastStampLocalXZ + dir * (spacing * static_cast<float>(steps));
        }
        else
        {
            if (ApplyStamp(comp, hoverLocalXZ, dt, invert))
                anyModified = true;
        }

        return anyModified;
    }

    void TerrainEditor::EndStroke(Scene *scene, UUID entityUUID, TerrainComponent &comp)
    {
        if (!m_IsStroking)
            return;

        m_IsStroking = false;
        if (!m_StrokeData)
        {
            m_ActiveTileSnapshots.clear();
            return;
        }

        const uint32_t ts = std::max(1u, m_StrokeData->tileSize);
        const uint32_t res = m_StrokeData->resolution;
        const uint32_t splatRes = m_StrokeData->splatResolution > 0 ? m_StrokeData->splatResolution : res;

        std::vector<TerrainTileDiff> diffs;
        diffs.reserve(m_ActiveTileSnapshots.size());

        for (auto &[key, diff] : m_ActiveTileSnapshots)
        {
            (void)key;
            const uint32_t startX = diff.tileX * ts;
            const uint32_t startZ = diff.tileZ * ts;

            if (diff.hasHeights)
            {
                diff.afterHeights.resize(diff.beforeHeights.size());
                for (uint32_t lz = 0; lz < diff.height; ++lz)
                {
                    for (uint32_t lx = 0; lx < diff.width; ++lx)
                    {
                        diff.afterHeights[static_cast<size_t>(lz) * diff.width + lx] =
                            m_StrokeData->GetHeight(startX + lx, startZ + lz);
                    }
                }
            }
            if (diff.hasSplat && !m_StrokeData->splatMap0.empty() && !m_StrokeData->splatMap1.empty())
            {
                diff.afterSplat0.resize(diff.beforeSplat0.size());
                diff.afterSplat1.resize(diff.beforeSplat1.size());
                for (uint32_t lz = 0; lz < diff.height; ++lz)
                {
                    for (uint32_t lx = 0; lx < diff.width; ++lx)
                    {
                        const size_t srcIdx = (static_cast<size_t>(startZ + lz) * splatRes + (startX + lx)) * 4u;
                        const size_t dstIdx = (static_cast<size_t>(lz) * diff.width + lx) * 4u;
                        for (size_t c = 0; c < 4u; ++c)
                        {
                            diff.afterSplat0[dstIdx + c] = m_StrokeData->splatMap0[srcIdx + c];
                            diff.afterSplat1[dstIdx + c] = m_StrokeData->splatMap1[srcIdx + c];
                        }
                    }
                }
            }
            if (diff.hasFoliage && !m_StrokeData->foliageMask.empty())
            {
                diff.afterFoliage.resize(diff.beforeFoliage.size());
                for (uint32_t lz = 0; lz < diff.height; ++lz)
                {
                    for (uint32_t lx = 0; lx < diff.width; ++lx)
                    {
                        diff.afterFoliage[static_cast<size_t>(lz) * diff.width + lx] =
                            m_StrokeData->GetFoliageMask(startX + lx, startZ + lz);
                    }
                }
            }
            if (diff.hasHoles)
            {
                diff.afterHoles.resize(diff.beforeHoles.size(), 0u);
                for (uint32_t lz = 0; lz < diff.height; ++lz)
                {
                    for (uint32_t lx = 0; lx < diff.width; ++lx)
                    {
                        diff.afterHoles[static_cast<size_t>(lz) * diff.width + lx] =
                            m_StrokeData->IsHole(startX + lx, startZ + lz) ? 255u : 0u;
                    }
                }
            }

            diffs.push_back(std::move(diff));
        }

        const bool sparseChanged = m_CaptureSparse && (m_BeforeSparse.size() != m_StrokeData->sparseFoliage.size());
        if (!diffs.empty() || sparseChanged)
        {
            std::string cmdName = "Terrain Sculpt Stroke";
            if (toolMode == TerrainToolMode::Paint) cmdName = "Terrain Paint Stroke";
            else if (toolMode == TerrainToolMode::Foliage) cmdName = "Terrain Foliage Stroke";
            else if (toolMode == TerrainToolMode::Hole) cmdName = "Terrain Hole Stroke";

            CommandManager::AddCommand(CreateScope<TerrainStrokeCommand>(
                cmdName,
                m_StrokeData,
                scene,
                entityUUID,
                std::move(diffs),
                sparseChanged,
                std::move(m_BeforeSparse),
                sparseChanged ? m_StrokeData->sparseFoliage : std::vector<FoliageSparseInstance>{}));
        }

        // Deferred Jolt collider rebuild on stroke completion
        comp.collider.reset();
        comp.dirty = true;
        if (scene && scene->registry)
        {
            RefreshTerrainCollider(scene, entityUUID);
        }

        m_ActiveTileSnapshots.clear();
        m_BeforeSparse.clear();
        m_StrokeData.reset();
    }

    TerrainBrushPreview TerrainEditor::GetBrushPreview(const TerrainComponent &comp, const glm::mat4 &worldTransform) const
    {
        TerrainBrushPreview preview;
        preview.active = IsActive() && hasHoverHit && comp.data != nullptr;
        preview.worldPos = hoverWorldPos;
        preview.worldNormal = hoverWorldNormal;
        preview.radius = brush.radius;
        preview.fallOff = brush.fallOff;
        preview.mode = toolMode;
        preview.terrainData = comp.data.get();
        preview.worldTransform = worldTransform;
        return preview;
    }
}
