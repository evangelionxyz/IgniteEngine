// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_VIRTUAL_GEOMETRY_POOL_HPP
#define IGN_VIRTUAL_GEOMETRY_POOL_HPP

#include "ignite/core/base.hpp"
#include "ignite/graphics/gpu_data.hpp"
#include "ignite/graphics/objects/mesh_optimizer.hpp"

#include <NRI.h>

#include <array>
#include <cstdint>
#include <vector>

namespace ignite
{
    template<MeshVertex VertexType_T>
    struct MeshPrimitive;

    class IGN_API VirtualGeometryPool
    {
    public:
        static constexpr uint32_t kFramesInFlight = 3;

        VirtualGeometryPool();
        ~VirtualGeometryPool();

        void Shutdown();
        void Reset();

        // Ensures the primitive has a valid Cluster DAG (building lazily if needed) and schedules
        // its vertices/cluster indices/triangles/headers for GPU upload during FlushUploads().
        bool EnsureUploaded(MeshPrimitive<VertexMeshStatic> &primitive);

        // Executes pending buffer grows and records CmdCopyBuffer + barriers for all uploads queued
        // since the previous FlushUploads() call.
        void FlushUploads(nri::CommandBuffer *cmd, uint32_t frameSlot);

        // Updates the triple-buffered global Material_GPUData StructuredBuffer for the given frame slot.
        void UpdateMaterialBuffer(uint32_t frameSlot, const std::vector<Material_GPUData> &materials);

        nri::Descriptor *GetVertexPoolSRV() const { return m_VertexPool.srv; }
        nri::Descriptor *GetClusterVertexPoolSRV() const { return m_ClusterVertexPool.srv; }
        nri::Descriptor *GetClusterTrianglePoolSRV() const { return m_ClusterTrianglePool.srv; }
        nri::Descriptor *GetClusterHeaderPoolSRV() const { return m_ClusterHeaderPool.srv; }
        nri::Descriptor *GetMaterialPoolSRV(uint32_t frameSlot) const
        {
            return m_MaterialPools[frameSlot % kFramesInFlight].srv;
        }

        uint64_t GetInstanceId() const { return m_InstanceId; }
        uint64_t GetPoolGeneration() const { return m_PoolGeneration; }
        uint32_t GetTotalClusterCount() const { return static_cast<uint32_t>(m_ClusterHeaderPool.count); }
        uint32_t GetTotalVertexCount() const { return static_cast<uint32_t>(m_VertexPool.count); }
        uint64_t GetAllocatedVRAMBytes() const;

    private:
        struct DevicePoolBuffer
        {
            nri::Buffer *buffer = nullptr;
            nri::Descriptor *srv = nullptr;
            size_t capacity = 0; // element count
            size_t count = 0;    // used element count
            uint32_t stride = 0;
            const char *debugName = "";
        };

        struct UploadPoolBuffer
        {
            nri::Buffer *buffer = nullptr;
            nri::Descriptor *srv = nullptr;
            uint8_t *mapped = nullptr;
            size_t capacity = 0; // element count
            uint32_t stride = 0;
        };

        struct StagingChunk
        {
            nri::Buffer *buffer = nullptr;
            uint64_t size = 0;
        };

        bool EnsureInitialized();
        bool EnsureDeviceCapacity(DevicePoolBuffer &pool, size_t requiredElements);
        bool EnsureMaterialCapacity(uint32_t frameSlot, size_t requiredCount);
        void DestroyDevicePool(DevicePoolBuffer &pool);
        void DestroyUploadPool(UploadPoolBuffer &pool);
        void ClearStagingChunks(uint32_t frameSlot);
        bool UploadStream(
            nri::CommandBuffer *cmd,
            uint32_t frameSlot,
            DevicePoolBuffer &pool,
            const void *data,
            size_t elementCount,
            size_t baseElementOffset);

        DevicePoolBuffer m_VertexPool{};
        DevicePoolBuffer m_ClusterVertexPool{};
        DevicePoolBuffer m_ClusterTrianglePool{};
        DevicePoolBuffer m_ClusterHeaderPool{};

        std::array<UploadPoolBuffer, kFramesInFlight> m_MaterialPools{};
        std::array<std::vector<StagingChunk>, kFramesInFlight> m_StagingChunks{};

        // Pending CPU-side data queued by EnsureUploaded() prior to FlushUploads()
        std::vector<VirtualVertexGPU> m_PendingVertices;
        std::vector<uint32_t> m_PendingClusterVertices;
        std::vector<uint32_t> m_PendingClusterTriangleWords;
        std::vector<VirtualClusterGPU> m_PendingClusterHeaders;

        uint64_t m_InstanceId = 1;
        uint64_t m_PoolGeneration = 1;
        bool m_Initialized = false;
    };
}

#endif
