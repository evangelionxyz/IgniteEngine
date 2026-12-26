// Copyright (c) 2026 Evangelion Manuhutu
// Screen Probe GI Stage 2: Hybrid upper-hemisphere octahedral ray trace.
//   Stage A: Shared Min-Z Hi-Z pyramid (with rewind-before-mip-descent) -> prevSceneColor
//   Stage B: Global SDF sphere trace -> Surface Cache FinalRadiance -> Sky fallback

#include "include/surface_cache.hlsli"

cbuffer ProbeTraceCB : register(b0, space0)
{
    float4x4          g_Projection;
    float4x4          g_ProjInv;
    float4x4          g_ViewInv;
    float4x4          g_PrevViewProj;
    GlobalSDFParams   g_SDF;
    GPUTerrainSDFDesc g_Terrain;
    float4            g_SkySH[9];
    int4              g_SkyParams;    // x=skyCubeIdx, y=skyMipCount, z=enableIBL, w=prevSceneColorValid
    uint4             g_GridAndOct;   // x=gridW, y=gridH, z=octW, w=octH
    uint4             g_ResAndSteps;  // x=fullW, y=fullH, z=hizSteps, w=sdfSteps
    uint4             g_HiZAndFrame;  // x=hizW, y=hizH, z=maxHiZMip, w=frameIndex
    uint4             g_AtlasIndices; // x=finalRadIdx, y=depthAtlasIdx, z=0, w=0
    float4            g_CameraPlanes; // x=near, y=far
};

StructuredBuffer<ScreenProbeHeader> g_ProbeHeaders : register(t0, space0);
StructuredBuffer<GPUSceneInstance>  g_Instances    : register(t1, space0);
StructuredBuffer<GPUCardDesc>       g_Cards        : register(t2, space0);
StructuredBuffer<GPUSpatialCell>    g_SpatialCells : register(t3, space0);
StructuredBuffer<uint>              g_CellIndices  : register(t4, space0);
Texture2D<float>                    t_MinZHiZ      : register(t5, space0);
Texture2D<float4>                   t_PrevColor    : register(t6, space0);

#ifdef TARGET_VULKAN
    #ifdef IGN_HAS_EXT_STORAGE_FORMATS
        [[vk::image_format("r11f_g11f_b10f")]]
    #else
        [[vk::image_format("rgba16f")]]
    #endif
#endif
RWTexture2D<float4> u_ProbeRadiance : register(u0, space0);

SamplerState s_LinearClamp : register(s0, space0);
SamplerState s_LinearWrap  : register(s1, space0);

float3 ReconstructViewPos(float2 uv, float deviceDepth)
{
    float4 clip = float4(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f, deviceDepth, 1.0f);
    float4 view = mul(g_ProjInv, clip);
    return view.xyz / max(abs(view.w), 1e-5f);
}

float3 ProjectViewToScreen(float3 posVS)
{
    float4 clip = mul(g_Projection, float4(posVS, 1.0f));
    float invW = 1.0f / max(abs(clip.w), 1e-5f);
    float3 ndc = clip.xyz * invW;
    return float3(ndc.x * 0.5f + 0.5f, 0.5f - ndc.y * 0.5f, ndc.z);
}

float DeviceDepthToLinearZ(float deviceDepth)
{
    float4 view = mul(g_ProjInv, float4(0.0f, 0.0f, deviceDepth, 1.0f));
    return abs(view.z / max(abs(view.w), 1e-5f));
}

