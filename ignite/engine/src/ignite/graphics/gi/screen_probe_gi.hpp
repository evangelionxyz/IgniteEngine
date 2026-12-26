// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_SCREEN_PROBE_GI_HPP
#define IGN_SCREEN_PROBE_GI_HPP

#include "ignite/core/base.hpp"
#include "ignite/graphics/binding_set.hpp"
#include "ignite/graphics/buffers/constant_buffer.hpp"
#include "ignite/graphics/gi/global_sdf_clipmap.hpp"
#include "ignite/graphics/gi/scgi_types.hpp"
#include "ignite/graphics/gpu_data.hpp"

#include <NRI.h>
#include <glm/glm.hpp>
#include <array>
#include <cstdint>
#include <vector>

namespace ignite
{
    class Texture;
    class Shader;
    class ICamera;
    class GPUSceneBuffer;
    class SurfaceCacheAtlas;
    class GlobalSDFClipmap;
    class GPUTimer;

    struct ScreenProbeConfig
    {
        uint32_t tileSize = 16u;
        uint32_t octWidth = 8u;
        uint32_t octHeight = 4u;
        uint32_t hizMaxSteps = 20u;
        uint32_t sdfMaxSteps = 32u;
        float integrateScale = 1.0f;

        bool operator==(const ScreenProbeConfig &) const = default;
    };

    // Per-camera hybrid Screen Probe Final Gather pipeline:
    //   1. Place jittered screen probes per tile (depth/normal prepass)
    //   2. Trace upper-hemisphere octahedral rays (Min-Z Hi-Z + prevSceneColor -> Global SDF + SurfaceCache -> Sky)
    //   3. Spatial neighbor gather + world-space L2 SH projection + temporal accumulation
    //   4. Bilateral depth/normal upsample -> bindless E/PI diffuse irradiance texture
    class IGN_API ScreenProbeGI
    {
    public:
        ScreenProbeGI() = default;
        ~ScreenProbeGI();

        ScreenProbeGI(const ScreenProbeGI &) = delete;
        ScreenProbeGI &operator=(const ScreenProbeGI &) = delete;

        void Shutdown();
        void ResetHistory();
        bool Resize(uint32_t renderWidth, uint32_t renderHeight, const ScreenProbeConfig &config);

        void Build(
            nri::CommandBuffer *cmd,
            const Ref<Texture> &depthTexture,
            const Ref<Texture> &normalTexture,
            const Ref<Texture> &minZHiZTexture,
            uint32_t minZHiZMipCount,
            const Ref<Texture> &prevSceneColor,
            bool prevSceneColorValid,
            ICamera *camera,
            const glm::mat4 &projection,
            const glm::mat4 &prevViewProj,
            bool prevViewProjValid,
            const GPUSceneBuffer &gpuScene,
            const SurfaceCacheAtlas &atlas,
            const GlobalSDFClipmap &globalSDF,
            const GI_GPUData &giData,
            int32_t enableIBL,
            uint64_t frameIndex,
            uint32_t frameSlot,
            GPUTimer *gpuTimer = nullptr);

        // Pure CPU hemisphere-octahedral L2 SH projection mirroring gi_sc_probe_filter.compute.hlsl
        // (for white-furnace & cosine-lobe unit tests).
        static void ProjectHemisphereToSHL2(
            const std::vector<glm::vec3> &radianceSamples,
            uint32_t octWidth,
            uint32_t octHeight,
            const glm::vec3 &probeNormal,
            glm::vec4 outCoeff[9]);

        Ref<Texture> GetDiffuseOutput() const { return m_DiffuseOutput; }
        Ref<Texture> GetProbeRadianceAtlas() const { return m_ProbeRadianceAtlas; }
        nri::Descriptor *GetCurrProbeHeaderSRV() const { return m_HeaderSRV[m_CurrPingPong]; }

        uint32_t GetProbeGridW() const { return m_ProbeGridW; }
        uint32_t GetProbeGridH() const { return m_ProbeGridH; }
        const ScreenProbeConfig &GetConfig() const { return m_Config; }
        bool IsInitialized() const { return m_Initialized && m_DiffuseOutput != nullptr; }

    private:
        struct alignas(16) PlaceCB
        {
            glm::mat4 projInv{ 1.0f };
            glm::mat4 viewInv{ 1.0f };
            glm::uvec4 fullResAndGrid{ 1u };
            glm::uvec4 tileAndFrame{ 16u, 0u, 0u, 0u };
        };

