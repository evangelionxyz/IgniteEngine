// Copyright (c) 2026 Evangelion Manuhutu
// GPU Compute HLBVH TLAS builder (fallback when VK_KHR_ray_query / DXR 1.1 is unavailable).
// Modes:
//   0 = Morton code generation + clear refit flags
//   1 = Bitonic sort step (j, k)
//   2 = Karras (2012) parallel binary radix tree construction
//   3 = Bottom-up atomic AABB refit
//   4 = Trivial 0 or 1 instance tree

#include "include/scgi_common.hlsli"

cbuffer HLBVHCB : register(b0, space0)
{
    float4 g_SceneMin;     // xyz = boundsMin
    float4 g_SceneInvSize; // xyz = 1 / extent
    uint4  g_StageParams;  // x = mode, y = j, z = k, w = 0
    uint4  g_Counts;       // x = instanceCount, y = paddedCount, zw = 0
};

StructuredBuffer<SCGIInstanceAABB> t_AABBs : register(t0, space0);

RWStructuredBuffer<uint>         u_MortonCodes   : register(u0, space0);
RWStructuredBuffer<uint>         u_SortedIndices : register(u1, space0);
RWStructuredBuffer<SCGITLASNode> u_TLASNodes     : register(u2, space0);
RWStructuredBuffer<uint>         u_RefitFlags    : register(u3, space0);

static uint ExpandBits(uint v)
{
    v = (v * 0x00010001u) & 0xFF0000FFu;
    v = (v * 0x00000101u) & 0x0F00F00Fu;
    v = (v * 0x00000011u) & 0xC30C30C3u;
    v = (v * 0x00000005u) & 0x49249249u;
    return v;
}

static uint Morton3D(float3 p01)
{
    float3 c = clamp(p01, 0.0f, 1.0f) * 1023.0f;
    return (ExpandBits(uint(c.x)) << 2u) | (ExpandBits(uint(c.y)) << 1u) | ExpandBits(uint(c.z));
}

static int CommonPrefix(int i, int j, uint count)
{
    if (j < 0 || j >= int(count))
        return -1;
    uint ci = u_MortonCodes[i];
    uint cj = u_MortonCodes[j];
    if (ci == cj)
        return 32 + int(31u - firstbithigh(uint(i ^ j)));
    return int(31u - firstbithigh(ci ^ cj));
}

