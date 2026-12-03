// Copyright (c) 2026 Evangelion Manuhutu
#include "include/binding_helpers.hlsli"
#include "include/lighting.hlsli"

// ==============================
// set 0
// ==============================
DECLARE_PUSH_CONSTANTS(PushConstants, g_Push, 0, 0);
cbuffer                              CameraBuffer       : register(b1, space0) { Camera camera; }
StructuredBuffer<Object>             g_ObjectBuffer     : register(t2, space0);
StructuredBuffer<uint>               g_InstanceIndices  : register(t3, space0);
cbuffer                              SceneBuffer        : register(b4, space0) { Scene scene; }
cbuffer                              CascadesBuffer     : register(b5, space0) { CascadesShadows csm; }
cbuffer                              PointLightBuffer   : register(b6, space0) { PointLight pointLights[MAX_POINT_LIGHTS]; }
cbuffer                              SpotLightBuffer    : register(b7, space0) { SpotLight spotLights[MAX_SPOT_LIGHTS]; }
cbuffer                              GIBuffer           : register(b8, space0) { GIData gi; }
StructuredBuffer<ReflectionProbeGPU> g_ReflectionProbes : register(t9, space0);

// ==============================
// set 1 (matches EBindingLayout::MATERIAL)
// ==============================
struct TerrainLayerGPU
{
    float4 tint;
    float4 uvScaleTriplanarContrastWeight; // x=uvScale, y=triplanarThreshold, z=heightContrast, w=ruleWeight
    float4 slopeParams;                    // x=minSlopeDeg, y=maxSlopeDeg, z=slopeBlendDeg, w=priority
    float4 heightParams;                   // x=minHeightNorm, y=maxHeightNorm, z=heightBlend, w=noiseBreakup
    int4   textureIndices;                 // x=albedoIdx, y=normalIdx, z=ormIdx, w=flags
};

struct TerrainMaterialGPU
{
    float4 terrainParams; // x=worldSize, y=maxHeight, z=resolution, w=autoRuleBlend
    float4 extraParams;   // x=macroFadeDist, y=skirtDepth, z=enableRVT, w=layerCount
    int4   mapIndices;    // x=heightmapIdx, y=splat0Idx, z=splat1Idx, w=foliageMaskIdx
    int4   rvtIndices;    // x=rvtAlbedoIdx, y=rvtNormalIdx, z=rvtPageTableIdx, w=rvtAtlasPagesPerSide
    TerrainLayerGPU layers[8];
};

cbuffer        TerrainMaterialBuffer : register(b0, space1) { TerrainMaterialGPU terrainMat; }
Texture2D      environmentMapTexture : register(t0, space1);
Texture2DArray shadowMap             : register(t1, space1);
SamplerState   sampler0              : register(s0, space1);
SamplerState   shadowSampler         : register(s1, space1);

static float Hash21(float2 p, float seed)
{
    float d = dot(p, float2(127.1f, 311.7f)) + seed * 19.19f;
    return frac(sin(d) * 43758.5453123f);
}

static float ValueNoise(float2 p, float seed)
{
    float2 i = floor(p);
    float2 f = frac(p);
    float2 u = f * f * (3.0f - 2.0f * f);
    float a = Hash21(i, seed);
    float b = Hash21(i + float2(1.0f, 0.0f), seed);
    float c = Hash21(i + float2(0.0f, 1.0f), seed);
    float d = Hash21(i + float2(1.0f, 1.0f), seed);
    return lerp(lerp(a, b, u.x), lerp(c, d, u.x), u.y);
}

static float3 ReconstructTerrainNormal(float2 terrainUV, float3 fallbackN)
{
    if (terrainMat.mapIndices.x < 0)
        return normalize(fallbackN);

    Texture2D hTex = ResourceDescriptorHeap[SafeBindlessIndex(terrainMat.mapIndices.x)];
    float res = max(2.0f, terrainMat.terrainParams.z);
    float texel = 1.0f / res;
    float stepWorld = terrainMat.terrainParams.x / max(1.0f, res - 1.0f);
    float maxH = terrainMat.terrainParams.y;

    float hL = hTex.Sample(sampler0, terrainUV + float2(-texel, 0.0f)).r;
    float hR = hTex.Sample(sampler0, terrainUV + float2( texel, 0.0f)).r;
    float hD = hTex.Sample(sampler0, terrainUV + float2(0.0f, -texel)).r;
    float hU = hTex.Sample(sampler0, terrainUV + float2(0.0f,  texel)).r;

    float3 n = float3((hL - hR) * maxH, 2.0f * stepWorld, (hD - hU) * maxH);
    return normalize(n);
}

