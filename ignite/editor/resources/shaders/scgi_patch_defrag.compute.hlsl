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
globallycoherent RWStructuredBuffer<uint>              u_ActiveStamp : register(u6, space0);
RWStructuredBuffer<uint>                               u_ActiveList  : register(u7, space0);
RWStructuredBuffer<uint>                               u_ActiveCount : register(u8, space0);

[numthreads(64, 1, 1)]
void main(uint3 DTid : SV_DispatchThreadID)
{
    uint frameIdx = g_Params.z;
    uint stampVal = frameIdx + 1u;

    // 1. Drain off-screen bounce patches queued by previous frame's PatchTrace
    uint bounceQueueCount = min(u_FreeCounter[0], 1024u);
    if (DTid.x < bounceQueueCount)
    {
        uint bIdx = u_FreeStack[DTid.x];
        if (bIdx < SCGI_MAX_PATCHES)
        {
            uint bKey = u_HashTable[bIdx].keyLo;
            if (bKey != SCGI_KEY_EMPTY && bKey != SCGI_KEY_TOMBSTONE)
            {
                uint prevStamp = 0u;
                InterlockedExchange(u_ActiveStamp[bIdx], stampVal, prevStamp);
                if (prevStamp != stampVal)
                {
                    u_PatchMeta[bIdx].lastFrameSeen = frameIdx;
                    uint listIdx = 0u;
                    InterlockedAdd(u_ActiveCount[0], 1u, listIdx);
                    if (listIdx < SCGI_MAX_PATCHES)
                    {
                        u_ActiveList[listIdx] = bIdx;
                    }
                }
            }
        }
    }

    uint budget = g_Params.y;
    if (DTid.x >= budget)
        return;

    uint hashCap = g_Extra.y;
    uint slotIdx = (g_Params.x + DTid.x) & (hashCap - 1u);
    uint key = u_HashTable[slotIdx].keyLo;
    if (key == SCGI_KEY_EMPTY)
        return;

    uint nextSlot = (slotIdx + 1u) & (hashCap - 1u);
    uint nextKey = u_HashTable[nextSlot].keyLo;

    if (key == SCGI_KEY_TOMBSTONE)
    {
        if (nextKey == SCGI_KEY_EMPTY)
        {
            uint prevT = 0u;
            InterlockedCompareExchange(u_HashTable[slotIdx].keyLo, SCGI_KEY_TOMBSTONE, SCGI_KEY_EMPTY, prevT);
        }
        return;
    }

    uint patchIdx = slotIdx;
    uint evictionFrames = g_Params.w;
    SCGIPatchMeta m = u_PatchMeta[patchIdx];

    uint age = (frameIdx >= m.lastFrameSeen) ? (frameIdx - m.lastFrameSeen) : 0u;
    uint storedCascade = (key >> 26u) & 0x3u;
    uint curCascade = SCGI_SelectCascade(m.worldPos, g_CamPosAndHalfExtent.xyz, g_CamPosAndHalfExtent.w, g_Extra.x);

    bool expired = (age > evictionFrames);
    bool staleUntraced = (m.sampleCount == 0u) && (age > 8u);
    bool wrongCascade = (storedCascade != curCascade) && (age > 4u);
    float3 d = abs(m.worldPos - g_CamPosAndHalfExtent.xyz);
    float maxDist = max(d.x, max(d.y, d.z));
    float outerExtent = max(g_CamPosAndHalfExtent.w, 1.0f) * float(1u << min(g_Extra.x, 4u)) * 1.25f;
    bool outOfRange = maxDist > outerExtent;

    if (expired || staleUntraced || wrongCascade || outOfRange)
    {
        uint replaceKey = (nextKey == SCGI_KEY_EMPTY) ? SCGI_KEY_EMPTY : SCGI_KEY_TOMBSTONE;
        uint prev = 0u;
        InterlockedCompareExchange(u_HashTable[slotIdx].keyLo, key, replaceKey, prev);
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
            u_ActiveStamp[patchIdx] = 0u;
        }
    }
}
