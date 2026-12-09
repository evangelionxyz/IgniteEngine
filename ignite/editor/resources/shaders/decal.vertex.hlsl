// Copyright (c) 2026 Evangelion Manuhutu
// Deferred / Screen-Space OBB Decal Projection Vertex Shader

cbuffer DecalCameraParams : register(b0)
{
    float4x4 viewProj;
    float4x4 invViewProj;
    float2 screenSize;
    float2 invScreenSize;
};

cbuffer DecalBoxParams : register(b1)
{
    float4x4 worldMatrix;
    float4x4 invWorldMatrix;
    float4 tint;
    float4 params; // x=opacity, y=angleFade, z=roughnessOverride, w=metallicOverride
    uint4 textureIndices;
};

struct VSInput
{
    float3 position : POSITION;
};

struct VSOutput
{
    float4 clipPos : SV_Position;
    float4 screenPos : TEXCOORD0;
};

VSOutput main(VSInput input)
{
    VSOutput output;
    float4 worldPos = mul(worldMatrix, float4(input.position, 1.0f));
    output.clipPos = mul(viewProj, worldPos);
    output.screenPos = output.clipPos;
    return output;
}
