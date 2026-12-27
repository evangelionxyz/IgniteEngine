// Copyright (c) 2026 Evangelion Manuhutu
// Shared GPU structures & helpers for 5D World-Space Patch Surface Cache GI.
// Byte-exact mirror of ignite/graphics/gi/scgi_types.hpp.

#pragma once
#ifndef IGN_SCGI_COMMON_HLSLI
#define IGN_SCGI_COMMON_HLSLI

#include "binding_helpers.hlsli"
#include "helpers.hlsli"
#include "sh.hlsli"

#define SCGI_HASH_CAPACITY     131072u
#define SCGI_MAX_PATCHES       131072u
#define SCGI_NUM_CASCADES      4u
#define SCGI_MAX_LIGHT_POOL    8192u
#define SCGI_MAX_EMISSIVE_TRIS 4096u
#define SCGI_INVALID_INDEX     0xFFFFFFFFu

#define SCGI_MAT_FLAG_DOUBLE_SIDED 1u
#define SCGI_MAT_FLAG_ALPHA_CUTOUT 2u
#define SCGI_MAT_FLAG_EMISSIVE     4u

#define SCGI_PI 3.14159265359f

// 32 bytes
struct SCGIVertex
{
    float3 pos;
    float  u;
    float3 normal;
    float  v;
};

// 192 bytes
struct SCGIMeshInstanceGPU
{
    float4x4 worldMatrix;
    float4x4 invWorldMatrix;
    float4   baseColorFactor;
    float4   emissiveAndLum; // rgb = linear emissive, w = emissionLuminance
    uint     vertexOffset;
    uint     indexOffset;
    uint     blasNodeOffset;
    uint     blasTriOffset;
    int      albedoTexIndex;
    int      emissiveTexIndex;
    uint     materialFlags;
    uint     entityId;
};

// 32 bytes
struct SCGIBVHNode
{
    float3 boundsMin;
    uint   leftFirst;
    float3 boundsMax;
    uint   triCount;
};

// 48 bytes
struct SCGITLASNode
{
    float3 boundsMin;
    int    leftChild;
    float3 boundsMax;
    int    rightChild;
    int    parent;
    uint   isLeaf;
    uint   instanceIndex;
    uint   _pad;
};

// 32 bytes
struct SCGIInstanceAABB
{
    float3 boundsMin;
    uint   instanceIndex;
    float3 boundsMax;
    uint   _pad;
};

// 64 bytes
struct SCGIEmissiveTriGPU
{
    float3 v0;
    float  area;
    float3 v1;
    float  cdf;
    float3 v2;
    float  pdf;
    float3 radiance;
    uint   instanceIndex;
};

// 48 bytes
struct SCGILightHitPoint
{
    float3 worldPos;
    float  pdf;
    float3 worldNormal;
    uint   lightType; // 0 = point, 1 = spot
    float3 radiance;
    float  valid;
};

// 16 bytes: keyLo == 0 empty, keyLo == 0xFFFFFFFF tombstone
struct SCGIPatchHashSlot
{
    uint keyLo;
    uint keyHi;
    uint patchIndex;
    uint _pad;
};

// 32 bytes
struct SCGIPatchMeta
{
    float3 worldPos;
    uint   lastFrameSeen;
    float3 worldNormal;
    uint   sampleCount;
};

// 64 bytes (mirrors sh.hlsli L1 ordering)
struct SCGIPatchSHL1
{
    float4 cR;   // Y00, Y1-1(y), Y10(z), Y11(x)
    float4 cG;
    float4 cB;
    float4 meta; // x = variance, y = valid (0/1), z = sampleCount, w = cascade
};

// 48 bytes (mirrors GPUTerrainSDFDesc)
struct GPUTerrainSDFDesc
{
    float3 worldOrigin;
    float  worldSize;
    float  maxHeight;
    uint   heightmapTexIndex;
    uint   terrainCardIndex;
    uint   valid;
    uint   splat0TexIndex;
    uint   splat1TexIndex;
    uint   _pad0;
    uint   _pad1;
};

struct SCGIRayHit
{
    bool   hit;
    float  t;
    float3 worldPos;
    float3 worldNormal;
    float3 albedo;
    float3 emission;
    uint   instanceIndex;
    bool   isTerrain;
    bool   isFrontFace;
};

static uint SCGI_WangHash(uint s)
{
    s = (s ^ 61u) ^ (s >> 16u);
    s *= 9u;
    s = s ^ (s >> 4u);
    s *= 0x27d4eb2du;
    s = s ^ (s >> 15u);
    return s;
}

static float SCGI_Rand01(inout uint state)
{
    state = state * 747796405u + 2891336453u;
    uint word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
    word = (word >> 22u) ^ word;
    return float(word) * (1.0f / 4294967296.0f);
}

static float SCGI_Luminance(float3 c)
{
    return max(0.0f, dot(c, float3(0.2126f, 0.7152f, 0.0722f)));
}

