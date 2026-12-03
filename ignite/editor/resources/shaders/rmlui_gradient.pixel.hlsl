#include "include/rmlui_common.hlsli"

#define RML_GRAD_LINEAR           0
#define RML_GRAD_RADIAL           1
#define RML_GRAD_CONIC            2
#define RML_GRAD_REPEATING_LINEAR 3
#define RML_GRAD_REPEATING_RADIAL 4
#define RML_GRAD_REPEATING_CONIC  5
#define RML_PI 3.14159265f

float GetStopPosition(RmlDrawUniform draw, int i)
{
    return draw.stopPositions[i >> 2][i & 3];
}

float4 LerpStopColors(RmlDrawUniform draw, float t)
{
    int numStops = clamp(draw.gradInfo.y, 1, RML_MAX_NUM_STOPS);
    float4 color = draw.stopColors[0];
    for (int i = 1; i < numStops; ++i)
    {
        float p0 = GetStopPosition(draw, i - 1);
        float p1 = GetStopPosition(draw, i);
        color = lerp(color, draw.stopColors[i], smoothstep(p0, p1, t));
    }
    return color;
}

float4 main(RmlPSInput input) : SV_TARGET0
{
    RmlDrawUniform draw = g_DrawData[g_Push.drawIndex];
    int func = draw.gradInfo.x;
    int numStops = clamp(draw.gradInfo.y, 1, RML_MAX_NUM_STOPS);
    float2 p = draw.gradPoints.xy;
    float2 v = draw.gradPoints.zw;

    float t = 0.0f;
    if (func == RML_GRAD_LINEAR || func == RML_GRAD_REPEATING_LINEAR)
    {
        float distSq = max(dot(v, v), 1e-6f);
        float2 vec = input.texCoord - p;
        t = dot(v, vec) / distSq;
    }
    else if (func == RML_GRAD_RADIAL || func == RML_GRAD_REPEATING_RADIAL)
    {
        float2 vec = input.texCoord - p;
        t = length(v * vec);
    }
    else if (func == RML_GRAD_CONIC || func == RML_GRAD_REPEATING_CONIC)
    {
        float2x2 rot = float2x2(v.x, v.y, -v.y, v.x);
        float2 vec = mul(rot, input.texCoord - p);
        t = 0.5f + atan2(-vec.x, vec.y) / (2.0f * RML_PI);
    }

    if (func == RML_GRAD_REPEATING_LINEAR || func == RML_GRAD_REPEATING_RADIAL || func == RML_GRAD_REPEATING_CONIC)
    {
        float t0 = GetStopPosition(draw, 0);
        float t1 = GetStopPosition(draw, numStops - 1);
        float span = max(t1 - t0, 1e-6f);
        float rel = t - t0;
        t = t0 + (rel - span * floor(rel / span));
    }

    return input.color * LerpStopColors(draw, t);
}
