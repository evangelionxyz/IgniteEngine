// Copyright (c) 2026 Evangelion Manuhutu
// Screen Probe GI Stage 4: 2x2 bilateral depth/normal upsample (with 3x3 corner fallback)
// of L2 SH probes -> bindless E / PI diffuse irradiance texture (matches sh.hlsli::EvalSHIrradiance).

#include "include/surface_cache.hlsli"

cbuffer ProbeIntegrateCB : register(b0, space0)
{
    float4x4 g_ProjInv;
    float4x4 g_ViewInv;
    uint4    g_OutAndFullRes; // xy = outW/outH, zw = fullW/fullH
    uint4    g_GridAndTile;   // x = gridW, y = gridH, z = tileSize, w = 0
    float4   g_InvOutRes;     // xy = 1/outW, 1/outH
};

Texture2D<float>                    t_Depth        : register(t0, space0);
Texture2D<float2>                   t_Normal       : register(t1, space0);
StructuredBuffer<ScreenProbeHeader> g_ProbeHeaders : register(t2, space0);
StructuredBuffer<ScreenProbeSH>     g_ProbeSH      : register(t3, space0);

#ifdef TARGET_VULKAN
    #ifdef IGN_HAS_EXT_STORAGE_FORMATS
        [[vk::image_format("r11f_g11f_b10f")]]
    #else
        [[vk::image_format("rgba16f")]]
    #endif
#endif
RWTexture2D<float4> u_SCGIDiffuse : register(u0, space0);

float3 ReconstructViewPos(float2 uv, float deviceDepth)
{
    float4 clip = float4(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f, deviceDepth, 1.0f);
    float4 view = mul(g_ProjInv, clip);
    return view.xyz / max(abs(view.w), 1e-5f);
}

