// Copyright (c) 2026 Evangelion Manuhutu
// Weapon Ribbon Trail Vertex Shader

cbuffer TrailCameraParams : register(b0)
{
    float4x4 viewProj;
    uint useTexture;
    uint textureBindlessIndex;
    uint2 _pad;
};

struct VSInput
{
    float3 position : POSITION;
    float2 uv       : TEXCOORD0;
    float4 color    : COLOR0;
};

struct VSOutput
{
    float4 clipPos : SV_Position;
    float2 uv      : TEXCOORD0;
    float4 color   : COLOR0;
};

VSOutput main(VSInput input)
{
    VSOutput output;
    output.clipPos = mul(viewProj, float4(input.position, 1.0f));
    output.uv = input.uv;
    output.color = input.color;
    return output;
}
