// Copyright (c) 2026 Evangelion Manuhutu
// Quarter/Half-res screen resolve from direct-indexed 5D World-Space Patch cache
// with plane-weighted 2x2x2 trilinear interpolation and cascade fallback.

#include "include/scgi_hash.hlsli"
#include "include/shadow.hlsli"

cbuffer ScreenResolveCB : register(b0, space0)
{
    float4x4 g_ProjInv;
    float4x4 g_ViewInv;
    float4   g_CamPosAndHalfExt; // xyz = camPos, w = baseHalfExtent
    float4   g_SkySH[9];
    int4     g_SkyParams;        // x = cubeIdx, y = mipCount, z = enableIBL, w = patchWarping
    uint4    g_ResInfo;          // xy = resolveW/H, zw = fullW/H
    float4   g_CellAndIntensity; // x = baseCellSize, y = intensity
    uint4    g_FrameAndCascades; // x = activeCascades, y = frameIndex
};

Texture2D<float>                    t_Depth      : register(t0, space0);
Texture2D<float2>                   t_Normal     : register(t1, space0);
StructuredBuffer<SCGIPatchHashSlot> t_HashTable  : register(t2, space0);
StructuredBuffer<SCGIPatchMeta>     t_PatchMeta  : register(t3, space0);
StructuredBuffer<SCGIPatchSHL1>     t_PatchSH    : register(t4, space0);

#ifdef TARGET_VULKAN
    #ifdef IGN_HAS_EXT_STORAGE_FORMATS
        [[vk::image_format("r11f_g11f_b10f")]]
    #else
        [[vk::image_format("rgba16f")]]
    #endif
#endif
RWTexture2D<float4> u_QuarterIrr : register(u0, space0);

#ifdef TARGET_VULKAN
    [[vk::image_format("rgba16f")]]
#endif
RWTexture2D<float4> u_QuarterDN  : register(u1, space0);

SamplerState s_LinearClamp : register(s0, space0);

static bool TryEvalPatchTrilinear(
    float3 queryPos,
    float3 N,
    uint cascade,
    uint normalBin,
    float baseCellSize,
    float minNDot,
    float maxPlaneMult,
    out float3 outIrr)
{
    float cellSize = max(baseCellSize, 0.05f) * float(1u << cascade);
    float3 biasedPos = queryPos + N * (cellSize * 0.02f);
    float3 gridPos = biasedPos / cellSize - 0.5f;
    int3 baseCell = int3(floor(gridPos));
    float3 f = frac(gridPos);

    float3 accum = float3(0.0f, 0.0f, 0.0f);
    float wSum = 0.0f;

    [unroll]
    for (int dz = 0; dz <= 1; ++dz)
    {
        float wz = (dz == 0) ? (1.0f - f.z) : f.z;
        [unroll]
        for (int dy = 0; dy <= 1; ++dy)
        {
            float wy = (dy == 0) ? (1.0f - f.y) : f.y;
            [unroll]
            for (int dx = 0; dx <= 1; ++dx)
            {
                float wx = (dx == 0) ? (1.0f - f.x) : f.x;
                float trilinW = wx * wy * wz;
                if (trilinW < 1e-4f)
                    continue;

                uint key = SCGI_PackKeyFromCell(baseCell + int3(dx, dy, dz), cascade, normalBin);
                uint idx = SCGI_HashLookup(t_HashTable, key);
                if (idx >= SCGI_MAX_PATCHES)
                    continue;

                SCGIPatchSHL1 sh = t_PatchSH[idx];
                if (sh.meta.y < 0.5f)
                    continue;

                SCGIPatchMeta m = t_PatchMeta[idx];
                float3 mn = normalize(dot(m.worldNormal, m.worldNormal) > 1e-6f ? m.worldNormal : N);
                if (dot(N, mn) < minNDot)
                    continue;

                float planeDist = abs(dot(m.worldPos - queryPos, N));
                if (planeDist > cellSize * maxPlaneMult)
                    continue;

                float w = trilinW * exp(-planeDist / max(cellSize * 0.45f, 1e-3f));
                accum += SCGI_EvalSHL1Raw(sh, N) * w;
                wSum += w;
            }
        }
    }

    if (wSum > 1e-4f)
    {
        outIrr = accum / wSum;
        return true;
    }
    outIrr = float3(0.0f, 0.0f, 0.0f);
    return false;
}

