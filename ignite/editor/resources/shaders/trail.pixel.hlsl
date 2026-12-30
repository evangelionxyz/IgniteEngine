// Copyright (c) 2026 Evangelion Manuhutu
// Weapon Ribbon Trail Pixel Shader

SamplerState g_LinearSampler : register(s0);
Texture2D g_BindlessTextures[] : register(t0, space2);

cbuffer TrailCameraParams : register(b0)
{
    float4x4 viewProj;
    uint useTexture;
    uint textureBindlessIndex;
    uint2 _pad;
};

struct VSOutput
{
    float4 clipPos : SV_Position;
    float2 uv      : TEXCOORD0;
    float4 color   : COLOR0;
};

float4 main(VSOutput input) : SV_Target
{
    float4 col = input.color;
    if (useTexture != 0u && textureBindlessIndex > 0u)
    {
        col *= g_BindlessTextures[NonUniformResourceIndex(textureBindlessIndex)].Sample(g_LinearSampler, input.uv);
    }
    // Soft edge fade across ribbon width
    float edgeFade = sin(saturate(input.uv.y) * 3.14159265f);
    col.a *= saturate(edgeFade);
    if (col.a <= 0.004f)
        discard;
    return col;
}
