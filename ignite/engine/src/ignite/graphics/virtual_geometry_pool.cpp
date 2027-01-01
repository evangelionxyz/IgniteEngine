// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"
#include "virtual_geometry_pool.hpp"

#include "ignite/core/device/device_manager.hpp"
#include "ignite/core/logger.hpp"
#include "ignite/core/profiler/profiler.hpp"
#include "ignite/graphics/gpu_upload_sync.hpp"
#include "ignite/graphics/objects/mesh.hpp"

#include <algorithm>
#include <atomic>
#include <cstring>

namespace ignite
{
    namespace
    {
        static_assert(sizeof(Material_GPUData) == 288, "Material_GPUData must be 288 bytes (16-byte aligned)");

        std::atomic<uint64_t> s_NextPoolInstanceId{ 1 };

        constexpr size_t kInitialVertexCapacity = 65536;
        constexpr size_t kInitialClusterVertexCapacity = 262144;
        constexpr size_t kInitialTriangleWordCapacity = 262144;
        constexpr size_t kInitialClusterHeaderCapacity = 4096;
        constexpr size_t kInitialMaterialCapacity = 256;

        bool CopyDeviceBufferSync(nri::Buffer *dst, nri::Buffer *src, uint64_t byteSize)
        {
            if (!dst || !src || byteSize == 0)
                return true;

            auto *dm = DeviceManager::GetInstance();
            if (!dm || !dm->GetDevice() || !dm->GetGraphicsQueue())
                return false;

            const auto &nri = dm->GetCoreInterface();
            nri::CommandAllocator *alloc = nullptr;
            nri::CommandBuffer *cmd = nullptr;
            if (nri.CreateCommandAllocator(*dm->GetGraphicsQueue(), alloc) != nri::Result::SUCCESS || !alloc)
                return false;
            if (nri.CreateCommandBuffer(*alloc, cmd) != nri::Result::SUCCESS || !cmd)
            {
                nri.DestroyCommandAllocator(alloc);
                return false;
            }

            nri.BeginCommandBuffer(*cmd, nullptr);

            nri::BufferBarrierDesc pre[2] = {};
            pre[0].buffer = src;
            pre[0].before = { nri::AccessBits::SHADER_RESOURCE, nri::StageBits::ALL };
            pre[0].after = { nri::AccessBits::COPY_SOURCE, nri::StageBits::COPY };
            pre[1].buffer = dst;
            pre[1].before = { nri::AccessBits::NONE, nri::StageBits::ALL };
            pre[1].after = { nri::AccessBits::COPY_DESTINATION, nri::StageBits::COPY };
            nri::BarrierDesc preDesc = {};
            preDesc.buffers = pre;
            preDesc.bufferNum = 2;
            nri.CmdBarrier(*cmd, preDesc);

            nri.CmdCopyBuffer(*cmd, *dst, 0, *src, 0, byteSize);

            nri::BufferBarrierDesc post = {};
            post.buffer = dst;
            post.before = { nri::AccessBits::COPY_DESTINATION, nri::StageBits::COPY };
            post.after = { nri::AccessBits::SHADER_RESOURCE, nri::StageBits::VERTEX_SHADER | nri::StageBits::FRAGMENT_SHADER | nri::StageBits::COMPUTE_SHADER };
            nri::BarrierDesc postDesc = {};
            postDesc.buffers = &post;
            postDesc.bufferNum = 1;
            nri.CmdBarrier(*cmd, postDesc);

            nri.EndCommandBuffer(*cmd);

            nri::QueueSubmitDesc submit = {};
            submit.commandBuffers = &cmd;
            submit.commandBufferNum = 1;
            {
                std::lock_guard<std::mutex> lock(GPUUploadSync::GetQueueMutex());
                nri.QueueSubmit(*dm->GetGraphicsQueue(), submit);
            }
            GPUUploadSync::DeviceWaitIdle(dm->GetDevice());

            nri.DestroyCommandBuffer(cmd);
            nri.DestroyCommandAllocator(alloc);
            return true;
        }
    }

