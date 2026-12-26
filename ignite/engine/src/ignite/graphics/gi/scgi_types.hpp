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
}

#endif
