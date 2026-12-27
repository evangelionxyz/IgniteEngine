struct VSOutput
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD;
};

Texture2D baseTexture   : register(t0);
Texture2D uiTexture     : register(t1);
Texture2D edgeDetection : register(t2);
Texture2D debugTexture  : register(t3);
Texture2D gizmoTexture  : register(t4);

SamplerState linearSampler : register(s0);

cbuffer OverlayCompositeParams : register(b0)
{
    float4 flags; // x=hasDebug, y=hasUI, z=enableOutline, w=hasGizmo
};

float4 LoadExact1to1(Texture2D tex, float2 svPos)
{
    uint2 dims;
    tex.GetDimensions(dims.x, dims.y);
    if (dims.x <= 1u && dims.y <= 1u)
        return float4(0.0f, 0.0f, 0.0f, 0.0f);
    int2 px = clamp(int2(svPos), int2(0, 0), int2(dims) - 1);
    return tex.Load(int3(px, 0));
}

float4 main(VSOutput input) : SV_Target
{
    float3 finalColor = LoadExact1to1(baseTexture, input.position.xy).rgb;

    if (flags.x > 0.5f)
    {
        float4 debugColor = debugTexture.SampleLevel(linearSampler, input.uv, 0.0f);
        finalColor = lerp(finalColor, debugColor.rgb, saturate(debugColor.a));
    }
    if (flags.y > 0.5f)
    {
        float4 uiColor = LoadExact1to1(uiTexture, input.position.xy);
        finalColor = finalColor * (1.0f - saturate(uiColor.a)) + uiColor.rgb;
    }
    if (flags.z > 0.5f)
    {
        float4 edgeColor = edgeDetection.SampleLevel(linearSampler, input.uv, 0.0f);
        finalColor = lerp(finalColor, edgeColor.rgb, saturate(edgeColor.a));
    }
    if (flags.w > 0.5f)
    {
        float4 gizmoColor = LoadExact1to1(gizmoTexture, input.position.xy);
        finalColor = finalColor * (1.0f - saturate(gizmoColor.a)) + gizmoColor.rgb;
    }
    return float4(finalColor, 1.0f);
}
