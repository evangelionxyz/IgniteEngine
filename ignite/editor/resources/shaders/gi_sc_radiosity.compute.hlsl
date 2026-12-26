// Copyright (c) 2026 Evangelion Manuhutu
// Surface Cache GI multi-bounce radiosity compute pass (quarter-res probes: 1 probe per 4x4 texels).
// Traces cosine-weighted hemisphere rays against Global SDF, samples previous-frame FinalRadiance,
// temporally blends into u_IndirectLight, and runs an intra-tile 3x3 normal-aware filter.

#include "include/surface_cache.hlsli"

static const float kSCGI_PI = 3.14159265359f;

cbuffer SCRadiosityCB : register(b0, space0)
{
    GlobalSDFParams   g_SDF;
    GPUTerrainSDFDesc g_Terrain;
    float4            g_SkySH[9];
    int4              g_SkyParams;    // x = skyPrefilterCubeIdx, y = skyMipCount, z = enableIBL, w = raysPerProbe
    uint4             g_AtlasIndices; // x = normalAtlasIdx, y = depthAtlasIdx, z = finalRadianceAtlasIdx, w = atlasSize
    uint4             g_MiscParams;   // x = clearAll, y = frameIndex, z = unused, w = unused
};

StructuredBuffer<GPUSceneInstance>      g_Instances    : register(t0, space0);
StructuredBuffer<GPUCardDesc>           g_Cards        : register(t1, space0);
StructuredBuffer<GPUSpatialCell>        g_SpatialCells : register(t2, space0);
StructuredBuffer<uint>                  g_CellIndices  : register(t3, space0);
StructuredBuffer<SurfaceCacheBlockItem> g_Blocks       : register(t4, space0);

#ifdef TARGET_VULKAN
    #ifdef IGN_HAS_EXT_STORAGE_FORMATS
        [[vk::image_format("r11f_g11f_b10f")]]
    #else
        [[vk::image_format("rgba16f")]]
    #endif
#endif
RWTexture2D<float4> u_IndirectLight : register(u0, space0);

SamplerState s_LinearClamp : register(s0, space0);
SamplerState s_LinearWrap  : register(s1, space0);

groupshared float3 gs_Irradiance[8][8];
groupshared float3 gs_Normal[8][8];
groupshared float  gs_Valid[8][8];

