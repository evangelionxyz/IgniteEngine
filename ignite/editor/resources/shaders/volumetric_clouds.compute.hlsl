// Copyright (c) 2026 Evangelion Manuhutu
// Volumetric Clouds — Procedural 3D FBM Raymarching Compute Shader

Texture2D<float> g_DepthTex : register(t0);
Texture2D<float4> g_PrevClouds : register(t1);
RWTexture2D<float4> g_OutClouds : register(u0);
SamplerState g_LinearSampler : register(s0);

cbuffer VolumetricCloudParams : register(b0)
{
    float4x4 invViewProj;
    float4x4 prevViewProj;
    float4 cameraPosMaxDist;   // xyz=camPos, w=maxDist
    float4 sunDirIntensity;    // xyz=sunDir (directional light forward), w=sunIntensity
    float4 sunColorSilver;     // rgb=sunColor, a=silverLiningIntensity
    float4 cloudShapeParams;   // x=coverage, y=density, z=bottomAlt, w=topAlt
    float4 cloudScaleWind;     // x=baseScale, y=detailScale, z=windVelX, w=windVelZ
    float4 cloudTimeAmbient;   // x=elapsedSec, y=temporalBlend, z=ambientIntensity, w=frameIndex
    float4 cloudColorAndWidth; // rgb=cloudColor, w=outWidth
    float4 outResAndDepth;     // x=outHeight, y=nearZ, z=farZ, w=hasDepth
};

float Hash31(float3 p)
{
    p = frac(p * float3(0.1031f, 0.1030f, 0.0973f));
    p += dot(p, p.yxz + 33.33f);
    return frac((p.x + p.y) * p.z);
}

float ValueNoise3D(float3 x)
{
    float3 i = floor(x);
    float3 f = frac(x);
    f = f * f * (3.0f - 2.0f * f);

    float n000 = Hash31(i + float3(0, 0, 0));
    float n100 = Hash31(i + float3(1, 0, 0));
    float n010 = Hash31(i + float3(0, 1, 0));
    float n110 = Hash31(i + float3(1, 1, 0));
    float n001 = Hash31(i + float3(0, 0, 1));
    float n101 = Hash31(i + float3(1, 0, 1));
    float n011 = Hash31(i + float3(0, 1, 1));
    float n111 = Hash31(i + float3(1, 1, 1));

    float nx00 = lerp(n000, n100, f.x);
    float nx10 = lerp(n010, n110, f.x);
    float nx01 = lerp(n001, n101, f.x);
    float nx11 = lerp(n011, n111, f.x);
    float nxy0 = lerp(nx00, nx10, f.y);
    float nxy1 = lerp(nx01, nx11, f.y);
    return lerp(nxy0, nxy1, f.z);
}

float FBM3D(float3 p)
{
    float sum = 0.0f;
    float amp = 0.5f;
    for (int i = 0; i < 4; ++i)
    {
        sum += amp * ValueNoise3D(p);
        p = p * 2.03f + float3(17.1f, 31.7f, 11.3f);
        amp *= 0.5f;
    }
    return sum;
}

float Remap(float val, float inMin, float inMax, float outMin, float outMax)
{
    return outMin + saturate((val - inMin) / max(inMax - inMin, 1e-5f)) * (outMax - outMin);
}

float SampleCloudDensity(float3 pos)
{
    float bottom = cloudShapeParams.z;
    float top = cloudShapeParams.w;
    float h = saturate((pos.y - bottom) / max(top - bottom, 1.0f));
    if (h <= 0.0f || h >= 1.0f)
        return 0.0f;

    // Cumulus vertical height gradient: flat bottom, billowy top
    float heightGrad = saturate(Remap(h, 0.0f, 0.16f, 0.0f, 1.0f))
                     * saturate(Remap(h, 0.72f, 1.0f, 1.0f, 0.0f));

    float3 windOffset = float3(cloudScaleWind.z, 0.0f, cloudScaleWind.w) * cloudTimeAmbient.x;
    float baseNoise = FBM3D((pos + windOffset) * cloudScaleWind.x);

    float coverage = cloudShapeParams.x;
    float baseShape = Remap(baseNoise * heightGrad, 1.0f - coverage, 1.0f, 0.0f, 1.0f);
    if (baseShape <= 0.001f)
        return 0.0f;

    float detailNoise = ValueNoise3D((pos + windOffset * 1.4f) * cloudScaleWind.y);
    float eroded = saturate(baseShape - (1.0f - detailNoise) * 0.25f * (1.0f - baseShape));
    return eroded * cloudShapeParams.y;
}

