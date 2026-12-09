// Copyright (c) 2026 Evangelion Manuhutu
// FSR 1.0-Style Edge-Adaptive Spatial Upsampling (EASU) + RCAS Pixel Shader

struct VSOutput
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD;
};

Texture2D g_InputColor : register(t0);
SamplerState g_LinearSampler : register(s0);

cbuffer UpscaleParams : register(b0)
{
    float2 inputSize;
    float2 invInputSize;
    float2 outputSize;
    float sharpness; // [0, 1] RCAS strength
    float mode;      // 1 = EASU, 2 = RCAS
};

float Luma(float3 c)
{
    return dot(c, float3(0.2126f, 0.7152f, 0.0722f));
}

float Lanczos2(float x)
{
    x = abs(x);
    if (x >= 2.0f) return 0.0f;
    if (x < 1e-4f) return 1.0f;
    float px = 3.14159265f * x;
    return (sin(px) / px) * (sin(px * 0.5f) / (px * 0.5f));
}

float4 main(VSOutput input) : SV_Target
{
    // Edge-adaptive directional Lanczos2 spatial upsample (12-tap cross)
    float2 pp = input.uv * inputSize - 0.5f;
    float2 fp = floor(pp);
    float2 f = pp - fp;

    // Sample 4 central neighbors to estimate local gradient direction & anisotropy
    float3 c00 = max(g_InputColor.SampleLevel(g_LinearSampler, saturate((fp + float2(0.5f, 0.5f)) * invInputSize), 0.0f).rgb, 0.0f);
    float3 c10 = max(g_InputColor.SampleLevel(g_LinearSampler, saturate((fp + float2(1.5f, 0.5f)) * invInputSize), 0.0f).rgb, 0.0f);
    float3 c01 = max(g_InputColor.SampleLevel(g_LinearSampler, saturate((fp + float2(0.5f, 1.5f)) * invInputSize), 0.0f).rgb, 0.0f);
    float3 c11 = max(g_InputColor.SampleLevel(g_LinearSampler, saturate((fp + float2(1.5f, 1.5f)) * invInputSize), 0.0f).rgb, 0.0f);

    float3 minC = min(min(c00, c10), min(c01, c11));
    float3 maxC = max(max(c00, c10), max(c01, c11));

    // Estimate edge orientation from luminance gradients
    float l00 = Luma(c00), l10 = Luma(c10), l01 = Luma(c01), l11 = Luma(c11);
    float gx = (l10 - l00) + (l11 - l01);
    float gy = (l01 - l00) + (l11 - l10);
    float gradLen = sqrt(gx * gx + gy * gy);
    float2 edgeDir = (gradLen > 1e-4f) ? float2(-gy, gx) / gradLen : float2(1.0f, 0.0f);
    float aniso = saturate(gradLen * 4.0f);

    float3 accum = 0.0f;
    float weightSum = 0.0f;

    [unroll]
    for (int j = -1; j <= 2; ++j)
    {
        [unroll]
        for (int i = -1; i <= 2; ++i)
        {
            // Skip 4 outer corners (12-tap EASU footprint)
            if ((i == -1 || i == 2) && (j == -1 || j == 2))
                continue;

            float2 sampleCoord = (fp + float2((float)i + 0.5f, (float)j + 0.5f)) * invInputSize;
            float3 col = max(g_InputColor.SampleLevel(g_LinearSampler, saturate(sampleCoord), 0.0f).rgb, 0.0f);

            float2 d = float2((float)i, (float)j) - f;
            // Stretch kernel slightly along detected edge to prevent jaggies
            float along = dot(d, edgeDir);
            float across = dot(d, float2(-edgeDir.y, edgeDir.x));
            float stretchedDist = length(float2(along / (1.0f + aniso * 0.5f), across * (1.0f + aniso * 0.35f)));
            float w = Lanczos2(stretchedDist);
            accum += col * w;
            weightSum += w;
        }
    }

    // Clamp to 2x2 neighborhood to eliminate ringing
    float3 upscaled = clamp(accum / max(weightSum, 1e-5f), minC, maxC);

    // Robust Contrast-Adaptive Sharpening (RCAS)
    if (sharpness > 0.001f)
    {
        float3 n = max(g_InputColor.SampleLevel(g_LinearSampler, saturate(input.uv + float2(0.0f, -invInputSize.y)), 0.0f).rgb, 0.0f);
        float3 s = max(g_InputColor.SampleLevel(g_LinearSampler, saturate(input.uv + float2(0.0f,  invInputSize.y)), 0.0f).rgb, 0.0f);
        float3 e = max(g_InputColor.SampleLevel(g_LinearSampler, saturate(input.uv + float2( invInputSize.x, 0.0f)), 0.0f).rgb, 0.0f);
        float3 w = max(g_InputColor.SampleLevel(g_LinearSampler, saturate(input.uv + float2(-invInputSize.x, 0.0f)), 0.0f).rgb, 0.0f);
        float3 mn = min(upscaled, min(min(n, s), min(e, w)));
        float3 mx = max(upscaled, max(max(n, s), max(e, w)));
        float3 amp = saturate(min(mn, 2.0f - mx) / max(mx, 1e-4f));
        float wSharp = -lerp(0.0f, 0.2f, saturate(sharpness)) * sqrt(dot(amp, float3(0.333f, 0.333f, 0.333f)));
        upscaled = max((upscaled + wSharp * (n + s + e + w)) / max(1.0f + 4.0f * wSharp, 1e-4f), 0.0f);
    }

    return float4(upscaled, 1.0f);
}
