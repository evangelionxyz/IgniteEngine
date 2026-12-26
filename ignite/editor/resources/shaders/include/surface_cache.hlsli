// Copyright (c) 2026 Evangelion Manuhutu
// Shared HLSL structures and tracing helpers for Surface Cache GI (SCGI).
// Byte-exact mirror of ignite/graphics/gi/scgi_types.hpp.

#pragma once
#ifndef IGN_SURFACE_CACHE_HLSLI
#define IGN_SURFACE_CACHE_HLSLI

#include "binding_helpers.hlsli"
#include "sh.hlsli"

#define SCGI_INVALID_INDEX 0xFFFFFFFFu
#define SCGI_CASCADE_COUNT 4
#define SCGI_CASCADE_DIM 128

#ifndef SCGI_USE_HWRT_RAYQUERY
#define SCGI_USE_HWRT_RAYQUERY 0
#endif

#define SCGI_SPATIAL_GRID_X 32
#define SCGI_SPATIAL_GRID_Y 16
#define SCGI_SPATIAL_GRID_Z 32

struct GPUSceneInstance
{
    float4x4 worldMatrix;
    float4x4 invWorldMatrix;
    float3   worldBoundsMin;
    uint     meshCardOffset;
    float3   worldBoundsMax;
    uint     meshCardCount;
    float3   sdfBoundsMin;
    uint     sdfTextureIndex;
    float3   sdfBoundsMax;
    float    sdfMaxDistance;
    float    worldScaleMin;
    uint     entityId;
    uint     instanceFlags;
    uint     _pad0;
};

struct GPUCardDesc
{
    float3 worldCenter;
    float  extentZ;
    float3 axisX;
    float  extentX;
    float3 axisY;
    float  extentY;
    float3 axisZ;
    uint   atlasPagePacked; // bit31=resident, [30:28]=tier, [27:14]=tileY, [13:0]=tileX
    float2 atlasUVMin;
    float2 atlasUVSize;
    uint   instanceIndex;
    uint   flags;
    uint   _pad0;
    uint   _pad1;
};

struct GPUSpatialCell
{
    uint instanceOffset;
    uint instanceCount;
};

struct GPUTerrainSDFDesc
{
    float3 worldOrigin;
    float  worldSize;
    float  maxHeight;
    uint   heightmapTexIndex;
    uint   terrainCardIndex;
    uint   valid;
    uint   splat0TexIndex;
    uint   splat1TexIndex;
    uint   _pad0;
    uint   _pad1;
};

struct GlobalSDFParams
{
    float4 cascadeOriginAndVoxelSize[SCGI_CASCADE_COUNT]; // xyz = snapped min world origin, w = voxelSize
    float4 cascadeExtentAndMaxDist[SCGI_CASCADE_COUNT];   // x = extent, y = maxDist, z = invExtent, w = dim
    int4   cascadeTexIndices;                             // xyzw = bindless 3D texture indices (-1 if inactive)
    float4 spatialGridOriginAndExtent;                    // xyz = origin, w = worldExtentXZ
    float4 spatialCellSizeAndActiveCascades;              // xyz = cellSize, w = activeCascadeCount [2..4]
};

struct SurfaceCacheBlockItem
{
    uint cardIndex;
    uint tileX;
    uint tileY;
    uint tileSize;
    uint localOffsetX;
    uint localOffsetY;
    uint flags; // bit0 = newlyCaptured (reset radiosity history)
    uint _pad0;
};

struct ScreenProbeHeader
{
    float3 worldPos;
    float  linearDepth;
    float2 octWorldNormal;
    uint   pixelCoordPacked;
    uint   valid;
};

struct ScreenProbeSH
{
    float4 coeff[9]; // Cosine-convolved / PI L2 SH matching sh.hlsli
    float4 meta;     // x = temporal sample count, y = valid (0/1), zw = unused
};

struct WorldRayHit
{
    float3 position;
    float3 normal;
    float  distance;
    int    cascadeIndex;
    bool   hit;
};

static int GetActiveCascadeCount(GlobalSDFParams sdf)
{
    return clamp(int(sdf.spatialCellSizeAndActiveCascades.w + 0.5f), 0, SCGI_CASCADE_COUNT);
}

static int SelectGlobalSDFCascade(float3 worldPos, GlobalSDFParams sdf)
{
    int count = GetActiveCascadeCount(sdf);
    [loop]
    for (int i = 0; i < count; ++i)
    {
        float3 origin = sdf.cascadeOriginAndVoxelSize[i].xyz;
        float extent = sdf.cascadeExtentAndMaxDist[i].x;
        float voxelSize = sdf.cascadeOriginAndVoxelSize[i].w;
        float margin = voxelSize * 2.0f;
        float3 rel = worldPos - origin;
        if (all(rel >= margin) && all(rel <= (extent - margin)))
        {
            return i;
        }
    }
    return -1;
}

