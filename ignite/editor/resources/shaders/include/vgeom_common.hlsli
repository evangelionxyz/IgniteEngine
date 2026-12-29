// Copyright (c) 2026 Evangelion Manuhutu
// Shared GPU structures, Visibility Buffer bit-packing, and analytical barycentrics
// for Virtualized Geometry (no Mesh Shaders).

#pragma once
#ifndef IGN_VGEOM_COMMON_HLSLI
#define IGN_VGEOM_COMMON_HLSLI

// Matches ignite::VirtualClusterGPU in mesh_optimizer.hpp (128 bytes, std430/D3D12 safe).
struct VirtualClusterGPU
{
    float3 boundCenter;
    float  boundRadius;

    float3 lodBoundCenter;
    float  lodBoundRadius;

    float3 parentBoundCenter;
    float  parentBoundRadius;

    float3 coneAxis;
    float  coneCutoff;

    float3 aabbMin;
    uint   vertexOffset;

    float3 aabbMax;
    uint   triangleOffset;

    float  lodError;
    float  parentError;
    uint   vertexCount;
    uint   triangleCount;

    uint   lodLevel;
    uint   groupId;
    uint   meshMaxLod;
    uint   _pad;
};

// Matches ignite::VirtualVertexGPU (64 bytes, 4 x float4, identical in std430 & D3D12).
struct VirtualVertexGPU
{
    float4 posAndU;        // xyz = position, w = uv.x
    float4 normAndV;       // xyz = normal,   w = uv.y
    float4 tangentAndSign; // xyz = tangent,  w = bitangent handedness sign (+1 / -1)
    float4 color;          // rgba vertex color
};

// Matches ignite::VirtualClusterCandidateGPU (16 bytes).
struct VirtualClusterCandidateGPU
{
    uint objectIndex;
    uint clusterIndex;
    uint materialIndex;
    uint flags; // bit0 = disableConeCull
};

// Matches ignite::VisibleClusterGPU (16 bytes).
struct VisibleClusterGPU
{
    uint objectIndex;
    uint clusterIndex;
    uint materialIndex;
    uint flags;
};

// Visibility Buffer (R32_UINT) layout:
//   0                -> empty / sky background
//   bit  31          -> raster path flag (0 = HW Indirect VS/PS, 1 = SW Compute Rasterizer)
//   bits 7..30 (24b) -> visibleClusterIndex + 1 (up to 16,777,214 clusters per path)
//   bits 0..6  (7b)  -> triangleIndex (0..127)
#define VGEOM_SW_RASTER_BIT 0x80000000u
#define VGEOM_TRI_MASK      0x7Fu

uint PackVisID(uint visibleClusterIdx, uint triIdx, bool isSWRaster)
{
    uint packed = (((visibleClusterIdx + 1u) & 0x00FFFFFFu) << 7u) | (triIdx & VGEOM_TRI_MASK);
    return isSWRaster ? (packed | VGEOM_SW_RASTER_BIT) : packed;
}

bool UnpackVisID(uint visID, out uint outVisibleClusterIdx, out uint outTriIdx, out bool outIsSWRaster)
{
    outVisibleClusterIdx = 0u;
    outTriIdx = 0u;
    outIsSWRaster = false;

    uint payload = visID & ~VGEOM_SW_RASTER_BIT;
    uint clusterPlusOne = payload >> 7u;
    if (clusterPlusOne == 0u)
        return false;

    outIsSWRaster = (visID & VGEOM_SW_RASTER_BIT) != 0u;
    outVisibleClusterIdx = clusterPlusOne - 1u;
    outTriIdx = payload & VGEOM_TRI_MASK;
    return true;
}

uint FetchClusterLocalVertexIndex(StructuredBuffer<uint> clusterTriangles, uint triangleByteOffset, uint cornerIdx)
{
    uint byteOffset = triangleByteOffset + cornerIdx;
    uint packedWord = clusterTriangles[byteOffset >> 2u];
    return (packedWord >> ((byteOffset & 3u) * 8u)) & 0xFFu;
}

