// Copyright (c) 2026 Evangelion Manuhutu

#include "include/binding_helpers.hlsli"
#include "include/scene.hlsli"

DECLARE_PUSH_CONSTANTS(PushConstants, g_Push, 0, 0);         // b0 - base instance offset
cbuffer CameraBuffer                    : register(b1, space0) { Camera camera; }
StructuredBuffer<Object>   g_ObjectBuffer    : register(t2, space0);
StructuredBuffer<uint>     g_InstanceIndices : register(t3, space0);
cbuffer SceneBuffer                     : register(b4, space0) { Scene scene; }
cbuffer CSMBuffer                       : register(b5, space0) { }
cbuffer PointLightBuffer                : register(b6, space0) { }
cbuffer SpotLightBuffer                 : register(b7, space0) { }
cbuffer GIBuffer                        : register(b8, space0) { }
StructuredBuffer<ReflectionProbeGPU> g_ReflectionProbes : register(t9, space0);

// Stride & attribute offsets are restored explicitly via GraphicsPipelineParams::vertexStrideOverride.
DepthPrepassPixelInput main(VertexMesh input, uint instanceID : SV_InstanceID)
{
    DepthPrepassPixelInput output;

    const uint objectIndex = g_InstanceIndices[g_Push.baseInstanceOffset + instanceID];
    float4 worldPos = mul(g_ObjectBuffer[objectIndex].transformMatrix, float4(input.position, 1.0f));

    output.position = mul(mul(camera.projection, camera.view), worldPos);
    float3x3 N = (float3x3)g_ObjectBuffer[objectIndex].normalMatrix;
    float3 worldN = mul(N, input.normal);
    output.normal = dot(worldN, worldN) > 1e-8f ? normalize(worldN) : float3(0.0f, 1.0f, 0.0f);
    output.uv = input.uv;
    output.color = input.color;
    return output;
}