[numthreads(8, 8, 1)]
void main(uint3 DTid : SV_DispatchThreadID)
{
    uint outW = g_OutAndFullRes.x;
    uint outH = g_OutAndFullRes.y;
    if (DTid.x >= outW || DTid.y >= outH)
    {
        return;
    }

    float2 uv = (float2(DTid.xy) + 0.5f) * g_InvOutRes.xy;
    int2 maxFull = int2(max(int(g_OutAndFullRes.z) - 1, 0), max(int(g_OutAndFullRes.w) - 1, 0));
    int2 fullPx = clamp(int2(uv * float2(g_OutAndFullRes.zw)), int2(0, 0), maxFull);

    float depth = t_Depth.Load(int3(fullPx, 0)).r;
    if (depth >= 0.99999f || depth <= 0.0f)
    {
        u_SCGIDiffuse[DTid.xy] = float4(0.0f, 0.0f, 0.0f, 1.0f);
        return;
    }

    float3 posVS = ReconstructViewPos(uv, depth);
    float3 posWS = mul(g_ViewInv, float4(posVS, 1.0f)).xyz;
    float linearZ = max(-posVS.z, 0.01f);

    float3 normalVS = OctDecode(t_Normal.Load(int3(fullPx, 0)).rg);
    float nLenSq = dot(normalVS, normalVS);
    normalVS = (nLenSq > 1e-6f) ? (normalVS * rsqrt(nLenSq)) : float3(0.0f, 0.0f, 1.0f);
    float3 normalWS = normalize(mul((float3x3)g_ViewInv, normalVS));

    uint gridW = g_GridAndTile.x;
    uint gridH = g_GridAndTile.y;
    float tileSz = float(max(g_GridAndTile.z, 1u));
    // Exact pixel-to-probe grid coordinate (avoids drift at non-multiple resolutions)
    float2 probeCoordF = (float2(fullPx) + 0.5f) / tileSz - 0.5f;
    int2 base = int2(floor(probeCoordF));
    float2 f = frac(probeCoordF);

    float3 sumIrr = float3(0.0f, 0.0f, 0.0f);
    float sumW = 0.0f;

    float3 fallbackIrr = float3(0.0f, 0.0f, 0.0f);
    float fallbackBestScore = -1.0f;

    float planeScale = 1.0f / max(0.25f, linearZ * 0.08f);

    // Primary 2x2 bilateral gather
    [unroll]
    for (int dy = 0; dy <= 1; ++dy)
    {
        [unroll]
        for (int dx = 0; dx <= 1; ++dx)
        {
            int2 pc = clamp(base + int2(dx, dy), int2(0, 0), int2(int(gridW) - 1, int(gridH) - 1));
            uint pIdx = uint(pc.y) * gridW + uint(pc.x);
            ScreenProbeHeader hdr = g_ProbeHeaders[pIdx];
            if (hdr.valid == 0u)
                continue;

            ScreenProbeSH pSH = g_ProbeSH[pIdx];
            if (pSH.meta.y < 0.5f)
                continue;

            float3 pN = OctDecode(hdr.octWorldNormal);
            float nAlign = saturate(dot(normalWS, pN));
            float planeDist = abs(dot(hdr.worldPos - posWS, normalWS));
            float3 irr = (nAlign >= 0.35f)
                ? EvalSHIrradiance4(pSH.coeff, normalWS)
                : max(pSH.coeff[0].xyz * 0.28209479f, float3(0.0f, 0.0f, 0.0f));

            float bw = (dx == 0 ? (1.0f - f.x) : f.x) * (dy == 0 ? (1.0f - f.y) : f.y);
            float depthW = exp(-planeDist * planeScale);
            float normalW = pow(max(nAlign, 0.0f), 3.0f);
            float w = bw * depthW * normalW;

            sumIrr += irr * w;
            sumW += w;

            float fbScore = (0.15f + nAlign) * (1.0f / (1.0f + planeDist));
            if (fbScore > fallbackBestScore)
            {
                fallbackBestScore = fbScore;
                fallbackIrr = irr;
            }
        }
    }

    // Expanded 3x3 search for corners and silhouette edges where 2x2 weights drop low
    if (sumW < 0.05f)
    {
        int2 center = clamp(int2(round(probeCoordF)), int2(0, 0), int2(int(gridW) - 1, int(gridH) - 1));
        float3 sum3 = float3(0.0f, 0.0f, 0.0f);
        float sumW3 = 0.0f;

        [unroll]
        for (int dy = -1; dy <= 1; ++dy)
        {
            [unroll]
            for (int dx = -1; dx <= 1; ++dx)
            {
                int2 pc = clamp(center + int2(dx, dy), int2(0, 0), int2(int(gridW) - 1, int(gridH) - 1));
                uint pIdx = uint(pc.y) * gridW + uint(pc.x);
                ScreenProbeHeader hdr = g_ProbeHeaders[pIdx];
                if (hdr.valid == 0u)
                    continue;

                ScreenProbeSH pSH = g_ProbeSH[pIdx];
                if (pSH.meta.y < 0.5f)
                    continue;

                float3 pN = OctDecode(hdr.octWorldNormal);
                float nAlign = saturate(dot(normalWS, pN));
                float planeDist = abs(dot(hdr.worldPos - posWS, normalWS));
                float3 irr = (nAlign >= 0.35f)
                    ? EvalSHIrradiance4(pSH.coeff, normalWS)
                    : max(pSH.coeff[0].xyz * 0.28209479f, float3(0.0f, 0.0f, 0.0f));

                float gaussW = (dx == 0 && dy == 0) ? 4.0f : ((dx == 0 || dy == 0) ? 2.0f : 1.0f);
                float depthW = exp(-planeDist * planeScale);
                float normalW = pow(max(nAlign, 0.0f), 3.0f);
                float w = gaussW * depthW * normalW;

                sum3 += irr * w;
                sumW3 += w;

                float fbScore = (0.15f + nAlign) * (1.0f / (1.0f + planeDist));
                if (fbScore > fallbackBestScore)
                {
                    fallbackBestScore = fbScore;
                    fallbackIrr = irr;
                }
            }
        }

        if (sumW3 > 1e-4f)
        {
            sumIrr = sum3;
            sumW = sumW3;
        }
    }

    float3 outIrr = (sumW > 1e-4f) ? (sumIrr / sumW) : fallbackIrr;
    if (!all(isfinite(outIrr)))
    {
        outIrr = float3(0.0f, 0.0f, 0.0f);
    }
    u_SCGIDiffuse[DTid.xy] = float4(clamp(outIrr, float3(0.0f, 0.0f, 0.0f), float3(64000.0f, 64000.0f, 64000.0f)), 1.0f);
}
