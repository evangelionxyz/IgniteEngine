// Copyright (c) 2026 Evangelion Manuhutu
// Surface Cache GI direct lighting compute pass (8x8 pixel block work items).
// Evaluates world-space directional sun (CSM or SDF shadow ray) and local point/spot lights.

#include "include/scene.hlsli"
#include "include/shadow.hlsli"
#include "include/surface_cache.hlsli"

cbuffer SCDirectCB : register(b0, space0)
{
    GlobalSDFParams g_SDF;
    float4          g_SunColor;          // rgb = color, a = intensity
    float4          g_SunDirection;      // xyz = direction toward sun
    int4            g_LightCounts;       // x = numPointLights, y = numSpotLights, z = staticShadowCubeIdx, w = dynShadowCubeIdx
    uint4           g_AtlasIndices;      // x = normalAtlasIdx, y = depthAtlasIdx, z = atlasSize, w = clearAll
    uint4           g_ShadowParams;      // x = localShadowRes, y = shadowQualityLevel, z = hasCSM, w = frameIndex
};

cbuffer CSMBuffer : register(b1, space0) { CascadesShadows g_CSM; }
cbuffer PointLightCB : register(b2, space0) { PointLight g_PointLights[MAX_POINT_LIGHTS]; }
cbuffer SpotLightCB : register(b3, space0) { SpotLight g_SpotLights[MAX_SPOT_LIGHTS]; }

StructuredBuffer<GPUCardDesc>           g_Cards  : register(t0, space0);
StructuredBuffer<SurfaceCacheBlockItem> g_Blocks : register(t1, space0);
Texture2DArray                          t_CSMShadowMap : register(t2, space0);

#ifdef TARGET_VULKAN
    #ifdef IGN_HAS_EXT_STORAGE_FORMATS
        [[vk::image_format("r11f_g11f_b10f")]]
    #else
        [[vk::image_format("rgba16f")]]
    #endif
#endif
RWTexture2D<float4> u_DirectLight : register(u0, space0);

SamplerState s_LinearClamp   : register(s0, space0);
SamplerState s_LinearWrap    : register(s1, space0);
SamplerState s_ShadowSampler : register(s2, space0);

