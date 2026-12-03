// Copyright (c) 2026 Evangelion Manuhutu
#include "include/binding_helpers.hlsli"
#include "include/helpers.hlsli"
#include "include/scene.hlsli"
#include "include/sh.hlsli"

cbuffer      CameraBuffer   : register(b1, space0) { Camera camera; }
cbuffer      MaterialBuffer : register(b0, space1) { Material material; }
SamplerState sampler0       : register(s0, space1);

float2 main(PixelVertexInput input, bool isFrontFace : SV_IsFrontFace) : SV_TARGET0
{
    if (material.baseColorTextureIndex >= 0)
    {
        Texture2D baseColorTex = ResourceDescriptorHeap[SafeBindlessIndex(material.baseColorTextureIndex)];
        float a = baseColorTex.Sample(sampler0, input.uv).a * material.baseColorFactor.a;
        float cutoff = (material.alphaCutoff > 0.0f) ? material.alphaCutoff : 0.5f;
        if (a < cutoff)
            discard;
    }

    float3 n = normalize(input.normal);
    if (!isFrontFace) n = -n;
    float3 viewN = normalize(mul((float3x3)camera.view, n));
    return OctEncode(viewN);
}
