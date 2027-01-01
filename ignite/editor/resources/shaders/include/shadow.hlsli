// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_SHADOW_HLSLI
#define IGN_SHADOW_HLSLI

#include "binding_helpers.hlsli"
#include "helpers.hlsli"

#define NUM_CASCADES 4

struct CascadesShadows
{
    float4x4 lightViewProjection[NUM_CASCADES];
    
    float4 cascadeSplits; // view-space distances (camera space z positive forward magnitude)
    
    float shadowStrength;
    float minBias;
    float maxBias;
    float pcfRadius;

    int cascadeIndex;
    float shadowTexelSize;
    int softShadows;
    float padding;
};

// ---------------------------------------------------------------------------
// 16-tap Poisson disk in unit-disk space.
// Samples are hand-tuned for good coverage without visible patterns.
// ---------------------------------------------------------------------------
static const float2 k_PoissonDisk[16] =
{
    float2(-0.94201624f, -0.39906216f),
    float2(0.94558609f, -0.76890725f),
    float2(-0.09418410f, -0.92938870f),
    float2(0.34495938f, 0.29387760f),
    float2(-0.91588581f, 0.45771432f),
    float2(-0.81544232f, -0.87912464f),
    float2(-0.38277543f, 0.27676845f),
    float2(0.97484398f, 0.75648379f),
    float2(0.44323325f, -0.97511554f),
    float2(0.53742981f, -0.47373420f),
    float2(-0.26496911f, -0.41893023f),
    float2(0.79197514f, 0.19090188f),
    float2(-0.24188840f, 0.99706507f),
    float2(-0.81409955f, 0.91437590f),
    float2(0.19984126f, 0.78641367f),
    float2(0.14383161f, -0.14100790f)
};

// Balanced, zero-mean 4-tap antipodal Poisson disk for local shadow PCF
static const float2 k_LocalShadowDisk4[4] =
{
    float2( 0.3827f,  0.9239f),
    float2(-0.3827f, -0.9239f),
    float2(-0.9239f,  0.3827f),
    float2( 0.9239f, -0.3827f)
};

static int GetCascadeIndex(float4 cascadeSplits, float viewDepth)
{
    if (viewDepth < cascadeSplits.x)
        return 0;
    if (viewDepth < cascadeSplits.y)
        return 1;
    if (viewDepth < cascadeSplits.z)
        return 2;
    return 3;
}

// ---------------------------------------------------------------------------
// Interleaved-gradient noise hash — fast, low-correlation per-pixel rotation
// angle used to decorrelate Poisson taps across neighbouring pixels, which
// removes the regular banding you get from an unrotated disk.
// Reference: Jimenez 2014, "Next-Generation Post Processing in Call of Duty"
// ---------------------------------------------------------------------------
static float InterleavedGradientNoise(float2 screenPos)
{
    float3 magic = float3(0.06711056f, 0.00583715f, 52.9829189f);
    return frac(magic.z * frac(dot(screenPos, magic.xy)));
}

static float SampleCascadeBilinearPCF(Texture2DArray shadowMap, SamplerState shadowSampler,
    float2 uv, int cascadeIdx, float compareDepth, float texelSize)
{
    float mapSize = 1.0f / texelSize;
    float2 texelCoord = uv * mapSize - 0.5f;
    float2 f = frac(texelCoord);
    // Snap gather center to the upper-left corner of the 2x2 texel quad.
    // HLSL GatherRed returns: w=(0,0), z=(1,0), x=(0,1), y=(1,1).
    float2 gatherUV = saturate((floor(texelCoord) + 1.0f) * texelSize);
    float4 depths = shadowMap.GatherRed(shadowSampler, float3(gatherUV, float(cascadeIdx)));
    float4 vis = step(compareDepth, depths);
    float top = lerp(vis.w, vis.z, f.x);
    float bot = lerp(vis.x, vis.y, f.x);
    return lerp(top, bot, f.y);
}

// Vogel (golden-angle) disk: evenly distributed for any tap count, so wide PCSS kernels
// stay low-discrepancy instead of the fixed 16-tap Poisson set that bands/dithers when scaled up.
static float2 VogelDiskSample(int i, int count, float rotation)
{
    float r = sqrt((float(i) + 0.5f) / float(count));
    float theta = float(i) * 2.3999632f + rotation;
    return float2(cos(theta), sin(theta)) * r;
}

