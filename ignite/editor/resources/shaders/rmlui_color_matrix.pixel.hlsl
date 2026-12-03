#include "include/rmlui_common.hlsli"

float4 main(RmlPSInput input) : SV_TARGET0
{
    RmlDrawUniform draw = g_DrawData[g_Push.drawIndex];
    Texture2D tex = ResourceDescriptorHeap[NonUniformResourceIndex(SafeBindlessIndex(g_Push.texIndex))];
    float4 texColor = tex.Sample(g_LinearSampler, input.texCoord);
    float3 transformedColor = mul(draw.colorMatrix, texColor).rgb;
    return float4(transformedColor, texColor.a);
}
