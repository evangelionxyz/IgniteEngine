// Copyright (c) 2026 Evangelion Manuhutu
// Hardware Indirect Vertex-Pulling vertex shader for Virtualized Geometry (no Mesh Shaders).
// Issued via nri.CmdDrawIndirect with vertexCount = 128 * 3 and no vertex/index buffers bound.

#include "include/binding_helpers.hlsli"
#include "include/scene.hlsli"
#include "include/vgeom_common.hlsli"

struct VGeomHWPush
{
    uint useRemap;
    uint trackOverdraw;
};

DECLARE_PUSH_CONSTANTS(VGeomHWPush, g_Push, 0, 0);
cbuffer CameraBuffer                                : register(b1, space0) { Camera camera; }
StructuredBuffer<Object>              g_ObjectBuffer    : register(t2, space0);
StructuredBuffer<VisibleClusterGPU>   g_VisibleClusters : register(t3, space0);
StructuredBuffer<VirtualClusterGPU>   g_Clusters        : register(t4, space0);
StructuredBuffer<VirtualVertexGPU>    g_VertexPool      : register(t5, space0);
StructuredBuffer<uint>                g_ClusterVertices : register(t6, space0);
StructuredBuffer<uint>                g_ClusterTriangles : register(t7, space0);
StructuredBuffer<uint>                g_Pass2Remap      : register(t8, space0);

struct VGeomVSOutput
{
    float4 position : SV_POSITION;
    nointerpolation uint visID : TEXCOORD0;
};

VGeomVSOutput main(uint vertexID : SV_VertexID, uint instanceID : SV_InstanceID)
{
    VGeomVSOutput output;

    uint visIdx = (g_Push.useRemap != 0u) ? g_Pass2Remap[instanceID] : instanceID;
    VisibleClusterGPU vis = g_VisibleClusters[visIdx];
    VirtualClusterGPU cl  = g_Clusters[vis.clusterIndex];

    uint triIdx = vertexID / 3u;
    if (triIdx >= cl.triangleCount)
    {
        // NaN position discards unused triangle slots in clusters with fewer than 128 triangles.
        output.position = asfloat(0x7fc00000);
        output.visID = 0u;
        return output;
    }

    uint   localVert   = FetchClusterLocalVertexIndex(g_ClusterTriangles, cl.triangleOffset, vertexID);
    uint   meshVertIdx = g_ClusterVertices[cl.vertexOffset + localVert];
    float3 localPos    = g_VertexPool[meshVertIdx].posAndU.xyz;

    float4 worldPos = mul(g_ObjectBuffer[vis.objectIndex].transformMatrix, float4(localPos, 1.0f));
    output.position = mul(mul(camera.projection, camera.view), worldPos);
    output.visID    = PackVisID(visIdx, triIdx, false);
    return output;
}
