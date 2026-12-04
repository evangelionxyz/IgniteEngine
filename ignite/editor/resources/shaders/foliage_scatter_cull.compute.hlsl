// Copyright (c) 2026 Evangelion Manuhutu
#include "include/binding_helpers.hlsli"

struct FoliageInstanceGPU
{
    float4 posAndScale;
    float4 rotYawTiltFade;
    float4 terrainUVAndTint;
};

struct DrawIndexedIndirectCmd
{
    uint indexCount;
    uint instanceCount;
    uint firstIndex;
    int  baseVertex;
    uint firstInstance;
};

cbuffer FoliageScatterParams : register(b0)
{
    float4 chunkBoundsXZ;       // minX, minZ, maxX, maxZ
    float4 terrainSizeAndH;     // worldSize, maxHeight, gridNX, gridNZ
    float4 scaleRangeAndDist;   // minScale, maxScale, maxDrawDist, density
    float4 filterSlopeH;        // minSlopeDeg, maxSlopeDeg, minHNorm, maxHNorm
    float4 cameraPosAndFade;    // camPos.xyz, fadeRange
    float4 frustumPlanes[6];
    uint4  indicesAndFlags;     // heightmapIdx, foliageMaskIdx, typeIdx, maxInstances
};

RWStructuredBuffer<FoliageInstanceGPU> u_OutInstances : register(u0);
RWStructuredBuffer<DrawIndexedIndirectCmd> u_DrawArgs : register(u1);
SamplerState s_LinearClamp : register(s0);

uint HashU32(uint x)
{
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

float HashF01(uint s)
{
    return float(HashU32(s) & 0x00FFFFFFu) / 16777216.0f;
}

bool IsPointInFrustum(float3 p, float radius)
{
    [unroll]
    for (int i = 0; i < 6; ++i)
    {
        if (dot(frustumPlanes[i].xyz, p) + frustumPlanes[i].w < -radius)
            return false;
    }
    return true;
}

[numthreads(8, 8, 1)]
void main(uint3 DTid : SV_DispatchThreadID)
{
    uint nx = (uint)max(1.0f, terrainSizeAndH.z);
    uint nz = (uint)max(1.0f, terrainSizeAndH.w);
    if (DTid.x >= nx || DTid.y >= nz)
        return;

    uint seed = HashU32((DTid.x * 83492791u) ^ (DTid.y * 2971215073u) ^ (indicesAndFlags.z * 2654435761u));
    float jx = HashF01(seed + 1u);
    float jz = HashF01(seed + 2u);

    float lx = lerp(chunkBoundsXZ.x, chunkBoundsXZ.z, (float(DTid.x) + jx) / float(nx));
    float lz = lerp(chunkBoundsXZ.y, chunkBoundsXZ.w, (float(DTid.y) + jz) / float(nz));

    float worldSize = max(1.0f, terrainSizeAndH.x);
    float2 uv = saturate((float2(lx, lz) + worldSize * 0.5f) / worldSize);

    if (indicesAndFlags.y > 0u)
    {
        Texture2D maskTex = ResourceDescriptorHeap[SafeBindlessIndex(indicesAndFlags.y)];
        float maskVal = maskTex.SampleLevel(s_LinearClamp, uv, 0).r;
        if (HashF01(seed + 3u) > maskVal)
            return;
    }

    float ly = 0.0f;
    float normalY = 1.0f;
    if (indicesAndFlags.x > 0u)
    {
        Texture2D hTex = ResourceDescriptorHeap[SafeBindlessIndex(indicesAndFlags.x)];
        ly = hTex.SampleLevel(s_LinearClamp, uv, 0).r * terrainSizeAndH.y;
        float texel = 1.0f / 512.0f;
        float hL = hTex.SampleLevel(s_LinearClamp, uv + float2(-texel, 0.0f), 0).r * terrainSizeAndH.y;
        float hR = hTex.SampleLevel(s_LinearClamp, uv + float2( texel, 0.0f), 0).r * terrainSizeAndH.y;
        float hD = hTex.SampleLevel(s_LinearClamp, uv + float2(0.0f, -texel), 0).r * terrainSizeAndH.y;
        float hU = hTex.SampleLevel(s_LinearClamp, uv + float2(0.0f,  texel), 0).r * terrainSizeAndH.y;
        float stepW = worldSize * texel;
        float3 n = normalize(float3(hL - hR, 2.0f * stepW, hD - hU));
        normalY = n.y;
    }

    float slopeDeg = degrees(acos(saturate(normalY)));
    if (slopeDeg < filterSlopeH.x || slopeDeg > filterSlopeH.y)
        return;

    float hNorm = (terrainSizeAndH.y > 1e-4f) ? saturate(ly / terrainSizeAndH.y) : 0.0f;
    if (hNorm < filterSlopeH.z || hNorm > filterSlopeH.w)
        return;

    float3 pos = float3(lx, ly, lz);
    float dist = length(pos - cameraPosAndFade.xyz);
    if (dist > scaleRangeAndDist.z)
        return;
    if (!IsPointInFrustum(pos, 2.0f))
        return;

    float fadeStart = max(1.0f, scaleRangeAndDist.z - max(1.0f, cameraPosAndFade.w));
    float fade = 1.0f - saturate((dist - fadeStart) / max(1.0f, cameraPosAndFade.w));
    float scale = lerp(scaleRangeAndDist.x, scaleRangeAndDist.y, HashF01(seed + 4u));
    float yaw = HashF01(seed + 5u) * 6.2831853f;

    uint slot = 0;
    InterlockedAdd(u_DrawArgs[0].instanceCount, 1u, slot);
    if (slot >= indicesAndFlags.w)
        return;

    FoliageInstanceGPU inst;
    inst.posAndScale = float4(pos, scale);
    inst.rotYawTiltFade = float4(yaw, 0.0f, fade, float(indicesAndFlags.z));
    inst.terrainUVAndTint = float4(uv, normalY, HashF01(seed + 6u) * 6.2831853f);
    u_OutInstances[slot] = inst;
}
