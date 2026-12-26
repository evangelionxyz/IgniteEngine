// Copyright (c) 2026 Evangelion Manuhutu
// Volumetric Clouds — Curved Planetary Shell Perlin-Worley Cumulus Raymarching Compute Shader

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

static const float kPi = 3.14159265f;
static const float kPlanetRadius = 6360000.0f;

float Hash31(float3 p)
{
    p = frac(p * float3(0.1031f, 0.1030f, 0.0973f));
    p += dot(p, p.yxz + 33.33f);
    return frac((p.x + p.y) * p.z);
}

float3 Hash33(float3 p)
{
    p = frac(p * float3(0.1031f, 0.1030f, 0.0973f));
    p += dot(p, p.yxz + 33.33f);
    return frac((p.xxy + p.yxx) * p.zyx);
}

float Hash21(float2 p)
{
    float3 p3 = frac(float3(p.xyx) * 0.1031f);
    p3 += dot(p3, p3.yzx + 33.33f);
    return frac((p3.x + p3.y) * p3.z);
}

float ValueNoise2D(float2 x)
{
    float2 i = floor(x);
    float2 f = frac(x);
    f = f * f * (3.0f - 2.0f * f);

    float n00 = Hash21(i + float2(0.0f, 0.0f));
    float n10 = Hash21(i + float2(1.0f, 0.0f));
    float n01 = Hash21(i + float2(0.0f, 1.0f));
    float n11 = Hash21(i + float2(1.0f, 1.0f));

    return lerp(lerp(n00, n10, f.x), lerp(n01, n11, f.x), f.y);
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

// Fast 3D inverted Worley cellular noise for puffy cauliflower cloud billows (1 = billow center, 0 = edge)
float Worley3D(float3 p)
{
    float3 i = floor(p);
    float3 f = frac(p);
    float minDistSq = 1.0f;

    [unroll]
    for (int z = -1; z <= 1; ++z)
    {
        [unroll]
        for (int y = -1; y <= 1; ++y)
        {
            [unroll]
            for (int x = -1; x <= 1; ++x)
            {
                float3 offset = float3((float)x, (float)y, (float)z);
                float3 cell = Hash33(i + offset);
                float3 diff = offset + cell - f;
                minDistSq = min(minDistSq, dot(diff, diff));
            }
        }
    }
    return saturate(1.0f - sqrt(minDistSq));
}

float FBM3D(float3 p)
{
    float sum = 0.0f;
    float amp = 0.5f;
    float norm = 0.0f;
    [unroll]
    for (int i = 0; i < 4; ++i)
    {
        sum += amp * ValueNoise3D(p);
        norm += amp;
        p = p * 2.04f + float3(17.1f, 31.7f, 11.3f);
        amp *= 0.5f;
    }
    return sum / max(norm, 1e-4f);
}

float Remap(float val, float inMin, float inMax, float outMin, float outMax)
{
    return outMin + saturate((val - inMin) / max(inMax - inMin, 1e-5f)) * (outMax - outMin);
}

// Intersect ray (origin relative to sphere center) with sphere of radius r; returns far root (or -1 if miss)
bool IntersectSphere(float3 ro, float3 rd, float r, out float tNear, out float tFar)
{
    float b = dot(ro, rd);
    float c = dot(ro, ro) - r * r;
    float disc = b * b - c;
    if (disc < 0.0f)
    {
        tNear = 0.0f;
        tFar = 0.0f;
        return false;
    }
    float s = sqrt(disc);
    tNear = -b - s;
    tFar = -b + s;
    return true;
}

float SampleHeightFraction(float3 pos, float3 planetCenter, float bottomAlt, float topAlt)
{
    float distFromCenter = length(pos - planetCenter) - kPlanetRadius;
    return saturate((distFromCenter - bottomAlt) / max(topAlt - bottomAlt, 1.0f));
}

float SampleCloudDensity(float3 pos, float3 planetCenter, bool includeDetail)
{
    float bottom = cloudShapeParams.z;
    float top = cloudShapeParams.w;
    float h = SampleHeightFraction(pos, planetCenter, bottom, top);
    if (h <= 0.001f || h >= 0.999f)
        return 0.0f;

    float3 windVel = float3(cloudScaleWind.z, 0.0f, cloudScaleWind.w);
    float3 windOffset = windVel * cloudTimeAmbient.x;
    float3 p = pos + windOffset;

    // Low-frequency 2D weather map creates distinct cloud clusters and varied cloud-top heights
    float weatherScale = max(cloudScaleWind.x * 0.28f, 0.0001f);
    float w0 = ValueNoise2D(p.xz * weatherScale);
    float w1 = ValueNoise2D(p.xz * weatherScale * 2.13f + float2(13.7f, 7.9f));
    float weather = lerp(w0, w1, 0.35f);
    float localCoverage = saturate(cloudShapeParams.x * lerp(0.55f, 1.38f, weather));
    float localTop = lerp(0.45f, 1.0f, saturate(w0 * 1.15f));

    // Cumulus vertical height gradient: crisp flat condensation base, rounded billowing tops
    float heightGrad = smoothstep(0.0f, 0.14f, h)
                     * smoothstep(localTop, max(localTop - 0.32f, 0.15f), h);
    if (heightGrad <= 0.001f)
        return 0.0f;

    // Base Perlin-Worley shape noise (skip expensive Worley3D during empty-space and light marches)
    float3 baseCoord = p * cloudScaleWind.x;
    float fbm = FBM3D(baseCoord);
    float shapeNoise = fbm;
    if (includeDetail)
    {
        float worleyBase = Worley3D(baseCoord * 1.15f + float3(3.1f, 5.7f, 1.9f));
        shapeNoise = Remap(fbm, -(1.0f - worleyBase) * 0.45f, 1.0f, 0.0f, 1.0f);
    }

    float shaped = shapeNoise * heightGrad;
    float baseDensity = Remap(shaped, 1.0f - localCoverage, 1.0f, 0.0f, 1.0f);
    if (baseDensity <= 0.001f)
        return 0.0f;

    if (includeDetail)
    {
        float detailScale = max(cloudScaleWind.y, cloudScaleWind.x * 2.6f);
        float3 detailCoord = (pos + windOffset * 1.35f) * detailScale;
        float worleyDetail = Worley3D(detailCoord);
        float detailFbm = ValueNoise3D(detailCoord * 1.9f + float3(9.2f, 2.4f, 6.1f));
        float detail = lerp(worleyDetail, detailFbm, 0.35f);
        // More wispy erosion near cloud bottoms & edges, puffier tops
        float erosionMod = lerp(0.42f, 0.20f, h);
        baseDensity = Remap(baseDensity, (1.0f - detail) * erosionMod * (1.0f - baseDensity * 0.45f), 1.0f, 0.0f, 1.0f);
    }

    // Extra density ramp towards cumulus cores for solid lit puffs
    float finalDensity = baseDensity * lerp(0.75f, 1.35f, smoothstep(0.1f, 0.65f, h));
    return saturate(finalDensity) * cloudShapeParams.y;
}

float DualHenyeyGreenstein(float cosTheta, float g0, float g1, float w)
{
    float g02 = g0 * g0;
    float hg0 = (1.0f - g02) / (4.0f * kPi * pow(max(1e-4f, 1.0f + g02 - 2.0f * g0 * cosTheta), 1.5f));
    float g12 = g1 * g1;
    float hg1 = (1.0f - g12) / (4.0f * kPi * pow(max(1e-4f, 1.0f + g12 - 2.0f * g1 * cosTheta), 1.5f));
    return lerp(hg0, hg1, w);
}

// 3-octave multi-scattering approximation for soft glowing cumulus tops and silver lining
float MultiScatterEnergy(float opticalDepth, float cosTheta, float sigma, float stepSize)
{
    float powder = 1.0f - exp(-opticalDepth * 2.2f);
    float powderMix = lerp(1.0f, lerp(0.55f, 1.35f, powder), saturate(1.0f - cosTheta * 0.5f));

    float energy = 0.0f;
    float a = 1.0f;
    float b = 1.0f;
    float c = 1.0f;
    [unroll]
    for (int o = 0; o < 3; ++o)
    {
        float hg = DualHenyeyGreenstein(cosTheta, 0.72f * c, -0.30f * c, 0.25f) * 3.2f;
        energy += a * exp(-opticalDepth * b) * lerp(1.0f, hg, 0.58f);
        a *= 0.48f;
        b *= 0.38f;
        c *= 0.55f;
    }
    return energy * powderMix;
}

float4 SanitizeCloudOutput(float4 val)
{
    if (any(isnan(val)) || any(isinf(val)))
        return float4(0.0f, 0.0f, 0.0f, 1.0f);
    return float4(clamp(val.rgb, 0.0f, 32.0f), saturate(val.a));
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

    float maxDist = max(cameraPosMaxDist.w, 500.0f);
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
    float3 planetCenter = float3(camPos.x, -kPlanetRadius, camPos.z);
    float3 ro = camPos - planetCenter;

    float innerNear, innerFar, outerNear, outerFar;
    bool hitInner = IntersectSphere(ro, rayDir, kPlanetRadius + bottom, innerNear, innerFar);
    bool hitOuter = IntersectSphere(ro, rayDir, kPlanetRadius + top, outerNear, outerFar);
    if (!hitOuter || outerFar <= 0.0f)
    {
        g_OutClouds[id.xy] = float4(0.0f, 0.0f, 0.0f, 1.0f);
        return;
    }

    float camAlt = length(ro) - kPlanetRadius;
    float tEnter = 0.0f;
    float tExit = 0.0f;

    if (camAlt < bottom)
    {
        // Camera below cloud layer: start at inner shell exit, end at outer shell exit
        if (rayDir.y < -0.02f)
        {
            g_OutClouds[id.xy] = float4(0.0f, 0.0f, 0.0f, 1.0f);
            return;
        }
        tEnter = hitInner ? max(0.0f, innerFar) : 0.0f;
        tExit = min(maxDist, max(0.0f, outerFar));
    }
    else if (camAlt > top)
    {
        // Camera above cloud layer
        tEnter = max(0.0f, outerNear);
        tExit = min(maxDist, hitInner && innerNear > 0.0f ? innerNear : outerFar);
    }
    else
    {
        // Camera inside cloud layer
        tEnter = 0.0f;
        tExit = min(maxDist, hitInner && innerNear > 0.0f ? innerNear : outerFar);
    }

    // Only clip rays against geometry actually inside the cloud altitude band
    if (sceneDist > tEnter && sceneDist < tExit)
    {
        tExit = sceneDist;
    }

    if (tExit <= tEnter + 0.5f)
    {
        g_OutClouds[id.xy] = float4(0.0f, 0.0f, 0.0f, 1.0f);
        return;
    }

    const int kSteps = 48;
    float marchDist = min(tExit - tEnter, maxDist * 0.85f);
    float baseStepSize = marchDist / (float)kSteps;

    // Animated interleaved gradient noise dither for smooth temporal convergence
    float dither = frac(52.9829189f * frac(dot(float2(id.xy) + cloudTimeAmbient.w * 7.13f, float2(0.06711056f, 0.00583715f))));
    float t = tEnter + baseStepSize * dither;

    float3 toSun = normalize(sunDirIntensity.xyz);
    // sunDirIntensity.xyz stores light direction; ensure upward component matches sky sun lobe cleanly
    float cosTheta = dot(rayDir, toSun);
    float sunHeight = saturate(abs(toSun.y));
    float3 warmTint = lerp(float3(1.0f, 0.72f, 0.48f), float3(1.0f, 0.98f, 0.95f), smoothstep(0.05f, 0.45f, sunHeight));
    float3 sunLight = sunColorSilver.rgb * warmTint * sunDirIntensity.w * sunColorSilver.a;

    float3 skyZenithTint = float3(0.50f, 0.64f, 0.88f);
    float3 groundBounceTint = float3(0.28f, 0.31f, 0.36f);

    float3 accumLight = 0.0f;
    float transmittance = 1.0f;
    bool inCloud = false;
    float layerThick = max(top - bottom, 1.0f);

    [loop]
    for (int s = 0; s < kSteps; ++s)
    {
        if (t > tExit)
            break;

        float3 samplePos = camPos + rayDir * t;
        float sigma = SampleCloudDensity(samplePos, planetCenter, inCloud);

        if (sigma > 1e-4f)
        {
            if (!inCloud)
            {
                // Step back slightly and refine edge sample with detail noise
                t = max(tEnter, t - baseStepSize);
                samplePos = camPos + rayDir * t;
                sigma = SampleCloudDensity(samplePos, planetCenter, true);
                inCloud = true;
            }

            if (sigma > 1e-4f)
            {
                // 4-tap exponentially spaced light march toward sun for crisp, fast self-shadowing
                float lightOpticalDepth = 0.0f;
                float lDist = layerThick * 0.08f;
                [unroll]
                for (int ls = 0; ls < 4; ++ls)
                {
                    float3 lp = samplePos + toSun * lDist;
                    lightOpticalDepth += SampleCloudDensity(lp, planetCenter, false) * lDist;
                    lDist *= 1.85f;
                }

                float h = SampleHeightFraction(samplePos, planetCenter, bottom, top);
                float3 ambient = lerp(groundBounceTint, lerp(skyZenithTint, cloudColorAndWidth.rgb, 0.45f), smoothstep(0.05f, 0.85f, h)) * cloudTimeAmbient.z;

                float scatter = MultiScatterEnergy(lightOpticalDepth * 0.9f, cosTheta, sigma, baseStepSize);
                float3 stepRadiance = cloudColorAndWidth.rgb * (sunLight * scatter + ambient);

                float stepTrans = exp(-sigma * baseStepSize);
                float3 stepInteg = stepRadiance * (1.0f - stepTrans);
                accumLight += transmittance * stepInteg;
                transmittance *= stepTrans;

                if (transmittance < 0.015f)
                {
                    transmittance = 0.0f;
                    break;
                }
            }
            t += baseStepSize;
        }
        else
        {
            inCloud = false;
            t += baseStepSize * 1.85f;
        }
    }

    // Smooth atmospheric aerial perspective fade toward the horizon
    float horizonFade = saturate(1.0f - smoothstep(maxDist * 0.30f, maxDist * 0.88f, tEnter));
    float elevFade = smoothstep(-0.01f, 0.065f, rayDir.y);
    float distFade = horizonFade * lerp(1.0f, elevFade, camAlt < bottom ? 1.0f : 0.0f);
    accumLight *= distFade;
    transmittance = lerp(1.0f, transmittance, distFade);

    float4 result = SanitizeCloudOutput(float4(accumLight, transmittance));

    // Temporal reprojection blend with strict NaN/Inf/range validation on history
    float blend = cloudTimeAmbient.y;
    if (blend > 0.01f)
    {
        float3 midPos = camPos + rayDir * (0.5f * (tEnter + min(tExit, tEnter + 2800.0f)));
        float4 prevClip = mul(prevViewProj, float4(midPos, 1.0f));
        if (prevClip.w > 0.001f)
        {
            float3 prevNDC = prevClip.xyz / prevClip.w;
            float2 prevUV = float2(prevNDC.x * 0.5f + 0.5f, 0.5f - prevNDC.y * 0.5f);
            if (all(prevUV >= 0.0f) && all(prevUV <= 1.0f))
            {
                float4 prevVal = g_PrevClouds.SampleLevel(g_LinearSampler, prevUV, 0.0f);
                bool prevValid = !any(isnan(prevVal)) && !any(isinf(prevVal))
                    && prevVal.r >= 0.0f && prevVal.g >= 0.0f && prevVal.b >= 0.0f
                    && prevVal.a >= 0.0f && prevVal.a <= 1.0f;
                if (prevValid)
                {
                    float motionPx = length((prevUV - uv) * float2(outW, outH));
                    float effBlend = blend * lerp(1.0f, 0.25f, saturate(motionPx / 18.0f));
                    float deltaAlpha = abs(prevVal.a - result.a);
                    effBlend *= saturate(1.0f - deltaAlpha * 0.55f);
                    result = SanitizeCloudOutput(lerp(result, prevVal, effBlend));
                }
            }
        }
    }

    g_OutClouds[id.xy] = result;
}
