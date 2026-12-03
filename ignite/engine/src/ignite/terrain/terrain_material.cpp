// Copyright (c) 2026 Evangelion Manuhutu
#include "ignite_pch.hpp"
#include "terrain_material.hpp"
#include "ignite/scene/component.hpp"
#include "ignite/asset/asset_manager.hpp"
#include "ignite/graphics/renderer.hpp"

#include <algorithm>
#include <cmath>

namespace ignite
{
    namespace
    {
        float SmoothStep01(float edge0, float edge1, float x)
        {
            if (std::abs(edge1 - edge0) < 1e-6f)
                return x >= edge1 ? 1.0f : 0.0f;
            const float t = std::clamp((x - edge0) / (edge1 - edge0), 0.0f, 1.0f);
            return t * t * (3.0f - 2.0f * t);
        }

        float Hash2D(float x, float z, int seed)
        {
            const float d = x * 127.1f + z * 311.7f + static_cast<float>(seed) * 19.19f;
            const float s = std::sin(d) * 43758.5453123f;
            return s - std::floor(s);
        }

        float ValueNoise2D(float x, float z, int seed)
        {
            const float ix = std::floor(x);
            const float iz = std::floor(z);
            const float fx = x - ix;
            const float fz = z - iz;
            const float ux = fx * fx * (3.0f - 2.0f * fx);
            const float uz = fz * fz * (3.0f - 2.0f * fz);

            const float a = Hash2D(ix, iz, seed);
            const float b = Hash2D(ix + 1.0f, iz, seed);
            const float c = Hash2D(ix, iz + 1.0f, seed);
            const float d = Hash2D(ix + 1.0f, iz + 1.0f, seed);

            return glm::mix(glm::mix(a, b, ux), glm::mix(c, d, ux), uz);
        }

        int32_t ResolveTextureBindless(AssetHandle handle)
        {
            if (handle == AssetHandle(0))
                return -1;
            auto *am = AssetManager::GetInstance();
            if (!am)
                return -1;
            auto tex = am->GetAsset<Texture>(handle);
            if (tex && tex->IsReady())
                return static_cast<int32_t>(tex->GetBindlessIndex());
            return -1;
        }
    }

    void TerrainMaterialUtils::PackTerrainMaterialGPU(
        const TerrainComponent &comp,
        TerrainMaterial_GPUData &outData,
        int32_t rvtAlbedoIdx,
        int32_t rvtNormalIdx,
        int32_t rvtPageTableIdx,
        int32_t rvtPagesPerSide)
    {
        outData = {};
        const uint32_t res = comp.data ? std::max(2u, comp.data->resolution) : std::max(2u, comp.resolution);
        const uint32_t layerCount = comp.data
            ? std::min<uint32_t>(static_cast<uint32_t>(comp.data->layers.size()), kMaxTerrainLayers)
            : 0u;

        outData.terrainParams = glm::vec4(
            comp.worldSize,
            comp.maxHeight,
            static_cast<float>(res),
            std::clamp(comp.autoRuleBlend, 0.0f, 1.0f));

        outData.extraParams = glm::vec4(
            250.0f,
            comp.skirtDepth,
            comp.enableRVT ? 1.0f : 0.0f,
            static_cast<float>(layerCount));

        outData.mapIndices = glm::ivec4(
            (comp.heightmapTexture && comp.heightmapTexture->GetHandle() && comp.heightmapTexture->IsReady()) ? static_cast<int32_t>(comp.heightmapTexture->GetBindlessIndex()) : -1,
            (comp.splatTexture0 && comp.splatTexture0->GetHandle() && comp.splatTexture0->IsReady()) ? static_cast<int32_t>(comp.splatTexture0->GetBindlessIndex()) : -1,
            (comp.splatTexture1 && comp.splatTexture1->GetHandle() && comp.splatTexture1->IsReady()) ? static_cast<int32_t>(comp.splatTexture1->GetBindlessIndex()) : -1,
            (comp.foliageMaskTexture && comp.foliageMaskTexture->GetHandle() && comp.foliageMaskTexture->IsReady()) ? static_cast<int32_t>(comp.foliageMaskTexture->GetBindlessIndex()) : -1);

        outData.rvtIndices = glm::ivec4(rvtAlbedoIdx, rvtNormalIdx, rvtPageTableIdx, rvtPagesPerSide);

        if (comp.data)
        {
            for (uint32_t i = 0; i < layerCount; ++i)
            {
                const auto &l = comp.data->layers[i];
                auto &dst = outData.layers[i];
                dst.tint = l.tint;
                dst.uvScaleTriplanarContrastWeight = glm::vec4(l.uvScale, l.triplanarThreshold, l.heightContrast, l.rule.ruleWeight);
                dst.slopeParams = glm::vec4(l.rule.minSlopeDeg, l.rule.maxSlopeDeg, l.rule.slopeBlendDeg, l.rule.priority);
                dst.heightParams = glm::vec4(l.rule.minHeightNorm, l.rule.maxHeightNorm, l.rule.heightBlend, l.rule.noiseBreakup);
                dst.textureIndices = glm::ivec4(
                    ResolveTextureBindless(l.albedoHandle),
                    ResolveTextureBindless(l.normalHandle),
                    ResolveTextureBindless(l.ormHandle),
                    0);
            }
        }
    }