static void SampleLayerPBR(
    TerrainLayerGPU layer,
    float3 worldPos,
    float2 terrainUV,
    float3 geomN,
    out float3 outAlbedo,
    out float3 outNormal,
    out float3 outORM) // x=AO, y=Roughness, z=Height
{
    float uvScale = max(0.01f, layer.uvScaleTriplanarContrastWeight.x);
    float triThreshold = layer.uvScaleTriplanarContrastWeight.y;

    float2 uvNear = terrainUV * uvScale;
    float2 uvFar  = terrainUV * (uvScale * 0.23f);
    float camDist = length(camera.position.xyz - worldPos);
    float macroBlend = saturate((camDist - 30.0f) / max(10.0f, terrainMat.extraParams.x));

    float useTriplanar = saturate((triThreshold - saturate(geomN.y)) * 6.0f);

    float3 triBlend = pow(abs(geomN), 4.0f);
    triBlend /= max(dot(triBlend, float3(1.0f, 1.0f, 1.0f)), 1e-4f);
    float2 triUVX = worldPos.zy * (uvScale / max(1.0f, terrainMat.terrainParams.x));
    float2 triUVY = worldPos.xz * (uvScale / max(1.0f, terrainMat.terrainParams.x));
    float2 triUVZ = worldPos.xy * (uvScale / max(1.0f, terrainMat.terrainParams.x));

    if (layer.textureIndices.x >= 0)
    {
        Texture2D albTex = ResourceDescriptorHeap[SafeBindlessIndex(layer.textureIndices.x)];
        float3 pNear = SRGBToLinear(albTex.Sample(sampler0, uvNear).rgb);
        float3 pFar  = SRGBToLinear(albTex.Sample(sampler0, uvFar).rgb);
        float3 planarAlb = lerp(pNear, pFar, macroBlend * 0.55f);

        float3 triAlb = planarAlb;
        if (useTriplanar > 0.01f)
        {
            float3 ax = SRGBToLinear(albTex.Sample(sampler0, triUVX).rgb);
            float3 ay = SRGBToLinear(albTex.Sample(sampler0, triUVY).rgb);
            float3 az = SRGBToLinear(albTex.Sample(sampler0, triUVZ).rgb);
            triAlb = ax * triBlend.x + ay * triBlend.y + az * triBlend.z;
        }
        outAlbedo = lerp(planarAlb, triAlb, useTriplanar) * SRGBToLinear(layer.tint.rgb);
    }
    else
    {
        // Procedural tint + micro variation when no texture assigned
        float micro = ValueNoise(worldPos.xz * 0.5f, 7.0f) * 0.12f - 0.06f;
        outAlbedo = saturate(SRGBToLinear(layer.tint.rgb) + micro);
    }

    if (layer.textureIndices.y >= 0)
    {
        Texture2D normTex = ResourceDescriptorHeap[SafeBindlessIndex(layer.textureIndices.y)];
        float3 nTan = normTex.Sample(sampler0, uvNear).xyz * 2.0f - 1.0f;
        float3 T = normalize(cross(float3(0.0f, 0.0f, 1.0f), geomN));
        if (dot(T, T) < 1e-4f) T = float3(1.0f, 0.0f, 0.0f);
        float3 B = normalize(cross(geomN, T));
        float3 planarN = normalize(T * nTan.x + B * nTan.y + geomN * nTan.z);

        if (useTriplanar > 0.01f)
        {
            float3 nx = normTex.Sample(sampler0, triUVX).xyz * 2.0f - 1.0f;
            float3 ny = normTex.Sample(sampler0, triUVY).xyz * 2.0f - 1.0f;
            float3 nz = normTex.Sample(sampler0, triUVZ).xyz * 2.0f - 1.0f;
            float3 wx = normalize(float3(0.0f, nx.y, nx.x) + geomN);
            float3 wy = normalize(float3(ny.x, 0.0f, ny.y) + geomN);
            float3 wz = normalize(float3(nz.x, nz.y, 0.0f) + geomN);
            float3 triN = normalize(wx * triBlend.x + wy * triBlend.y + wz * triBlend.z);
            outNormal = normalize(lerp(planarN, triN, useTriplanar));
        }
        else
        {
            outNormal = planarN;
        }
    }
    else
    {
        outNormal = geomN;
    }

    if (layer.textureIndices.z >= 0)
    {
        Texture2D ormTex = ResourceDescriptorHeap[SafeBindlessIndex(layer.textureIndices.z)];
        float3 ormNear = ormTex.Sample(sampler0, uvNear).rgb;
        if (useTriplanar > 0.01f)
        {
            float3 ox = ormTex.Sample(sampler0, triUVX).rgb;
            float3 oy = ormTex.Sample(sampler0, triUVY).rgb;
            float3 oz = ormTex.Sample(sampler0, triUVZ).rgb;
            outORM = lerp(ormNear, ox * triBlend.x + oy * triBlend.y + oz * triBlend.z, useTriplanar);
        }
        else
        {
            outORM = ormNear;
        }
    }
    else
    {
        outORM = float3(1.0f, 0.85f, 0.5f);
    }
}

