// Copyright (c) 2026 Evangelion Manuhutu
// GPU Eye Adaptation from 256-bin Luminance Histogram

RWStructuredBuffer<uint> g_Histogram : register(u0);
RWTexture2D<float> g_AdaptedExposureTex : register(u1);

cbuffer AutoExposureAdaptParams : register(b0)
{
    float minLogLum;
    float logLumRange;
    float deltaTime;
    float pixelCount;
    float adaptSpeedUp;
    float adaptSpeedDown;
    float exposureCompensation;
    float minExposure;
    float maxExposure;
    uint resetAdaptation;
    float2 _pad;
};

groupshared uint s_HistogramShared[256];

[numthreads(256, 1, 1)]
void main(uint groupIndex : SV_GroupIndex)
{
    uint countForBin = g_Histogram[groupIndex];
    s_HistogramShared[groupIndex] = countForBin * groupIndex;
    GroupMemoryBarrierWithGroupSync();

    // Clear histogram for next frame
    g_Histogram[groupIndex] = 0;

    [unroll]
    for (uint cutoff = 128; cutoff > 0; cutoff >>= 1)
    {
        if (groupIndex < cutoff)
        {
            s_HistogramShared[groupIndex] += s_HistogramShared[groupIndex + cutoff];
        }
        GroupMemoryBarrierWithGroupSync();
    }

    if (groupIndex == 0)
    {
        float weightedSum = (float)s_HistogramShared[0];
        float nonBlackPixels = max(pixelCount - (float)countForBin, 1.0f);
        float avgBin = weightedSum / nonBlackPixels;
        float avgLogLum = (max(avgBin - 1.0f, 0.0f) / 254.0f) * logLumRange + minLogLum;
        float avgLum = exp2(avgLogLum);

        // Key value 0.18 middle gray + EV compensation
        float targetExposure = (0.18f / max(avgLum, 1e-4f)) * exp2(exposureCompensation);
        targetExposure = clamp(targetExposure, minExposure, maxExposure);

        float prevExposure = g_AdaptedExposureTex[uint2(0, 0)];
        if (resetAdaptation != 0u || !(prevExposure > 0.0f) || isnan(prevExposure) || isinf(prevExposure))
        {
            g_AdaptedExposureTex[uint2(0, 0)] = targetExposure;
            return;
        }
        prevExposure = clamp(prevExposure, minExposure, maxExposure);

        float speed = (targetExposure > prevExposure) ? adaptSpeedUp : adaptSpeedDown;
        float adaptFactor = 1.0f - exp(-deltaTime * max(speed, 0.01f));
        g_AdaptedExposureTex[uint2(0, 0)] = lerp(prevExposure, targetExposure, saturate(adaptFactor));
    }
}
