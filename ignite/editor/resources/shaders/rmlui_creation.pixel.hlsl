#include "include/rmlui_common.hlsli"

float4 main(RmlPSInput input) : SV_TARGET0
{
    RmlDrawUniform draw = g_DrawData[g_Push.drawIndex];
    float t = draw.clipOrColor0.y;
    float2 dims = max(draw.translateAndParams.zw, float2(1.0f, 1.0f));

    float3 c = float3(0.0f, 0.0f, 0.0f);
    float l = 1.0f;
    for (int i = 0; i < 3; ++i)
    {
        float2 p = input.texCoord;
        float2 uv = p;
        p -= 0.5f;
        p.x *= dims.x / dims.y;
        float z = t + float(i) * 0.07f;
        l = max(length(p), 1e-4f);
        uv += (p / l) * (sin(z) + 1.0f) * abs(sin(l * 9.0f - z - z));
        float2 cell = (uv - floor(uv)) - 0.5f;
        c[i] = 0.01f / max(length(cell), 1e-4f);
    }

    return float4(c / l, input.color.a);
}