    VirtualGeometryPool::VirtualGeometryPool()
    {
        m_InstanceId = s_NextPoolInstanceId.fetch_add(1, std::memory_order_relaxed);
        m_VertexPool.stride = sizeof(VirtualVertexGPU);
        m_VertexPool.debugName = "VGeom VertexPool";
        m_ClusterVertexPool.stride = sizeof(uint32_t);
        m_ClusterVertexPool.debugName = "VGeom ClusterVertexPool";
        m_ClusterTrianglePool.stride = sizeof(uint32_t);
        m_ClusterTrianglePool.debugName = "VGeom ClusterTrianglePool";
        m_ClusterHeaderPool.stride = sizeof(VirtualClusterGPU);
        m_ClusterHeaderPool.debugName = "VGeom ClusterHeaderPool";

        for (auto &mp : m_MaterialPools)
            mp.stride = sizeof(Material_GPUData);
    }

    VirtualGeometryPool::~VirtualGeometryPool()
    {
        Shutdown();
    }

    void VirtualGeometryPool::DestroyDevicePool(DevicePoolBuffer &pool)
    {
        auto *dm = DeviceManager::GetInstance();
        if (dm && dm->GetDevice())
        {
            const auto &nri = dm->GetCoreInterface();
            if (pool.srv) { nri.DestroyDescriptor(pool.srv); pool.srv = nullptr; }
            if (pool.buffer) { nri.DestroyBuffer(pool.buffer); pool.buffer = nullptr; }
        }
        pool.srv = nullptr;
        pool.buffer = nullptr;
        pool.capacity = 0;
        pool.count = 0;
    }

    void VirtualGeometryPool::DestroyUploadPool(UploadPoolBuffer &pool)
    {
        auto *dm = DeviceManager::GetInstance();
        if (dm && dm->GetDevice())
        {
            const auto &nri = dm->GetCoreInterface();
            if (pool.srv) { nri.DestroyDescriptor(pool.srv); pool.srv = nullptr; }
            if (pool.buffer)
            {
                if (pool.mapped) { nri.UnmapBuffer(*pool.buffer); pool.mapped = nullptr; }
                nri.DestroyBuffer(pool.buffer);
                pool.buffer = nullptr;
            }
        }
        pool.srv = nullptr;
        pool.buffer = nullptr;
        pool.mapped = nullptr;
        pool.capacity = 0;
    }

    void VirtualGeometryPool::ClearStagingChunks(uint32_t frameSlot)
    {
        auto &chunks = m_StagingChunks[frameSlot % kFramesInFlight];
        if (chunks.empty())
            return;
        auto *dm = DeviceManager::GetInstance();
        if (dm && dm->GetDevice())
        {
            const auto &nri = dm->GetCoreInterface();
            for (auto &ch : chunks)
            {
                if (ch.buffer)
                    nri.DestroyBuffer(ch.buffer);
            }
        }
        chunks.clear();
    }

    void VirtualGeometryPool::Shutdown()
    {
        auto *dm = DeviceManager::GetInstance();
        if (dm && dm->GetDevice())
        {
            GPUUploadSync::DeviceWaitIdle(dm->GetDevice());
        }

        for (uint32_t i = 0; i < kFramesInFlight; ++i)
        {
            ClearStagingChunks(i);
            DestroyUploadPool(m_MaterialPools[i]);
        }

        DestroyDevicePool(m_VertexPool);
        DestroyDevicePool(m_ClusterVertexPool);
        DestroyDevicePool(m_ClusterTrianglePool);
        DestroyDevicePool(m_ClusterHeaderPool);

        m_PendingVertices.clear();
        m_PendingClusterVertices.clear();
        m_PendingClusterTriangleWords.clear();
        m_PendingClusterHeaders.clear();
        m_Initialized = false;
    }

    void VirtualGeometryPool::Reset()
    {
        auto *dm = DeviceManager::GetInstance();
        if (dm && dm->GetDevice())
        {
            GPUUploadSync::DeviceWaitIdle(dm->GetDevice());
        }

        for (uint32_t i = 0; i < kFramesInFlight; ++i)
        {
            ClearStagingChunks(i);
        }

        m_VertexPool.count = 0;
        m_ClusterVertexPool.count = 0;
        m_ClusterTrianglePool.count = 0;
        m_ClusterHeaderPool.count = 0;

        m_PendingVertices.clear();
        m_PendingClusterVertices.clear();
        m_PendingClusterTriangleWords.clear();
        m_PendingClusterHeaders.clear();

        m_InstanceId = s_NextPoolInstanceId.fetch_add(1, std::memory_order_relaxed);
        ++m_PoolGeneration;
    }

