// Copyright (c) 2026 Evangelion Manuhutu
// Unified scene ray tracing for 5D Patch SCGI:
//   - Hardware inline RayQuery (SCGI_USE_RAY_QUERY == 1, VK_KHR_ray_query / DXR 1.1)
//   - Software 2-level Compute HLBVH fallback (SCGI_USE_RAY_QUERY == 0)
//   - Analytical terrain heightfield march when terrain.valid != 0
// Expects the includer to declare:
//   t_Instances, t_Vertices, t_Indices, t_BLASNodes, t_BLASTriIndices, t_TLAS/t_TLASNodes, s_LinearClamp.

#pragma once
#ifndef IGN_SCGI_TRACE_HLSLI
#define IGN_SCGI_TRACE_HLSLI

#include "scgi_common.hlsli"

static float SCGI_SampleTerrainHeight(GPUTerrainSDFDesc terrain, float2 xz)
{
    if (terrain.valid == 0u || terrain.worldSize <= 1e-4f || terrain.heightmapTexIndex == SCGI_INVALID_INDEX)
        return -1e30f;
    float2 uv = (xz - terrain.worldOrigin.xz) / terrain.worldSize;
    if (any(uv < 0.0f) || any(uv > 1.0f))
        return -1e30f;
    Texture2D<float4> htex = ResourceDescriptorHeap[SafeBindlessIndex(terrain.heightmapTexIndex)];
    return terrain.worldOrigin.y + htex.SampleLevel(s_LinearClamp, uv, 0.0f).r * terrain.maxHeight;
}

static bool SCGI_TraceTerrain(GPUTerrainSDFDesc terrain, float3 ro, float3 rd, float tMax, inout SCGIRayHit best)
{
    if (terrain.valid == 0u || terrain.worldSize <= 1e-4f || terrain.heightmapTexIndex == SCGI_INVALID_INDEX)
        return false;

    float minY = terrain.worldOrigin.y - 1.0f;
    float maxY = terrain.worldOrigin.y + max(terrain.maxHeight, 1.0f) + 1.0f;
    float3 bMin = float3(terrain.worldOrigin.x, minY, terrain.worldOrigin.z);
    float3 bMax = float3(terrain.worldOrigin.x + terrain.worldSize, maxY, terrain.worldOrigin.z + terrain.worldSize);

    float3 invD = 1.0f / select(abs(rd) > 1e-6f, rd, select(rd >= 0.0f, float3(1e-6f, 1e-6f, 1e-6f), float3(-1e-6f, -1e-6f, -1e-6f)));
    float3 t0 = (bMin - ro) * invD;
    float3 t1 = (bMax - ro) * invD;
    float3 tNear = min(t0, t1);
    float3 tFar = max(t0, t1);
    float tStart = max(max(tNear.x, max(tNear.y, tNear.z)), 0.05f);
    float tEnd = min(min(tFar.x, min(tFar.y, tFar.z)), min(tMax, best.t));
    if (tStart >= tEnd)
        return false;

    const int kSteps = 24;
    float stepSize = max((tEnd - tStart) / float(kSteps), 0.25f);
    float prevT = tStart;
    float prevDiff = (ro.y + rd.y * prevT) - SCGI_SampleTerrainHeight(terrain, ro.xz + rd.xz * prevT);

    bool hitTerrain = false;
    [loop]
    for (int i = 1; i <= kSteps && !hitTerrain; ++i)
    {
        float t = min(tStart + stepSize * float(i), tEnd);
        float3 p = ro + rd * t;
        float h = SCGI_SampleTerrainHeight(terrain, p.xz);
        float diff = p.y - h;
        if (diff <= 0.0f && prevDiff > 0.0f)
        {
            float lo = prevT, hi = t;
            [unroll]
            for (int b = 0; b < 4; ++b)
            {
                float mid = 0.5f * (lo + hi);
                float3 mp = ro + rd * mid;
                if (mp.y - SCGI_SampleTerrainHeight(terrain, mp.xz) <= 0.0f)
                    hi = mid;
                else
                    lo = mid;
            }
            float ht = 0.5f * (lo + hi);
            if (ht < best.t)
            {
                float3 hp = ro + rd * ht;
                float eps = max(terrain.worldSize / 512.0f, 0.25f);
                float hx = SCGI_SampleTerrainHeight(terrain, hp.xz + float2(eps, 0.0f)) - SCGI_SampleTerrainHeight(terrain, hp.xz - float2(eps, 0.0f));
                float hz = SCGI_SampleTerrainHeight(terrain, hp.xz + float2(0.0f, eps)) - SCGI_SampleTerrainHeight(terrain, hp.xz - float2(0.0f, eps));
                float3 n = normalize(float3(-hx, 2.0f * eps, -hz));
                best.hit = true;
                best.t = ht;
                best.worldPos = hp;
                best.worldNormal = (dot(n, rd) < 0.0f) ? n : -n;
                best.albedo = float3(0.32f, 0.34f, 0.26f);
                best.emission = float3(0.0f, 0.0f, 0.0f);
                best.instanceIndex = SCGI_INVALID_INDEX;
                best.isTerrain = true;
                best.isFrontFace = true;
                hitTerrain = true;
            }
            else
            {
                break;
            }
        }
        prevT = t;
        prevDiff = diff;
    }
    return hitTerrain;
}

