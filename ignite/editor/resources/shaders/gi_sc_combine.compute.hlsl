// Copyright (c) 2026 Evangelion Manuhutu
// Surface Cache GI combine compute pass:
//   FinalRadiance = (DirectLight + IndirectLight) * (Albedo / PI) + Emissive
// Stores outgoing radiance L_o (sr^-1), matching prevSceneColor units.

#include "include/surface_cache.hlsli"

static const float kSCGI_RCPPI = 0.31830988618379067f;

cbuffer SCCombineCB : register(b0, space0)
{
    uint4 g_AtlasIndices0; // x = albedoIdx, y = emissiveIdx, z = depthIdx, w = directIdx
    uint4 g_AtlasIndices1; // x = indirectIdx, y = atlasSize, z = clearAll, w = unused
};

StructuredBuffer<SurfaceCacheBlockItem> g_Blocks : register(t0, space0);

#ifdef TARGET_VULKAN
    #ifdef IGN_HAS_EXT_STORAGE_FORMATS
        [[vk::image_format("r11f_g11f_b10f")]]
    #else
        [[vk::image_format("rgba16f")]]
    #endif
#endif
RWTexture2D<float4> u_FinalRadiance : register(u0, space0);

[numthreads(8, 8, 1)]
void main(uint3 Gid : SV_GroupID, uint3 GTid : SV_GroupThreadID, uint3 DTid : SV_DispatchThreadID)
{
    uint atlasSize = g_AtlasIndices1.y;
    if (g_AtlasIndices1.z != 0u)
    {
        if (DTid.x < atlasSize && DTid.y < atlasSize)
        {
            u_FinalRadiance[DTid.xy] = float4(0.0f, 0.0f, 0.0f, 1.0f);
        }
        return;
    }

    SurfaceCacheBlockItem blk = g_Blocks[Gid.x];
    uint2 px = uint2(blk.tileX + blk.localOffsetX + GTid.x, blk.tileY + blk.localOffsetY + GTid.y);
    if (px.x >= atlasSize || px.y >= atlasSize)
    {
        return;
    }

    Texture2D<float> depthAtlas = ResourceDescriptorHeap[SafeBindlessIndex(g_AtlasIndices0.z)];
    if (depthAtlas.Load(int3(px, 0)).r >= 0.9999f)
    {
        u_FinalRadiance[px] = float4(0.0f, 0.0f, 0.0f, 1.0f);
        return;
    }

    Texture2D<float4> albedoAtlas   = ResourceDescriptorHeap[SafeBindlessIndex(g_AtlasIndices0.x)];
    Texture2D<float4> emissiveAtlas = ResourceDescriptorHeap[SafeBindlessIndex(g_AtlasIndices0.y)];
    Texture2D<float4> directAtlas   = ResourceDescriptorHeap[SafeBindlessIndex(g_AtlasIndices0.w)];
    Texture2D<float4> indirectAtlas = ResourceDescriptorHeap[SafeBindlessIndex(g_AtlasIndices1.x)];

    float3 albedo    = max(albedoAtlas.Load(int3(px, 0)).rgb, float3(0.0f, 0.0f, 0.0f));
    float3 emissive  = max(emissiveAtlas.Load(int3(px, 0)).rgb, float3(0.0f, 0.0f, 0.0f));
    float3 directE   = max(directAtlas.Load(int3(px, 0)).rgb, float3(0.0f, 0.0f, 0.0f));
    float3 indirectE = max(indirectAtlas.Load(int3(px, 0)).rgb, float3(0.0f, 0.0f, 0.0f));

    float3 finalRad = (directE + indirectE) * (albedo * kSCGI_RCPPI) + emissive;
    if (!all(isfinite(finalRad)))
    {
        finalRad = float3(0.0f, 0.0f, 0.0f);
    }
    u_FinalRadiance[px] = float4(clamp(finalRad, float3(0.0f, 0.0f, 0.0f), float3(64000.0f, 64000.0f, 64000.0f)), 1.0f);
}
