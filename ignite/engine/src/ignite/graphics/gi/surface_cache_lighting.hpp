// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_SURFACE_CACHE_LIGHTING_HPP
#define IGN_SURFACE_CACHE_LIGHTING_HPP

#include "ignite/core/base.hpp"
#include "ignite/graphics/binding_set.hpp"
#include "ignite/graphics/buffers/constant_buffer.hpp"
#include "ignite/graphics/gi/global_sdf_clipmap.hpp"
#include "ignite/graphics/gi/scgi_types.hpp"
#include "ignite/graphics/gpu_data.hpp"

#include <NRI.h>
#include <array>
#include <cstdint>
#include <vector>

namespace ignite
{
    class SurfaceCacheAtlas;
    class GPUSceneBuffer;
    class GlobalSDFClipmap;
    class CascadedShadowMap;
    class FrameContext;
    class Shader;

    // Manages Surface Cache GI Phase 4 compute lighting passes:
    //   1. Direct lighting (world-space CSM / SDF sun shadow + local point/spot lights)
    //   2. Multi-bounce radiosity (quarter-res cosine-hemisphere SDF bounce + intra-tile filter)
    //   3. Combine: FinalRadiance = (Direct + Indirect) * (Albedo / PI) + Emissive
    class IGN_API SurfaceCacheLighting
    {
    public:
        static constexpr uint32_t kFramesInFlight = 3u;
        static constexpr uint32_t kMaxFullBlocks = 16384u;
        static constexpr uint32_t kMaxRadiosityBlocks = 1024u;

        SurfaceCacheLighting();
        ~SurfaceCacheLighting();

        SurfaceCacheLighting(const SurfaceCacheLighting &) = delete;
        SurfaceCacheLighting &operator=(const SurfaceCacheLighting &) = delete;

        void Shutdown();
        void Reset();

        // Pure CPU scheduler (unit-testable): prioritizes newly captured resident cards
        // (sets bit 0 in flags to reset radiosity history), then sweeps resident cards
        // round-robin up to maxTilesPerFrame. Expands mixed 32/64/128 tiles into 8x8 pixel
        // blocks and 8x8 quarter-res probe blocks.
        static void BuildTileBlockLists(
            const std::vector<GPUCardDesc> &cards,
            const std::vector<uint32_t> &newlyCapturedCards,
            uint32_t maxTilesPerFrame,
            uint32_t &inOutRoundRobinCursor,
            std::vector<SurfaceCacheBlockItem> &outFullBlocks,
            std::vector<SurfaceCacheBlockItem> &outRadiosityBlocks);

        void PrepareWorkItems(
            const GPUSceneBuffer &gpuScene,
            const SurfaceCacheAtlas &atlas,
            uint32_t maxTilesPerFrame,
            uint32_t frameSlot);

        void DispatchDirect(
            nri::CommandBuffer *cmd,
            SurfaceCacheAtlas &atlas,
            const GPUSceneBuffer &gpuScene,
            const GlobalSDFClipmap &globalSDF,
            const Scene_GPUData &sceneData,
            const GI_GPUData &giData,
            FrameContext *frameContext,
            CascadedShadowMap *csm,
            uint32_t localShadowRes,
            uint32_t shadowQualityLevel,
            uint64_t frameIndex,
            uint32_t frameSlot,
            bool clearAll);

        void DispatchRadiosity(
            nri::CommandBuffer *cmd,
            SurfaceCacheAtlas &atlas,
            const GPUSceneBuffer &gpuScene,
            const GlobalSDFClipmap &globalSDF,
            const GI_GPUData &giData,
            int32_t enableIBL,
            uint32_t raysPerProbe,
            uint64_t frameIndex,
            uint32_t frameSlot,
            bool clearAll);

        void DispatchCombine(
            nri::CommandBuffer *cmd,
            SurfaceCacheAtlas &atlas,
            uint32_t frameSlot,
            bool clearAll);