// PCSS blocker search using unfiltered texel loads (a filtered fetch would average depths
// across texels and corrupt the blocker estimate). Returns false if no blocker was found.
static bool PCSSFindBlocker(Texture2DArray shadowMap, float2 uv, int cascadeIdx, float compareDepth,
    float texelSize, float searchTexels, float rotation, int tapCount, float2 depthGradUV, float maxPlaneDelta, out float avgBlockerDepth)
{
    float mapSize = 1.0f / texelSize;
    int maxCoord = int(mapSize) - 1;
    float sum = 0.0f;
    float count = 0.0f;
    for (int i = 0; i < tapCount; ++i)
    {
        float2 offs = VogelDiskSample(i, tapCount, rotation) * searchTexels;
        int2 texel = clamp(int2(floor(uv * mapSize + offs)), int2(0, 0), int2(maxCoord, maxCoord));
        float d = shadowMap.Load(int4(texel, cascadeIdx, 0)).r;
        float planeDelta = clamp(dot(depthGradUV, offs * texelSize), -maxPlaneDelta, maxPlaneDelta);
        if (d < compareDepth + planeDelta)
        {
            sum += d;
            count += 1.0f;
        }
    }
    avgBlockerDepth = (count > 0.0f) ? (sum / count) : 1.0f;
    return count > 0.0f;
}

