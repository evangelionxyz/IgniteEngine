// Copyright (c) 2026 Evangelion Manuhutu
// Virtualized Geometry (Nanite-like) debug visualizer compute pass (render modes 18..23).

#include "include/scene.hlsli"
#include "include/vgeom_common.hlsli"

cbuffer VGeomDebugCB : register(b0, space0)
{
    uint2 g_OutputSize;
    int   g_RenderMode;      // RENDER_MODE_VGEOM_CLUSTERS (18) .. RENDER_MODE_VGEOM_OVERDRAW (23)
    uint  g_MaxLodLevel;     // Fallback normalization when cluster meshMaxLod == 0
    float g_OverdrawScale;   // Max overdraw count mapped to hot white (e.g. 16.0)
    uint  g_HasOverdrawTex;  // 1 if t_Overdraw is populated, 0 to fall back to depth visualization
    uint2 _pad;
};

Texture2D<uint>                     t_VisBuffer         : register(t0, space0);
Texture2D<float>                    t_SceneDepth        : register(t1, space0);
Texture2D<uint>                     t_Overdraw          : register(t2, space0);
StructuredBuffer<VisibleClusterGPU> t_VisibleHWClusters : register(t3, space0);
StructuredBuffer<VisibleClusterGPU> t_VisibleSWClusters : register(t4, space0);
StructuredBuffer<VirtualClusterGPU> t_Clusters          : register(t5, space0);

#ifdef TARGET_VULKAN
    [[vk::image_format("rgba16f")]]
#endif
RWTexture2D<float4> u_OutDebug : register(u0, space0);

uint MurmurMix(uint h)
{
    h ^= h >> 16u;
    h *= 0x85ebca6bu;
    h ^= h >> 13u;
    h *= 0xc2b2ae35u;
    h ^= h >> 16u;
    return h;
}

float3 HashToPastelColor(uint seed)
{
    uint h = MurmurMix(seed + 1u);
    float3 rgb = float3(
        float((h)        & 0xFFu),
        float((h >> 8u)  & 0xFFu),
        float((h >> 16u) & 0xFFu)) / 255.0f;
    return lerp(float3(0.18f, 0.18f, 0.18f), rgb, 0.85f);
}

float3 LodHeatmap(uint lodLevel, uint maxLod)
{
    float t = (maxLod > 0u) ? saturate(float(lodLevel) / float(maxLod)) : 0.0f;
    // LOD 0: emerald -> cyan -> yellow -> orange -> red (coarsest)
    float3 c0 = float3(0.08f, 0.72f, 0.42f);
    float3 c1 = float3(0.12f, 0.68f, 0.95f);
    float3 c2 = float3(0.96f, 0.84f, 0.18f);
    float3 c3 = float3(0.98f, 0.42f, 0.12f);
    float3 c4 = float3(0.88f, 0.12f, 0.22f);

    float s = t * 4.0f;
    if (s < 1.0f) return lerp(c0, c1, s);
    if (s < 2.0f) return lerp(c1, c2, s - 1.0f);
    if (s < 3.0f) return lerp(c2, c3, s - 2.0f);
    return lerp(c3, c4, s - 3.0f);
}

float3 InfernoHeatmap(float t)
{
    t = saturate(t);
    float3 c0 = float3(0.02f, 0.02f, 0.08f);
    float3 c1 = float3(0.35f, 0.06f, 0.48f);
    float3 c2 = float3(0.82f, 0.24f, 0.22f);
    float3 c3 = float3(0.99f, 0.72f, 0.15f);
    float3 c4 = float3(0.99f, 0.98f, 0.85f);

    float s = t * 4.0f;
    if (s < 1.0f) return lerp(c0, c1, s);
    if (s < 2.0f) return lerp(c1, c2, s - 1.0f);
    if (s < 3.0f) return lerp(c2, c3, s - 2.0f);
    return lerp(c3, c4, s - 3.0f);
}

