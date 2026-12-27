// Copyright (c) 2026 Evangelion Manuhutu
// 5D World-Space Patch SCGI debug visualization (modes 13..17):
//   13 = SCGI Patches    (unique color per 5D hash cell & normal bin)
//   14 = SCGI Irradiance (filtered L1 SH irradiance stored in patch cache)
//   15 = SCGI Cascades   (color-coded nested world-space cascade rings)
//   16 = SCGI RayHits    (1 primary ray visualization showing hit albedo / normal / distance)
//   17 = SCGI Diffuse    (final denoised & upsampled SCGI diffuse irradiance texture)

#include "scene.hlsli"
#include "scgi_hash.hlsli"

cbuffer DebugViewCB : register(b0, space0)
{
    float4x4          g_ProjInv;
    float4x4          g_ViewInv;
    float4            g_CamPosAndMode;      // xyz = camPos, w = mode (13..17)
    uint4             g_OutResAndFlags;     // xy = outW/H, z = instanceCount, w = tlasRootNode
    float4            g_CellAndHalfExtent;  // x = baseCellSize, y = baseHalfExtent, z = intensity, w = 0
    uint4             g_CascadeInfo;        // x = activeCascades
    GPUTerrainSDFDesc g_Terrain;
};

Texture2D<float>                    t_Depth       : register(t0, space0);
Texture2D<float2>                   t_Normal      : register(t1, space0);
StructuredBuffer<SCGIMeshInstanceGPU> t_Instances : register(t2, space0);
StructuredBuffer<SCGIVertex>        t_Vertices    : register(t3, space0);
StructuredBuffer<uint>              t_Indices     : register(t4, space0);
StructuredBuffer<SCGIBVHNode>       t_BLASNodes   : register(t5, space0);
StructuredBuffer<uint>              t_BLASTriIndices : register(t6, space0);

#if defined(SCGI_USE_RAY_QUERY) && (SCGI_USE_RAY_QUERY == 1) && defined(IGN_HAS_RAY_QUERY)
RaytracingAccelerationStructure t_TLAS : register(t7, space0);
#else
StructuredBuffer<SCGITLASNode> t_TLASNodes : register(t7, space0);
#endif

StructuredBuffer<SCGIPatchHashSlot> t_HashTable   : register(t8, space0);
StructuredBuffer<SCGIPatchMeta>     t_PatchMeta   : register(t9, space0);
StructuredBuffer<SCGIPatchSHL1>     t_PatchSH     : register(t10, space0);
Texture2D<float4>                   t_SCGIDiffuse : register(t11, space0);

#ifdef TARGET_VULKAN
    [[vk::image_format("rgba16f")]]
#endif
RWTexture2D<float4> u_OutDebug : register(u0, space0);

SamplerState s_LinearClamp : register(s0, space0);

#include "scgi_trace.hlsli"

static float3 HashToColor(uint h)
{
    uint r = SCGI_WangHash(h ^ 0xA341316Cu) & 0xFFu;
    uint g = SCGI_WangHash(h ^ 0xC8013EA4u) & 0xFFu;
    uint b = SCGI_WangHash(h ^ 0xAD90777Du) & 0xFFu;
    return float3(float(r), float(g), float(b)) * (1.0f / 255.0f);
}

