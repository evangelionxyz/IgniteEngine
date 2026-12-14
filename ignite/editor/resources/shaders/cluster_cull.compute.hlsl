// Copyright (c) 2026 Evangelion Manuhutu
// Clustered Lighting — Cull up to 256 Point Lights + 128 Spot Lights into 16x9x24 Froxel Grid

struct ClusterAABB
{
    float4 minBounds;
    float4 maxBounds;
};

struct ClusteredPointLight
{
    float4 positionRange; // xyz = worldPos, w = range
    float4 colorIntensity;
};

struct ClusteredSpotLight
{
    float4 positionRange;  // xyz = worldPos, w = range
    float4 directionOuter; // xyz = worldDir, w = cosOuterAngle
    float4 colorIntensity;
};

struct ClusterLightSlice
{
    uint offset;
    uint pointCount;
    uint spotCount;
    uint _pad;
};

StructuredBuffer<ClusterAABB> g_ClusterAABBs : register(t0);
StructuredBuffer<ClusteredPointLight> g_PointLights : register(t1);
StructuredBuffer<ClusteredSpotLight> g_SpotLights : register(t2);

RWStructuredBuffer<ClusterLightSlice> g_ClusterGrid : register(u0);
RWStructuredBuffer<uint> g_LightIndexList : register(u1);
RWStructuredBuffer<uint> g_GlobalIndexCount : register(u2);

cbuffer ClusterCullParams : register(b0)
{
    float4x4 viewMatrix;
    uint4 gridDimensions; // xyz = (16, 9, 24), w = totalClusters
    uint pointLightCount;
    uint spotLightCount;
    uint maxLightsPerCluster;
    uint _pad;
};

float SqDistPointAABB(float3 p, float3 bMin, float3 bMax)
{
    float3 clamped = clamp(p, bMin, bMax);
    float3 d = p - clamped;
    return dot(d, d);
}

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    uint clusterIdx = id.x;
    if (clusterIdx >= gridDimensions.w)
        return;

    ClusterAABB box = g_ClusterAABBs[clusterIdx];
    uint visiblePoints[64];
    uint visibleSpots[64];
    uint pCount = 0;
    uint sCount = 0;
    uint cap = min(maxLightsPerCluster, 64u);

    for (uint i = 0; i < pointLightCount && pCount < cap; ++i)
    {
        float4 pr = g_PointLights[i].positionRange;
        float3 posVS = mul(viewMatrix, float4(pr.xyz, 1.0f)).xyz;
        if (SqDistPointAABB(posVS, box.minBounds.xyz, box.maxBounds.xyz) <= pr.w * pr.w)
        {
            visiblePoints[pCount++] = i;
        }
    }

    for (uint j = 0; j < spotLightCount && sCount < cap; ++j)
    {
        float4 pr = g_SpotLights[j].positionRange;
        float3 posVS = mul(viewMatrix, float4(pr.xyz, 1.0f)).xyz;
        // Bounding sphere test for spot light cone
        if (SqDistPointAABB(posVS, box.minBounds.xyz, box.maxBounds.xyz) <= pr.w * pr.w)
        {
            visibleSpots[sCount++] = j;
        }
    }

    uint total = pCount + sCount;
    uint baseOffset = 0;
    if (total > 0)
    {
        InterlockedAdd(g_GlobalIndexCount[0], total, baseOffset);
        for (uint p = 0; p < pCount; ++p)
            g_LightIndexList[baseOffset + p] = visiblePoints[p];
        for (uint s = 0; s < sCount; ++s)
            g_LightIndexList[baseOffset + pCount + s] = visibleSpots[s];
    }

    ClusterLightSlice slice;
    slice.offset = baseOffset;
    slice.pointCount = pCount;
    slice.spotCount = sCount;
    slice._pad = 0;
    g_ClusterGrid[clusterIdx] = slice;
}
