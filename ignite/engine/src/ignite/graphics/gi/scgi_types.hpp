// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_SCGI_TYPES_HPP
#define IGN_SCGI_TYPES_HPP

#include "ignite/core/base.hpp"
#include "ignite/core/types.hpp"
#include "ignite/math/aabb.hpp"

#include <glm/glm.hpp>
#include <cstdint>
#include <limits>
#include <vector>

namespace ignite
{
    class Texture;

    constexpr uint32_t kSCGIInvalidIndex = std::numeric_limits<uint32_t>::max();
    constexpr uint32_t kSCGICardInstanceFlagStatic = 1u << 0;
    constexpr uint32_t kSCGICardInstanceFlagMovable = 1u << 1;
    constexpr uint32_t kSCGICardInstanceFlagEmissive = 1u << 2;
    constexpr uint32_t kSCGICardInstanceFlagTwoSided = 1u << 3;

    constexpr uint32_t kSCGICardFlagTerrain = 1u << 0;
    constexpr uint32_t kSCGICardFlagDirty = 1u << 1;

    constexpr uint32_t kSCGISpatialGridX = 32u;
    constexpr uint32_t kSCGISpatialGridY = 16u;
    constexpr uint32_t kSCGISpatialGridZ = 32u;
    constexpr uint32_t kSCGISpatialCellCount = kSCGISpatialGridX * kSCGISpatialGridY * kSCGISpatialGridZ;
    constexpr float kSCGISpatialWorldExtent = 144.0f;

    constexpr uint32_t kSCGIMaxCascades = 4u;
    constexpr uint32_t kSCGICascadeCount = 3u;
    constexpr uint32_t kSCGICascadeDim = 128u;

    // 4-byte tail chunk magic for native .mesh assets ("MSCG")
    constexpr uint32_t kMeshSCGIMagic = 0x4743534Du;
    constexpr uint32_t kMeshSCGIVersion = 1u;

    // Offline per-mesh card OBB in mesh-local space (64 bytes, matches binary format).
    struct alignas(16) MeshCardLocalDesc
    {
        glm::vec3 localCenter{ 0.0f };
        float extentZ = 0.0f;
        glm::vec3 localAxisX{ 1.0f, 0.0f, 0.0f };
        float extentX = 0.0f;
        glm::vec3 localAxisY{ 0.0f, 1.0f, 0.0f };
        float extentY = 0.0f;
        glm::vec3 localAxisZ{ 0.0f, 0.0f, 1.0f };
        uint32_t directionMask = 0u;
    };
    static_assert(sizeof(MeshCardLocalDesc) == 64, "MeshCardLocalDesc must be 64 bytes");

    // Offline per-mesh signed distance field header (32 bytes, matches binary format).
    struct alignas(16) MeshSDFHeader
    {
        glm::vec3 localBoundsMin{ 0.0f };
        float maxDistance = 1.0f;
        glm::vec3 localBoundsMax{ 0.0f };
        uint32_t resolution = 0u;
    };
    static_assert(sizeof(MeshSDFHeader) == 32, "MeshSDFHeader must be 32 bytes");

    struct MeshSDFData
    {
        MeshSDFHeader header{};
        std::vector<int8_t> voxels; // R8_SNORM cubic volume: resolution^3
        Ref<Texture> gpuTexture;    // Lazy TEXTURE_3D R8_SNORM upload registered in BindlessSystem

        bool IsValid() const
        {
            const uint64_t expected = static_cast<uint64_t>(header.resolution) * header.resolution * header.resolution;
            return header.resolution > 0u && expected > 0u && voxels.size() == expected && header.maxDistance > 1e-6f;
        }
    };

    // Runtime GPU scene instance (192 bytes, matches HLSL GPUSceneInstance).
    struct alignas(16) GPUSceneInstance
    {
        glm::mat4 worldMatrix{ 1.0f };
        glm::mat4 invWorldMatrix{ 1.0f };
        glm::vec3 worldBoundsMin{ 0.0f };
        uint32_t meshCardOffset = 0u;
        glm::vec3 worldBoundsMax{ 0.0f };
        uint32_t meshCardCount = 0u;
        glm::vec3 sdfBoundsMin{ 0.0f };
        uint32_t sdfTextureIndex = kSCGIInvalidIndex;
        glm::vec3 sdfBoundsMax{ 0.0f };
        float sdfMaxDistance = 1.0f;
        float worldScaleMin = 1.0f;
        uint32_t entityId = 0u;
        uint32_t instanceFlags = 0u;
        uint32_t _pad0 = 0u;
    };
    static_assert(sizeof(GPUSceneInstance) == 208, "GPUSceneInstance must match HLSL layout (208 bytes)");

