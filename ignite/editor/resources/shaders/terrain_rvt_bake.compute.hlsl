// Copyright (c) 2026 Evangelion Manuhutu
#include "include/binding_helpers.hlsli"

cbuffer RVTBakeParams : register(b0)
{
    uint2 physPageOrigin;
    uint2 virtualPageCoord;
    uint pageSize;
    uint virtualPagesPerSide;
    float worldSize;
    float maxHeight;
    float4 layerTints[4];
    float4 layerRoughness; // x, y, z, w = roughness for layers 0..3
};

Texture2D<float4> t_Splat0 : register(t0);
Texture2D<float4> t_Splat1 : register(t1);
Texture2D<float> t_Heightmap : register(t2);
SamplerState s_LinearClamp : register(s0);

#ifdef TARGET_VULKAN
    [[vk::image_format("rgba8")]]
#endif
RWTexture2D<float4> u_OutAlbedoRoughness : register(u0);

#ifdef TARGET_VULKAN
    [[vk::image_format("rgba8")]]
#endif
RWTexture2D<float4> u_OutNormalAO : register(u1);

[numthreads(8, 8, 1)]
void main(uint3 DTid : SV_DispatchThreadID)
{
    if (DTid.x >= pageSize || DTid.y >= pageSize)
        return;

    float2 localUV = (float2(DTid.xy) + 0.5f) / float(pageSize);
    float2 terrainUV = (float2(virtualPageCoord) + localUV) / float(max(1u, virtualPagesPerSide));

    float4 w0 = t_Splat0.SampleLevel(s_LinearClamp, terrainUV, 0);
    float wSum = max(w0.x + w0.y + w0.z + w0.w, 1e-4f);
    w0 /= wSum;

    float3 albedo =
        w0.x * layerTints[0].rgb +
        w0.y * layerTints[1].rgb +
        w0.z * layerTints[2].rgb +
        w0.w * layerTints[3].rgb;

    // Fallback default weights if layerTints are all zeroed
    if (dot(albedo, float3(1.0f, 1.0f, 1.0f)) < 1e-4f)
    {
        albedo =
            w0.x * float3(0.28f, 0.45f, 0.16f) +
            w0.y * float3(0.42f, 0.36f, 0.25f) +
            w0.z * float3(0.48f, 0.47f, 0.45f) +
            w0.w * float3(0.85f, 0.88f, 0.92f);
    }

    float roughness = clamp(dot(w0, max(layerRoughness, float4(0.35f, 0.45f, 0.65f, 0.85f))), 0.04f, 1.0f);

    uint hmW = 1, hmH = 1;
    t_Heightmap.GetDimensions(hmW, hmH);
    float2 texel = 1.0f / float2(max(2u, hmW), max(2u, hmH));
    float hL = t_Heightmap.SampleLevel(s_LinearClamp, terrainUV - float2(texel.x, 0.0f), 0);
    float hR = t_Heightmap.SampleLevel(s_LinearClamp, terrainUV + float2(texel.x, 0.0f), 0);
    float hD = t_Heightmap.SampleLevel(s_LinearClamp, terrainUV - float2(0.0f, texel.y), 0);
    float hU = t_Heightmap.SampleLevel(s_LinearClamp, terrainUV + float2(0.0f, texel.y), 0);
    float hC = t_Heightmap.SampleLevel(s_LinearClamp, terrainUV, 0);

    float worldStep = max(worldSize, 1.0f) * texel.x;
    float3 n = normalize(float3((hL - hR) * maxHeight, 2.0f * worldStep, (hD - hU) * maxHeight));
    float avgNeighbors = 0.25f * (hL + hR + hD + hU);
    float ao = saturate(1.0f - max(0.0f, avgNeighbors - hC) * 4.0f);

    uint2 dstPx = physPageOrigin + DTid.xy;
    u_OutAlbedoRoughness[dstPx] = float4(albedo, roughness);
    u_OutNormalAO[dstPx] = float4(n * 0.5f + 0.5f, ao);
}
