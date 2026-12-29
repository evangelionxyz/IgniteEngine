#include "include/helpers.hlsli"

struct VSOutput
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD;
};

Texture2D sceneTexture : register(t0);
Texture2D uiTexture : register(t1);
Texture2D edgeDetection : register(t2);
Texture2D bloomTexture : register(t3);
Texture2D ssaoTexture : register(t4);
Texture2D depthTexture : register(t5);
Texture2D debugTexture : register(t6);
Texture2D<uint> objectIDTexture : register(t7);
Texture2D taaHistoryTexture : register(t8);
Texture2D gizmoTexture : register(t9);
Texture2D autoExposureTexture : register(t10);
Texture3D<float4> volumetricFogTexture : register(t11);
Texture2D volumetricCloudTexture : register(t12);

SamplerState linearSampler : register(s0);

cbuffer CompositePostProcess : register(b0)
{
    float4 flags; // x=enableBloom y=bloomIntensity z=enableVignette w=enableChromAb
    float4 vignetteParams; // x=radius y=softness z=intensity w=chromAbAmount
    float4 chromAbParams; // x=chromAbRadial, y=enableSSAO, z=ssaoIntensity
    float4 vignetteColor;
    
    int tonemapMode;
    float exposure;
    float gamma;
    int enableDOF;

    float focalLength;
    float focalDistance;
    float fStop;
    float focusRange;

    float blurAmount;
    float3 padding_dof;

    float4 fogColor;
    float fogDensity;
    float fogStart;
    float fogEnd;
    float padding_fog;

    float4 taaParams; // x=enableTAA, y=currentFrameWeight, z=historyValid, w=enableOutline
    float4 taaJitter; // xy=currJitterUV, zw=prevJitterUV

    float4x4 projectionInv;
    float4x4 taaReprojection;

    float4 colorGradingParams0; // x=temp, y=tint, z=contrast, w=saturation
    float4 colorGradingLift;    // xyz=lift, w=vibrance
    float4 colorGradingGamma;   // xyz=gammaColor, w=lutIntensity
    float4 colorGradingGain;    // xyz=gain, w=enabled
    float4 volumetricFogParams; // x=enabled, y=maxDist, z=nearZ, w=lightShaftIntensity
    float4 volumetricCloudParams; // x=enabled, y=bottomAlt, z=topAlt, w=cameraPosY
    float4 volumetricCloudViewUp; // xyz=viewInvRow1
}

float3 SampleSceneWithChromAb(float2 uv)
{
    if (flags.w < 0.5f)
    {
        return sceneTexture.SampleLevel(linearSampler, uv, 0.0f).rgb;
    }

    float2 center = float2(0.5f, 0.5f);
    float2 dir = uv - center;
    float dist = length(dir);
    float2 offset = normalize(dir + 1e-6f) * vignetteParams.w * (1.0f + chromAbParams.x * dist);

    float r = sceneTexture.SampleLevel(linearSampler, saturate(uv + offset), 0.0f).r;
    float g = sceneTexture.SampleLevel(linearSampler, uv, 0.0f).g;
    float b = sceneTexture.SampleLevel(linearSampler, saturate(uv - offset), 0.0f).b;
    return float3(r, g, b);
}

float3 ApplyFogWithDistance(float3 color, float viewDistance, float2 uv)
{
    if (fogDensity <= 0.0f)
        return color;

    // 1. Linear fog for base distance fade
    float linearFog = saturate((viewDistance - fogStart) / max(fogEnd - fogStart, 1e-4f));
    
    // 2. Exponential fog for atmospheric depth
    float expFog = 1.0f - exp(-fogDensity * viewDistance);
    
    // 3. Exponential squared fog for dense atmosphere
    float exp2Fog = 1.0f - exp(-pow(fogDensity * viewDistance * 0.5f, 2.0f));
    
    // 4. Height-based fog simulation (assuming ground plane at y=0)
    float2 ndcPos = uv * 2.0f - 1.0f;
    float heightFactor = max(0.0f, 1.0f - abs(ndcPos.y) * 0.3f); // More fog at horizon
    
    // Combine fog models with weighted blending
    float combinedFog = lerp(linearFog, expFog, 0.6f) + exp2Fog * 0.3f;
    combinedFog *= (1.0f + heightFactor * 0.4f); // Enhance horizon fog
    
    // Distance-based fog color variation (cooler colors at distance)
    float3 distantFogColor = lerp(fogColor.rgb, fogColor.rgb * float3(0.8f, 0.9f, 1.1f), saturate(viewDistance / max(fogEnd, 1e-4f)));
    
    // Atmospheric perspective (slight blue shift at distance)
    float atmosphericStrength = saturate(viewDistance / max(fogEnd * 2.0f, 1e-4f));
    float3 atmosphericColor = lerp(distantFogColor, distantFogColor * float3(0.7f, 0.8f, 1.2f), atmosphericStrength * 0.3f);
    
    float fogFactor = 1.0f - saturate(combinedFog);
    return lerp(atmosphericColor, color, fogFactor);
}

