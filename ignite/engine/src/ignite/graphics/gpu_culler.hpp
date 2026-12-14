// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_GPU_CULLER_HPP
#define IGN_GPU_CULLER_HPP

#include "ignite/core/base.hpp"
#include "ignite/graphics/texture.hpp"
#include "ignite/graphics/buffers/constant_buffer.hpp"
#include "ignite/graphics/binding_cache.hpp"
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

        Ref<Texture> GetHiZTexture() const { return m_HiZMaxTexture; }
        nri::Buffer *GetDrawArgsBuffer(uint32_t frameSlot) const;
        nri::Descriptor *GetVisibleObjectIndicesSRV(uint32_t frameSlot) const;
        nri::PipelineLayout *GetTerrainCullPipelineLayout() const { return m_TerrainCullPipelineLayout; }
        nri::Pipeline *GetTerrainCullPipeline() const { return m_TerrainCullPipeline; }

    private:
        bool EnsureHiZResources(uint32_t depthWidth, uint32_t depthHeight);
        bool EnsureCullPipelines();
        bool EnsureFrameBuffers(uint32_t frameSlot, size_t instanceCount, size_t batchCount);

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

        std::array<FrameBuffers, kFramesInFlight> m_FrameBuffers{};
    };
}

#endif