        uint32_t GetLastFullBlockCount(uint32_t frameSlot) const
        {
            return m_FrameWork[frameSlot % kFramesInFlight].fullBlockCount;
        }
        uint32_t GetLastRadiosityBlockCount(uint32_t frameSlot) const
        {
            return m_FrameWork[frameSlot % kFramesInFlight].radiosityBlockCount;
        }

    private:
        struct alignas(16) DirectCBData
        {
            GlobalSDFParamsGPU sdf{};
            glm::vec4 sunColor{ 0.0f };
            glm::vec4 sunDirection{ 0.0f };
            glm::ivec4 lightCounts{ 0, 0, -1, -1 };
            glm::uvec4 atlasIndices{ 0u };
            glm::uvec4 shadowParams{ 1024u, 1u, 0u, 0u };
        };

        struct alignas(16) RadiosityCBData
        {
            GlobalSDFParamsGPU sdf{};
            GPUTerrainSDFDesc terrain{};
            glm::vec4 skySH[9]{};
            glm::ivec4 skyParams{ -1, 1, 0, 4 };
            glm::uvec4 atlasIndices{ 0u };
            glm::uvec4 miscParams{ 0u };
        };

        struct alignas(16) CombineCBData
        {
            glm::uvec4 atlasIndices0{ 0u };
            glm::uvec4 atlasIndices1{ 0u };
        };

        struct UploadBlockBuffer
        {
            nri::Buffer *buffer = nullptr;
            nri::Descriptor *srv = nullptr;
            uint8_t *mapped = nullptr;
            uint32_t capacity = 0u;
        };

        struct FrameWorkBuffers
        {
            UploadBlockBuffer fullBlocks;
            UploadBlockBuffer radiosityBlocks;
            uint32_t fullBlockCount = 0u;
            uint32_t radiosityBlockCount = 0u;
        };

        void EnsurePipelines();
        bool EnsureUploadBuffer(UploadBlockBuffer &buf, uint32_t count, const char *debugName);
        void DestroyUploadBuffer(UploadBlockBuffer &buf);

        uint32_t m_RoundRobinCursor = 0u;
        std::vector<SurfaceCacheBlockItem> m_ScratchFullBlocks;
        std::vector<SurfaceCacheBlockItem> m_ScratchRadiosityBlocks;
        std::array<FrameWorkBuffers, kFramesInFlight> m_FrameWork{};

        BindingLayoutDesc m_DirectLayout;
        BindingLayoutDesc m_RadiosityLayout;
        BindingLayoutDesc m_CombineLayout;
        nri::PipelineLayout *m_DirectPipelineLayout = nullptr;
        nri::PipelineLayout *m_RadiosityPipelineLayout = nullptr;
        nri::PipelineLayout *m_CombinePipelineLayout = nullptr;
        nri::Pipeline *m_DirectPipeline = nullptr;
        nri::Pipeline *m_RadiosityPipeline = nullptr;
        nri::Pipeline *m_CombinePipeline = nullptr;

        Ref<Shader> m_DirectShader;
        Ref<Shader> m_RadiosityShader;
        Ref<Shader> m_CombineShader;

        // Separate CBs for clear vs tile pass so both can execute in the same command buffer without overwrite.
        std::array<Ref<ConstantBuffer>, kFramesInFlight> m_DirectCBs{};
        std::array<Ref<ConstantBuffer>, kFramesInFlight> m_DirectClearCBs{};
        std::array<Ref<ConstantBuffer>, kFramesInFlight> m_RadiosityCBs{};
        std::array<Ref<ConstantBuffer>, kFramesInFlight> m_RadiosityClearCBs{};
        std::array<Ref<ConstantBuffer>, kFramesInFlight> m_CombineCBs{};
        std::array<Ref<ConstantBuffer>, kFramesInFlight> m_CombineClearCBs{};

        nri::Descriptor *m_LinearClampSampler = nullptr;
        nri::Descriptor *m_LinearWrapSampler = nullptr;
        nri::Descriptor *m_ShadowSampler = nullptr;
    };
}

#endif
