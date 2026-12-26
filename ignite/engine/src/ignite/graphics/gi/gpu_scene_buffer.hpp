// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_GPU_SCENE_BUFFER_HPP
#define IGN_GPU_SCENE_BUFFER_HPP

#include "ignite/core/base.hpp"
#include "ignite/asset/asset.hpp"
#include "ignite/graphics/gi/scgi_types.hpp"
#include "ignite/math/aabb.hpp"

#include <NRI.h>
#include <entt/entt.hpp>
#include <glm/glm.hpp>

#include <array>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace ignite
{
    class Scene;
    class AssetManager;
    class StaticMesh;
    struct StaticMeshComponent;

    struct SCGIInstanceMeta
    {
        entt::entity entity = entt::null;
        uint64_t entityUUID = 0;
        uint64_t meshHandle = 0;
        StaticMesh *mesh = nullptr;
        const StaticMeshComponent *component = nullptr;
        uint32_t cardOffset = 0;
        uint32_t cardCount = 0;
        bool isMovable = false;
        bool dirty = false;
    };

    // Tracks static & movable StaticMesh instances (plus active Terrain) for Surface Cache GI,
    // emits dirty world AABBs when movables change, and builds a camera-centered 32x16x32 spatial
    // cell grid for O(1) Global SDF composition and surface-cache hit lookup.
    class IGN_API GPUSceneBuffer
    {
    public:
        static constexpr uint32_t kFramesInFlight = 3;
        static constexpr uint32_t kMaxInstances = 4096;
        static constexpr uint32_t kMaxCards = 24576;
        static constexpr uint32_t kMaxCellIndices = 65536;

        GPUSceneBuffer() = default;
        ~GPUSceneBuffer();

        GPUSceneBuffer(const GPUSceneBuffer &) = delete;
        GPUSceneBuffer &operator=(const GPUSceneBuffer &) = delete;

        void Shutdown();
        void Reset();

        // Collects visible contributeGI static/movable meshes + active terrain from the scene,
        // updates dirty AABBs, rebuilds the 32x16x32 spatial grid around cameraPos, and uploads
        // ring-buffered GPU structured buffers when a graphics device is active.
        void Update(Scene *scene, AssetManager *assetManager, const glm::vec3 &cameraPos, uint32_t frameSlot, bool uploadToGPU = true);

        // Uploads only the modified GPUCardDesc array (called after SurfaceCacheAtlas updates page rects).
        void UploadCards(uint32_t frameSlot);

        const std::vector<GPUSceneInstance> &GetInstances() const { return m_Instances; }
        const std::vector<SCGIInstanceMeta> &GetInstanceMeta() const { return m_InstanceMeta; }
        std::vector<GPUCardDesc> &GetCards() { return m_Cards; }
        const std::vector<GPUCardDesc> &GetCards() const { return m_Cards; }
        const std::vector<GPUSpatialCell> &GetSpatialCells() const { return m_SpatialCells; }
        const std::vector<uint32_t> &GetCellInstanceIndices() const { return m_CellInstanceIndices; }
        const std::vector<AABB> &GetDirtyWorldAABBs() const { return m_DirtyWorldAABBs; }
        const GPUTerrainSDFDesc &GetTerrainDesc() const { return m_TerrainDesc; }
        GPUTerrainSDFDesc &GetTerrainDescMutable() { return m_TerrainDesc; }

        const glm::vec3 &GetGridOrigin() const { return m_GridOrigin; }
        glm::vec3 GetGridCellSize() const
        {
            return glm::vec3(
                kSCGISpatialWorldExtent / static_cast<float>(kSCGISpatialGridX),
                (kSCGISpatialWorldExtent * 0.5f) / static_cast<float>(kSCGISpatialGridY),
                kSCGISpatialWorldExtent / static_cast<float>(kSCGISpatialGridZ));
        }

        nri::Descriptor *GetInstanceSRV(uint32_t frameSlot) const;
        nri::Descriptor *GetCardSRV(uint32_t frameSlot) const;
        nri::Descriptor *GetSpatialCellSRV(uint32_t frameSlot) const;
        nri::Descriptor *GetCellIndexSRV(uint32_t frameSlot) const;

        bool HasGPUBuffers(uint32_t frameSlot) const;

    private:
        struct TrackedEntityState
        {
            AABB prevWorldAABB;
            uint64_t transformHash = 0;
            uint64_t meshHandle = 0;
            uint64_t lastSeenFrame = 0;
        };

        struct UploadBuffer
        {
            nri::Buffer *buffer = nullptr;
            nri::Descriptor *srv = nullptr;
            uint8_t *mapped = nullptr;
            uint64_t byteCapacity = 0;
        };

        struct FrameBufferSet
        {
            UploadBuffer instances;
            UploadBuffer cards;
            UploadBuffer spatialCells;
            UploadBuffer cellIndices;
        };

        bool EnsureUploadBuffer(UploadBuffer &buf, uint64_t requiredBytes, uint32_t stride, const char *debugName);
        void DestroyUploadBuffer(UploadBuffer &buf);
        void BuildSpatialGrid(const glm::vec3 &cameraPos);

        std::vector<GPUSceneInstance> m_Instances;
        std::vector<SCGIInstanceMeta> m_InstanceMeta;
        std::vector<GPUCardDesc> m_Cards;
        std::vector<GPUSpatialCell> m_SpatialCells;
        std::vector<uint32_t> m_CellInstanceIndices;
        std::vector<AABB> m_DirtyWorldAABBs;
        GPUTerrainSDFDesc m_TerrainDesc{};

        glm::vec3 m_GridOrigin{ 0.0f };
        std::unordered_map<uint64_t, TrackedEntityState> m_TrackedEntities;
        uint64_t m_TrackingFrame = 0;

        std::array<FrameBufferSet, kFramesInFlight> m_FrameBuffers{};
    };
}

#endif