[numthreads(8, 8, 1)]
void main(uint3 DTid : SV_DispatchThreadID)
{
    if (DTid.x >= g_OutputSize.x || DTid.y >= g_OutputSize.y)
        return;

    int3 px = int3(DTid.xy, 0);
    uint visID = t_VisBuffer.Load(px);

    // Overdraw mode can still display background writes even when visID == 0.
    if (g_RenderMode == RENDER_MODE_VGEOM_OVERDRAW)
    {
        if (g_HasOverdrawTex != 0u)
        {
            uint writes = t_Overdraw.Load(px);
            float heat = float(writes) / max(g_OverdrawScale, 1.0f);
            u_OutDebug[DTid.xy] = float4(InfernoHeatmap(heat), 1.0f);
        }
        else
        {
            float d = t_SceneDepth.Load(px);
            float vis = (d < 1.0f) ? pow(1.0f - d, 0.35f) : 0.02f;
            u_OutDebug[DTid.xy] = float4(InfernoHeatmap(vis), 1.0f);
        }
        return;
    }

    uint visClusterIdx;
    uint triIdx;
    bool isSWRaster;
    if (!UnpackVisID(visID, visClusterIdx, triIdx, isSWRaster))
    {
        // Keep non-VGeom geometry (terrain, skeletal, masked, transparent) subtly legible via depth.
        float d = t_SceneDepth.Load(px);
        if (d < 0.99999f)
        {
            float shade = lerp(0.08f, 0.22f, pow(saturate(1.0f - d), 0.35f));
            u_OutDebug[DTid.xy] = float4(shade, shade, shade, 1.0f);
        }
        else
        {
            u_OutDebug[DTid.xy] = float4(0.03f, 0.03f, 0.04f, 1.0f);
        }
        return;
    }

    VisibleClusterGPU vis;
    if (isSWRaster)
        vis = t_VisibleSWClusters[visClusterIdx];
    else
        vis = t_VisibleHWClusters[visClusterIdx];
    VirtualClusterGPU cl = t_Clusters[vis.clusterIndex];

    // Subtle per-triangle luminance modulation makes triangle silhouettes legible in cluster/LOD views.
    float triShade = 0.84f + 0.16f * float(MurmurMix(triIdx * 2654435761u) & 0xFFu) / 255.0f;

    float3 outColor = float3(1.0f, 0.0f, 1.0f);

    if (g_RenderMode == RENDER_MODE_VGEOM_CLUSTERS)
    {
        uint seed = (vis.objectIndex * 73856093u) ^ (vis.clusterIndex * 19349663u);
        outColor = HashToPastelColor(seed) * triShade;
    }
    else if (g_RenderMode == RENDER_MODE_VGEOM_TRIANGLES)
    {
        uint seed = (vis.clusterIndex * 19349663u) ^ (triIdx * 83492791u) ^ (vis.objectIndex * 2654435761u);
        outColor = HashToPastelColor(seed);
    }
    else if (g_RenderMode == RENDER_MODE_VGEOM_LOD)
    {
        uint maxLod = (cl.meshMaxLod > 0u) ? cl.meshMaxLod : g_MaxLodLevel;
        outColor = LodHeatmap(cl.lodLevel, maxLod) * triShade;
    }
    else if (g_RenderMode == RENDER_MODE_VGEOM_GROUPS)
    {
        uint seed = (vis.objectIndex * 73856093u) ^ (cl.groupId * 83492791u);
        outColor = HashToPastelColor(seed) * triShade;
    }
    else if (g_RenderMode == RENDER_MODE_VGEOM_RASTER_PATH)
    {
        // Blue = Hardware Indirect VS/PS, Orange = Compute Software Rasterizer
        float3 pathColor = isSWRaster
            ? float3(0.98f, 0.45f, 0.12f)
            : float3(0.18f, 0.56f, 0.98f);
        outColor = pathColor * triShade;
    }

    u_OutDebug[DTid.xy] = float4(outColor, 1.0f);
}