[numthreads(8, 8, 1)]
void main(uint3 Gid : SV_GroupID, uint3 GTid : SV_GroupThreadID, uint3 DTid : SV_DispatchThreadID)
{
    uint atlasSize = g_AtlasIndices.w;
    if (g_MiscParams.x != 0u)
    {
        if (DTid.x < atlasSize && DTid.y < atlasSize)
        {
            u_IndirectLight[DTid.xy] = float4(0.0f, 0.0f, 0.0f, 1.0f);
        }
        return;
    }

    SurfaceCacheBlockItem blk = g_Blocks[Gid.x];
    uint2 probeLocal = uint2(blk.localOffsetX, blk.localOffsetY) + GTid.xy;
    uint2 probeBasePx = uint2(blk.tileX, blk.tileY) + probeLocal * 4u;
    uint probesPerTile = max(blk.tileSize / 4u, 1u);

    bool inTile = (probeLocal.x < probesPerTile) && (probeLocal.y < probesPerTile)
        && (probeBasePx.x < atlasSize) && (probeBasePx.y < atlasSize);

    Texture2D<float> depthAtlas = ResourceDescriptorHeap[SafeBindlessIndex(g_AtlasIndices.y)];
    Texture2D<float2> normalAtlas = ResourceDescriptorHeap[SafeBindlessIndex(g_AtlasIndices.x)];

    float3 probeE = float3(0.0f, 0.0f, 0.0f);
    float3 probeN = float3(0.0f, 1.0f, 0.0f);
    float probeValid = 0.0f;
    uint2 chosenPx = min(probeBasePx + uint2(1u, 1u), uint2(atlasSize - 1u, atlasSize - 1u));
    float chosenDepth = 1.0f;

    if (inTile)
    {
        GPUCardDesc card = g_Cards[blk.cardIndex];
        if ((card.atlasPagePacked & (1u << 31)) != 0u)
        {
            // Check center-ish (1,1) first, then scan the 4x4 texel footprint
            float dCenter = depthAtlas.Load(int3(chosenPx, 0)).r;
            if (dCenter < 0.9999f)
            {
                chosenDepth = dCenter;
                probeValid = 1.0f;
            }
            else
            {
                [loop]
                for (uint dy = 0u; dy < 4u && probeValid < 0.5f; ++dy)
                {
                    for (uint dx = 0u; dx < 4u; ++dx)
                    {
                        uint2 p = probeBasePx + uint2(dx, dy);
                        if (p.x >= atlasSize || p.y >= atlasSize)
                            continue;
                        float d = depthAtlas.Load(int3(p, 0)).r;
                        if (d < 0.9999f)
                        {
                            chosenPx = p;
                            chosenDepth = d;
                            probeValid = 1.0f;
                            break;
                        }
                    }
                }
            }

            if (probeValid > 0.5f)
            {
                probeN = OctDecode(normalAtlas.Load(int3(chosenPx, 0)).rg);
                float invTile = 1.0f / float(max(blk.tileSize, 1u));
                float2 cardUV = (float2(chosenPx - uint2(blk.tileX, blk.tileY)) + 0.5f) * invTile;
                float3 worldPos = ReconstructCardWorldPos(card, cardUV, chosenDepth);

                float3 T, B;
                SCGIBuildOrthonormalBasis(probeN, T, B);

                int casIdx = SelectGlobalSDFCascade(worldPos, g_SDF);
                float voxelSize = (casIdx >= 0) ? g_SDF.cascadeOriginAndVoxelSize[casIdx].w : g_SDF.cascadeOriginAndVoxelSize[0].w;
                float bias = max(voxelSize * 1.5f, 0.12f);
                float3 rayOrigin = worldPos + probeN * bias;

                uint rayCount = clamp(uint(max(g_SkyParams.w, 1)), 1u, 8u);
                float3 sumRad = float3(0.0f, 0.0f, 0.0f);
                uint2 salt = uint2(chosenPx.x ^ (g_MiscParams.y * 1973u), chosenPx.y ^ (g_MiscParams.y * 9277u));

                [loop]
                for (uint r = 0u; r < rayCount; ++r)
                {
                    float2 u = SCGIR2Sequence(r + (g_MiscParams.y & 63u) * 8u, salt);
                    float3 localDir = SCGICosineSampleHemisphere(u);
                    float3 rayDir = normalize(T * localDir.x + B * localDir.y + probeN * localDir.z);

                    WorldRayHit hit = TraceWorldRay(rayOrigin, rayDir, bias * 0.5f, 48.0f, 24u, g_SDF, s_LinearWrap);
                    float3 rad = float3(0.0f, 0.0f, 0.0f);
                    if (hit.hit)
                    {
                        bool foundCard = false;
                        float3 hitRad = SampleSurfaceCacheAtHit(
                            hit.position, hit.normal, g_SDF, g_Terrain,
                            g_Instances, g_Cards, g_SpatialCells, g_CellIndices,
                            g_AtlasIndices.z, g_AtlasIndices.y, s_LinearClamp, foundCard);
                        if (foundCard)
                        {
                            rad = hitRad;
                        }
                        else if (g_SkyParams.z != 0)
                        {
                            rad = SampleSCGISkyRadiance(hit.normal, g_SkyParams.x, g_SkyParams.y, g_SkySH, s_LinearClamp) * 0.35f;
                        }
                    }
                    else if (g_SkyParams.z != 0)
                    {
                        rad = SampleSCGISkyRadiance(rayDir, g_SkyParams.x, g_SkyParams.y, g_SkySH, s_LinearClamp);
                    }

                    // Clamp fireflies to avoid blowing up multi-bounce feedback
                    sumRad += min(max(rad, float3(0.0f, 0.0f, 0.0f)), float3(16.0f, 16.0f, 16.0f));
                }

                // Cosine-weighted hemisphere estimator: E_indirect = PI * mean(L_i)
                float3 newE = (sumRad / float(rayCount)) * kSCGI_PI;

                float3 prevE = u_IndirectLight[chosenPx].rgb;
                bool resetHist = ((blk.flags & 1u) != 0u) || !all(isfinite(prevE));
                float alpha = resetHist ? 1.0f : 0.10f;
                probeE = lerp(max(prevE, float3(0.0f, 0.0f, 0.0f)), newE, alpha);
            }
        }
    }

    gs_Irradiance[GTid.y][GTid.x] = probeE;
    gs_Normal[GTid.y][GTid.x] = probeN;
    gs_Valid[GTid.y][GTid.x] = probeValid;

    GroupMemoryBarrierWithGroupSync();

    if (!inTile)
    {
        return;
    }

    // 3x3 intra-tile normal-aware spatial filter
    float3 filteredE = float3(0.0f, 0.0f, 0.0f);
    if (probeValid > 0.5f)
    {
        float wSum = 0.0f;
        [unroll]
        for (int oy = -1; oy <= 1; ++oy)
        {
            [unroll]
            for (int ox = -1; ox <= 1; ++ox)
            {
                int nx = int(GTid.x) + ox;
                int ny = int(GTid.y) + oy;
                if (nx < 0 || ny < 0 || nx >= 8 || ny >= 8)
                    continue;

                float nv = gs_Valid[ny][nx];
                if (nv < 0.5f)
                    continue;

                float nAlign = saturate(dot(probeN, gs_Normal[ny][nx]));
                float w = (ox == 0 && oy == 0) ? 2.0f : ((ox == 0 || oy == 0) ? 1.0f : 0.5f);
                w *= pow(max(nAlign, 0.0f), 4.0f);
                filteredE += gs_Irradiance[ny][nx] * w;
                wSum += w;
            }
        }
        filteredE = (wSum > 1e-4f) ? (filteredE / wSum) : probeE;
        filteredE = clamp(filteredE, float3(0.0f, 0.0f, 0.0f), float3(64000.0f, 64000.0f, 64000.0f));
    }

    // Scatter filtered irradiance to all valid texels of the 4x4 probe footprint
    [unroll]
    for (uint dy = 0u; dy < 4u; ++dy)
    {
        [unroll]
        for (uint dx = 0u; dx < 4u; ++dx)
        {
            uint2 p = probeBasePx + uint2(dx, dy);
            if (p.x >= atlasSize || p.y >= atlasSize)
                continue;
            float d = depthAtlas.Load(int3(p, 0)).r;
            float3 outVal = (d < 0.9999f && probeValid > 0.5f) ? filteredE : float3(0.0f, 0.0f, 0.0f);
            u_IndirectLight[p] = float4(outVal, 1.0f);
        }
    }
}