    // Runtime GPU surface cache card (96 bytes, matches HLSL GPUCardDesc).
    struct alignas(16) GPUCardDesc
    {
        glm::vec3 worldCenter{ 0.0f };
        float extentZ = 0.0f;
        glm::vec3 axisX{ 1.0f, 0.0f, 0.0f };
        float extentX = 0.0f;
        glm::vec3 axisY{ 0.0f, 1.0f, 0.0f };
        float extentY = 0.0f;
        glm::vec3 axisZ{ 0.0f, 0.0f, 1.0f };
        uint32_t atlasPagePacked = 0u; // bit31=resident, [30:28]=tier(0:32,1:64,2:128), [27:14]=tileY, [13:0]=tileX
        glm::vec2 atlasUVMin{ 0.0f };
        glm::vec2 atlasUVSize{ 0.0f };
        uint32_t instanceIndex = kSCGIInvalidIndex;
        uint32_t flags = 0u;
        uint32_t _pad0 = 0u;
        uint32_t _pad1 = 0u;
    };
    static_assert(sizeof(GPUCardDesc) == 96, "GPUCardDesc must match HLSL layout (96 bytes)");

    // Coarse 3D spatial grid cell referencing compacted instance index list (8 bytes).
    struct GPUSpatialCell
    {
        uint32_t instanceOffset = 0u;
        uint32_t instanceCount = 0u;
    };
    static_assert(sizeof(GPUSpatialCell) == 8, "GPUSpatialCell must match HLSL layout (8 bytes)");

    // Active terrain heightfield SDF & top-down surface card descriptor (48 bytes).
    struct alignas(16) GPUTerrainSDFDesc
    {
        glm::vec3 worldOrigin{ 0.0f };
        float worldSize = 0.0f;
        float maxHeight = 0.0f;
        uint32_t heightmapTexIndex = kSCGIInvalidIndex;
        uint32_t terrainCardIndex = kSCGIInvalidIndex;
        uint32_t valid = 0u;
        uint32_t splat0TexIndex = kSCGIInvalidIndex;
        uint32_t splat1TexIndex = kSCGIInvalidIndex;
        uint32_t _pad0 = 0u;
        uint32_t _pad1 = 0u;
    };
    static_assert(sizeof(GPUTerrainSDFDesc) == 48, "GPUTerrainSDFDesc must match HLSL layout (48 bytes)");

    // Compact per-probe header for screen probe temporal reprojection (32 bytes).
    struct alignas(16) ScreenProbeHeader
    {
        glm::vec3 worldPos{ 0.0f };
        float linearDepth = 0.0f;
        glm::vec2 octWorldNormal{ 0.5f };
        uint32_t pixelCoordPacked = 0u;
        uint32_t valid = 0u;
    };
    static_assert(sizeof(ScreenProbeHeader) == 32, "ScreenProbeHeader must match HLSL layout (32 bytes)");

    // 8x8 tile work item for Surface Cache direct/radiosity/combine compute passes (32 bytes).
    struct alignas(16) SurfaceCacheBlockItem
    {
        uint32_t cardIndex = 0u;
        uint32_t tileX = 0u;
        uint32_t tileY = 0u;
        uint32_t tileSize = 32u;
        uint32_t localOffsetX = 0u;
        uint32_t localOffsetY = 0u;
        uint32_t flags = 0u; // bit0 = newlyCaptured (reset radiosity history)
        uint32_t _pad0 = 0u;
    };
    static_assert(sizeof(SurfaceCacheBlockItem) == 32, "SurfaceCacheBlockItem must match HLSL layout (32 bytes)");

    // Cosine-convolved / PI L2 SH per screen probe for temporal reprojection (160 bytes).
    struct alignas(16) ScreenProbeSH
    {
        glm::vec4 coeff[9]{};   // Matching sh.hlsli ordering & / PI convention
        glm::vec4 meta{ 0.0f }; // x = temporal sample count, y = valid (0/1), zw = unused
    };
    static_assert(sizeof(ScreenProbeSH) == 160, "ScreenProbeSH must match HLSL layout (160 bytes)");

