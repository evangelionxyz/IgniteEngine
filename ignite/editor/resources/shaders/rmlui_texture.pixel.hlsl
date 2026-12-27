#include "include/rmlui_common.hlsli"

float4 main(RmlPSInput input) : SV_TARGET0
{
    Texture2D tex = ResourceDescriptorHeap[NonUniformResourceIndex(SafeBindlessIndex(g_Push.texIndex))];
    float4 texColor = ((g_Push.flags & 1u) != 0u)
        ? tex.Sample(g_PointSampler, input.texCoord)
        : tex.Sample(g_LinearSampler, input.texCoord);
    return texColor * input.color;
}
