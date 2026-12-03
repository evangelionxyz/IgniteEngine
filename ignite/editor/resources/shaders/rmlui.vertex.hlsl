#include "include/rmlui_common.hlsli"

RmlPSInput main(RmlVSInput input)
{
    RmlDrawUniform draw = g_DrawData[g_Push.drawIndex];

    RmlPSInput output;
    float2 translatedPos = input.position + draw.translateAndParams.xy;
    output.position = mul(draw.transform, float4(translatedPos, 0.0f, 1.0f));
    output.texCoord = input.texCoord;
    output.color = input.color;
    return output;
}