float CalculateViewDistance(float depth, float2 uv)
{
    float4 clipSpace = float4(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f, depth, 1.0f);
    float4 viewSpace = mul(projectionInv, clipSpace);
    viewSpace /= viewSpace.w;
    return abs(viewSpace.z);
}

float3 RGBToYCoCg(float3 rgb)
{
    float Y  = dot(rgb, float3( 0.25f, 0.50f,  0.25f));
    float Co = dot(rgb, float3( 0.50f, 0.00f, -0.50f));
    float Cg = dot(rgb, float3(-0.25f, 0.50f, -0.25f));
    return float3(Y, Co, Cg);
}

float3 YCoCgToRGB(float3 ycocg)
{
    float t = ycocg.x - ycocg.z;
    return float3(t + ycocg.y, ycocg.x + ycocg.z, t - ycocg.y);
}

// Ray-box clip in YCoCg space toward neighborhood mean to prevent oil-painting posterization
float3 ClipAABB(float3 aabbMin, float3 aabbMax, float3 history, float3 avg)
{
    float3 pClip = 0.5f * (aabbMax + aabbMin);
    float3 eClip = max(0.5f * (aabbMax - aabbMin), float3(1e-5f, 1e-5f, 1e-5f));
    float3 vClip = history - pClip;
    float3 vUnit = vClip / eClip;
    float3 aUnit = abs(vUnit);
    float maUnit = max(aUnit.x, max(aUnit.y, aUnit.z));
    if (maUnit > 1.0f)
        return pClip + vClip / maUnit;
    return history;
}

// 5-tap Catmull-Rom bicubic history lookup (eliminates bilinear feedback blur)
float3 SampleHistoryCatmullRom(float2 uv, float2 texSize)
{
    float2 samplePos = uv * texSize;
    float2 texPos1 = floor(samplePos - 0.5f) + 0.5f;
    float2 f = samplePos - texPos1;

    float2 w0 = f * (-0.5f + f * (1.0f - 0.5f * f));
    float2 w1 = 1.0f + f * f * (-2.5f + 1.5f * f);
    float2 w2 = f * (0.5f + f * (2.0f - 1.5f * f));
    float2 w3 = f * f * (-0.5f + 0.5f * f);

    float2 w12 = w1 + w2;
    float2 offset12 = w2 / max(w12, float2(1e-5f, 1e-5f));

    float2 invTexSize = 1.0f / max(texSize, float2(1.0f, 1.0f));
    float2 texPos0  = (texPos1 - 1.0f) * invTexSize;
    float2 texPos3  = (texPos1 + 2.0f) * invTexSize;
    float2 texPos12 = (texPos1 + offset12) * invTexSize;

    float3 result = 0.0f;
    result += taaHistoryTexture.SampleLevel(linearSampler, clamp(float2(texPos12.x, texPos0.y),  0.0f, 1.0f), 0.0f).rgb * (w12.x * w0.y);
    result += taaHistoryTexture.SampleLevel(linearSampler, clamp(float2(texPos0.x,  texPos12.y), 0.0f, 1.0f), 0.0f).rgb * (w0.x  * w12.y);
    result += taaHistoryTexture.SampleLevel(linearSampler, clamp(float2(texPos12.x, texPos12.y), 0.0f, 1.0f), 0.0f).rgb * (w12.x * w12.y);
    result += taaHistoryTexture.SampleLevel(linearSampler, clamp(float2(texPos3.x,  texPos12.y), 0.0f, 1.0f), 0.0f).rgb * (w3.x  * w12.y);
    result += taaHistoryTexture.SampleLevel(linearSampler, clamp(float2(texPos12.x, texPos3.y),  0.0f, 1.0f), 0.0f).rgb * (w12.x * w3.y);
    return max(result, 0.0f);
}