    bool VirtualGeometryPool::EnsureInitialized()
    {
        if (m_Initialized)
            return true;

        bool ok = true;
        ok &= EnsureDeviceCapacity(m_VertexPool, kInitialVertexCapacity);
        ok &= EnsureDeviceCapacity(m_ClusterVertexPool, kInitialClusterVertexCapacity);
        ok &= EnsureDeviceCapacity(m_ClusterTrianglePool, kInitialTriangleWordCapacity);
        ok &= EnsureDeviceCapacity(m_ClusterHeaderPool, kInitialClusterHeaderCapacity);
        for (uint32_t i = 0; i < kFramesInFlight; ++i)
        {
            ok &= EnsureMaterialCapacity(i, kInitialMaterialCapacity);
        }
        m_Initialized = ok;
        return ok;
    }

    bool VirtualGeometryPool::EnsureDeviceCapacity(DevicePoolBuffer &pool, size_t requiredElements)
    {
        if (pool.buffer && pool.srv && requiredElements <= pool.capacity)
            return true;

        auto *dm = DeviceManager::GetInstance();
        nri::Device *device = dm ? dm->GetDevice() : nullptr;
        if (!device)
            return false;

        const auto &nri = dm->GetCoreInterface();
        size_t newCapacity = pool.capacity > 0 ? pool.capacity : requiredElements;
        while (newCapacity < requiredElements)
            newCapacity *= 2;
        newCapacity = std::max(newCapacity, size_t(16));

        const uint64_t newBytes = static_cast<uint64_t>(newCapacity) * pool.stride;
        nri::BufferDesc desc = {};
        desc.size = newBytes;
        desc.usage = nri::BufferUsageBits::SHADER_RESOURCE;
        desc.structureStride = pool.stride;

        nri::Buffer *newBuf = nullptr;
        if (nri.CreateCommittedBuffer(*device, nri::MemoryLocation::DEVICE, 1.0f, desc, newBuf) != nri::Result::SUCCESS || !newBuf)
        {
            LOG_ERROR("[VirtualGeometryPool] Failed to allocate {} ({} bytes)", pool.debugName, newBytes);
            return false;
        }
        nri.SetDebugName(newBuf, pool.debugName);

        nri::BufferViewDesc srvDesc = {};
        srvDesc.buffer = newBuf;
        srvDesc.type = nri::BufferView::STRUCTURED_BUFFER;
        srvDesc.size = newBytes;
        srvDesc.structureStride = pool.stride;

        nri::Descriptor *newSrv = nullptr;
        if (nri.CreateBufferView(srvDesc, newSrv) != nri::Result::SUCCESS || !newSrv)
        {
            nri.DestroyBuffer(newBuf);
            return false;
        }

        if (pool.buffer)
        {
            GPUUploadSync::DeviceWaitIdle(device);
            if (pool.count > 0)
            {
                const uint64_t copyBytes = static_cast<uint64_t>(pool.count) * pool.stride;
                CopyDeviceBufferSync(newBuf, pool.buffer, copyBytes);
            }
            if (pool.srv) nri.DestroyDescriptor(pool.srv);
            nri.DestroyBuffer(pool.buffer);
        }

        pool.buffer = newBuf;
        pool.srv = newSrv;
        pool.capacity = newCapacity;
        ++m_PoolGeneration;
        return true;
    }

    bool VirtualGeometryPool::EnsureMaterialCapacity(uint32_t frameSlot, size_t requiredCount)
    {
        UploadPoolBuffer &pool = m_MaterialPools[frameSlot % kFramesInFlight];
        if (pool.buffer && pool.srv && pool.mapped && requiredCount <= pool.capacity)
            return true;

        auto *dm = DeviceManager::GetInstance();
        nri::Device *device = dm ? dm->GetDevice() : nullptr;
        if (!device)
            return false;

        const auto &nri = dm->GetCoreInterface();
        size_t newCapacity = pool.capacity > 0 ? pool.capacity : kInitialMaterialCapacity;
        while (newCapacity < requiredCount)
            newCapacity *= 2;

        if (pool.buffer)
        {
            GPUUploadSync::DeviceWaitIdle(device);
            if (pool.srv) { nri.DestroyDescriptor(pool.srv); pool.srv = nullptr; }
            if (pool.mapped) { nri.UnmapBuffer(*pool.buffer); pool.mapped = nullptr; }
            nri.DestroyBuffer(pool.buffer);
            pool.buffer = nullptr;
        }

        const uint64_t newBytes = static_cast<uint64_t>(newCapacity) * pool.stride;
        nri::BufferDesc desc = {};
        desc.size = newBytes;
        desc.usage = nri::BufferUsageBits::SHADER_RESOURCE;
        desc.structureStride = pool.stride;

        if (nri.CreateCommittedBuffer(*device, nri::MemoryLocation::HOST_UPLOAD, 1.0f, desc, pool.buffer) != nri::Result::SUCCESS || !pool.buffer)
            return false;

        nri.SetDebugName(pool.buffer, "VGeom MaterialPool");
        pool.mapped = static_cast<uint8_t *>(nri.MapBuffer(*pool.buffer, 0, newBytes));

        nri::BufferViewDesc srvDesc = {};
        srvDesc.buffer = pool.buffer;
        srvDesc.type = nri::BufferView::STRUCTURED_BUFFER;
        srvDesc.size = newBytes;
        srvDesc.structureStride = pool.stride;
        if (nri.CreateBufferView(srvDesc, pool.srv) != nri::Result::SUCCESS || !pool.srv)
            return false;

        pool.capacity = newCapacity;
        ++m_PoolGeneration;
        return pool.mapped != nullptr;
    }