static float SampleCascadePCF(CascadesShadows csm, Texture2DArray shadowMap, SamplerState shadowSampler,
    int cascadeIdx, float3 worldPos, float3 normal, float3 lightDirection, float2 screenPos, bool isBlendTap = false)
{
    float4x4 lightVP = csm.lightViewProjection[cascadeIdx];
    float invHalfExtentX = max(length(lightVP[0].xyz), 1e-6f);
    float ndcPerMeter = max(length(lightVP[2].xyz), 1e-6f);
    float ts = csm.shadowTexelSize > 0.0f ? csm.shadowTexelSize : (1.0f / 2048.0f);
    float worldTexelSize = (2.0f / invHalfExtentX) * ts;

    // Slope-scaled normal offset + physical meter depth bias (capped per cascade texel)
    // eliminates shadow acne with double-sided CSM casters without visible cascade boundary jumps.
    float cosTheta = saturate(dot(normal, lightDirection));
    float3 shadowWorldPos = worldPos + normal * (worldTexelSize * (1.0f * (1.0f - cosTheta)));

    float4 lightSpace = mul(lightVP, float4(shadowWorldPos, 1.0f));
    float3 ndc = lightSpace.xyz / lightSpace.w;
    float2 shadowUV = ndc.xy * 0.5f + 0.5f;
    float shadowDepth = ndc.z; // orthoZO outputs z in [0,1] for both D3D12 and Vulkan
    // NRI normalizes viewport coordinates to D3D12 top-left origin on both D3D12 and Vulkan,
    // so ndc.y = +1 maps to row 0 (v = 0) and ndc.y = -1 maps to row H (v = 1).
    shadowUV.y = 1.0f - shadowUV.y;

    if (shadowUV.x < 0.0f || shadowUV.x > 1.0f ||
        shadowUV.y < 0.0f || shadowUV.y > 1.0f ||
        shadowDepth < 0.0f || shadowDepth > 1.0f)
    {
        return 1.0f;
    }

    float loBias = min(csm.minBias, csm.maxBias);
    float hiBias = max(csm.minBias, csm.maxBias);
    float baseBias = lerp(hiBias, loBias, cosTheta);
    float biasMeters = clamp(baseBias * 20.0f, worldTexelSize * 0.5f, worldTexelSize * 2.0f);
    float bias = biasMeters * ndcPerMeter;
    float compareDepth = shadowDepth - bias;

    int qualityLevel = (csm.padding > 0.5f) ? (int(csm.padding + 0.5f) & 15) : 2;
    if (csm.softShadows == 0 || qualityLevel == 0)
    {
        float visibility = SampleCascadeBilinearPCF(shadowMap, shadowSampler, shadowUV, cascadeIdx, compareDepth, ts);
        return saturate(lerp(1.0f, visibility, csm.shadowStrength));
    }

    // ---- PCSS ----
    // pcfRadius doubles as the artistic light size: it scales the penumbra growth with
    // blocker-receiver distance and bounds the blocker search region.
    float lightSize = clamp(csm.pcfRadius, 0.5f, 8.0f);
    float cascadeScale = 1.0f / (1.0f + float(cascadeIdx) * 0.45f);

    float angle = InterleavedGradientNoise(screenPos) * 6.2831853f;

    int blockerTaps = (qualityLevel <= 1) ? 8  : ((qualityLevel == 2) ? 12 : 16);
    int filterTaps  = (qualityLevel <= 1) ? 12 : ((qualityLevel == 2) ? 24 : 32);

    float searchTexels = clamp(lightSize * 3.0f, 2.0f, 16.0f) * cascadeScale;
    float avgBlocker;
    // Receiver-plane depth gradient (d depth / d uv) from the surface normal, analytic so it is
    // safe under divergent control flow (no ddx/ddy). lightVP = S*R, so the NDC-space plane
    // normal is S^-2 * (lightVP3x3 * N). Clamped slope avoids blow-up at grazing angles.
    float3 nM = mul((float3x3)lightVP, normal);
    float sx = max(length(lightVP[0].xyz), 1e-6f);
    float sy = max(length(lightVP[1].xyz), 1e-6f);
    float sz = max(length(lightVP[2].xyz), 1e-6f);
    float3 nNdc = float3(nM.x / (sx * sx), nM.y / (sy * sy), nM.z / (sz * sz));
    float nz = nNdc.z;
    nz = (abs(nz) < 1e-4f) ? 1e-4f : nz;
    float2 gradNdc = -float2(nNdc.x, nNdc.y) / nz;
    // NDC -> UV: x scale 0.5, y scale -0.5 (flipped).
    float2 depthGradUV = float2(gradNdc.x * 2.0f, -gradNdc.y * 2.0f);
    float gradLen = length(depthGradUV);
    float maxGrad = (bias * 8.0f) / max(ts * 2.0f, 1e-6f);
    if (gradLen > maxGrad)
        depthGradUV *= maxGrad / gradLen;
    float maxPlaneDelta = bias * 8.0f;

    if (!PCSSFindBlocker(shadowMap, shadowUV, cascadeIdx, compareDepth, ts, searchTexels, angle, blockerTaps, depthGradUV, maxPlaneDelta, avgBlocker))
    {
        // No occluder in the search region: fully lit, no filtering needed.
        return 1.0f;
    }

    // Receiver-blocker distance in meters (ortho => linear depth).
    float dzMeters = max(compareDepth - avgBlocker, 0.0f) / ndcPerMeter;
    // Penumbra width in shadow texels; 0.02 * lightSize ~ tan(half-angle) of the light disk.
    float penumbraTexels = dzMeters * (0.02f * lightSize) / max(worldTexelSize, 1e-6f);
    float maxFilter = clamp(lightSize * 6.0f, 2.0f, 24.0f) * cascadeScale;
    float filterRadius = clamp(penumbraTexels, 1.0f, maxFilter);

    float2 radiusUV = float2(ts, ts) * filterRadius;
    float visibility = 0.0f;
    for (int i = 0; i < filterTaps; ++i)
    {
        float2 offs = VogelDiskSample(i, filterTaps, angle) * radiusUV;
        float tapCompare = compareDepth + clamp(dot(depthGradUV, offs), -maxPlaneDelta, maxPlaneDelta);
        visibility += SampleCascadeBilinearPCF(shadowMap, shadowSampler, saturate(shadowUV + offs), cascadeIdx, tapCompare, ts);
    }
    visibility /= float(filterTaps);

    return saturate(lerp(1.0f, visibility, csm.shadowStrength));
}

