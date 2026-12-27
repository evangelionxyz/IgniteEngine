// Copyright (c) 2026 Evangelion Manuhutu
// Direct-indexed 64K 5D World-Space Spatial Hash Grid helpers (CPU mirror in scgi_types.hpp).
// Single 32-bit atomic key per slot (patchIdx == slotIdx): zero 2-word race, zero freeStack exhaustion.

#pragma once
#ifndef IGN_SCGI_HASH_HLSLI
#define IGN_SCGI_HASH_HLSLI

#include "scgi_common.hlsli"

#define SCGI_HASH_MASK      (SCGI_HASH_CAPACITY - 1u)
#define SCGI_MAX_PROBES     64u
#define SCGI_KEY_EMPTY      0u
#define SCGI_KEY_TOMBSTONE  0xFFFFFFFFu

static uint SCGI_SelectCascade(float3 worldPos, float3 camPos, float baseHalfExtent, uint activeCascades)
{
    float3 d = abs(worldPos - camPos);
    float maxDist = max(d.x, max(d.y, d.z));
    float safeHalf = max(baseHalfExtent, 1.0f);
    if (maxDist <= safeHalf)
        return 0u;
    float ratio = maxDist / safeHalf;
    uint c = uint(ceil(log2(ratio)));
    uint maxIdx = (activeCascades > 0u) ? (activeCascades - 1u) : 0u;
    return min(c, maxIdx);
}

static uint SCGI_QuantizeNormal14(float3 nIn)
{
    float lenSq = dot(nIn, nIn);
    float3 n = (lenSq > 1e-8f) ? (nIn * rsqrt(lenSq)) : float3(0.0f, 1.0f, 0.0f);
    float3 a = abs(n);
    float maxAxis = max(a.x, max(a.y, a.z));
    float minAxis = min(a.x, min(a.y, a.z));
    if (maxAxis > 0.78f || (maxAxis - minAxis) > 0.45f)
    {
        if (a.x >= a.y && a.x >= a.z) return (n.x >= 0.0f) ? 0u : 1u;
        if (a.y >= a.x && a.y >= a.z) return (n.y >= 0.0f) ? 2u : 3u;
        return (n.z >= 0.0f) ? 4u : 5u;
    }
    uint sx = (n.x >= 0.0f) ? 1u : 0u;
    uint sy = (n.y >= 0.0f) ? 2u : 0u;
    uint sz = (n.z >= 0.0f) ? 4u : 0u;
    return 6u + (sx | sy | sz);
}

// Single 32-bit packed key (exact mirror of PackSCGIPatchKeyCPU):
//   [0..8]   = cx (9 bits)
//   [9..16]  = cy (8 bits)
//   [17..25] = cz (9 bits)
//   [26..27] = cascade (2 bits)
//   [28..31] = (normalBin + 1) in [1..14] (guarantees != 0 empty and != 0xFFFFFFFF tombstone)
static uint SCGI_PackKeyFromCell(int3 cell, uint cascade, uint normalBin)
{
    return (uint(cell.x) & 0x1FFu)
        | ((uint(cell.y) & 0xFFu) << 9u)
        | ((uint(cell.z) & 0x1FFu) << 17u)
        | ((cascade & 0x3u) << 26u)
        | (((normalBin + 1u) & 0xFu) << 28u);
}

static uint SCGI_PackPatchKey(
    float3 worldPos,
    float3 worldNormal,
    float3 camPos,
    float baseHalfExtent,
    float baseCellSize,
    uint activeCascades,
    out uint cascade,
    out uint normalBin,
    out int3 cellCoord)
{
    float lenSq = dot(worldNormal, worldNormal);
    float3 n = (lenSq > 1e-8f) ? (worldNormal * rsqrt(lenSq)) : float3(0.0f, 1.0f, 0.0f);
    cascade = SCGI_SelectCascade(worldPos, camPos, baseHalfExtent, activeCascades);
    normalBin = SCGI_QuantizeNormal14(n);
    float cellSize = max(baseCellSize, 0.05f) * float(1u << cascade);
    // Nudge slightly along surface normal so axis-aligned planes on cell boundaries never Z-fight.
    float3 biasedPos = worldPos + n * (cellSize * 0.02f);
    cellCoord = int3(floor(biasedPos / cellSize));
    return SCGI_PackKeyFromCell(cellCoord, cascade, normalBin);
}