    void TerrainMaterialUtils::EvaluateLayerWeightsCPU(
        const TerrainData &data,
        float worldX,
        float worldZ,
        float autoRuleBlend,
        float outWeights[kMaxTerrainLayers])
    {
        for (uint32_t i = 0; i < kMaxTerrainLayers; ++i)
            outWeights[i] = 0.0f;

        if (data.resolution < 2 || data.worldSize <= 0.0f || data.heightmap.empty())
        {
            outWeights[0] = 1.0f;
            return;
        }

        const float halfSize = data.worldSize * 0.5f;
        const float u = std::clamp((worldX + halfSize) / data.worldSize, 0.0f, 1.0f);
        const float v = std::clamp((worldZ + halfSize) / data.worldSize, 0.0f, 1.0f);

        const float hNorm = (data.maxHeight > 1e-5f) ? std::clamp(data.SampleHeight(worldX, worldZ) / data.maxHeight, 0.0f, 1.0f) : 0.0f;
        const glm::vec3 n = data.SampleNormal(worldX, worldZ);
        const float slopeDeg = glm::degrees(std::acos(std::clamp(n.y, 0.0f, 1.0f)));

        const uint32_t layerCount = std::min<uint32_t>(static_cast<uint32_t>(data.layers.size()), kMaxTerrainLayers);
        float ruleW[kMaxTerrainLayers] = {};
        float ruleSum = 0.0f;
        for (uint32_t l = 0; l < layerCount; ++l)
        {
            const auto &rule = data.layers[l].rule;
            if (rule.ruleWeight <= 0.0f)
                continue;

            const float jitter = (ValueNoise2D(worldX * 0.05f, worldZ * 0.05f, 97 + static_cast<int>(l) * 13) - 0.5f) * rule.noiseBreakup;
            const float s = slopeDeg + jitter * 15.0f;
            const float h = hNorm + jitter * 0.15f;

            const float sLo = SmoothStep01(rule.minSlopeDeg - rule.slopeBlendDeg, rule.minSlopeDeg + rule.slopeBlendDeg, s);
            const float sHi = 1.0f - SmoothStep01(rule.maxSlopeDeg - rule.slopeBlendDeg, rule.maxSlopeDeg + rule.slopeBlendDeg, s);
            const float hLo = SmoothStep01(rule.minHeightNorm - rule.heightBlend, rule.minHeightNorm + rule.heightBlend, h);
            const float hHi = 1.0f - SmoothStep01(rule.maxHeightNorm - rule.heightBlend, rule.maxHeightNorm + rule.heightBlend, h);

            const float w = std::max(0.0f, sLo * sHi * hLo * hHi * rule.ruleWeight * (1.0f + rule.priority * 0.25f));
            ruleW[l] = w;
            ruleSum += w;
        }
        if (ruleSum > 1e-5f)
        {
            for (float &w : ruleW) w /= ruleSum;
        }
        else
        {
            ruleW[0] = 1.0f;
        }

        float paintW[kMaxTerrainLayers] = {};
        if (data.splatResolution >= 2 && !data.splatMap0.empty() && !data.splatMap1.empty())
        {
            const uint32_t sx = std::min(static_cast<uint32_t>(u * static_cast<float>(data.splatResolution - 1u) + 0.5f), data.splatResolution - 1u);
            const uint32_t sz = std::min(static_cast<uint32_t>(v * static_cast<float>(data.splatResolution - 1u) + 0.5f), data.splatResolution - 1u);
            float pSum = 0.0f;
            for (uint32_t l = 0; l < kMaxTerrainLayers; ++l)
            {
                paintW[l] = static_cast<float>(data.GetSplatWeight(sx, sz, l)) / 255.0f;
                pSum += paintW[l];
            }
            if (pSum > 1e-5f)
            {
                for (float &w : paintW) w /= pSum;
            }
            else
            {
                paintW[0] = 1.0f;
            }
        }
        else
        {
            paintW[0] = 1.0f;
        }

        const float blend = std::clamp(autoRuleBlend, 0.0f, 1.0f);
        float total = 0.0f;
        for (uint32_t l = 0; l < kMaxTerrainLayers; ++l)
        {
            outWeights[l] = glm::mix(paintW[l], ruleW[l], blend);
            total += outWeights[l];
        }
        if (total > 1e-5f)
        {
            for (uint32_t l = 0; l < kMaxTerrainLayers; ++l)
                outWeights[l] /= total;
        }
        else
        {
            outWeights[0] = 1.0f;
        }
    }