static float3 WorldToClipmapToroidalUVW(float3 worldPos, int cascadeIdx, GlobalSDFParams sdf)
{
    float voxelSize = max(sdf.cascadeOriginAndVoxelSize[cascadeIdx].w, 1e-4f);
    float invDim = 1.0f / float(SCGI_CASCADE_DIM);
    return frac((worldPos / voxelSize) * invDim);
}

static float SampleGlobalSDFCascade(float3 worldPos, int cascadeIdx, GlobalSDFParams sdf, SamplerState linWrap, out float outMaxDist)
{
    outMaxDist = sdf.cascadeExtentAndMaxDist[cascadeIdx].y;
    int texIdx = sdf.cascadeTexIndices[cascadeIdx];
    if (texIdx <= 0)
    {
        return outMaxDist;
    }
    float3 uvw = WorldToClipmapToroidalUVW(worldPos, cascadeIdx, sdf);
    Texture3D<float> clipTex = ResourceDescriptorHeap[SafeBindlessIndex(texIdx)];
    return clipTex.SampleLevel(linWrap, uvw, 0.0f) * outMaxDist;
}

static float SampleGlobalSDF(float3 worldPos, GlobalSDFParams sdf, SamplerState linWrap, out int outCascade, out float outVoxelSize)
{
    outCascade = SelectGlobalSDFCascade(worldPos, sdf);
    if (outCascade < 0)
    {
        outVoxelSize = 1.0f;
        return 1e4f;
    }
    outVoxelSize = sdf.cascadeOriginAndVoxelSize[outCascade].w;
    float maxDist = 1.0f;
    return SampleGlobalSDFCascade(worldPos, outCascade, sdf, linWrap, maxDist);
}

static float3 EstimateGlobalSDFNormal(float3 worldPos, int cascadeIdx, GlobalSDFParams sdf, SamplerState linWrap)
{
    if (cascadeIdx < 0)
    {
        return float3(0.0f, 1.0f, 0.0f);
    }
    float eps = max(sdf.cascadeOriginAndVoxelSize[cascadeIdx].w * 0.75f, 0.05f);
    float unused;
    float dx = SampleGlobalSDFCascade(worldPos + float3(eps, 0.0f, 0.0f), cascadeIdx, sdf, linWrap, unused)
             - SampleGlobalSDFCascade(worldPos - float3(eps, 0.0f, 0.0f), cascadeIdx, sdf, linWrap, unused);
    float dy = SampleGlobalSDFCascade(worldPos + float3(0.0f, eps, 0.0f), cascadeIdx, sdf, linWrap, unused)
             - SampleGlobalSDFCascade(worldPos - float3(0.0f, eps, 0.0f), cascadeIdx, sdf, linWrap, unused);
    float dz = SampleGlobalSDFCascade(worldPos + float3(0.0f, 0.0f, eps), cascadeIdx, sdf, linWrap, unused)
             - SampleGlobalSDFCascade(worldPos - float3(0.0f, 0.0f, eps), cascadeIdx, sdf, linWrap, unused);
    float3 g = float3(dx, dy, dz);
    float lenSq = dot(g, g);
    return (lenSq > 1e-10f) ? (g * rsqrt(lenSq)) : float3(0.0f, 1.0f, 0.0f);
}

static WorldRayHit TraceWorldRaySDF(float3 origin, float3 dir, float tMin, float tMax, uint maxSteps, GlobalSDFParams sdf, SamplerState linWrap)
{
    WorldRayHit result;
    result.position = origin + dir * tMax;
    result.normal = -dir;
    result.distance = tMax;
    result.cascadeIndex = -1;
    result.hit = false;

    float t = tMin;
    [loop]
    for (uint step = 0u; step < maxSteps; ++step)
    {
        if (t >= tMax)
            break;

        float3 p = origin + dir * t;
        int cascadeIdx = -1;
        float voxelSize = 1.0f;
        float d = SampleGlobalSDF(p, sdf, linWrap, cascadeIdx, voxelSize);
        if (cascadeIdx < 0)
            break;

        float hitThreshold = voxelSize * 0.22f;
        if (d <= hitThreshold)
        {
            result.position = p;
            result.normal = EstimateGlobalSDFNormal(p, cascadeIdx, sdf, linWrap);
            result.distance = t;
            result.cascadeIndex = cascadeIdx;
            result.hit = true;
            return result;
        }

        float maxStep = sdf.cascadeExtentAndMaxDist[cascadeIdx].y * 0.90f;
        t += clamp(d, voxelSize * 0.25f, maxStep);
    }
    return result;
}

