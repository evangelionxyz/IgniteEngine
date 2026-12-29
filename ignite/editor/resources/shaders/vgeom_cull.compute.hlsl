// Copyright (c) 2026 Evangelion Manuhutu
// GPU-driven Virtualized Geometry cluster culling (no Mesh Shaders required).
// Supports exact crack-free two-sphere DAG cuts, frustum culling, backface cone culling,
// Max-Z Hi-Z occlusion culling, Two-Pass Hi-Z re-testing, and HW Indirect vs SW Compute routing.

#include "include/scene.hlsli"
#include "include/vgeom_common.hlsli"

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

cbuffer VGeomCullParams : register(b0, space0)
{
    float4   frustumPlanes[6];
    float4x4 viewProj;
    float4   cameraPosAndProjScaleY; // xyz = camera world pos, w = abs(proj[1][1]) * viewportHeight * 0.5
    uint2    hizSize;
    uint     maxHiZMip;
    uint     candidateCount;
    uint     enableHiZ;
    float    hizBias;
    float    errorThresholdPx;       // e.g. 1.0f px
    float    swMaxRectPx;            // e.g. 32.0f px (0 = force HW path for all clusters)
    uint     enableConeCull;
    uint     enableSWRaster;
    uint     passMode;               // 0 = Pass 1 (initial cull), 1 = Pass 2 (re-test occluded)
    uint     twoPassHiZ;
    uint     maxVisibleHW;
    uint     maxVisibleSW;
    uint     maxOccluded;
    uint     _pad;
};

StructuredBuffer<VirtualClusterCandidateGPU> t_Candidates    : register(t0, space0);
StructuredBuffer<VirtualClusterGPU>          t_Clusters      : register(t1, space0);
StructuredBuffer<Object>                     t_Objects       : register(t2, space0);
Texture2D<float>                             t_HiZMaxPyramid : register(t3, space0);

RWStructuredBuffer<VisibleClusterGPU>        u_VisibleHWClusters  : register(u0, space0);
RWStructuredBuffer<DrawIndirectCmd>          u_HWDrawArgs         : register(u1, space0); // [0]=Pass1, [1]=Pass2
RWStructuredBuffer<VisibleClusterGPU>        u_VisibleSWClusters  : register(u2, space0);
RWStructuredBuffer<DispatchIndirectCmd>      u_SWDispatchArgs     : register(u3, space0); // [0]=Pass1, [1]=Pass2
RWStructuredBuffer<uint>                     u_OccludedCandidates : register(u4, space0);
RWStructuredBuffer<uint>                     u_Counters           : register(u5, space0); // [0]=totalHW, [1]=totalSW, [2]=occludedCount
RWStructuredBuffer<uint>                     u_Pass2HWRemap       : register(u6, space0);
RWStructuredBuffer<uint>                     u_Pass2SWRemap       : register(u7, space0);
RWStructuredBuffer<DispatchIndirectCmd>      u_Pass2CullArgs      : register(u8, space0);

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
    float2 screenSize = (hizSize.x > 0u && hizSize.y > 0u) ? float2(hizSize) : float2(1280.0f, 720.0f);
    outRectPx = (maxUV - minUV) * screenSize;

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

void EmitVisibleCluster(VisibleClusterGPU vis, bool useSW, bool isPass2)
{
    if (useSW)
    {
        uint totalSlot = 0u;
        InterlockedAdd(u_Counters[1], 1u, totalSlot);
        if (totalSlot >= maxVisibleSW)
            return;
        u_VisibleSWClusters[totalSlot] = vis;

        if (isPass2)
        {
            uint p2Slot = 0u;
            InterlockedAdd(u_SWDispatchArgs[1].threadGroupCountX, 1u, p2Slot);
            u_Pass2SWRemap[p2Slot] = totalSlot;
        }
        else
        {
            uint p1Slot = 0u;
            InterlockedAdd(u_SWDispatchArgs[0].threadGroupCountX, 1u, p1Slot);
        }
    }
    else
    {
        uint totalSlot = 0u;
        InterlockedAdd(u_Counters[0], 1u, totalSlot);
        if (totalSlot >= maxVisibleHW)
            return;
        u_VisibleHWClusters[totalSlot] = vis;

        if (isPass2)
        {
            uint p2Slot = 0u;
            InterlockedAdd(u_HWDrawArgs[1].instanceCount, 1u, p2Slot);
            u_Pass2HWRemap[p2Slot] = totalSlot;
        }
        else
        {
            uint p1Slot = 0u;
            InterlockedAdd(u_HWDrawArgs[0].instanceCount, 1u, p1Slot);
        }
    }
}

