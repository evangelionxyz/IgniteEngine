// Copyright (c) 2026 Evangelion Manuhutu
#include "include/binding_helpers.hlsli"
#include "include/scene.hlsli"

struct FoliageInstanceGPU
{
    float4 posAndScale;
    float4 rotYawTiltFade;
    float4 terrainUVAndTint;
};

DECLARE_PUSH_CONSTANTS(PushConstants, g_Push, 0, 0);
cbuffer CameraBuffer                    : register(b1, space0) { Camera camera; }
StructuredBuffer<Object>   g_ObjectBuffer    : register(t2, space0);
StructuredBuffer<uint>     g_InstanceIndices : register(t3, space0);
cbuffer SceneBuffer                     : register(b4, space0) { Scene scene; }
cbuffer CSMBuffer                       : register(b5, space0) { }
cbuffer PointLightBuffer                : register(b6, space0) { }
cbuffer SpotLightBuffer                 : register(b7, space0) { }
cbuffer GIBuffer                        : register(b8, space0) { }
StructuredBuffer<ReflectionProbeGPU> g_ReflectionProbes : register(t9, space0);

StructuredBuffer<FoliageInstanceGPU> g_FoliageInstances : register(t2, space1);

cbuffer FoliageWindParams : register(b0, space1)
{
    float4 windParams;     // x=strength, y=speed, z=gustScale, w=time
    float4 playerPosBend;  // xyz=playerPos, w=bendRadius
    float4 subsurfaceTint; // rgb=sssTint, a=terrainColorBlend
    int4   rvtAndMask;     // x=rvtAlbedoIdx, y=baseColorIdx, z=alphaCutoff*1000, w=pad
};

PixelVertexInput main(VertexMesh input, uint instanceID : SV_InstanceID)
{
    PixelVertexInput output;
    FoliageInstanceGPU inst = g_FoliageInstances[g_Push.baseInstanceOffset + instanceID];

    float c = cos(inst.rotYawTiltFade.x);
    float s = sin(inst.rotYawTiltFade.x);
    float3 localP = input.position * inst.posAndScale.w;
    float3 rotP = float3(localP.x * c - localP.z * s, localP.y, localP.x * s + localP.z * c);
    float3 worldPos = inst.posAndScale.xyz + rotP;

    // Multi-frequency wind sway pinned at root (y = 0)
    float heightMask = saturate(input.position.y * input.position.y);
    float phase = inst.terrainUVAndTint.w + dot(worldPos.xz, float2(windParams.z, windParams.z * 0.7f));
    float gust = sin(windParams.w * windParams.y + phase) * 0.65f
               + sin(windParams.w * windParams.y * 2.3f + phase * 1.7f) * 0.35f;
    worldPos.x += gust * windParams.x * heightMask;
    worldPos.z += gust * windParams.x * 0.5f * heightMask;

    // Entity/player push-bend away from character
    if (playerPosBend.w > 0.01f)
    {
        float2 toBlade = worldPos.xz - playerPosBend.xz;
        float d = length(toBlade);
        if (d < playerPosBend.w && d > 1e-4f)
        {
            float push = (1.0f - d / playerPosBend.w) * heightMask;
            worldPos.xz += (toBlade / d) * push * 0.6f;
            worldPos.y -= push * 0.25f;
        }
    }

    float3 rotN = float3(input.normal.x * c - input.normal.z * s, input.normal.y, input.normal.x * s + input.normal.z * c);

    output.position = mul(mul(camera.projection, camera.view), float4(worldPos, 1.0f));
    output.worldPos = worldPos;
    output.normal = normalize(rotN);
    output.tangent = float3(c, 0.0f, s);
    output.bitangent = float3(-s, 0.0f, c);
    output.uv = input.uv;
    output.color = float4(inst.terrainUVAndTint.xy, saturate(input.position.y), inst.rotYawTiltFade.z);
    output.objectID = 0xFFFFFFFFu;
    output.receiveShadow = 1u;
    output.ditherOpacity = 1.0f;
    return output;
}
