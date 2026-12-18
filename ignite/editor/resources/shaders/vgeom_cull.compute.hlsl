// Copyright (c) 2026 Evangelion Manuhutu
// GPU-driven Virtualized Geometry cluster culling (no Mesh Shaders required).
// Performs DAG screen-space error cut, frustum culling, backface cone culling,
// Max-Z Hi-Z occlusion culling, and HW Indirect vs SW Compute routing.

#include "include/scene.hlsli"

struct VirtualClusterGPU
{
    float3 boundCenter;
    float  boundRadius;

    float3 groupBoundCenter;
    float  groupBoundRadius;

    float3 coneAxis;
    float  coneCutoff;

    float3 aabbMin;
    uint   vertexOffset;

    float3 aabbMax;
    uint   triangleOffset;

    float  lodError;
    float  parentError;
    uint   vertexCount;
    uint   triangleCount;

    uint   lodLevel;
    uint   groupId;
    uint   materialIndex;
    uint   _pad;
};

struct VirtualClusterCandidateGPU
{
    uint objectIndex;
    uint clusterIndex;
    uint _pad0;
    uint _pad1;
};

struct VisibleClusterGPU
{
    uint objectIndex;
    uint clusterIndex;
};

struct DrawIndirectCmd
{
    uint vertexCount;
    uint instanceCount;
    uint firstVertex;
    uint firstInstance;
};

struct DispatchIndirectCmd
{
    uint threadGroupCountX;
    uint threadGroupCountY;
    uint threadGroupCountZ;
};

cbuffer VGeomCullParams : register(b0)
{
    float4   frustumPlanes[6];
    float4x4 viewProj;
    float4   cameraPosAndProjScaleY; // xyz = camera world pos, w = proj[1][1] * viewportHeight * 0.5
    uint2    hizSize;
    uint     maxHiZMip;
    uint     candidateCount;
    uint     enableHiZ;
    float    hizBias;
    float    errorThresholdPx;       // e.g. 1.0f px
    float    swMaxRectPx;            // e.g. 32.0f px (0 = force HW path for all clusters)
    uint     enableConeCull;
    uint     enableSWRaster;
    uint2    _pad;
};

StructuredBuffer<VirtualClusterCandidateGPU> t_Candidates   : register(t0);
StructuredBuffer<VirtualClusterGPU>          t_Clusters     : register(t1);
StructuredBuffer<Object>                     t_Objects      : register(t2);
Texture2D<float>                             t_HiZMaxPyramid : register(t3);

RWStructuredBuffer<VisibleClusterGPU>        u_VisibleHWClusters : register(u0);
RWStructuredBuffer<DrawIndirectCmd>          u_HWDrawArgs        : register(u1);
RWStructuredBuffer<VisibleClusterGPU>        u_VisibleSWClusters : register(u2);
RWStructuredBuffer<DispatchIndirectCmd>      u_SWDispatchArgs    : register(u3);

bool IsSphereInFrustum(float3 center, float radius)
{
    [unroll]
    for (int i = 0; i < 6; ++i)
    {
        float4 p = frustumPlanes[i];
        if (dot(p.xyz, center) + p.w < -radius)
            return false;
    }
    return true;
}

float ProjectErrorToPixels(float3 worldCenter, float worldRadius, float worldError)
{
    if (worldError <= 0.0f)
        return 0.0f;
    if (worldError >= 1e30f)
        return 1e30f;

    float dist = max(length(worldCenter - cameraPosAndProjScaleY.xyz) - worldRadius, 0.001f);
    return (worldError * cameraPosAndProjScaleY.w) / dist;
}

