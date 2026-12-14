// Copyright (c) 2026 Evangelion Manuhutu
#pragma once
#ifndef IGN_TERRAIN_HPP
#define IGN_TERRAIN_HPP

#include "ignite/core/base.hpp"
#include "ignite/graphics/brush.hpp"
#include "ignite/graphics/objects/mesh.hpp"
#include "ignite/math/aabb.hpp"
#include "ignite/math/ray.hpp"
#include "ignite/asset/asset.hpp"

#include <array>
#include <vector>
#include <cstdint>
#include <string>

namespace ignite
{
    inline constexpr uint32_t kMaxTerrainLayers = 8;
    inline constexpr uint32_t kMaxTerrainLods = 5;

    struct TerrainBrush
    {
        float radius = 10.0f;
        float strength = 1.0f;
        float fallOff = 0.5f;
        BrushShape shape = BrushShape::Circle;
        BrushMode mode = BrushMode::Raise;
    };

    struct TerrainDirtyRect
    {
        uint32_t minX = 0;
        uint32_t minZ = 0;
        uint32_t maxX = 0;
        uint32_t maxZ = 0;
        bool valid = false;

        void Expand(uint32_t x, uint32_t z)
        {
            if (!valid)
            {
                minX = maxX = x;
                minZ = maxZ = z;
                valid = true;
            }
            else
            {
                minX = std::min(minX, x);
                minZ = std::min(minZ, z);
                maxX = std::max(maxX, x);
                maxZ = std::max(maxZ, z);
            }
        }

        void Expand(uint32_t x0, uint32_t z0, uint32_t x1, uint32_t z1)
        {
            Expand(x0, z0);
            Expand(x1, z1);
        }

        void Reset()
        {
            minX = minZ = maxX = maxZ = 0;
            valid = false;
        }
    };

    struct TerrainLayerRule
    {
        float minSlopeDeg = 0.0f;
        float maxSlopeDeg = 90.0f;
        float slopeBlendDeg = 8.0f;
        float minHeightNorm = 0.0f;
        float maxHeightNorm = 1.0f;
        float heightBlend = 0.05f;
        float noiseBreakup = 0.15f;
        float ruleWeight = 0.0f;
        float priority = 0.0f;
    };

    struct TerrainLayer
    {
        std::string name = "Layer";
        AssetHandle albedoHandle = AssetHandle(0);
        AssetHandle normalHandle = AssetHandle(0);
        AssetHandle ormHandle = AssetHandle(0);
        glm::vec4 tint = glm::vec4(1.0f);
        float uvScale = 10.0f;
        float triplanarThreshold = 0.65f;
        float heightContrast = 0.2f;
        TerrainLayerRule rule;
    };

    enum class FoliageScatterMode : uint32_t
    {
        ProceduralDense = 0,
        SparsePainted = 1
    };

    struct FoliageType
    {
        std::string name = "Grass";
        FoliageScatterMode scatterMode = FoliageScatterMode::ProceduralDense;
        std::array<AssetHandle, 3> meshHandles = { AssetHandle(0), AssetHandle(0), AssetHandle(0) };
        std::array<float, 3> lodDistances = { 25.0f, 60.0f, 120.0f };
        float maxDrawDistance = 150.0f;
        AssetHandle materialHandle = AssetHandle(0);

        float densityPerSqMeter = 4.0f;
        float minScale = 0.8f;
        float maxScale = 1.3f;
        float alignToNormal = 0.5f;
        bool randomYaw = true;
        float randomPitchDeg = 8.0f;

        uint32_t allowedSplatMask = 0x1u; // bitmask of TerrainLayers
        float minSplatWeight = 0.35f;
        float minSlopeDeg = 0.0f;
        float maxSlopeDeg = 35.0f;
        float minHeightNorm = 0.0f;
        float maxHeightNorm = 1.0f;
        float clusterNoiseScale = 0.08f;
        float clusterThreshold = 0.25f;

        float windStrength = 0.35f;
        float windSpeed = 1.6f;
        float windGustScale = 0.05f;
        glm::vec4 subsurfaceTint = glm::vec4(0.45f, 0.72f, 0.18f, 1.0f);
        float terrainColorBlend = 0.45f;
        bool castShadows = false;
    };

    struct FoliageSparseInstance
    {
        glm::vec3 localPos = glm::vec3(0.0f);
        float scale = 1.0f;
        float yaw = 0.0f;
        uint32_t typeIndex = 0;
        uint32_t seed = 0;
    };

    class IGN_API TerrainData : public Asset
    {
    public:
        TerrainData() = default;
        virtual ~TerrainData() override = default;

        uint32_t resolution = 64;
        uint32_t splatResolution = 0;
        uint32_t tileSize = 64;
        float worldSize = 100.0f;
        float maxHeight = 50.0f;
        std::vector<float> heightmap;
        std::vector<uint8_t> splatMap0;   // RGBA8: layers 0..3
        std::vector<uint8_t> splatMap1;   // RGBA8: layers 4..7
        std::vector<uint8_t> foliageMask; // R8: procedural density mask
        std::vector<uint8_t> holeMask;    // R8: 0 = visible, 1 = hole/cutout
        std::vector<TerrainLayer> layers;
        std::vector<FoliageType> foliageTypes;
        std::vector<FoliageSparseInstance> sparseFoliage;

