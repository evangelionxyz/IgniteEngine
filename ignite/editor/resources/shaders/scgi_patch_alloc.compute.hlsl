// Copyright (c) 2026 Evangelion Manuhutu
// Half-res visible 5D World-Space Patch allocation & active-list compaction.
// Uses direct-indexed 32-bit atomic hash table (patchIdx == slotIdx): zero 2-word race, zero duplicates.

#include "include/scgi_hash.hlsli"

cbuffer PatchAllocCB : register(b0, space0)
{
    float4x4 g_ProjInv;
    float4x4 g_ViewInv;
    float4   g_CamPosAndHalfExtent; // xyz = camPos, w = baseHalfExtent
    float4   g_CellParams;          // x = baseCellSize
    uint4    g_ResAndQuarter;       // xy = fullW/fullH, zw = hW/hH (half-res)
    uint4    g_FrameAndCascades;    // x = activeCascades, y = frameIndex
};

Texture2D<float>  t_Depth  : register(t0, space0);
Texture2D<float2> t_Normal : register(t1, space0);

globallycoherent RWStructuredBuffer<SCGIPatchHashSlot> u_HashTable   : register(u0, space0);
globallycoherent RWStructuredBuffer<SCGIPatchMeta>     u_PatchMeta   : register(u1, space0);
globallycoherent RWStructuredBuffer<uint>              u_ActiveStamp : register(u2, space0);
RWStructuredBuffer<uint>                               u_ActiveList  : register(u3, space0);
RWStructuredBuffer<uint>                               u_ActiveCount : register(u4, space0);
RWStructuredBuffer<SCGIPatchSHL1>                      u_PatchSH0    : register(u5, space0);
RWStructuredBuffer<SCGIPatchSHL1>                      u_PatchSH1    : register(u6, space0);
RWStructuredBuffer<uint>                               u_FreeCounter : register(u7, space0);

[numthreads(8, 8, 1)]
void main(uint3 DTid : SV_DispatchThreadID)
{
    if (DTid.x == 0u && DTid.y == 0u)
    {
        u_FreeCounter[0] = 0u;
    }

    uint hW = g_ResAndQuarter.z;
    uint hH = g_ResAndQuarter.w;
    if (DTid.x >= hW || DTid.y >= hH)
        return;

    uint fullW = g_ResAndQuarter.x;
    uint fullH = g_ResAndQuarter.y;
    uint activeCascades = g_FrameAndCascades.x;
    uint frameIdx = g_FrameAndCascades.y;
    uint stampVal = frameIdx + 1u;

    // Rotating 2x2 jitter covers every pixel within 4 frames
    uint jx = frameIdx & 1u;
    uint jy = (frameIdx >> 1u) & 1u;
    uint2 px = min(DTid.xy * 2u + uint2(jx, jy), uint2(fullW - 1u, fullH - 1u));

    float depth01 = t_Depth.Load(int3(px, 0));
    if (depth01 >= 0.9999f || depth01 <= 0.0f)
        return;

    float3 normalVS = OctDecode(t_Normal.Load(int3(px, 0)).rg);
    float nLenSq = dot(normalVS, normalVS);
    normalVS = (nLenSq > 1e-6f) ? (normalVS * rsqrt(nLenSq)) : float3(0.0f, 0.0f, 1.0f);
    float3 N = normalize(mul((float3x3)g_ViewInv, normalVS));

    float2 uv = (float2(px) + 0.5f) / float2(fullW, fullH);
    float3 worldPos = SCGI_ReconstructWorldPos(uv, depth01, g_ProjInv, g_ViewInv);
    if (dot(N, g_CamPosAndHalfExtent.xyz - worldPos) < 0.0f)
        N = -N;

    uint cascade, normalBin;
    int3 cellCoord;
    uint key = SCGI_PackPatchKey(
        worldPos,
        N,
        g_CamPosAndHalfExtent.xyz,
        g_CamPosAndHalfExtent.w,
        g_CellParams.x,
        activeCascades,
        cascade,
        normalBin,
        cellCoord);

    bool inserted = false;
    uint patchIdx = SCGI_HashFindOrInsert(u_HashTable, key, inserted);
    // Avoid early return after single-exit atomic hash loop (AMD LLPC control-flow workaround).
    if (patchIdx < SCGI_MAX_PATCHES)
    {
        uint prevStamp = 0u;
        InterlockedExchange(u_ActiveStamp[patchIdx], stampVal, prevStamp);

        if (inserted || prevStamp == 0u)
        {
            SCGIPatchMeta m;
            m.worldPos = worldPos;
            m.lastFrameSeen = frameIdx;
            m.worldNormal = N;
            m.sampleCount = 0u;
            u_PatchMeta[patchIdx] = m;

            if (inserted)
            {
                SCGIPatchSHL1 z;
                z.cR = float4(0.0f, 0.0f, 0.0f, 0.0f);
                z.cG = float4(0.0f, 0.0f, 0.0f, 0.0f);
                z.cB = float4(0.0f, 0.0f, 0.0f, 0.0f);
                z.meta = float4(0.0f, 0.0f, 0.0f, float(cascade));
                u_PatchSH0[patchIdx] = z;
                u_PatchSH1[patchIdx] = z;
            }
        }

        if (prevStamp != stampVal)
        {
            // Refresh representative position/normal once per frame so patches don't stay stuck on a crevice or leaf pixel.
            u_PatchMeta[patchIdx].worldPos = worldPos;
            u_PatchMeta[patchIdx].worldNormal = N;
            u_PatchMeta[patchIdx].lastFrameSeen = frameIdx;
            uint listIdx = 0u;
            InterlockedAdd(u_ActiveCount[0], 1u, listIdx);
            if (listIdx < SCGI_MAX_PATCHES)
            {
                u_ActiveList[listIdx] = patchIdx;
            }
        }
    }
}
