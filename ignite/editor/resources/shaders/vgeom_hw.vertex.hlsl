// Copyright (c) 2026 Evangelion Manuhutu
// Hardware Indirect Vertex-Pulling vertex shader for Virtualized Geometry (no Mesh Shaders).
// Issued via a single nri.CmdDrawIndirect with vertexCount = 128 * 3 and no vertex/index buffers bound.

#include "include/binding_helpers.hlsli"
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

struct VisibleClusterGPU
{
    uint objectIndex;
    uint clusterIndex;
};

// Matches ignite::VertexMeshStatic memory layout in vertex_data.hpp.
struct VertexMeshStaticGPU
{
    float3 position;
    float3 normal;
    float3 tangent;
    float3 bitangent;
    float2 uv;
    float4 color;
};

cbuffer CameraBuffer                            : register(b1, space0) { Camera camera; }
StructuredBuffer<Object>              g_ObjectBuffer    : register(t2, space0);
StructuredBuffer<VisibleClusterGPU>   g_VisibleClusters : register(t3, space0);
StructuredBuffer<VirtualClusterGPU>   g_Clusters        : register(t4, space0);
StructuredBuffer<VertexMeshStaticGPU> g_VertexPool      : register(t5, space0);
StructuredBuffer<uint>                g_ClusterVertices : register(t6, space0);
ByteAddressBuffer                     g_ClusterTriangles : register(t7, space0);

struct VGeomVSOutput
{
    float4 position : SV_POSITION;
    nointerpolation uint visID : TEXCOORD0;
};

VGeomVSOutput main(uint vertexID : SV_VertexID, uint instanceID : SV_InstanceID)
{
    VGeomVSOutput output;

    VisibleClusterGPU vis = g_VisibleClusters[instanceID];
    VirtualClusterGPU cl  = g_Clusters[vis.clusterIndex];

    uint triIdx = vertexID / 3u;
    if (triIdx >= cl.triangleCount)
    {
        // NaN position discards unused triangle slots in clusters with fewer than 128 triangles.
        output.position = asfloat(0x7fc00000);
        output.visID = 0u;
        return output;
    }

    // Unpack uint8_t local vertex index from ByteAddressBuffer.
    uint byteOffset = cl.triangleOffset + vertexID;
    uint packedWord = g_ClusterTriangles.Load(byteOffset & ~3u);
    uint localVert  = (packedWord >> ((byteOffset & 3u) * 8u)) & 0xFFu;

    uint   meshVertIdx = g_ClusterVertices[cl.vertexOffset + localVert];
    float3 localPos    = g_VertexPool[meshVertIdx].position;

    float4 worldPos = mul(g_ObjectBuffer[vis.objectIndex].transformMatrix, float4(localPos, 1.0f));
    output.position = mul(mul(camera.projection, camera.view), worldPos);

    // 0 is reserved for sky/background; upper 25 bits = (visibleClusterIdx + 1), lower 7 bits = triIdx (0..127).
    output.visID = ((instanceID + 1u) << 7u) | (triIdx & 0x7Fu);
    return output;
}