[numthreads(64, 1, 1)]
void main(uint3 DTid : SV_DispatchThreadID)
{
    uint idx = DTid.x;
    uint candIdx = idx;

    if (passMode == 1u)
    {
        uint occludedCount = min(u_Counters[2], maxOccluded);
        if (idx >= occludedCount)
            return;
        candIdx = u_OccludedCandidates[idx];
    }
    else
    {
        if (idx >= candidateCount)
            return;
    }

    VirtualClusterCandidateGPU cand = t_Candidates[candIdx];
    VirtualClusterGPU          cl   = t_Clusters[cand.clusterIndex];
    Object                     obj  = t_Objects[cand.objectIndex];

    // Extract max world scale from transform matrix columns.
    float sx = length(obj.transformMatrix._m00_m10_m20);
    float sy = length(obj.transformMatrix._m01_m11_m21);
    float sz = length(obj.transformMatrix._m02_m12_m22);
    float maxScale = max(sx, max(sy, sz));

    if (passMode == 0u)
    {
        // 1. Crack-free two-sphere DAG cut test:
        //    parent.lodBound === child.parentBound EXACTLY for every edge in the DAG.
        float3 worldLodCenter    = mul(obj.transformMatrix, float4(cl.lodBoundCenter, 1.0f)).xyz;
        float  worldLodRadius    = cl.lodBoundRadius * maxScale;
        float3 worldParentCenter = mul(obj.transformMatrix, float4(cl.parentBoundCenter, 1.0f)).xyz;
        float  worldParentRadius = cl.parentBoundRadius * maxScale;

        float selfErrorPx   = ProjectErrorToPixels(worldLodCenter, worldLodRadius, cl.lodError * maxScale);
        float parentErrorPx = ProjectErrorToPixels(worldParentCenter, worldParentRadius, cl.parentError * maxScale);

        if (selfErrorPx > errorThresholdPx || parentErrorPx <= errorThresholdPx)
            return;

        // 2. Frustum cull on tight cluster bounding sphere.
        float3 worldCenter = mul(obj.transformMatrix, float4(cl.boundCenter, 1.0f)).xyz;
        float  worldRadius = cl.boundRadius * maxScale;
        if (!IsSphereInFrustum(worldCenter, worldRadius))
            return;

        // 3. Perspective backface cone cull (skip if disabled per-candidate).
        if (enableConeCull != 0u && (cand.flags & 1u) == 0u && cl.coneCutoff < 0.999f)
        {
            float3 worldConeAxis = normalize(mul((float3x3)obj.normalMatrix, cl.coneAxis));
            float3 toCluster = worldCenter - cameraPosAndProjScaleY.xyz;
            if (dot(toCluster, worldConeAxis) >= cl.coneCutoff * length(toCluster) + worldRadius)
                return;
        }
    }

    // 4. Max-Z Hi-Z occlusion cull + screen-space bounding rect.
    float2 rectPx;
    bool   crossesNear;
    bool   visibleHiZ = TestHiZAndScreenRect(cl.aabbMin, cl.aabbMax, obj.transformMatrix, rectPx, crossesNear);
    if (!visibleHiZ)
    {
        if (passMode == 0u && twoPassHiZ != 0u)
        {
            uint occSlot = 0u;
            InterlockedAdd(u_Counters[2], 1u, occSlot);
            if (occSlot < maxOccluded)
            {
                u_OccludedCandidates[occSlot] = candIdx;
                uint neededGroups = (occSlot + 64u) / 64u;
                InterlockedMax(u_Pass2CullArgs[0].threadGroupCountX, neededGroups);
            }
        }
        return;
    }

    VisibleClusterGPU vis;
    vis.objectIndex   = cand.objectIndex;
    vis.clusterIndex  = cand.clusterIndex;
    vis.materialIndex = cand.materialIndex;
    vis.flags         = cand.flags;

    // 5. Route small clusters to SW Compute Rasterizer, large/near clusters to HW Indirect Draw.
    bool useSW = (enableSWRaster != 0u) && (!crossesNear) && (max(rectPx.x, rectPx.y) <= swMaxRectPx);
    EmitVisibleCluster(vis, useSW, passMode == 1u);
}
