// Copyright (c) 2026 Evangelion Manuhutu
// Top-down Terrain Surface Cache card fill shader (1 draw call directly into m_CaptureRT).

#include "include/binding_helpers.hlsli"
#include "include/sh.hlsli"

cbuffer TerrainCardParams : register(b0, space0)
{
    float3 cardCenter;
    float  extentZ;
    float2 cardExtentXY;
    float2 _pad0;
    float3 terrainOrigin;
    float  terrainWorldSize;
    float  terrainMaxHeight;
    uint   heightmapTexIndex;
    uint   splat0TexIndex;
    uint   splat1TexIndex;
    float4 layerTint0;
    float4 layerTint1;
    float4 layerTint2;
    float4 layerTint3;
};

SamplerState s_LinearClamp : register(s0, space0);

struct VSOut
{
    float4 position : SV_POSITION;
    float2 uv       : TEXCOORD;
};

struct CardPSOutput
{
    float4 albedo   : SV_TARGET0;
    float2 normal   : SV_TARGET1;
    float4 emissive : SV_TARGET2;
    float  depth    : SV_Depth;
};

float SampleTerrainHeight(float2 worldXZ)
{
    float2 uv = saturate((worldXZ - terrainOrigin.xz) / max(terrainWorldSize, 1e-4f));
    Texture2D<float4> hm = ResourceDescriptorHeap[SafeBindlessIndex(heightmapTexIndex)];
    return hm.SampleLevel(s_LinearClamp, uv, 0.0f).r * terrainMaxHeight + terrainOrigin.y;
}

CardPSOutput main(VSOut input)
{
    CardPSOutput o;
    float2 offsetXY = (input.uv * 2.0f - 1.0f) * cardExtentXY;
    // Card looks down (-Y) with axisX = +X, axisY = -Z
    float2 worldXZ = float2(cardCenter.x + offsetXY.x, cardCenter.z - offsetXY.y);
    float2 uv = (worldXZ - terrainOrigin.xz) / max(terrainWorldSize, 1e-4f);
    if (uv.x < 0.0f || uv.x > 1.0f || uv.y < 0.0f || uv.y > 1.0f)
    {
        discard;
    }

    float h = SampleTerrainHeight(worldXZ);
    float eps = max(terrainWorldSize / 256.0f, 0.25f);
    float hL = SampleTerrainHeight(worldXZ - float2(eps, 0.0f));
    float hR = SampleTerrainHeight(worldXZ + float2(eps, 0.0f));
    float hD = SampleTerrainHeight(worldXZ - float2(0.0f, eps));
    float hU = SampleTerrainHeight(worldXZ + float2(0.0f, eps));
    float3 N = normalize(float3(hL - hR, 2.0f * eps, hD - hU));

    float3 albedo = float3(0.32f, 0.36f, 0.24f);
    if (splat0TexIndex > 0u && splat0TexIndex < IGN_BINDLESS_MAX_DESCRIPTORS)
    {
        Texture2D<float4> s0 = ResourceDescriptorHeap[SafeBindlessIndex(splat0TexIndex)];
        float4 w = s0.SampleLevel(s_LinearClamp, saturate(uv), 0.0f);
        float wSum = max(w.x + w.y + w.z + w.w, 1e-4f);
        albedo = (layerTint0.rgb * w.x + layerTint1.rgb * w.y + layerTint2.rgb * w.z + layerTint3.rgb * w.w) / wSum;
    }

    // Ortho depth in [0, 1] from top of card box (cardCenter.y + extentZ) down to bottom (cardCenter.y - extentZ)
    float topY = cardCenter.y + extentZ;
    float d = saturate((topY - h) / max(2.0f * extentZ, 1e-3f));

    o.albedo = float4(saturate(albedo), 1.0f);
    o.normal = OctEncode(N);
    o.emissive = float4(0.0f, 0.0f, 0.0f, 1.0f);
    o.depth = d;
    return o;
}
