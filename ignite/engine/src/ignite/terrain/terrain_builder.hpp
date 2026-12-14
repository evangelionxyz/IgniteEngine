// Copyright (c) 2026 Evangelion Manuhutu
#pragma once
#ifndef IGN_TERRAIN_BUILDER_HPP
#define IGN_TERRAIN_BUILDER_HPP

#include "ignite/core/base.hpp"
#include "terrain.hpp"

#include <glm/glm.hpp>
#include <vector>

namespace ignite
{
    class TerrainComponent;

    class IGN_API TerrainBuilder
    {
    public:
        void ApplyBrush();
        void Raise();
        void Flatten();
        void Smooth();
        void Paint();

        void Generate();
        static void GenerateProcedural(TerrainData &data, float frequency = 0.2f, int seed = 1337);
        static void GenerateProcedural(TerrainComponent &comp, float frequency = 0.2f, int seed = 1337);

        static float EvaluateBrushWeight(
            glm::vec2 localOffset,
            float radius,
            float fallOff,
            BrushShape shape,
            const std::vector<uint8_t> *alphaData = nullptr,
            uint32_t alphaW = 0,
            uint32_t alphaH = 0,
            int noiseSeed = 1337);

        static bool ApplySculptBrush(
            TerrainData &data,
            const TerrainBrush &brush,
            glm::vec2 localXZ,
            float dt,
            float flattenTargetH,
            bool invert = false,
            const std::vector<uint8_t> *alphaData = nullptr,
            uint32_t alphaW = 0,
            uint32_t alphaH = 0);

        static bool ApplyPaintBrush(
            TerrainData &data,
            const TerrainBrush &brush,
            glm::vec2 localXZ,
            uint32_t layerIndex,
            float dt,
            bool erase = false,
            const std::vector<uint8_t> *alphaData = nullptr,
            uint32_t alphaW = 0,
            uint32_t alphaH = 0);

        static bool ApplyFoliageBrush(
            TerrainData &data,
            const TerrainBrush &brush,
            glm::vec2 localXZ,
            float dt,
            bool erase = false,
            const std::vector<uint8_t> *alphaData = nullptr,
            uint32_t alphaW = 0,
            uint32_t alphaH = 0);

        static bool ApplyHoleBrush(
            TerrainData &data,
            const TerrainBrush &brush,
            glm::vec2 localXZ,
            bool fillRestore = false,
            const std::vector<uint8_t> *alphaData = nullptr,
            uint32_t alphaW = 0,
            uint32_t alphaH = 0);

        static void BakeAutoRulesToSplat(TerrainData &data);

        enum class BrushPreset
        {
            Mountain = 0,
            Plateau,
            Canyon,
            Riverbed,
            Eroded
        };

        static TerrainBrush GetBrushPreset(BrushPreset preset);
    };
}

#endif
