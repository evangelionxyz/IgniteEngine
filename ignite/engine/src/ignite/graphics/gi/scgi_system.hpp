// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_SCGI_SYSTEM_HPP
#define IGN_SCGI_SYSTEM_HPP

#include "ignite/core/base.hpp"
#include "ignite/graphics/binding_set.hpp"
#include "ignite/graphics/buffers/constant_buffer.hpp"
#include "ignite/graphics/gi/scgi_patch_cache.hpp"
#include "ignite/graphics/gi/scgi_scene_accel.hpp"
#include "ignite/graphics/gi/scgi_types.hpp"
#include "ignite/graphics/gpu_data.hpp"

#include <NRI.h>
#include <glm/glm.hpp>
#include <array>
#include <cstdint>

namespace ignite
{
    class Texture;
    class Shader;
    class ICamera;
    class Scene;
    class AssetManager;
    class CascadedShadowMap;
    class FrameContext;

    // Runtime configuration passed from SceneRenderSettings into SCGISystem.
    struct SCGIRuntimeParams
    {
        float intensity = 1.0f;
        float temporalStability = 0.92f;
        float baseCellSize = 0.25f;
        float baseHalfExtent = 8.0f;
        float integrateScale = 1.0f;
        int32_t bounceCount = 2;          // 0..4
        uint32_t activeCascades = 4u;     // 2..4
        uint32_t raysPerPatch = 4u;       // 1..16
        uint32_t warmUpMultiplier = 4u;   // 1..4
        uint32_t defragBudget = 16384u;
        uint32_t evictionFrames = 20u;
        int32_t traceBackend = 0;         // 0 = Auto, 1 = RayQuery, 2 = Compute HLBVH
        uint64_t lightingHash = 0u;
        float totalDirectPower = 0.0f;
        bool enableRIS = true;
        bool enableEmissiveMIS = true;
        bool bouncePatchAlloc = true;
        bool spatialFilter = true;
        bool patchWarping = true;
        bool resolveHalfRes = false;
    };

    // Per-camera temporal/screen-space buffers for 5D Patch SCGI.
    class IGN_API SCGIViewState
    {
    public:
        SCGIViewState() = default;
        ~SCGIViewState();

        SCGIViewState(const SCGIViewState &) = delete;
        SCGIViewState &operator=(const SCGIViewState &) = delete;

        void Shutdown();
        void ResetTemporalHistory() { historyValid = false; }
        bool Resize(uint32_t renderWidth, uint32_t renderHeight, float integrateScale, bool resolveHalfRes);

        bool IsInitialized() const { return initialized && diffuseOutput != nullptr; }

        std::array<Ref<Texture>, 2> quarterIrradiance{};
        std::array<Ref<Texture>, 2> quarterHistory{};
        std::array<Ref<Texture>, 2> quarterDepthNormal{};
        Ref<Texture> diffuseOutput;

        uint32_t renderWidth = 0u;
        uint32_t renderHeight = 0u;
        uint32_t resolveWidth = 0u;
        uint32_t resolveHeight = 0u;
        uint32_t outWidth = 0u;
        uint32_t outHeight = 0u;
        float lastIntegrateScale = 1.0f;
        bool lastHalfRes = false;
        uint32_t historyPingPong = 0u;
        uint32_t finalResolveSlot = 0u;
        glm::vec3 prevCameraPos{ 0.0f };
        bool historyValid = false;
        bool layoutsInitialized = false;
        bool initialized = false;
    };

    // Orchestrates all 5D World-Space Patch SCGI compute passes (Phases 0-5).
    class IGN_API SCGISystem
    {
    public:
        static constexpr uint32_t kMaxBounceIters = 3u;

        SCGISystem() = default;
        ~SCGISystem();

        SCGISystem(const SCGISystem &) = delete;
        SCGISystem &operator=(const SCGISystem &) = delete;

        void Initialize();
        void Shutdown();
        void ResetWorldCache();

        bool UseRayQuery(int32_t traceBackendPref) const;
        bool IsRayQueryCapable() const { return m_SceneAccel.IsRayQueryCapable(); }
        bool IsLastFrameRayQuery() const { return m_LastUsedRayQuery; }
        const SCGIPatchCache &GetPatchCache() const { return m_PatchCache; }
        const SCGISceneAccel &GetSceneAccel() const { return m_SceneAccel; }