// Abstract world-space ray tracer (swappable for future DXR 1.1 / VK_KHR_ray_query backend).
// Set SCGI_USE_HWRT_RAYQUERY=1 when providing a bound RaytracingAccelerationStructure TLAS.
static WorldRayHit TraceWorldRay(float3 origin, float3 dir, float tMin, float tMax, uint maxSteps, GlobalSDFParams sdf, SamplerState linWrap)
{
#if SCGI_USE_HWRT_RAYQUERY
    // Reserved for inline RayQuery<RAY_FLAG_NONE> TLAS traversal in a future HWRT backend.
    return TraceWorldRaySDF(origin, dir, tMin, tMax, maxSteps, sdf, linWrap);
#else
    return TraceWorldRaySDF(origin, dir, tMin, tMax, maxSteps, sdf, linWrap);
#endif
}

static float3 ReconstructCardWorldPos(GPUCardDesc card, float2 cardUV, float depth01)
{
    float uLocal = cardUV.x * 2.0f - 1.0f;
    float vLocal = 1.0f - cardUV.y * 2.0f;
    float zLocal = card.extentZ * (1.0f - 2.0f * depth01);
    return card.worldCenter
        + card.axisX * (uLocal * card.extentX)
        + card.axisY * (vLocal * card.extentY)
        + card.axisZ * zLocal;
}

static void SCGIBuildOrthonormalBasis(float3 N, out float3 T, out float3 B)
{
    float s = (N.z >= 0.0f) ? 1.0f : -1.0f;
    float a = -1.0f / (s + N.z);
    float b = N.x * N.y * a;
    T = float3(1.0f + s * N.x * N.x * a, s * b, -s * N.x);
    B = float3(b, s + N.y * N.y * a, -N.y);
}

static float3 SCGICosineSampleHemisphere(float2 u)
{
    float r = sqrt(saturate(u.x));
    float phi = 6.2831853f * u.y;
    float x = r * cos(phi);
    float y = r * sin(phi);
    float z = sqrt(max(1.0f - u.x, 0.0f));
    return float3(x, y, z);
}

static float2 SCGIR2Sequence(uint index, uint2 salt)
{
    // Generalized golden ratio (R2) low-discrepancy sequence
    const float g = 1.32471795724f;
    const float a1 = 1.0f / g;
    const float a2 = 1.0f / (g * g);
    float2 saltOffset = float2(
        frac(float(salt.x) * 0.754877666f + float(salt.y) * 0.569840291f),
        frac(float(salt.x) * 0.618033989f + float(salt.y) * 0.381966011f));
    return frac(saltOffset + float2(a1, a2) * float(index & 1023u));
}

// Equal-area-style octahedral upper-hemisphere decoding (z >= 0 in tangent space).
// Returns unit tangent-space direction and exact Jacobian weight (1 / |raw|^3).
static float3 HemiOctDecode(float2 uv01, out float outJacobianWeight)
{
    float2 p = uv01 * 2.0f - 1.0f;
    float x = (p.x + p.y) * 0.5f;
    float y = (p.x - p.y) * 0.5f;
    float z = max(1.0f - abs(x) - abs(y), 0.0f);
    float3 raw = float3(x, y, z);
    float invLen = rsqrt(max(dot(raw, raw), 1e-8f));
    outJacobianWeight = invLen * invLen * invLen;
    return raw * invLen;
}

static float3 SampleSCGISkyRadiance(float3 dir, int skyPrefilterIdx, int skyMipCount, float4 skySH[9], SamplerState linClamp)
{
    if (skyPrefilterIdx >= 0)
    {
        TextureCube skyCube = ResourceDescriptorHeap[SafeBindlessIndex(skyPrefilterIdx)];
        float mip = float(max(skyMipCount - 2, 0));
        return max(skyCube.SampleLevel(linClamp, dir, mip).rgb, float3(0.0f, 0.0f, 0.0f));
    }
    if (skySH[0].w > 0.5f)
    {
        return EvalSHIrradiance4(skySH, dir);
    }
    return float3(0.0f, 0.0f, 0.0f);
}

static bool LookupSpatialCell(float3 worldPos, GlobalSDFParams sdf, StructuredBuffer<GPUSpatialCell> cells, out GPUSpatialCell outCell)
{
    outCell.instanceOffset = 0u;
    outCell.instanceCount = 0u;

    float3 rel = (worldPos - sdf.spatialGridOriginAndExtent.xyz) / max(sdf.spatialCellSizeAndActiveCascades.xyz, float3(1e-4f, 1e-4f, 1e-4f));
    int3 coord = int3(floor(rel));
    if (coord.x < 0 || coord.y < 0 || coord.z < 0 ||
        coord.x >= SCGI_SPATIAL_GRID_X || coord.y >= SCGI_SPATIAL_GRID_Y || coord.z >= SCGI_SPATIAL_GRID_Z)
    {
        return false;
    }
    uint idx = (uint(coord.z) * SCGI_SPATIAL_GRID_Y + uint(coord.y)) * SCGI_SPATIAL_GRID_X + uint(coord.x);
    outCell = cells[idx];
    return outCell.instanceCount > 0u;
}