[numthreads(64, 1, 1)]
void main(uint3 DTid : SV_DispatchThreadID)
{
    uint idx = DTid.x;
    uint count = g_Counts.x;
    uint padded = g_Counts.y;
    uint mode = g_StageParams.x;

    // Mode 4: trivial 0/1 instance TLAS
    if (mode == 4u)
    {
        if (idx == 0u)
        {
            SCGITLASNode root;
            root.leftChild = -1;
            root.rightChild = -1;
            root.parent = -1;
            root.isLeaf = 1u;
            root._pad = 0u;
            if (count == 1u)
            {
                SCGIInstanceAABB ab = t_AABBs[0];
                root.boundsMin = ab.boundsMin;
                root.boundsMax = ab.boundsMax;
                root.instanceIndex = ab.instanceIndex;
            }
            else
            {
                root.boundsMin = float3(0.0f, 0.0f, 0.0f);
                root.boundsMax = float3(-1.0f, -1.0f, -1.0f);
                root.instanceIndex = SCGI_INVALID_INDEX;
            }
            u_TLASNodes[0] = root;
        }
        return;
    }

    // Mode 0: Morton codes & refit flag clear
    if (mode == 0u)
    {
        if (idx >= padded)
            return;
        if (idx < count)
        {
            SCGIInstanceAABB ab = t_AABBs[idx];
            float3 center = 0.5f * (ab.boundsMin + ab.boundsMax);
            float3 p01 = (center - g_SceneMin.xyz) * g_SceneInvSize.xyz;
            u_MortonCodes[idx] = Morton3D(p01);
            u_SortedIndices[idx] = idx;
            u_RefitFlags[idx] = 0u;
        }
        else
        {
            u_MortonCodes[idx] = 0xFFFFFFFFu;
            u_SortedIndices[idx] = 0xFFFFFFFFu;
        }
        return;
    }

    // Mode 1: Bitonic sort step
    if (mode == 1u)
    {
        if (idx >= padded)
            return;
        uint j = g_StageParams.y;
        uint k = g_StageParams.z;
        uint partner = idx ^ j;
        if (partner > idx && partner < padded)
        {
            bool ascending = ((idx & k) == 0u);
            uint m0 = u_MortonCodes[idx];
            uint m1 = u_MortonCodes[partner];
            if ((ascending && m0 > m1) || (!ascending && m0 < m1))
            {
                uint tmpI = u_SortedIndices[idx];
                u_MortonCodes[idx] = m1;
                u_MortonCodes[partner] = m0;
                u_SortedIndices[idx] = u_SortedIndices[partner];
                u_SortedIndices[partner] = tmpI;
            }
        }
        return;
    }

    // Mode 2: Karras (2012) radix tree construction
    // Internal nodes: [0, count - 2]; Leaf nodes: [count - 1, 2*count - 2]
    if (mode == 2u)
    {
        if (idx >= count)
            return;
        uint leafOffset = count - 1u;

        // Write leaf node
        uint instSlot = u_SortedIndices[idx];
        SCGIInstanceAABB ab = t_AABBs[instSlot];
        SCGITLASNode leaf;
        leaf.boundsMin = ab.boundsMin;
        leaf.boundsMax = ab.boundsMax;
        leaf.leftChild = -1;
        leaf.rightChild = -1;
        leaf.parent = -1;
        leaf.isLeaf = 1u;
        leaf.instanceIndex = ab.instanceIndex;
        leaf._pad = 0u;
        u_TLASNodes[leafOffset + idx] = leaf;

        if (idx >= count - 1u)
            return;

        // Determine direction and range [first, last] for internal node idx
        int i = int(idx);
        int d = (CommonPrefix(i, i + 1, count) - CommonPrefix(i, i - 1, count) >= 0) ? 1 : -1;
        int dMin = CommonPrefix(i, i - d, count);
        int lMax = 2;
        while (CommonPrefix(i, i + lMax * d, count) > dMin)
            lMax *= 2;
        int l = 0;
        for (int t = lMax / 2; t >= 1; t /= 2)
        {
            if (CommonPrefix(i, i + (l + t) * d, count) > dMin)
                l += t;
        }
        int j = i + l * d;
        int first = min(i, j);
        int last = max(i, j);

        // Find split position
        int dNode = CommonPrefix(first, last, count);
        int split = first;
        int step = last - first;
        do
        {
            step = (step + 1) >> 1;
            int newSplit = split + step;
            if (newSplit < last && CommonPrefix(first, newSplit, count) > dNode)
                split = newSplit;
        } while (step > 1);

        int childA = (split == first) ? int(leafOffset) + split : split;
        int childB = (split + 1 == last) ? int(leafOffset) + split + 1 : split + 1;

        u_TLASNodes[idx].leftChild = childA;
        u_TLASNodes[idx].rightChild = childB;
        u_TLASNodes[idx].isLeaf = 0u;
        u_TLASNodes[idx].instanceIndex = SCGI_INVALID_INDEX;
        if (idx == 0u)
            u_TLASNodes[0].parent = -1;

        u_TLASNodes[childA].parent = i;
        u_TLASNodes[childB].parent = i;
        u_RefitFlags[idx] = 0u;
        return;
    }

    // Mode 3: Bottom-up atomic AABB refit
    if (mode == 3u)
    {
        if (idx >= count)
            return;
        uint leafOffset = count - 1u;
        int cur = u_TLASNodes[leafOffset + idx].parent;
        [loop]
        for (uint guard = 0u; guard < 128u && cur >= 0; ++guard)
        {
            uint prev = 0u;
            InterlockedAdd(u_RefitFlags[uint(cur)], 1u, prev);
            if (prev == 0u)
                break; // First child to arrive exits; second child computes parent AABB

            int lc = u_TLASNodes[cur].leftChild;
            int rc = u_TLASNodes[cur].rightChild;
            u_TLASNodes[cur].boundsMin = min(u_TLASNodes[lc].boundsMin, u_TLASNodes[rc].boundsMin);
            u_TLASNodes[cur].boundsMax = max(u_TLASNodes[lc].boundsMax, u_TLASNodes[rc].boundsMax);
            DeviceMemoryBarrier();
            cur = u_TLASNodes[cur].parent;
        }
    }
}
