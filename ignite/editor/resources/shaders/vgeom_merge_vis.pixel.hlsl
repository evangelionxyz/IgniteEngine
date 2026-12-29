// Copyright (c) 2026 Evangelion Manuhutu
// Merges the 64-bit SW Visibility Buffer into the hardware R32_UINT visBuffer and D32 depth buffer
// using SV_Depth and hardware depth compare LESS.

cbuffer VGeomMergeCB : register(b0, space0)
{
    uint2 g_ScreenSize;
    uint2 _pad;
};

StructuredBuffer<uint2> t_SWVisBuffer : register(t0, space0);

struct VSOut
{
    float4 position : SV_POSITION;
    float2 uv       : TEXCOORD0;
};

struct MergeOut
{
    uint  visID : SV_Target0;
    float depth : SV_Depth;
};

MergeOut main(VSOut input)
{
    uint2 px = uint2(input.position.xy);
    if (px.x >= g_ScreenSize.x || px.y >= g_ScreenSize.y)
        discard;

    uint2 sw = t_SWVisBuffer[px.y * g_ScreenSize.x + px.x];
    if (sw.x == 0u)
        discard;

    MergeOut o;
    o.visID = sw.x;
    o.depth = asfloat(sw.y);
    return o;
}