    bool VirtualGeometryPool::EnsureUploaded(MeshPrimitive<VertexMeshStatic> &primitive)
    {
        if (primitive.vgeomRange.valid && primitive.vgeomRange.poolInstanceId == m_InstanceId)
            return true;

        if (primitive.vertices.empty() || primitive.indices.size() < 3u)
            return false;

        if (!EnsureInitialized())
            return false;

        if (!primitive.virtualGeometry.IsValid())
        {
            if (!MeshOptimizer::BuildVirtualGeometry(primitive, primitive.virtualGeometry))
                return false;
        }

        const VirtualGeometryData &vg = primitive.virtualGeometry;
        const uint32_t baseVertexOffset = static_cast<uint32_t>(m_VertexPool.count + m_PendingVertices.size());
        const uint32_t baseClusterVertexOffset = static_cast<uint32_t>(m_ClusterVertexPool.count + m_PendingClusterVertices.size());
        const uint32_t baseTriangleWordOffset = static_cast<uint32_t>(m_ClusterTrianglePool.count + m_PendingClusterTriangleWords.size());
        const uint32_t firstCluster = static_cast<uint32_t>(m_ClusterHeaderPool.count + m_PendingClusterHeaders.size());

        const uint32_t vertCount = static_cast<uint32_t>(primitive.vertices.size());
        const uint32_t clusterVertCount = static_cast<uint32_t>(vg.clusterVertices.size());
        const uint32_t triWordCount = static_cast<uint32_t>((vg.clusterTriangles.size() + 3u) / 4u);
        const uint32_t clusterCount = static_cast<uint32_t>(vg.clusters.size());

        // Pack vertices into std430-safe 64-byte VirtualVertexGPU with tangent handedness sign.
        const size_t prevPendingVerts = m_PendingVertices.size();
        m_PendingVertices.resize(prevPendingVerts + vertCount);
        for (uint32_t i = 0; i < vertCount; ++i)
        {
            const VertexMeshStatic &src = primitive.vertices[i];
            VirtualVertexGPU &dst = m_PendingVertices[prevPendingVerts + i];

            const float nLenSq = glm::dot(src.normal, src.normal);
            const glm::vec3 n = (nLenSq > 1e-8f) ? (src.normal * glm::inversesqrt(nLenSq)) : glm::vec3(0.0f, 1.0f, 0.0f);
            glm::vec3 t = src.tangent - n * glm::dot(n, src.tangent);
            const float tLenSq = glm::dot(t, t);
            if (tLenSq > 1e-8f)
            {
                t *= glm::inversesqrt(tLenSq);
            }
            else
            {
                const glm::vec3 axis = (std::abs(n.y) < 0.999f) ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(1.0f, 0.0f, 0.0f);
                t = glm::normalize(glm::cross(axis, n));
            }
            const glm::vec3 computedB = glm::cross(n, t);
            const float bSign = (glm::dot(src.bitangent, src.bitangent) > 1e-8f && glm::dot(computedB, src.bitangent) < 0.0f) ? -1.0f : 1.0f;

            dst.posAndU = glm::vec4(src.position, src.uv.x);
            dst.normAndV = glm::vec4(n, src.uv.y);
            dst.tangentAndSign = glm::vec4(t, bSign);
            dst.color = src.color;
        }

        // Rebase cluster vertex indices by baseVertexOffset so shaders index g_VertexPool directly.
        const size_t prevPendingCV = m_PendingClusterVertices.size();
        m_PendingClusterVertices.resize(prevPendingCV + clusterVertCount);
        for (uint32_t i = 0; i < clusterVertCount; ++i)
        {
            m_PendingClusterVertices[prevPendingCV + i] = vg.clusterVertices[i] + baseVertexOffset;
        }

        // Copy packed 4-byte-aligned triangle index stream as uint32_t words.
        const size_t prevPendingTri = m_PendingClusterTriangleWords.size();
        m_PendingClusterTriangleWords.resize(prevPendingTri + triWordCount, 0u);
        if (!vg.clusterTriangles.empty())
        {
            std::memcpy(
                m_PendingClusterTriangleWords.data() + prevPendingTri,
                vg.clusterTriangles.data(),
                vg.clusterTriangles.size());
        }

        // Rebase cluster headers (vertexOffset in elements, triangleOffset in bytes).
        const uint32_t baseTriByteOffset = baseTriangleWordOffset * 4u;
        const size_t prevPendingCl = m_PendingClusterHeaders.size();
        m_PendingClusterHeaders.resize(prevPendingCl + clusterCount);
        for (uint32_t i = 0; i < clusterCount; ++i)
        {
            VirtualClusterGPU cl = vg.clusters[i];
            cl.vertexOffset += baseClusterVertexOffset;
            cl.triangleOffset += baseTriByteOffset;
            cl.meshMaxLod = vg.maxLodLevel;
            m_PendingClusterHeaders[prevPendingCl + i] = cl;
        }

        primitive.vgeomRange.firstCluster = firstCluster;
        primitive.vgeomRange.clusterCount = clusterCount;
        primitive.vgeomRange.baseVertexOffset = baseVertexOffset;
        primitive.vgeomRange.vertexCount = vertCount;
        primitive.vgeomRange.baseClusterVertexOffset = baseClusterVertexOffset;
        primitive.vgeomRange.clusterVertexCount = clusterVertCount;
        primitive.vgeomRange.baseTriangleWordOffset = baseTriangleWordOffset;
        primitive.vgeomRange.triangleWordCount = triWordCount;
        primitive.vgeomRange.maxLodLevel = vg.maxLodLevel;
        primitive.vgeomRange.poolInstanceId = m_InstanceId;
        primitive.vgeomRange.valid = true;
        return true;
    }

