// Copyright (c) 2026 Evangelion Manuhutu
// Surface Cache GI card capture pixel shader:
//   RT0 (RGBA8_UNORM):        Linear Albedo
//   RT1 (RG8_UNORM):          Octahedral World Normal [0, 1] (matches sh.hlsli)
//   RT2 (R11_G11_B10_UFLOAT): HDR Emissive (safe clamp)
//   Depth (D16_UNORM):        Hardware orthographic linear card depth

#include "include/binding_helpers.hlsli"
#include "include/helpers.hlsli"
#include "include/scene.hlsli"
#include "include/sh.hlsli"

cbuffer      MaterialBuffer : register(b0, space1) { Material material; }
SamplerState sampler0       : register(s0, space1);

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

struct CardPSOutput
{
    float4 albedo   : SV_TARGET0;
    float2 normal   : SV_TARGET1;
    float4 emissive : SV_TARGET2;
};

CardPSOutput main(CardVSOutput input, bool isFrontFace : SV_IsFrontFace)
{
    CardPSOutput outData;
    float2 tiledUV = input.uv * material.tilingFactor;

    float4 rawBase = float4(1.0f, 1.0f, 1.0f, 1.0f);
    if (material.baseColorTextureIndex >= 0)
    {
        Texture2D baseColorTex = ResourceDescriptorHeap[SafeBindlessIndex(material.baseColorTextureIndex)];
        rawBase = baseColorTex.Sample(sampler0, tiledUV);
    }

    float4 baseSample = float4(SRGBToLinear(rawBase.rgb), rawBase.a) * input.color;
    float finalAlpha = baseSample.a * material.baseColorFactor.a;
    float alphaCutoff = (material.alphaCutoff > 0.0f) ? material.alphaCutoff : 0.5f;
    if ((material.blendMode == 1 && finalAlpha < 0.05f) || (material.blendMode == 2 && finalAlpha < alphaCutoff))
    {
        discard;
    }

    float3 albedo = saturate(baseSample.rgb * material.baseColorFactor.rgb * material.baseWeight);

    float3 emissive = float3(0.0f, 0.0f, 0.0f);
    if (any(material.emissiveFactor.rgb > 0.0f) && material.emissiveFactor.a > 0.0f && material.emissionLuminance > 0.0f)
    {
        if (material.emissiveTextureIndex >= 0)
        {
            Texture2D emTex = ResourceDescriptorHeap[SafeBindlessIndex(material.emissiveTextureIndex)];
            emissive = SRGBToLinear(emTex.Sample(sampler0, tiledUV).rgb) * material.emissiveFactor.rgb;
        }
        else
        {
            emissive = material.emissiveFactor.rgb;
        }
        emissive *= (material.emissiveFactor.a * material.emissionLuminance);
        emissive = clamp(emissive, float3(0.0f, 0.0f, 0.0f), float3(64000.0f, 64000.0f, 64000.0f));
    }

    float3 N = normalize(input.normal);
    if (!isFrontFace)
    {
        N = -N;
    }
    if (material.normalTextureIndex >= 0)
    {
        float3 T = input.tangent - N * dot(N, input.tangent);
        float tLenSq = dot(T, T);
        if (tLenSq > 1e-6f)
        {
            T *= rsqrt(tLenSq);
        }
        else
        {
            float3 unusedB;
            BuildOrthonormalBasis(N, T, unusedB);
        }
        float3 bitangent = cross(N, T);
        float3 B = (dot(bitangent, input.bitangent) < 0.0f) ? -bitangent : bitangent;

        Texture2D normalMapTex = ResourceDescriptorHeap[SafeBindlessIndex(material.normalTextureIndex)];
        float4 normalTexSample = normalMapTex.Sample(sampler0, tiledUV);
        float2 nXY = normalTexSample.rg * 2.0f - 1.0f;
        float nZ = (normalTexSample.b < 0.001f)
            ? sqrt(saturate(1.0f - dot(nXY, nXY)))
            : (normalTexSample.b * 2.0f - 1.0f);
        float3 tN = float3(nXY, nZ);
        tN.xy *= material.normalScale;
        N = normalize(T * tN.x + B * tN.y + N * tN.z);
    }

    outData.albedo = float4(albedo, 1.0f);
    outData.normal = OctEncode(N);
    outData.emissive = float4(emissive, 1.0f);
    return outData;
}
