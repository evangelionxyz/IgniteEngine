// Copyright (c) 2026 Evangelion Manuhutu
// Deferred Visibility Buffer Resolve into IgniteEngine's OpenPBR EvaluateMeshPixelGrad.
// Computes perspective-correct barycentrics and analytical pixel derivatives for UVs and normals.

#include "include/binding_helpers.hlsli"
#define IGN_BINDLESS_NONUNIFORM_MATERIAL 1
#define IGN_OPAQUE_NO_DISCARD 1
#include "include/lighting.hlsli"
#include "include/vgeom_common.hlsli"

// ==============================
// set 0 — matches EBindingLayout::MESH_STATIC
// ==============================
DECLARE_PUSH_CONSTANTS(PushConstants, g_Push, 0, 0); // b0 (unused)
cbuffer                              CameraBuffer       : register(b1, space0) { Camera camera; }
StructuredBuffer<Object>             g_ObjectBuffer     : register(t2, space0);
StructuredBuffer<uint>               g_InstanceIndices  : register(t3, space0);
cbuffer                              SceneBuffer        : register(b4, space0) { Scene scene; }
cbuffer                              CascadesBuffer     : register(b5, space0) { CascadesShadows csm; }
cbuffer                              PointLightBuffer   : register(b6, space0) { PointLight pointLights[MAX_POINT_LIGHTS]; }
cbuffer                              SpotLightBuffer    : register(b7, space0) { SpotLight spotLights[MAX_SPOT_LIGHTS]; }
cbuffer                              GIBuffer           : register(b8, space0) { GIData gi; }
StructuredBuffer<ReflectionProbeGPU> g_ReflectionProbes : register(t9, space0);

// ==============================
// set 1 — Virtualized Geometry Resolve resources
// ==============================
cbuffer VGeomResolveCB : register(b0, space1)
{
    uint2 g_ScreenSize;
    uint2 _pad;
};

Texture2D<uint>                     t_VisBuffer         : register(t0, space1);
StructuredBuffer<VisibleClusterGPU> t_VisibleHWClusters : register(t1, space1);
StructuredBuffer<VisibleClusterGPU> t_VisibleSWClusters : register(t2, space1);
StructuredBuffer<VirtualClusterGPU> t_Clusters          : register(t3, space1);
StructuredBuffer<VirtualVertexGPU>  t_VertexPool        : register(t4, space1);
StructuredBuffer<uint>              t_ClusterVertices   : register(t5, space1);
StructuredBuffer<uint>              t_ClusterTriangles  : register(t6, space1);
StructuredBuffer<Material>          t_Materials         : register(t7, space1);
Texture2D                           environmentMapTexture : register(t8, space1);
Texture2DArray                      shadowMap           : register(t9, space1);
SamplerState                        sampler0            : register(s0, space1);
SamplerState                        shadowSampler       : register(s1, space1);

struct VSOut
{
    float4 position : SV_POSITION;
    float2 uv       : TEXCOORD0;
};