float4 main(VSOutput input) : SV_Target
{
    const bool taaActive = (taaParams.x > 0.5f);
    float3 sceneColor = SampleSceneWithChromAb(input.uv);

    const bool bypassPost = (tonemapMode < 0);
    const bool hasFog = !bypassPost && (fogDensity > 0.0f);
    const bool hasDOF = !bypassPost && (enableDOF > 0);
    float centerDepth = 1.0f;
    bool depthSampled = false;

    if (hasDOF)
    {
        centerDepth = depthTexture.SampleLevel(linearSampler, input.uv, 0.0f).r;
        depthSampled = true;
        float dist = CalculateViewDistance(centerDepth, input.uv);

        // Calculate circle of confusion (CoC)
        float distanceFromFocus = abs(dist - focalDistance);
        float coc = 0.0f;
        if (distanceFromFocus > focusRange)
        {
            coc = (distanceFromFocus - focusRange) * focalLength / (fStop * max(dist, 0.1f));
        }
        coc = min(coc, blurAmount);

        if (coc >= 0.1f)
        {
            static const float2 k_PoissonDof[12] =
            {
                float2(-0.326212f, -0.405810f),
                float2(-0.840144f, -0.073580f),
                float2(-0.695914f,  0.457137f),
                float2(-0.203345f,  0.620716f),
                float2( 0.962340f, -0.194983f),
                float2( 0.473434f, -0.480026f),
                float2( 0.519456f,  0.767022f),
                float2( 0.185461f, -0.893124f),
                float2( 0.507431f,  0.064425f),
                float2( 0.896420f,  0.412458f),
                float2(-0.321940f, -0.932615f),
                float2(-0.791559f, -0.597710f)
            };

            float2 texSize;
            sceneTexture.GetDimensions(texSize.x, texSize.y);
            float2 radius = (coc * 2.5f) / max(texSize, float2(1.0f, 1.0f));

            float3 accum = sceneColor;
            float totalWeight = 1.0f;

            [unroll]
            for (int i = 0; i < 12; ++i)
            {
                float2 suv = saturate(input.uv + k_PoissonDof[i] * radius);
                float3 sampleColor = sceneTexture.SampleLevel(linearSampler, suv, 0.0f).rgb;
                accum += sampleColor;
                totalWeight += 1.0f;
            }
            sceneColor = accum / totalWeight;
        }

        if (hasFog)
        {
            sceneColor = ApplyFogWithDistance(sceneColor, dist, input.uv);
        }
    }
    else
    {
        if (hasFog)
        {
            centerDepth = depthTexture.SampleLevel(linearSampler, input.uv, 0.0f).r;
            depthSampled = true;
            float dist = CalculateViewDistance(centerDepth, input.uv);
            sceneColor = ApplyFogWithDistance(sceneColor, dist, input.uv);
        }
    }

    const bool hasVolumetricFog = !bypassPost && (volumetricFogParams.x > 0.5f);
    if (hasVolumetricFog)
    {
        if (!depthSampled)
        {
            centerDepth = depthTexture.SampleLevel(linearSampler, input.uv, 0.0f).r;
            depthSampled = true;
        }
        float nearZ = max(volumetricFogParams.z, 0.05f);
        float maxDist = max(volumetricFogParams.y, nearZ + 1.0f);
        float rawDist = (centerDepth >= 0.99999f) ? maxDist : CalculateViewDistance(centerDepth, input.uv);
        float sliceZ = saturate(log(clamp(rawDist, nearZ, maxDist) / nearZ) / log(maxDist / nearZ));
        float4 vfog = volumetricFogTexture.SampleLevel(linearSampler, float3(input.uv, sliceZ), 0.0f);
        sceneColor = sceneColor * vfog.a + vfog.rgb;
    }

    if (!bypassPost && volumetricCloudParams.x > 0.5f)
    {
        float4 vcloud = volumetricCloudTexture.SampleLevel(linearSampler, input.uv, 0.0f);
        float cloudVis = 1.0f;
        if (!depthSampled)
        {
            uint2 depthDims;
            depthTexture.GetDimensions(depthDims.x, depthDims.y);
            int2 depthCoord = clamp(int2(input.uv * float2(depthDims)), int2(0, 0), max(int2(depthDims) - 1, int2(0, 0)));
            centerDepth = depthTexture.Load(int3(depthCoord, 0)).r;
            depthSampled = true;
        }
        if (centerDepth < 0.99999f)
        {
            float4 clipSpace = float4(input.uv.x * 2.0f - 1.0f, 1.0f - input.uv.y * 2.0f, centerDepth, 1.0f);
            float4 viewSpace = mul(projectionInv, clipSpace);
            viewSpace.xyz /= max(abs(viewSpace.w), 1e-6f);
            float geomWorldY = volumetricCloudParams.w + dot(viewSpace.xyz, volumetricCloudViewUp.xyz);
            float bottomAlt = volumetricCloudParams.y;
            float topAlt = volumetricCloudParams.z;
            if (volumetricCloudParams.w < bottomAlt)
            {
                // Camera is below clouds: opaque geometry below cloud base completely occludes clouds (pixel-exact, zero halo)
                cloudVis = saturate((geomWorldY - bottomAlt) / max(topAlt - bottomAlt, 1.0f));
            }
            else if (volumetricCloudParams.w > topAlt)
            {
                // Camera is above clouds: opaque geometry above cloud top completely occludes clouds
                cloudVis = saturate((topAlt - geomWorldY) / max(topAlt - bottomAlt, 1.0f));
            }
        }
        float trans = lerp(1.0f, vcloud.a, cloudVis);
        sceneColor = sceneColor * trans + vcloud.rgb * cloudVis;
    }

    float3 bloomContribution = 0.0f;
    if (flags.x > 0.5f)
    {
        bloomContribution = bloomTexture.SampleLevel(linearSampler, input.uv, 0.0f).rgb * flags.y;
        sceneColor += bloomContribution;
    }

    if (flags.z > 0.5f)
    {
        float2 fromCenter = input.uv - float2(0.5f, 0.5f);
        float distCenter = length(fromCenter);
        float inner = max(vignetteParams.x - vignetteParams.y, 0.0f);
        float vignetteMask = smoothstep(inner, max(vignetteParams.x, inner + 1e-4f), distCenter);
        float vignetteAmount = saturate(vignetteMask * vignetteParams.z);
        sceneColor = lerp(sceneColor, vignetteColor.rgb, vignetteAmount);
    }

    // Apply Color Grading & Tonemapping
    float adaptedExposure = autoExposureTexture.Load(int3(0, 0, 0)).r;
    sceneColor = ApplyColorGrading(sceneColor, colorGradingParams0, colorGradingLift, colorGradingGamma, colorGradingGain);
    float3 tonemappedScene = ApplyTonemap(sceneColor, tonemapMode, exposure * adaptedExposure, gamma);

    // padding_fog carries packed overlay presence bits (bit0=UI, bit1=Debug, bit2=Gizmo).
    // When 0, fall back to legacy always-sample behavior (backwards compatible); when > 0, bit3 (8) marks bitmask active.
    uint overlayMask = (uint)(padding_fog + 0.5f);
    const bool useMask = ((overlayMask & 8u) != 0u);
    const bool sampleUI = !useMask || ((overlayMask & 1u) != 0u);
    const bool sampleDebug = !useMask || ((overlayMask & 2u) != 0u);
    const bool sampleGizmo = !useMask || ((overlayMask & 4u) != 0u);

    float3 finalColor = tonemappedScene;
    if (sampleDebug)
    {
        float4 debugColor = debugTexture.SampleLevel(linearSampler, input.uv, 0.0f);
        finalColor = lerp(finalColor, debugColor.rgb, saturate(debugColor.a));
    }
    if (sampleUI)
    {
        uint2 uiDims;
        uiTexture.GetDimensions(uiDims.x, uiDims.y);
        float4 uiColor = (uiDims.x > 1u || uiDims.y > 1u)
            ? uiTexture.Load(int3(clamp(int2(input.position.xy), int2(0, 0), int2(uiDims) - 1), 0))
            : float4(0.0f, 0.0f, 0.0f, 0.0f);
        // RmlUi and FreeType 2D raster text render premultiplied alpha into widgetRT.
        finalColor = finalColor * (1.0f - saturate(uiColor.a)) + uiColor.rgb;
    }
    if (taaParams.w > 0.5f)
    {
        float4 edgeColor = edgeDetection.SampleLevel(linearSampler, input.uv, 0.0f);
        finalColor = lerp(finalColor, edgeColor.rgb, saturate(edgeColor.a));
    }
    if (sampleGizmo)
    {
        uint2 gzDims;
        gizmoTexture.GetDimensions(gzDims.x, gzDims.y);
        float4 gizmoColor = (gzDims.x > 1u || gzDims.y > 1u)
            ? gizmoTexture.Load(int3(clamp(int2(input.position.xy), int2(0, 0), int2(gzDims) - 1), 0))
            : float4(0.0f, 0.0f, 0.0f, 0.0f);
        finalColor = finalColor * (1.0f - saturate(gizmoColor.a)) + gizmoColor.rgb;
    }
    return float4(finalColor, 1.0f);
}