static float SampleShadow(CascadesShadows csm, Texture2DArray shadowMap, SamplerState shadowSampler,
    float4x4 cameraView, float3 worldPos, float3 normal, float3 lightDirection, float2 screenPos)
{
    if (csm.shadowStrength <= 0.001f)
    {
        return 1.0f;
    }

    float3 viewPos = mul(cameraView, float4(worldPos, 1.0f)).xyz;
    float viewDepth = -viewPos.z;
    int cascadeIdx = clamp(GetCascadeIndex(csm.cascadeSplits, viewDepth), 0, NUM_CASCADES - 1);

    float shadowVis = SampleCascadePCF(csm, shadowMap, shadowSampler, cascadeIdx, worldPos, normal, lightDirection, screenPos, false);
    if (cascadeIdx < NUM_CASCADES - 1)
    {
        float splitFar = (cascadeIdx == 0) ? csm.cascadeSplits.x : ((cascadeIdx == 1) ? csm.cascadeSplits.y : csm.cascadeSplits.z);
        float splitNear = (cascadeIdx == 0) ? 0.0f : ((cascadeIdx == 1) ? csm.cascadeSplits.x : csm.cascadeSplits.y);
        float blendZone = max((splitFar - splitNear) * 0.20f, 1.0f);
        float blendStart = splitFar - blendZone;
        if (viewDepth > blendStart)
        {
            float nextVis = SampleCascadePCF(csm, shadowMap, shadowSampler, cascadeIdx + 1, worldPos, normal, lightDirection, screenPos, true);
            float t = smoothstep(0.0f, 1.0f, (viewDepth - blendStart) / max(blendZone, 1e-4f));
            shadowVis = lerp(shadowVis, nextVis, t);
        }
    }
    return shadowVis;
}

static void CubeDirToFaceUV(float3 d, out int face, out float2 uv)
{
    float3 ad = abs(d);
    float sc, tc, ma;
    if (ad.x >= ad.y && ad.x >= ad.z)
    {
        ma = ad.x;
        face = (d.x >= 0.0f) ? 0 : 1;
        sc = (d.x >= 0.0f) ? -d.z : d.z;
        tc = -d.y;
    }
    else if (ad.y >= ad.x && ad.y >= ad.z)
    {
        ma = ad.y;
        face = (d.y >= 0.0f) ? 2 : 3;
        sc = d.x;
        tc = (d.y >= 0.0f) ? d.z : -d.z;
    }
    else
    {
        ma = ad.z;
        face = (d.z >= 0.0f) ? 4 : 5;
        sc = (d.z >= 0.0f) ? d.x : -d.x;
        tc = -d.y;
    }
    float invMa = 1.0f / max(ma, 1e-6f);
    uv = float2(sc * invMa, tc * invMa) * 0.5f + 0.5f;
}

static float3 CubeFaceUVToDir(int face, float2 uv)
{
    float sc = uv.x * 2.0f - 1.0f;
    float tc = uv.y * 2.0f - 1.0f;
    if (face == 0) return float3( 1.0f, -tc, -sc);
    if (face == 1) return float3(-1.0f, -tc,  sc);
    if (face == 2) return float3( sc,  1.0f,  tc);
    if (face == 3) return float3( sc, -1.0f, -tc);
    if (face == 4) return float3( sc, -tc,  1.0f);
    return                float3(-sc, -tc, -1.0f);
}

static float4 GatherLocalShadowCubeQuad(
    bool hasStaticCube,
    bool hasDynamicCube,
    TextureCubeArray<float4> staticCubes,
    TextureCubeArray<float4> dynamicCubes,
    SamplerState samp,
    float3 gatherDir,
    float sliceF)
{
    float4 sDepths = hasStaticCube ? staticCubes.GatherRed(samp, float4(gatherDir, sliceF)) : float4(1.0f, 1.0f, 1.0f, 1.0f);
    float4 dDepths = hasDynamicCube ? dynamicCubes.GatherRed(samp, float4(gatherDir, sliceF)) : float4(1.0f, 1.0f, 1.0f, 1.0f);
    return min(sDepths, dDepths);
}

