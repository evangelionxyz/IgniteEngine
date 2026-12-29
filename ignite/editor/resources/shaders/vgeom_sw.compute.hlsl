// Copyright (c) 2026 Evangelion Manuhutu
// Compute Software Rasterizer for micro-triangle Virtualized Geometry clusters.
// Uses 64-bit InterlockedMin with standard-Z depth in the upper 32 bits and packed visID in the lower 32 bits.
// Matches IgniteEngine's frontCounterClockwise=false + top-left Y-down viewport convention (front faces have area < 0).

#include "include/scene.hlsli"
#include "include/vgeom_common.hlsli"

cbuffer VGeomSWCB : register(b0, space0)
{
    uint2 g_ScreenSize;
    uint  g_UseRemap;
    uint  g_TrackOverdraw;
};

cbuffer CameraBuffer                                : register(b1, space0) { Camera camera; }
StructuredBuffer<Object>              g_ObjectBuffer    : register(t0, space0);
StructuredBuffer<VisibleClusterGPU>   g_VisibleClusters : register(t1, space0);
StructuredBuffer<VirtualClusterGPU>   g_Clusters        : register(t2, space0);
StructuredBuffer<VirtualVertexGPU>    g_VertexPool      : register(t3, space0);
StructuredBuffer<uint>                g_ClusterVertices : register(t4, space0);
StructuredBuffer<uint>                g_ClusterTriangles : register(t5, space0);
StructuredBuffer<uint>                g_Pass2SWRemap    : register(t6, space0);

RWStructuredBuffer<uint64_t> u_SWVisBuffer : register(u0, space0);

#ifdef TARGET_VULKAN
    [[vk::image_format("r32ui")]]
#endif
RWTexture2D<uint> u_Overdraw : register(u1, space0);

float EdgeFn(float2 a, float2 b, float2 p)
{
    return (p.x - a.x) * (b.y - a.y) - (p.y - a.y) * (b.x - a.x);
}

// Top-left fill rule for Y-down screen space with negative signed area front faces.
bool IsTopLeft(float2 a, float2 b)
{
    return (b.y > a.y) || (b.y == a.y && b.x < a.x);
}

[numthreads(128, 1, 1)]
void main(uint3 Gid : SV_GroupID, uint3 GTid : SV_GroupThreadID)
{
    uint visIdx = (g_UseRemap != 0u) ? g_Pass2SWRemap[Gid.x] : Gid.x;
    VisibleClusterGPU vis = g_VisibleClusters[visIdx];
    VirtualClusterGPU cl  = g_Clusters[vis.clusterIndex];

    uint triIdx = GTid.x;
    if (triIdx >= cl.triangleCount)
        return;

    uint baseCorner = triIdx * 3u;
    uint lv0 = FetchClusterLocalVertexIndex(g_ClusterTriangles, cl.triangleOffset, baseCorner + 0u);
    uint lv1 = FetchClusterLocalVertexIndex(g_ClusterTriangles, cl.triangleOffset, baseCorner + 1u);
    uint lv2 = FetchClusterLocalVertexIndex(g_ClusterTriangles, cl.triangleOffset, baseCorner + 2u);

    float3 lp0 = g_VertexPool[g_ClusterVertices[cl.vertexOffset + lv0]].posAndU.xyz;
    float3 lp1 = g_VertexPool[g_ClusterVertices[cl.vertexOffset + lv1]].posAndU.xyz;
    float3 lp2 = g_VertexPool[g_ClusterVertices[cl.vertexOffset + lv2]].posAndU.xyz;

    float4x4 mvp = mul(mul(camera.projection, camera.view), g_ObjectBuffer[vis.objectIndex].transformMatrix);
    float4 c0 = mul(mvp, float4(lp0, 1.0f));
    float4 c1 = mul(mvp, float4(lp1, 1.0f));
    float4 c2 = mul(mvp, float4(lp2, 1.0f));

    if (c0.w <= 1e-4f || c1.w <= 1e-4f || c2.w <= 1e-4f)
        return;

    float3 ndc0 = c0.xyz / c0.w;
    float3 ndc1 = c1.xyz / c1.w;
    float3 ndc2 = c2.xyz / c2.w;

    float2 screenF = float2(g_ScreenSize);
    float2 s0 = float2(ndc0.x * 0.5f + 0.5f, 0.5f - ndc0.y * 0.5f) * screenF;
    float2 s1 = float2(ndc1.x * 0.5f + 0.5f, 0.5f - ndc1.y * 0.5f) * screenF;
    float2 s2 = float2(ndc2.x * 0.5f + 0.5f, 0.5f - ndc2.y * 0.5f) * screenF;

    // Backface cull: IgniteEngine uses CCW outward meshes with proj[1][1] > 0 and top-left Y-down
    // viewport coords, so with EdgeFn=(p-a)x(b-a), front-facing triangles have positive area (area > 0).
    float area = EdgeFn(s0, s1, s2);
    if (area <= 0.0f)
        return;

    float2 minF = min(min(s0, s1), s2);
    float2 maxF = max(max(s0, s1), s2);

    int minX = max(0, (int)ceil(minF.x - 0.5f));
    int maxX = min((int)g_ScreenSize.x - 1, (int)floor(maxF.x - 0.5f));
    int minY = max(0, (int)ceil(minF.y - 0.5f));
    int maxY = min((int)g_ScreenSize.y - 1, (int)floor(maxF.y - 0.5f));

    if (minX > maxX || minY > maxY)
        return;

    // Guard against pathological giant triangles accidentally routed into SW path.
    if ((maxX - minX) > 128 || (maxY - minY) > 128)
        return;

    float invArea = 1.0f / area;
    bool tl0 = IsTopLeft(s1, s2);
    bool tl1 = IsTopLeft(s2, s0);
    bool tl2 = IsTopLeft(s0, s1);

    uint visID = PackVisID(visIdx, triIdx, true);

    for (int py = minY; py <= maxY; ++py)
    {
        for (int px = minX; px <= maxX; ++px)
        {
            float2 p = float2((float)px + 0.5f, (float)py + 0.5f);
            float e0 = EdgeFn(s1, s2, p);
            float e1 = EdgeFn(s2, s0, p);
            float e2 = EdgeFn(s0, s1, p);

            if ((tl0 ? (e0 >= 0.0f) : (e0 > 0.0f))
                && (tl1 ? (e1 >= 0.0f) : (e1 > 0.0f))
                && (tl2 ? (e2 >= 0.0f) : (e2 > 0.0f)))
            {
                float l0 = e0 * invArea;
                float l1 = e1 * invArea;
                float l2 = e2 * invArea;
                float z = l0 * ndc0.z + l1 * ndc1.z + l2 * ndc2.z;
                if (z >= 0.0f && z <= 1.0f)
                {
                    uint64_t packed = (uint64_t(asuint(z)) << 32u) | uint64_t(visID);
                    uint pixelIdx = uint(py) * g_ScreenSize.x + uint(px);
                    InterlockedMin(u_SWVisBuffer[pixelIdx], packed);

                    if (g_TrackOverdraw != 0u)
                    {
                        uint prev;
                        InterlockedAdd(u_Overdraw[uint2(px, py)], 1u, prev);
                    }
                }
            }
        }
    }
}