[numthreads(8, 8, 1)]
void main(uint3 DTid : SV_DispatchThreadID)
{
    uint outW = g_OutResAndFlags.x;
    uint outH = g_OutResAndFlags.y;
    if (DTid.x >= outW || DTid.y >= outH)
        return;

    int mode = int(g_CamPosAndMode.w + 0.5f);
    float2 uv = (float2(DTid.xy) + 0.5f) / float2(outW, outH);
    float3 camPos = g_CamPosAndMode.xyz;
    float baseCellSize = max(g_CellAndHalfExtent.x, 0.05f);
    float baseHalfExt = max(g_CellAndHalfExtent.y, 1.0f);
    uint activeCascades = g_CascadeInfo.x;

    // Mode 16: Direct RayQuery / Compute HLBVH scene hit test visualization
    if (mode == RENDER_MODE_SCGI_RAY_HITS)
    {
        float2 ndcXY = float2(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f);
        float4 vh = mul(g_ProjInv, float4(ndcXY, 0.5f, 1.0f));
        float3 viewRay = normalize(vh.xyz / max(abs(vh.w), 1e-6f));
        float3 rd = normalize(mul((float3x3)g_ViewInv, viewRay));
        SCGIRayHit hit = SCGI_TraceScene(camPos, rd, 0.05f, 500.0f, g_OutResAndFlags.z, g_OutResAndFlags.w, g_Terrain);
        if (hit.hit)
        {
            float3 shade = hit.albedo * (0.4f + 0.6f * abs(dot(hit.worldNormal, -rd))) + hit.emission;
            u_OutDebug[DTid.xy] = float4(shade, 1.0f);
        }
        else
        {
            u_OutDebug[DTid.xy] = float4(0.05f, 0.07f, 0.12f, 1.0f);
        }
        return;
    }

    // Mode 17: Final denoised & upsampled SCGI diffuse irradiance
    if (mode == RENDER_MODE_SCGI_DIFFUSE)
    {
        float3 d = SCGI_SanitizeFloat3(t_SCGIDiffuse.SampleLevel(s_LinearClamp, uv, 0.0f).rgb);
        u_OutDebug[DTid.xy] = float4(max(d, 0.0f), 1.0f);
        return;
    }

    uint dW = 1u, dH = 1u;
    t_Depth.GetDimensions(dW, dH);
    int2 dnPx = clamp(int2(uv * float2(dW, dH)), int2(0, 0), int2(int(dW) - 1, int(dH) - 1));
    float depth01 = t_Depth.Load(int3(dnPx, 0));
    if (depth01 >= 0.9999f || depth01 <= 0.0f)
    {
        u_OutDebug[DTid.xy] = float4(0.02f, 0.02f, 0.03f, 1.0f);
        return;
    }

    float3 normalVS = OctDecode(t_Normal.Load(int3(dnPx, 0)).rg);
    float nLenSq = dot(normalVS, normalVS);
    normalVS = (nLenSq > 1e-6f) ? (normalVS * rsqrt(nLenSq)) : float3(0.0f, 0.0f, 1.0f);
    float3 N = normalize(mul((float3x3)g_ViewInv, normalVS));
    float3 worldPos = SCGI_ReconstructWorldPos(uv, depth01, g_ProjInv, g_ViewInv);
    if (dot(N, camPos - worldPos) < 0.0f)
        N = -N;

    uint cascade, normalBin;
    int3 cellCoord;
    uint key = SCGI_PackPatchKey(worldPos, N, camPos, baseHalfExt, baseCellSize, activeCascades,
        cascade, normalBin, cellCoord);

    // Mode 15: Nested cascade ring visualization
    if (mode == RENDER_MODE_SCGI_CASCADES)
    {
        float3 col = SCGI_CascadeDebugColor(cascade);
        float cellSize = baseCellSize * float(1u << cascade);
        float3 f = abs(frac(worldPos / cellSize) - 0.5f);
        float grid = (max(f.x, max(f.y, f.z)) > 0.45f) ? 0.35f : 1.0f;
        u_OutDebug[DTid.xy] = float4(col * grid * (0.5f + 0.5f * saturate(N.y * 0.5f + 0.5f)), 1.0f);
        return;
    }

    uint patchIdx = SCGI_HashLookup(t_HashTable, key);

    // Mode 13: Unique color per 5D hash patch (dim red if unallocated)
    if (mode == RENDER_MODE_SCGI_PATCHES)
    {
        if (patchIdx >= SCGI_MAX_PATCHES)
        {
            u_OutDebug[DTid.xy] = float4(0.25f, 0.02f, 0.02f, 1.0f);
        }
        else
        {
            u_OutDebug[DTid.xy] = float4(HashToColor(key) * 0.85f + 0.1f, 1.0f);
        }
        return;
    }

    // Mode 14: Raw filtered L1 SH irradiance stored inside patch cache
    if (mode == RENDER_MODE_SCGI_IRRADIANCE)
    {
        if (patchIdx >= SCGI_MAX_PATCHES)
        {
            u_OutDebug[DTid.xy] = float4(0.0f, 0.0f, 0.0f, 1.0f);
        }
        else
        {
            SCGIPatchSHL1 sh = t_PatchSH[patchIdx];
            float3 irr = (sh.meta.y > 0.5f) ? SCGI_EvalSHL1Raw(sh, N) : float3(0.0f, 0.0f, 0.0f);
            u_OutDebug[DTid.xy] = float4(max(SCGI_SanitizeFloat3(irr * g_CellAndHalfExtent.z), 0.0f), 1.0f);
        }
        return;
    }

    u_OutDebug[DTid.xy] = float4(0.0f, 0.0f, 0.0f, 1.0f);
}
