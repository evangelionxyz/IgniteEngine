// Copyright (c) 2026 Evangelion Manuhutu
// Screen Probe GI Stage 1: R2-jittered probe placement inside render-res tiles.

#include "include/surface_cache.hlsli"

cbuffer ProbePlaceCB : register(b0, space0)
{
    float4x4 g_ProjInv;
    float4x4 g_ViewInv;
    uint4    g_FullResAndGrid; // xy = fullW/fullH, zw = gridW/gridH
    uint4    g_TileAndFrame;   // x = tileSize, y = frameIndex, zw = unused
};

Texture2D<float>  t_Depth  : register(t0, space0);
Texture2D<float2> t_Normal : register(t1, space0);

RWStructuredBuffer<ScreenProbeHeader> u_ProbeHeaders : register(u0, space0);

float3 ReconstructViewPos(float2 uv, float deviceDepth)
{
    float4 clip = float4(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f, deviceDepth, 1.0f);
    float4 view = mul(g_ProjInv, clip);
    return view.xyz / max(abs(view.w), 1e-5f);
}

[numthreads(8, 8, 1)]
void main(uint3 DTid : SV_DispatchThreadID)
{
    uint gridW = g_FullResAndGrid.z;
    uint gridH = g_FullResAndGrid.w;
    if (DTid.x >= gridW || DTid.y >= gridH)
    {
        return;
    }

    uint fullW = g_FullResAndGrid.x;
    uint fullH = g_FullResAndGrid.y;
    uint tileSize = max(g_TileAndFrame.x, 1u);

    uint2 tileMin = DTid.xy * tileSize;
    uint2 tileMax = min(tileMin + uint2(tileSize, tileSize), uint2(fullW, fullH));
    uint2 span = max(tileMax - tileMin, uint2(1u, 1u));
    uint2 maxCoord = uint2(max(int(fullW) - 1, 0), max(int(fullH) - 1, 0));

    // Place deterministically at tile center so probes do not jump across edges every frame
    uint2 px = min(tileMin + span / 2u, maxCoord);
    float depth = t_Depth.Load(int3(px, 0)).r;
    if (depth >= 0.99999f || depth <= 0.0f)
    {
        // Deterministic quadrant fallbacks for partial-geometry edge tiles
        const uint2 qOffsets[4] = {
            uint2(span.x / 4u, span.y / 4u),
            uint2((span.x * 3u) / 4u, span.y / 4u),
            uint2(span.x / 4u, (span.y * 3u) / 4u),
            uint2((span.x * 3u) / 4u, (span.y * 3u) / 4u)
        };
        [unroll]
        for (int i = 0; i < 4; ++i)
        {
            uint2 cand = min(tileMin + qOffsets[i], maxCoord);
            float candDepth = t_Depth.Load(int3(cand, 0)).r;
            if (candDepth > 0.0f && candDepth < 0.99999f)
            {
                px = cand;
                depth = candDepth;
                break;
            }
        }
    }

    uint probeIdx = DTid.y * gridW + DTid.x;
    ScreenProbeHeader hdr;
    hdr.worldPos = float3(0.0f, 0.0f, 0.0f);
    hdr.linearDepth = 0.0f;
    hdr.octWorldNormal = float2(0.5f, 0.5f);
    hdr.pixelCoordPacked = (px.y << 16) | (px.x & 0xFFFFu);
    hdr.valid = 0u;

    if (depth > 0.0f && depth < 0.99999f)
    {
        float2 uv = (float2(px) + 0.5f) / float2(max(fullW, 1u), max(fullH, 1u));
        float3 posVS = ReconstructViewPos(uv, depth);
        float3 posWS = mul(g_ViewInv, float4(posVS, 1.0f)).xyz;

        float3 normalVS = OctDecode(t_Normal.Load(int3(px, 0)).rg);
        float nLenSq = dot(normalVS, normalVS);
        normalVS = (nLenSq > 1e-6f) ? (normalVS * rsqrt(nLenSq)) : float3(0.0f, 0.0f, 1.0f);
        float3 normalWS = normalize(mul((float3x3)g_ViewInv, normalVS));

        hdr.worldPos = posWS;
        hdr.linearDepth = max(-posVS.z, 0.01f);
        hdr.octWorldNormal = OctEncode(normalWS);
        hdr.valid = 1u;
    }

    u_ProbeHeaders[probeIdx] = hdr;
}
