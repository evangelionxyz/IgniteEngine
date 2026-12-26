// Copyright (c) 2026 Evangelion Manuhutu
// Screen Probe GI Stage 3b: 3x3 bilateral spatial filter over pre-projected RawSH
// + world-space temporal reprojection with 3x3 neighborhood clamping.

#include "include/surface_cache.hlsli"

cbuffer ProbeFilterCB : register(b0, space0)
{
    float4x4 g_PrevViewProj;
    uint4    g_GridAndOct;    // x=gridW, y=gridH, z=octW, w=octH
    uint4    g_FlagsAndFrame; // x=historyValid, y=frameIndex, z=0, w=0
    uint4    g_FullResAndTile;// xy=fullW/fullH, z=tileSize, w=0
};

StructuredBuffer<ScreenProbeHeader> g_CurrHeaders : register(t0, space0);
StructuredBuffer<ScreenProbeSH>     g_RawSH       : register(t1, space0);
StructuredBuffer<ScreenProbeHeader> g_PrevHeaders : register(t2, space0);
StructuredBuffer<ScreenProbeSH>     g_PrevSH      : register(t3, space0);

RWStructuredBuffer<ScreenProbeSH>   u_CurrSH      : register(u0, space0);

[numthreads(8, 8, 1)]
void main(uint3 DTid : SV_DispatchThreadID)
{
    uint gridW = g_GridAndOct.x;
    uint gridH = g_GridAndOct.y;
    if (DTid.x >= gridW || DTid.y >= gridH)
    {
        return;
    }

    uint probeIdx = DTid.y * gridW + DTid.x;
    ScreenProbeHeader hdr = g_CurrHeaders[probeIdx];

    ScreenProbeSH outSH;
    [unroll]
    for (int i = 0; i < 9; ++i)
    {
        outSH.coeff[i] = float4(0.0f, 0.0f, 0.0f, 0.0f);
    }
    outSH.meta = float4(0.0f, 0.0f, 0.0f, 0.0f);

    if (hdr.valid == 0u)
    {
        u_CurrSH[probeIdx] = outSH;
        return;
    }

    float3 N = OctDecode(hdr.octWorldNormal);
    float3 accumSH[9];
    [unroll]
    for (int k = 0; k < 9; ++k)
    {
        accumSH[k] = float3(0.0f, 0.0f, 0.0f);
    }
    float totalWeight = 0.0f;
    float3 dcMin = float3(1e9f, 1e9f, 1e9f);
    float3 dcMax = float3(0.0f, 0.0f, 0.0f);
    float planeTol = max(0.35f, hdr.linearDepth * 0.08f);

    // 3x3 bilateral spatial filter directly over pre-projected RawSH
    [unroll]
    for (int dy = -1; dy <= 1; ++dy)
    {
        [unroll]
        for (int dx = -1; dx <= 1; ++dx)
        {
            int2 nc = int2(DTid.xy) + int2(dx, dy);
            if (nc.x < 0 || nc.y < 0 || nc.x >= int(gridW) || nc.y >= int(gridH))
                continue;

            uint nIdx = uint(nc.y) * gridW + uint(nc.x);
            ScreenProbeHeader nHdr = g_CurrHeaders[nIdx];
            if (nHdr.valid == 0u)
                continue;

            ScreenProbeSH nSH = g_RawSH[nIdx];
            if (nSH.meta.y < 0.5f)
                continue;

            float3 nN = OctDecode(nHdr.octWorldNormal);
            float nAlign = dot(N, nN);
            if (nAlign < 0.5f)
                continue;

            float planeDist = abs(dot(nHdr.worldPos - hdr.worldPos, N));
            if (planeDist > planeTol)
                continue;

            float gaussW = (dx == 0 && dy == 0) ? 4.0f : ((dx == 0 || dy == 0) ? 2.0f : 1.0f);
            float normalW = pow(max(nAlign, 0.0f), 4.0f);
            float planeW = exp(-planeDist / max(planeTol, 1e-4f));
            float w = gaussW * normalW * planeW;

            [unroll]
            for (int m = 0; m < 9; ++m)
            {
                accumSH[m] += nSH.coeff[m].xyz * w;
            }
            totalWeight += w;

            float3 nDC = max(nSH.coeff[0].xyz, float3(0.0f, 0.0f, 0.0f));
            dcMin = min(dcMin, nDC);
            dcMax = max(dcMax, nDC);
        }
    }

    float3 currSH[9];
    if (totalWeight > 1e-6f)
    {
        float invW = 1.0f / totalWeight;
        [unroll]
        for (int m = 0; m < 9; ++m)
        {
            currSH[m] = accumSH[m] * invW;
        }
    }
    else
    {
        ScreenProbeSH selfSH = g_RawSH[probeIdx];
        [unroll]
        for (int z = 0; z < 9; ++z)
        {
            currSH[z] = selfSH.coeff[z].xyz;
        }
        float3 selfDC = max(selfSH.coeff[0].xyz, float3(0.0f, 0.0f, 0.0f));
        dcMin = selfDC;
        dcMax = selfDC;
    }

    // World-space temporal accumulation via 2x2 bilateral lookup in previous probe headers
    float histSampleCount = 0.0f;
    if (g_FlagsAndFrame.x != 0u)
    {
        float4 prevClip = mul(g_PrevViewProj, float4(hdr.worldPos, 1.0f));
        if (prevClip.w > 1e-4f)
        {
            float2 prevNDC = prevClip.xy / prevClip.w;
            float2 prevUV = float2(prevNDC.x * 0.5f + 0.5f, 0.5f - prevNDC.y * 0.5f);
            if (all(prevUV >= 0.0f) && all(prevUV <= 1.0f))
            {
                float fullW = float(max(g_FullResAndTile.x, 1u));
                float fullH = float(max(g_FullResAndTile.y, 1u));
                float tileSz = float(max(g_FullResAndTile.z, 1u));
                float2 pCoordF = (prevUV * float2(fullW, fullH)) / tileSz - 0.5f;
                int2 pBase = int2(floor(pCoordF));
                float2 f = frac(pCoordF);

                float3 histSH[9];
                [unroll]
                for (int h = 0; h < 9; ++h)
                {
                    histSH[h] = float3(0.0f, 0.0f, 0.0f);
                }
                float hWSum = 0.0f;
                float hCountSum = 0.0f;

                [unroll]
                for (int dy = 0; dy <= 1; ++dy)
                {
                    [unroll]
                    for (int dx = 0; dx <= 1; ++dx)
                    {
                        int2 pc = pBase + int2(dx, dy);
                        if (pc.x < 0 || pc.y < 0 || pc.x >= int(gridW) || pc.y >= int(gridH))
                            continue;

                        uint pIdx = uint(pc.y) * gridW + uint(pc.x);
                        ScreenProbeHeader pHdr = g_PrevHeaders[pIdx];
                        if (pHdr.valid == 0u)
                            continue;

                        ScreenProbeSH pSH = g_PrevSH[pIdx];
                        if (pSH.meta.y < 0.5f)
                            continue;

                        float3 pN = OctDecode(pHdr.octWorldNormal);
                        float pAlign = dot(N, pN);
                        float pPlaneDist = abs(dot(pHdr.worldPos - hdr.worldPos, N));
                        if (pAlign < 0.7f || pPlaneDist > max(0.30f, hdr.linearDepth * 0.06f))
                            continue;

                        float bw = (dx == 0 ? (1.0f - f.x) : f.x) * (dy == 0 ? (1.0f - f.y) : f.y);
                        float w = bw * pAlign;
                        [unroll]
                        for (int m = 0; m < 9; ++m)
                        {
                            histSH[m] += pSH.coeff[m].xyz * w;
                        }
                        hCountSum += pSH.meta.x * w;
                        hWSum += w;
                    }
                }

                if (hWSum > 1e-4f)
                {
                    float invH = 1.0f / hWSum;
                    float prevCount = min(hCountSum * invH, 24.0f);
                    float alpha = max(1.0f / (prevCount + 1.0f), 0.05f);

                    // Neighborhood-clamped DC/AC bounds prevent both flicker and ghost trails
                    float3 margin = max((dcMax - dcMin) * 0.5f, float3(0.05f, 0.05f, 0.05f)) + 0.05f;
                    float3 clampDCMin = max(dcMin - margin, float3(0.0f, 0.0f, 0.0f));
                    float3 clampDCMax = dcMax + margin;
                    float3 acBound = max(clampDCMax * 1.5f, max(abs(currSH[0]), float3(0.15f, 0.15f, 0.15f)) * 2.0f + 0.25f);

                    [unroll]
                    for (int m = 0; m < 9; ++m)
                    {
                        float3 prevVal = histSH[m] * invH;
                        if (m == 0)
                        {
                            prevVal = clamp(prevVal, clampDCMin, clampDCMax);
                        }
                        else
                        {
                            prevVal = clamp(prevVal, -acBound, acBound);
                        }
                        currSH[m] = lerp(prevVal, currSH[m], alpha);
                    }
                    histSampleCount = prevCount + 1.0f;
                }
            }
        }
    }

    [unroll]
    for (int o = 0; o < 9; ++o)
    {
        float3 c = all(isfinite(currSH[o])) ? currSH[o] : float3(0.0f, 0.0f, 0.0f);
        outSH.coeff[o] = float4(c, 0.0f);
    }
    outSH.meta = float4(histSampleCount, 1.0f, 0.0f, 0.0f);
    u_CurrSH[probeIdx] = outSH;
}