bool TraceMinZHiZ(float3 worldOrigin, float3 worldDir, float startLinearZ, uint maxSteps, out float3 outRadiance)
{
    outRadiance = float3(0.0f, 0.0f, 0.0f);
    if (g_SkyParams.w == 0 || maxSteps == 0u)
    {
        return false;
    }

    float nearPlane = max(g_CameraPlanes.x, 0.05f);
    // Transform origin and direction into camera view space using inverse of orthonormal viewInv
    float3x3 viewRot = transpose((float3x3)g_ViewInv);
    float3 camPos = g_ViewInv._m03_m13_m23;
    float3 startVS = mul(viewRot, worldOrigin - camPos);
    float3 dirVS = normalize(mul(viewRot, worldDir));

    float maxDist = min(18.0f, g_CameraPlanes.y * 0.25f);
    if (dirVS.z > 1e-4f)
    {
        float distToNear = (-nearPlane * 1.05f - startVS.z) / dirVS.z;
        if (distToNear <= 0.1f)
            return false;
        maxDist = min(maxDist, distToNear);
    }

    float3 startSS = ProjectViewToScreen(startVS);
    float3 endSS = ProjectViewToScreen(startVS + dirVS * maxDist);
    float3 rayDirSS = endSS - startSS;

    float2 hizSize = float2(max(g_HiZAndFrame.x, 1u), max(g_HiZAndFrame.y, 1u));
    float pixelLen = length(rayDirSS.xy * hizSize);
    if (pixelLen < 2.0f)
    {
        return false;
    }

    float3 stepSS = rayDirSS / pixelLen;
    int maxTraceMip = min(int(g_HiZAndFrame.z), 3);
    int mip = 0;
    float t = 2.0f;
    float tPrev = t;
    float maxT = min(pixelLen, 160.0f);

    [loop]
    for (uint iter = 0u; iter < maxSteps; ++iter)
    {
        if (t > maxT)
            break;

        float3 currSS = startSS + stepSS * t;
        if (currSS.x < 0.0f || currSS.x >= 1.0f || currSS.y < 0.0f || currSS.y >= 1.0f || currSS.z <= 0.0f || currSS.z >= 1.0f)
            break;

        int2 mipDims = max(int2(g_HiZAndFrame.xy) >> mip, int2(1, 1));
        int2 cell = clamp(int2(currSS.xy * float2(mipDims)), int2(0, 0), mipDims - 1);
        float hizDepth = t_MinZHiZ.Load(int3(cell, mip)).r;

        if (currSS.z >= hizDepth)
        {
            if (mip == 0)
            {
                float rayLinearZ = DeviceDepthToLinearZ(currSS.z);
                float surfLinearZ = DeviceDepthToLinearZ(hizDepth);
                float thickness = max(0.12f, surfLinearZ * 0.05f);
                float diff = rayLinearZ - surfLinearZ;
                if (diff >= 0.0f && diff <= thickness && hizDepth < 0.99999f)
                {
                    float3 hitVS = ReconstructViewPos(currSS.xy, hizDepth);
                    float3 hitWS = mul(g_ViewInv, float4(hitVS, 1.0f)).xyz;
                    float4 prevClip = mul(g_PrevViewProj, float4(hitWS, 1.0f));
                    if (prevClip.w > 1e-4f)
                    {
                        float2 prevNDC = prevClip.xy / prevClip.w;
                        float2 prevUV = float2(prevNDC.x * 0.5f + 0.5f, 0.5f - prevNDC.y * 0.5f);
                        if (all(prevUV >= 0.01f) && all(prevUV <= 0.99f))
                        {
                            float3 prevRad = max(t_PrevColor.SampleLevel(s_LinearClamp, prevUV, 0.0f).rgb, float3(0.0f, 0.0f, 0.0f));
                            if (all(isfinite(prevRad)))
                            {
                                outRadiance = min(prevRad, float3(16.0f, 16.0f, 16.0f));
                                return true;
                            }
                        }
                    }
                    return false;
                }
                tPrev = t;
                t += 1.0f;
            }
            else
            {
                // Mandatory rewind-before-mip-descent rule (matches SSR)
                t = tPrev;
                mip = max(mip - 1, 0);
                t += float(1 << mip);
            }
        }
        else
        {
            tPrev = t;
            t += float(1 << mip);
            mip = min(mip + 1, maxTraceMip);
        }
    }
    return false;
}

