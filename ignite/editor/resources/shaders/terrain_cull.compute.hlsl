// Copyright (c) 2026 Evangelion Manuhutu
// Multi-stage GPU chunk culling: Frustum -> Distance -> Normal-Cone Horizon -> Max-Z Hi-Z Occlusion.

struct TerrainChunkCullInput
{
    float4 boundsMin;
    float4 boundsMax;
    float4 normalCone; // xyz = axis, w = sinHalfAngle
    uint4 meta;        // x = chunkIdx, y = indexCount, z = firstIndex, w = flags
};

struct DrawIndexedIndirectCmd
{
    uint indexCount;
    uint instanceCount;
    uint firstIndex;
    int  baseVertex;
    uint firstInstance;
};

cbuffer TerrainCullParams : register(b0)
{
    float4 frustumPlanes[6];
    float4x4 prevViewProj;
    float4 cameraPosAndMaxDist; // xyz = camPos, w = maxVisibleDist
    uint4 flagsAndCounts;       // x = chunkCount, y = enableHorizon, z = enableHiZ, w = hizMipCount
    uint2 hizSize;
    float hizBias;
    float _pad;
};

StructuredBuffer<TerrainChunkCullInput> t_Chunks : register(t0);
Texture2D<float> t_HiZMaxPyramid : register(t1);
RWStructuredBuffer<uint> u_VisibleChunkIndices : register(u0);
RWStructuredBuffer<DrawIndexedIndirectCmd> u_DrawArgs : register(u1);

bool IsAABBInFrustum(float3 bmin, float3 bmax)
{
    [unroll]
    for (int i = 0; i < 6; ++i)
    {
        float4 p = frustumPlanes[i];
        float3 posVertex = float3(
            p.x >= 0.0f ? bmax.x : bmin.x,
            p.y >= 0.0f ? bmax.y : bmin.y,
            p.z >= 0.0f ? bmax.z : bmin.z);
        if (dot(p.xyz, posVertex) + p.w < 0.0f)
            return false;
    }
    return true;
}

bool IsHorizonVisible(float3 bmin, float3 bmax, float3 coneAxis, float coneSinAngle, float3 camPos)
{
    if (coneSinAngle >= 0.999f)
        return true;

    // Never horizon-cull when camera is inside or near chunk AABB
    if (all(camPos >= bmin - 1.0f) && all(camPos <= bmax + 1.0f))
        return true;

    float3 center = 0.5f * (bmin + bmax);
    float3 toCam = normalize(camPos - center);
    return dot(toCam, coneAxis) >= -coneSinAngle;
}

bool IsHiZVisible(float3 bmin, float3 bmax)
{
    float2 minNDC = float2(1.0f, 1.0f);
    float2 maxNDC = float2(-1.0f, -1.0f);
    float minDepth = 1.0f;

    [unroll]
    for (int c = 0; c < 8; ++c)
    {
        float3 corner = float3(
            (c & 1) ? bmax.x : bmin.x,
            (c & 2) ? bmax.y : bmin.y,
            (c & 4) ? bmax.z : bmin.z);
        float4 clip = mul(prevViewProj, float4(corner, 1.0f));
        if (clip.w <= 1e-4f)
            return true; // Straddles near plane -> keep conservatively
        float3 ndc = clip.xyz / clip.w;
        minNDC = min(minNDC, ndc.xy);
        maxNDC = max(maxNDC, ndc.xy);
        minDepth = min(minDepth, ndc.z);
    }

    float2 minUV = saturate(float2(minNDC.x * 0.5f + 0.5f, 0.5f - maxNDC.y * 0.5f));
    float2 maxUV = saturate(float2(maxNDC.x * 0.5f + 0.5f, 0.5f - minNDC.y * 0.5f));

    float2 rectPx = (maxUV - minUV) * float2(hizSize);
    float maxDim = max(rectPx.x, rectPx.y);
    uint mip = (uint)clamp(ceil(log2(max(maxDim, 1.0f))), 0.0f, float(max(1u, flagsAndCounts.w) - 1u));
    uint2 mipSize = max(hizSize >> mip, uint2(1u, 1u));

    int2 p00 = clamp(int2(minUV * float2(mipSize)), int2(0, 0), int2(mipSize) - 1);
    int2 p11 = clamp(int2(maxUV * float2(mipSize)), int2(0, 0), int2(mipSize) - 1);
    float d00 = t_HiZMaxPyramid.Load(int3(p00.x, p00.y, mip)).r;
    float d10 = t_HiZMaxPyramid.Load(int3(p11.x, p00.y, mip)).r;
    float d01 = t_HiZMaxPyramid.Load(int3(p00.x, p11.y, mip)).r;
    float d11 = t_HiZMaxPyramid.Load(int3(p11.x, p11.y, mip)).r;
    float maxOccluderZ = max(max(d00, d10), max(d01, d11));

    // Standard Z [0,1]: chunk is occluded only if its nearest corner is strictly behind max occluder depth
    return minDepth <= (maxOccluderZ + hizBias);
}

[numthreads(64, 1, 1)]
void main(uint3 DTid : SV_DispatchThreadID)
{
    uint idx = DTid.x;
    if (idx >= flagsAndCounts.x)
        return;

    TerrainChunkCullInput ch = t_Chunks[idx];
    float3 bmin = ch.boundsMin.xyz;
    float3 bmax = ch.boundsMax.xyz;
    float3 closest = clamp(cameraPosAndMaxDist.xyz, bmin, bmax);
    float dist = length(cameraPosAndMaxDist.xyz - closest);

    if (dist > cameraPosAndMaxDist.w)
        return;
    if (!IsAABBInFrustum(bmin, bmax))
        return;
    if (flagsAndCounts.y != 0u && !IsHorizonVisible(bmin, bmax, ch.normalCone.xyz, ch.normalCone.w, cameraPosAndMaxDist.xyz))
        return;
    if (flagsAndCounts.z != 0u && !IsHiZVisible(bmin, bmax))
        return;

    uint slot = 0;
    InterlockedAdd(u_DrawArgs[0].instanceCount, 1u, slot);
    u_VisibleChunkIndices[slot] = ch.meta.x;
}