        // Pass 0: Geometry pool, BLAS/TLAS (RayQuery) or HLBVH TLAS, emissive CDF
        void DispatchAccelUpdate(
            nri::CommandBuffer *cmd,
            Scene *scene,
            AssetManager *assetManager,
            const glm::vec3 &cameraPos,
            const SCGIRuntimeParams &params,
            uint32_t frameSlot);

        // Pass 1 & 2: Quarter-res 5D patch allocation + rolling defrag/eviction
        void DispatchPatchAllocAndDefrag(
            nri::CommandBuffer *cmd,
            const Ref<Texture> &depthTex,
            const Ref<Texture> &normalTex,
            ICamera *camera,
            const glm::mat4 &projection,
            uint32_t fullWidth,
            uint32_t fullHeight,
            uint64_t frameIndex,
            const SCGIRuntimeParams &params);

        // Pass 3: Light-to-Scene ray pass populating RIS hit pool for point/spot lights
        void DispatchLightHitPool(
            nri::CommandBuffer *cmd,
            const Scene_GPUData &sceneData,
            FrameContext *frameContext,
            uint64_t frameIndex,
            uint32_t frameSlot,
            const SCGIRuntimeParams &params);

        // Pass 4 & 5: Patch ray trace + world-space temporal EMA & 3x3x3 spatial filter
        // Runs 1..3 feedback iterations based on params.bounceCount (0..4).
        void DispatchTraceAndFilter(
            nri::CommandBuffer *cmd,
            const Scene_GPUData &sceneData,
            const GI_GPUData &giData,
            FrameContext *frameContext,
            CascadedShadowMap *csm,
            const glm::vec3 &cameraPos,
            uint64_t frameIndex,
            uint32_t frameSlot,
            const SCGIRuntimeParams &params);

        // Pass 6: Quarter/Half-res resolve with tangent-plane IGN Patch Warping
        void DispatchScreenResolve(
            nri::CommandBuffer *cmd,
            SCGIViewState &view,
            const Ref<Texture> &depthTex,
            const Ref<Texture> &normalTex,
            ICamera *camera,
            const glm::mat4 &projection,
            const Scene_GPUData &sceneData,
            const GI_GPUData &giData,
            uint64_t frameIndex,
            const SCGIRuntimeParams &params);

        // Pass 7: Temporal reprojection + 2-pass À-Trous spatial filter
        void DispatchScreenDenoise(
            nri::CommandBuffer *cmd,
            SCGIViewState &view,
            ICamera *camera,
            const glm::mat4 &projection,
            const glm::mat4 &prevViewProj,
            bool prevViewProjValid,
            const SCGIRuntimeParams &params);

        // Pass 8: Joint bilateral 2x2 (+3x3 corner fallback) upsample -> bindless diffuseOutput
        void DispatchScreenUpsample(
            nri::CommandBuffer *cmd,
            SCGIViewState &view,
            const Ref<Texture> &depthTex,
            const Ref<Texture> &normalTex,
            ICamera *camera,
            const glm::mat4 &projection);

        // Debug visualization (modes 13..17)
        void DispatchDebugView(
            nri::CommandBuffer *cmd,
            const SCGIViewState *view,
            const Ref<Texture> &depthTex,
            const Ref<Texture> &normalTex,
            const Ref<Texture> &outTexture,
            ICamera *camera,
            const glm::mat4 &projection,
            int32_t renderMode,
            uint32_t frameSlot,
            const SCGIRuntimeParams &params);

    private:
        struct alignas(16) LightPoolCB
        {
            GPUTerrainSDFDesc terrain{};
            glm::uvec4 counts{ 0u }; // x=numPoint, y=numSpot, z=raysPerLight, w=frameIndex
            glm::uvec4 sceneInfo{ 0u }; // x=instanceCount, y=tlasRootNode, z=maxPool, w=0
        };

