// Copyright (c) 2026 Evangelion Manuhutu
// 5D World-Space Patch ray tracing & multi-bounce radiance gathering.
// Supports:
//   - Uniform hemisphere rays with analytical L1 SH projection (exact energy for Lambertian E/pi)
//   - Multi-bounce lookup from previous frame's filtered L1 SH patch cache
//   - Optional Bounce Patch Allocation for unseen secondary hits
//   - Optional Local-Light Bidirectional RIS reconnection from LightHitPool
//   - Optional Explicit Emissive Triangle MIS (balance heuristic)

#include "scene.hlsli"
#include "shadow.hlsli"
#include "scgi_hash.hlsli"

cbuffer PatchTraceCB : register(b0, space0)
{
    GPUTerrainSDFDesc g_Terrain;
    float4            g_SunColor;          // rgb = linear color, w = intensity
    float4            g_SunDirection;      // xyz = direction toward sun
    float4            g_SkySH[9];
    int4              g_SkyParams;         // x = cubeIdx, y = mipCount, z = enableIBL, w = hasCSM
    float4            g_CamPosAndHalfExt;  // xyz = camPos, w = baseHalfExtent
    float4            g_CellAndPower;      // x = baseCellSize, y = maxTraceDist, z = totalEmissivePower, w = bounceScale
    uint4             g_RayCounts;         // x = raysPerPatch, y = warmUpMult, z = risCandidates, w = frameIndex
    uint4             g_SceneCounts;       // x = instanceCount, y = tlasRootNode, z = emissiveTriCount, w = bounceCount
    uint4             g_FlagsAndLights;    // x = activeCascades, y = gatherFlags, z = numPointLights, w = numSpotLights
};

cbuffer CSMBuffer    : register(b1, space0) { CascadesShadows g_CSM; }
cbuffer PointLightCB : register(b2, space0) { PointLight g_PointLights[MAX_POINT_LIGHTS]; }
cbuffer SpotLightCB  : register(b3, space0) { SpotLight  g_SpotLights[MAX_SPOT_LIGHTS]; }

StructuredBuffer<SCGIMeshInstanceGPU> t_Instances      : register(t0, space0);
StructuredBuffer<SCGIVertex>          t_Vertices       : register(t1, space0);
StructuredBuffer<uint>                t_Indices        : register(t2, space0);
StructuredBuffer<SCGIBVHNode>         t_BLASNodes      : register(t3, space0);
StructuredBuffer<uint>                t_BLASTriIndices : register(t4, space0);

#if defined(SCGI_USE_RAY_QUERY) && (SCGI_USE_RAY_QUERY == 1) && defined(IGN_HAS_RAY_QUERY)
RaytracingAccelerationStructure t_TLAS : register(t5, space0);
#else
StructuredBuffer<SCGITLASNode> t_TLASNodes : register(t5, space0);
#endif

Texture2DArray                        t_CSMShadowMap   : register(t6, space0);
StructuredBuffer<uint>                t_ActiveList     : register(t7, space0);
StructuredBuffer<uint>                t_ActiveCount    : register(t8, space0);
StructuredBuffer<SCGIPatchSHL1>       t_PatchSHPrev    : register(t9, space0);
StructuredBuffer<SCGILightHitPoint>   t_LightHitPool   : register(t10, space0);
StructuredBuffer<uint>                t_LightHitCount  : register(t11, space0);
StructuredBuffer<SCGIEmissiveTriGPU>  t_EmissiveTris   : register(t12, space0);

globallycoherent RWStructuredBuffer<SCGIPatchHashSlot> u_HashTable      : register(u0, space0);
RWStructuredBuffer<SCGIPatchMeta>     u_PatchMeta      : register(u1, space0);
RWStructuredBuffer<uint>              u_FreeStack      : register(u2, space0);
RWStructuredBuffer<uint>              u_FreeCounter    : register(u3, space0);
RWStructuredBuffer<SCGIPatchSHL1>     u_PatchSHRaw     : register(u4, space0);

