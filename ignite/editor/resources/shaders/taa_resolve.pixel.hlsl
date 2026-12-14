// Copyright (c) 2026 Evangelion Manuhutu

struct VSOutput
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD;
};

Texture2D sceneColorTexture : register(t0);
Texture2D depthTexture : register(t1);
Texture2D taaHistoryTexture : register(t2);

SamplerState linearSampler : register(s0);

cbuffer TAAResolveParams : register(b0)
{
    float4 taaParams;   // x=enableTAA, y=currentFrameWeight, z=historyValid, w=0
    float4 taaJitter;   // xy=currJitterUV, zw=prevJitterUV
    float4x4 taaReprojection;
};

float Luma(float3 c)
{
    return dot(c, float3(0.2126f, 0.7152f, 0.0722f));
}

float3 CompressHDR(float3 hdr)
{
    float3 clamped = max(hdr, 0.0f);
    return clamped / (1.0f + Luma(clamped));
}

float3 DecompressHDR(float3 ldr)
{
    float3 clamped = clamp(ldr, 0.0f, 0.9999f);
    return clamped / max(1.0f - Luma(clamped), 1e-4f);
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
    result += CompressHDR(taaHistoryTexture.SampleLevel(linearSampler, clamp(float2(texPos12.x, texPos0.y),  0.0f, 1.0f), 0.0f).rgb) * (w12.x * w0.y);
    result += CompressHDR(taaHistoryTexture.SampleLevel(linearSampler, clamp(float2(texPos0.x,  texPos12.y), 0.0f, 1.0f), 0.0f).rgb) * (w0.x  * w12.y);
    result += CompressHDR(taaHistoryTexture.SampleLevel(linearSampler, clamp(float2(texPos12.x, texPos12.y), 0.0f, 1.0f), 0.0f).rgb) * (w12.x * w12.y);
    result += CompressHDR(taaHistoryTexture.SampleLevel(linearSampler, clamp(float2(texPos3.x,  texPos12.y), 0.0f, 1.0f), 0.0f).rgb) * (w3.x  * w12.y);
    result += CompressHDR(taaHistoryTexture.SampleLevel(linearSampler, clamp(float2(texPos12.x, texPos3.y),  0.0f, 1.0f), 0.0f).rgb) * (w12.x * w3.y);
    return max(result, 0.0f);
}

