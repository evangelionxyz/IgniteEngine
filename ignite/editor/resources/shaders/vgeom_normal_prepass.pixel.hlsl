// Copyright (c) 2026 Evangelion Manuhutu
// Writes octahedral view-space geometric normals (RG16_SFLOAT) into depthPrepassRT
// from the Virtualized Geometry Visibility Buffer so GTAO, SSR, and SCGI work seamlessly.

#include "include/binding_helpers.hlsli"
#include "include/scene.hlsli"
#include "include/sh.hlsli"
#include "include/vgeom_common.hlsli"

cbuffer VGeomPrepassCB : register(b0, space0)
{
    uint2 g_ScreenSize;
    uint2 _pad;
};

cbuffer CameraBuffer                                : register(b1, space0) { Camera camera; }
Texture2D<uint>                       t_VisBuffer         : register(t0, space0);
StructuredBuffer<Object>              g_ObjectBuffer      : register(t1, space0);
StructuredBuffer<VisibleClusterGPU>   g_VisibleHWClusters : register(t2, space0);
StructuredBuffer<VisibleClusterGPU>   g_VisibleSWClusters : register(t3, space0);
StructuredBuffer<VirtualClusterGPU>   g_Clusters          : register(t4, space0);
StructuredBuffer<VirtualVertexGPU>    g_VertexPool        : register(t5, space0);
StructuredBuffer<uint>                g_ClusterVertices   : register(t6, space0);
StructuredBuffer<uint>                g_ClusterTriangles  : register(t7, space0);

struct VSOut
{
    float4 position : SV_POSITION;
    float2 uv       : TEXCOORD0;
};

float2 main(VSOut input) : SV_TARGET0
{
    int2 px = int2(input.position.xy);
    uint visID = t_VisBuffer.Load(int3(px, 0));

    uint visClusterIdx;
    uint triIdx;
    bool isSWRaster;
    if (!UnpackVisID(visID, visClusterIdx, triIdx, isSWRaster))
    {
        return float2(0.0f, 0.0f);
    }

    VisibleClusterGPU vis;
    if (isSWRaster)
        vis = g_VisibleSWClusters[visClusterIdx];
    else
        vis = g_VisibleHWClusters[visClusterIdx];
    VirtualClusterGPU cl = g_Clusters[vis.clusterIndex];
    Object obj = g_ObjectBuffer[vis.objectIndex];

    uint baseCorner = triIdx * 3u;
    uint lv0 = FetchClusterLocalVertexIndex(g_ClusterTriangles, cl.triangleOffset, baseCorner + 0u);
    uint lv1 = FetchClusterLocalVertexIndex(g_ClusterTriangles, cl.triangleOffset, baseCorner + 1u);
    uint lv2 = FetchClusterLocalVertexIndex(g_ClusterTriangles, cl.triangleOffset, baseCorner + 2u);

    VirtualVertexGPU v0 = g_VertexPool[g_ClusterVertices[cl.vertexOffset + lv0]];
    VirtualVertexGPU v1 = g_VertexPool[g_ClusterVertices[cl.vertexOffset + lv1]];
    VirtualVertexGPU v2 = g_VertexPool[g_ClusterVertices[cl.vertexOffset + lv2]];

    float4x4 mvp = mul(mul(camera.projection, camera.view), obj.transformMatrix);
    float4 clip0 = mul(mvp, float4(v0.posAndU.xyz, 1.0f));
    float4 clip1 = mul(mvp, float4(v1.posAndU.xyz, 1.0f));
    float4 clip2 = mul(mvp, float4(v2.posAndU.xyz, 1.0f));

    float2 invScreen = 1.0f / float2(max(g_ScreenSize.x, 1u), max(g_ScreenSize.y, 1u));
    VGeomBarycentrics bary = ComputeVGeomBarycentrics(clip0, clip1, clip2, input.position.xy, invScreen);

    float3 localN = v0.normAndV.xyz * bary.w.x + v1.normAndV.xyz * bary.w.y + v2.normAndV.xyz * bary.w.z;
    float3 worldN = mul((float3x3)obj.normalMatrix, localN);
    float worldLenSq = dot(worldN, worldN);
    worldN = (worldLenSq > 1e-8f) ? (worldN * rsqrt(worldLenSq)) : float3(0.0f, 1.0f, 0.0f);

    float3 viewN = mul((float3x3)camera.view, worldN);
    float lenSq = dot(viewN, viewN);
    viewN = (lenSq > 1e-8f) ? (viewN * rsqrt(lenSq)) : float3(0.0f, 0.0f, 1.0f);
    return OctEncode(viewN);
}
