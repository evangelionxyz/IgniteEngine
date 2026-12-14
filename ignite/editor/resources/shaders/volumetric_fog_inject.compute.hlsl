// Copyright (c) 2026 Evangelion Manuhutu
// Froxel Volumetric Fog — Media & Directional Light Shaft Injection Compute Shader

RWTexture3D<float4> g_FroxelMedia : register(u0);
Texture3D<float4> g_PrevFroxelMedia : register(t0);
Texture2DArray<float> g_ShadowCascades : register(t1);
SamplerState g_LinearSampler : register(s0);

cbuffer VolumetricFogParams : register(b0)
{
    float4x4 invViewProj;
    float4x4 prevViewProj;
    float4 cameraPosMaxDist;
    float4 sunDirIntensity;
    float4 sunColorShafts;
    float4 fogAlbedoDensity;
    float4 mediaParams;     // x=scattering, y=absorption, z=anisotropy, w=heightFalloff
    float4 gridAndTemporal; // xyz=dims, w=temporalBlend
    float4 depthParams;     // x=nearZ, y=maxDist, z=heightOffset, w=frameIndex
};

cbuffer ShadowCascadeParams : register(b1)
{
    float4x4 lightViewProj[4];
    float4 cascadeSplits;
};

float HenyeyGreenstein(float cosTheta, float g)
{
    float g2 = g * g;
    float denom = max(1e-4f, 1.0f + g2 - 2.0f * g * cosTheta);
    return (1.0f - g2) / (4.0f * 3.14159265f * pow(denom, 1.5f));
}

float SampleSunVisibility(float3 worldPos, float linearDepth)
{
    if (cascadeSplits.x <= 0.0f)
        return 1.0f;

    int cascade = 3;
    if (linearDepth < cascadeSplits.x) cascade = 0;
    else if (linearDepth < cascadeSplits.y) cascade = 1;
    else if (linearDepth < cascadeSplits.z) cascade = 2;

    float4 lsPos = mul(lightViewProj[cascade], float4(worldPos, 1.0f));
    float3 proj = lsPos.xyz / max(abs(lsPos.w), 1e-6f);
    float2 uv = float2(proj.x * 0.5f + 0.5f, 0.5f - proj.y * 0.5f);
    if (any(uv < 0.0f) || any(uv > 1.0f) || proj.z < 0.0f || proj.z > 1.0f)
        return 1.0f;

    float shadowDepth = g_ShadowCascades.SampleLevel(g_LinearSampler, float3(uv, (float)cascade), 0.0f);
    return (proj.z - 0.0025f <= shadowDepth) ? 1.0f : 0.0f;
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    uint3 dims = (uint3)gridAndTemporal.xyz;
    if (id.x >= dims.x || id.y >= dims.y || id.z >= dims.z)
        return;

    float2 uv = (float2(id.xy) + 0.5f) / float2(dims.xy);
    float sliceT = ((float)id.z + 0.5f) / (float)dims.z;
    float nearZ = max(depthParams.x, 0.05f);
    float maxDist = max(depthParams.y, nearZ + 1.0f);
    float linearDepth = nearZ * pow(maxDist / nearZ, sliceT);

    // Reconstruct world position along camera ray
    float4 ndcFar = float4(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f, 1.0f, 1.0f);
    float4 worldFarH = mul(invViewProj, ndcFar);
    float3 worldFar = worldFarH.xyz / max(abs(worldFarH.w), 1e-6f);
    float3 rayDir = normalize(worldFar - cameraPosMaxDist.xyz);
    float3 worldPos = cameraPosMaxDist.xyz + rayDir * linearDepth;

    // Height-exponential participating media density
    float heightDelta = max(0.0f, worldPos.y - depthParams.z);
    float density = fogAlbedoDensity.w * exp(-heightDelta * mediaParams.w);
    float sigmaS = density * mediaParams.x;
    float sigmaE = density * (mediaParams.x + mediaParams.y);

    // Directional sun scattering with CSM shadow light shafts
    float3 toSun = normalize(sunDirIntensity.xyz);
    float cosTheta = dot(rayDir, toSun);
    float phase = HenyeyGreenstein(cosTheta, mediaParams.z);
    float sunVis = SampleSunVisibility(worldPos, linearDepth);

    float3 inscattered = fogAlbedoDensity.rgb * sunColorShafts.rgb * min(sunDirIntensity.w, 3.0f) * sunColorShafts.w * phase * 0.10f * sunVis * sigmaS;
    // Subtle ambient sky fill
    inscattered += fogAlbedoDensity.rgb * 0.03f * sigmaS;

    float4 currentValue = float4(inscattered, sigmaE);

    // Temporal reprojection blend to suppress froxel aliasing
    float blend = gridAndTemporal.w;
    if (blend > 0.01f)
    {
        float4 prevClip = mul(prevViewProj, float4(worldPos, 1.0f));
        if (prevClip.w > 0.001f)
        {
            float3 prevNDC = prevClip.xyz / prevClip.w;
            float2 prevUV = float2(prevNDC.x * 0.5f + 0.5f, 0.5f - prevNDC.y * 0.5f);
            float prevZ = saturate(log(max(linearDepth, nearZ) / nearZ) / log(maxDist / nearZ));
            if (all(prevUV >= 0.0f) && all(prevUV <= 1.0f))
            {
                float4 prevVal = g_PrevFroxelMedia.SampleLevel(g_LinearSampler, float3(prevUV, prevZ), 0.0f);
                currentValue = lerp(currentValue, prevVal, blend);
            }
        }
    }

    g_FroxelMedia[id] = currentValue;
}