float4 main(VSOutput input) : SV_Target
{
    float2 unjitteredUV = saturate(input.uv - taaJitter.xy);
    float4 currSample = sceneColorTexture.SampleLevel(linearSampler, unjitteredUV, 0.0f);
    float3 currHDR = max(currSample.rgb, 0.0f);

    if (taaParams.x < 0.5f || taaParams.z < 0.5f)
    {
        return float4(currHDR, 1.0f);
    }

    float2 sceneTexSize;
    sceneColorTexture.GetDimensions(sceneTexSize.x, sceneTexSize.y);
    float2 sceneTexelSize = 1.0f / max(sceneTexSize, float2(1.0f, 1.0f));

    // Dilated closest-depth lookup across 3x3 cross to compute velocity vector
    float closestDepth = depthTexture.SampleLevel(linearSampler, input.uv, 0.0f).r;
    float2 closestUV = input.uv;
    static const int2 kCross[4] = { int2(-1, -1), int2(1, -1), int2(-1, 1), int2(1, 1) };
    [unroll]
    for (int c = 0; c < 4; ++c)
    {
        float2 cUV = saturate(input.uv + float2(kCross[c]) * sceneTexelSize);
        float d = depthTexture.SampleLevel(linearSampler, cUV, 0.0f).r;
        if (d < closestDepth)
        {
            closestDepth = d;
            closestUV = cUV;
        }
    }

    float4 currClip = float4(closestUV.x * 2.0f - 1.0f, 1.0f - closestUV.y * 2.0f, closestDepth, 1.0f);
    float4 prevClip = mul(taaReprojection, currClip);
    float2 historyUV = input.uv;
    bool validHistoryUV = (prevClip.w > 1e-5f);
    if (validHistoryUV)
    {
        float2 prevNdc = prevClip.xy / prevClip.w;
        float2 prevClosestUV = float2(prevNdc.x * 0.5f + 0.5f, 0.5f - prevNdc.y * 0.5f);
        float2 velocityUV = prevClosestUV - closestUV;
        historyUV = input.uv + velocityUV;
        validHistoryUV = all(historyUV >= 0.0f) && all(historyUV <= 1.0f);
    }

    if (!validHistoryUV)
    {
        return float4(currHDR, 1.0f);
    }

    float2 historyTexSize;
    taaHistoryTexture.GetDimensions(historyTexSize.x, historyTexSize.y);
    float3 historyComp = SampleHistoryCatmullRom(historyUV, historyTexSize);

    float3 centerComp = CompressHDR(currHDR);
    float3 centerYCoCg = RGBToYCoCg(centerComp);
    float3 m1 = centerYCoCg;
    float3 m2 = centerYCoCg * centerYCoCg;
    float3 minYCoCg = centerYCoCg;
    float3 maxYCoCg = centerYCoCg;

    [unroll]
    for (int ny = -1; ny <= 1; ++ny)
    {
        [unroll]
        for (int nx = -1; nx <= 1; ++nx)
        {
            if (nx == 0 && ny == 0)
                continue;

            float2 nUV = saturate(input.uv + float2(nx, ny) * sceneTexelSize);
            float3 nComp = CompressHDR(sceneColorTexture.SampleLevel(linearSampler, nUV, 0.0f).rgb);
            float3 sYCoCg = RGBToYCoCg(nComp);
            m1 += sYCoCg;
            m2 += sYCoCg * sYCoCg;
            minYCoCg = min(minYCoCg, sYCoCg);
            maxYCoCg = max(maxYCoCg, sYCoCg);
        }
    }

    float3 mu = m1 * (1.0f / 9.0f);
    float3 sigma = sqrt(max(m2 * (1.0f / 9.0f) - mu * mu, float3(0.0f, 0.0f, 0.0f)));
    sigma = max(sigma, float3(0.001f, 0.0005f, 0.0005f));

    float motionPixels = length((historyUV - input.uv) * historyTexSize);
    float varianceGamma = lerp(1.25f, 0.75f, saturate(motionPixels * 0.5f));
    float3 clipMin = max(minYCoCg, mu - varianceGamma * sigma);
    float3 clipMax = min(maxYCoCg, mu + varianceGamma * sigma);

    float3 historyYCoCg = RGBToYCoCg(historyComp);
    float3 clippedYCoCg = ClipAABB(clipMin, clipMax, historyYCoCg, mu);
    float3 clampedHistory = max(YCoCgToRGB(clippedYCoCg), 0.0f);

    float baseWeight = saturate(taaParams.y);
    float motionResponse = saturate(motionPixels * 0.05f);
    float alpha = max(baseWeight, lerp(baseWeight, max(baseWeight, 0.30f), motionResponse));

    float currLuma = Luma(centerComp);
    float histLuma = Luma(clampedHistory);
    float wCurr = alpha / (1.0f + currLuma);
    float wHist = (1.0f - alpha) / (1.0f + histLuma);
    float3 resolvedComp = (centerComp * wCurr + clampedHistory * wHist) / max(wCurr + wHist, 1e-5f);
    float3 resolvedHDR = DecompressHDR(resolvedComp);

    // Optional RCAS sharpening when upscaling (taaParams.w = sharpness in [0, 1])
    float sharpness = saturate(taaParams.w);
    if (sharpness > 0.001f)
    {
        float3 n = max(sceneColorTexture.SampleLevel(linearSampler, saturate(unjitteredUV + float2(0.0f, -sceneTexelSize.y)), 0.0f).rgb, 0.0f);
        float3 s = max(sceneColorTexture.SampleLevel(linearSampler, saturate(unjitteredUV + float2(0.0f,  sceneTexelSize.y)), 0.0f).rgb, 0.0f);
        float3 e = max(sceneColorTexture.SampleLevel(linearSampler, saturate(unjitteredUV + float2( sceneTexelSize.x, 0.0f)), 0.0f).rgb, 0.0f);
        float3 w = max(sceneColorTexture.SampleLevel(linearSampler, saturate(unjitteredUV + float2(-sceneTexelSize.x, 0.0f)), 0.0f).rgb, 0.0f);
        float3 blur = 0.25f * (n + s + e + w);
        float3 detail = resolvedHDR - blur;
        float maxNeighbor = max(max(Luma(n), Luma(s)), max(Luma(e), Luma(w)));
        float minNeighbor = min(min(Luma(n), Luma(s)), min(Luma(e), Luma(w)));
        float contrast = saturate(maxNeighbor - minNeighbor);
        float rcasWeight = sharpness * 0.65f * (1.0f - contrast * 0.5f);
        resolvedHDR = max(resolvedHDR + detail * rcasWeight, 0.0f);
    }

    return float4(resolvedHDR, 1.0f);
}
