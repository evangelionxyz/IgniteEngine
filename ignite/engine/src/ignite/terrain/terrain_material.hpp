// Copyright (c) 2026 Evangelion Manuhutu
#pragma once
#ifndef IGN_TERRAIN_MATERIAL_HPP
#define IGN_TERRAIN_MATERIAL_HPP

#include "ignite/core/base.hpp"
#include "ignite/terrain/terrain.hpp"
#include "ignite/graphics/buffers/constant_buffer.hpp"
#include "ignite/graphics/binding_set.hpp"
#include "ignite/graphics/texture.hpp"

#include <glm/glm.hpp>

namespace ignite
{
    class TerrainComponent;

    struct alignas(16) TerrainLayer_GPUData
    {
        glm::vec4 tint = glm::vec4(1.0f);
        glm::vec4 uvScaleTriplanarContrastWeight = glm::vec4(10.0f, 0.65f, 0.2f, 0.0f);
        glm::vec4 slopeParams = glm::vec4(0.0f, 90.0f, 8.0f, 0.0f);
        glm::vec4 heightParams = glm::vec4(0.0f, 1.0f, 0.05f, 0.15f);
        glm::ivec4 textureIndices = glm::ivec4(-1, -1, -1, 0);
    };

    struct alignas(16) TerrainMaterial_GPUData
    {
        glm::vec4 terrainParams = glm::vec4(100.0f, 50.0f, 64.0f, 1.0f); // worldSize, maxHeight, resolution, autoRuleBlend
        glm::vec4 extraParams = glm::vec4(250.0f, 2.0f, 0.0f, 0.0f);    // macroFadeDist, skirtDepth, enableRVT, layerCount
        glm::ivec4 mapIndices = glm::ivec4(-1, -1, -1, -1);             // heightmapIdx, splat0Idx, splat1Idx, foliageMaskIdx
        glm::ivec4 rvtIndices = glm::ivec4(-1, -1, -1, 8);              // rvtAlbedoIdx, rvtNormalIdx, rvtPageTableIdx, rvtAtlasPagesPerSide
        TerrainLayer_GPUData layers[kMaxTerrainLayers];
    };

    class IGN_API TerrainMaterialUtils
    {
    public:
        static void PackTerrainMaterialGPU(
            const TerrainComponent &comp,
            TerrainMaterial_GPUData &outData,
            int32_t rvtAlbedoIdx = -1,
            int32_t rvtNormalIdx = -1,
            int32_t rvtPageTableIdx = -1,
            int32_t rvtPagesPerSide = 8);

        static void EvaluateLayerWeightsCPU(
            const TerrainData &data,
            float worldX,
            float worldZ,
            float autoRuleBlend,
            float outWeights[kMaxTerrainLayers]);

        static uint32_t GetDominantLayerCPU(
            const TerrainData &data,
            float worldX,
            float worldZ,
            float autoRuleBlend = 1.0f);

        static bool EnsureTerrainBindingSet(
            TerrainComponent &comp,
            nri::PipelineLayout *pipelineLayout,
            const Ref<Texture> &envMap,
            const Ref<Texture> &shadowMap,
            nri::Descriptor *defaultSampler,
            nri::Descriptor *shadowSampler);
    };
}

#endif
