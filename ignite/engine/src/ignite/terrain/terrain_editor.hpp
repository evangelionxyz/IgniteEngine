// Copyright (c) 2026 Evangelion Manuhutu
#pragma once
#ifndef IGN_TERRAIN_EDITOR_HPP
#define IGN_TERRAIN_EDITOR_HPP

#include "ignite/core/base.hpp"
#include "ignite/core/command.hpp"
#include "ignite/core/uuid.hpp"
#include "ignite/terrain/terrain.hpp"
#include "ignite/terrain/terrain_builder.hpp"

#include <glm/glm.hpp>
#include <unordered_map>
#include <vector>

namespace ignite
{
    class Scene;
    class Entity;
    class TerrainComponent;

    enum class TerrainToolMode : uint32_t
    {
        None = 0,
        Sculpt,
        Paint,
        Foliage,
        Hole
    };

    struct TerrainBrushPreview
    {
        bool active = false;
        glm::vec3 worldPos = glm::vec3(0.0f);
        glm::vec3 worldNormal = glm::vec3(0.0f, 1.0f, 0.0f);
        float radius = 10.0f;
        float fallOff = 0.5f;
        TerrainToolMode mode = TerrainToolMode::None;
        const TerrainData *terrainData = nullptr;
        glm::mat4 worldTransform = glm::mat4(1.0f);
    };

    struct TerrainTileDiff
    {
        uint32_t tileX = 0;
        uint32_t tileZ = 0;
        uint32_t width = 0;
        uint32_t height = 0;
        bool hasHeights = false;
        bool hasSplat = false;
        bool hasFoliage = false;
        bool hasHoles = false;

        std::vector<float> beforeHeights;
        std::vector<float> afterHeights;
        std::vector<uint8_t> beforeSplat0;
        std::vector<uint8_t> afterSplat0;
        std::vector<uint8_t> beforeSplat1;
        std::vector<uint8_t> afterSplat1;
        std::vector<uint8_t> beforeFoliage;
        std::vector<uint8_t> afterFoliage;
        std::vector<uint8_t> beforeHoles;
        std::vector<uint8_t> afterHoles;
    };

    class IGN_API TerrainStrokeCommand final : public ICommand
    {
    public:
        TerrainStrokeCommand(
            std::string name,
            Ref<TerrainData> data,
            Scene *scene,
            UUID entityUUID,
            std::vector<TerrainTileDiff> tileDiffs,
            bool hasSparseDiff = false,
            std::vector<FoliageSparseInstance> beforeSparse = {},
            std::vector<FoliageSparseInstance> afterSparse = {});

        void Execute() override;
        void Undo() override;
        std::string GetName() const override { return m_Name; }
        size_t GetMemoryUsage() const override;

    private:
        void ApplyTiles(bool useAfter);

        std::string m_Name;
        Ref<TerrainData> m_Data;
        Scene *m_Scene = nullptr;
        UUID m_EntityUUID;
        std::vector<TerrainTileDiff> m_TileDiffs;
        bool m_HasSparseDiff = false;
        std::vector<FoliageSparseInstance> m_BeforeSparse;
        std::vector<FoliageSparseInstance> m_AfterSparse;
    };

    class IGN_API TerrainEditor
    {
    public:
        TerrainToolMode toolMode = TerrainToolMode::None;
        TerrainBrush brush;
        uint32_t activePaintLayer = 0;
        uint32_t activeFoliageType = 0;
        bool paintSparseFoliage = false;

        bool hasHoverHit = false;
        glm::vec3 hoverWorldPos = glm::vec3(0.0f);
        glm::vec3 hoverWorldNormal = glm::vec3(0.0f, 1.0f, 0.0f);
        glm::vec2 hoverLocalXZ = glm::vec2(0.0f);

        bool IsActive() const { return toolMode != TerrainToolMode::None; }
        bool IsStroking() const { return m_IsStroking; }

        void SetToolMode(TerrainToolMode mode);
        void AdjustRadius(float delta);

        bool UpdateHover(const Ray &worldRay, const TerrainComponent &comp, const glm::mat4 &worldTransform);
        void BeginStroke(TerrainComponent &comp, const glm::mat4 &worldTransform);
        bool ContinueStroke(TerrainComponent &comp, const glm::mat4 &worldTransform, float dt, bool invert);
        void EndStroke(Scene *scene, UUID entityUUID, TerrainComponent &comp);

        TerrainBrushPreview GetBrushPreview(const TerrainComponent &comp, const glm::mat4 &worldTransform) const;

    private:
        void CaptureTilesInRadius(const TerrainData &data, glm::vec2 localXZ, float radius);
        bool ApplyStamp(TerrainComponent &comp, glm::vec2 localXZ, float dt, bool invert);

        bool m_IsStroking = false;
        float m_FlattenTargetH = 0.0f;
        glm::vec2 m_LastStampLocalXZ = glm::vec2(0.0f);
        Ref<TerrainData> m_StrokeData;
        std::unordered_map<uint64_t, TerrainTileDiff> m_ActiveTileSnapshots;
        bool m_CaptureSparse = false;
        std::vector<FoliageSparseInstance> m_BeforeSparse;
    };
}

#endif
