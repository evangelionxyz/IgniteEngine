#include "include/rmlui_common.hlsli"

float4 main(RmlPSInput input) : SV_TARGET0
{
    Texture2D tex = ResourceDescriptorHeap[NonUniformResourceIndex(SafeBindlessIndex(g_Push.texIndex))];
    Texture2D maskTex = ResourceDescriptorHeap[NonUniformResourceIndex(SafeBindlessIndex(g_Push.maskTexIndex))];

    float4 texColor = tex.Sample(g_LinearSampler, input.texCoord);
    float maskAlpha = maskTex.Sample(g_LinearSampler, input.texCoord).a;
    return texColor * maskAlpha;
}