SamplerState s_LinearClamp   : register(s0, space0);
SamplerState s_ShadowSampler : register(s1, space0);

#include "scgi_trace.hlsli"

static uint SCGI_HashLookupRW(uint key)
{
    uint result = SCGI_INVALID_INDEX;
    bool done = false;
    uint baseSlot = SCGI_HashKey32(key);
    [loop]
    for (uint i = 0u; i < SCGI_MAX_PROBES && !done; ++i)
    {
        uint slotIdx = (baseSlot + i) & SCGI_HASH_MASK;
        uint cur = u_HashTable[slotIdx].keyLo;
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

static float3 EvalDirectSunAtHit(float3 hitPos, float3 hitN, uint instCount, uint tlasRoot, float maxDist, float rayBias)
{
    float sunIntensity = g_SunColor.w;
    if (sunIntensity <= 1e-4f)
        return float3(0.0f, 0.0f, 0.0f);
    float3 L = normalize(g_SunDirection.xyz);
    float ndl = saturate(dot(hitN, L));
    if (ndl <= 0.001f)
        return float3(0.0f, 0.0f, 0.0f);
    bool occluded = SCGI_TraceAnyHit(hitPos + hitN * rayBias, L, 0.02f, maxDist, instCount, tlasRoot, g_Terrain);
    if (occluded)
        return float3(0.0f, 0.0f, 0.0f);
    return (g_SunColor.rgb * sunIntensity) * (ndl / SCGI_PI);
}

static float3 EvalDirectLocalLightsAtHit(
    float3 hitPos,
    float3 hitN,
    uint numPoint,
    uint numSpot,
    uint instCount,
    uint tlasRoot)
{
    float3 total = float3(0.0f, 0.0f, 0.0f);
    float3 ro = hitPos + hitN * 0.03f;

    [loop]
    for (uint i = 0u; i < min(numPoint, uint(MAX_POINT_LIGHTS)); ++i)
    {
        PointLight pl = g_PointLights[i];
        float range = pl.positionAndRange.w;
        float3 emit = pl.color.rgb * pl.color.a;
        if (range <= 0.05f || SCGI_Luminance(emit) <= 1e-4f)
            continue;
        float3 toL = pl.positionAndRange.xyz - hitPos;
        float dist = length(toL);
        if (dist >= range || dist <= 1e-4f)
            continue;
        float3 L = toL / dist;
        float ndl = saturate(dot(hitN, L));
        if (ndl <= 0.001f)
            continue;
        float att = saturate(1.0f - (dist / range)) / max(pl.attenuation.x + pl.attenuation.y * dist + pl.attenuation.z * dist * dist, 1e-4f);
        float3 contrib = emit * att * (ndl / SCGI_PI);
        if (SCGI_Luminance(contrib) <= 1e-4f)
            continue;
        if (!SCGI_TraceAnyHit(ro, L, 0.02f, max(dist - 0.06f, 0.03f), instCount, tlasRoot, g_Terrain))
        {
            total += contrib;
        }
    }

    [loop]
    for (uint si = 0u; si < min(numSpot, uint(MAX_SPOT_LIGHTS)); ++si)
    {
        SpotLight sl = g_SpotLights[si];
        float range = sl.positionAndRange.w;
        float3 emit = sl.color.rgb * sl.color.a;
        if (range <= 0.05f || SCGI_Luminance(emit) <= 1e-4f)
            continue;
        float3 toL = sl.positionAndRange.xyz - hitPos;
        float dist = length(toL);
        if (dist >= range || dist <= 1e-4f)
            continue;
        float3 L = toL / dist;
        float ndl = saturate(dot(hitN, L));
        if (ndl <= 0.001f)
            continue;
        float cosOuter = sl.directionAndAngle.w;
        float cosInner = sl.attenuation.w;
        float theta = dot(-L, normalize(sl.directionAndAngle.xyz));
        float spot = saturate((theta - cosOuter) / max(cosInner - cosOuter, 1e-4f));
        if (spot <= 0.001f)
            continue;
        float att = saturate(1.0f - (dist / range)) * spot / max(sl.attenuation.x + sl.attenuation.y * dist + sl.attenuation.z * dist * dist, 1e-4f);
        float3 contrib = emit * att * (ndl / SCGI_PI);
        if (SCGI_Luminance(contrib) <= 1e-4f)
            continue;
        if (!SCGI_TraceAnyHit(ro, L, 0.02f, max(dist - 0.06f, 0.03f), instCount, tlasRoot, g_Terrain))
        {
            total += contrib;
        }
    }

    return total;
}

static float3 EvalBounceFromPrevCache(
    float3 hitPos,
    float3 hitN,
    uint instCount,
    uint tlasRoot,
    float maxDist,
    float baseHalfExt,
    float baseCellSize,
    uint activeCascades,
    uint bounceCount,
    bool allowAlloc,
    uint frameIdx)
{
    if (bounceCount == 0u)
        return float3(0.0f, 0.0f, 0.0f);

    uint cascade, normalBin;
    int3 cellCoord;
    uint key = SCGI_PackPatchKey(hitPos, hitN, g_CamPosAndHalfExt.xyz, baseHalfExt, baseCellSize, activeCascades,
        cascade, normalBin, cellCoord);

    uint idx = SCGI_HashLookupRW(key);
    if (idx != SCGI_INVALID_INDEX && idx < SCGI_MAX_PATCHES)
    {
        SCGIPatchSHL1 prev = t_PatchSHPrev[idx];
        if (prev.meta.y > 0.5f)
        {
            return SCGI_EvalSHL1Raw(prev, hitN) * g_CellAndPower.w;
        }
    }

    if ((cascade + 1u) < activeCascades)
    {
        float fbCellSize = max(baseCellSize, 0.05f) * float(1u << (cascade + 1u));
        float3 fbBiased = hitPos + hitN * (fbCellSize * 0.02f);
        int3 fbCell = int3(floor(fbBiased / fbCellSize));
        uint fbKey = SCGI_PackKeyFromCell(fbCell, cascade + 1u, normalBin);
        uint fbIdx = SCGI_HashLookupRW(fbKey);
        if (fbIdx != SCGI_INVALID_INDEX && fbIdx < SCGI_MAX_PATCHES)
        {
            SCGIPatchSHL1 fbPrev = t_PatchSHPrev[fbIdx];
            if (fbPrev.meta.y > 0.5f)
            {
                return SCGI_EvalSHL1Raw(fbPrev, hitN) * g_CellAndPower.w;
            }
        }
    }

    if (idx == SCGI_INVALID_INDEX && allowAlloc)
    {
        bool inserted = false;
        uint newIdx = SCGI_HashFindOrInsert(u_HashTable, key, inserted);
        if (inserted && newIdx < SCGI_MAX_PATCHES)
        {
            SCGIPatchMeta m;
            m.worldPos = hitPos;
            m.lastFrameSeen = frameIdx;
            m.worldNormal = hitN;
            m.sampleCount = 0u;
            u_PatchMeta[newIdx] = m;

            uint qIdx = 0u;
            InterlockedAdd(u_FreeCounter[0], 1u, qIdx);
            if (qIdx < 1024u)
            {
                u_FreeStack[qIdx] = newIdx;
            }
        }
    }
    return float3(0.0f, 0.0f, 0.0f);
}

static float3 SampleUniformHemisphere(float2 u, float3 N)
{
    float z = saturate(u.x);
    float r = sqrt(max(0.0f, 1.0f - z * z));
    float phi = 2.0f * SCGI_PI * u.y;
    float3 T, B;
    BuildOrthonormalBasis(N, T, B);
    return normalize(T * (r * cos(phi)) + B * (r * sin(phi)) + N * z);
}

[numthreads(64, 1, 1)]
void main(uint3 DTid : SV_DispatchThreadID)
{
    uint activeCount = min(t_ActiveCount[0], SCGI_MAX_PATCHES);
    if (DTid.x >= activeCount)
        return;

    uint patchIdx = t_ActiveList[DTid.x];
    if (patchIdx >= SCGI_MAX_PATCHES)
        return;

    SCGIPatchMeta meta = u_PatchMeta[patchIdx];
    float3 P = meta.worldPos;
    float3 N = normalize(dot(meta.worldNormal, meta.worldNormal) > 1e-6f ? meta.worldNormal : float3(0.0f, 1.0f, 0.0f));

    uint activeCascades = g_FlagsAndLights.x;
    uint gatherFlags = g_FlagsAndLights.y;
    bool useRIS = (gatherFlags & 1u) != 0u;
    bool useEmissiveMIS = (gatherFlags & 2u) != 0u;
    bool allowBounceAlloc = (gatherFlags & 4u) != 0u;

    uint baseRays = max(g_RayCounts.x, 1u);
    uint warmUpMult = max(g_RayCounts.y, 1u);
    uint risCandidates = max(g_RayCounts.z, 1u);
    uint frameIdx = g_RayCounts.w;
    uint numRays = (meta.sampleCount < 16u) ? min(baseRays * warmUpMult, 16u) : baseRays;

    uint instCount = g_SceneCounts.x;
    uint tlasRoot = g_SceneCounts.y;
    uint emissiveTriCount = g_SceneCounts.z;
    uint bounceCount = g_SceneCounts.w;
    float baseHalfExt = g_CamPosAndHalfExt.w;
    float baseCellSize = g_CellAndPower.x;
    float maxDist = max(g_CellAndPower.y, 1.0f);
    uint patchCascade = SCGI_SelectCascade(P, g_CamPosAndHalfExt.xyz, baseHalfExt, activeCascades);
    float cellSize = max(baseCellSize, 0.05f) * float(1u << patchCascade);
    float rayBias = clamp(cellSize * 0.12f, 0.03f, 0.20f);
    float sunBias = max(0.04f, cellSize * 0.10f);

    uint rng = SCGI_WangHash(patchIdx ^ (frameIdx * 1664525u) ^ 0x9E3779B9u);

    SCGIPatchSHL1 raw;
    raw.cR = float4(0.0f, 0.0f, 0.0f, 0.0f);
    raw.cG = float4(0.0f, 0.0f, 0.0f, 0.0f);
    raw.cB = float4(0.0f, 0.0f, 0.0f, 0.0f);
    raw.meta = float4(0.0f, 1.0f, float(numRays), float(patchCascade));

    float3 ro = P + N * rayBias;
    float maxRayLum = clamp(g_SunColor.w * 0.25f, 10.0f, 16.0f);
    float jPhi = SCGI_Rand01(rng);

    float lumSum = 0.0f;
    float lumSqSum = 0.0f;
    uint validRays = 0u;

    // 1. Stratified golden-angle uniform hemisphere rays (exact L1 radiance SH projection)
    [loop]
    for (uint r = 0u; r < numRays; ++r)
    {
        float u0 = (float(r) + SCGI_Rand01(rng)) / float(numRays);
        float u1 = frac(jPhi + float(r) * 0.61803398875f + (SCGI_Rand01(rng) - 0.5f) * (0.5f / float(numRays)));
        float3 rd = SampleUniformHemisphere(float2(u0, u1), N);

        SCGIRayHit hit = SCGI_TraceScene(ro, rd, 0.02f, maxDist, instCount, tlasRoot, g_Terrain);
        // Handle short-range interior backface self-intersection on single-sided opaque meshes
        if (hit.hit && !hit.isFrontFace && hit.t < cellSize * 0.5f)
        {
            hit = SCGI_TraceScene(hit.worldPos + rd * 0.02f, rd, 0.01f, max(maxDist - hit.t, 0.1f), instCount, tlasRoot, g_Terrain);
            if (hit.hit && !hit.isFrontFace && hit.t < cellSize * 0.5f)
                continue;
        }

        float3 radiance = float3(0.0f, 0.0f, 0.0f);
        if (hit.hit)
        {
            // Direct emissive (with balance-heuristic MIS weight when explicit emissive sampling is active)
            float3 emit = hit.emission;
            if (useEmissiveMIS && emissiveTriCount > 0u && SCGI_Luminance(emit) > 1e-4f
                && hit.instanceIndex < instCount && t_Instances[hit.instanceIndex].emissiveTexIndex < 0)
            {
                float lum = SCGI_Luminance(emit);
                float totalPow = max(g_CellAndPower.z, 1e-5f);
                float cosLight = max(dot(hit.worldNormal, -rd), 1e-3f);
                float hitDist = min(max(hit.t, 0.0f), 1e3f);
                // Approx solid-angle PDF of explicit emissive sampling
                float pLight = (lum / totalPow) * min(hitDist * hitDist, 1e6f) / cosLight;
                float pBsdf = 1.0f / (2.0f * SCGI_PI);
                float misW = pBsdf / max(pBsdf + pLight, 1e-6f);
                emit *= misW;
            }
            radiance += emit;

            // Direct sun at hit point + local lights fallback (when RIS is off) + multi-bounce cache read
            float3 directSun = EvalDirectSunAtHit(hit.worldPos, hit.worldNormal, instCount, tlasRoot, maxDist, sunBias);
            float3 directLocal = float3(0.0f, 0.0f, 0.0f);
            if (!useRIS)
            {
                uint numPoint = g_FlagsAndLights.z;
                uint numSpot = g_FlagsAndLights.w;
                directLocal = EvalDirectLocalLightsAtHit(hit.worldPos, hit.worldNormal, numPoint, numSpot, instCount, tlasRoot);
            }
            float3 prevBounce = EvalBounceFromPrevCache(
                hit.worldPos, hit.worldNormal, instCount, tlasRoot, maxDist,
                baseHalfExt, baseCellSize, activeCascades, bounceCount,
                allowBounceAlloc && (r == 0u) && (activeCount < (SCGI_MAX_PATCHES / 3u)) && (((patchIdx ^ frameIdx) & 7u) == 0u),
                frameIdx);

            radiance += hit.albedo * (directSun + directLocal + prevBounce);
        }
        else
        {
            radiance = SCGI_SampleSkyRadiance(g_SkyParams.x, g_SkyParams.y, g_SkySH, g_SkyParams.z, rd, s_LinearClamp);
        }

        radiance = SCGI_ClampFirefly(radiance, maxRayLum);
        float rl = SCGI_Luminance(radiance);
        lumSum += rl;
        lumSqSum += rl * rl;
        SCGI_AccumulateSHL1(raw, rd, radiance);
        validRays++;
    }

    if (validRays > 0u)
    {
        float hemiWeight = (2.0f * SCGI_PI) / float(validRays);
        raw.cR *= hemiWeight;
        raw.cG *= hemiWeight;
        raw.cB *= hemiWeight;
    }

    // 2. Local-Light Bidirectional RIS reconnection (point & spot lights)
    if (useRIS)
    {
        uint poolCount = min(t_LightHitCount[0], SCGI_MAX_LIGHT_POOL);
        if (poolCount > 0u)
        {
            float wSum = 0.0f;
            SCGILightHitPoint chosen;
            chosen.valid = 0.0f;
            float chosenTarget = 0.0f;

            [loop]
            for (uint c = 0u; c < risCandidates; ++c)
            {
                uint candIdx = min(uint(SCGI_Rand01(rng) * float(poolCount)), poolCount - 1u);
                SCGILightHitPoint pt = t_LightHitPool[candIdx];
                if (pt.valid < 0.5f)
                    continue;
                float3 toPt = pt.worldPos - P;
                float distSq = max(dot(toPt, toPt), 0.36f);
                float dist = sqrt(distSq);
                float3 dir = toPt / dist;
                float ndl = dot(N, dir);
                float ndlPt = dot(pt.worldNormal, -dir);
                if (ndl <= 0.01f || ndlPt <= 0.01f)
                    continue;
                float geom = (ndl * ndlPt) / distSq;
                float target = SCGI_Luminance(pt.radiance) * geom;
                float srcPdf = max(pt.pdf, 1e-4f);
                float w = target / srcPdf;
                wSum += w;
                if (SCGI_Rand01(rng) * wSum < w)
                {
                    chosen = pt;
                    chosenTarget = target;
                }
            }

            if (chosen.valid > 0.5f && chosenTarget > 1e-5f)
            {
                float3 toPt = chosen.worldPos - P;
                float dist = length(toPt);
                float3 dir = toPt / max(dist, 1e-4f);
                if (dist > 0.1f && !SCGI_TraceAnyHit(ro, dir, 0.02f, dist - 0.08f, instCount, tlasRoot, g_Terrain))
                {
                    float ndlPt = max(dot(chosen.worldNormal, -dir), 0.0f);
                    float geom = ndlPt / max(dist * dist, 0.36f);
                    float W = wSum / max(float(risCandidates) * chosenTarget, 1e-5f);
                    float3 risRad = SCGI_ClampFirefly(chosen.radiance * geom * W, 8.0f);
                    SCGI_AccumulateSHL1(raw, dir, risRad);
                }
            }
        }
    }

    // 3. Explicit Emissive Triangle MIS (binary search CDF)
    if (useEmissiveMIS && emissiveTriCount > 0u)
    {
        float xi = SCGI_Rand01(rng);
        uint lo = 0u, hi = emissiveTriCount - 1u;
        [loop]
        for (uint step = 0u; step < 14u && lo < hi; ++step)
        {
            uint mid = (lo + hi) >> 1u;
            if (t_EmissiveTris[mid].cdf < xi)
                lo = mid + 1u;
            else
                hi = mid;
        }
        SCGIEmissiveTriGPU tri = t_EmissiveTris[lo];
        float r1 = sqrt(SCGI_Rand01(rng));
        float r2 = SCGI_Rand01(rng);
        float3 lp = tri.v0 * (1.0f - r1) + tri.v1 * (r1 * (1.0f - r2)) + tri.v2 * (r1 * r2);
        float3 triCross = cross(tri.v1 - tri.v0, tri.v2 - tri.v0);
        float triCrossLenSq = dot(triCross, triCross);
        if (triCrossLenSq > 1e-12f)
        {
            float3 lN = triCross * rsqrt(triCrossLenSq);
            float3 toL = lp - P;
            float distSq = max(dot(toL, toL), 0.04f);
            float dist = sqrt(distSq);
            float3 dir = toL / dist;
            if (dot(lN, -dir) < 0.0f)
                lN = -lN;
            float ndl = dot(N, dir);
            float cosL = max(dot(lN, -dir), 0.0f);
            if (ndl > 0.01f && cosL > 0.01f && tri.area > 1e-5f && tri.pdf > 1e-6f)
            {
                if (!SCGI_TraceAnyHit(ro, dir, 0.02f, dist - 0.08f, instCount, tlasRoot, g_Terrain))
                {
                    float pArea = tri.pdf / tri.area;
                    float pLight = pArea * min(distSq, 1e6f) / max(cosL, 1e-3f);
                    float pBsdf = 1.0f / (2.0f * SCGI_PI);
                    float misW = pLight / max(pLight + pBsdf, 1e-6f);
                    float3 emitRad = SCGI_ClampFirefly(tri.radiance * (misW / max(pLight, 1e-4f)), 24.0f);
                    SCGI_AccumulateSHL1(raw, dir, emitRad);
                }
            }
        }
    }

    float invValid = 1.0f / float(max(validRays, 1u));
    float meanLum = lumSum * invValid;
    float var = max(0.0f, (lumSqSum * invValid) - meanLum * meanLum);
    raw.meta.x = var;
    u_PatchSHRaw[patchIdx] = raw;
    u_PatchMeta[patchIdx].sampleCount = min(meta.sampleCount + 1u, 1000u);
}