        struct alignas(16) TraceCB
        {
            glm::mat4 projection{ 1.0f };
            glm::mat4 projectionInv{ 1.0f };
            glm::mat4 viewInv{ 1.0f };
            glm::mat4 prevViewProj{ 1.0f };
            GlobalSDFParamsGPU sdf{};
            GPUTerrainSDFDesc terrain{};
            glm::vec4 skySH[9]{};
            glm::ivec4 skyParams{ -1, 1, 0, 0 }; // x=skyCube, y=mips, z=enableIBL, w=prevSceneColorValid
            glm::uvec4 gridAndOct{ 1u };        // x=gridW, y=gridH, z=octW, w=octH
            glm::uvec4 resAndSteps{ 1u };       // x=fullW, y=fullH, z=hizSteps, w=sdfSteps
            glm::uvec4 hizAndFrame{ 1u };       // x=hizW, y=hizH, z=maxHiZMip, w=frameIndex
            glm::uvec4 atlasIndices{ 0u };      // x=finalRadIdx, y=depthAtlasIdx, z=0, w=0
            glm::vec4 cameraPlanes{ 0.1f, 500.0f, 0.0f, 0.0f };
        };

        struct alignas(16) ProjectCB
        {
            glm::uvec4 gridAndOct{ 1u };
            glm::uvec4 frameInfo{ 0u };
        };

        struct alignas(16) FilterCB
        {
            glm::mat4 prevViewProj{ 1.0f };
            glm::uvec4 gridAndOct{ 1u };
            glm::uvec4 flagsAndFrame{ 0u }; // x=historyValid, y=frameIndex, z=0, w=0
            glm::uvec4 fullResAndTile{ 1u }; // xy=fullW/fullH, z=tileSize, w=0
        };

        struct alignas(16) IntegrateCB
        {
            glm::mat4 projInv{ 1.0f };
            glm::mat4 viewInv{ 1.0f };
            glm::uvec4 outAndFullRes{ 1u }; // x=outW, y=outH, z=fullW, w=fullH
            glm::uvec4 gridAndTile{ 1u };   // x=gridW, y=gridH, z=tileSize, w=0
            glm::vec4 invOutRes{ 1.0f };
        };

        void CreateResources();
        void DestroyResources();
        void EnsurePipelines();
        void DestroyPipelines();

        ScreenProbeConfig m_Config{};
        uint32_t m_RenderWidth = 0u;
        uint32_t m_RenderHeight = 0u;
        uint32_t m_ProbeGridW = 0u;
        uint32_t m_ProbeGridH = 0u;
        uint32_t m_ProbeCount = 0u;
        uint32_t m_CurrPingPong = 0u;
        bool m_Initialized = false;
        bool m_HistoryValid = false;

        std::array<nri::Buffer *, 2> m_HeaderBuffers{ nullptr, nullptr };
        std::array<nri::Descriptor *, 2> m_HeaderSRV{ nullptr, nullptr };
        std::array<nri::Descriptor *, 2> m_HeaderUAV{ nullptr, nullptr };

        std::array<nri::Buffer *, 2> m_SHBuffers{ nullptr, nullptr };
        std::array<nri::Descriptor *, 2> m_SHSRV{ nullptr, nullptr };
        std::array<nri::Descriptor *, 2> m_SHUAV{ nullptr, nullptr };

        nri::Buffer *m_RawSHBuffer = nullptr;
        nri::Descriptor *m_RawSHSRV = nullptr;
        nri::Descriptor *m_RawSHUAV = nullptr;

        Ref<Texture> m_ProbeRadianceAtlas;
        Ref<Texture> m_DiffuseOutput;

        BindingLayoutDesc m_PlaceLayout;
        BindingLayoutDesc m_TraceLayout;
        BindingLayoutDesc m_ProjectLayout;
        BindingLayoutDesc m_FilterLayout;
        BindingLayoutDesc m_IntegrateLayout;

        nri::PipelineLayout *m_PlacePipelineLayout = nullptr;
        nri::PipelineLayout *m_TracePipelineLayout = nullptr;
        nri::PipelineLayout *m_ProjectPipelineLayout = nullptr;
        nri::PipelineLayout *m_FilterPipelineLayout = nullptr;
        nri::PipelineLayout *m_IntegratePipelineLayout = nullptr;

        nri::Pipeline *m_PlacePipeline = nullptr;
        nri::Pipeline *m_TracePipeline = nullptr;
        nri::Pipeline *m_ProjectPipeline = nullptr;
        nri::Pipeline *m_FilterPipeline = nullptr;
        nri::Pipeline *m_IntegratePipeline = nullptr;

        Ref<Shader> m_PlaceShader;
        Ref<Shader> m_TraceShader;
        Ref<Shader> m_ProjectShader;
        Ref<Shader> m_FilterShader;
        Ref<Shader> m_IntegrateShader;

        Ref<ConstantBuffer> m_PlaceCB;
        Ref<ConstantBuffer> m_TraceCB;
        Ref<ConstantBuffer> m_ProjectCB;
        Ref<ConstantBuffer> m_FilterCB;
        Ref<ConstantBuffer> m_IntegrateCB;

        nri::Descriptor *m_LinearClampSampler = nullptr;
        nri::Descriptor *m_LinearWrapSampler = nullptr;
    };
}

#endif