    bool VirtualGeometryPool::UploadStream(
        nri::CommandBuffer *cmd,
        uint32_t frameSlot,
        DevicePoolBuffer &pool,
        const void *data,
        size_t elementCount,
        size_t baseElementOffset)
    {
        if (elementCount == 0)
            return true;

        auto *dm = DeviceManager::GetInstance();
        nri::Device *device = dm ? dm->GetDevice() : nullptr;
        if (!device || !cmd)
            return false;

        const auto &nri = dm->GetCoreInterface();
        const uint64_t byteSize = static_cast<uint64_t>(elementCount) * pool.stride;
        const uint64_t dstOffset = static_cast<uint64_t>(baseElementOffset) * pool.stride;

        nri::BufferDesc stDesc = {};
        stDesc.size = byteSize;
        stDesc.usage = nri::BufferUsageBits::NONE;

        nri::Buffer *staging = nullptr;
        if (nri.CreateCommittedBuffer(*device, nri::MemoryLocation::HOST_UPLOAD, 1.0f, stDesc, staging) != nri::Result::SUCCESS || !staging)
            return false;

        void *mapped = nri.MapBuffer(*staging, 0, byteSize);
        if (!mapped)
        {
            nri.DestroyBuffer(staging);
            return false;
        }
        std::memcpy(mapped, data, byteSize);
        nri.UnmapBuffer(*staging);

        m_StagingChunks[frameSlot % kFramesInFlight].push_back({ staging, byteSize });

        nri::BufferBarrierDesc pre = {};
        pre.buffer = pool.buffer;
        pre.before = { nri::AccessBits::SHADER_RESOURCE, nri::StageBits::VERTEX_SHADER | nri::StageBits::FRAGMENT_SHADER | nri::StageBits::COMPUTE_SHADER };
        pre.after = { nri::AccessBits::COPY_DESTINATION, nri::StageBits::COPY };
        nri::BarrierDesc preBd = {};
        preBd.buffers = &pre;
        preBd.bufferNum = 1;
        nri.CmdBarrier(*cmd, preBd);

        nri.CmdCopyBuffer(*cmd, *pool.buffer, dstOffset, *staging, 0, byteSize);

        nri::BufferBarrierDesc post = {};
        post.buffer = pool.buffer;
        post.before = { nri::AccessBits::COPY_DESTINATION, nri::StageBits::COPY };
        post.after = { nri::AccessBits::SHADER_RESOURCE, nri::StageBits::VERTEX_SHADER | nri::StageBits::FRAGMENT_SHADER | nri::StageBits::COMPUTE_SHADER };
        nri::BarrierDesc postBd = {};
        postBd.buffers = &post;
        postBd.bufferNum = 1;
        nri.CmdBarrier(*cmd, postBd);
        return true;
    }

