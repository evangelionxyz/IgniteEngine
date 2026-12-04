#include "include/rmlui_common.hlsli"

float4 main(RmlPSInput input) : SV_TARGET0
{
    RmlDrawUniform draw = g_DrawData[g_Push.drawIndex];
    Texture2D tex = ResourceDescriptorHeap[NonUniformResourceIndex(SafeBindlessIndex(g_Push.texIndex))];

    float2 tcMin = draw.clipOrColor0.xy;
    float2 tcMax = draw.clipOrColor0.zw;
    float2 inRegion = step(tcMin, input.texCoord) * step(input.texCoord, tcMax);
    float alpha = tex.Sample(g_LinearSampler, input.texCoord).a;
    return alpha * inRegion.x * inRegion.y * draw.colorParam;
}