static bool SCGI_RayAABB(float3 ro, float3 invD, float3 bMin, float3 bMax, float tMax, out float tEnter)
{
    float3 t0 = (bMin - ro) * invD;
    float3 t1 = (bMax - ro) * invD;
    float3 tNear = min(t0, t1);
    float3 tFar = max(t0, t1);
    tEnter = max(max(tNear.x, max(tNear.y, tNear.z)), 0.0f);
    float tExit = min(min(tFar.x, min(tFar.y, tFar.z)), tMax);
    return tEnter <= tExit;
}

static bool SCGI_RayTriangle(float3 ro, float3 rd, float3 v0, float3 v1, float3 v2, float tMin, float tMax, out float outT, out float2 outBary)
{
    float3 e1 = v1 - v0;
    float3 e2 = v2 - v0;
    float3 pvec = cross(rd, e2);
    float det = dot(e1, pvec);
    if (abs(det) < 1e-8f)
    {
        outT = 0.0f; outBary = 0.0f;
        return false;
    }
    float invDet = 1.0f / det;
    float3 tvec = ro - v0;
    float u = dot(tvec, pvec) * invDet;
    if (u < 0.0f || u > 1.0f)
    {
        outT = 0.0f; outBary = 0.0f;
        return false;
    }
    float3 qvec = cross(tvec, e1);
    float v = dot(rd, qvec) * invDet;
    if (v < 0.0f || u + v > 1.0f)
    {
        outT = 0.0f; outBary = 0.0f;
        return false;
    }
    float t = dot(e2, qvec) * invDet;
    if (t < tMin || t > tMax)
    {
        outT = 0.0f; outBary = 0.0f;
        return false;
    }
    outT = t;
    outBary = float2(u, v);
    return true;
}

static bool SCGI_AlphaTestCandidate(uint instIdx, uint primIdx, float2 bary)
{
    SCGIMeshInstanceGPU inst = t_Instances[instIdx];
    if ((inst.materialFlags & SCGI_MAT_FLAG_ALPHA_CUTOUT) == 0u || inst.albedoTexIndex < 0)
        return true;

    uint i0 = t_Indices[inst.indexOffset + primIdx * 3u + 0u];
    uint i1 = t_Indices[inst.indexOffset + primIdx * 3u + 1u];
    uint i2 = t_Indices[inst.indexOffset + primIdx * 3u + 2u];
    SCGIVertex v0 = t_Vertices[inst.vertexOffset + i0];
    SCGIVertex v1 = t_Vertices[inst.vertexOffset + i1];
    SCGIVertex v2 = t_Vertices[inst.vertexOffset + i2];
    float w0 = 1.0f - bary.x - bary.y;
    float2 uv = float2(v0.u, v0.v) * w0 + float2(v1.u, v1.v) * bary.x + float2(v2.u, v2.v) * bary.y;

    Texture2D<float4> tex = ResourceDescriptorHeap[NonUniformResourceIndex(SafeBindlessIndex(inst.albedoTexIndex))];
    float alpha = tex.SampleLevel(s_LinearClamp, frac(uv), 0.0f).a;
    float cutoff = (inst.baseColorFactor.a > 0.0f) ? inst.baseColorFactor.a : 0.5f;
    return alpha >= cutoff;
}

