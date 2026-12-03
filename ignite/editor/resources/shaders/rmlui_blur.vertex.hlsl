#include "include/rmlui_common.hlsli"

RmlBlurPSInput main(RmlVSInput input)
{
    RmlDrawUniform draw = g_DrawData[g_Push.drawIndex];

    RmlBlurPSInput output;
    float2 translatedPos = input.position + draw.translateAndParams.xy;
    output.position = mul(draw.transform, float4(translatedPos, 0.0f, 1.0f));

    float2 texelOffset = draw.translateAndParams.zw;
    [unroll]
    for (int i = 0; i < RML_BLUR_SIZE; ++i)
    {
        output.texCoord[i] = input.texCoord + texelOffset * float(i - RML_BLUR_NUM_WEIGHTS + 1);
    }
    return output;
}
