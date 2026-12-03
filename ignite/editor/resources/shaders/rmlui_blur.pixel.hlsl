#include "include/rmlui_common.hlsli"

float4 main(RmlBlurPSInput input) : SV_TARGET0
{
    RmlDrawUniform draw = g_DrawData[g_Push.drawIndex];
    Texture2D tex = ResourceDescriptorHeap[NonUniformResourceIndex(SafeBindlessIndex(g_Push.texIndex))];

    float2 tcMin = draw.clipOrColor0.xy;
    float2 tcMax = draw.clipOrColor0.zw;
    float4 weights = draw.colorParam;

    float4 color = float4(0.0f, 0.0f, 0.0f, 0.0f);
    [unroll]
    for (int i = 0; i < RML_BLUR_SIZE; ++i)
    {
        float2 uv = input.texCoord[i];
        float2 inRegion = step(tcMin, uv) * step(uv, tcMax);
        int wIdx = abs(i - RML_BLUR_NUM_WEIGHTS + 1);
        color += tex.Sample(g_LinearSampler, uv) * (inRegion.x * inRegion.y * weights[wIdx]);
    }
    return color;
}
