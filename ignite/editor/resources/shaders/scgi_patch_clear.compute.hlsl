// Copyright (c) 2026 Evangelion Manuhutu
// Clears 5D Patch Cache hash table, free stack, active list count, and SH buffers.

#include "include/scgi_common.hlsli"

cbuffer PatchClearCB : register(b0, space0)
{
    uint4 g_Counts; // x = hashCap, y = maxPatches, z = clearMode (0 = activeCount, 1 = full, 2 = SH-only), w = 0
};

RWStructuredBuffer<SCGIPatchHashSlot> u_HashTable   : register(u0, space0);
RWStructuredBuffer<SCGIPatchMeta>     u_PatchMeta   : register(u1, space0);
RWStructuredBuffer<uint>              u_ActiveStamp : register(u2, space0);
RWStructuredBuffer<uint>              u_FreeStack   : register(u3, space0);
RWStructuredBuffer<uint>              u_FreeCounter : register(u4, space0);
RWStructuredBuffer<uint>              u_ActiveCount : register(u5, space0);
RWStructuredBuffer<SCGIPatchSHL1>     u_PatchSH0    : register(u6, space0);
RWStructuredBuffer<SCGIPatchSHL1>     u_PatchSH1    : register(u7, space0);
RWStructuredBuffer<SCGIPatchSHL1>     u_PatchSHRaw  : register(u8, space0);

[numthreads(64, 1, 1)]
void main(uint3 DTid : SV_DispatchThreadID)
{
    uint idx = DTid.x;
    uint clearMode = g_Counts.z;
    if (clearMode == 0u)
    {
        if (idx == 0u)
            u_ActiveCount[0] = 0u;
        return;
    }

    uint hashCap = g_Counts.x;
    uint maxPatches = g_Counts.y;

    if (clearMode == 2u)
    {
        // SH-only clear: keep HashTable, PatchMeta pos/normal/lastFrameSeen, and ActiveStamp intact
        if (idx < maxPatches)
        {
            SCGIPatchSHL1 z;
            z.cR = float4(0.0f, 0.0f, 0.0f, 0.0f);
            z.cG = float4(0.0f, 0.0f, 0.0f, 0.0f);
            z.cB = float4(0.0f, 0.0f, 0.0f, 0.0f);
            z.meta = float4(0.0f, 0.0f, 0.0f, 0.0f);
            u_PatchSH0[idx] = z;
            u_PatchSH1[idx] = z;
            u_PatchSHRaw[idx] = z;
            u_PatchMeta[idx].sampleCount = 0u;
        }
        if (idx == 0u)
        {
            u_ActiveCount[0] = 0u;
            u_FreeCounter[0] = 0u;
        }
        return;
    }

    if (idx < hashCap)
    {
        SCGIPatchHashSlot empty;
        empty.keyLo = 0u;
        empty.keyHi = 0u;
        empty.patchIndex = 0u;
        empty._pad = 0u;
        u_HashTable[idx] = empty;
    }

    if (idx < maxPatches)
    {
        SCGIPatchMeta m;
        m.worldPos = float3(0.0f, 0.0f, 0.0f);
        m.lastFrameSeen = 0u;
        m.worldNormal = float3(0.0f, 1.0f, 0.0f);
        m.sampleCount = 0u;
        u_PatchMeta[idx] = m;
        u_ActiveStamp[idx] = 0u;
        u_FreeStack[idx] = 0u;

        SCGIPatchSHL1 z;
        z.cR = float4(0.0f, 0.0f, 0.0f, 0.0f);
        z.cG = float4(0.0f, 0.0f, 0.0f, 0.0f);
        z.cB = float4(0.0f, 0.0f, 0.0f, 0.0f);
        z.meta = float4(0.0f, 0.0f, 0.0f, 0.0f);
        u_PatchSH0[idx] = z;
        u_PatchSH1[idx] = z;
        u_PatchSHRaw[idx] = z;
    }

    if (idx == 0u)
    {
        u_FreeCounter[0] = 0u;
        u_ActiveCount[0] = 0u;
    }
}