PSOutput main(VSOut input)
{
    int2 px = int2(input.position.xy);
    uint visID = t_VisBuffer.Load(int3(px, 0));

    uint visClusterIdx;
    uint triIdx;
    bool isSWRaster;
    if (!UnpackVisID(visID, visClusterIdx, triIdx, isSWRaster))
    {
        discard;
    }

    VisibleClusterGPU vis;
    if (isSWRaster)
        vis = t_VisibleSWClusters[visClusterIdx];
    else
        vis = t_VisibleHWClusters[visClusterIdx];
    VirtualClusterGPU cl  = t_Clusters[vis.clusterIndex];
    Object            obj = g_ObjectBuffer[vis.objectIndex];

    uint baseCorner = triIdx * 3u;
    uint lv0 = FetchClusterLocalVertexIndex(t_ClusterTriangles, cl.triangleOffset, baseCorner + 0u);
    uint lv1 = FetchClusterLocalVertexIndex(t_ClusterTriangles, cl.triangleOffset, baseCorner + 1u);
    uint lv2 = FetchClusterLocalVertexIndex(t_ClusterTriangles, cl.triangleOffset, baseCorner + 2u);

    VirtualVertexGPU v0 = t_VertexPool[t_ClusterVertices[cl.vertexOffset + lv0]];
    VirtualVertexGPU v1 = t_VertexPool[t_ClusterVertices[cl.vertexOffset + lv1]];
    VirtualVertexGPU v2 = t_VertexPool[t_ClusterVertices[cl.vertexOffset + lv2]];

    float4x4 vp    = mul(camera.projection, camera.view);
    float4   wp0   = mul(obj.transformMatrix, float4(v0.posAndU.xyz, 1.0f));
    float4   wp1   = mul(obj.transformMatrix, float4(v1.posAndU.xyz, 1.0f));
    float4   wp2   = mul(obj.transformMatrix, float4(v2.posAndU.xyz, 1.0f));
    float4   clip0 = mul(vp, wp0);
    float4   clip1 = mul(vp, wp1);
    float4   clip2 = mul(vp, wp2);

    float2 invScreen = 1.0f / float2(max(g_ScreenSize.x, 1u), max(g_ScreenSize.y, 1u));
    VGeomBarycentrics bary = ComputeVGeomBarycentrics(clip0, clip1, clip2, input.position.xy, invScreen);
    float3 w = bary.w;

    float3 worldPos = wp0.xyz * w.x + wp1.xyz * w.y + wp2.xyz * w.z;

    float2 uv0 = float2(v0.posAndU.w, v0.normAndV.w);
    float2 uv1 = float2(v1.posAndU.w, v1.normAndV.w);
    float2 uv2 = float2(v2.posAndU.w, v2.normAndV.w);
    float2 uv  = uv0 * w.x + uv1 * w.y + uv2 * w.z;

    float2 uvDdx = uv0 * bary.dwDx.x + uv1 * bary.dwDx.y + uv2 * bary.dwDx.z;
    float2 uvDdy = uv0 * bary.dwDy.x + uv1 * bary.dwDy.y + uv2 * bary.dwDy.z;
    // Clamp extreme sliver gradients to prevent blurry mip explosions.
    float maxGrad = 16.0f;
    float dxLen = length(uvDdx);
    if (dxLen > maxGrad) uvDdx *= (maxGrad / dxLen);
    float dyLen = length(uvDdy);
    if (dyLen > maxGrad) uvDdy *= (maxGrad / dyLen);

    float3x3 NMat = (float3x3)obj.normalMatrix;
    float3 n0 = mul(NMat, v0.normAndV.xyz);
    float3 n1 = mul(NMat, v1.normAndV.xyz);
    float3 n2 = mul(NMat, v2.normAndV.xyz);
    float3 worldN = n0 * w.x + n1 * w.y + n2 * w.z;
    float  nLenSq = dot(worldN, worldN);
    worldN = (nLenSq > 1e-8f) ? (worldN * rsqrt(nLenSq)) : float3(0.0f, 1.0f, 0.0f);

    float3 normalDdx = (n0 * bary.dwDx.x + n1 * bary.dwDx.y + n2 * bary.dwDx.z) * rsqrt(max(nLenSq, 1e-6f));
    float3 normalDdy = (n0 * bary.dwDy.x + n1 * bary.dwDy.y + n2 * bary.dwDy.z) * rsqrt(max(nLenSq, 1e-6f));

    float3 localT = v0.tangentAndSign.xyz * w.x + v1.tangentAndSign.xyz * w.y + v2.tangentAndSign.xyz * w.z;
    float  bSign  = (v0.tangentAndSign.w * w.x + v1.tangentAndSign.w * w.y + v2.tangentAndSign.w * w.z) < 0.0f ? -1.0f : 1.0f;
    float3 worldT = mul(NMat, localT);
    worldT = worldT - worldN * dot(worldN, worldT);
    if (dot(worldT, worldT) > 1e-8f)
    {
        worldT = normalize(worldT);
    }
    else
    {
        float3 fallbackAxis = abs(worldN.y) < 0.999f ? float3(0.0f, 1.0f, 0.0f) : float3(1.0f, 0.0f, 0.0f);
        worldT = normalize(cross(fallbackAxis, worldN));
    }
    float3 worldB = cross(worldN, worldT) * bSign;

    PixelVertexInput pvi;
    pvi.position      = input.position;
    pvi.normal        = worldN;
    pvi.tangent       = worldT;
    pvi.bitangent     = worldB;
    pvi.worldPos      = worldPos;
    pvi.uv            = uv;
    pvi.color         = v0.color * w.x + v1.color * w.y + v2.color * w.z;
    pvi.objectID      = obj.objectID;
    pvi.receiveShadow = obj.receiveShadow;
    pvi.ditherOpacity = obj.ditherOpacity;

    Material mat = t_Materials[vis.materialIndex];

    // Match IgniteEngine's frontCounterClockwise=false convention: front-facing triangles pass isFrontFace=false.
    return EvaluateMeshPixelGrad(
        pvi,
        false,
        camera,
        scene,
        csm,
        pointLights,
        spotLights,
        gi,
        g_ReflectionProbes,
        mat,
        environmentMapTexture,
        shadowMap,
        sampler0,
        shadowSampler,
        uvDdx,
        uvDdy,
        normalDdx,
        normalDdy);
}