static float SampleLocalCubeBilinearPCF(
    bool hasStaticCube,
    bool hasDynamicCube,
    TextureCubeArray<float4> staticCubes,
    TextureCubeArray<float4> dynamicCubes,
    SamplerState samp,
    float3 sampleDir,
    float sliceF,
    float compareDist,
    float res)
{
    int face;
    float2 uv;
    CubeDirToFaceUV(sampleDir, face, uv);
    float2 texelCoord = uv * res - 0.5f;
    float2 fl = floor(texelCoord);
    // At the 1-texel cube face border, let hardware seamless cubemap GatherRed average across faces.
    if (fl.x < 0.0f || fl.y < 0.0f || fl.x >= (res - 1.0f) || fl.y >= (res - 1.0f))
    {
        float4 dBorder = GatherLocalShadowCubeQuad(hasStaticCube, hasDynamicCube, staticCubes, dynamicCubes, samp, sampleDir, sliceF);
        return dot(step(compareDist, dBorder), 0.25f);
    }

    float2 f = texelCoord - fl;
    float2 gatherUV = (fl + 1.0f) / res;
    float3 gatherDir = CubeFaceUVToDir(face, gatherUV);
    float4 depths = GatherLocalShadowCubeQuad(hasStaticCube, hasDynamicCube, staticCubes, dynamicCubes, samp, gatherDir, sliceF);
    // HLSL GatherRed returns: w=(0,0), z=(1,0), x=(0,1), y=(1,1)
    float4 vis = step(compareDist, depths);
    float top = lerp(vis.w, vis.z, f.x);
    float bot = lerp(vis.x, vis.y, f.x);
    return lerp(top, bot, f.y);
}

static float SampleLocalCubeArrayTap(int cubeArrayIdx, SamplerState samp, float3 dir, int sliceIndex, float normDist, float bias)
{
    if (cubeArrayIdx < 0)
    {
        return 1.0f;
    }

    TextureCubeArray<float4> shadowCubes = ResourceDescriptorHeap[SafeBindlessIndex(cubeArrayIdx)];
    return SampleLocalCubeBilinearPCF(true, false, shadowCubes, shadowCubes, samp, normalize(dir), float(sliceIndex), normDist - bias, 512.0f);
}

static float ComputeLocalReceiverPlaneCompareDist(
    float3 N,
    float3 sampleDir,
    float ndl,
    float normDist,
    float bias,
    float maxPlaneShift)
{
    float tapNormDist = normDist;
    float tapNdl = dot(N, -sampleDir);
    if (ndl > 0.05f && tapNdl > 0.03f)
    {
        float planeDist = normDist * (ndl / tapNdl);
        tapNormDist = clamp(planeDist, max(normDist - maxPlaneShift, 0.0f), normDist + maxPlaneShift);
    }
    return tapNormDist - bias;
}