static bool TryLookupExactPatch(
    float3 pos,
    float3 N,
    uint cascade,
    uint normalBin,
    float baseCellSize,
    out float3 outIrr)
{
    float cellSize = max(baseCellSize, 0.05f) * float(1u << cascade);
    float3 biasedPos = pos + N * (cellSize * 0.02f);
    int3 cellCoord = int3(floor(biasedPos / cellSize));
    uint key = SCGI_PackKeyFromCell(cellCoord, cascade, normalBin);
    uint idx = SCGI_HashLookup(t_HashTable, key);
    if (idx < SCGI_MAX_PATCHES)
    {
        SCGIPatchSHL1 sh = t_PatchSH[idx];
        if (sh.meta.y > 0.5f)
        {
            SCGIPatchMeta m = t_PatchMeta[idx];
            float3 mn = normalize(dot(m.worldNormal, m.worldNormal) > 1e-6f ? m.worldNormal : N);
            if (dot(N, mn) >= 0.25f)
            {
                outIrr = SCGI_EvalSHL1Raw(sh, N);
                return true;
            }
        }
    }
    outIrr = float3(0.0f, 0.0f, 0.0f);
    return false;
}

[numthreads(8, 8, 1)]
void main(uint3 DTid : SV_DispatchThreadID)
{
    uint rW = g_ResInfo.x;
    uint rH = g_ResInfo.y;
    if (DTid.x >= rW || DTid.y >= rH)
        return;

    uint fullW = g_ResInfo.z;
    uint fullH = g_ResInfo.w;
    uint2 fullPx = min(uint2((float2(DTid.xy) + 0.5f) / float2(rW, rH) * float2(fullW, fullH)), uint2(fullW - 1u, fullH - 1u));

    float depth01 = t_Depth.Load(int3(fullPx, 0));
    if (depth01 >= 0.9999f || depth01 <= 0.0f)
    {
        u_QuarterIrr[DTid.xy] = float4(0.0f, 0.0f, 0.0f, 0.0f);
        u_QuarterDN[DTid.xy] = float4(1.0f, 0.5f, 0.5f, 0.0f);
        return;
    }

    float3 normalVS = OctDecode(t_Normal.Load(int3(fullPx, 0)).rg);
    float nLenSq = dot(normalVS, normalVS);
    normalVS = (nLenSq > 1e-6f) ? (normalVS * rsqrt(nLenSq)) : float3(0.0f, 0.0f, 1.0f);
    float3 N = normalize(mul((float3x3)g_ViewInv, normalVS));

    float2 uv = (float2(fullPx) + 0.5f) / float2(fullW, fullH);
    float3 worldPos = SCGI_ReconstructWorldPos(uv, depth01, g_ProjInv, g_ViewInv);
    float3 camPos = g_CamPosAndHalfExt.xyz;
    if (dot(N, camPos - worldPos) < 0.0f)
        N = -N;
    float baseHalfExt = g_CamPosAndHalfExt.w;
    float baseCellSize = max(g_CellAndIntensity.x, 0.05f);
    uint activeCascades = g_FrameAndCascades.x;
    uint frameIdx = g_FrameAndCascades.y;
    float intensity = g_CellAndIntensity.y;

    uint cascade = SCGI_SelectCascade(worldPos, camPos, baseHalfExt, activeCascades);
    uint normalBin = SCGI_QuantizeNormal14(N);

    float3 queryPos = worldPos;
    if (g_SkyParams.w != 0)
    {
        // Subtle tangent-plane IGN jitter blends away residual cell boundaries without polka-dot noise.
        float cellSize = baseCellSize * float(1u << cascade);
        float3 T, B;
        BuildOrthonormalBasis(N, T, B);
        float j0 = InterleavedGradientNoise(float2(DTid.xy) + float2(frameIdx & 31u, (frameIdx * 7u) & 31u)) - 0.5f;
        float j1 = InterleavedGradientNoise(float2(DTid.xy) + float2((frameIdx * 13u + 17u) & 31u, (frameIdx * 3u + 5u) & 31u)) - 0.5f;
        queryPos += (T * j0 + B * j1) * (cellSize * 0.25f);
    }

    float3 irr = float3(0.0f, 0.0f, 0.0f);
    bool found = TryEvalPatchTrilinear(queryPos, N, cascade, normalBin, baseCellSize, 0.72f, 0.85f, irr);
    if (!found && g_SkyParams.w != 0)
    {
        found = TryEvalPatchTrilinear(worldPos, N, cascade, normalBin, baseCellSize, 0.70f, 0.90f, irr);
    }
    if (!found)
    {
        found = TryLookupExactPatch(worldPos, N, cascade, normalBin, baseCellSize, irr);
    }
    if (!found)
    {
        found = TryEvalPatchTrilinear(worldPos, N, cascade, normalBin, baseCellSize, 0.35f, 1.50f, irr);
    }
    if (!found && (cascade + 1u) < activeCascades)
    {
        found = TryEvalPatchTrilinear(worldPos, N, cascade + 1u, normalBin, baseCellSize, 0.50f, 1.25f, irr);
    }
    if (!found && g_SkyParams.z != 0)
    {
        irr = SCGI_EvalSkySH(g_SkySH, N);
    }

    float linearDist = length(worldPos - camPos);
    u_QuarterIrr[DTid.xy] = float4(max(irr * intensity, 0.0f), 1.0f);
    u_QuarterDN[DTid.xy] = float4(linearDist, OctEncode(N), 1.0f);
}