// Perspective-correct barycentric weights and exact pixel-space partial derivatives
// (in NRI top-left Y-down screen space: ndc.y = 1 - 2 * v).
struct VGeomBarycentrics
{
    float3 w;
    float3 dwDx;
    float3 dwDy;
    bool   valid;
};

VGeomBarycentrics ComputeVGeomBarycentrics(
    float4 clip0, float4 clip1, float4 clip2,
    float2 pixelPos, float2 invScreenSize)
{
    VGeomBarycentrics result;
    result.w = float3(1.0f / 3.0f, 1.0f / 3.0f, 1.0f / 3.0f);
    result.dwDx = float3(0.0f, 0.0f, 0.0f);
    result.dwDy = float3(0.0f, 0.0f, 0.0f);
    result.valid = false;

    float invW0 = 1.0f / max(abs(clip0.w), 1e-6f);
    float invW1 = 1.0f / max(abs(clip1.w), 1e-6f);
    float invW2 = 1.0f / max(abs(clip2.w), 1e-6f);
    invW0 = (clip0.w < 0.0f) ? -invW0 : invW0;
    invW1 = (clip1.w < 0.0f) ? -invW1 : invW1;
    invW2 = (clip2.w < 0.0f) ? -invW2 : invW2;

    float2 ndc0 = clip0.xy * invW0;
    float2 ndc1 = clip1.xy * invW1;
    float2 ndc2 = clip2.xy * invW2;

    // Pixel center in NDC (top-left origin: x goes right, y goes down -> ndc.y flips).
    float2 uv = pixelPos * invScreenSize;
    float2 ndcP = float2(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f);

    // NDC step per pixel (+1 px in X = +2 * invScreenSize.x; +1 px in Y = -2 * invScreenSize.y).
    float dNdcDx = 2.0f * invScreenSize.x;
    float dNdcDy = -2.0f * invScreenSize.y;

    float2 e1 = ndc1 - ndc0;
    float2 e2 = ndc2 - ndc0;
    float det = e1.x * e2.y - e1.y * e2.x;
    if (abs(det) < 1e-12f)
    {
        return result;
    }

    float invDet = 1.0f / det;
    float2 rel = ndcP - ndc0;
    float l1 = (rel.x * e2.y - rel.y * e2.x) * invDet;
    float l2 = (e1.x * rel.y - e1.y * rel.x) * invDet;
    float l0 = 1.0f - l1 - l2;

    // Screen-space barycentric derivatives wrt pixel X and Y.
    float dl1_dNdcX = e2.y * invDet;
    float dl1_dNdcY = -e2.x * invDet;
    float dl2_dNdcX = -e1.y * invDet;
    float dl2_dNdcY = e1.x * invDet;

    float3 dlDx = float3(-(dl1_dNdcX + dl2_dNdcX), dl1_dNdcX, dl2_dNdcX) * dNdcDx;
    float3 dlDy = float3(-(dl1_dNdcY + dl2_dNdcY), dl1_dNdcY, dl2_dNdcY) * dNdcDy;

    float3 q = float3(l0 * invW0, l1 * invW1, l2 * invW2);
    float denom = q.x + q.y + q.z;
    if (abs(denom) < 1e-12f)
    {
        return result;
    }

    float invDenom = 1.0f / denom;
    result.w = q * invDenom;

    // Quotient rule for perspective-correct barycentric derivatives:
    //   d(q_i / D) = (dq_i * D - q_i * dD) / D^2
    float3 dqDx = dlDx * float3(invW0, invW1, invW2);
    float3 dqDy = dlDy * float3(invW0, invW1, invW2);
    float dDenomDx = dqDx.x + dqDx.y + dqDx.z;
    float dDenomDy = dqDy.x + dqDy.y + dqDy.z;

    result.dwDx = (dqDx - result.w * dDenomDx) * invDenom;
    result.dwDy = (dqDy - result.w * dDenomDy) * invDenom;
    result.valid = true;
    return result;
}

#endif // IGN_VGEOM_COMMON_HLSLI