[numthreads(8, 8, 1)]
void main(uint3 Gid : SV_GroupID, uint3 GTid : SV_GroupThreadID, uint3 DTid : SV_DispatchThreadID)
{
    uint atlasSize = g_AtlasIndices.z;
    if (g_AtlasIndices.w != 0u)
    {
        if (DTid.x < atlasSize && DTid.y < atlasSize)
        {
            u_DirectLight[DTid.xy] = float4(0.0f, 0.0f, 0.0f, 1.0f);
        }
        return;
    }

    SurfaceCacheBlockItem blk = g_Blocks[Gid.x];
    uint2 px = uint2(blk.tileX + blk.localOffsetX + GTid.x, blk.tileY + blk.localOffsetY + GTid.y);
    if (px.x >= atlasSize || px.y >= atlasSize)
    {
        return;
    }

    GPUCardDesc card = g_Cards[blk.cardIndex];
    if ((card.atlasPagePacked & (1u << 31)) == 0u)
    {
        u_DirectLight[px] = float4(0.0f, 0.0f, 0.0f, 1.0f);
        return;
    }

    Texture2D<float> depthAtlas = ResourceDescriptorHeap[SafeBindlessIndex(g_AtlasIndices.y)];
    float depth01 = depthAtlas.Load(int3(px, 0)).r;
    if (depth01 >= 0.9999f)
    {
        u_DirectLight[px] = float4(0.0f, 0.0f, 0.0f, 1.0f);
        return;
    }

    Texture2D<float2> normalAtlas = ResourceDescriptorHeap[SafeBindlessIndex(g_AtlasIndices.x)];
    float3 N = OctDecode(normalAtlas.Load(int3(px, 0)).rg);

    float invTile = 1.0f / float(max(blk.tileSize, 1u));
    float2 cardUV = (float2(blk.localOffsetX + GTid.x, blk.localOffsetY + GTid.y) + 0.5f) * invTile;
    float3 worldPos = ReconstructCardWorldPos(card, cardUV, depth01);

    float3 directE = float3(0.0f, 0.0f, 0.0f);

    // Directional / Sun Light (world-space CSM cascade selection, independent of camera frustum Z)
    float3 sunDir = g_SunDirection.xyz;
    float sunLenSq = dot(sunDir, sunDir);
    if (sunLenSq > 1e-6f && g_SunColor.a > 1e-4f)
    {
        sunDir *= rsqrt(sunLenSq);
        float sunNdotL = dot(N, sunDir);
        if (sunNdotL > 0.0f)
        {
            float shadowVis = 1.0f;
            int chosenCascade = -1;
            if (g_ShadowParams.z != 0u && g_CSM.shadowStrength > 0.001f)
            {
                [unroll]
                for (int c = 0; c < NUM_CASCADES; ++c)
                {
                    float4 ls = mul(g_CSM.lightViewProjection[c], float4(worldPos, 1.0f));
                    if (ls.w > 1e-4f)
                    {
                        float3 ndc = ls.xyz / ls.w;
                        if (abs(ndc.x) <= 0.98f && abs(ndc.y) <= 0.98f && ndc.z >= 0.005f && ndc.z <= 0.995f)
                        {
                            chosenCascade = c;
                            break;
                        }
                    }
                }
            }

            if (chosenCascade >= 0)
            {
                shadowVis = SampleCascadePCF(
                    g_CSM, t_CSMShadowMap, s_ShadowSampler,
                    chosenCascade, worldPos, N, sunDir, float2(px), false);
            }
            else if (GetActiveCascadeCount(g_SDF) > 0)
            {
                int casIdx = SelectGlobalSDFCascade(worldPos, g_SDF);
                float voxelSize = (casIdx >= 0) ? g_SDF.cascadeOriginAndVoxelSize[casIdx].w : g_SDF.cascadeOriginAndVoxelSize[0].w;
                float bias = max(voxelSize * 1.5f, 0.15f);
                WorldRayHit sh = TraceWorldRay(worldPos + N * bias, sunDir, bias, 32.0f, 12u, g_SDF, s_LinearWrap);
                if (sh.hit)
                {
                    shadowVis = 0.0f;
                }
            }

            directE += g_SunColor.rgb * (g_SunColor.a * sunNdotL * shadowVis);
        }
    }

    int staticCubeIdx = g_LightCounts.z;
    int dynCubeIdx = g_LightCounts.w;
    float localShadowRes = float(max(g_ShadowParams.x, 64u));
    int localShadowQuality = int(min(g_ShadowParams.y, 1u));

    // Point Lights
    int numPoint = clamp(g_LightCounts.x, 0, MAX_POINT_LIGHTS);
    [loop]
    for (int pi = 0; pi < numPoint; ++pi)
    {
        float3 lightPos = g_PointLights[pi].positionAndRange.xyz;
        float range = max(g_PointLights[pi].positionAndRange.w, 1e-4f);
        float3 lightVec = lightPos - worldPos;
        float d = length(lightVec);
        if (d > range || d < 1e-5f)
            continue;

        float3 toLight = lightVec / d;
        float ndl = dot(N, toLight);
        if (ndl <= 0.0f)
            continue;

        float localShadow = SampleLocalPointOrSpotShadow(
            staticCubeIdx, dynCubeIdx, s_LinearClamp,
            g_PointLights[pi].shadowParams, lightPos, range,
            worldPos, N, float2(px), localShadowRes, localShadowQuality);
        if (localShadow <= 1e-4f)
            continue;

        float constAtt = g_PointLights[pi].attenuation.x;
        float linAtt = g_PointLights[pi].attenuation.y;
        float quadAtt = g_PointLights[pi].attenuation.z;
        float atten = 1.0f / max(constAtt + linAtt * d + quadAtt * (d * d), 1e-4f);
        atten *= saturate(1.0f - (d / range));
        directE += g_PointLights[pi].color.rgb * (g_PointLights[pi].color.a * atten * ndl * localShadow);
    }

    // Spot Lights
    int numSpot = clamp(g_LightCounts.y, 0, MAX_SPOT_LIGHTS);
    [loop]
    for (int si = 0; si < numSpot; ++si)
    {
        float3 lightPos = g_SpotLights[si].positionAndRange.xyz;
        float range = max(g_SpotLights[si].positionAndRange.w, 1e-4f);
        float3 spotDir = g_SpotLights[si].directionAndAngle.xyz;
        float cosOuter = g_SpotLights[si].directionAndAngle.w;
        float3 lightVec = lightPos - worldPos;
        float d = length(lightVec);
        if (d > range || d < 1e-5f)
            continue;

        float3 toLight = lightVec / d;
        float ndl = dot(N, toLight);
        if (ndl <= 0.0f)
            continue;

        float theta = dot(-toLight, spotDir);
        if (theta < cosOuter)
            continue;

        float localShadow = SampleLocalPointOrSpotShadow(
            staticCubeIdx, dynCubeIdx, s_LinearClamp,
            g_SpotLights[si].shadowParams, lightPos, range,
            worldPos, N, float2(px), localShadowRes, localShadowQuality);
        if (localShadow <= 1e-4f)
            continue;

        float constAtt = g_SpotLights[si].attenuation.x;
        float linAtt = g_SpotLights[si].attenuation.y;
        float quadAtt = g_SpotLights[si].attenuation.z;
        float cosInner = g_SpotLights[si].attenuation.w;
        float atten = 1.0f / max(constAtt + linAtt * d + quadAtt * (d * d), 1e-4f);
        atten *= saturate(1.0f - (d / range));
        atten *= saturate((theta - cosOuter) / max(0.0001f, cosInner - cosOuter));
        directE += g_SpotLights[si].color.rgb * (g_SpotLights[si].color.a * atten * ndl * localShadow);
    }

    directE = clamp(directE, float3(0.0f, 0.0f, 0.0f), float3(64000.0f, 64000.0f, 64000.0f));
    u_DirectLight[px] = float4(directE, 1.0f);
}