float DualHenyeyGreenstein(float cosTheta, float g0, float g1, float w)
{
    float g02 = g0 * g0;
    float hg0 = (1.0f - g02) / (4.0f * 3.14159265f * pow(max(1e-4f, 1.0f + g02 - 2.0f * g0 * cosTheta), 1.5f));
    float g12 = g1 * g1;
    float hg1 = (1.0f - g12) / (4.0f * 3.14159265f * pow(max(1e-4f, 1.0f + g12 - 2.0f * g1 * cosTheta), 1.5f));
    return lerp(hg0, hg1, w);
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    uint outW = (uint)cloudColorAndWidth.w;
    uint outH = (uint)outResAndDepth.x;
    if (id.x >= outW || id.y >= outH)
        return;

    float2 uv = (float2(id.xy) + 0.5f) / float2(outW, outH);

    float4 ndcFar = float4(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f, 1.0f, 1.0f);
    float4 worldFarH = mul(invViewProj, ndcFar);
    float3 worldFar = worldFarH.xyz / max(abs(worldFarH.w), 1e-6f);
    float3 camPos = cameraPosMaxDist.xyz;
    float3 rayDir = normalize(worldFar - camPos);

    float maxDist = cameraPosMaxDist.w;
    float sceneDist = maxDist;
    if (outResAndDepth.w > 0.5f)
    {
        uint2 depthDims;
        g_DepthTex.GetDimensions(depthDims.x, depthDims.y);
        int2 baseCoord = clamp(int2(uv * float2(depthDims)), int2(0, 0), max(int2(depthDims) - 1, int2(0, 0)));
        float d00 = g_DepthTex.Load(int3(baseCoord, 0));
        float d10 = g_DepthTex.Load(int3(min(baseCoord + int2(1, 0), int2(depthDims) - 1), 0));
        float d01 = g_DepthTex.Load(int3(min(baseCoord + int2(0, 1), int2(depthDims) - 1), 0));
        float d11 = g_DepthTex.Load(int3(min(baseCoord + int2(1, 1), int2(depthDims) - 1), 0));
        float rawDepth = max(max(d00, d10), max(d01, d11));
        if (rawDepth < 0.99999f)
        {
            float4 clipPos = float4(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f, rawDepth, 1.0f);
            float4 worldPosH = mul(invViewProj, clipPos);
            float3 worldPos = worldPosH.xyz / max(abs(worldPosH.w), 1e-6f);
            sceneDist = min(sceneDist, length(worldPos - camPos));
        }
    }

    float bottom = cloudShapeParams.z;
    float top = cloudShapeParams.w;

    float tEnter = 0.0f;
    float tExit = 0.0f;

    if (abs(rayDir.y) < 1e-4f)
    {
        if (camPos.y < bottom || camPos.y > top)
        {
            g_OutClouds[id.xy] = float4(0.0f, 0.0f, 0.0f, 1.0f);
            return;
        }
        tEnter = 0.0f;
        tExit = maxDist;
    }
    else
    {
        float t0 = (bottom - camPos.y) / rayDir.y;
        float t1 = (top - camPos.y) / rayDir.y;
        tEnter = max(0.0f, min(t0, t1));
        tExit = min(maxDist, max(t0, t1));
    }

    // Only clip cloud ray against geometry that actually sits inside the cloud altitude band.
    // Foreground objects in front of the cloud layer (sceneDist <= tEnter) are masked in full-res CompositePass
    // so the half-res cloud history buffer never gets foreground cutout marks smeared during fast camera motion.
    if (sceneDist > tEnter && sceneDist < tExit)
    {
        tExit = sceneDist;
    }

    if (tExit <= tEnter + 0.5f)
    {
        g_OutClouds[id.xy] = float4(0.0f, 0.0f, 0.0f, 1.0f);
        return;
    }

    const int kSteps = 32;
    float marchDist = min(tExit - tEnter, maxDist);
    float stepSize = marchDist / (float)kSteps;

    // Interleaved gradient noise dither
    float dither = frac(52.9829189f * frac(dot(float2(id.xy) + cloudTimeAmbient.w * 7.13f, float2(0.06711056f, 0.00583715f))));
    float t = tEnter + stepSize * dither;

    float3 toSun = normalize(sunDirIntensity.xyz);
    float cosTheta = dot(rayDir, toSun);
    float phase = lerp(1.0f, DualHenyeyGreenstein(cosTheta, 0.72f, -0.35f, 0.25f) * 3.5f, 0.65f);
    float3 sunLight = sunColorSilver.rgb * sunDirIntensity.w * sunColorSilver.a;
    float3 ambientLight = lerp(float3(0.42f, 0.52f, 0.70f), cloudColorAndWidth.rgb, 0.5f) * cloudTimeAmbient.z;

    float3 accumLight = 0.0f;
    float transmittance = 1.0f;

    [loop]
    for (int s = 0; s < kSteps; ++s)
    {
        float3 samplePos = camPos + rayDir * t;
        float sigma = SampleCloudDensity(samplePos);

        if (sigma > 1e-4f)
        {
            // 4-tap light march toward sun for self-shadowing
            float lightOpticalDepth = 0.0f;
            float lightStep = (top - bottom) * 0.14f;
            for (int ls = 0; ls < 4; ++ls)
            {
                float3 lp = samplePos + toSun * ((float)ls + 0.5f) * lightStep;
                lightOpticalDepth += SampleCloudDensity(lp) * lightStep;
            }

            float lightTrans = exp(-lightOpticalDepth * 1.15f);
            // Powder sugar effect + multi-scatter approximation
            float powder = 1.0f - exp(-sigma * stepSize * 2.0f);
            float scatterEnergy = max(lightTrans, exp(-lightOpticalDepth * 0.25f) * 0.35f);

            float3 stepRadiance = cloudColorAndWidth.rgb * (sunLight * scatterEnergy * phase * lerp(1.0f, powder, 0.45f) + ambientLight);

            float stepTrans = exp(-sigma * stepSize);
            float3 stepInteg = (stepRadiance - stepRadiance * stepTrans);
            accumLight += transmittance * stepInteg;
            transmittance *= stepTrans;

            if (transmittance < 0.02f)
            {
                transmittance = 0.0f;
                break;
            }
        }

        t += stepSize;
    }

    // Smooth horizon aerial perspective fade
    float horizonFade = saturate(1.0f - smoothstep(maxDist * 0.45f, maxDist, tEnter));
    accumLight *= horizonFade;
    transmittance = lerp(1.0f, transmittance, horizonFade);

    float4 result = float4(accumLight, saturate(transmittance));

    // Temporal reprojection blend with motion-adaptive attenuation
    float blend = cloudTimeAmbient.y;
    if (blend > 0.01f)
    {
        float3 midPos = camPos + rayDir * (0.5f * (tEnter + min(tExit, tEnter + 2500.0f)));
        float4 prevClip = mul(prevViewProj, float4(midPos, 1.0f));
        if (prevClip.w > 0.001f)
        {
            float3 prevNDC = prevClip.xyz / prevClip.w;
            float2 prevUV = float2(prevNDC.x * 0.5f + 0.5f, 0.5f - prevNDC.y * 0.5f);
            if (all(prevUV >= 0.0f) && all(prevUV <= 1.0f))
            {
                float4 prevVal = g_PrevClouds.SampleLevel(g_LinearSampler, prevUV, 0.0f);
                float motionPx = length((prevUV - uv) * float2(outW, outH));
                float effBlend = blend * lerp(1.0f, 0.30f, saturate(motionPx / 20.0f));
                float deltaAlpha = abs(prevVal.a - result.a);
                effBlend *= saturate(1.0f - deltaAlpha * 0.45f);
                result = lerp(result, prevVal, effBlend);
            }
        }
    }

    g_OutClouds[id.xy] = result;
}
