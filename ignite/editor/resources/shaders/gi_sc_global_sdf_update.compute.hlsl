// Copyright (c) 2026 Evangelion Manuhutu
// Toroidal Global SDF clipmap update compute shader.
// Composites static + movable Mesh SDFs (via GPUSpatialCell) and slope-corrected Terrain heightfield SDF.

#include "include/surface_cache.hlsli"

cbuffer GlobalSDFUpdateCB : register(b0, space0)
{
    GlobalSDFParams    g_SDF;
    GPUTerrainSDFDesc  g_Terrain;
    int3               g_BoxMinVoxel;
    uint               g_CascadeIndex;
    uint3              g_BoxSizeVoxel;
    uint               _padUpdate;
};

StructuredBuffer<GPUSceneInstance> g_Instances    : register(t0, space0);
StructuredBuffer<GPUSpatialCell>   g_SpatialCells : register(t1, space0);
StructuredBuffer<uint>             g_CellIndices  : register(t2, space0);
#ifdef TARGET_VULKAN
    #ifdef IGN_HAS_EXT_STORAGE_FORMATS
        [[vk::image_format("r8snorm")]]
    #else
        [[vk::image_format("r16f")]]
    #endif
#endif
RWTexture3D<float>                 u_CascadeSDF   : register(u0, space0);
SamplerState                       s_LinearClamp  : register(s0, space0);

float SignedBoxDistance(float3 p, float3 bmin, float3 bmax)
{
    float3 center = 0.5f * (bmin + bmax);
    float3 halfExt = 0.5f * (bmax - bmin);
    float3 q = abs(p - center) - halfExt;
    float outside = length(max(q, 0.0f));
    float inside = min(max(q.x, max(q.y, q.z)), 0.0f);
    return outside + inside;
}

float SampleTerrainSignedDist(float3 worldPos)
{
    float2 relXZ = (worldPos.xz - g_Terrain.worldOrigin.xz) / max(g_Terrain.worldSize, 1e-4f);
    if (relXZ.x < 0.0f || relXZ.x > 1.0f || relXZ.y < 0.0f || relXZ.y > 1.0f)
    {
        return 1e5f;
    }

    Texture2D<float4> hm = ResourceDescriptorHeap[SafeBindlessIndex(g_Terrain.heightmapTexIndex)];
    float h = hm.SampleLevel(s_LinearClamp, relXZ, 0.0f).r * g_Terrain.maxHeight + g_Terrain.worldOrigin.y;

    float epsUV = 1.0f / 256.0f;
    float epsW = max(g_Terrain.worldSize * epsUV, 0.1f);
    float hX = hm.SampleLevel(s_LinearClamp, saturate(relXZ + float2(epsUV, 0.0f)), 0.0f).r * g_Terrain.maxHeight + g_Terrain.worldOrigin.y;
    float hZ = hm.SampleLevel(s_LinearClamp, saturate(relXZ + float2(0.0f, epsUV)), 0.0f).r * g_Terrain.maxHeight + g_Terrain.worldOrigin.y;
    float gradX = (hX - h) / epsW;
    float gradZ = (hZ - h) / epsW;
    float slopeNorm = rsqrt(1.0f + gradX * gradX + gradZ * gradZ);
    return (worldPos.y - h) * slopeNorm;
}

[numthreads(4, 4, 4)]
void main(uint3 DTid : SV_DispatchThreadID)
{
    if (DTid.x >= g_BoxSizeVoxel.x || DTid.y >= g_BoxSizeVoxel.y || DTid.z >= g_BoxSizeVoxel.z)
    {
        return;
    }

    int3 worldVoxel = g_BoxMinVoxel + int3(DTid);
    float voxelSize = g_SDF.cascadeOriginAndVoxelSize[g_CascadeIndex].w;
    float maxDist = g_SDF.cascadeExtentAndMaxDist[g_CascadeIndex].y;
    float3 worldPos = (float3(worldVoxel) + 0.5f) * voxelSize;

    // Positive modulo for toroidal wrap inside 128^3 clipmap
    int3 dstTexel = ((worldVoxel % SCGI_CASCADE_DIM) + SCGI_CASCADE_DIM) % SCGI_CASCADE_DIM;

    float minDist = maxDist;

    GPUSpatialCell cell;
    if (LookupSpatialCell(worldPos, g_SDF, g_SpatialCells, cell))
    {
        uint maxCheck = min(cell.instanceCount, 64u);
        [loop]
        for (uint i = 0u; i < maxCheck; ++i)
        {
            uint instIdx = g_CellIndices[cell.instanceOffset + i];
            GPUSceneInstance inst = g_Instances[instIdx];

            // Coarse world-space AABB distance reject
            float approxBoxDist = SignedBoxDistance(worldPos, inst.worldBoundsMin, inst.worldBoundsMax);
            if (approxBoxDist >= minDist)
                continue;

            float3 localPos = mul(inst.invWorldMatrix, float4(worldPos, 1.0f)).xyz;
            float instDist = maxDist;

            if (inst.sdfTextureIndex != SCGI_INVALID_INDEX && inst.sdfTextureIndex > 0u)
            {
                float3 sdfSize = max(inst.sdfBoundsMax - inst.sdfBoundsMin, float3(1e-4f, 1e-4f, 1e-4f));
                float3 clampedLocal = clamp(localPos, inst.sdfBoundsMin, inst.sdfBoundsMax);
                float outsideDist = length(localPos - clampedLocal);
                float3 uvw = (clampedLocal - inst.sdfBoundsMin) / sdfSize;

                Texture3D<float> meshSDF = ResourceDescriptorHeap[SafeBindlessIndex(inst.sdfTextureIndex)];
                float sampledLocal = meshSDF.SampleLevel(s_LinearClamp, uvw, 0.0f) * inst.sdfMaxDistance;
                instDist = (sampledLocal + outsideDist) * max(inst.worldScaleMin, 1e-4f);
            }
            else
            {
                instDist = approxBoxDist;
            }

            minDist = min(minDist, instDist);
        }
    }

    if (g_Terrain.valid != 0u && g_Terrain.heightmapTexIndex != SCGI_INVALID_INDEX)
    {
        minDist = min(minDist, SampleTerrainSignedDist(worldPos));
    }

    u_CascadeSDF[dstTexel] = clamp(minDist / max(maxDist, 1e-4f), -1.0f, 1.0f);
}
