// Copyright (c) 2026 Evangelion Manuhutu
// Deferred / Screen-Space OBB Decal Projection Pixel Shader

Texture2D<float> g_SceneDepth : register(t0);
Texture2D<float2> g_SceneNormals : register(t1);
SamplerState g_LinearSampler : register(s0);

Texture2D g_BindlessTextures[] : register(t0, space2);

cbuffer DecalCameraParams : register(b0)
{
    float4x4 viewProj;
    float4x4 invViewProj;
    float2 screenSize;
    float2 invScreenSize;
};

cbuffer DecalBoxParams : register(b1)
{
    float4x4 worldMatrix;
    float4x4 invWorldMatrix;
    float4 tint;
    float4 params; // x=opacity, y=angleFade, z=roughnessOverride, w=metallicOverride
    uint4 textureIndices;
};

struct VSOutput
{
    float4 clipPos : SV_Position;
    float4 screenPos : TEXCOORD0;
};

float3 DecodeOctNormal(float2 e)
{
    float2 f = e * 2.0f - 1.0f;
    float3 n = float3(f.x, f.y, 1.0f - abs(f.x) - abs(f.y));
    float t = saturate(-n.z);
    n.xy += select(n.xy >= 0.0f, -t : t);
    return normalize(n);
}

float4 main(VSOutput input) : SV_Target
{
    float2 uv = input.clipPos.xy * invScreenSize;
    float depth = g_SceneDepth.SampleLevel(g_LinearSampler, uv, 0.0f);
    if (depth >= 0.99999f)
        discard;

    float4 clip = float4(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f, depth, 1.0f);
    float4 worldH = mul(invViewProj, clip);
    float3 worldPos = worldH.xyz / max(abs(worldH.w), 1e-6f);

    float3 localPos = mul(invWorldMatrix, float4(worldPos, 1.0f)).xyz;
    if (any(abs(localPos) > 0.5f))
        discard;

    float2 decalUV = float2(localPos.x + 0.5f, 0.5f - localPos.z);

    // Angle fade against surface normal (prefer oct-encoded scene normal if valid, else screen-space derivative)
    float3 geoNormal = normalize(cross(ddx(worldPos), ddy(worldPos)) + float3(0.0f, 1e-6f, 0.0f));
    float2 octSample = g_SceneNormals.SampleLevel(g_LinearSampler, uv, 0.0f);
    float3 surfaceNormal = (dot(octSample, octSample) > 1e-5f) ? DecodeOctNormal(octSample) : geoNormal;
    float3 decalAxis = normalize(float3(worldMatrix[0].y, worldMatrix[1].y, worldMatrix[2].y) + float3(0.0f, 1e-6f, 0.0f));
    float angleFactor = smoothstep(params.y, min(params.y + 0.25f, 0.99f), abs(dot(surfaceNormal, decalAxis)));

    // Edge falloff along projection Y axis
    float edgeFade = saturate(1.0f - abs(localPos.y) * 2.0f);
    float alpha = tint.a * params.x * smoothstep(0.0f, 0.15f, edgeFade) * angleFactor;

    float4 albedo = tint;
    if (textureIndices.x > 0u)
    {
        float4 texSample = g_BindlessTextures[NonUniformResourceIndex(textureIndices.x)].Sample(g_LinearSampler, decalUV);
        albedo.rgb *= texSample.rgb;
        alpha *= texSample.a;
    }

    if (alpha <= 0.004f)
        discard;

    return float4(albedo.rgb, saturate(alpha));
}
