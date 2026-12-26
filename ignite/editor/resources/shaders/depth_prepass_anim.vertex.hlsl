// Copyright (c) 2026 Evangelion Manuhutu

#include "include/binding_helpers.hlsli"
#include "include/scene.hlsli"

DECLARE_PUSH_CONSTANTS(PushConstants, g_Push, 0, 0);
cbuffer CameraBuffer                    : register(b1, space0) { Camera camera; }
StructuredBuffer<Object>   g_ObjectBuffer : register(t2, space0);
StructuredBuffer<float4x4> g_Bones        : register(t3, space0);
cbuffer SceneBuffer                     : register(b4, space0) { Scene scene; }
cbuffer CSMBuffer                       : register(b5, space0) { }
cbuffer PointLightBuffer                : register(b6, space0) { }
cbuffer SpotLightBuffer                 : register(b7, space0) { }
cbuffer GIBuffer                        : register(b8, space0) { }
StructuredBuffer<ReflectionProbeGPU> g_ReflectionProbes : register(t9, space0);

// Stride & attribute offsets are restored explicitly via GraphicsPipelineParams::vertexStrideOverride.
DepthPrepassPixelInput main(VertexMeshAnim input)
{
    DepthPrepassPixelInput output;

    const uint objectIndex = g_Push.baseInstanceOffset;

    float4 posL = float4(0.0f, 0.0f, 0.0f, 0.0f);
    float3 normalL = float3(0.0f, 0.0f, 0.0f);

    const float totalWeight = dot(input.weights, 1.0f);
    if (totalWeight <= 0.0001f)
    {
        posL = float4(input.position, 1.0f);
        normalL = input.normal;
    }
    else
    {
        [unroll]
        for (int i = 0; i < VERTEX_MAX_BONES; ++i)
        {
            float weight = input.weights[i];
            if (weight > 0.0f)
            {
                uint boneId = min(input.boneIDs[i], (uint)(MAX_BONES - 1));
                uint globalBoneIdx = g_ObjectBuffer[objectIndex].boneOffset + boneId;
                float4x4 transform = g_Bones[globalBoneIdx];

                posL += weight * mul(transform, float4(input.position, 1.0f));
                normalL += weight * mul((float3x3)transform, input.normal);
            }
        }
    }

    float4 worldPos = mul(g_ObjectBuffer[objectIndex].transformMatrix, posL);
    output.position = mul(mul(camera.projection, camera.view), worldPos);

    float3x3 N = (float3x3)g_ObjectBuffer[objectIndex].normalMatrix;
    float3 worldN = mul(N, normalL);
    output.normal = dot(worldN, worldN) > 1e-8f ? normalize(worldN) : float3(0.0f, 1.0f, 0.0f);
    output.uv = input.uv;
    output.color = input.color;
    return output;
}