static void SCGI_ShadeHitSurface(
    uint instIdx,
    uint primIdx,
    float2 bary,
    float hitT,
    float3 ro,
    float3 rd,
    bool isFrontFace,
    inout SCGIRayHit hit)
{
    SCGIMeshInstanceGPU inst = t_Instances[instIdx];
    uint i0 = t_Indices[inst.indexOffset + primIdx * 3u + 0u];
    uint i1 = t_Indices[inst.indexOffset + primIdx * 3u + 1u];
    uint i2 = t_Indices[inst.indexOffset + primIdx * 3u + 2u];
    SCGIVertex v0 = t_Vertices[inst.vertexOffset + i0];
    SCGIVertex v1 = t_Vertices[inst.vertexOffset + i1];
    SCGIVertex v2 = t_Vertices[inst.vertexOffset + i2];

    float w0 = 1.0f - bary.x - bary.y;
    float3 localNRaw = v0.normal * w0 + v1.normal * bary.x + v2.normal * bary.y;
    float localNLenSq = dot(localNRaw, localNRaw);
    float3 localN = (localNLenSq > 1e-12f) ? (localNRaw * rsqrt(localNLenSq)) : float3(0.0f, 1.0f, 0.0f);
    float2 uv = float2(v0.u, v0.v) * w0 + float2(v1.u, v1.v) * bary.x + float2(v2.u, v2.v) * bary.y;

    float3 worldNRaw = mul((float3x3)transpose(inst.invWorldMatrix), localN);
    float worldNLenSq = dot(worldNRaw, worldNRaw);
    float3 worldN = (worldNLenSq > 1e-12f) ? (worldNRaw * rsqrt(worldNLenSq)) : float3(0.0f, 1.0f, 0.0f);
    bool hitBackface = (dot(worldN, rd) > 0.0f)
        && ((inst.materialFlags & (SCGI_MAT_FLAG_DOUBLE_SIDED | SCGI_MAT_FLAG_ALPHA_CUTOUT)) == 0u);
    if (dot(worldN, rd) > 0.0f)
        worldN = -worldN;

    float3 albedo = inst.baseColorFactor.rgb;
    if (inst.albedoTexIndex >= 0)
    {
        Texture2D<float4> tex = ResourceDescriptorHeap[NonUniformResourceIndex(SafeBindlessIndex(inst.albedoTexIndex))];
        float albedoMip = ((inst.materialFlags & SCGI_MAT_FLAG_ALPHA_CUTOUT) != 0u) ? 0.0f : 2.0f;
        albedo *= SRGBToLinear(tex.SampleLevel(s_LinearClamp, frac(uv), albedoMip).rgb);
    }

    float3 emissive = float3(0.0f, 0.0f, 0.0f);
    if ((inst.materialFlags & SCGI_MAT_FLAG_EMISSIVE) != 0u)
    {
        emissive = inst.emissiveAndLum.rgb * inst.emissiveAndLum.w;
        if (inst.emissiveTexIndex >= 0)
        {
            Texture2D<float4> etex = ResourceDescriptorHeap[NonUniformResourceIndex(SafeBindlessIndex(inst.emissiveTexIndex))];
            emissive *= SRGBToLinear(etex.SampleLevel(s_LinearClamp, frac(uv), 2.0f).rgb);
        }
    }

    hit.hit = true;
    hit.t = hitT;
    hit.worldPos = ro + rd * hitT;
    hit.worldNormal = worldN;
    hit.albedo = clamp(albedo, 0.0f, 1.0f);
    hit.emission = max(emissive, 0.0f);
    hit.instanceIndex = instIdx;
    hit.isTerrain = false;
    hit.isFrontFace = !hitBackface;
}

