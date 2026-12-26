// Copyright (c) 2026 Evangelion Manuhutu
// Surface Cache GI debug visualization compute pass (modes 13..17).

#include "include/surface_cache.hlsli"

cbuffer SCGIDebugCB : register(b0, space0)
{
    float4x4          g_ViewInv;
    float4x4          g_ProjInv;
    float4            g_CameraPosAndMode;    // xyz = camPos, w = renderMode (13..17)
    uint4             g_OutputSizeAndAtlas;  // xy = outW/outH, z = albedoAtlasIdx, w = normalAtlasIdx
    uint4             g_AtlasExtra;          // x = emissiveIdx, y = depthIdx, z = finalRadIdx, w = scgiDiffuseIdx
    uint4             g_ProbeAtlasInfo;      // x = probeRadIdx, y = probeGridW, z = probeGridH, w = probeTileSize
    uint4             g_ProbeOctAndScale;    // x = octW, y = octH, z = asuint(scgiIntensity), w = hasProbeRad
    GlobalSDFParams   g_SDF;
    GPUTerrainSDFDesc g_Terrain;
};

StructuredBuffer<GPUSceneInstance> g_Instances    : register(t0, space0);
StructuredBuffer<GPUCardDesc>      g_Cards        : register(t1, space0);
StructuredBuffer<GPUSpatialCell>   g_SpatialCells : register(t2, space0);
StructuredBuffer<uint>             g_CellIndices  : register(t3, space0);

#ifdef TARGET_VULKAN
    [[vk::image_format("rgba16f")]]
#endif
RWTexture2D<float4> u_OutDebug : register(u0, space0);

SamplerState s_LinearClamp : register(s0, space0);
SamplerState s_LinearWrap  : register(s1, space0);

