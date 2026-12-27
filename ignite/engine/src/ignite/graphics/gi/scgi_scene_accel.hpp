// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_SCGI_SCENE_ACCEL_HPP
#define IGN_SCGI_SCENE_ACCEL_HPP

#include "ignite/core/base.hpp"
#include "ignite/graphics/gi/scgi_hlbvh.hpp"
#include "ignite/graphics/gi/scgi_types.hpp"

#include <NRI.h>
#include <Extensions/NRIRayTracing.h>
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

    // Unified geometry pool, hardware NRI BLAS/TLAS (RayQuery), Compute HLBVH TLAS fallback,
    // bindless instance metadata, terrain heightfield metadata, and emissive triangle CDF.
    class IGN_API SCGISceneAccel
    {
    public:
        static constexpr uint32_t kFramesInFlight = 6u; // matches ISceneRenderer::m_CommandBufferSlots

        SCGISceneAccel() = default;
        ~SCGISceneAccel();

        SCGISceneAccel(const SCGISceneAccel &) = delete;
        SCGISceneAccel &operator=(const SCGISceneAccel &) = delete;

        void Initialize();
        void Shutdown();
        void ClearMeshCache();

        // Collects visible contributeGI StaticMeshes & Terrain, uploads per-frame instance/emissive buffers,
        // and updates either hardware NRI TLAS (RayQuery) or Compute HLBVH TLAS (or both on demand).
        void Update(
            nri::CommandBuffer *cmd,
            Scene *scene,
            AssetManager *assetManager,
            const glm::vec3 &cameraPos,
            bool wantRayQuery,
            bool wantHLBVH,
            uint32_t frameSlot);

        bool IsRayQueryReady() const { return m_RayQueryCapable && m_TLASDescriptor != nullptr; }
        bool IsRayQueryCapable() const { return m_RayQueryCapable; }
        bool IsHLBVHReady() const { return m_HLBVH.IsReady(); }

        nri::Descriptor *GetTLASDescriptor() const { return m_TLASDescriptor; }
        nri::Descriptor *GetVertexSRV() const { return m_VertexPool.srv; }
        nri::Descriptor *GetIndexSRV() const { return m_IndexPool.srv; }
        nri::Descriptor *GetBLASNodeSRV() const { return m_BLASNodePool.srv; }
        nri::Descriptor *GetBLASTriIndexSRV() const { return m_BLASTriPool.srv; }
        nri::Descriptor *GetTLASNodeSRV() const { return m_HLBVH.GetTLASSRV(); }
        uint32_t GetTLASRootNode() const { return m_HLBVH.GetRootNodeIndex(); }

        nri::Descriptor *GetInstanceSRV(uint32_t slot) const { return m_FrameSets[slot % kFramesInFlight].instances.srv; }
        nri::Descriptor *GetEmissiveTriSRV(uint32_t slot) const { return m_FrameSets[slot % kFramesInFlight].emissiveTris.srv; }

        uint32_t GetInstanceCount() const { return static_cast<uint32_t>(m_Instances.size()); }
        uint32_t GetEmissiveTriCount() const { return static_cast<uint32_t>(m_EmissiveTris.size()); }
        float GetEmissiveTotalPower() const { return m_EmissiveTotalPower; }
        const GPUTerrainSDFDesc &GetTerrainDesc() const { return m_TerrainDesc; }
        const std::vector<SCGIMeshInstanceGPU> &GetInstances() const { return m_Instances; }

    private:
        struct PoolBuffer
        {
            nri::Buffer *buffer = nullptr;
            nri::Descriptor *srv = nullptr;
            uint8_t *mapped = nullptr;
            uint64_t byteCapacity = 0u;
            uint32_t elementCount = 0u;
        };

        struct SubmeshCacheKey
        {
            const StaticMesh *mesh = nullptr;
            uint32_t submeshIndex = 0u;
            uint32_t lodIndex = 0u;

            bool operator==(const SubmeshCacheKey &o) const noexcept
            {
                return mesh == o.mesh && submeshIndex == o.submeshIndex && lodIndex == o.lodIndex;
            }
        };

        struct SubmeshCacheKeyHash
        {
            size_t operator()(const SubmeshCacheKey &k) const noexcept
            {
                size_t h = std::hash<const void *>{}(k.mesh);
                h ^= (std::hash<uint32_t>{}(k.submeshIndex) + 0x9e3779b9u + (h << 6) + (h >> 2));
                h ^= (std::hash<uint32_t>{}(k.lodIndex) + 0x9e3779b9u + (h << 6) + (h >> 2));
                return h;
            }
        };

        struct CachedSubmesh
        {
            uint32_t vertexOffset = 0u;
            uint32_t vertexCount = 0u;
            uint32_t indexOffset = 0u;
            uint32_t indexCount = 0u;
            uint32_t blasNodeOffset = 0u;
            uint32_t blasTriOffset = 0u;
            nri::AccelerationStructure *blas = nullptr;
            uint64_t blasHandle = 0u;
            bool blasBuilt = false;
            std::vector<SCGIVertex> cpuVerts;
            std::vector<uint32_t> cpuIndices;
        };

        struct FrameBufferSet
        {
            PoolBuffer instances;
            PoolBuffer instanceAABBs;
            PoolBuffer emissiveTris;
            PoolBuffer tlasInstances;
        };

        void DestroyPoolBuffer(PoolBuffer &pb);
        bool EnsurePoolBuffer(PoolBuffer &pb, uint64_t requiredBytes, uint32_t stride,
            nri::BufferUsageBits extraUsage, const char *debugName, bool preserveExisting = false);
        bool EnsureScratchBuffer(uint64_t requiredBytes);
        bool EnsureTLAS(uint32_t instanceCapacity);
        void DestroyTLAS();
        CachedSubmesh *GetOrUploadSubmesh(const StaticMesh *mesh, uint32_t submeshIndex, uint32_t lodIndex, bool &outPoolReset);

        bool m_Initialized = false;
        bool m_RayQueryCapable = false;

        PoolBuffer m_VertexPool;
        PoolBuffer m_IndexPool;
        PoolBuffer m_BLASNodePool;
        PoolBuffer m_BLASTriPool;

        std::unordered_map<SubmeshCacheKey, CachedSubmesh, SubmeshCacheKeyHash> m_SubmeshCache;
        std::vector<SubmeshCacheKey> m_PendingBLASBuilds;

        nri::Buffer *m_ScratchBuffer = nullptr;
        uint64_t m_ScratchCapacity = 0u;

        nri::AccelerationStructure *m_TLAS = nullptr;
        nri::Descriptor *m_TLASDescriptor = nullptr;
        uint32_t m_TLASCapacity = 0u;
        bool m_TLASHasBeenBuilt = false;

        std::array<FrameBufferSet, kFramesInFlight> m_FrameSets{};

        SCGIHLBVH m_HLBVH;

        std::vector<SCGIMeshInstanceGPU> m_Instances;
        std::vector<SCGIInstanceAABB> m_InstanceAABBs;
        std::vector<SCGIEmissiveTriGPU> m_EmissiveTris;
        std::vector<nri::TopLevelInstance> m_TLASInstances;
        float m_EmissiveTotalPower = 0.0f;
        GPUTerrainSDFDesc m_TerrainDesc{};
    };
}

#endif