    // Packed helper for GPUCardDesc::atlasPagePacked
    inline uint32_t PackAtlasPage(bool resident, uint32_t sizeTier, uint32_t tileX, uint32_t tileY)
    {
        if (!resident)
            return 0u;
        return (1u << 31)
            | ((sizeTier & 0x7u) << 28)
            | ((tileY & 0x3FFFu) << 14)
            | (tileX & 0x3FFFu);
    }

    inline bool UnpackAtlasPage(uint32_t packed, uint32_t &outTier, uint32_t &outTileX, uint32_t &outTileY)
    {
        if ((packed & (1u << 31)) == 0u)
            return false;
        outTier = (packed >> 28) & 0x7u;
        outTileY = (packed >> 14) & 0x3FFFu;
        outTileX = packed & 0x3FFFu;
        return true;
    }

    inline uint32_t TileSizeToTier(uint32_t tileSize)
    {
        if (tileSize <= 32u) return 0u;
        if (tileSize <= 64u) return 1u;
        return 2u;
    }

    inline uint32_t TierToTileSize(uint32_t tier)
    {
        return (tier == 0u) ? 32u : (tier == 1u ? 64u : 128u);
    }

    inline bool IsSCGIDebugRenderMode(int renderMode)
    {
        return renderMode >= 13 && renderMode <= 17;
    }

    inline bool IsAABBValid(const AABB &box)
    {
        return box.min.x <= box.max.x && box.min.y <= box.max.y && box.min.z <= box.max.z
            && (box.max.x > box.min.x || box.max.y > box.min.y || box.max.z > box.min.z);
    }

    // =====================================================================
    // 5D World-Space Patch Surface Cache GI (Unity URP SCGI Architecture)
    // =====================================================================
    constexpr uint32_t kSCGIHashCapacity = 131072u;      // 128K hash slots (direct-indexed)
    constexpr uint32_t kSCGIMaxPatches = kSCGIHashCapacity; // patchIdx == slotIdx (zero freeStack race)
    constexpr uint32_t kSCGINumCascades = 4u;            // 4 nested camera-centered cascades
    constexpr uint32_t kSCGIMaxLightPool = 8192u;        // RIS local-light hit pool capacity
    constexpr uint32_t kSCGIMaxEmissiveTris = 4096u;     // Explicit MIS emissive triangle cap
    constexpr uint32_t kSCGIMaxPatchInstances = 2048u;   // TLAS / HLBVH instance cap (power of 2)

    constexpr uint32_t kSCGIMatFlagDoubleSided = 1u << 0;
    constexpr uint32_t kSCGIMatFlagAlphaCutout = 1u << 1;
    constexpr uint32_t kSCGIMatFlagEmissive = 1u << 2;

    // Compact vertex format for bindless ray-hit attribute interpolation (32 bytes).
    struct alignas(16) SCGIVertex
    {
        glm::vec3 pos{ 0.0f };
        float u = 0.0f;
        glm::vec3 normal{ 0.0f, 1.0f, 0.0f };
        float v = 0.0f;
    };
    static_assert(sizeof(SCGIVertex) == 32, "SCGIVertex must be 32 bytes");

    // Per-instance metadata shared by RayQuery and Compute HLBVH backends (192 bytes).
    struct alignas(16) SCGIMeshInstanceGPU
    {
        glm::mat4 worldMatrix{ 1.0f };
        glm::mat4 invWorldMatrix{ 1.0f };
        glm::vec4 baseColorFactor{ 1.0f };
        glm::vec4 emissiveAndLum{ 0.0f }; // rgb = linear emissive, w = emissionLuminance
        uint32_t vertexOffset = 0u;
        uint32_t indexOffset = 0u;
        uint32_t blasNodeOffset = 0u;
        uint32_t blasTriOffset = 0u;
        int32_t albedoTexIndex = -1;
        int32_t emissiveTexIndex = -1;
        uint32_t materialFlags = 0u;
        uint32_t entityId = 0u;
    };
    static_assert(sizeof(SCGIMeshInstanceGPU) == 192, "SCGIMeshInstanceGPU must be 192 bytes");

    // Compact SAH BLAS node (32 bytes).
    // Leaf if triCount > 0 (triangle indices in [leftFirst, leftFirst + triCount)).
    // Internal if triCount == 0 (children are leftFirst and leftFirst + 1).
    struct alignas(16) SCGIBVHNode
    {
        glm::vec3 boundsMin{ 0.0f };
        uint32_t leftFirst = 0u;
        glm::vec3 boundsMax{ 0.0f };
        uint32_t triCount = 0u;
    };
    static_assert(sizeof(SCGIBVHNode) == 32, "SCGIBVHNode must be 32 bytes");

