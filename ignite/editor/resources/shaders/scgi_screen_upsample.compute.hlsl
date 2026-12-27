// Copyright (c) 2026 Evangelion Manuhutu
// Joint bilateral 2x2 (+3x3 corner fallback) upsample from denoised quarter/half-res GI to bindless output.

#include "include/scgi_common.hlsli"

cbuffer ScreenUpsampleCB : register(b0, space0)
{
    float4x4 g_ProjInv;
    float4x4 g_ViewInv;
    uint4    g_OutAndFullRes; // xy = outW/H, zw = fullW/H
    uint4    g_ResolveRes;    // xy = resolveW/H, zw = 0
};

Texture2D<float>  t_FullDepth  : register(t0, space0);
Texture2D<float2> t_FullNormal : register(t1, space0);
Texture2D<float4> t_ResolveIrr : register(t2, space0);
Texture2D<float4> t_ResolveDN  : register(t3, space0);

#ifdef TARGET_VULKAN
    #ifdef IGN_HAS_EXT_STORAGE_FORMATS
        [[vk::image_format("r11f_g11f_b10f")]]
    #else
        [[vk::image_format("rgba16f")]]
    #endif
#endif
RWTexture2D<float4> u_SCGIDiffuse : register(u0, space0);

[numthreads(8, 8, 1)]
void main(uint3 DTid : SV_DispatchThreadID)
{
    uint outW = g_OutAndFullRes.x;
    uint outH = g_OutAndFullRes.y;
    if (DTid.x >= outW || DTid.y >= outH)
        return;

    uint fullW = g_OutAndFullRes.z;
    uint fullH = g_OutAndFullRes.w;
    uint rW = g_ResolveRes.x;
    uint rH = g_ResolveRes.y;

    float2 uv = (float2(DTid.xy) + 0.5f) / float2(outW, outH);
    int2 fullPx = clamp(int2(uv * float2(fullW, fullH)), int2(0, 0), int2(int(fullW) - 1, int(fullH) - 1));

    float depth01 = t_FullDepth.Load(int3(fullPx, 0));
    if (depth01 >= 0.9999f || depth01 <= 0.0f)
    {
        u_SCGIDiffuse[DTid.xy] = float4(0.0f, 0.0f, 0.0f, 0.0f);
        return;
    }

    float3 normalVS = OctDecode(t_FullNormal.Load(int3(fullPx, 0)).rg);
    float nLenSq = dot(normalVS, normalVS);
    normalVS = (nLenSq > 1e-6f) ? (normalVS * rsqrt(nLenSq)) : float3(0.0f, 0.0f, 1.0f);
    float3 N = normalize(mul((float3x3)g_ViewInv, normalVS));

    float3 worldPos = SCGI_ReconstructWorldPos(uv, depth01, g_ProjInv, g_ViewInv);
    float3 camPos = mul(g_ViewInv, float4(0.0f, 0.0f, 0.0f, 1.0f)).xyz;
    if (dot(N, camPos - worldPos) < 0.0f)
        N = -N;
    float linearDist = length(worldPos - camPos);
    float grazing = saturate(abs(dot(N, normalize(camPos - worldPos))));
    float depthScale = lerp(5.0f, 16.0f, grazing);

    float2 rCoord = uv * float2(rW, rH) - 0.5f;
    int2 base = int2(floor(rCoord));
    float2 f = frac(rCoord);

    float3 accum = float3(0.0f, 0.0f, 0.0f);
    float wSum = 0.0f;

    // 2x2 bilateral tap
    [unroll]
    for (int dy = 0; dy <= 1; ++dy)
    {
        [unroll]
        for (int dx = 0; dx <= 1; ++dx)
        {
            int2 spx = clamp(base + int2(dx, dy), int2(0, 0), int2(int(rW) - 1, int(rH) - 1));
            float4 sDN = t_ResolveDN.Load(int3(spx, 0));
            if (sDN.w < 0.5f)
                continue;
            float3 sN = OctDecode(sDN.yz);
            float bilW = ((dx == 0) ? (1.0f - f.x) : f.x) * ((dy == 0) ? (1.0f - f.y) : f.y);
            float nW = pow(saturate(dot(N, sN)), 12.0f);
            float dRel = abs(sDN.x - linearDist) / max(linearDist, 0.25f);
            float dW = exp(-dRel * depthScale);
            float w = bilW * nW * dW;
            accum += t_ResolveIrr.Load(int3(spx, 0)).rgb * w;
            wSum += w;
        }
    }

    // 3x3 corner fallback prevents black pixels on sharp silhouette edges
    if (wSum < 1e-4f)
    {
        int2 center = clamp(int2(uv * float2(rW, rH)), int2(0, 0), int2(int(rW) - 1, int(rH) - 1));
        [unroll]
        for (int dy = -1; dy <= 1; ++dy)
        {
            [unroll]
            for (int dx = -1; dx <= 1; ++dx)
            {
                int2 spx = clamp(center + int2(dx, dy), int2(0, 0), int2(int(rW) - 1, int(rH) - 1));
                float4 sDN = t_ResolveDN.Load(int3(spx, 0));
                if (sDN.w < 0.5f)
                    continue;
                float3 sN = OctDecode(sDN.yz);
                float nW = pow(saturate(dot(N, sN)), 4.0f) + 0.02f;
                float dRel = abs(sDN.x - linearDist) / max(linearDist, 0.25f);
                float w = nW * exp(-dRel * 6.0f);
                accum += t_ResolveIrr.Load(int3(spx, 0)).rgb * w;
                wSum += w;
            }
        }
    }

    float3 outIrr = (wSum > 1e-6f) ? (accum / wSum) : float3(0.0f, 0.0f, 0.0f);
    u_SCGIDiffuse[DTid.xy] = float4(max(outIrr, 0.0f), 1.0f);
}