static uint SCGI_HashKey32(uint key)
{
    return SCGI_WangHash(key) & SCGI_HASH_MASK;
}

static float3 SCGI_CascadeDebugColor(uint c)
{
    if (c == 0u) return float3(0.15f, 0.90f, 0.35f);
    if (c == 1u) return float3(0.20f, 0.65f, 1.00f);
    if (c == 2u) return float3(1.00f, 0.78f, 0.15f);
    return float3(1.00f, 0.25f, 0.35f);
}

// Read-only lookup in direct-indexed hash table (SRV). Returns slotIdx (== patchIdx) or SCGI_INVALID_INDEX.
// Single-exit loop avoids DXC OpSwitch + multi-exit OpPhi miscompilation on AMD LLPC.
static uint SCGI_HashLookup(StructuredBuffer<SCGIPatchHashSlot> table, uint key)
{
    uint result = SCGI_INVALID_INDEX;
    bool done = false;
    uint baseSlot = SCGI_HashKey32(key);
    [loop]
    for (uint i = 0u; i < SCGI_MAX_PROBES && !done; ++i)
    {
        uint slotIdx = (baseSlot + i) & SCGI_HASH_MASK;
        uint cur = table[slotIdx].keyLo;
        if (cur == SCGI_KEY_EMPTY)
        {
            done = true;
        }
        else if (cur == key)
        {
            result = slotIdx;
            done = true;
        }
    }
    return result;
}

// Lock-free, duplicate-free 32-bit atomic insert-or-find (UAV).
// Directly returns slotIdx (== patchIdx) or SCGI_INVALID_INDEX if probe window is full.
// Single-exit loop structure avoids AMD LLPC multi-exit OpPhi miscompilation across atomics.
static uint SCGI_HashFindOrInsert(
    globallycoherent RWStructuredBuffer<SCGIPatchHashSlot> table,
    uint key,
    out bool outInserted)
{
    outInserted = false;
    uint result = SCGI_INVALID_INDEX;
    bool done = false;
    uint baseSlot = SCGI_HashKey32(key);
    uint firstTombstone = SCGI_INVALID_INDEX;

    [loop]
    for (uint i = 0u; i < SCGI_MAX_PROBES && !done; ++i)
    {
        uint slotIdx = (baseSlot + i) & SCGI_HASH_MASK;
        uint cur = table[slotIdx].keyLo;

        if (cur == key)
        {
            result = slotIdx;
            done = true;
        }
        else if (cur == SCGI_KEY_TOMBSTONE)
        {
            if (firstTombstone == SCGI_INVALID_INDEX)
                firstTombstone = slotIdx;
        }
        else if (cur == SCGI_KEY_EMPTY)
        {
            if (firstTombstone != SCGI_INVALID_INDEX)
            {
                uint prevT = 0u;
                InterlockedCompareExchange(table[firstTombstone].keyLo, SCGI_KEY_TOMBSTONE, key, prevT);
                if (prevT == SCGI_KEY_TOMBSTONE)
                {
                    outInserted = true;
                    result = firstTombstone;
                    done = true;
                }
                else if (prevT == key)
                {
                    result = firstTombstone;
                    done = true;
                }
            }
            if (!done)
            {
                uint prev = 0u;
                InterlockedCompareExchange(table[slotIdx].keyLo, SCGI_KEY_EMPTY, key, prev);
                if (prev == SCGI_KEY_EMPTY)
                {
                    outInserted = true;
                    result = slotIdx;
                    done = true;
                }
                else if (prev == key)
                {
                    result = slotIdx;
                    done = true;
                }
            }
        }
    }

    if (!done && firstTombstone != SCGI_INVALID_INDEX)
    {
        [loop]
        for (uint j = 0u; j < SCGI_MAX_PROBES && !done; ++j)
        {
            uint s = (firstTombstone + j) & SCGI_HASH_MASK;
            uint cur = table[s].keyLo;
            if (cur == key)
            {
                result = s;
                done = true;
            }
            else if (cur == SCGI_KEY_TOMBSTONE || cur == SCGI_KEY_EMPTY)
            {
                uint prev = 0u;
                InterlockedCompareExchange(table[s].keyLo, cur, key, prev);
                if (prev == cur)
                {
                    outInserted = true;
                    result = s;
                    done = true;
                }
                else if (prev == key)
                {
                    result = s;
                    done = true;
                }
            }
        }
    }
    return result;
}

#endif
