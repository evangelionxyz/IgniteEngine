// Copyright (c) 2026 Evangelion Manuhutu
#include "ignite_pch.hpp"
#include "terrain_builder.hpp"

#include "ignite/core/logger.hpp"
#ifndef IGN_PLATFORM_ANDROID
#include "FastNoise/FastNoise.h"
#endif

#include "ignite/scene/component.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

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
    }

    void TerrainBuilder::ApplyBrush() {}
    void TerrainBuilder::Raise() {}
    void TerrainBuilder::Flatten() {}
    void TerrainBuilder::Smooth() {}
    void TerrainBuilder::Paint() {}

    float TerrainBuilder::EvaluateBrushWeight(
        glm::vec2 localOffset,
        float radius,
        float fallOff,
        BrushShape shape,
        const std::vector<uint8_t> *alphaData,
        uint32_t alphaW,
        uint32_t alphaH,
        int noiseSeed)
    {
        if (radius <= 1e-5f)
            return 0.0f;

        const float nx = localOffset.x / radius;
        const float nz = localOffset.y / radius;

        float distNorm = 0.0f;
        if (shape == BrushShape::Square)
        {
            distNorm = std::max(std::abs(nx), std::abs(nz));
        }
        else
        {
            distNorm = std::sqrt(nx * nx + nz * nz);
        }

        if (distNorm > 1.0f)
            return 0.0f;

        const float clampedFalloff = std::clamp(fallOff, 0.0f, 1.0f);
        const float inner = 1.0f - clampedFalloff;
        float weight = 1.0f;
        if (distNorm > inner && clampedFalloff > 1e-5f)
        {
            const float t = (distNorm - inner) / clampedFalloff;
            const float s = std::clamp(t, 0.0f, 1.0f);
            weight = 1.0f - (s * s * (3.0f - 2.0f * s));
        }

        if (shape == BrushShape::CustomAlpha && alphaData && !alphaData->empty() && alphaW > 0 && alphaH > 0)
        {
            const float u = std::clamp(nx * 0.5f + 0.5f, 0.0f, 1.0f);
            const float v = std::clamp(nz * 0.5f + 0.5f, 0.0f, 1.0f);
            const uint32_t px = std::min(static_cast<uint32_t>(u * static_cast<float>(alphaW - 1u)), alphaW - 1u);
            const uint32_t py = std::min(static_cast<uint32_t>(v * static_cast<float>(alphaH - 1u)), alphaH - 1u);
            weight *= static_cast<float>((*alphaData)[static_cast<size_t>(py) * alphaW + px]) / 255.0f;
        }
        else if (shape == BrushShape::Noise)
        {
            const float n = ValueNoise2D(nx * 4.0f + 10.0f, nz * 4.0f + 10.0f, noiseSeed);
            weight *= n;
        }

        return std::clamp(weight, 0.0f, 1.0f);
    }

    bool TerrainBuilder::ApplySculptBrush(
        TerrainData &data,
        const TerrainBrush &brush,
        glm::vec2 localXZ,
        float dt,
        float flattenTargetH,
        bool invert,
        const std::vector<uint8_t> *alphaData,
        uint32_t alphaW,
        uint32_t alphaH)
    {
        if (data.resolution < 2 || data.worldSize <= 0.0f || data.heightmap.empty() || brush.radius <= 0.0f || dt <= 0.0f)
            return false;

        const uint32_t res = data.resolution;
        const float halfSize = data.worldSize * 0.5f;
        const float cellSize = data.worldSize / static_cast<float>(res - 1u);

        const int minX = std::max(0, static_cast<int>(std::floor(((localXZ.x - brush.radius) + halfSize) / cellSize)));
        const int maxX = std::min(static_cast<int>(res - 1u), static_cast<int>(std::ceil(((localXZ.x + brush.radius) + halfSize) / cellSize)));
        const int minZ = std::max(0, static_cast<int>(std::floor(((localXZ.y - brush.radius) + halfSize) / cellSize)));
        const int maxZ = std::min(static_cast<int>(res - 1u), static_cast<int>(std::ceil(((localXZ.y + brush.radius) + halfSize) / cellSize)));

        if (minX > maxX || minZ > maxZ)
            return false;

        BrushMode effectiveMode = brush.mode;
        if (invert)
        {
            if (effectiveMode == BrushMode::Raise) effectiveMode = BrushMode::Lower;
            else if (effectiveMode == BrushMode::Lower) effectiveMode = BrushMode::Raise;
        }

        // Copy source heights for directional-bias-free smoothing
        std::vector<float> smoothSrc;
        const int padMinX = std::max(0, minX - 1);
        const int padMaxX = std::min(static_cast<int>(res - 1u), maxX + 1);
        const int padMinZ = std::max(0, minZ - 1);
        const int padMaxZ = std::min(static_cast<int>(res - 1u), maxZ + 1);
        const int padW = padMaxX - padMinX + 1;
        const int padH = padMaxZ - padMinZ + 1;
        if (effectiveMode == BrushMode::Smooth)
        {
            smoothSrc.resize(static_cast<size_t>(padW) * static_cast<size_t>(padH));
            for (int z = padMinZ; z <= padMaxZ; ++z)
            {
                for (int x = padMinX; x <= padMaxX; ++x)
                {
                    smoothSrc[static_cast<size_t>(z - padMinZ) * padW + (x - padMinX)] = data.GetHeight(static_cast<uint32_t>(x), static_cast<uint32_t>(z));
                }
            }
        }

        const float normScale = std::max(0.01f, data.maxHeight);
        bool modified = false;

        for (int z = minZ; z <= maxZ; ++z)
        {
            const float worldZ = static_cast<float>(z) * cellSize - halfSize;
            for (int x = minX; x <= maxX; ++x)
            {
                const float worldX = static_cast<float>(x) * cellSize - halfSize;
                const glm::vec2 offset(worldX - localXZ.x, worldZ - localXZ.y);
                const float w = EvaluateBrushWeight(offset, brush.radius, brush.fallOff, brush.shape, alphaData, alphaW, alphaH, 1337);
                if (w <= 1e-5f)
                    continue;

                const float oldH = data.GetHeight(static_cast<uint32_t>(x), static_cast<uint32_t>(z));
                float newH = oldH;

                switch (effectiveMode)
                {
                    case BrushMode::Raise:
                    {
                        newH = oldH + (brush.strength * w * dt) / normScale;
                        break;
                    }
                    case BrushMode::Lower:
                    {
                        newH = oldH - (brush.strength * w * dt) / normScale;
                        break;
                    }
                    case BrushMode::Flatten:
                    {
                        const float alpha = std::clamp(brush.strength * w * dt, 0.0f, 1.0f);
                        newH = glm::mix(oldH, std::clamp(flattenTargetH, 0.0f, 1.0f), alpha);
                        break;
                    }
                    case BrushMode::Smooth:
                    {
                        float sum = 0.0f;
                        int count = 0;
                        for (int dz = -1; dz <= 1; ++dz)
                        {
                            for (int dx = -1; dx <= 1; ++dx)
                            {
                                const int sx = std::clamp(x + dx, padMinX, padMaxX) - padMinX;
                                const int sz = std::clamp(z + dz, padMinZ, padMaxZ) - padMinZ;
                                sum += smoothSrc[static_cast<size_t>(sz) * padW + sx];
                                ++count;
                            }
                        }
                        const float avg = sum / static_cast<float>(std::max(1, count));
                        const float alpha = std::clamp(brush.strength * w * dt, 0.0f, 1.0f);
                        newH = glm::mix(oldH, avg, alpha);
                        break;
                    }
                    case BrushMode::Noise:
                    {
                        const float n = ValueNoise2D(worldX * 0.08f, worldZ * 0.08f, 1337) * 2.0f - 1.0f;
                        const float sign = invert ? -1.0f : 1.0f;
                        newH = oldH + sign * n * (brush.strength * w * dt) / normScale;
                        break;
                    }
                    default:
                        break;
                }

                newH = std::clamp(newH, 0.0f, 1.0f);
                if (std::abs(newH - oldH) > 1e-7f)
                {
                    data.heightmap[static_cast<size_t>(z) * res + static_cast<size_t>(x)] = newH;
                    modified = true;
                }
            }
        }

        if (modified)
        {
            data.MarkHeightDirty(static_cast<uint32_t>(minX), static_cast<uint32_t>(minZ),
                                 static_cast<uint32_t>(maxX), static_cast<uint32_t>(maxZ));
            data.dirty = true;
        }
        return modified;
    }

    bool TerrainBuilder::ApplyPaintBrush(
        TerrainData &data,
        const TerrainBrush &brush,
        glm::vec2 localXZ,
        uint32_t layerIndex,
        float dt,
        bool erase,
        const std::vector<uint8_t> *alphaData,
        uint32_t alphaW,
        uint32_t alphaH)
    {
        if (layerIndex >= kMaxTerrainLayers || data.worldSize <= 0.0f || brush.radius <= 0.0f || dt <= 0.0f)
            return false;

        if (data.splatResolution < 2 || data.splatMap0.empty() || data.splatMap1.empty())
            data.InitSplatAndMasks(data.resolution);

        const uint32_t res = data.splatResolution;
        const float halfSize = data.worldSize * 0.5f;
        const float cellSize = data.worldSize / static_cast<float>(res - 1u);

        const int minX = std::max(0, static_cast<int>(std::floor(((localXZ.x - brush.radius) + halfSize) / cellSize)));
        const int maxX = std::min(static_cast<int>(res - 1u), static_cast<int>(std::ceil(((localXZ.x + brush.radius) + halfSize) / cellSize)));
        const int minZ = std::max(0, static_cast<int>(std::floor(((localXZ.y - brush.radius) + halfSize) / cellSize)));
        const int maxZ = std::min(static_cast<int>(res - 1u), static_cast<int>(std::ceil(((localXZ.y + brush.radius) + halfSize) / cellSize)));

        if (minX > maxX || minZ > maxZ)
            return false;

        const bool doErase = erase || (brush.mode == BrushMode::Erase);
        bool modified = false;

        for (int z = minZ; z <= maxZ; ++z)
        {
            const float worldZ = static_cast<float>(z) * cellSize - halfSize;
            for (int x = minX; x <= maxX; ++x)
            {
                const float worldX = static_cast<float>(x) * cellSize - halfSize;
                const glm::vec2 offset(worldX - localXZ.x, worldZ - localXZ.y);
                const float w = EvaluateBrushWeight(offset, brush.radius, brush.fallOff, brush.shape, alphaData, alphaW, alphaH, 1337);
                if (w <= 1e-5f)
                    continue;

                const uint8_t cur = data.GetSplatWeight(static_cast<uint32_t>(x), static_cast<uint32_t>(z), layerIndex);
                const float delta = brush.strength * w * dt * 255.0f;
                const int nextVal = doErase
                    ? std::clamp(static_cast<int>(std::lround(static_cast<float>(cur) - delta)), 0, 255)
                    : std::clamp(static_cast<int>(std::lround(static_cast<float>(cur) + delta)), 0, 255);

                if (static_cast<uint8_t>(nextVal) != cur)
                {
                    data.SetSplatWeight(static_cast<uint32_t>(x), static_cast<uint32_t>(z), layerIndex, static_cast<uint8_t>(nextVal));
                    data.NormalizeSplatAt(static_cast<uint32_t>(x), static_cast<uint32_t>(z), static_cast<int>(layerIndex));
                    modified = true;
                }
            }
        }

        if (modified)
        {
            data.MarkSplatDirty(static_cast<uint32_t>(minX), static_cast<uint32_t>(minZ),
                                static_cast<uint32_t>(maxX), static_cast<uint32_t>(maxZ));
            data.dirty = true;
        }
        return modified;
    }

    bool TerrainBuilder::ApplyFoliageBrush(
        TerrainData &data,
        const TerrainBrush &brush,
        glm::vec2 localXZ,
        float dt,
        bool erase,
        const std::vector<uint8_t> *alphaData,
        uint32_t alphaW,
        uint32_t alphaH)
    {
        if (data.worldSize <= 0.0f || brush.radius <= 0.0f || dt <= 0.0f)
            return false;

        if (data.splatResolution < 2 || data.foliageMask.empty())
            data.InitSplatAndMasks(data.resolution);

        const uint32_t res = data.splatResolution;
        const float halfSize = data.worldSize * 0.5f;
        const float cellSize = data.worldSize / static_cast<float>(res - 1u);

        const int minX = std::max(0, static_cast<int>(std::floor(((localXZ.x - brush.radius) + halfSize) / cellSize)));
        const int maxX = std::min(static_cast<int>(res - 1u), static_cast<int>(std::ceil(((localXZ.x + brush.radius) + halfSize) / cellSize)));
        const int minZ = std::max(0, static_cast<int>(std::floor(((localXZ.y - brush.radius) + halfSize) / cellSize)));
        const int maxZ = std::min(static_cast<int>(res - 1u), static_cast<int>(std::ceil(((localXZ.y + brush.radius) + halfSize) / cellSize)));

        if (minX > maxX || minZ > maxZ)
            return false;

        const bool doErase = erase || (brush.mode == BrushMode::Erase);
        bool modified = false;

        for (int z = minZ; z <= maxZ; ++z)
        {
            const float worldZ = static_cast<float>(z) * cellSize - halfSize;
            for (int x = minX; x <= maxX; ++x)
            {
                const float worldX = static_cast<float>(x) * cellSize - halfSize;
                const glm::vec2 offset(worldX - localXZ.x, worldZ - localXZ.y);
                const float w = EvaluateBrushWeight(offset, brush.radius, brush.fallOff, brush.shape, alphaData, alphaW, alphaH, 1337);
                if (w <= 1e-5f)
                    continue;

                const uint8_t cur = data.GetFoliageMask(static_cast<uint32_t>(x), static_cast<uint32_t>(z));
                const float delta = brush.strength * w * dt * 255.0f;
                const int nextVal = doErase
                    ? std::clamp(static_cast<int>(std::lround(static_cast<float>(cur) - delta)), 0, 255)
                    : std::clamp(static_cast<int>(std::lround(static_cast<float>(cur) + delta)), 0, 255);

                if (static_cast<uint8_t>(nextVal) != cur)
                {
                    data.SetFoliageMask(static_cast<uint32_t>(x), static_cast<uint32_t>(z), static_cast<uint8_t>(nextVal));
                    modified = true;
                }
            }
        }

        if (modified)
        {
            data.MarkFoliageDirty(static_cast<uint32_t>(minX), static_cast<uint32_t>(minZ),
                                  static_cast<uint32_t>(maxX), static_cast<uint32_t>(maxZ));
            data.dirty = true;
        }
        return modified;
    }

    void TerrainBuilder::BakeAutoRulesToSplat(TerrainData &data)
    {
        if (data.resolution < 2 || data.worldSize <= 0.0f || data.heightmap.empty())
            return;
        if (data.splatResolution < 2 || data.splatMap0.empty() || data.splatMap1.empty())
            data.InitSplatAndMasks(data.resolution);
        if (data.layers.empty())
            data.InitDefaultLayers();

        const uint32_t res = data.splatResolution;
        const float halfSize = data.worldSize * 0.5f;
        const float step = data.worldSize / static_cast<float>(res - 1u);
        const uint32_t layerCount = std::min<uint32_t>(static_cast<uint32_t>(data.layers.size()), kMaxTerrainLayers);

        for (uint32_t z = 0; z < res; ++z)
        {
            const float wz = static_cast<float>(z) * step - halfSize;
            for (uint32_t x = 0; x < res; ++x)
            {
                const float wx = static_cast<float>(x) * step - halfSize;
                const float hNorm = (data.maxHeight > 1e-5f) ? std::clamp(data.SampleHeight(wx, wz) / data.maxHeight, 0.0f, 1.0f) : 0.0f;
                const glm::vec3 n = data.SampleNormal(wx, wz);
                const float slopeDeg = glm::degrees(std::acos(std::clamp(n.y, 0.0f, 1.0f)));

                float weights[kMaxTerrainLayers] = {};
                float total = 0.0f;
                for (uint32_t l = 0; l < layerCount; ++l)
                {
                    const auto &rule = data.layers[l].rule;
                    if (rule.ruleWeight <= 0.0f)
                        continue;

                    const float jitter = (ValueNoise2D(wx * 0.05f, wz * 0.05f, 97 + static_cast<int>(l) * 13) - 0.5f) * rule.noiseBreakup;
                    const float s = slopeDeg + jitter * 15.0f;
                    const float h = hNorm + jitter * 0.15f;

                    const float sLo = SmoothStep01(rule.minSlopeDeg - rule.slopeBlendDeg, rule.minSlopeDeg + rule.slopeBlendDeg, s);
                    const float sHi = 1.0f - SmoothStep01(rule.maxSlopeDeg - rule.slopeBlendDeg, rule.maxSlopeDeg + rule.slopeBlendDeg, s);
                    const float hLo = SmoothStep01(rule.minHeightNorm - rule.heightBlend, rule.minHeightNorm + rule.heightBlend, h);
                    const float hHi = 1.0f - SmoothStep01(rule.maxHeightNorm - rule.heightBlend, rule.maxHeightNorm + rule.heightBlend, h);

                    const float w = std::max(0.0f, sLo * sHi * hLo * hHi * rule.ruleWeight * (1.0f + rule.priority * 0.25f));
                    weights[l] = w;
                    total += w;
                }

                if (total <= 1e-5f)
                {
                    weights[0] = 1.0f;
                    total = 1.0f;
                }

                for (uint32_t l = 0; l < kMaxTerrainLayers; ++l)
                {
                    const uint8_t b = static_cast<uint8_t>(std::clamp(std::lround((weights[l] / total) * 255.0f), 0l, 255l));
                    data.SetSplatWeight(x, z, l, b);
                }
                data.NormalizeSplatAt(x, z, -1);
            }
        }

        data.MarkSplatDirty(0, 0, res - 1u, res - 1u);
        data.dirty = true;
    }

    bool TerrainBuilder::ApplyHoleBrush(
        TerrainData &data,
        const TerrainBrush &brush,
        glm::vec2 localXZ,
        bool fillRestore,
        const std::vector<uint8_t> *alphaData,
        uint32_t alphaW,
        uint32_t alphaH)
    {
        if (data.resolution < 2 || data.worldSize <= 0.0f)
            return false;

        const uint32_t res = data.resolution;
        if (data.holeMask.size() != static_cast<size_t>(res) * res)
            data.holeMask.assign(static_cast<size_t>(res) * res, 0u);

        const float halfSize = data.worldSize * 0.5f;
        const float cellSize = data.worldSize / static_cast<float>(res - 1u);
        const float radius = std::max(cellSize * 0.5f, brush.radius);

        const int minX = std::max(0, static_cast<int>(std::floor((localXZ.x - radius + halfSize) / cellSize)));
        const int maxX = std::min(static_cast<int>(res) - 1, static_cast<int>(std::ceil((localXZ.x + radius + halfSize) / cellSize)));
        const int minZ = std::max(0, static_cast<int>(std::floor((localXZ.y - radius + halfSize) / cellSize)));
        const int maxZ = std::min(static_cast<int>(res) - 1, static_cast<int>(std::ceil((localXZ.y + radius + halfSize) / cellSize)));

        if (minX > maxX || minZ > maxZ)
            return false;

        const uint8_t targetVal = fillRestore ? 0u : 255u;
        bool modified = false;

        for (int z = minZ; z <= maxZ; ++z)
        {
            const float wz = -halfSize + static_cast<float>(z) * cellSize;
            for (int x = minX; x <= maxX; ++x)
            {
                const float wx = -halfSize + static_cast<float>(x) * cellSize;
                const float dist = glm::length(glm::vec2(wx - localXZ.x, wz - localXZ.y));
                if (dist > radius)
                    continue;

                if (alphaData && alphaW > 0 && alphaH > 0)
                {
                    const float u = std::clamp((wx - localXZ.x) / (2.0f * radius) + 0.5f, 0.0f, 1.0f);
                    const float v = std::clamp((wz - localXZ.y) / (2.0f * radius) + 0.5f, 0.0f, 1.0f);
                    const uint32_t ax = std::min(alphaW - 1u, static_cast<uint32_t>(u * static_cast<float>(alphaW - 1u)));
                    const uint32_t az = std::min(alphaH - 1u, static_cast<uint32_t>(v * static_cast<float>(alphaH - 1u)));
                    if ((*alphaData)[static_cast<size_t>(az) * alphaW + ax] < 64u)
                        continue;
                }

                const size_t idx = static_cast<size_t>(z) * res + static_cast<size_t>(x);
                if (data.holeMask[idx] != targetVal)
                {
                    data.holeMask[idx] = targetVal;
                    modified = true;
                }
            }
        }

        if (modified)
        {
            data.MarkHeightDirty(static_cast<uint32_t>(minX), static_cast<uint32_t>(minZ),
                                 static_cast<uint32_t>(maxX), static_cast<uint32_t>(maxZ));
            data.dirty = true;
        }
        return modified;
    }

    void TerrainBuilder::Generate()
    {
#ifndef IGN_PLATFORM_ANDROID
        auto simplex = FastNoise::New<FastNoise::Simplex>();
        if (simplex)
        {
            float noiseVal = simplex->GenSingle2D(0.5f, 0.5f, 1337);
            LOG_INFO("FastNoise2 Simplex test sample at (0.5, 0.5): {}", noiseVal);
        }
#endif
    }

    void TerrainBuilder::GenerateProcedural(TerrainData &data, float frequency, int seed)
    {
        uint32_t res = std::clamp(data.resolution, 2u, 4096u);
        data.resolution = res;
        data.heightmap.resize(static_cast<size_t>(res) * static_cast<size_t>(res));

#ifndef IGN_PLATFORM_ANDROID
        auto fnSimplex = FastNoise::New<FastNoise::Simplex>();
        auto fnFractal = FastNoise::New<FastNoise::FractalFBm>();
        if (fnFractal && fnSimplex)
        {
            fnFractal->SetSource(fnSimplex);
            fnFractal->SetOctaveCount(5);
            fnFractal->SetGain(0.5f);
            fnFractal->SetLacunarity(2.0f);

            FastNoise::OutputMinMax minMax = fnFractal->GenUniformGrid2D(
                data.heightmap.data(),
                0, 0,
                static_cast<int>(res), static_cast<int>(res),
                frequency, frequency,
                seed
            );

            float range = minMax.max - minMax.min;
            if (range > 0.00001f)
            {
                for (float &val : data.heightmap)
                {
                    val = (val - minMax.min) / range;
                }
            }
            LOG_INFO("[TerrainBuilder] Generated FastNoise2 fractal terrain ({}x{}, min: {}, max: {})", res, res, minMax.min, minMax.max);
        }
        else
#endif
        {
            (void)seed;
            for (uint32_t z = 0; z < res; ++z)
            {
                for (uint32_t x = 0; x < res; ++x)
                {
                    float fx = static_cast<float>(x) * frequency;
                    float fz = static_cast<float>(z) * frequency;
                    float val = std::sin(fx) * std::cos(fz) * 0.5f + 0.5f;
                    data.SetHeight(x, z, val);
                }
            }
            LOG_INFO("[TerrainBuilder] Generated fallback procedural terrain ({}x{})", res, res);
        }

        if (data.splatResolution == 0 || data.splatMap0.empty())
            data.InitSplatAndMasks(res);
        if (data.layers.empty())
            data.InitDefaultLayers();
        data.MarkHeightDirty(0, 0, res - 1u, res - 1u);
        data.dirty = true;
    }

    void TerrainBuilder::GenerateProcedural(TerrainComponent &comp, float frequency, int seed)
    {
        if (!comp.data)
        {
            comp.data = CreateRef<TerrainData>();
            comp.data->InitFlat(comp.resolution, comp.worldSize, comp.maxHeight);
        }

        comp.data->resolution = std::clamp(comp.resolution, 2u, 4096u);
        comp.data->worldSize = comp.worldSize;
        comp.data->maxHeight = comp.maxHeight;

        GenerateProcedural(*comp.data, frequency, seed);
        comp.gpuInitialized = false;
    }

    TerrainBrush TerrainBuilder::GetBrushPreset(BrushPreset preset)
    {
        TerrainBrush b;
        switch (preset)
        {
            case BrushPreset::Mountain:
                b.mode = BrushMode::Raise;
                b.shape = BrushShape::Noise;
                b.radius = 25.0f;
                b.strength = 12.0f;
                b.fallOff = 0.7f;
                break;
            case BrushPreset::Plateau:
                b.mode = BrushMode::Flatten;
                b.shape = BrushShape::Circle;
                b.radius = 18.0f;
                b.strength = 8.0f;
                b.fallOff = 0.25f;
                break;
            case BrushPreset::Canyon:
                b.mode = BrushMode::Lower;
                b.shape = BrushShape::Circle;
                b.radius = 14.0f;
                b.strength = 16.0f;
                b.fallOff = 0.4f;
                break;
            case BrushPreset::Riverbed:
                b.mode = BrushMode::Lower;
                b.shape = BrushShape::Circle;
                b.radius = 8.0f;
                b.strength = 6.0f;
                b.fallOff = 0.8f;
                break;
            case BrushPreset::Eroded:
                b.mode = BrushMode::Smooth;
                b.shape = BrushShape::Noise;
                b.radius = 16.0f;
                b.strength = 5.0f;
                b.fallOff = 0.65f;
                break;
        }
        return b;
    }
}