static SCGIRayHit SCGI_TraceScene(
    float3 ro,
    float3 rd,
    float tMin,
    float tMax,
    uint instanceCount,
    uint tlasRootNode,
    GPUTerrainSDFDesc terrain)
{
    SCGIRayHit best;
    best.hit = false;
    best.t = tMax;
    best.worldPos = float3(0.0f, 0.0f, 0.0f);
    best.worldNormal = float3(0.0f, 1.0f, 0.0f);
    best.albedo = float3(0.0f, 0.0f, 0.0f);
    best.emission = float3(0.0f, 0.0f, 0.0f);
    best.instanceIndex = SCGI_INVALID_INDEX;
    best.isTerrain = false;
    best.isFrontFace = true;

    if (instanceCount > 0u)
    {
#if defined(SCGI_USE_RAY_QUERY) && (SCGI_USE_RAY_QUERY == 1) && defined(IGN_HAS_RAY_QUERY)
        RayDesc ray;
        ray.Origin = ro;
        ray.Direction = rd;
        ray.TMin = tMin;
        ray.TMax = tMax;

        RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> q;
        q.TraceRayInline(t_TLAS, RAY_FLAG_NONE, 0xFFu, ray);
        while (q.Proceed())
        {
            if (q.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE)
            {
                uint candInst = q.CandidateInstanceID();
                if (candInst < instanceCount && SCGI_AlphaTestCandidate(candInst, q.CandidatePrimitiveIndex(), q.CandidateTriangleBarycentrics()))
                {
                    q.CommitNonOpaqueTriangleHit();
                }
            }
        }
        if (q.CommittedStatus() == COMMITTED_TRIANGLE_HIT)
        {
            uint instIdx = q.CommittedInstanceID();
            if (instIdx < instanceCount)
            {
                SCGI_ShadeHitSurface(
                    instIdx,
                    q.CommittedPrimitiveIndex(),
                    q.CommittedTriangleBarycentrics(),
                    q.CommittedRayT(),
                    ro,
                    rd,
                    q.CommittedTriangleFrontFace(),
                    best);
            }
        }
#else
        // 2-level Compute HLBVH TLAS -> SAH BLAS traversal
        float3 invDWorld = 1.0f / select(abs(rd) > 1e-7f, rd, select(rd >= 0.0f, float3(1e-7f, 1e-7f, 1e-7f), float3(-1e-7f, -1e-7f, -1e-7f)));
        int tlasStack[32];
        int tlasSP = 0;
        tlasStack[tlasSP++] = int(tlasRootNode);

        uint bestInst = SCGI_INVALID_INDEX;
        uint bestPrim = 0u;
        float2 bestBary = 0.0f;

        while (tlasSP > 0)
        {
            int nodeIdx = tlasStack[--tlasSP];
            SCGITLASNode tnode = t_TLASNodes[nodeIdx];
            float tEnter;
            if (!SCGI_RayAABB(ro, invDWorld, tnode.boundsMin, tnode.boundsMax, best.t, tEnter))
                continue;

            if (tnode.isLeaf != 0u)
            {
                uint instIdx = tnode.instanceIndex;
                if (instIdx >= instanceCount)
                    continue;
                SCGIMeshInstanceGPU inst = t_Instances[instIdx];
                float3 roL = mul(inst.invWorldMatrix, float4(ro, 1.0f)).xyz;
                float3 rdL = mul((float3x3)inst.invWorldMatrix, rd);
                float rdLLen = length(rdL);
                if (rdLLen < 1e-7f)
                    continue;
                float3 invDL = 1.0f / select(abs(rdL) > 1e-7f, rdL, select(rdL >= 0.0f, float3(1e-7f, 1e-7f, 1e-7f), float3(-1e-7f, -1e-7f, -1e-7f)));

                int blasStack[32];
                int blasSP = 0;
                blasStack[blasSP++] = int(inst.blasNodeOffset);

                while (blasSP > 0)
                {
                    SCGIBVHNode bnode = t_BLASNodes[blasStack[--blasSP]];
                    float bt;
                    if (!SCGI_RayAABB(roL, invDL, bnode.boundsMin, bnode.boundsMax, best.t, bt))
                        continue;

                    if (bnode.triCount > 0u)
                    {
                        for (uint ti = 0u; ti < bnode.triCount; ++ti)
                        {
                            uint primIdx = t_BLASTriIndices[inst.blasTriOffset + bnode.leftFirst + ti];
                            uint i0 = t_Indices[inst.indexOffset + primIdx * 3u + 0u];
                            uint i1 = t_Indices[inst.indexOffset + primIdx * 3u + 1u];
                            uint i2 = t_Indices[inst.indexOffset + primIdx * 3u + 2u];
                            float3 v0 = t_Vertices[inst.vertexOffset + i0].pos;
                            float3 v1 = t_Vertices[inst.vertexOffset + i1].pos;
                            float3 v2 = t_Vertices[inst.vertexOffset + i2].pos;
                            float hitT;
                            float2 bary;
                            if (SCGI_RayTriangle(roL, rdL, v0, v1, v2, tMin, best.t, hitT, bary))
                            {
                                if ((inst.materialFlags & SCGI_MAT_FLAG_ALPHA_CUTOUT) == 0u
                                    || SCGI_AlphaTestCandidate(instIdx, primIdx, bary))
                                {
                                    best.t = hitT;
                                    bestInst = instIdx;
                                    bestPrim = primIdx;
                                    bestBary = bary;
                                }
                            }
                        }
                    }
                    else
                    {
                        if (blasSP + 2 <= 32)
                        {
                            blasStack[blasSP++] = int(inst.blasNodeOffset + bnode.leftFirst);
                            blasStack[blasSP++] = int(inst.blasNodeOffset + bnode.leftFirst + 1u);
                        }
                    }
                }
            }
            else
            {
                if (tlasSP + 2 <= 32)
                {
                    if (tnode.leftChild >= 0) tlasStack[tlasSP++] = tnode.leftChild;
                    if (tnode.rightChild >= 0) tlasStack[tlasSP++] = tnode.rightChild;
                }
            }
        }

        if (bestInst != SCGI_INVALID_INDEX)
        {
            SCGI_ShadeHitSurface(bestInst, bestPrim, bestBary, best.t, ro, rd, true, best);
        }
#endif
    }

    SCGI_TraceTerrain(terrain, ro, rd, tMax, best);
    return best;
}