#ifdef IGN_OPAQUE_NO_DISCARD
[earlydepthstencil]
#endif
PSOutput main(PixelVertexInput input, bool isFrontFace : SV_IsFrontFace)
{
    float2 terrainUV = saturate(input.uv);
    float3 geomN = ReconstructTerrainNormal(terrainUV, input.normal);

    float3 finalAlbedo = float3(0.3f, 0.45f, 0.2f);
    float3 finalNormal = geomN;
    float finalRoughness = 0.85f;
    float finalAO = 1.0f;

    // Fast path: Runtime Virtual Texture (M4b)
    if (terrainMat.extraParams.z > 0.5f &&
        terrainMat.rvtIndices.x >= 0 &&
        terrainMat.rvtIndices.y >= 0 &&
        terrainMat.rvtIndices.z >= 0)
    {
        Texture2D rvtPageTex = ResourceDescriptorHeap[SafeBindlessIndex(terrainMat.rvtIndices.z)];
        float4 pageEntry = rvtPageTex.Sample(sampler0, terrainUV);
        if (pageEntry.b > 0.5f)
        {
            float pagesPerSide = max(1.0f, (float)terrainMat.rvtIndices.w);
            float2 pageLocal = frac(terrainUV * pagesPerSide);
            float2 atlasUV = (floor(pageEntry.rg * 255.0f + 0.5f) + pageLocal * 0.96875f + 0.015625f) / pagesPerSide;

            Texture2D rvtAlb = ResourceDescriptorHeap[SafeBindlessIndex(terrainMat.rvtIndices.x)];
            Texture2D rvtNrm = ResourceDescriptorHeap[SafeBindlessIndex(terrainMat.rvtIndices.y)];
            float4 ar = rvtAlb.Sample(sampler0, atlasUV);
            float4 na = rvtNrm.Sample(sampler0, atlasUV);

            finalAlbedo = SRGBToLinear(ar.rgb);
            finalRoughness = ar.a;
            float2 nxy = na.rg * 2.0f - 1.0f;
            float nz = sqrt(saturate(1.0f - dot(nxy, nxy)));
            finalNormal = normalize(float3(nxy.x, nz, nxy.y));
            finalAO = na.b;
        }
    }
    else
    {
        float slopeDeg = degrees(acos(saturate(geomN.y)));
        float hNorm = (terrainMat.terrainParams.y > 1e-4f)
            ? saturate(input.worldPos.y / terrainMat.terrainParams.y)
            : 0.0f;

        float4 s0 = float4(1.0f, 0.0f, 0.0f, 0.0f);
        float4 s1 = float4(0.0f, 0.0f, 0.0f, 0.0f);
        if (terrainMat.mapIndices.y >= 0)
        {
            Texture2D splat0Tex = ResourceDescriptorHeap[SafeBindlessIndex(terrainMat.mapIndices.y)];
            s0 = splat0Tex.Sample(sampler0, terrainUV);
        }
        if (terrainMat.mapIndices.z >= 0)
        {
            Texture2D splat1Tex = ResourceDescriptorHeap[SafeBindlessIndex(terrainMat.mapIndices.z)];
            s1 = splat1Tex.Sample(sampler0, terrainUV);
        }

        float paintW[8] = { s0.r, s0.g, s0.b, s0.a, s1.r, s1.g, s1.b, s1.a };
        float ruleW[8] = { 0, 0, 0, 0, 0, 0, 0, 0 };
        int layerCount = clamp((int)terrainMat.extraParams.w, 1, 8);
        float ruleSum = 0.0f;

        for (int i = 0; i < layerCount; ++i)
        {
            TerrainLayerGPU lyr = terrainMat.layers[i];
            float rw = lyr.uvScaleTriplanarContrastWeight.w;
            if (rw <= 0.0f) continue;

            float jitter = (ValueNoise(input.worldPos.xz * 0.05f, 97.0f + (float)i * 13.0f) - 0.5f) * lyr.heightParams.w;
            float s = slopeDeg + jitter * 15.0f;
            float h = hNorm + jitter * 0.15f;

            float sLo = smoothstep(lyr.slopeParams.x - lyr.slopeParams.z, lyr.slopeParams.x + lyr.slopeParams.z, s);
            float sHi = 1.0f - smoothstep(lyr.slopeParams.y - lyr.slopeParams.z, lyr.slopeParams.y + lyr.slopeParams.z, s);
            float hLo = smoothstep(lyr.heightParams.x - lyr.heightParams.z, lyr.heightParams.x + lyr.heightParams.z, h);
            float hHi = 1.0f - smoothstep(lyr.heightParams.y - lyr.heightParams.z, lyr.heightParams.y + lyr.heightParams.z, h);

            float w = max(0.0f, sLo * sHi * hLo * hHi * rw * (1.0f + lyr.slopeParams.w * 0.25f));
            ruleW[i] = w;
            ruleSum += w;
        }

        if (ruleSum > 1e-4f)
        {
            for (int i = 0; i < layerCount; ++i) ruleW[i] /= ruleSum;
        }
        else
        {
            ruleW[0] = 1.0f;
        }

        float autoBlend = saturate(terrainMat.terrainParams.w);
        float weights[8] = { 0, 0, 0, 0, 0, 0, 0, 0 };
        float wSum = 0.0f;
        for (int i = 0; i < layerCount; ++i)
        {
            weights[i] = lerp(paintW[i], ruleW[i], autoBlend);
            wSum += weights[i];
        }
        if (wSum > 1e-4f)
        {
            for (int i = 0; i < layerCount; ++i) weights[i] /= wSum;
        }
        else
        {
            weights[0] = 1.0f;
        }

        // Height-modulated blending across active layers
        float3 accAlb = float3(0.0f, 0.0f, 0.0f);
        float3 accNrm = float3(0.0f, 0.0f, 0.0f);
        float accRough = 0.0f;
        float accAO = 0.0f;
        float accW = 0.0f;

        for (int i = 0; i < layerCount; ++i)
        {
            if (weights[i] < 0.01f)
                continue;

            float3 alb, nrm, orm;
            SampleLayerPBR(terrainMat.layers[i], input.worldPos, terrainUV, geomN, alb, nrm, orm);
            float w = weights[i] * (0.5f + orm.b * terrainMat.layers[i].uvScaleTriplanarContrastWeight.z);
            accAlb += alb * w;
            accNrm += nrm * w;
            accRough += orm.g * w;
            accAO += orm.r * w;
            accW += w;
        }

        if (accW > 1e-5f)
        {
            finalAlbedo = accAlb / accW;
            finalNormal = normalize(accNrm / accW);
            finalRoughness = clamp(accRough / accW, 0.04f, 1.0f);
            finalAO = saturate(accAO / accW);
        }
    }

    Material synthMat = (Material)0;
    synthMat.baseColorFactor = float4(1.0f, 1.0f, 1.0f, 1.0f);
    synthMat.metallicFactor = 0.0f;
    synthMat.roughnessFactor = finalRoughness;
    synthMat.occlusionStrength = 1.0f;
    synthMat.tilingFactor = float2(1.0f, 1.0f);
    synthMat.baseColorTextureIndex = -1;
    synthMat.emissiveTextureIndex = -1;
    synthMat.metallicTextureIndex = -1;
    synthMat.roughnessTextureIndex = -1;
    synthMat.normalTextureIndex = -1;
    synthMat.occlusionTextureIndex = -1;
    synthMat.baseWeight = 1.0f;
    synthMat.specularWeight = 0.5f;
    synthMat.specularIOR = 1.5f;
    synthMat.specularColor = float4(1.0f, 1.0f, 1.0f, 1.0f);

    PixelVertexInput adjInput = input;
    adjInput.normal = finalNormal;
    adjInput.color = float4(finalAlbedo * finalAO, 1.0f);

    return EvaluateMeshPixel(
        adjInput,
        isFrontFace,
        camera,
        scene,
        csm,
        pointLights,
        spotLights,
        gi,
        g_ReflectionProbes,
        synthMat,
        environmentMapTexture,
        shadowMap,
        sampler0,
        shadowSampler);
}
