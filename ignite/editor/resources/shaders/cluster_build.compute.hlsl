// Copyright (c) 2026 Evangelion Manuhutu
// Clustered Lighting — Build 16x9x24 View-Space Froxel Cluster AABBs

struct ClusterAABB
{
    float4 minBounds;
    float4 maxBounds;
};

RWStructuredBuffer<ClusterAABB> g_ClusterAABBs : register(u0);

cbuffer ClusterBuildParams : register(b0)
{
    float4x4 inverseProjection;
    uint4 gridDimensions; // xyz = (16, 9, 24), w = totalClusters
    float2 screenSize;
    float nearZ;
    float farZ;
};

float3 ScreenToView(float2 screenPos, float ndcZ)
{
    float2 uv = screenPos / max(screenSize, float2(1.0f, 1.0f));
    float4 clip = float4(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f, ndcZ, 1.0f);
    float4 view = mul(inverseProjection, clip);
    return view.xyz / max(abs(view.w), 1e-6f);
}

float3 LineIntersectZPlane(float3 a, float3 b, float zDistance)
{
    float3 ab = b - a;
    float t = (zDistance - a.z) / ((abs(ab.z) > 1e-6f) ? ab.z : 1e-6f);
    return a + t * ab;
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= gridDimensions.x || id.y >= gridDimensions.y || id.z >= gridDimensions.z)
        return;

    uint clusterIdx = id.x + id.y * gridDimensions.x + id.z * (gridDimensions.x * gridDimensions.y);

    float2 tileSize = screenSize / float2(gridDimensions.xy);
    float2 minScreen = float2(id.xy) * tileSize;
    float2 maxScreen = float2(id.xy + 1) * tileSize;

    // View space points on far plane
    float3 minPointVS = ScreenToView(minScreen, 1.0f);
    float3 maxPointVS = ScreenToView(maxScreen, 1.0f);

    // Logarithmic depth slicing
    float sliceNear = -nearZ * pow(farZ / max(nearZ, 1e-4f), (float)id.z / (float)gridDimensions.z);
    float sliceFar  = -nearZ * pow(farZ / max(nearZ, 1e-4f), (float)(id.z + 1) / (float)gridDimensions.z);

    float3 eye = float3(0.0f, 0.0f, 0.0f);
    float3 minNear = LineIntersectZPlane(eye, minPointVS, sliceNear);
    float3 minFar  = LineIntersectZPlane(eye, minPointVS, sliceFar);
    float3 maxNear = LineIntersectZPlane(eye, maxPointVS, sliceNear);
    float3 maxFar  = LineIntersectZPlane(eye, maxPointVS, sliceFar);

    float3 aabbMin = min(min(minNear, minFar), min(maxNear, maxFar));
    float3 aabbMax = max(max(minNear, minFar), max(maxNear, maxFar));

    g_ClusterAABBs[clusterIdx].minBounds = float4(aabbMin, 0.0f);
    g_ClusterAABBs[clusterIdx].maxBounds = float4(aabbMax, 0.0f);
}
