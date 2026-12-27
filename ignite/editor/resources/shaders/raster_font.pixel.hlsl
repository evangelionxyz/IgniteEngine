#include "include/binding_helpers.hlsli"

struct PSInput
{
    float4 position     : SV_POSITION;
    float4 color        : COLOR;
    float2 texCoord     : TEXCOORD;
    nointerpolation uint texIndex : TEXINDEX;
    nointerpolation uint objectID : OBJECTID;
};

SamplerState pointSampler : register(s0);

struct PSOutput
{
    float4 color    : SV_TARGET0;
    uint   objectID : SV_TARGET1;
};

PSOutput main(PSInput input)
{
    Texture2D tex = ResourceDescriptorHeap[NonUniformResourceIndex(SafeBindlessIndex(input.texIndex))];
    float coverage = tex.SampleLevel(pointSampler, input.texCoord, 0.0f).r;
    float alpha = input.color.a * coverage;
    clip(alpha - (1.0f / 255.0f));

    PSOutput result;
    result.color = float4(input.color.rgb * alpha, alpha);
    result.objectID = input.objectID;
    return result;
}