        struct alignas(16) PatchTraceCB
        {
            GPUTerrainSDFDesc terrain{};
            glm::vec4 sunColor{ 0.0f };
            glm::vec4 sunDirection{ 0.0f };
            glm::vec4 skySH[9]{};
            glm::ivec4 skyParams{ -1, 1, 0, 0 }; // x=cubeIdx, y=mips, z=enableIBL, w=hasCSM
            glm::vec4 camPosAndHalfExtent{ 0.0f };
            glm::vec4 cellAndPower{ 0.25f, 64.0f, 0.0f, 1.0f }; // x=baseCellSize, y=maxTraceDist, z=totalEmissivePower, w=bounceScale
            glm::uvec4 rayCounts{ 4u, 4u, 8u, 0u };             // x=raysPerPatch, y=warmUpMult, z=risCandidates, w=frameIndex
            glm::uvec4 sceneCounts{ 0u };                       // x=instanceCount, y=tlasRootNode, z=emissiveTriCount, w=bounceCount
            glm::uvec4 flagsAndLights{ 0u };                    // x=activeCascades, y=gatherFlags, z=numPointLights, w=numSpotLights
        };

        struct alignas(16) PatchFilterCB
        {
            glm::vec4 camPosAndHalfExtent{ 0.0f };
            glm::vec4 cellAndStability{ 0.25f, 0.92f, 0.0f, 0.0f }; // x=baseCellSize, y=temporalStability, z=alphaMin, w=fireflyClamp
            glm::uvec4 flags{ 0u }; // x=activeCascades, y=spatialFilter, z=iterIdx, w=frameIndex
        };

        struct alignas(16) ScreenResolveCB
        {
            glm::mat4 projInv{ 1.0f };
            glm::mat4 viewInv{ 1.0f };
            glm::vec4 camPosAndHalfExtent{ 0.0f };
            glm::vec4 skySH[9]{};
            glm::ivec4 skyParams{ -1, 1, 0, 0 }; // x=cubeIdx, y=mips, z=enableIBL, w=patchWarping
            glm::uvec4 resInfo{ 1u }; // xy=resolveW/H, zw=fullW/H
            glm::vec4 cellAndIntensity{ 0.25f, 1.0f, 0.0f, 0.0f }; // x=baseCellSize, y=intensity
            glm::uvec4 frameAndCascades{ 4u, 0u, 0u, 0u };         // x=activeCascades, y=frameIndex
        };

        struct alignas(16) ScreenDenoiseCB
        {
            glm::mat4 prevViewProj{ 1.0f };
            glm::mat4 viewInv{ 1.0f };
            glm::mat4 projInv{ 1.0f };
            glm::vec4 prevCamPos{ 0.0f };
            glm::uvec4 resAndMode{ 1u }; // xy=resolveW/H, z=mode(0=temporal,1=atrous), w=stepSize
            glm::vec4 temporalParams{ 0.15f, 0.0f, 0.0f, 0.0f }; // x=alpha, y=historyValid, zw=invRes
        };

        struct alignas(16) ScreenUpsampleCB
        {
            glm::mat4 projInv{ 1.0f };
            glm::mat4 viewInv{ 1.0f };
            glm::uvec4 outAndFullRes{ 1u };
            glm::uvec4 resolveRes{ 1u };
        };

        struct alignas(16) DebugViewCB
        {
            glm::mat4 projInv{ 1.0f };
            glm::mat4 viewInv{ 1.0f };
            glm::vec4 camPosAndMode{ 0.0f }; // xyz=camPos, w=mode(13..17)
            glm::uvec4 outResAndFlags{ 1u }; // xy=outW/H, z=instanceCount, w=tlasRootNode
            glm::vec4 cellAndHalfExtent{ 0.25f, 8.0f, 1.0f, 0.0f }; // x=baseCellSize, y=baseHalfExtent, z=intensity, w=0
            glm::uvec4 cascadeInfo{ 4u, 0u, 0u, 0u };               // x=activeCascades
            GPUTerrainSDFDesc terrain{};
        };

        void EnsurePipelines();
        void DestroyPipelines();
        void EnsurePoolBuffers();
        void UpdateLightingChangeState(const SCGIRuntimeParams &params);

        bool m_Initialized = false;
        bool m_LastUsedRayQuery = false;
        uint64_t m_LastLightingHash = 0u;
        float m_LastTotalDirectPower = -1.0f;
        float m_LastTotalLightingPower = -1.0f;
        uint32_t m_ZeroBounceFrames = 0u;
        uint32_t m_LightingAdaptFrames = 0u;

