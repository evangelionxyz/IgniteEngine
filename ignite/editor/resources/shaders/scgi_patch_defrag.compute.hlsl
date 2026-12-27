// Copyright (c) 2026 Evangelion Manuhutu
// Rolling budget eviction & defrag for direct-indexed 32-bit 5D patch hash table.

#include "include/scgi_hash.hlsli"

cbuffer PatchDefragCB : register(b0, space0)
{
    float4 g_CamPosAndHalfExtent;
    uint4  g_Params; // x = startSlot, y = budget, z = frameIndex, w = evictionFrames
    uint4  g_Extra;  // x = activeCascades, y = hashCap, z = 0, w = 0
};

globallycoherent RWStructuredBuffer<SCGIPatchHashSlot> u_HashTable   : register(u0, space0);
RWStructuredBuffer<SCGIPatchMeta>                      u_PatchMeta   : register(u1, space0);
RWStructuredBuffer<uint>                               u_FreeStack   : register(u2, space0);
RWStructuredBuffer<uint>                               u_FreeCounter : register(u3, space0);
RWStructuredBuffer<SCGIPatchSHL1>                      u_PatchSH0    : register(u4, space0);
RWStructuredBuffer<SCGIPatchSHL1>                      u_PatchSH1    : register(u5, space0);

[numthreads(64, 1, 1)]
void main(uint3 DTid : SV_DispatchThreadID)
{
    uint budget = g_Params.y;
    if (DTid.x >= budget)
        return;

    uint hashCap = g_Extra.y;
    uint slotIdx = (g_Params.x + DTid.x) & (hashCap - 1u);
    uint key = u_HashTable[slotIdx].keyLo;
    if (key == SCGI_KEY_EMPTY || key == SCGI_KEY_TOMBSTONE)
        return;

    uint patchIdx = slotIdx;
    uint frameIdx = g_Params.z;
    uint evictionFrames = g_Params.w;
    SCGIPatchMeta m = u_PatchMeta[patchIdx];

    bool expired = (frameIdx > m.lastFrameSeen) && ((frameIdx - m.lastFrameSeen) > evictionFrames);
    float3 d = abs(m.worldPos - g_CamPosAndHalfExtent.xyz);
    float maxDist = max(d.x, max(d.y, d.z));
    float outerExtent = max(g_CamPosAndHalfExtent.w, 1.0f) * float(1u << min(g_Extra.x, 4u)) * 1.25f;
    bool outOfRange = maxDist > outerExtent;

    if (expired || outOfRange)
    {
        uint prev = 0u;
        InterlockedCompareExchange(u_HashTable[slotIdx].keyLo, key, SCGI_KEY_TOMBSTONE, prev);
        if (prev == key)
        {
            SCGIPatchSHL1 z;
            z.cR = float4(0.0f, 0.0f, 0.0f, 0.0f);
            z.cG = float4(0.0f, 0.0f, 0.0f, 0.0f);
            z.cB = float4(0.0f, 0.0f, 0.0f, 0.0f);
            z.meta = float4(0.0f, 0.0f, 0.0f, 0.0f);
            u_PatchSH0[patchIdx] = z;
            u_PatchSH1[patchIdx] = z;
            u_PatchMeta[patchIdx].sampleCount = 0u;
        }
    }
}