[numthreads(8, 8, 1)]
void main(uint3 DTid : SV_DispatchThreadID)
{
    uint outW = g_OutputSizeAndAtlas.x;
    uint outH = g_OutputSizeAndAtlas.y;
    if (DTid.x >= outW || DTid.y >= outH)
    {
        return;
    }

    float2 uv = (float2(DTid.xy) + 0.5f) / float2(max(outW, 1u), max(outH, 1u));
    int mode = int(g_CameraPosAndMode.w + 0.5f);

    // Mode 13: SCGI Atlas 2x2 split (TL=Albedo, TR=Normal, BL=Depth, BR=Emissive)
    if (mode == 13)
    {
        float2 qUV = frac(uv * 2.0f);
        float3 col = float3(0.0f, 0.0f, 0.0f);
        if (uv.x < 0.5f && uv.y < 0.5f)
        {
            Texture2D<float4> alb = ResourceDescriptorHeap[SafeBindlessIndex(g_OutputSizeAndAtlas.z)];
            col = alb.SampleLevel(s_LinearClamp, qUV, 0.0f).rgb;
        }
        else if (uv.x >= 0.5f && uv.y < 0.5f)
        {
            Texture2D<float2> nrm = ResourceDescriptorHeap[SafeBindlessIndex(g_OutputSizeAndAtlas.w)];
            col = OctDecode(nrm.SampleLevel(s_LinearClamp, qUV, 0.0f).rg) * 0.5f + 0.5f;
        }
        else if (uv.x < 0.5f && uv.y >= 0.5f)
        {
            Texture2D<float> dep = ResourceDescriptorHeap[SafeBindlessIndex(g_AtlasExtra.y)];
            float d = dep.SampleLevel(s_LinearClamp, qUV, 0.0f).r;
            col = float3(d, d, d);
        }
        else
        {
            Texture2D<float4> em = ResourceDescriptorHeap[SafeBindlessIndex(g_AtlasExtra.x)];
            col = em.SampleLevel(s_LinearClamp, qUV, 0.0f).rgb;
        }
        u_OutDebug[DTid.xy] = float4(col, 1.0f);
        return;
    }

    // Mode 14: Surface Cache Final Radiance atlas
    if (mode == 14)
    {
        Texture2D<float4> rad = ResourceDescriptorHeap[SafeBindlessIndex(g_AtlasExtra.z)];
        u_OutDebug[DTid.xy] = float4(rad.SampleLevel(s_LinearClamp, uv, 0.0f).rgb, 1.0f);
        return;
    }

    // Mode 16: Screen Probe octahedral radiance map laid out per screen tile
    if (mode == 16)
    {
        if (g_ProbeOctAndScale.w != 0u && g_ProbeAtlasInfo.y > 0u && g_ProbeAtlasInfo.z > 0u)
        {
            uint octW = max(g_ProbeOctAndScale.x, 1u);
            uint octH = max(g_ProbeOctAndScale.y, 1u);
            uint probeAtlasW = g_ProbeAtlasInfo.y * octW;
            uint probeAtlasH = g_ProbeAtlasInfo.z * octH;
            uint2 pPx = min(uint2(uv * float2(probeAtlasW, probeAtlasH)), uint2(probeAtlasW - 1u, probeAtlasH - 1u));
            Texture2D<float4> probeRadTex = ResourceDescriptorHeap[SafeBindlessIndex(g_ProbeAtlasInfo.x)];
            float4 s = probeRadTex.Load(int3(pPx, 0));
            float3 col = (s.a > 0.5f) ? s.rgb : float3(0.08f, 0.02f, 0.08f);
            u_OutDebug[DTid.xy] = float4(col, 1.0f);
        }
        else
        {
            u_OutDebug[DTid.xy] = float4(0.05f, 0.02f, 0.05f, 1.0f);
        }
        return;
    }

    // Mode 17: Upsampled pre-albedo SCGI diffuse irradiance (E / PI)
    if (mode == 17)
    {
        if (g_AtlasExtra.w != 0u)
        {
            float intensity = asfloat(g_ProbeOctAndScale.z);
            Texture2D<float4> diffTex = ResourceDescriptorHeap[SafeBindlessIndex(g_AtlasExtra.w)];
            float3 irr = max(diffTex.SampleLevel(s_LinearClamp, uv, 0.0f).rgb, float3(0.0f, 0.0f, 0.0f)) * max(intensity, 0.0f);
            u_OutDebug[DTid.xy] = float4(irr, 1.0f);
        }
        else
        {
            u_OutDebug[DTid.xy] = float4(0.0f, 0.0f, 0.0f, 1.0f);
        }
        return;
    }

    // Mode 15: Sphere-traced Global SDF + Surface Cache Albedo
    float4 ndc = float4(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f, 1.0f, 1.0f);
    float4 viewTarget = mul(g_ProjInv, ndc);
    float3 dirVS = normalize(viewTarget.xyz / max(abs(viewTarget.w), 1e-5f));
    float3 rayDir = normalize(mul((float3x3)g_ViewInv, dirVS));
    float3 rayOrigin = g_CameraPosAndMode.xyz;

    WorldRayHit hit = TraceWorldRay(rayOrigin, rayDir, 0.1f, 120.0f, 64u, g_SDF, s_LinearWrap);
    if (!hit.hit)
    {
        float skyT = saturate(rayDir.y * 0.5f + 0.5f);
        float3 sky = lerp(float3(0.08f, 0.10f, 0.14f), float3(0.28f, 0.45f, 0.72f), skyT);
        u_OutDebug[DTid.xy] = float4(sky, 1.0f);
        return;
    }

    bool foundCard = false;
    float3 cardAlbedo = SampleSurfaceCacheAtHit(
        hit.position, hit.normal, g_SDF, g_Terrain,
        g_Instances, g_Cards, g_SpatialCells, g_CellIndices,
        g_OutputSizeAndAtlas.z, g_AtlasExtra.y, s_LinearClamp, foundCard);

    float3 normalVis = hit.normal * 0.5f + 0.5f;
    float3 outColor = foundCard ? lerp(cardAlbedo, normalVis, 0.25f) : (normalVis * float3(1.0f, 0.75f, 0.65f));
    // Subtle cascade tinting along hit distance border
    float3 cascadeTint = (hit.cascadeIndex == 0) ? float3(1.0f, 1.0f, 1.0f)
        : ((hit.cascadeIndex == 1) ? float3(0.88f, 1.0f, 0.88f) : float3(0.88f, 0.90f, 1.0f));
    u_OutDebug[DTid.xy] = float4(outColor * cascadeTint, 1.0f);
}