    void VirtualGeometryPool::FlushUploads(nri::CommandBuffer *cmd, uint32_t frameSlot)
    {
        IGN_PROFILE_FUNCTION();

        const uint32_t slot = frameSlot % kFramesInFlight;
        // Release staging buffers from this slot's previous execution (caller ensures fence completed).
        ClearStagingChunks(slot);

        const bool hasAny = !m_PendingVertices.empty()
            || !m_PendingClusterVertices.empty()
            || !m_PendingClusterTriangleWords.empty()
            || !m_PendingClusterHeaders.empty();
        if (!hasAny || !cmd)
            return;

        if (!EnsureInitialized())
            return;

        // Grow all device pools upfront before recording copies.
        const size_t baseV = m_VertexPool.count;
        const size_t baseCV = m_ClusterVertexPool.count;
        const size_t baseTri = m_ClusterTrianglePool.count;
        const size_t baseCl = m_ClusterHeaderPool.count;

        bool ok = true;
        ok &= EnsureDeviceCapacity(m_VertexPool, baseV + m_PendingVertices.size());
        ok &= EnsureDeviceCapacity(m_ClusterVertexPool, baseCV + m_PendingClusterVertices.size());
        ok &= EnsureDeviceCapacity(m_ClusterTrianglePool, baseTri + m_PendingClusterTriangleWords.size());
        ok &= EnsureDeviceCapacity(m_ClusterHeaderPool, baseCl + m_PendingClusterHeaders.size());

        if (ok)
        {
            UploadStream(cmd, slot, m_VertexPool, m_PendingVertices.data(), m_PendingVertices.size(), baseV);
            UploadStream(cmd, slot, m_ClusterVertexPool, m_PendingClusterVertices.data(), m_PendingClusterVertices.size(), baseCV);
            UploadStream(cmd, slot, m_ClusterTrianglePool, m_PendingClusterTriangleWords.data(), m_PendingClusterTriangleWords.size(), baseTri);
            UploadStream(cmd, slot, m_ClusterHeaderPool, m_PendingClusterHeaders.data(), m_PendingClusterHeaders.size(), baseCl);

            m_VertexPool.count = baseV + m_PendingVertices.size();
            m_ClusterVertexPool.count = baseCV + m_PendingClusterVertices.size();
            m_ClusterTrianglePool.count = baseTri + m_PendingClusterTriangleWords.size();
            m_ClusterHeaderPool.count = baseCl + m_PendingClusterHeaders.size();
        }

        m_PendingVertices.clear();
        m_PendingClusterVertices.clear();
        m_PendingClusterTriangleWords.clear();
        m_PendingClusterHeaders.clear();
    }

    void VirtualGeometryPool::UpdateMaterialBuffer(uint32_t frameSlot, const std::vector<Material_GPUData> &materials)
    {
        if (materials.empty())
            return;

        const uint32_t slot = frameSlot % kFramesInFlight;
        if (!EnsureMaterialCapacity(slot, materials.size()))
            return;

        UploadPoolBuffer &pool = m_MaterialPools[slot];
        std::memcpy(pool.mapped, materials.data(), materials.size() * sizeof(Material_GPUData));
    }

    uint64_t VirtualGeometryPool::GetAllocatedVRAMBytes() const
    {
        uint64_t total = 0;
        total += static_cast<uint64_t>(m_VertexPool.capacity) * m_VertexPool.stride;
        total += static_cast<uint64_t>(m_ClusterVertexPool.capacity) * m_ClusterVertexPool.stride;
        total += static_cast<uint64_t>(m_ClusterTrianglePool.capacity) * m_ClusterTrianglePool.stride;
        total += static_cast<uint64_t>(m_ClusterHeaderPool.capacity) * m_ClusterHeaderPool.stride;
        for (const auto &mp : m_MaterialPools)
            total += static_cast<uint64_t>(mp.capacity) * mp.stride;
        return total;
    }
}