static float3 SampleSurfaceCacheAtHit(
    float3 hitPos,
    float3 hitNormal,
    GlobalSDFParams sdf,
    GPUTerrainSDFDesc terrain,
    StructuredBuffer<GPUSceneInstance> instances,
    StructuredBuffer<GPUCardDesc> cards,
    StructuredBuffer<GPUSpatialCell> spatialCells,
    StructuredBuffer<uint> cellIndices,
    uint colorAtlasBindlessIdx,
    uint depthAtlasBindlessIdx,
    SamplerState linClamp,
    out bool outFound)
{
    outFound = false;
    Texture2D<float4> colorAtlas = ResourceDescriptorHeap[SafeBindlessIndex(colorAtlasBindlessIdx)];
    Texture2D<float> depthAtlas = ResourceDescriptorHeap[SafeBindlessIndex(depthAtlasBindlessIdx)];

    float bestScore = -1.0f;
    float2 bestUV = float2(0.0f, 0.0f);
    bool hasCandidate = false;

    GPUSpatialCell cell;
    if (LookupSpatialCell(hitPos, sdf, spatialCells, cell))
    {
        uint maxCheck = min(cell.instanceCount, 24u);
        [loop]
        for (uint i = 0u; i < maxCheck; ++i)
        {
            uint instIdx = cellIndices[cell.instanceOffset + i];
            GPUSceneInstance inst = instances[instIdx];

            if (any(hitPos < inst.worldBoundsMin - 0.5f) || any(hitPos > inst.worldBoundsMax + 0.5f))
                continue;

            [loop]
            for (uint c = 0u; c < inst.meshCardCount; ++c)
            {
                GPUCardDesc card = cards[inst.meshCardOffset + c];
                if ((card.atlasPagePacked & (1u << 31)) == 0u)
                    continue;

                float align = dot(hitNormal, card.axisZ);
                if (align < 0.15f)
                    continue;

                float3 rel = hitPos - card.worldCenter;
                float uLocal = dot(rel, card.axisX) / max(card.extentX, 1e-4f);
                float vLocal = dot(rel, card.axisY) / max(card.extentY, 1e-4f);
                float zLocal = dot(rel, card.axisZ);
                if (abs(uLocal) > 1.05f || abs(vLocal) > 1.05f || abs(zLocal) > card.extentZ * 1.35f + 0.12f)
                    continue;

                float2 cardUV = float2(uLocal * 0.5f + 0.5f, 0.5f - vLocal * 0.5f);
                float2 atlasUV = clamp(
                    card.atlasUVMin + cardUV * card.atlasUVSize,
                    card.atlasUVMin,
                    card.atlasUVMin + card.atlasUVSize);

                float sampledDepth = depthAtlas.SampleLevel(linClamp, atlasUV, 0.0f).r;
                if (sampledDepth >= 0.9999f)
                    continue;

                float expectedDepth = saturate((card.extentZ - zLocal) / max(2.0f * card.extentZ, 1e-3f));
                float depthTol = clamp(0.18f / max(card.extentZ, 0.15f), 0.22f, 0.48f);
                if (abs(expectedDepth - sampledDepth) > depthTol)
                    continue;

                if (align > bestScore)
                {
                    bestScore = align;
                    bestUV = atlasUV;
                    hasCandidate = true;
                }
            }
        }
    }

    // Terrain card fallback for ground hits
    if (!hasCandidate && terrain.valid != 0u && terrain.terrainCardIndex != SCGI_INVALID_INDEX && hitNormal.y > 0.35f)
    {
        GPUCardDesc tCard = cards[terrain.terrainCardIndex];
        if ((tCard.atlasPagePacked & (1u << 31)) != 0u)
        {
            float3 rel = hitPos - tCard.worldCenter;
            float uLocal = dot(rel, tCard.axisX) / max(tCard.extentX, 1e-4f);
            float vLocal = dot(rel, tCard.axisY) / max(tCard.extentY, 1e-4f);
            if (abs(uLocal) <= 1.0f && abs(vLocal) <= 1.0f)
            {
                float2 cardUV = float2(uLocal * 0.5f + 0.5f, 0.5f - vLocal * 0.5f);
                bestUV = clamp(
                    tCard.atlasUVMin + cardUV * tCard.atlasUVSize,
                    tCard.atlasUVMin,
                    tCard.atlasUVMin + tCard.atlasUVSize);
                hasCandidate = true;
            }
        }
    }

    if (!hasCandidate)
    {
        return float3(0.0f, 0.0f, 0.0f);
    }

    outFound = true;
    return colorAtlas.SampleLevel(linClamp, bestUV, 0.0f).rgb;
}

#endif
