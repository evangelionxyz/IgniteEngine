// Copyright (c) 2026 Evangelion Manuhutu
// GPU Log2 Luminance Histogram (256 bins) for Auto-Exposure

Texture2D<float4> g_HdrScene : register(t0);
RWStructuredBuffer<uint> g_Histogram : register(u0);

cbuffer AutoExposureHistogramParams : register(b0)
{
    uint2 imageSize;
    float minLogLum;
    float invLogLumRange;
};

groupshared uint s_SharedBins[256];

[numthreads(16, 16, 1)]
void main(uint3 dispatchThreadId : SV_DispatchThreadID, uint groupIndex : SV_GroupIndex)
{
    s_SharedBins[groupIndex] = 0;
    GroupMemoryBarrierWithGroupSync();

    if (dispatchThreadId.x < imageSize.x && dispatchThreadId.y < imageSize.y)
    {
        float3 hdr = max(g_HdrScene.Load(int3(dispatchThreadId.xy, 0)).rgb, 0.0f);
        float lum = dot(hdr, float3(0.2126f, 0.7152f, 0.0722f));
        uint bin = 0;
        if (lum > 1e-5f)
        {
            float normalized = saturate((log2(lum) - minLogLum) * invLogLumRange);
            bin = (uint)(normalized * 254.0f + 1.0f);
        }
        InterlockedAdd(s_SharedBins[bin], 1);
    }

    GroupMemoryBarrierWithGroupSync();
    if (s_SharedBins[groupIndex] > 0)
    {
        InterlockedAdd(g_Histogram[groupIndex], s_SharedBins[groupIndex]);
    }
}