static float SampleLocalPointOrSpotShadow(
    int staticCubeArrayIdx,
    int dynamicCubeArrayIdx,
    SamplerState samp,
    float4 shadowParams,
    float3 lightPos,
    float lightRange,
    float3 worldPos,
    float3 N,
    float2 screenPos,
    float localShadowRes = 1024.0f,
    int shadowQualityLevel = 2)
{
    if (shadowParams.x < -0.5f || lightRange <= 1e-4f || shadowParams.w <= 0.001f)
    {
        return 1.0f;
    }
    if (staticCubeArrayIdx < 0 && dynamicCubeArrayIdx < 0)
    {
        return 1.0f;
    }

    int sliceIndex = int(shadowParams.x + 0.5f);
    float baseBias = shadowParams.y;
    float pcfRadius = shadowParams.z;
    float strength = saturate(shadowParams.w);

    float3 rawToWorld = worldPos - lightPos;
    float rawDist = length(rawToWorld);
    if (rawDist >= lightRange || rawDist <= 1e-4f)
    {
        return 1.0f;
    }

    float3 rawDir = rawToWorld / rawDist;
    float ndl = saturate(dot(N, -rawDir));
    float res = max(localShadowRes, 64.0f);
    float worldTexel = (2.0f * rawDist) / res;
    float3 shadowWorldPos = worldPos + N * (worldTexel * (0.75f + 1.25f * (1.0f - ndl)));

    float3 toWorld = shadowWorldPos - lightPos;
    float dist = length(toWorld);
    if (dist >= lightRange || dist <= 1e-4f)
    {
        return 1.0f;
    }

    float3 dir = toWorld / dist;
    float dirNdl = saturate(dot(N, -dir));
    float bias = max(baseBias * (0.25f + 0.75f * (1.0f - ndl)), 0.0005f);
    float normDist = dist / lightRange;

    const bool hasStaticCube = (staticCubeArrayIdx >= 0);
    const bool hasDynamicCube = (dynamicCubeArrayIdx >= 0);
    TextureCubeArray<float4> staticCubes = ResourceDescriptorHeap[SafeBindlessIndex(staticCubeArrayIdx)];
    TextureCubeArray<float4> dynamicCubes = ResourceDescriptorHeap[SafeBindlessIndex(dynamicCubeArrayIdx)];
    float sliceF = float(sliceIndex);

    float vis = 1.0f;
    if (pcfRadius <= 1e-4f || shadowQualityLevel <= 0)
    {
        vis = SampleLocalCubeBilinearPCF(hasStaticCube, hasDynamicCube, staticCubes, dynamicCubes, samp, dir, sliceF, normDist - bias, res);
    }
    else
    {
        float3 T, B;
        BuildOrthonormalBasis(dir, T, B);

        float texelAngle = 2.0f / res;
        float minAngle = texelAngle * 1.35f;
        float maxAngle = clamp(pcfRadius * 0.85f, minAngle * 1.5f, 0.045f);
        float searchAngle = maxAngle + texelAngle;
        float lightRadius = clamp(pcfRadius, 0.001f, 0.15f) * 4.0f;

        float angle = InterleavedGradientNoise(screenPos) * 6.2831853f;

        int blockerTaps = (shadowQualityLevel == 1) ? 6 : ((shadowQualityLevel == 2) ? 10 : 14);
        int filterTaps  = (shadowQualityLevel == 1) ? 12 : ((shadowQualityLevel == 2) ? 24 : 32);

        // Step 1: Unfiltered GatherRed PCSS blocker search (4 exact texels per tap, no phantom linear depth averaging).
        float searchPlaneShift = min(searchAngle * 2.5f * normDist + bias * 2.0f, 0.08f);
        float blockerSum = 0.0f;
        float blockerCount = 0.0f;
        for (int b = 0; b < blockerTaps; ++b)
        {
            float2 offs = VogelDiskSample(b, blockerTaps, angle) * searchAngle;
            float3 sampleDir = normalize(dir + T * offs.x + B * offs.y);
            float tapCompare = ComputeLocalReceiverPlaneCompareDist(N, sampleDir, dirNdl, normDist, bias, searchPlaneShift);
            float4 d4 = GatherLocalShadowCubeQuad(hasStaticCube, hasDynamicCube, staticCubes, dynamicCubes, samp, sampleDir, sliceF);
            [unroll]
            for (int c = 0; c < 4; ++c)
            {
                if (d4[c] < tapCompare)
                {
                    blockerSum += d4[c];
                    blockerCount += 1.0f;
                }
            }
        }

        if (blockerCount <= 0.0f)
        {
            return 1.0f;
        }

        // Step 2: Distance-proportional angular penumbra estimation.
        float avgBlockerDist = max((blockerSum / blockerCount) * lightRange, 0.05f);
        float penumbraRatio = max(dist - avgBlockerDist, 0.0f) / avgBlockerDist;
        float penumbraAngle = (lightRadius * penumbraRatio) / max(dist, 0.1f);
        float filterAngle = clamp(penumbraAngle, minAngle, maxAngle);

        // Step 3: Vogel-disk sub-texel bilinear cubemap PCF filter.
        float filterPlaneShift = min(filterAngle * 2.5f * normDist + bias * 2.0f, 0.08f);
        float accum = 0.0f;
        for (int i = 0; i < filterTaps; ++i)
        {
            float2 offs = VogelDiskSample(i, filterTaps, angle) * filterAngle;
            float3 sampleDir = normalize(dir + T * offs.x + B * offs.y);
            float tapCompare = ComputeLocalReceiverPlaneCompareDist(N, sampleDir, dirNdl, normDist, bias, filterPlaneShift);
            accum += SampleLocalCubeBilinearPCF(hasStaticCube, hasDynamicCube, staticCubes, dynamicCubes, samp, sampleDir, sliceF, tapCompare, res);
        }
        vis = accum / float(filterTaps);
    }

    return saturate(lerp(1.0f, vis, strength));
}

#endif
