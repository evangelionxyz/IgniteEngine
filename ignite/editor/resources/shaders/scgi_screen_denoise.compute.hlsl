// Copyright (c) 2026 Evangelion Manuhutu
// Quarter/Half-res temporal reprojection + 2-pass À-Trous edge-preserving spatial filter.

#include "include/scgi_common.hlsli"

cbuffer ScreenDenoiseCB : register(b0, space0)
{
    float4x4 g_PrevViewProj;
    float4x4 g_ViewInv;
    float4x4 g_ProjInv;
    float4   g_PrevCamPos;
    uint4    g_ResAndMode;     // xy = resolveW/H, z = mode (0=temporal, 1=atrous), w = stepSize
    float4   g_TemporalParams; // x = alpha, y = historyValid, z = invW, w = invH
};

Texture2D<float4> t_InIrr   : register(t0, space0);
Texture2D<float4> t_CurrDN  : register(t1, space0);
Texture2D<float4> t_PrevDN  : register(t2, space0);
Texture2D<float4> t_PrevHist: register(t3, space0);

#ifdef TARGET_VULKAN
    #ifdef IGN_HAS_EXT_STORAGE_FORMATS
        [[vk::image_format("r11f_g11f_b10f")]]
    #else
        [[vk::image_format("rgba16f")]]
    #endif
#endif
RWTexture2D<float4> u_OutIrr  : register(u0, space0);

#ifdef TARGET_VULKAN
    [[vk::image_format("rgba16f")]]
#endif
RWTexture2D<float4> u_OutHist : register(u1, space0);

SamplerState s_LinearClamp : register(s0, space0);

[numthreads(8, 8, 1)]
void main(uint3 DTid : SV_DispatchThreadID)
{
    uint rW = g_ResAndMode.x;
    uint rH = g_ResAndMode.y;
    if (DTid.x >= rW || DTid.y >= rH)
        return;

    int2 px = int2(DTid.xy);
    float4 currDN = t_CurrDN.Load(int3(px, 0));
    float3 currIrr = t_InIrr.Load(int3(px, 0)).rgb;

    if (currDN.w < 0.5f)
    {
        u_OutIrr[px] = float4(0.0f, 0.0f, 0.0f, 0.0f);
        if (g_ResAndMode.z == 0u)
            u_OutHist[px] = float4(0.0f, 0.0f, 0.0f, 0.0f);
        return;
    }

    float currDist = currDN.x;
    float3 currN = OctDecode(currDN.yz);

    float2 uv = (float2(px) + 0.5f) * g_TemporalParams.zw;
    float2 ndcXY = float2(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f);
    float4 viewDirH = mul(g_ProjInv, float4(ndcXY, 0.5f, 1.0f));
    float3 viewRay = normalize(viewDirH.xyz / max(abs(viewDirH.w), 1e-6f));
    float3 worldRay = normalize(mul((float3x3)g_ViewInv, viewRay));

    // Mode 0: Temporal reprojection
    if (g_ResAndMode.z == 0u)
    {
        float3 outIrr = currIrr;
        float histLen = 1.0f;

        if (g_TemporalParams.y > 0.5f)
        {
            float3 camPos = mul(g_ViewInv, float4(0.0f, 0.0f, 0.0f, 1.0f)).xyz;
            float3 worldPos = camPos + worldRay * currDist;

            float4 prevClip = mul(g_PrevViewProj, float4(worldPos, 1.0f));
            if (prevClip.w > 1e-4f)
            {
                float2 prevNDC = prevClip.xy / prevClip.w;
                float2 prevUV = float2(prevNDC.x * 0.5f + 0.5f, 0.5f - prevNDC.y * 0.5f);
                if (all(prevUV >= 0.0f) && all(prevUV <= 1.0f))
                {
                    int2 prevPx = clamp(int2(prevUV * float2(rW, rH)), int2(0, 0), int2(int(rW) - 1, int(rH) - 1));
                    float4 prevDN = t_PrevDN.Load(int3(prevPx, 0));
                    float3 prevN = OctDecode(prevDN.yz);
                    float expectedPrevDist = length(worldPos - g_PrevCamPos.xyz);
                    float depthRel = abs(prevDN.x - expectedPrevDist) / max(expectedPrevDist, 0.25f);
                    float nDot = dot(prevN, currN);
                    if (prevDN.w > 0.5f && depthRel < 0.08f && nDot > 0.85f)
                    {
                        float4 prevHist = t_PrevHist.SampleLevel(s_LinearClamp, prevUV, 0.0f);
                        float prevLen = min(prevHist.a, 32.0f);
                        float alpha = max(g_TemporalParams.x, 1.0f / (prevLen + 1.0f));
                        outIrr = lerp(prevHist.rgb, currIrr, alpha);
                        histLen = min(prevLen + 1.0f, 32.0f);
                    }
                }
            }
        }

        u_OutIrr[px] = float4(max(outIrr, 0.0f), 1.0f);
        u_OutHist[px] = float4(max(outIrr, 0.0f), histLen);
        return;
    }

    // Mode 1: À-Trous 3x3 edge-preserving spatial filter with grazing-angle depth tolerance
    int stepSize = int(max(g_ResAndMode.w, 1u));
    float grazing = saturate(abs(dot(currN, -worldRay)));
    float depthWeightScale = lerp(4.0f, 18.0f, grazing);
    static const float kKernel[3] = { 0.25f, 0.5f, 0.25f };
    float3 accum = float3(0.0f, 0.0f, 0.0f);
    float wSum = 0.0f;

    [unroll]
    for (int dy = -1; dy <= 1; ++dy)
    {
        [unroll]
        for (int dx = -1; dx <= 1; ++dx)
        {
            int2 spx = clamp(px + int2(dx, dy) * stepSize, int2(0, 0), int2(int(rW) - 1, int(rH) - 1));
            float4 sDN = t_CurrDN.Load(int3(spx, 0));
            if (sDN.w < 0.5f)
                continue;
            float3 sN = OctDecode(sDN.yz);
            float nW = pow(saturate(dot(currN, sN)), 16.0f);
            float dRel = abs(sDN.x - currDist) / max(currDist, 0.25f);
            float dW = exp(-dRel * depthWeightScale);
            float kW = kKernel[dx + 1] * kKernel[dy + 1];
            float w = kW * nW * dW;
            accum += t_InIrr.Load(int3(spx, 0)).rgb * w;
            wSum += w;
        }
    }

    float3 outC = (wSum > 1e-5f) ? (accum / wSum) : currIrr;
    u_OutIrr[px] = float4(max(outC, 0.0f), 1.0f);
}
