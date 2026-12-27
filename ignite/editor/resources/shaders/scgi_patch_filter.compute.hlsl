// Copyright (c) 2026 Evangelion Manuhutu
// Canonical 3-stage non-ping-pong 5D world-space patch filter:
//   mode 0 = Temporal EMA in-place on PatchSH[0] (clean EMA + steady-state firefly damping)
//   mode 1 = 3x3x3 plane-weighted spatial filter step 1 (PatchSH[0] -> PatchSHRaw)
//   mode 2 = 3x3x3 adaptive variance-aware spatial filter step 2, stride 2 (PatchSHRaw + PatchSH[0] -> PatchSH[1])
//   mode 3 = Copy pass when spatial filter is disabled (PatchSH[0] -> PatchSH[1])

#include "include/scgi_hash.hlsli"

cbuffer PatchFilterCB : register(b0, space0)
{
    float4 g_CamPosAndHalfExt; // xyz = camPos, w = baseHalfExtent
    float4 g_CellAndStability; // x = baseCellSize, y = temporalStability, z = alphaMin, w = fireflyClamp
    uint4  g_Flags;            // x = activeCascades, y = spatialFilter, z = filterMode, w = frameIndex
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

    uint filterMode = g_Flags.z;

    // Mode 3: Direct copy PatchSH[0] -> PatchSH[1] when spatial filtering is disabled
    if (filterMode == 3u)
    {
        u_PatchSHCurr[patchIdx] = t_PatchSHPrev[patchIdx];
        return;
    }

    // Mode 0: Canonical temporal EMA in-place on PatchSH[0]
    if (filterMode == 0u)
    {
        SCGIPatchSHL1 curr = SCGI_ConvolveCosineL1OverPI(t_PatchSHRaw[patchIdx]);
        curr.cR = SCGI_SanitizeFloat4(curr.cR);
        curr.cG = SCGI_SanitizeFloat4(curr.cG);
        curr.cB = SCGI_SanitizeFloat4(curr.cB);

        float alphaMin = clamp(g_CellAndStability.z, 0.02f, 1.0f);
        bool instantFlush = (alphaMin >= 0.999f);

        SCGIPatchSHL1 prev = u_PatchSHCurr[patchIdx];
        prev.cR = SCGI_SanitizeFloat4(prev.cR);
        prev.cG = SCGI_SanitizeFloat4(prev.cG);
        prev.cB = SCGI_SanitizeFloat4(prev.cB);

        if (!instantFlush && prev.meta.y > 0.5f && prev.meta.z > 0.5f && !any(isnan(prev.meta)) && !any(isinf(prev.meta)))
        {
            float prevSamples = min(prev.meta.z, 64.0f);
            float alpha = max(1.0f / (prevSamples + 1.0f), alphaMin);

            // Soft steady-state firefly damping (never triggers during light toggles where alphaMin >= 0.40)
            if (alphaMin < 0.35f && prevSamples >= 4.0f)
            {
                float lumPrev = SCGI_Luminance(float3(prev.cR.x, prev.cG.x, prev.cB.x));
                float lumCurr = SCGI_Luminance(float3(curr.cR.x, curr.cG.x, curr.cB.x));
                float maxAllowed = max(lumPrev * 4.5f, 0.5f);
                if (lumCurr > maxAllowed && lumCurr > 1e-5f)
                {
                    float scale = maxAllowed / lumCurr;
                    curr.cR *= scale;
                    curr.cG *= scale;
                    curr.cB *= scale;
                }
            }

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
        return;
    }

    // Modes 1 & 2: Post-temporal 3x3x3 plane-weighted world-space spatial filter
    SCGIPatchMeta meta = t_PatchMeta[patchIdx];
    float3 P = meta.worldPos;
    float3 N = normalize(dot(meta.worldNormal, meta.worldNormal) > 1e-6f ? meta.worldNormal : float3(0.0f, 1.0f, 0.0f));
    uint activeCascades = g_Flags.x;
    uint frameIdx = g_Flags.w;
    float baseCellSize = max(g_CellAndStability.x, 0.05f);
    float baseHalfExt = max(g_CamPosAndHalfExt.w, 1.0f);

    uint cascade, normalBin;
    int3 baseCell;
    SCGI_PackPatchKey(P, N, g_CamPosAndHalfExt.xyz, baseHalfExt, baseCellSize, activeCascades,
        cascade, normalBin, baseCell);
    float cellSize = baseCellSize * float(1u << cascade);

    SCGIPatchSHL1 cSH = t_PatchSHRaw[patchIdx];
    cSH.cR = SCGI_SanitizeFloat4(cSH.cR);
    cSH.cG = SCGI_SanitizeFloat4(cSH.cG);
    cSH.cB = SCGI_SanitizeFloat4(cSH.cB);

    bool isStep2 = (filterMode == 2u);
    int stride = isStep2 ? 2 : 1;
    float minNDot = isStep2 ? 0.75f : 0.72f;
    float maxPlaneMult = isStep2 ? 0.75f : 0.65f;
    float planeFalloff = isStep2 ? 0.45f : 0.40f;

    float centerW = lerp(0.5f, 2.2f, saturate((cSH.meta.z - 1.0f) / 16.0f));
    if (isStep2)
    {
        float lumC = SCGI_Luminance(float3(cSH.cR.x, cSH.cG.x, cSH.cB.x));
        float relVar = sqrt(max(cSH.meta.x, 0.0f)) / max(lumC, 0.05f);
        float needSmooth = max(1.0f - saturate((cSH.meta.z - 1.0f) / 16.0f), saturate((relVar - 0.35f) * 0.8f));
        centerW = lerp(4.5f, 0.65f, needSmooth);
    }

    float wSum = centerW;
    float4 aR = cSH.cR * wSum;
    float4 aG = cSH.cG * wSum;
    float4 aB = cSH.cB * wSum;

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

                uint nKey = SCGI_PackKeyFromCell(baseCell + int3(dx, dy, dz) * stride, cascade, normalBin);
                uint nIdx = SCGI_HashLookup(t_HashTable, nKey);
                if (nIdx == SCGI_INVALID_INDEX || nIdx == patchIdx || nIdx >= SCGI_MAX_PATCHES)
                    continue;

                SCGIPatchMeta nm = t_PatchMeta[nIdx];
                float nDot = dot(N, normalize(dot(nm.worldNormal, nm.worldNormal) > 1e-6f ? nm.worldNormal : N));
                if (nDot < minNDot)
                    continue;

                float planeDist = abs(dot(nm.worldPos - P, N));
                if (planeDist > cellSize * maxPlaneMult)
                    continue;

                // Mode 1 reads canonical temporal PatchSH[0] (t_PatchSHRaw).
                // Mode 2 reads Pass-1 output (t_PatchSHRaw) for active neighbors, else canonical PatchSH[0] (t_PatchSHPrev).
                SCGIPatchSHL1 nSH;
                if (isStep2 && nm.lastFrameSeen != frameIdx)
                    nSH = t_PatchSHPrev[nIdx];
                else
                    nSH = t_PatchSHRaw[nIdx];
                if (nSH.meta.y < 0.5f)
                    continue;

                float manhattan = float(abs(dx) + abs(dy) + abs(dz));
                float distW = exp(-0.45f * (manhattan - 1.0f));
                float confW = sqrt(clamp(nSH.meta.z, 1.0f, 32.0f));
                float w = distW * pow(saturate(nDot), 4.0f) * exp(-planeDist / max(cellSize * planeFalloff, 1e-3f)) * confW;
                aR += SCGI_SanitizeFloat4(nSH.cR) * w;
                aG += SCGI_SanitizeFloat4(nSH.cG) * w;
                aB += SCGI_SanitizeFloat4(nSH.cB) * w;
                wSum += w;
            }
        }
    }

    float invW = 1.0f / max(wSum, 1e-5f);
    SCGIPatchSHL1 outSH;
    outSH.cR = aR * invW;
    outSH.cG = aG * invW;
    outSH.cB = aB * invW;
    outSH.meta = cSH.meta;
    u_PatchSHCurr[patchIdx] = outSH;
}
