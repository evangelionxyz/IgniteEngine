#pragma once
#ifndef IGN_RMLUI_COMMON_HLSLI
#define IGN_RMLUI_COMMON_HLSLI

#include "binding_helpers.hlsli"

#define RML_MAX_NUM_STOPS 16
#define RML_BLUR_SIZE 7
#define RML_BLUR_NUM_WEIGHTS ((RML_BLUR_SIZE + 1) / 2)

struct RmlPushConstants
{
    uint drawIndex;
    uint texIndex;
    uint maskTexIndex;
    uint flags;
};

struct RmlDrawUniform
{
    float4x4 transform;
    float4 translateAndParams; // xy = translate, zw = dimensions or texelOffset
    float4 clipOrColor0;       // xy = texCoordMin, zw = texCoordMax (or x = blendFactor, y = timeValue)
    float4 colorParam;         // dropShadowColor or blurWeights
    float4x4 colorMatrix;
    int4 gradInfo;             // x = func, y = numStops, z = 0, w = 0
    float4 gradPoints;         // xy = p, zw = v
    float4 stopColors[RML_MAX_NUM_STOPS];
    float4 stopPositions[RML_MAX_NUM_STOPS / 4];
};

DECLARE_PUSH_CONSTANTS(RmlPushConstants, g_Push, 0, 0);
StructuredBuffer<RmlDrawUniform> g_DrawData : register(t0, space0);
SamplerState g_LinearSampler : register(s0, space0);
SamplerState g_PointSampler : register(s1, space0);

struct RmlVSInput
{
    float2 position : POSITION;
    float2 texCoord : TEXCOORD;
    float4 color    : COLOR;
};

struct RmlPSInput
{
    float4 position : SV_POSITION;
    float2 texCoord : TEXCOORD;
    float4 color    : COLOR;
};

struct RmlBlurPSInput
{
    float4 position    : SV_POSITION;
    float2 texCoord[RML_BLUR_SIZE] : TEXCOORD0;
};

#endif
