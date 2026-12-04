// Copyright (c) 2026 Evangelion Manuhutu
#include "include/binding_helpers.hlsli"

cbuffer RVTBakeParams : register(b0)
{
    uint2 physPageOrigin;
    uint2 virtualPageCoord;
    uint pageSize;
    uint virtualPagesPerSide;
    float worldSize;
    float maxHeight;
};

#ifdef TARGET_VULKAN
    [[vk::image_format("rgba8")]]
#endif
RWTexture2D<float4> u_OutAlbedoRoughness : register(u0);

#ifdef TARGET_VULKAN
    [[vk::image_format("rgba8")]]
#endif
RWTexture2D<float4> u_OutNormalAO : register(u1);

[numthreads(8, 8, 1)]
void main(uint3 DTid : SV_DispatchThreadID)
{
    if (DTid.x >= pageSize || DTid.y >= pageSize)
        return;

    float2 localUV = (float2(DTid.xy) + 0.5f) / float(pageSize);
    float2 terrainUV = (float2(virtualPageCoord) + localUV) / float(max(1u, virtualPagesPerSide));
    (void)terrainUV;

    uint2 dstPx = physPageOrigin + DTid.xy;
    u_OutAlbedoRoughness[dstPx] = float4(0.28f, 0.45f, 0.16f, 0.85f);
    u_OutNormalAO[dstPx] = float4(0.5f, 0.5f, 1.0f, 1.0f);
}
