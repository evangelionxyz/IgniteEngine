// Copyright (c) 2026 Evangelion Manuhutu
#include "include/binding_helpers.hlsli"
#include "include/lighting.hlsli"

DECLARE_PUSH_CONSTANTS(PushConstants, g_Push, 0, 0);
cbuffer                              CameraBuffer       : register(b1, space0) { Camera camera; }
StructuredBuffer<Object>             g_ObjectBuffer     : register(t2, space0);
StructuredBuffer<uint>               g_InstanceIndices  : register(t3, space0);
cbuffer                              SceneBuffer        : register(b4, space0) { Scene scene; }
cbuffer                              CascadesBuffer     : register(b5, space0) { CascadesShadows csm; }
cbuffer                              PointLightBuffer   : register(b6, space0) { PointLight pointLights[MAX_POINT_LIGHTS]; }
cbuffer                              SpotLightBuffer    : register(b7, space0) { SpotLight spotLights[MAX_SPOT_LIGHTS]; }
cbuffer                              GIBuffer           : register(b8, space0) { GIData gi; }
StructuredBuffer<ReflectionProbeGPU> g_ReflectionProbes : register(t9, space0);

cbuffer        MaterialBuffer        : register(b0, space1) { Material material; }
Texture2D      environmentMapTexture : register(t0, space1);
Texture2DArray shadowMap             : register(t1, space1);
SamplerState   sampler0              : register(s0, space1);
SamplerState   shadowSampler         : register(s1, space1);

static float IGN_Dither4x4(float2 pos)
{
    int2 p = int2(pos) & 3;
    const float bayer[16] = {
         0.0f/16.0f,  8.0f/16.0f,  2.0f/16.0f, 10.0f/16.0f,
        12.0f/16.0f,  4.0f/16.0f, 14.0f/16.0f,  6.0f/16.0f,
         3.0f/16.0f, 11.0f/16.0f,  1.0f/16.0f,  9.0f/16.0f,
        15.0f/16.0f,  7.0f/16.0f, 13.0f/16.0f,  5.0f/16.0f
    };
    return bayer[p.y * 4 + p.x];
}

PSOutput main(PixelVertexInput input, bool isFrontFace : SV_IsFrontFace)
{
    // Screen-door dither fade at draw distance
    float fade = input.color.a;
    if (fade < 0.99f && fade < IGN_Dither4x4(input.position.xy))
    {
        discard;
    }

    Material fMat = material;
    fMat.subsurfaceWeight = max(fMat.subsurfaceWeight, 0.35f);

    PixelVertexInput adj = input;
    adj.color = float4(1.0f, 1.0f, 1.0f, 1.0f);

    return EvaluateMeshPixel(
        adj,
        isFrontFace,
        camera,
        scene,
        csm,
        pointLights,
        spotLights,
        gi,
        g_ReflectionProbes,
        fMat,
        environmentMapTexture,
        shadowMap,
        sampler0,
        shadowSampler);
}