    // GPU HLBVH TLAS node (48 bytes).
    struct alignas(16) SCGITLASNode
    {
        glm::vec3 boundsMin{ 0.0f };
        int32_t leftChild = -1;
        glm::vec3 boundsMax{ 0.0f };
        int32_t rightChild = -1;
        int32_t parent = -1;
        uint32_t isLeaf = 0u;
        uint32_t instanceIndex = 0u;
        uint32_t _pad = 0u;
    };
    static_assert(sizeof(SCGITLASNode) == 48, "SCGITLASNode must be 48 bytes");

    // Instance world-space AABB input for GPU Compute HLBVH TLAS builder (32 bytes).
    struct alignas(16) SCGIInstanceAABB
    {
        glm::vec3 boundsMin{ 0.0f };
        uint32_t instanceIndex = 0u;
        glm::vec3 boundsMax{ 0.0f };
        uint32_t _pad = 0u;
    };
    static_assert(sizeof(SCGIInstanceAABB) == 32, "SCGIInstanceAABB must be 32 bytes");

    // World-space emissive triangle with normalized CDF/PDF for explicit MIS sampling (64 bytes).
    struct alignas(16) SCGIEmissiveTriGPU
    {
        glm::vec3 v0{ 0.0f };
        float area = 0.0f;
        glm::vec3 v1{ 0.0f };
        float cdf = 0.0f;
        glm::vec3 v2{ 0.0f };
        float pdf = 0.0f;
        glm::vec3 radiance{ 0.0f };
        uint32_t instanceIndex = 0u;
    };
    static_assert(sizeof(SCGIEmissiveTriGPU) == 64, "SCGIEmissiveTriGPU must be 64 bytes");

    // Lit surface point generated by Light-to-Scene pass for RIS reconnection (48 bytes).
    struct alignas(16) SCGILightHitPoint
    {
        glm::vec3 worldPos{ 0.0f };
        float pdf = 1.0f;
        glm::vec3 worldNormal{ 0.0f, 1.0f, 0.0f };
        uint32_t lightType = 0u; // 0 = point, 1 = spot
        glm::vec3 radiance{ 0.0f };
        float valid = 0.0f;
    };
    static_assert(sizeof(SCGILightHitPoint) == 48, "SCGILightHitPoint must be 48 bytes");

    // Open-addressing hash slot for 5D patch lookup (16 bytes).
    // keyLo == 0 -> empty; keyLo == 0xFFFFFFFF -> tombstone.
    struct alignas(16) SCGIPatchHashSlot
    {
        uint32_t keyLo = 0u;
        uint32_t keyHi = 0u;
        uint32_t patchIndex = 0u;
        uint32_t _pad = 0u;
    };
    static_assert(sizeof(SCGIPatchHashSlot) == 16, "SCGIPatchHashSlot must be 16 bytes");

    // Active 5D world-space patch metadata (32 bytes).
    struct alignas(16) SCGIPatchMeta
    {
        glm::vec3 worldPos{ 0.0f };
        uint32_t lastFrameSeen = 0u;
        glm::vec3 worldNormal{ 0.0f, 1.0f, 0.0f };
        uint32_t sampleCount = 0u;
    };
    static_assert(sizeof(SCGIPatchMeta) == 32, "SCGIPatchMeta must be 32 bytes");

    // L1 SH irradiance coefficients stored per patch (64 bytes, mirrors sh.hlsli L1).
    struct alignas(16) SCGIPatchSHL1
    {
        glm::vec4 cR{ 0.0f };   // Y00, Y1-1(y), Y10(z), Y11(x)
        glm::vec4 cG{ 0.0f };
        glm::vec4 cB{ 0.0f };
        glm::vec4 meta{ 0.0f }; // x = variance, y = valid (0/1), z = sampleCount, w = cascade
    };
    static_assert(sizeof(SCGIPatchSHL1) == 64, "SCGIPatchSHL1 must be 64 bytes");

