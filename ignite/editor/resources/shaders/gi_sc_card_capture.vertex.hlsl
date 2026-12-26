// Copyright (c) 2026 Evangelion Manuhutu
// Surface Cache GI card capture vertex shader (orthographic card projection).

#include "include/binding_helpers.hlsli"
#include "include/scene.hlsli"

DECLARE_PUSH_CONSTANTS(PushConstants, g_Push, 0, 0); // b0
cbuffer                  CardCameraBuffer : register(b1, space0) { Camera camera; }
StructuredBuffer<Object> g_ObjectBuffer   : register(t2, space0);

struct CardVSOutput
{
    float4 position  : SV_POSITION;
    float3 worldPos  : WORLDPOS;
    float3 normal    : NORMAL;
    float3 tangent   : TANGENT;
    float3 bitangent : BITANGENT;
    float2 uv        : TEXCOORD;
    float4 color     : COLOR;
};

CardVSOutput main(VertexMesh input)
{
    CardVSOutput output;
    Object obj = g_ObjectBuffer[g_Push.baseInstanceOffset];
    float4 worldPos = mul(obj.transformMatrix, float4(input.position, 1.0f));
    float4 viewPos = mul(camera.view, worldPos);

    output.position = mul(camera.projection, viewPos);
    output.worldPos = worldPos.xyz;
    output.normal = normalize(mul((float3x3)obj.normalMatrix, input.normal));
    output.tangent = normalize(mul((float3x3)obj.transformMatrix, input.tangent));
    output.bitangent = normalize(mul((float3x3)obj.transformMatrix, input.bitangent));
    output.uv = input.uv;
    output.color = input.color;
    return output;
}