        AssetHandle heightmapTextureHandle = AssetHandle(0);
        bool dirty = true;

        TerrainDirtyRect dirtyHeightRect;
        TerrainDirtyRect dirtySplatRect;
        TerrainDirtyRect dirtyFoliageRect;
        std::vector<uint8_t> dirtyHeightTiles;
        std::vector<uint8_t> dirtySplatTiles;
        std::vector<uint8_t> dirtyFoliageTiles;

        void InitFlat(uint32_t res = 64, float size = 100.0f, float maxH = 50.0f);
        void InitSplatAndMasks(uint32_t splatRes = 0);
        void InitDefaultLayers();

        float GetHeight(uint32_t x, uint32_t z) const;
        void SetHeight(uint32_t x, uint32_t z, float val);

        uint8_t GetSplatWeight(uint32_t x, uint32_t z, uint32_t layerIndex) const;
        void SetSplatWeight(uint32_t x, uint32_t z, uint32_t layerIndex, uint8_t weight);
        void NormalizeSplatAt(uint32_t x, uint32_t z, int pinnedLayer = -1);

        uint8_t GetFoliageMask(uint32_t x, uint32_t z) const;
        void SetFoliageMask(uint32_t x, uint32_t z, uint8_t val);

        bool IsHole(uint32_t x, uint32_t z) const;
        void SetHole(uint32_t x, uint32_t z, bool isHole);

        bool ImportRaw16(const std::filesystem::path &filepath, uint32_t res);
        bool ExportRaw16(const std::filesystem::path &filepath) const;
        bool ExportSplatPNG(const std::filesystem::path &filepath, uint32_t mapIndex = 0) const;

        uint32_t GetTileCountX() const;
        uint32_t GetTileCountZ() const;
        void MarkHeightDirty(uint32_t minX, uint32_t minZ, uint32_t maxX, uint32_t maxZ);
        void MarkSplatDirty(uint32_t minX, uint32_t minZ, uint32_t maxX, uint32_t maxZ);
        void MarkFoliageDirty(uint32_t minX, uint32_t minZ, uint32_t maxX, uint32_t maxZ);
        void ClearDirtyFlags();

        bool LoadHeightmap(const std::string &filepath);
        bool LoadFromTexture(AssetHandle textureHandle);
        float SampleHeight(float worldX, float worldZ) const;
        glm::vec3 SampleNormal(float worldX, float worldZ) const;

        bool RaycastHeightfield(const Ray &localRay, float maxDist, RaycastHit &outHit) const;
        void ComputeChunkMetrics(
            uint32_t startX, uint32_t endX,
            uint32_t startZ, uint32_t endZ,
            AABB &outBounds,
            glm::vec3 &outNormalConeAxis,
            float &outNormalConeSinAngle,
            std::array<float, kMaxTerrainLods> &outLodErrors) const;

        static AssetType GetStaticType() { return AssetType::Terrain; }
        virtual AssetType GetAssetType() override { return GetStaticType(); }

        virtual bool Serialize(const std::filesystem::path &filepath) override;
        static Ref<TerrainData> Deserialize(const std::filesystem::path &filepath);
    };

    enum TerrainEdgeMask : uint8_t
    {
        TerrainEdge_None  = 0,
        TerrainEdge_North = 1 << 0,
        TerrainEdge_South = 1 << 1,
        TerrainEdge_East  = 1 << 2,
        TerrainEdge_West  = 1 << 3
    };

    class IGN_API TerrainChunk
    {
    public:
        uint32_t gridX = 0;
        uint32_t gridZ = 0;
        uint32_t startX = 0;
        uint32_t endX = 0;
        uint32_t startZ = 0;
        uint32_t endZ = 0;
        uint32_t chunkResolution = 64;
        uint32_t lodLevel = 0;
        uint32_t activeLod = 0;
        bool gpuBuffersDirty = true;
        bool boundsDirty = true;

        AABB bounds;
        glm::vec3 normalConeAxis = glm::vec3(0.0f, 1.0f, 0.0f);
        float normalConeSinAngle = 1.0f;
        std::array<float, kMaxTerrainLods> lodGeometricError = {};

        Ref<MeshPrimitive<VertexMeshStatic>> primitive;
        std::array<Ref<IndexBuffer>, kMaxTerrainLods> lodIndexBuffers;
        std::array<uint32_t, kMaxTerrainLods> lodIndexCounts = {};
        std::unordered_map<uint64_t, Ref<IndexBuffer>> stitchIndexBuffers;
        std::unordered_map<uint64_t, uint32_t> stitchIndexCounts;
    };

    class TerrainRenderer;
}

#endif
