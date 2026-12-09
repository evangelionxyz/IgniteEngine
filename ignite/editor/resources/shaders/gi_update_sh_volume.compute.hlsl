// Copyright (c) 2026 Evangelion Manuhutu
// Real-Time GI (DDGI-Style) — GPU-Only Temporal Hysteresis SH Volume Update
// Reads newly projected ProbeSHOutput structs and blends directly into the 7 RWTexture3D<float4> SH volumes.

struct ProbeSHOutput
{
    float4 sh[9];      // L2 SH RGB coeffs in .rgb
    float4 stats;      // x = backfaceFraction, y = validity
};

struct ProbeUpdateCoord
{
    uint3 gridCoord;
    uint probeBatchIndex;
};

StructuredBuffer<ProbeSHOutput> g_NewProbeSH : register(t0);
StructuredBuffer<ProbeUpdateCoord> g_ProbeCoords : register(t1);

RWTexture3D<float4> g_SHVol0 : register(u0);
RWTexture3D<float4> g_SHVol1 : register(u1);
RWTexture3D<float4> g_SHVol2 : register(u2);
RWTexture3D<float4> g_SHVol3 : register(u3);
RWTexture3D<float4> g_SHVol4 : register(u4);
RWTexture3D<float4> g_SHVol5 : register(u5);
RWTexture3D<float4> g_SHVol6 : register(u6);

cbuffer DynamicGIRelightParams : register(b0)
{
    uint updateCount;
    float hysteresis; // e.g. 0.92 (higher = smoother temporal convergence)
    float2 _pad;
};

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= updateCount)
        return;

    ProbeUpdateCoord coord = g_ProbeCoords[id.x];
    ProbeSHOutput shOut = g_NewProbeSH[coord.probeBatchIndex];
    uint3 p = coord.gridCoord;

    // Pack 9 RGB SH coefficients (27 floats) + validity into 7 RGBA16F textures (matching IrradianceVolume layout)
    float4 n0 = float4(shOut.sh[0].r, shOut.sh[0].g, shOut.sh[0].b, shOut.sh[1].r);
    float4 n1 = float4(shOut.sh[1].g, shOut.sh[1].b, shOut.sh[2].r, shOut.sh[2].g);
    float4 n2 = float4(shOut.sh[2].b, shOut.sh[3].r, shOut.sh[3].g, shOut.sh[3].b);
    float4 n3 = float4(shOut.sh[4].r, shOut.sh[4].g, shOut.sh[4].b, shOut.sh[5].r);
    float4 n4 = float4(shOut.sh[5].g, shOut.sh[5].b, shOut.sh[6].r, shOut.sh[6].g);
    float4 n5 = float4(shOut.sh[6].b, shOut.sh[7].r, shOut.sh[7].g, shOut.sh[7].b);
    float4 n6 = float4(shOut.sh[8].r, shOut.sh[8].g, shOut.sh[8].b, saturate(shOut.stats.y));

    float alpha = saturate(1.0f - hysteresis);
    g_SHVol0[p] = lerp(g_SHVol0[p], n0, alpha);
    g_SHVol1[p] = lerp(g_SHVol1[p], n1, alpha);
    g_SHVol2[p] = lerp(g_SHVol2[p], n2, alpha);
    g_SHVol3[p] = lerp(g_SHVol3[p], n3, alpha);
    g_SHVol4[p] = lerp(g_SHVol4[p], n4, alpha);
    g_SHVol5[p] = lerp(g_SHVol5[p], n5, alpha);
    g_SHVol6[p] = lerp(g_SHVol6[p], n6, alpha);
}