    uint32_t TerrainMaterialUtils::GetDominantLayerCPU(
        const TerrainData &data,
        float worldX,
        float worldZ,
        float autoRuleBlend)
    {
        float weights[kMaxTerrainLayers] = {};
        EvaluateLayerWeightsCPU(data, worldX, worldZ, autoRuleBlend, weights);
        uint32_t bestIdx = 0;
        float bestW = weights[0];
        for (uint32_t i = 1; i < kMaxTerrainLayers; ++i)
        {
            if (weights[i] > bestW)
            {
                bestW = weights[i];
                bestIdx = i;
            }
        }
        return bestIdx;
    }

    bool TerrainMaterialUtils::EnsureTerrainBindingSet(
        TerrainComponent &comp,
        nri::PipelineLayout *pipelineLayout,
        const Ref<Texture> &envMap,
        const Ref<Texture> &shadowMap,
        nri::Descriptor *defaultSampler,
        nri::Descriptor *shadowSampler)
    {
        auto *dm = DeviceManager::GetInstance();
        if (!dm || !dm->GetDevice())
            return false;

        if (!comp.terrainMaterialBuffer)
        {
            comp.terrainMaterialBuffer = ConstantBuffer::Create(sizeof(TerrainMaterial_GPUData), "TerrainMaterialBuffer");
        }

        TerrainMaterial_GPUData gpuData;
        PackTerrainMaterialGPU(comp, gpuData);
        comp.terrainMaterialBuffer->SetData(&gpuData, sizeof(TerrainMaterial_GPUData));

        Ref<Texture> resolvedEnv = (envMap && envMap->GetShaderResourceView()) ? envMap : Renderer::GetWhiteTexture();
        Ref<Texture> resolvedShadow = (shadowMap && shadowMap->GetShaderResourceView()) ? shadowMap : Renderer::GetWhiteTexture();

        if (!comp.terrainBindingSet || comp.terrainBindingEnvKey != resolvedEnv.get() || comp.terrainBindingShadowKey != resolvedShadow.get())
        {
            if (!comp.terrainMaterialBuffer || !comp.terrainMaterialBuffer->GetDescriptor())
                return false;

            nri::Descriptor *envView = resolvedEnv ? resolvedEnv->GetShaderResourceView() : nullptr;
            nri::Descriptor *shadowView = resolvedShadow ? resolvedShadow->GetShaderResourceView() : nullptr;
            if (!envView || !shadowView)
                return false;

            nri::Descriptor *s0 = defaultSampler ? defaultSampler : (resolvedEnv ? resolvedEnv->GetSampler() : nullptr);
            nri::Descriptor *s1 = shadowSampler ? shadowSampler : (resolvedShadow ? resolvedShadow->GetSampler() : s0);
            if (!s0 || !s1)
                return false;

            nri::PipelineLayout *layout = pipelineLayout ? pipelineLayout : Renderer::GetPipelineLayout(EBindingLayout::MATERIAL);
            if (!layout)
                return false;

            BindingSetDesc desc;
            desc.addItem(BindingSetItem::ConstantBuffer(0, comp.terrainMaterialBuffer->GetDescriptor()));
            desc.addItem(BindingSetItem::TextureSRV(0, envView));
            desc.addItem(BindingSetItem::TextureSRV(1, shadowView));
            desc.addItem(BindingSetItem::Sampler(0, s0));
            desc.addItem(BindingSetItem::Sampler(1, s1));
            comp.terrainBindingSet = BindingSet::Create("TerrainMaterialBindingSet", layout, 0, desc);
            comp.terrainBindingEnvKey = resolvedEnv.get();
            comp.terrainBindingShadowKey = resolvedShadow.get();
        }

        return comp.terrainBindingSet != nullptr;
    }
}