bool TestHiZAndScreenRect(float3 localMin, float3 localMax, float4x4 modelMat, out float2 outRectPx, out bool outCrossesNear)
{
    outRectPx = float2(1e6f, 1e6f);
    outCrossesNear = false;

    float2 minNDC = float2(1.0f, 1.0f);
    float2 maxNDC = float2(-1.0f, -1.0f);
    float  minDepth = 1.0f;

    float4x4 mvp = mul(viewProj, modelMat);

    [unroll]
    for (int c = 0; c < 8; ++c)
    {
        float3 corner = float3(
            (c & 1) ? localMax.x : localMin.x,
            (c & 2) ? localMax.y : localMin.y,
            (c & 4) ? localMax.z : localMin.z);
        float4 clip = mul(mvp, float4(corner, 1.0f));
        if (clip.w <= 1e-4f)
        {
            outCrossesNear = true;
            return true;
        }
        float3 ndc = clip.xyz / clip.w;
        minNDC = min(minNDC, ndc.xy);
        maxNDC = max(maxNDC, ndc.xy);
        minDepth = min(minDepth, ndc.z);
    }

    float2 minUV = saturate(float2(minNDC.x * 0.5f + 0.5f, 0.5f - maxNDC.y * 0.5f));
    float2 maxUV = saturate(float2(maxNDC.x * 0.5f + 0.5f, 0.5f - minNDC.y * 0.5f));
    outRectPx = (maxUV - minUV) * float2(hizSize);

    if (enableHiZ == 0u || hizSize.x == 0u || hizSize.y == 0u)
        return true;

    float maxDim = max(outRectPx.x, outRectPx.y);
    uint  mip = (uint)clamp(ceil(log2(max(maxDim, 1.0f))), 0.0f, float(maxHiZMip));
    uint2 mipSize = max(hizSize >> mip, uint2(1u, 1u));

    int2  p00 = clamp(int2(minUV * float2(mipSize)), int2(0, 0), int2(mipSize) - 1);
    int2  p11 = clamp(int2(maxUV * float2(mipSize)), int2(0, 0), int2(mipSize) - 1);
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
    if (idx >= candidateCount)
        return;

    VirtualClusterCandidateGPU cand = t_Candidates[idx];
    VirtualClusterGPU          cl   = t_Clusters[cand.clusterIndex];
    Object                     obj  = t_Objects[cand.objectIndex];

    // Extract uniform/max world scale from transform matrix columns.
    float sx = length(obj.transformMatrix._m00_m10_m20);
    float sy = length(obj.transformMatrix._m01_m11_m21);
    float sz = length(obj.transformMatrix._m02_m12_m22);
    float maxScale = max(sx, max(sy, sz));

    // 1. Crack-free DAG cut test using the shared parent group sphere.
    float3 worldGroupCenter = mul(obj.transformMatrix, float4(cl.groupBoundCenter, 1.0f)).xyz;
    float  worldGroupRadius = cl.groupBoundRadius * maxScale;
    float  selfErrorPx      = ProjectErrorToPixels(worldGroupCenter, worldGroupRadius, cl.lodError * maxScale);
    float  parentErrorPx    = ProjectErrorToPixels(worldGroupCenter, worldGroupRadius, cl.parentError * maxScale);

    if (selfErrorPx > errorThresholdPx || parentErrorPx <= errorThresholdPx)
        return;

    // 2. Frustum cull on cluster bounding sphere.
    float3 worldCenter = mul(obj.transformMatrix, float4(cl.boundCenter, 1.0f)).xyz;
    float  worldRadius = cl.boundRadius * maxScale;
    if (!IsSphereInFrustum(worldCenter, worldRadius))
        return;

    // 3. Perspective backface cone cull (sphere formulation from meshoptimizer).
    if (enableConeCull != 0u && cl.coneCutoff < 0.999f)
    {
        float3 worldConeAxis = normalize(mul((float3x3)obj.normalMatrix, cl.coneAxis));
        float3 toCluster = worldCenter - cameraPosAndProjScaleY.xyz;
        if (dot(toCluster, worldConeAxis) >= cl.coneCutoff * length(toCluster) + worldRadius)
            return;
    }

    // 4. Max-Z Hi-Z occlusion cull + screen-space bounding rect.
    float2 rectPx;
    bool   crossesNear;
    if (!TestHiZAndScreenRect(cl.aabbMin, cl.aabbMax, obj.transformMatrix, rectPx, crossesNear))
        return;

    VisibleClusterGPU vis;
    vis.objectIndex  = cand.objectIndex;
    vis.clusterIndex = cand.clusterIndex;

    // 5. Route small clusters to SW Compute Rasterizer, large/near clusters to HW Indirect Draw.
    bool useSW = (enableSWRaster != 0u) && (!crossesNear) && (max(rectPx.x, rectPx.y) <= swMaxRectPx);
    if (useSW)
    {
        uint slot = 0u;
        InterlockedAdd(u_SWDispatchArgs[0].threadGroupCountX, 1u, slot);
        u_VisibleSWClusters[slot] = vis;
    }
    else
    {
        uint slot = 0u;
        InterlockedAdd(u_HWDrawArgs[0].instanceCount, 1u, slot);
        u_VisibleHWClusters[slot] = vis;
    }
}