static float3 SCGI_SanitizeFloat3(float3 v)
{
    return (any(isnan(v)) || any(isinf(v))) ? float3(0.0f, 0.0f, 0.0f) : v;
}

static float4 SCGI_SanitizeFloat4(float4 v)
{
    return (any(isnan(v)) || any(isinf(v))) ? float4(0.0f, 0.0f, 0.0f, 0.0f) : v;
}

static float3 SCGI_ClampFirefly(float3 c, float maxLum)
{
    if (any(isnan(c)) || any(isinf(c)))
        return float3(0.0f, 0.0f, 0.0f);
    c = max(c, 0.0f);
    float lum = SCGI_Luminance(c);
    if (lum > maxLum && lum > 1e-6f)
        return c * (maxLum / lum);
    return c;
}

static float3 SCGI_CosineSampleHemisphere(float2 u, float3 N, out float pdf)
{
    float r = sqrt(saturate(u.x));
    float phi = 2.0f * SCGI_PI * u.y;
    float x = r * cos(phi);
    float y = r * sin(phi);
    float z = sqrt(max(0.0f, 1.0f - u.x));
    float3 T, B;
    BuildOrthonormalBasis(N, T, B);
    pdf = max(z / SCGI_PI, 1e-5f);
    return normalize(T * x + B * y + N * z);
}

static float3 SCGI_ReconstructWorldPos(float2 uv, float depth01, float4x4 projInv, float4x4 viewInv)
{
    // NRI normalizes viewport coordinates to D3D12 top-left origin: v=0 -> ndc.y=+1
    float2 ndcXY = float2(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f);
    float4 viewH = mul(projInv, float4(ndcXY, depth01, 1.0f));
    float3 viewPos = viewH.xyz / max(abs(viewH.w), 1e-6f) * sign(viewH.w >= 0.0f ? 1.0f : -1.0f);
    return mul(viewInv, float4(viewPos, 1.0f)).xyz;
}

static float3 SCGI_EvalSHL1Raw(SCGIPatchSHL1 sh, float3 N)
{
    float b[4];
    float lenSq = dot(N, N);
    float3 safeN = (lenSq > 1e-12f) ? (N * rsqrt(lenSq)) : float3(0.0f, 1.0f, 0.0f);
    SHBasisL1(safeN, b);
    float4 vb = float4(b[0], b[1], b[2], b[3]);
    float4 cR = SCGI_SanitizeFloat4(sh.cR);
    float4 cG = SCGI_SanitizeFloat4(sh.cG);
    float4 cB = SCGI_SanitizeFloat4(sh.cB);
    return max(SCGI_SanitizeFloat3(float3(dot(cR, vb), dot(cG, vb), dot(cB, vb))), 0.0f);
}

static void SCGI_AccumulateSHL1(inout SCGIPatchSHL1 sh, float3 dir, float3 radiance)
{
    float3 safeRad = SCGI_SanitizeFloat3(radiance);
    float lenSq = dot(dir, dir);
    if (lenSq <= 1e-12f)
        return;
    float b[4];
    SHBasisL1(dir * rsqrt(lenSq), b);
    float4 vb = float4(b[0], b[1], b[2], b[3]);
    sh.cR += safeRad.r * vb;
    sh.cG += safeRad.g * vb;
    sh.cB += safeRad.b * vb;
}

// Convert radiance SH (unconvolved) into cosine-convolved diffuse irradiance / PI SH
// (matching sh.hlsli convention so EvalSHIrradianceL1 returns diffuse exitance per unit albedo).
static SCGIPatchSHL1 SCGI_ConvolveCosineL1OverPI(SCGIPatchSHL1 raw)
{
    const float4 kConv = float4(1.0f, 2.0f / 3.0f, 2.0f / 3.0f, 2.0f / 3.0f);
    SCGIPatchSHL1 outSH;
    outSH.cR = raw.cR * kConv;
    outSH.cG = raw.cG * kConv;
    outSH.cB = raw.cB * kConv;
    outSH.meta = raw.meta;
    return outSH;
}

static float3 SCGI_EvalSkySH(float4 skySH[9], float3 N)
{
    return EvalSHIrradiance4(skySH, N);
}

static float3 SCGI_SampleSkyRadiance(int cubeIdx, int mipCount, float4 skySH[9], int enableIBL, float3 dir, SamplerState samp)
{
    if (enableIBL == 0)
        return float3(0.0f, 0.0f, 0.0f);
    if (cubeIdx >= 0)
    {
        TextureCube<float4> skyCube = ResourceDescriptorHeap[SafeBindlessIndex(cubeIdx)];
        float mip = clamp(float(max(mipCount - 1, 0)) * 0.25f, 0.0f, float(max(mipCount - 1, 0)));
        return max(skyCube.SampleLevel(samp, dir, mip).rgb, 0.0f);
    }
    return SCGI_EvalSkySH(skySH, dir);
}

#endif
