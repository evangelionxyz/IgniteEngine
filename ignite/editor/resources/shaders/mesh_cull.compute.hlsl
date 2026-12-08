// Copyright (c) 2026 Evangelion Manuhutu
// GPU-driven frustum + Max-Z Hi-Z occlusion culling for opaque static mesh batches.

struct CullMeshInstanceGPU
{
    float3 aabbMin;
    uint objectIndex;
    float3 aabbMax;
    uint batchIndex;
    uint batchBaseOffset;
    uint3 _pad;
};

struct DrawIndexedIndirectCmd
{
    uint indexCount;
    uint instanceCount;
    uint firstIndex;
    int  baseVertex;
    uint firstInstance;
};

cbuffer MeshCullParams : register(b0)
{
    float4 frustumPlanes[6];
    float4x4 viewProj;
    uint2 hizSize;
    uint maxHiZMip;
    uint instanceCount;
    uint enableHiZ;
    float hizBias;
    uint2 _pad;
};

StructuredBuffer<CullMeshInstanceGPU> t_Instances : register(t0);
Texture2D<float> t_HiZMaxPyramid : register(t1);
RWStructuredBuffer<uint> u_VisibleObjectIndices : register(u0);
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

bool IsHiZVisible(float3 bmin, float3 bmax)
{
    if (hizSize.x == 0u || hizSize.y == 0u)
        return true;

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
        float4 clip = mul(viewProj, float4(corner, 1.0f));
        if (clip.w <= 1e-4f)
            return true;
        float3 ndc = clip.xyz / clip.w;
        minNDC = min(minNDC, ndc.xy);
        maxNDC = max(maxNDC, ndc.xy);
        minDepth = min(minDepth, ndc.z);
    }

    float2 minUV = saturate(float2(minNDC.x * 0.5f + 0.5f, 0.5f - maxNDC.y * 0.5f));
    float2 maxUV = saturate(float2(maxNDC.x * 0.5f + 0.5f, 0.5f - minNDC.y * 0.5f));

    float2 rectPx = (maxUV - minUV) * float2(hizSize);
    float maxDim = max(rectPx.x, rectPx.y);
    uint mip = (uint)clamp(ceil(log2(max(maxDim, 1.0f))), 0.0f, float(maxHiZMip));
    uint2 mipSize = max(hizSize >> mip, uint2(1u, 1u));

    int2 p00 = clamp(int2(minUV * float2(mipSize)), int2(0, 0), int2(mipSize) - 1);
    int2 p11 = clamp(int2(maxUV * float2(mipSize)), int2(0, 0), int2(mipSize) - 1);
    float d00 = t_HiZMaxPyramid.Load(int3(p00.x, p00.y, mip)).r;
    float d10 = t_HiZMaxPyramid.Load(int3(p11.x, p00.y, mip)).r;
    float d01 = t_HiZMaxPyramid.Load(int3(p00.x, p11.y, mip)).r;
    float d11 = t_HiZMaxPyramid.Load(int3(p11.x, p11.y, mip)).r;
    float maxOccluderZ = max(max(d00, d10), max(d01, d11));

    return minDepth <= (maxOccluderZ + hizBias);
}

[numthreads(64, 1, 1)]
void main(uint3 DTid : SV_DispatchThreadID)
{
    uint idx = DTid.x;
    if (idx >= instanceCount)
        return;

    CullMeshInstanceGPU inst = t_Instances[idx];
    if (!IsAABBInFrustum(inst.aabbMin, inst.aabbMax))
        return;

    if (enableHiZ != 0u && !IsHiZVisible(inst.aabbMin, inst.aabbMax))
        return;

    uint localSlot = 0u;
    InterlockedAdd(u_DrawArgs[inst.batchIndex].instanceCount, 1u, localSlot);
    u_VisibleObjectIndices[inst.batchBaseOffset + localSlot] = inst.objectIndex;
}
