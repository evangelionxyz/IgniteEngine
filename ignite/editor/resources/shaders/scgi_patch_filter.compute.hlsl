// Copyright (c) 2026 Evangelion Manuhutu
// World-space 5D patch temporal EMA + 26-neighbor 3x3x3 plane-weighted spatial filter + L1 cosine convolution (/ PI).

#include "include/scgi_hash.hlsli"

cbuffer PatchFilterCB : register(b0, space0)
{
    float4 g_CamPosAndHalfExt; // xyz = camPos, w = baseHalfExtent
    float4 g_CellAndStability; // x = baseCellSize, y = temporalStability, z = alphaMin, w = fireflyClamp
    uint4  g_Flags;            // x = activeCascades, y = spatialFilter, z = iterIdx, w = frameIndex
};

StructuredBuffer<SCGIPatchHashSlot> t_HashTable  : register(t0, space0);
StructuredBuffer<SCGIPatchMeta>     t_PatchMeta  : register(t1, space0);
StructuredBuffer<uint>              t_ActiveList : register(t2, space0);
StructuredBuffer<uint>              t_ActiveCount: register(t3, space0);
StructuredBuffer<SCGIPatchSHL1>     t_PatchSHRaw : register(t4, space0);
StructuredBuffer<SCGIPatchSHL1>     t_PatchSHPrev: register(t5, space0);

RWStructuredBuffer<SCGIPatchSHL1>   u_PatchSHCurr: register(u0, space0);

