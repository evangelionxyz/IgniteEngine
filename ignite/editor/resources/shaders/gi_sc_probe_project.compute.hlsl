// Copyright (c) 2026 Evangelion Manuhutu
// Screen Probe GI Stage 3a: Project each probe's own upper-hemisphere octahedral radiance
// into cosine-convolved / PI L2 SH (matching ScreenProbeGI::ProjectHemisphereToSHL2).

#include "include/surface_cache.hlsli"

static const float kSCGI_PI = 3.14159265359f;

cbuffer ProbeProjectCB : register(b0, space0)
{
    uint4 g_GridAndOct; // x=gridW, y=gridH, z=octW, w=octH
    uint4 g_FrameInfo;  // x=frameIndex, yzw=unused
};

StructuredBuffer<ScreenProbeHeader> g_CurrHeaders   : register(t0, space0);
Texture2D<float4>                   t_ProbeRadiance : register(t1, space0);

RWStructuredBuffer<ScreenProbeSH>   u_RawSH         : register(u0, space0);

[numthreads(8, 8, 1)]
void main(uint3 DTid : SV_DispatchThreadID)
{
    uint gridW = g_GridAndOct.x;
    uint gridH = g_GridAndOct.y;
    if (DTid.x >= gridW || DTid.y >= gridH)
    {
        return;
    }

    uint octW = max(g_GridAndOct.z, 1u);
    uint octH = max(g_GridAndOct.w, 1u);
    uint frameIdx = g_FrameInfo.x;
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
        u_RawSH[probeIdx] = outSH;
        return;
    }

    float3 N = OctDecode(hdr.octWorldNormal);
    float3 T, B;
    SCGIBuildOrthonormalBasis(N, T, B);

    float3 accum[9];
    [unroll]
    for (int k = 0; k < 9; ++k)
    {
        accum[k] = float3(0.0f, 0.0f, 0.0f);
    }
    float probeW = 0.0f;

    uint2 basePx = uint2(DTid.x * octW, DTid.y * octH);
    [loop]
    for (uint oy = 0u; oy < octH; ++oy)
    {
        [loop]
        for (uint ox = 0u; ox < octW; ++ox)
        {
            uint2 atlasPx = basePx + uint2(ox, oy);
            // Use the exact same jittered direction as gi_sc_probe_trace.compute.hlsl
            float2 subJitter = SCGIR2Sequence(frameIdx, atlasPx) - 0.5f;
            float2 octUV = saturate((float2(ox, oy) + 0.5f + subJitter * 0.35f) / float2(octW, octH));

            float jacobian = 1.0f;
            float3 localDir = HemiOctDecode(octUV, jacobian);
            float3 worldDir = normalize(T * localDir.x + B * localDir.y + N * localDir.z);

            float3 rad = max(t_ProbeRadiance.Load(int3(atlasPx, 0)).rgb, float3(0.0f, 0.0f, 0.0f));
            float b[9];
            SHBasisL2(worldDir, b);

            [unroll]
            for (int m = 0; m < 9; ++m)
            {
                accum[m] += rad * (b[m] * jacobian);
            }
            probeW += jacobian;
        }
    }

    if (probeW > 1e-6f)
    {
        float normScale = (2.0f * kSCGI_PI) / probeW;
        // Ramamoorthi-Hanrahan cosine convolution divided by PI: (A0/PI=1, A1/PI=2/3, A2/PI=1/4).
        const float a1 = 2.0f / 3.0f;
        const float a2 = 0.25f;

        float3 c0 = accum[0] * normScale;
        outSH.coeff[0] = float4(all(isfinite(c0)) ? c0 : float3(0.0f, 0.0f, 0.0f), 0.0f);
        [unroll]
        for (int m1 = 1; m1 <= 3; ++m1)
        {
            float3 c = accum[m1] * (normScale * a1);
            outSH.coeff[m1] = float4(all(isfinite(c)) ? c : float3(0.0f, 0.0f, 0.0f), 0.0f);
        }
        [unroll]
        for (int m2 = 4; m2 < 9; ++m2)
        {
            float3 c = accum[m2] * (normScale * a2);
            outSH.coeff[m2] = float4(all(isfinite(c)) ? c : float3(0.0f, 0.0f, 0.0f), 0.0f);
        }
        outSH.meta = float4(1.0f, 1.0f, 0.0f, 0.0f);
    }

    u_RawSH[probeIdx] = outSH;
}