        SCGISceneAccel m_SceneAccel;
        SCGIPatchCache m_PatchCache;

        // Shared RIS light hit pool
        nri::Buffer *m_LightHitPoolBuf = nullptr;
        nri::Descriptor *m_LightHitPoolSRV = nullptr;
        nri::Descriptor *m_LightHitPoolUAV = nullptr;
        nri::Buffer *m_LightHitCountBuf = nullptr;
        nri::Descriptor *m_LightHitCountSRV = nullptr;
        nri::Descriptor *m_LightHitCountUAV = nullptr;

        // Samplers
        nri::Descriptor *m_LinearClampSampler = nullptr;
        nri::Descriptor *m_ShadowSampler = nullptr;

        // Layouts & Pipelines (RT = inline RayQuery, BVH = Compute HLBVH fallback)
        BindingLayoutDesc m_LightPoolRTLayout, m_LightPoolBVHLayout;
        BindingLayoutDesc m_PatchTraceRTLayout, m_PatchTraceBVHLayout;
        BindingLayoutDesc m_PatchFilterLayout;
        BindingLayoutDesc m_ScreenResolveLayout;
        BindingLayoutDesc m_ScreenDenoiseLayout;
        BindingLayoutDesc m_ScreenUpsampleLayout;
        BindingLayoutDesc m_DebugViewRTLayout, m_DebugViewBVHLayout;

        nri::PipelineLayout *m_LightPoolRTPL = nullptr, *m_LightPoolBVHPL = nullptr;
        nri::PipelineLayout *m_PatchTraceRTPL = nullptr, *m_PatchTraceBVHPL = nullptr;
        nri::PipelineLayout *m_PatchFilterPL = nullptr;
        nri::PipelineLayout *m_ScreenResolvePL = nullptr;
        nri::PipelineLayout *m_ScreenDenoisePL = nullptr;
        nri::PipelineLayout *m_ScreenUpsamplePL = nullptr;
        nri::PipelineLayout *m_DebugViewRTPL = nullptr, *m_DebugViewBVHPL = nullptr;

        nri::Pipeline *m_LightPoolRTPipe = nullptr, *m_LightPoolBVHPipe = nullptr;
        nri::Pipeline *m_PatchTraceRTPipe = nullptr, *m_PatchTraceBVHPipe = nullptr;
        nri::Pipeline *m_PatchFilterPipe = nullptr;
        nri::Pipeline *m_ScreenResolvePipe = nullptr;
        nri::Pipeline *m_ScreenDenoisePipe = nullptr;
        nri::Pipeline *m_ScreenUpsamplePipe = nullptr;
        nri::Pipeline *m_DebugViewRTPipe = nullptr, *m_DebugViewBVHPipe = nullptr;

        Ref<Shader> m_LightPoolRTShader, m_LightPoolBVHShader;
        Ref<Shader> m_PatchTraceRTShader, m_PatchTraceBVHShader;
        Ref<Shader> m_PatchFilterShader;
        Ref<Shader> m_ScreenResolveShader;
        Ref<Shader> m_ScreenDenoiseShader;
        Ref<Shader> m_ScreenUpsampleShader;
        Ref<Shader> m_DebugViewRTShader, m_DebugViewBVHShader;

        static constexpr uint32_t kCBSlots = 8u; // >= ISceneRenderer::m_CommandBufferSlots (6)
        uint32_t m_CBSlot = 0u;

        std::array<Ref<ConstantBuffer>, kCBSlots> m_LightPoolCBs{};
        std::array<std::array<Ref<ConstantBuffer>, kMaxBounceIters>, kCBSlots> m_PatchTraceCBs{};
        std::array<std::array<Ref<ConstantBuffer>, kMaxBounceIters * 3u>, kCBSlots> m_PatchFilterCBs{};
        std::array<Ref<ConstantBuffer>, kCBSlots> m_ScreenResolveCBs{};
        std::array<std::array<Ref<ConstantBuffer>, 5>, kCBSlots> m_ScreenDenoiseCBs{}; // temporal + atrous1 + atrous2 + atrous4 + atrous8
        std::array<Ref<ConstantBuffer>, kCBSlots> m_ScreenUpsampleCBs{};
        std::array<Ref<ConstantBuffer>, kCBSlots> m_DebugViewCBs{};
    };
}

#endif