    // CPU mirror of scgi_hash.hlsli helpers (for deterministic unit testing).
    inline uint32_t SelectSCGICascadeCPU(const glm::vec3 &worldPos, const glm::vec3 &cameraPos, float baseHalfExtent, uint32_t activeCascades = kSCGINumCascades)
    {
        const glm::vec3 d = glm::abs(worldPos - cameraPos);
        const float maxDist = glm::max(d.x, glm::max(d.y, d.z));
        const float safeHalf = glm::max(baseHalfExtent, 1.0f);
        if (maxDist <= safeHalf)
            return 0u;
        const float ratio = maxDist / safeHalf;
        const uint32_t c = static_cast<uint32_t>(std::ceil(std::log2(ratio)));
        const uint32_t maxIdx = (activeCascades > 0u) ? (activeCascades - 1u) : 0u;
        return glm::min(c, maxIdx);
    }

    inline uint32_t QuantizeNormal14CPU(const glm::vec3 &nIn)
    {
        const float lenSq = glm::dot(nIn, nIn);
        const glm::vec3 n = (lenSq > 1e-8f) ? (nIn * glm::inversesqrt(lenSq)) : glm::vec3(0.0f, 1.0f, 0.0f);
        const glm::vec3 a = glm::abs(n);
        const float maxAxis = glm::max(a.x, glm::max(a.y, a.z));
        const float minAxis = glm::min(a.x, glm::min(a.y, a.z));
        // If dominant axis is strong enough, snap to 6 cardinal bins [0..5]; else 8 octant diagonals [6..13].
        if (maxAxis > 0.78f || (maxAxis - minAxis) > 0.45f)
        {
            if (a.x >= a.y && a.x >= a.z) return (n.x >= 0.0f) ? 0u : 1u;
            if (a.y >= a.x && a.y >= a.z) return (n.y >= 0.0f) ? 2u : 3u;
            return (n.z >= 0.0f) ? 4u : 5u;
        }
        const uint32_t sx = (n.x >= 0.0f) ? 1u : 0u;
        const uint32_t sy = (n.y >= 0.0f) ? 2u : 0u;
        const uint32_t sz = (n.z >= 0.0f) ? 4u : 0u;
        return 6u + (sx | sy | sz);
    }

    // Packs (cellXYZ, cascade, normalBin) into a single atomic 32-bit key in outKeyLo (outKeyHi = 0).
    // Guarantees keyLo != 0 (empty) and keyLo != 0xFFFFFFFF (tombstone): bits 28..31 are in [1..14].
    inline void PackSCGIPatchKeyCPU(
        const glm::vec3 &worldPos,
        const glm::vec3 &worldNormal,
        const glm::vec3 &cameraPos,
        float baseHalfExtent,
        float baseCellSize,
        uint32_t activeCascades,
        uint32_t &outKeyLo,
        uint32_t &outKeyHi,
        uint32_t &outCascade,
        uint32_t &outNormalBin)
    {
        const float lenSq = glm::dot(worldNormal, worldNormal);
        const glm::vec3 n = (lenSq > 1e-8f) ? (worldNormal * glm::inversesqrt(lenSq)) : glm::vec3(0.0f, 1.0f, 0.0f);
        outCascade = SelectSCGICascadeCPU(worldPos, cameraPos, baseHalfExtent, activeCascades);
        outNormalBin = QuantizeNormal14CPU(n);
        const float cellSize = glm::max(baseCellSize, 0.05f) * static_cast<float>(1u << outCascade);

        // Nudge slightly along surface normal so axis-aligned planes on exact cell boundaries don't Z-fight cells.
        const glm::vec3 biasedPos = worldPos + n * (cellSize * 0.02f);
        const int32_t cx = static_cast<int32_t>(std::floor(biasedPos.x / cellSize));
        const int32_t cy = static_cast<int32_t>(std::floor(biasedPos.y / cellSize));
        const int32_t cz = static_cast<int32_t>(std::floor(biasedPos.z / cellSize));

        // 32-bit packed key:
        //   [0..8]   = cx (9 bits)
        //   [9..16]  = cy (8 bits)
        //   [17..25] = cz (9 bits)
        //   [26..27] = cascade (2 bits)
        //   [28..31] = (normalBin + 1) in [1..14] (4 bits; avoids 0 empty and 0xF tombstone sentinel)
        outKeyLo = (static_cast<uint32_t>(cx) & 0x1FFu)
            | ((static_cast<uint32_t>(cy) & 0xFFu) << 9u)
            | ((static_cast<uint32_t>(cz) & 0x1FFu) << 17u)
            | ((outCascade & 0x3u) << 26u)
            | (((outNormalBin + 1u) & 0xFu) << 28u);
        outKeyHi = 0u;
    }
}

#endif
