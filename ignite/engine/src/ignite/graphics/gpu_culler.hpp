// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_GPU_CULLER_HPP
#define IGN_GPU_CULLER_HPP

#include "ignite/core/base.hpp"
#include "ignite/graphics/texture.hpp"
#include "ignite/graphics/buffers/constant_buffer.hpp"
#include "ignite/graphics/binding_cache.hpp"
#include "ignite/graphics/objects/mesh_optimizer.hpp"
#include "ignite/math/frustum.hpp"

#include <NRI.h>
#include <glm/glm.hpp>

#include <array>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace ignite
{
    struct DrawBatch;

    struct DrawIndirectCmd
    {
        uint32_t vertexCount = 0;
        uint32_t instanceCount = 0;
        uint32_t firstVertex = 0;
        uint32_t firstInstance = 0;
    };

    struct DispatchIndirectCmd
    {
        uint32_t threadGroupCountX = 0;
        uint32_t threadGroupCountY = 1;
        uint32_t threadGroupCountZ = 1;
    };

    struct alignas(16) VGeomCullParams
    {
        glm::vec4 frustumPlanes[6]{};
        glm::mat4 viewProj{ 1.0f };
        glm::vec4 cameraPosAndProjScaleY{ 0.0f }; // xyz = camPos, w = proj[1][1] * viewportHeight * 0.5
        glm::uvec2 hizSize{ 0, 0 };
        uint32_t maxHiZMip = 0;
        uint32_t candidateCount = 0;
        uint32_t enableHiZ = 0;
        float hizBias = 0.002f;
        float errorThresholdPx = 1.0f;
        float swMaxRectPx = 32.0f;
        uint32_t enableConeCull = 1;
        uint32_t enableSWRaster = 0;
        uint32_t passMode = 0; // 0 = Pass 1, 1 = Pass 2
        uint32_t twoPassHiZ = 0;
        uint32_t maxVisibleHW = 0;
        uint32_t maxVisibleSW = 0;
        uint32_t maxOccluded = 0;
        uint32_t _pad = 0;
    };
    static_assert(sizeof(VGeomCullParams) == 240, "VGeomCullParams must match HLSL cbuffer layout");

    struct alignas(16) CullMeshInstanceGPU
    {
        glm::vec3 aabbMin{ 0.0f };
        uint32_t objectIndex = 0;
        glm::vec3 aabbMax{ 0.0f };
        uint32_t batchIndex = 0;
        uint32_t batchBaseOffset = 0;
        uint32_t _pad[3] = {};
    };

    struct DrawIndexedIndirectCmd
    {
        uint32_t indexCount = 0;
        uint32_t instanceCount = 0;
        uint32_t firstIndex = 0;
        int32_t baseVertex = 0;
        uint32_t firstInstance = 0;
    };

    class IGN_API GPUCuller
    {
    public:
        static constexpr uint32_t kMaxHiZMips = 8;
        static constexpr uint32_t kFramesInFlight = 3;

        GPUCuller() = default;
        ~GPUCuller();

        void Shutdown();
        bool IsSupported() const;

        bool BuildHiZMaxPyramid(nri::CommandBuffer *cmd, const Ref<Texture> &depthTexture);

        bool CullBatches(
            nri::CommandBuffer *cmd,
            uint32_t frameSlot,
            const Frustum &frustum,
            const glm::mat4 &viewProj,
            const std::vector<DrawBatch> &batches,
            const std::vector<CullMeshInstanceGPU> &instances,
            bool enableHiZ,
            std::vector<uint32_t> &outBatchBaseOffsets);

        // Virtualized Geometry two-pass compute cluster culling.
        bool CullVirtualGeometryPass1(
            nri::CommandBuffer *cmd,
            uint32_t frameSlot,
            const VGeomCullParams &params,
            const std::vector<VirtualClusterCandidateGPU> &candidates,
            nri::Descriptor *clusterHeaderSRV,
            nri::Descriptor *objectBufferSRV,
            uint64_t poolGeneration,
            bool useHiZ);

        bool CullVirtualGeometryPass2(
            nri::CommandBuffer *cmd,
            uint32_t frameSlot,
            const VGeomCullParams &params,
            nri::Descriptor *clusterHeaderSRV,
            nri::Descriptor *objectBufferSRV,
            uint64_t poolGeneration);

        Ref<Texture> GetHiZTexture() const { return m_HiZMaxTexture; }
        nri::Buffer *GetDrawArgsBuffer(uint32_t frameSlot) const;
        nri::Descriptor *GetVisibleObjectIndicesSRV(uint32_t frameSlot) const;
        nri::PipelineLayout *GetTerrainCullPipelineLayout() const { return m_TerrainCullPipelineLayout; }
        nri::Pipeline *GetTerrainCullPipeline() const { return m_TerrainCullPipeline; }

        // Virtualized Geometry indirect buffers & SRVs
        nri::Buffer *GetVGeomHWDrawArgsBuffer(uint32_t frameSlot) const;
        nri::Buffer *GetVGeomSWDispatchArgsBuffer(uint32_t frameSlot) const;
        nri::Descriptor *GetVGeomVisibleHWClustersSRV(uint32_t frameSlot) const;
        nri::Descriptor *GetVGeomVisibleSWClustersSRV(uint32_t frameSlot) const;
        nri::Descriptor *GetVGeomPass2HWRemapSRV(uint32_t frameSlot) const;
        nri::Descriptor *GetVGeomPass2SWRemapSRV(uint32_t frameSlot) const;

    private:
        bool EnsureHiZResources(uint32_t depthWidth, uint32_t depthHeight);
        bool EnsureCullPipelines();
        bool EnsureVGeomPipeline();
        bool EnsureFrameBuffers(uint32_t frameSlot, size_t instanceCount, size_t batchCount);
        bool EnsureVGeomFrameBuffers(uint32_t frameSlot, size_t candidateCount);

        struct VGeomBindingKey
        {
            uint64_t poolGeneration = 0;
            nri::Descriptor *clusterSRV = nullptr;
            nri::Descriptor *objectSRV = nullptr;
            nri::Descriptor *hizSRV = nullptr;
            uint32_t passIndex = 0;

            bool operator==(const VGeomBindingKey &) const = default;
        };

        struct VGeomBindingKeyHash
        {
            size_t operator()(const VGeomBindingKey &k) const noexcept
            {
                size_t h = std::hash<uint64_t>{}(k.poolGeneration);
                auto combine = [&](const void *p) { h ^= std::hash<const void *>{}(p) + 0x9e3779b9u + (h << 6) + (h >> 2); };
                combine(k.clusterSRV);
                combine(k.objectSRV);
                combine(k.hizSRV);
                h ^= static_cast<size_t>(k.passIndex) + 0x9e3779b9u + (h << 6) + (h >> 2);
                return h;
            }
        };

        struct FrameBuffers
        {
            nri::Buffer *instanceUpload = nullptr;
            nri::Descriptor *instanceSRV = nullptr;
            uint8_t *instanceMapped = nullptr;
            size_t instanceCapacity = 0;

            nri::Buffer *drawArgsUpload = nullptr;
            uint8_t *drawArgsMapped = nullptr;
            nri::Buffer *drawArgsBuffer = nullptr;
            nri::Descriptor *drawArgsUAV = nullptr;
            size_t batchCapacity = 0;

            nri::Buffer *visibleIndicesBuffer = nullptr;
            nri::Descriptor *visibleIndicesSRV = nullptr;
            nri::Descriptor *visibleIndicesUAV = nullptr;
            size_t visibleIndexCapacity = 0;

            ConstantBuffer cullCB{ 256, true, 16, "GPUCuller Params CB" };
            std::unordered_map<nri::Descriptor *, Ref<BindingSet>> meshCullBindingSets;
        };

        struct VGeomFrameBuffers
        {
            nri::Buffer *candidateUpload = nullptr;
            nri::Descriptor *candidateSRV = nullptr;
            uint8_t *candidateMapped = nullptr;
            size_t candidateCapacity = 0;

            nri::Buffer *visibleHWBuffer = nullptr;
            nri::Descriptor *visibleHWSRV = nullptr;
            nri::Descriptor *visibleHWUAV = nullptr;

            nri::Buffer *visibleSWBuffer = nullptr;
            nri::Descriptor *visibleSWSRV = nullptr;
            nri::Descriptor *visibleSWUAV = nullptr;

            nri::Buffer *occludedBuffer = nullptr;
            nri::Descriptor *occludedUAV = nullptr;

            nri::Buffer *pass2HWRemapBuffer = nullptr;
            nri::Descriptor *pass2HWRemapSRV = nullptr;
            nri::Descriptor *pass2HWRemapUAV = nullptr;

            nri::Buffer *pass2SWRemapBuffer = nullptr;
            nri::Descriptor *pass2SWRemapSRV = nullptr;
            nri::Descriptor *pass2SWRemapUAV = nullptr;

            size_t visibleCapacity = 0;

            // Fixed-size indirect args & counters
            nri::Buffer *hwDrawArgsUpload = nullptr;
            uint8_t *hwDrawArgsMapped = nullptr;
            nri::Buffer *hwDrawArgsBuffer = nullptr;
            nri::Descriptor *hwDrawArgsUAV = nullptr;

            nri::Buffer *swDispatchArgsUpload = nullptr;
            uint8_t *swDispatchArgsMapped = nullptr;
            nri::Buffer *swDispatchArgsBuffer = nullptr;
            nri::Descriptor *swDispatchArgsUAV = nullptr;

            nri::Buffer *countersUpload = nullptr;
            uint8_t *countersMapped = nullptr;
            nri::Buffer *countersBuffer = nullptr;
            nri::Descriptor *countersUAV = nullptr;

            nri::Buffer *pass2CullArgsUpload = nullptr;
            uint8_t *pass2CullArgsMapped = nullptr;
            nri::Buffer *pass2CullArgsBuffer = nullptr;
            nri::Descriptor *pass2CullArgsUAV = nullptr;

            std::array<ConstantBuffer, 2> cullCB = {
                ConstantBuffer{ sizeof(VGeomCullParams), true, 16, "VGeom Cull CB P1" },
                ConstantBuffer{ sizeof(VGeomCullParams), true, 16, "VGeom Cull CB P2" }
            };
            std::unordered_map<VGeomBindingKey, Ref<BindingSet>, VGeomBindingKeyHash> bindingSets;
            bool fixedInitialized = false;
        };

        // Max-Z Hi-Z pyramid
        Ref<Texture> m_HiZMaxTexture;
        uint32_t m_HiZWidth = 0;
        uint32_t m_HiZHeight = 0;
        uint32_t m_HiZMipCount = 0;
        nri::PipelineLayout *m_HiZPipelineLayout = nullptr;
        nri::Pipeline *m_HiZPipeline = nullptr;
        std::array<Ref<ConstantBuffer>, kMaxHiZMips> m_HiZCBs;
        std::unordered_map<nri::Descriptor *, std::array<Ref<BindingSet>, kMaxHiZMips>> m_HiZBindingSets;

        // Mesh & Terrain Culling pipelines
        nri::PipelineLayout *m_MeshCullPipelineLayout = nullptr;
        nri::Pipeline *m_MeshCullPipeline = nullptr;
        nri::PipelineLayout *m_TerrainCullPipelineLayout = nullptr;
        nri::Pipeline *m_TerrainCullPipeline = nullptr;

        // Virtualized Geometry Culling pipeline
        nri::PipelineLayout *m_VGeomCullPipelineLayout = nullptr;
        nri::Pipeline *m_VGeomCullPipeline = nullptr;

        std::array<FrameBuffers, kFramesInFlight> m_FrameBuffers{};
        std::array<VGeomFrameBuffers, kFramesInFlight> m_VGeomFrameBuffers{};
    };
}

#endif