[numthreads(64, 1, 1)]
void main(uint3 DTid : SV_DispatchThreadID)
{
    uint activeCount = min(t_ActiveCount[0], SCGI_MAX_PATCHES);
    if (DTid.x >= activeCount)
        return;

    uint patchIdx = t_ActiveList[DTid.x];
    if (patchIdx >= SCGI_MAX_PATCHES)
        return;

    SCGIPatchMeta meta = t_PatchMeta[patchIdx];
    float3 P = meta.worldPos;
    float3 N = normalize(dot(meta.worldNormal, meta.worldNormal) > 1e-6f ? meta.worldNormal : float3(0.0f, 1.0f, 0.0f));
    uint activeCascades = g_Flags.x;
    float baseCellSize = max(g_CellAndStability.x, 0.05f);
    float baseHalfExt = max(g_CamPosAndHalfExt.w, 1.0f);

    // Convolve raw radiance SH -> diffuse irradiance / PI
    SCGIPatchSHL1 curr = SCGI_ConvolveCosineL1OverPI(t_PatchSHRaw[patchIdx]);
    curr.cR = SCGI_SanitizeFloat4(curr.cR);
    curr.cG = SCGI_SanitizeFloat4(curr.cG);
    curr.cB = SCGI_SanitizeFloat4(curr.cB);

    // Optional 26-neighbor 3x3x3 plane-weighted world-space neighbor filter (same cascade & normal bin)
    if (g_Flags.y != 0u)
    {
        uint cascade, normalBin;
        int3 baseCell;
        SCGI_PackPatchKey(P, N, g_CamPosAndHalfExt.xyz, baseHalfExt, baseCellSize, activeCascades,
            cascade, normalBin, baseCell);
        float cellSize = baseCellSize * float(1u << cascade);

        float wSum = 2.0f;
        float4 aR = curr.cR * wSum;
        float4 aG = curr.cG * wSum;
        float4 aB = curr.cB * wSum;

        [loop]
        for (int dz = -1; dz <= 1; ++dz)
        {
            [loop]
            for (int dy = -1; dy <= 1; ++dy)
            {
                [loop]
                for (int dx = -1; dx <= 1; ++dx)
                {
                    if (dx == 0 && dy == 0 && dz == 0)
                        continue;

                    uint nKey = SCGI_PackKeyFromCell(baseCell + int3(dx, dy, dz), cascade, normalBin);
                    uint nIdx = SCGI_HashLookup(t_HashTable, nKey);
                    if (nIdx == SCGI_INVALID_INDEX || nIdx == patchIdx || nIdx >= SCGI_MAX_PATCHES)
                        continue;

                    SCGIPatchMeta nm = t_PatchMeta[nIdx];
                    float nDot = dot(N, normalize(dot(nm.worldNormal, nm.worldNormal) > 1e-6f ? nm.worldNormal : N));
                    if (nDot < 0.78f)
                        continue;

                    float planeDist = abs(dot(nm.worldPos - P, N));
                    if (planeDist > cellSize * 0.55f)
                        continue;

                    SCGIPatchSHL1 nPrev = t_PatchSHPrev[nIdx];
                    SCGIPatchSHL1 nRaw = t_PatchSHRaw[nIdx];
                    SCGIPatchSHL1 nSH;
                    if (nPrev.meta.y > 0.5f && nRaw.meta.y > 0.5f)
                    {
                        SCGIPatchSHL1 nConv = SCGI_ConvolveCosineL1OverPI(nRaw);
                        nSH.cR = lerp(nPrev.cR, nConv.cR, 0.5f);
                        nSH.cG = lerp(nPrev.cG, nConv.cG, 0.5f);
                        nSH.cB = lerp(nPrev.cB, nConv.cB, 0.5f);
                        nSH.meta = nPrev.meta;
                    }
                    else if (nPrev.meta.y > 0.5f)
                    {
                        nSH = nPrev;
                    }
                    else if (nRaw.meta.y > 0.5f)
                    {
                        nSH = SCGI_ConvolveCosineL1OverPI(nRaw);
                    }
                    else
                    {
                        continue;
                    }

                    float manhattan = float(abs(dx) + abs(dy) + abs(dz));
                    float distW = exp(-0.45f * (manhattan - 1.0f));
                    float w = distW * pow(saturate(nDot), 4.0f) * exp(-planeDist / max(cellSize * 0.35f, 1e-3f));
                    aR += SCGI_SanitizeFloat4(nSH.cR) * w;
                    aG += SCGI_SanitizeFloat4(nSH.cG) * w;
                    aB += SCGI_SanitizeFloat4(nSH.cB) * w;
                    wSum += w;
                }
            }
        }
        float invW = 1.0f / max(wSum, 1e-5f);
        curr.cR = aR * invW;
        curr.cG = aG * invW;
        curr.cB = aB * invW;
    }

    // Temporal EMA blend with previous frame's filtered SH
    SCGIPatchSHL1 prev = t_PatchSHPrev[patchIdx];
    prev.cR = SCGI_SanitizeFloat4(prev.cR);
    prev.cG = SCGI_SanitizeFloat4(prev.cG);
    prev.cB = SCGI_SanitizeFloat4(prev.cB);
    if (prev.meta.y > 0.5f && prev.meta.z > 0.5f && !any(isnan(prev.meta)) && !any(isinf(prev.meta)))
    {
        float prevSamples = min(prev.meta.z, 64.0f);
        float alphaMin = clamp(g_CellAndStability.z, 0.02f, 0.6f);
        float alpha = max(1.0f / (prevSamples + 1.0f), alphaMin);

        // Adaptive clamp for sudden lighting changes without ghosting
        float lumPrev = SCGI_Luminance(float3(prev.cR.x, prev.cG.x, prev.cB.x));
        float lumCurr = SCGI_Luminance(float3(curr.cR.x, curr.cG.x, curr.cB.x));
        float relDiff = abs(lumCurr - lumPrev) / max(max(lumPrev, lumCurr), 0.1f);
        if (relDiff > 0.65f)
            alpha = max(alpha, 0.35f);

        SCGIPatchSHL1 outSH;
        outSH.cR = lerp(prev.cR, curr.cR, alpha);
        outSH.cG = lerp(prev.cG, curr.cG, alpha);
        outSH.cB = lerp(prev.cB, curr.cB, alpha);
        outSH.meta = float4(lerp(prev.meta.x, curr.meta.x, alpha), 1.0f, min(prevSamples + 1.0f, 64.0f), curr.meta.w);
        u_PatchSHCurr[patchIdx] = outSH;
    }
    else
    {
        curr.meta.y = 1.0f;
        curr.meta.z = 1.0f;
        u_PatchSHCurr[patchIdx] = curr;
    }
}
