// Copyright (c) 2026 Evangelion Manuhutu
// Froxel Volumetric Fog — Front-to-Back Scattering & Transmittance Accumulation Compute Shader

Texture3D<float4> g_FroxelMedia : register(t0);
RWTexture3D<float4> g_FroxelAccumulated : register(u0);

cbuffer VolumetricScatterParams : register(b0)
{
    uint4 gridDimensions; // xyz = (160, 90, 64)
    float nearZ;
    float maxDist;
    float2 _pad;
};

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= gridDimensions.x || id.y >= gridDimensions.y)
        return;

    float3 accumScattering = float3(0.0f, 0.0f, 0.0f);
    float transmittance = 1.0f;
    float safeNear = max(nearZ, 0.05f);
    float safeFar = max(maxDist, safeNear + 1.0f);
    float prevDepth = safeNear;

    for (uint z = 0; z < gridDimensions.z; ++z)
    {
        float sliceT = (float)(z + 1) / (float)gridDimensions.z;
        float currDepth = safeNear * pow(safeFar / safeNear, sliceT);
        float sliceThickness = max(currDepth - prevDepth, 0.001f);
        prevDepth = currDepth;

        float4 media = g_FroxelMedia.Load(int4(id.x, id.y, z, 0));
        float3 S = max(media.rgb, 0.0f);
        float sigmaE = max(media.a, 1e-5f);

        float sliceTrans = exp(-sigmaE * sliceThickness);
        // Energy-conserving analytical slice integration (Frostbite 2015)
        float3 sliceInteg = (S - S * sliceTrans) / sigmaE;
        accumScattering += transmittance * sliceInteg;
        transmittance *= sliceTrans;

        g_FroxelAccumulated[uint3(id.x, id.y, z)] = float4(accumScattering, transmittance);
    }
}
