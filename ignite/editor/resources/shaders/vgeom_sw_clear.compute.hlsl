// Copyright (c) 2026 Evangelion Manuhutu
// Clears the 64-bit Software Rasterizer Visibility Buffer (stored as uint2: x=visID, y=asuint(depth))
// and optionally clears the R32_UINT overdraw texture.

cbuffer VGeomSWClearCB : register(b0, space0)
{
    uint2 g_ScreenSize;
    uint  g_ClearSW;
    uint  g_ClearOverdraw;
};

RWStructuredBuffer<uint2> u_SWVisBuffer : register(u0, space0);

#ifdef TARGET_VULKAN
    [[vk::image_format("r32ui")]]
#endif
RWTexture2D<uint> u_Overdraw : register(u1, space0);

[numthreads(8, 8, 1)]
void main(uint3 DTid : SV_DispatchThreadID)
{
    if (DTid.x >= g_ScreenSize.x || DTid.y >= g_ScreenSize.y)
        return;

    if (g_ClearSW != 0u)
    {
        uint pixelIdx = DTid.y * g_ScreenSize.x + DTid.x;
        // Standard-Z clear: depth = 1.0 (0x3F800000) / max uint (0xFFFFFFFF), visID = 0.
        u_SWVisBuffer[pixelIdx] = uint2(0u, 0xFFFFFFFFu);
    }

    if (g_ClearOverdraw != 0u)
    {
        u_Overdraw[DTid.xy] = 0u;
    }
}
