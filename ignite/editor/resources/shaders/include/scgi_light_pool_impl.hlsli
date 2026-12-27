// Copyright (c) 2026 Evangelion Manuhutu
// Light-to-Scene ray tracing pass populating deterministic RIS hit pool for point/spot lights.

#include "scene.hlsli"
#include "scgi_common.hlsli"

cbuffer LightPoolCB : register(b0, space0)
{
    GPUTerrainSDFDesc g_Terrain;
    uint4             g_Counts;    // x = numPoint, y = numSpot, z = raysPerLight, w = frameIndex
    uint4             g_SceneInfo; // x = instanceCount, y = tlasRootNode, z = maxPool, w = 0
};

cbuffer PointLightCB : register(b1, space0) { PointLight g_PointLights[MAX_POINT_LIGHTS]; }
cbuffer SpotLightCB  : register(b2, space0) { SpotLight  g_SpotLights[MAX_SPOT_LIGHTS]; }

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

RWStructuredBuffer<SCGILightHitPoint> u_LightHitPool  : register(u0, space0);
RWStructuredBuffer<uint>              u_LightHitCount : register(u1, space0);

SamplerState s_LinearClamp : register(s0, space0);

#include "scgi_trace.hlsli"

[numthreads(64, 1, 1)]
void main(uint3 DTid : SV_DispatchThreadID)
{
    uint numPoint = g_Counts.x;
    uint numSpot = g_Counts.y;
    uint raysPerLight = max(g_Counts.z, 1u);
    uint frameIdx = g_Counts.w;
    uint totalLights = numPoint + numSpot;
    uint maxPool = min(g_SceneInfo.z, SCGI_MAX_LIGHT_POOL);
    uint totalRays = min(totalLights * raysPerLight, maxPool);

    if (DTid.x == 0u)
    {
        u_LightHitCount[0] = totalRays;
    }

    if (DTid.x >= totalRays)
        return;

    uint lightIdx = DTid.x / raysPerLight;
    uint rayIdx = DTid.x - lightIdx * raysPerLight;
    uint rng = SCGI_WangHash(DTid.x ^ (frameIdx * 747796405u) ^ 0xA511E9B3u);
    float2 u = float2(SCGI_Rand01(rng), SCGI_Rand01(rng));

    SCGILightHitPoint outPt;
    outPt.worldPos = float3(0.0f, 0.0f, 0.0f);
    outPt.pdf = 1.0f;
    outPt.worldNormal = float3(0.0f, 1.0f, 0.0f);
    outPt.lightType = 0u;
    outPt.radiance = float3(0.0f, 0.0f, 0.0f);
    outPt.valid = 0.0f;

    float3 ro = float3(0.0f, 0.0f, 0.0f);
    float3 rd = float3(0.0f, -1.0f, 0.0f);
    float maxDist = 0.0f;
    float3 emitColor = float3(0.0f, 0.0f, 0.0f);
    float dirPdf = 1.0f / (4.0f * SCGI_PI);
    float4 atten = float4(1.0f, 0.0f, 1.0f, 0.0f);

    if (lightIdx < numPoint)
    {
        PointLight pl = g_PointLights[lightIdx];
        ro = pl.positionAndRange.xyz;
        maxDist = pl.positionAndRange.w;
        emitColor = pl.color.rgb * pl.color.a;
        atten = pl.attenuation;

        float z = u.x * 2.0f - 1.0f;
        float r = sqrt(max(0.0f, 1.0f - z * z));
        float phi = 2.0f * SCGI_PI * u.y;
        rd = float3(r * cos(phi), z, r * sin(phi));
        outPt.lightType = 0u;
    }
    else
    {
        uint si = lightIdx - numPoint;
        SpotLight sl = g_SpotLights[si];
        ro = sl.positionAndRange.xyz;
        maxDist = sl.positionAndRange.w;
        emitColor = sl.color.rgb * sl.color.a;
        atten = sl.attenuation;

        float cosOuter = clamp(sl.directionAndAngle.w, -0.999f, 0.999f);
        float cosTheta = lerp(1.0f, cosOuter, u.x);
        float sinTheta = sqrt(max(0.0f, 1.0f - cosTheta * cosTheta));
        float phi = 2.0f * SCGI_PI * u.y;
        float3 spotDir = normalize(sl.directionAndAngle.xyz);
        float3 T, B;
        BuildOrthonormalBasis(spotDir, T, B);
        rd = normalize(T * (sinTheta * cos(phi)) + B * (sinTheta * sin(phi)) + spotDir * cosTheta);
        float solidAngle = max(2.0f * SCGI_PI * (1.0f - cosOuter), 1e-3f);
        dirPdf = 1.0f / solidAngle;
        outPt.lightType = 1u;
    }

    if (maxDist > 0.05f && SCGI_Luminance(emitColor) > 1e-4f)
    {
        SCGIRayHit hit = SCGI_TraceScene(ro, rd, 0.05f, maxDist, g_SceneInfo.x, g_SceneInfo.y, g_Terrain);
        if (hit.hit)
        {
            float dist = hit.t;
            float denom = max(atten.x + atten.y * dist + atten.z * dist * dist, 1e-3f);
            float window = saturate(1.0f - pow(dist / max(maxDist, 1e-4f), 4.0f));
            float att = (window * window) / denom;
            float ndl = saturate(dot(hit.worldNormal, -rd));
            float3 contrib = emitColor * att * ndl * hit.albedo / SCGI_PI;
            outPt.worldPos = hit.worldPos;
            outPt.worldNormal = hit.worldNormal;
            outPt.radiance = SCGI_ClampFirefly(contrib, 16.0f);
            outPt.pdf = max((dirPdf / max(float(totalLights), 1.0f)) * max(ndl, 0.05f) / max(dist * dist, 0.04f), 1e-4f);
            outPt.valid = (ndl > 0.001f && SCGI_Luminance(outPt.radiance) > 1e-4f) ? 1.0f : 0.0f;
        }
    }

    u_LightHitPool[DTid.x] = outPt;
}
