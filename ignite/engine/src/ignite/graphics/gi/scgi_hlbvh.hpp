// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_SCGI_HLBVH_HPP
#define IGN_SCGI_HLBVH_HPP

#include "ignite/core/base.hpp"
#include "ignite/graphics/binding_set.hpp"
#include "ignite/graphics/buffers/constant_buffer.hpp"
#include "ignite/graphics/gi/scgi_types.hpp"

#include <NRI.h>
#include <glm/glm.hpp>
#include <array>
#include <cstdint>
#include <vector>

namespace ignite
{
    class Shader;

    // Phase 5 Compute HLBVH fallback & CPU Binned-SAH BLAS / Emissive CDF utilities.
    class IGN_API SCGIHLBVH
    {
    public:
        static constexpr uint32_t kMaxTLASInstances = kSCGIMaxPatchInstances; // 2048

        SCGIHLBVH() = default;
        ~SCGIHLBVH();

        SCGIHLBVH(const SCGIHLBVH &) = delete;
        SCGIHLBVH &operator=(const SCGIHLBVH &) = delete;

        void Shutdown();

        // Builds a compact CPU Binned-SAH BLAS for a submesh.
        // Leaves have triCount > 0 and reference outTriIndices[leftFirst .. leftFirst+triCount).
        // Internal nodes have triCount == 0 and children leftFirst, leftFirst + 1.
        static void BuildMeshBLAS(
            const std::vector<SCGIVertex> &verts,
            const std::vector<uint32_t> &indices,
            std::vector<SCGIBVHNode> &outNodes,
            std::vector<uint32_t> &outTriIndices);

        // Computes area, normalized PDF, and monotonic CDF over emissive triangles.
        static float BuildEmissiveCDF(std::vector<SCGIEmissiveTriGPU> &tris);

        // Dispatches GPU HLBVH TLAS construction (Morton codes -> Bitonic Sort -> Karras tree -> AABB refit).
        bool BuildTLAS(
            nri::CommandBuffer *cmd,
            nri::Descriptor *instanceAABBSRV,
            uint32_t instanceCount,
            const glm::vec3 &sceneBoundsMin,
            const glm::vec3 &sceneBoundsMax);

        nri::Buffer *GetTLASBuffer() const { return m_TLASNodesBuffer; }
        nri::Descriptor *GetTLASSRV() const { return m_TLASNodesSRV; }
        uint32_t GetRootNodeIndex() const { return m_RootNodeIndex; }
        bool IsReady() const { return m_TLASNodesSRV != nullptr; }

    private:
        struct alignas(16) HLBVHCB
        {
            glm::vec4 sceneMin{ 0.0f };     // xyz = boundsMin
            glm::vec4 sceneInvSize{ 1.0f }; // xyz = 1 / extent
            glm::uvec4 stageParams{ 0u };   // x = mode (0=morton,1=sort,2=karras,3=refit,4=init), y = j, z = k, w = 0
            glm::uvec4 counts{ 0u };        // x = instanceCount, y = paddedCount, zw = 0
        };

        void EnsureResources();
        void EnsurePipeline();
        void DestroyBuffers();

        nri::Buffer *m_MortonCodesBuffer = nullptr;
        nri::Descriptor *m_MortonCodesUAV = nullptr;
        nri::Buffer *m_SortedIndicesBuffer = nullptr;
        nri::Descriptor *m_SortedIndicesUAV = nullptr;
        nri::Buffer *m_TLASNodesBuffer = nullptr;
        nri::Descriptor *m_TLASNodesSRV = nullptr;
        nri::Descriptor *m_TLASNodesUAV = nullptr;
        nri::Buffer *m_RefitFlagsBuffer = nullptr;
        nri::Descriptor *m_RefitFlagsUAV = nullptr;

        BindingLayoutDesc m_Layout;
        nri::PipelineLayout *m_PipelineLayout = nullptr;
        nri::Pipeline *m_Pipeline = nullptr;
        Ref<Shader> m_Shader;

        // Ring-buffered per-dispatch CBs so multi-stage dispatches in the same command buffer
        // and across frames in flight never overwrite each other.
        static constexpr uint32_t kCBSlots = 4u;
        std::array<std::vector<Ref<ConstantBuffer>>, kCBSlots> m_StageCBs;
        uint32_t m_CBSlot = 0u;
        uint32_t m_RootNodeIndex = 0u;
    };
}

#endif
