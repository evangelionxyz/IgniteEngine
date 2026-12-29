// Copyright (c) 2026 Evangelion Manuhutu
// Writes packed Visibility Buffer ID (R32_UINT) alongside hardware depth,
// and optionally accumulates overdraw count for RENDER_MODE_VGEOM_OVERDRAW.

#include "include/binding_helpers.hlsli"

struct VGeomHWPush
{
    uint useRemap;
    uint trackOverdraw;
};

DECLARE_PUSH_CONSTANTS(VGeomHWPush, g_Push, 0, 0);

#ifdef TARGET_VULKAN
    [[vk::image_format("r32ui")]]
#endif
RWTexture2D<uint> u_Overdraw : register(u0, space0);

struct VGeomVSOutput
{
    float4 position : SV_POSITION;
    nointerpolation uint visID : TEXCOORD0;
};

uint main(VGeomVSOutput input) : SV_Target0
{
    if (g_Push.trackOverdraw != 0u)
    {
        uint prev;
        InterlockedAdd(u_Overdraw[uint2(input.position.xy)], 1u, prev);
    }
    return input.visID;
}