static bool SCGI_TraceAnyHit(
    float3 ro,
    float3 rd,
    float tMin,
    float tMax,
    uint instanceCount,
    uint tlasRootNode,
    GPUTerrainSDFDesc terrain)
{
    if (instanceCount > 0u)
    {
#if defined(SCGI_USE_RAY_QUERY) && (SCGI_USE_RAY_QUERY == 1) && defined(IGN_HAS_RAY_QUERY)
        RayDesc ray;
        ray.Origin = ro;
        ray.Direction = rd;
        ray.TMin = tMin;
        ray.TMax = tMax;

        RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> q;
        q.TraceRayInline(t_TLAS, RAY_FLAG_NONE, 0xFFu, ray);
        while (q.Proceed())
        {
            if (q.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE)
            {
                uint candInst = q.CandidateInstanceID();
                if (candInst < instanceCount && SCGI_AlphaTestCandidate(candInst, q.CandidatePrimitiveIndex(), q.CandidateTriangleBarycentrics()))
                {
                    q.CommitNonOpaqueTriangleHit();
                }
            }
        }
        if (q.CommittedStatus() == COMMITTED_TRIANGLE_HIT)
            return true;
#else
        SCGIRayHit h = SCGI_TraceScene(ro, rd, tMin, tMax, instanceCount, tlasRootNode, terrain);
        return h.hit;
#endif
    }
    if (terrain.valid != 0u)
    {
        SCGIRayHit th;
        th.hit = false;
        th.t = tMax;
        return SCGI_TraceTerrain(terrain, ro, rd, tMax, th);
    }
    return false;
}

#endif