[numthreads(8, 8, 1)]
void main(uint3 DTid : SV_DispatchThreadID)
{
    uint octW = g_GridAndOct.z;
    uint octH = g_GridAndOct.w;
    uint atlasW = g_GridAndOct.x * octW;
    uint atlasH = g_GridAndOct.y * octH;
    if (DTid.x >= atlasW || DTid.y >= atlasH)
    {
        return;
    }

    uint2 probeCoord = uint2(DTid.x / octW, DTid.y / octH);
    uint2 octCoord = uint2(DTid.x % octW, DTid.y % octH);
    uint probeIdx = probeCoord.y * g_GridAndOct.x + probeCoord.x;

    ScreenProbeHeader hdr = g_ProbeHeaders[probeIdx];
    if (hdr.valid == 0u)
    {
        u_ProbeRadiance[DTid.xy] = float4(0.0f, 0.0f, 0.0f, 0.0f);
        return;
    }

    float3 N = OctDecode(hdr.octWorldNormal);
    float3 T, B;
    SCGIBuildOrthonormalBasis(N, T, B);

    float2 subJitter = SCGIR2Sequence(g_HiZAndFrame.w, DTid.xy) - 0.5f;
    float2 octUV = (float2(octCoord) + 0.5f + subJitter * 0.35f) / float2(max(octW, 1u), max(octH, 1u));
    octUV = saturate(octUV);

    float jacobian = 1.0f;
    float3 localDir = HemiOctDecode(octUV, jacobian);
    float3 worldDir = normalize(T * localDir.x + B * localDir.y + N * localDir.z);

    float voxelSize0 = max(g_SDF.cascadeOriginAndVoxelSize[0].w, 0.1f);
    float3 hizOrigin = hdr.worldPos + N * 0.03f;
    float sdfBias = max(voxelSize0 * 0.85f, 0.08f);
    float3 sdfOrigin = hdr.worldPos + N * sdfBias;

    // Stage A: Screen-Space Min-Z Hi-Z ray trace -> prevSceneColor
    float3 radiance = float3(0.0f, 0.0f, 0.0f);
    bool gotHit = TraceMinZHiZ(hizOrigin, worldDir, hdr.linearDepth, g_ResAndSteps.z, radiance);

    // Stage B: Global SDF + Surface Cache fallback
    if (!gotHit)
    {
        WorldRayHit hit = TraceWorldRay(sdfOrigin, worldDir, sdfBias * 0.5f, 80.0f, g_ResAndSteps.w, g_SDF, s_LinearWrap);
        if (hit.hit)
        {
            bool foundCard = false;
            float3 cardRad = SampleSurfaceCacheAtHit(
                hit.position, hit.normal, g_SDF, g_Terrain,
                g_Instances, g_Cards, g_SpatialCells, g_CellIndices,
                g_AtlasIndices.x, g_AtlasIndices.y, s_LinearClamp, foundCard);
            if (foundCard)
            {
                radiance = cardRad;
            }
            else if (g_SkyParams.z != 0)
            {
                radiance = SampleSCGISkyRadiance(hit.normal, g_SkyParams.x, g_SkyParams.y, g_SkySH, s_LinearClamp) * 0.35f;
            }
        }
        else if (g_SkyParams.z != 0)
        {
            radiance = SampleSCGISkyRadiance(worldDir, g_SkyParams.x, g_SkyParams.y, g_SkySH, s_LinearClamp);
        }
    }

    if (!all(isfinite(radiance)))
    {
        radiance = float3(0.0f, 0.0f, 0.0f);
    }
    radiance = min(max(radiance, float3(0.0f, 0.0f, 0.0f)), float3(16.0f, 16.0f, 16.0f));
    u_ProbeRadiance[DTid.xy] = float4(radiance, 1.0f);
}
