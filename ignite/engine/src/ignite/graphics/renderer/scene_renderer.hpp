// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_SCENE_RENDERER_HPP
#define IGN_SCENE_RENDERER_HPP

#include "ignite/core/base.hpp"
#include "iscene_renderer.hpp"
#include "ignite/graphics/hash_keys.hpp"
#include "ignite/graphics/render_graph.hpp"
#include "ignite/graphics/gpu_culler.hpp"
#include "ignite/graphics/virtual_geometry_pool.hpp"
#include "ignite/graphics/renderer/debug/debug_renderer.hpp"
#include "ignite/graphics/gpu_timer.hpp"
#include "ignite/graphics/gtao.hpp"
#include "ignite/graphics/min_z_hiz.hpp"
#include "ignite/graphics/ssr.hpp"
#include "ignite/graphics/gi/scgi_system.hpp"
#include "ignite/graphics/auto_exposure.hpp"
#include "ignite/graphics/fsr_upscaler.hpp"
#include "volumetric_fog.hpp"
#include "volumetric_clouds.hpp"
#include "ignite/graphics/gi/ibl_prefilter.hpp"
#include "ignite/graphics/gi/irradiance_volume.hpp"
#include "ignite/graphics/gi/reflection_probe_set.hpp"
#include "ignite/graphics/gi/sh.hpp"
#include "batch_builder.hpp"
#include "frame_packet.hpp"
#include "ignite/terrain/terrain_renderer.hpp"
#include "ignite/terrain/terrain_editor.hpp"
#include "ignite/scene/icamera.hpp"
#include <entt/entt.hpp>
#include <array>

namespace ignite
{
    class Entity;
    class WidgetRenderer;
    class SkeletalMeshComponent;

    struct CameraWidgetInputState
    {
        uint32_t mouseX = 0;
        uint32_t mouseY = 0;
        bool hovered = false;
        bool useOverride = false;
    };

    struct RenderPlan
    {
        bool hasMeshes = false;
        bool has2D = false;
        bool hasTerrain = false;
        bool hasEnvironment = false;
        bool hasParticles = false;
        bool hasVfx = false;
        bool hasTrails = false;
        bool hasWidgets = false;
        bool hasScreenText = false;
        bool hasActiveShadows = false;
        bool requiresObjectId = false;
        bool requiresDebugOverlay = false;
        bool requiresGrid = false;
        bool requiresGizmo = false;
        bool requiresBloom = false;
        bool requiresSSAO = false;
        bool isGameCamera = false;

        bool HasRenderables() const
        {
            return hasMeshes || has2D || hasTerrain || hasEnvironment || hasParticles || hasVfx || hasTrails;
        }

        bool IsEmptyScene() const
        {
            return !HasRenderables() && !hasWidgets && !hasScreenText && !requiresDebugOverlay && !requiresObjectId && !requiresGizmo;
        }
    };

    struct CameraRenderTarget
    {
        Ref<RenderTarget> sceneRT;         // MSAA render target (sampleCount > 1) or regular
        Ref<RenderTarget> sceneResolvedRT; // Single-sample resolve target (only used when MSAA is active)
        Ref<RenderTarget> selectionRT;     // Single-sample selected-object ID mask for outlines
        Ref<RenderTarget> widgetRT;
        Ref<RenderTarget> gizmoRT;
        Ref<RenderTarget> objectIdResolveRT; // Single-sample R32_UINT object-ID resolve (MSAA picking)
        Ref<RenderTarget> compositeRT;
        Ref<RenderTarget> debugRT;
        Ref<RenderTarget> taaHistoryRT[2];
        Ref<RenderTarget> depthPrepassRT;  // RG16F octahedral view-normal + shared scene depth (prepass)
        Ref<Texture> prevSceneColor;       // Single-sample previous frame HDR scene color for SSR
        Ref<AutoExposure> autoExposure;    // Per-camera GPU luminance histogram + eye adaptation
        Ref<FSRUpscaler> fsrUpscaler;      // Per-camera FidelityFX FSR3 upscaler via NRI
        Ref<VolumetricFogSystem> volumetricFog;     // Per-camera Froxel volumetric fog
        Ref<VolumetricClouds> volumetricClouds;     // Per-camera raymarched volumetric clouds
        Ref<MinZHiZPyramid> minZHiZ;       // Shared per-camera half-res Min-Z Hi-Z pyramid (SSR + SCGI)
        Ref<SCGIViewState> scgiViewState;  // Per-camera 5D World-Space Patch SCGI buffers
        Ref<GPUCuller> gpuCuller;          // Per-camera HiZ + indirect batch culler (avoids cross-viewport thrashing)

        // Per-camera Virtualized Geometry visibility buffer targets
        Ref<Texture> vgeomVisTex;          // R32_UINT (RT + UAV)
        Ref<RenderTarget> vgeomVisRT;      // vgeomVisTex + shared 1x scene/prepass depth
        Ref<Texture> vgeomOverdrawTex;     // R32_UINT (UAV, allocated lazily for Mode 23)
        nri::Buffer *vgeomSWVisBuffer = nullptr;
        nri::Descriptor *vgeomSWVisUAV = nullptr;
        nri::Descriptor *vgeomSWVisSRV = nullptr;
        uint32_t vgeomSWVisWidth = 0;
        uint32_t vgeomSWVisHeight = 0;
        bool vgeomPrevHiZValid = false;

        glm::mat4 prevViewProj = glm::mat4(1.0f);
        glm::mat4 currUnjitteredViewProj = glm::mat4(1.0f);
        glm::mat4 taaPrevUnjitteredViewProj = glm::mat4(1.0f);
        glm::vec2 taaCurrJitterUV = glm::vec2(0.0f);
        glm::vec2 taaPrevJitterUV = glm::vec2(0.0f);

        bool prevSceneColorValid = false;
        bool ssrHistoryValid = false;
        bool prevViewProjValid = false;
        glm::vec3 prevCameraPos = glm::vec3(0.0f);
        glm::vec3 prevCameraForward = glm::vec3(0.0f, 0.0f, -1.0f);
        uint32_t prepassEffectSlotCursor = 0;

        bool taaHistoryValid = false;
        int msaaSampleCount = 1;           // Tracks the current MSAA sample count (1 = no MSAA)
        RenderPlan previousPlan;
        std::array<Ref<ConstantBuffer>, 4> compositePostProcessBuffers;
        uint32_t compositePostProcessSlot = 0;
        std::array<Ref<ConstantBuffer>, 4> overlayCompositeBuffers;
        uint32_t overlayCompositeSlot = 0;
        Ref<ConstantBuffer> screenCameraBuffer;
        float dpiScale = 1.0f;
        bool hasDpiScaleOverride = false;
    };

    enum class WorldIconKind : uint8_t
    {
        Camera = 0,
        DirectionalLight,
        PointLight,
        SpotLight,
        PointLight2D,
        IrradianceVolume,
        ReflectionProbe,
        NavMesh,
        WorldEnvironment,
        AudioSource
    };

    struct WorldIconEntry
    {
        entt::entity entity = entt::null;
        UUID uuid = UUID(0);
        glm::vec3 worldPos = glm::vec3(0.0f);
        float worldSize = 0.75f;
        glm::vec4 tintColor = glm::vec4(1.0f);
        WorldIconKind kind = WorldIconKind::Camera;
        bool selected = false;
    };

    class IGN_API SceneRenderer : public ISceneRenderer
    {
    public:
        SceneRenderer();
        ~SceneRenderer();

        void BeginFrame();
        void SetActiveScene(const Ref<Scene> &scene);
        void ResetTemporalHistory(ICamera *camera = nullptr);

        void Render(ICamera *camera, FrameContext *frameContext, bool drawDebug, RenderTarget *targetFramebuffer = nullptr);

        void SetCameraWidgetMousePosition(ICamera *camera, uint32_t mouseX, uint32_t mouseY, bool hovered);
        void SetCameraDpiScale(ICamera *camera, float dpiScale);
        float GetCameraDpiScale(ICamera *camera) const;
        void SetEditorWidgetMousePosition(uint32_t mouseX, uint32_t mouseY, bool hovered);
        void SetGameplayWidgetMousePosition(uint32_t mouseX, uint32_t mouseY, bool hovered);

        virtual void ResizeFramebuffer(ICamera *camera, uint32_t width, uint32_t height) override;
        void SetFillMode(nri::FillMode mode);

        void SetSelectedEntity(const Entity &entity);
        void UnselectEntity(const Entity &entity);
        void ClearSelectedEntities();

        void SetSelectionOutlineColor(const glm::vec4 &color) { m_SelectionOutlineColor = color; }
        const glm::vec4 &GetSelectionOutlineColor() const { return m_SelectionOutlineColor; }

        int GetRenderMode() const { return m_SceneGPUData.renderMode; }
        void SetRenderMode(int renderMode) { m_SceneGPUData.renderMode = renderMode; }

        int GetDebugShadowMode() const { return m_SceneGPUData.debugShadow; }
        void SetDebugShadowMode(int debugShadow) { m_SceneGPUData.debugShadow = debugShadow; }

        using DebugProbeGPU = gi::DebugProbeGPU;

        void SetDebugProbes(std::vector<DebugProbeGPU> probes);
        void ClearDebugProbes();

        void SetIrradianceVolume(const Ref<IrradianceVolume> &volume, const std::string &sourcePath = "");
        void ClearIrradianceVolume();
        Ref<IrradianceVolume> GetIrradianceVolume() const { return m_ActiveIrradianceVolume; }

        void SetReflectionProbeSet(const Ref<ReflectionProbeSet> &probeSet);
        void ClearReflectionProbeSet();
        Ref<ReflectionProbeSet> GetReflectionProbeSet() const { return m_ActiveReflectionProbeSet; }

        virtual Ref<Texture> GetEnvironmentMapColorTexture() override;
        virtual Ref<Texture> GetCascadedShadowMapDepthTexture() override;

        virtual Ref<CascadedShadowMap> GetCascadedShadowMap() override;
        Ref<Renderer2D> &GetRenderer2D() { return m_Renderer2D; }
        Ref<TerrainRenderer> &GetTerrainRenderer() { return m_TerrainRenderer; }
        void SetTerrainBrushPreview(const TerrainBrushPreview &preview) { m_TerrainBrushPreview = preview; }
        virtual void SetPrefabIsolationMode(bool enabled) override { m_IsPrefabIsolationMode = enabled; }

        Ref<CameraRenderTarget> GetRenderTarget(ICamera *camera);

        SCGISystem *GetSCGISystem() const { return m_SCGISystem.get(); }
        VirtualGeometryPool *GetVirtualGeometryPool() const { return m_VirtualGeometryPool.get(); }
        uint32_t GetVGeomLastCandidateCount() const { return m_VGeomLastCandidateCount; }
        void PreallocateGPUData(nri::CommandBuffer *cmd, FrameContext *frameContext);
        void ReleaseProjectResources();
        const FramePacket &GetLastFramePacket() const { return m_FramePacket; }
        DebugRenderer &GetDebugRenderer() { return m_DebugRenderer; }
        const DebugRenderer &GetDebugRenderer() const { return m_DebugRenderer; }
        const std::unordered_map<std::string, double> &GetLastGPUTimingsMs() const { return m_LastGPUTimingsMs; }
        const RenderGraphStats &GetLastRenderGraphStats() const { return m_RenderGraph.GetStats(); }

        static void CollectWorldIconEntries(Scene *scene, ICamera *camera, uint32_t viewportHeight, const std::vector<uint32_t> &selectedIDs, std::vector<WorldIconEntry> &outIcons);
        static UUID PickWorldIcon(Scene *scene, ICamera *camera, float mouseX, float mouseY, uint32_t viewportWidth, uint32_t viewportHeight);

    private:
        void EnsureWorldIconsLoaded(nri::CommandBuffer *cmd);
        Ref<Texture> GetWorldIconTexture(WorldIconKind kind) const;
        void ClearResources();
        void CollectSceneLighting(FrameContext *frameContext);

        RenderPlan BuildRenderPlan(ICamera *camera, bool drawDebug, const PostProcessing &postProcessing, bool isGameCamera);
        void EnsureWidgetRT(Ref<CameraRenderTarget> target, uint32_t width, uint32_t height);
        void EnsureGizmoRT(Ref<CameraRenderTarget> target, uint32_t width, uint32_t height);
        void EnsureSelectionRT(Ref<CameraRenderTarget> target, uint32_t renderWidth, uint32_t renderHeight);
        void EnsureDebugRT(Ref<CameraRenderTarget> target, uint32_t renderWidth, uint32_t renderHeight);
        void EnsureTAAHistoryRT(Ref<CameraRenderTarget> target, uint32_t width, uint32_t height);
        void EnsureMSAARenderTargets(Ref<CameraRenderTarget> target, int desiredSampleCount, uint32_t renderWidth, uint32_t renderHeight);

        void ShadowPass(nri::CommandBuffer *cmd, ICamera *camera, FrameContext *frameContext);
        void LocalLightShadowPass(nri::CommandBuffer *cmd, FrameContext *frameContext);
        void EnsureLocalShadowResources();
        void ShutdownLocalShadowResources();
        void UpdateSkyIBL(nri::CommandBuffer *cmd, ICamera *camera, FrameContext *frameContext);
        void RenderDebugProbes(nri::CommandBuffer *cmd, RenderTarget *framebuffer, FrameContext *frameContext);
        void ColorPass(nri::CommandBuffer *cmd, ICamera *camera, FrameContext *frameContext, RenderTarget *framebuffer, RenderTarget *selectionFramebuffer, bool drawDebug, bool has2D, bool drawSky, bool &sceneColorCleared, bool &sceneDepthCleared);
        void DecalPass(nri::CommandBuffer *cmd, ICamera *camera, RenderTarget *framebuffer, Ref<Texture> depthTexture, Ref<Texture> normalTexture);
        void TrailPass(nri::CommandBuffer *cmd, ICamera *camera, RenderTarget *framebuffer);
        void UIPass(nri::CommandBuffer *cmd, ICamera *camera, RenderTarget *framebuffer, FrameContext *frameContext, bool drawDebug, Ref<Texture> sceneBackdropTex = nullptr, Ref<Texture> sceneBackdropBlurredTex = nullptr);
        void DebugPass(nri::CommandBuffer *cmd, ICamera *camera, RenderTarget *framebuffer, FrameContext *frameContext);
        void RenderGizmoOverlayText(nri::CommandBuffer *cmd, ICamera *camera, Ref<CameraRenderTarget> target, RenderTarget *nativeFramebuffer, FrameContext *frameContext);
        void CompositePass(nri::CommandBuffer *cmd, ICamera *camera, FrameContext *frameContext, Ref<CameraRenderTarget> target, const CameraLens &lens, const PostProcessing &postProcessing, Ref<Texture> edgeTexture = nullptr, Ref<Texture> bloomTexture = nullptr, Ref<Texture> ssaoTexture = nullptr, Ref<Texture> gizmoTexture = nullptr, bool msaaResolved = false, RenderTarget *targetFramebuffer = nullptr, bool enableOutline = true, bool hasUI = false, bool hasDebug = false, Ref<Texture> sceneColorOverride = nullptr, Ref<Texture> autoExposureTexture = nullptr, Ref<Texture> volumetricFogTexture = nullptr, Ref<Texture> volumetricCloudTexture = nullptr);
        void OverlayCompositePass(nri::CommandBuffer *cmd, Ref<CameraRenderTarget> target, RenderTarget *targetFramebuffer, Ref<Texture> baseTexture, Ref<Texture> uiTexture, Ref<Texture> edgeTexture, Ref<Texture> debugTexture, Ref<Texture> gizmoTexture, bool hasDebug, bool hasUI, bool enableOutline, bool hasGizmo);
        void TAAResolvePass(nri::CommandBuffer *cmd, Ref<CameraRenderTarget> target, RenderTarget *destHistoryRT, Ref<Texture> sceneColorTex, Ref<Texture> depthTex, Ref<Texture> prevHistoryTex, float blendFactor, bool historyValid);
        void FXAAPass(nri::CommandBuffer *cmd, RenderTarget *framebuffer, Ref<Texture> inputTexture, bool bypass = false);
        void KawaseBlurPass(nri::CommandBuffer *cmd, RenderTarget *framebuffer, Ref<Texture> inputTexture, bool isUpsample, float offsetScale = 1.0f);
        void ObjectIdResolvePass(nri::CommandBuffer *cmd, Ref<CameraRenderTarget> target);

        void DrawDebugGrid(nri::CommandBuffer *cmd, RenderTarget *framebuffer, FrameContext *frameContext, const DebugGridStyle &style, int planeMode);
        void DrawDebug2D(nri::CommandBuffer *cmd, RenderTarget *framebuffer, FrameContext *frameContext);
        void DrawDebug3D(nri::CommandBuffer *cmd, ICamera *camera, RenderTarget *framebuffer, FrameContext *frameContext);

        /// Flush all accumulated opaque static-mesh batches to the command list.
        bool FlushOpaqueBatches(nri::CommandBuffer *cmd, FrameContext *frameContext, RenderTarget *framebuffer, bool clearColor = false, bool clearDepth = false, bool sortFrontToBack = false, bool keepRenderingOpen = false);
        bool FlushOpaqueBatchesIndirect(nri::CommandBuffer *cmd, ICamera *camera, FrameContext *frameContext, RenderTarget *framebuffer, bool clearColor, bool clearDepth, bool sortFrontToBack, bool keepRenderingOpen = false);

        /// Flush all accumulated shadow (CSM) static-mesh batches to the command list.
        bool FlushShadowBatches(nri::CommandBuffer *cmd, FrameContext *frameContext, uint32_t cascadeIndex, bool clearDepth = false);

        bool FlushBatches(BatchBuilder &builder, nri::CommandBuffer *cmd, FrameContext *frameContext, RenderTarget *framebuffer,
            bool clearColor = false, bool clearDepth = false, bool sortFrontToBack = false, bool updateDrawStatistics = false, bool keepRenderingOpen = false);

        // Depth + normal pre-pass / GTAO / SSR
        void EnsureDepthPrepassRT(Ref<CameraRenderTarget> target, uint32_t renderWidth, uint32_t renderHeight);
        void EnsurePrevSceneColor(Ref<CameraRenderTarget> target, uint32_t renderWidth, uint32_t renderHeight);
        void EnsureVGeomTargets(Ref<CameraRenderTarget> target, uint32_t renderWidth, uint32_t renderHeight, bool needsOverdraw, bool needsSW, bool useSeparateDepth);
        void DestroyVGeomTargetBuffers(CameraRenderTarget *target);
        void EnsureVGeomPipelines();
        void ShutdownVGeomResources();
        bool CollectVirtualGeometryCandidates(nri::CommandBuffer *cmd, ICamera *camera, FrameContext *frameContext,
            uint32_t frameSlot, bool markHandledForLegacy, std::vector<VirtualClusterCandidateGPU> &outCandidates,
            std::unordered_set<Material *> &uploadedMaterials);
        bool RunVGeomCullAndRasterPass(nri::CommandBuffer *cmd, ICamera *camera, FrameContext *frameContext,
            CameraRenderTarget *target, const std::vector<VirtualClusterCandidateGPU> &candidates,
            uint32_t frameSlot, bool enableSWRaster, bool trackOverdraw, bool allowTwoPassHiZ);
        void RunVGeomNormalPrepass(nri::CommandBuffer *cmd, FrameContext *frameContext,
            CameraRenderTarget *target, RenderTarget *depthPrepassFB, uint32_t frameSlot);
        void RunVGeomResolvePass(nri::CommandBuffer *cmd, FrameContext *frameContext,
            CameraRenderTarget *target, RenderTarget *sceneFB, uint32_t frameSlot, bool clearColor);
        void RunVGeomDebugView(nri::CommandBuffer *cmd, CameraRenderTarget *target,
            const Ref<Texture> &outTexture, uint32_t frameSlot, bool hasOverdrawTex);
        std::vector<Ref<GTAO>> GetOrCreateGTAOs(ICamera *camera, uint32_t renderWidth, uint32_t renderHeight, float resolutionScale = 0.5f);
        std::vector<Ref<SSR>> GetOrCreateSSRs(ICamera *camera, uint32_t renderWidth, uint32_t renderHeight, float resolutionScale = 0.5f);
        void DepthPrepass(nri::CommandBuffer *cmd, ICamera *camera, FrameContext *frameContext, RenderTarget *depthPrepassFB, bool clearColor = true, bool clearDepth = true);
        Ref<GraphicsPipeline> GetOrCreateDepthPrepassPSO(std::unordered_map<FramebufferKey, Ref<GraphicsPipeline>, FramebufferKeyHash> &cache,
            RenderTarget *framebuffer, nri::CullMode cullMode, const char *vertexShaderPath, const char *pixelShaderPath, EBindingLayout meshLayout);
        Ref<GraphicsPipeline> GetStaticDepthPrepassPSO(RenderTarget *framebuffer, nri::CullMode cullMode = nri::CullMode::FRONT, bool masked = false);
        Ref<GraphicsPipeline> GetAnimatedDepthPrepassPSO(RenderTarget *framebuffer, nri::CullMode cullMode = nri::CullMode::FRONT, bool masked = false);
        bool IsEntitySelected(entt::entity e) const;
        bool HasSelectedGIEntity() const;

    private:
        struct TransparentDrawCall
        {
            Ref<BindingSet> meshBindingSet;
            Ref<BindingSet> materialBindingSet;
            nri::Buffer *vertexBuffer = nullptr;
            nri::Buffer *indexBuffer = nullptr;
            uint32_t indexCount = 0;
            uint32_t pushConstants_ObjectIndex = 0;
            float distanceToCamera = 0.0f;
            bool isSkeletal = false;
            Mesh_GPUData gpuData;
            Ref<MeshInstance> meshInstance;
            nri::CullMode cullMode = nri::CullMode::NONE;
        };

        uint32_t GetOrAllocateObjectIndex(nri::CommandBuffer *cmd, FrameContext *frameContext, Mesh_GPUData &gpuData,
            const std::vector<glm::mat4> &boneTransforms, bool isSkeletal, size_t instanceIndex, entt::entity entity,
            const std::string &socketName);

        template<typename MeshT>
        void DrawMesh(nri::CommandBuffer *cmd, FrameContext *frameContext, RenderTarget *framebuffer, const Ref<MeshT> &mesh, const glm::mat4 &parentTransform,
            const glm::mat4 &normalMatrix, uint32_t objectID, const std::vector<glm::mat4> &boneTransforms,
            const std::vector<Mesh_GPUData> &cachedInstanceTransforms, ICamera *camera, Ref<GraphicsPipeline> opaquePSO, std::vector<TransparentDrawCall> &transparentDrawCalls,
            std::unordered_set<Material *> &uploadedMaterialsThisPass, entt::entity entity = entt::null, const std::string &socketName = "",
            const std::vector<AssetHandle> *materialOverrides = nullptr, uint32_t selectedLOD = 0);

        template<typename MeshT>
        void DrawMeshShadow(nri::CommandBuffer *cmd, FrameContext *frameContext, RenderTarget *csmFramebuffer, const Ref<MeshT> &mesh, const glm::mat4 &parentTransform,
            const glm::mat4 &normalMatrix, uint32_t objectID, const std::vector<glm::mat4> &boneTransforms, const std::vector<Mesh_GPUData> &cachedInstanceTransforms,
            const Ref<GraphicsPipeline> &csmPSO, uint32_t cascadeIndex, entt::entity entity = entt::null, const std::string &socketName = "", uint32_t selectedLOD = 0);

        Ref<GraphicsPipeline> GetOrCreateMeshPSO(std::unordered_map<FramebufferKey, Ref<GraphicsPipeline>, FramebufferKeyHash> &cache,
            RenderTarget *framebuffer, nri::FillMode fillMode, nri::CullMode cullMode, const char *vertexShaderPath, const char *pixelShaderPath,
            EBindingLayout meshLayout, bool transparent, bool depthWrite = true);

        Ref<GraphicsPipeline> GetOrCreateCMSPSO(std::unordered_map<FramebufferKey, Ref<GraphicsPipeline>, FramebufferKeyHash> &cache,
            RenderTarget *framebuffer, const char *vertexShaderPath, const char *pixelShaderPath, EBindingLayout meshLayout);

        Ref<GraphicsPipeline> GetDebugGridPSO(RenderTarget *framebuffer);
        Ref<GraphicsPipeline> GetAnimatedPSO(RenderTarget *framebuffer, nri::FillMode fillMode, nri::CullMode cullMode = nri::CullMode::FRONT, bool masked = false);
        Ref<GraphicsPipeline> GetAnimatedTransparentPSO(RenderTarget *framebuffer, nri::FillMode fillMode, nri::CullMode cullMode = nri::CullMode::NONE);

        Ref<GraphicsPipeline> GetStaticPSO(RenderTarget *framebuffer, nri::FillMode fillMode, nri::CullMode cullMode = nri::CullMode::FRONT, bool masked = false);
        Ref<GraphicsPipeline> GetStaticTransparentPSO(RenderTarget *framebuffer, nri::FillMode fillMode, nri::CullMode cullMode = nri::CullMode::NONE);
        Ref<GraphicsPipeline> GetTerrainPSO(RenderTarget *framebuffer, nri::FillMode fillMode, nri::CullMode cullMode = nri::CullMode::FRONT);

        Ref<GraphicsPipeline> GetOrCreateSelectMeshPSO(std::unordered_map<FramebufferKey, Ref<GraphicsPipeline>, FramebufferKeyHash> &cache,
            RenderTarget *framebuffer, nri::FillMode fillMode, const char *vertexShaderPath, const char *pixelShaderPath,
            EBindingLayout meshLayout);
        Ref<GraphicsPipeline> GetStaticSelectPSO(RenderTarget *framebuffer, nri::FillMode fillMode);
        Ref<GraphicsPipeline> GetAnimatedSelectPSO(RenderTarget *framebuffer, nri::FillMode fillMode);
        void RenderSelectedEntitiesIDOverlay(nri::CommandBuffer *cmd, ICamera *camera, FrameContext *frameContext, RenderTarget *framebuffer, std::unordered_set<Material *> &uploadedMaterialsThisPass);

        Ref<GraphicsPipeline> GetAnimatedCSMPSO();
        Ref<GraphicsPipeline> GetStaticCSMPSO();

        Ref<GraphicsPipeline> GetEnvironmentPSO(RenderTarget *framebuffer, nri::FillMode fillMode);
        Ref<GraphicsPipeline> GetCompositePSO(RenderTarget *framebuffer, nri::FillMode fillMode);
        Ref<GraphicsPipeline> GetOverlayCompositePSO(RenderTarget *framebuffer);
        Ref<GraphicsPipeline> GetTAAResolvePSO(RenderTarget *framebuffer);
        Ref<GraphicsPipeline> GetFXAAPSO(RenderTarget *framebuffer);
        Ref<GraphicsPipeline> GetKawasePSO(RenderTarget *framebuffer, bool isUpsample);
        Ref<GraphicsPipeline> GetObjectIdResolvePSO(RenderTarget *framebuffer);
        Ref<GraphicsPipeline> GetDebugProbePSO(RenderTarget *framebuffer, nri::FillMode fillMode);
        void EnsureSkySHBuffers();
        void EnsureDebugProbeBuffers(size_t requiredCount);
        void ShutdownGIResources();
        void EnsureSCGIResources();
        void ShutdownSCGIResources();
        void RunSCGIDebugView(nri::CommandBuffer *cmd, ICamera *camera, const glm::mat4 &projection, CameraRenderTarget *target, const Ref<Texture> &outTexture, uint32_t frameSlot);
        SCGIRuntimeParams BuildSCGIRuntimeParams() const;

        Ref<BindingSet> GetOrCreateDebugGridBindingSet(nri::PipelineLayout *pipelineLayout, const ConstantBuffer &cameraBuffer, const ConstantBuffer &gridBuffer);
        Ref<BindingSet> GetOrCreateCompositeBindingSet(nri::PipelineLayout *pipelineLayout, Ref<CameraRenderTarget> target, Ref<Texture> edgeTexture,
            Ref<Texture> bloomTexture, Ref<Texture> ssaoTexture, Ref<Texture> taaHistoryTexture, Ref<Texture> gizmoTexture, const ConstantBuffer &postProcessBuffer, nri::Descriptor *sampler, bool useResolvedScene = false, Ref<Texture> sceneColorOverride = nullptr, Ref<Texture> autoExposureTexture = nullptr,
            Ref<Texture> volumetricFogTexture = nullptr, Ref<Texture> volumetricCloudTexture = nullptr);

        Ref<CameraRenderTarget> GetOrCreateRenderTarget(ICamera *camera);
        std::vector<Ref<Bloom>> GetOrCreateBlooms(ICamera *camera);
        std::vector<Ref<SSAO>> GetOrCreateSSAOs(nri::CommandBuffer *cmd, ICamera *camera);

    private:
        Ref<WidgetRenderer> m_WidgetRenderer;
        Ref<Renderer2D> m_ScreenTextRenderer2D;
        Ref<Renderer2D> m_DebugRenderer2D;
        Ref<ConstantBuffer> m_ScreenCameraBuffer;

        std::unordered_map<ICamera *, Ref<CameraRenderTarget>> m_RenderTargets;
        std::vector<std::pair<uint32_t, Ref<CameraRenderTarget>>> m_DeferredRenderTargets;
        std::unordered_map<ICamera *, std::vector<Ref<Bloom>>> m_Blooms;
        std::unordered_map<ICamera *, std::vector<Ref<SSAO>>> m_SSAOs;
        std::unordered_map<ICamera *, std::vector<Ref<GTAO>>> m_GTAOs;
        std::unordered_map<ICamera *, std::vector<Ref<SSR>>> m_SSRs;

        std::unordered_map<FramebufferKey, Ref<GraphicsPipeline>, FramebufferKeyHash> m_StaticDepthPrepassPSOCache;
        std::unordered_map<FramebufferKey, Ref<GraphicsPipeline>, FramebufferKeyHash> m_StaticMaskedDepthPrepassPSOCache;
        std::unordered_map<FramebufferKey, Ref<GraphicsPipeline>, FramebufferKeyHash> m_AnimatedDepthPrepassPSOCache;
        std::unordered_map<FramebufferKey, Ref<GraphicsPipeline>, FramebufferKeyHash> m_AnimatedMaskedDepthPrepassPSOCache;
        std::unordered_map<FramebufferKey, Ref<GraphicsPipeline>, FramebufferKeyHash> m_StaticReadOnlyDepthPSOCache;
        std::unordered_map<FramebufferKey, Ref<GraphicsPipeline>, FramebufferKeyHash> m_StaticMaskedReadOnlyDepthPSOCache;
        std::unordered_map<FramebufferKey, Ref<GraphicsPipeline>, FramebufferKeyHash> m_TerrainPSOCache;
        std::unordered_map<FramebufferKey, Ref<GraphicsPipeline>, FramebufferKeyHash> m_TerrainReadOnlyDepthPSOCache;
        std::unordered_map<FramebufferKey, Ref<GraphicsPipeline>, FramebufferKeyHash> m_AnimatedReadOnlyDepthPSOCache;
        std::unordered_map<FramebufferKey, Ref<GraphicsPipeline>, FramebufferKeyHash> m_AnimatedMaskedReadOnlyDepthPSOCache;
        bool m_ColorPassDepthReadOnly = false;

        std::unordered_map<FramebufferKey, Ref<GraphicsPipeline>, FramebufferKeyHash> m_AnimatedPSOCache;
        std::unordered_map<FramebufferKey, Ref<GraphicsPipeline>, FramebufferKeyHash> m_AnimatedMaskedPSOCache;
        std::unordered_map<FramebufferKey, Ref<GraphicsPipeline>, FramebufferKeyHash> m_TransparentAnimatedPSOCache;
        std::unordered_map<FramebufferKey, Ref<GraphicsPipeline>, FramebufferKeyHash> m_AnimatedCSMPSOCache;

        std::unordered_map<FramebufferKey, Ref<GraphicsPipeline>, FramebufferKeyHash> m_StaticPSOCache;
        std::unordered_map<FramebufferKey, Ref<GraphicsPipeline>, FramebufferKeyHash> m_StaticMaskedPSOCache;
        std::unordered_map<FramebufferKey, Ref<GraphicsPipeline>, FramebufferKeyHash> m_TransparentStaticPSOCache;
        std::unordered_map<FramebufferKey, Ref<GraphicsPipeline>, FramebufferKeyHash> m_StaticCSMPSOCache;

        std::unordered_map<FramebufferKey, Ref<GraphicsPipeline>, FramebufferKeyHash> m_SelectStaticPSOCache;
        std::unordered_map<FramebufferKey, Ref<GraphicsPipeline>, FramebufferKeyHash> m_SelectAnimatedPSOCache;

        std::unordered_map<FramebufferKey, Ref<GraphicsPipeline>, FramebufferKeyHash> m_EnvironmentPSOCache;
        std::unordered_map<FramebufferKey, Ref<GraphicsPipeline>, FramebufferKeyHash> m_CompositePSOCache;
        std::unordered_map<FramebufferKey, Ref<GraphicsPipeline>, FramebufferKeyHash> m_OverlayCompositePSOCache;
        std::unordered_map<FramebufferKey, Ref<GraphicsPipeline>, FramebufferKeyHash> m_TAAResolvePSOCache;
        std::unordered_map<FramebufferKey, Ref<GraphicsPipeline>, FramebufferKeyHash> m_FXAAPSOCache;
        std::unordered_map<FramebufferKey, Ref<GraphicsPipeline>, FramebufferKeyHash> m_KawaseDownPSOCache;
        std::unordered_map<FramebufferKey, Ref<GraphicsPipeline>, FramebufferKeyHash> m_KawaseUpPSOCache;
        std::unordered_map<FramebufferKey, Ref<GraphicsPipeline>, FramebufferKeyHash> m_DecalPSOCache;
        std::unordered_map<FramebufferKey, Ref<GraphicsPipeline>, FramebufferKeyHash> m_TrailPSOCache;
        std::unordered_map<FramebufferKey, Ref<GraphicsPipeline>, FramebufferKeyHash> m_ObjectIdResolvePSOCache;
        std::unordered_map<FramebufferKey, Ref<GraphicsPipeline>, FramebufferKeyHash> m_DebugGridPSOCache;

        Ref<VertexBuffer> m_DecalUnitCubeVB;
        Ref<IndexBuffer> m_DecalUnitCubeIB;
        Ref<ConstantBuffer> m_DecalCameraCB;
        std::vector<Ref<ConstantBuffer>> m_DecalBoxCBs;

        Ref<ConstantBuffer> m_TrailCameraCB;
        Ref<VertexBuffer> m_TrailVB;
        Ref<IndexBuffer> m_TrailIB;

        std::unordered_map<CompositeBindingKey, Ref<BindingSet>, CompositeBindingKeyHash> m_CompositeBindingSetCache;
        std::unordered_map<OverlayCompositeBindingKey, Ref<BindingSet>, OverlayCompositeBindingKeyHash> m_OverlayCompositeBindingSetCache;
        std::unordered_map<DebugGridBindingKey, Ref<BindingSet>, DebugGridBindingKeyHash> m_DebugGridBindingSetCache;
        std::unordered_map<FXAABindingKey, Ref<BindingSet>, FXAABindingKeyHash> m_FXAABindingSetCache;
        std::array<Ref<ConstantBuffer>, 8> m_KawaseBuffers;
        uint32_t m_KawaseBufferSlot = 0;

        std::unordered_map<ICamera *, CameraWidgetInputState> m_CameraInputStates;

        uint32_t m_EditorWidgetMouseX = 0;
        uint32_t m_EditorWidgetMouseY = 0;
        bool m_EditorWidgetMouseHovered = false;
        bool m_UseEditorWidgetMouseOverride = false;

        uint32_t m_GameplayWidgetMouseX = 0;
        uint32_t m_GameplayWidgetMouseY = 0;
        bool m_GameplayWidgetMouseHovered = false;
        bool m_UseGameplayWidgetMouseOverride = false;

        Ref<Material> m_RuntimeMaterial;
        glm::vec4 m_SelectionOutlineColor = glm::vec4(1.0f, 0.5f, 0.1f, 1.0f);
        ConstantBuffer m_TAAResolveBuffer{ sizeof(TAAResolve_GPUData), true, 16, "TAA Resolve Buffer" };

        uint64_t m_TAAFrameIndex = 0;
        bool m_ResizeWaitedThisFrame = false;
        uint32_t m_ViewsRenderedThisFrame = 0;

        std::unordered_map<entt::entity, std::vector<uint32_t>> m_EntityObjectIndexCache;
        std::unordered_map<entt::entity, uint32_t> m_EntityBoneOffsetCache;
        std::map<std::pair<entt::entity, std::string>, std::vector<uint32_t>> m_SocketObjectIndexCache;

        Ref<TerrainRenderer> m_TerrainRenderer;
        TerrainBrushPreview m_TerrainBrushPreview;

        // -----------------------------------------------------------------------
        // Batch builders for GPU instancing of opaque static meshes.
        // Populated during ColorPass/ShadowPass, flushed at end of each pass.
        // -----------------------------------------------------------------------
        BatchBuilder m_OpaqueBatchBuilder;   // Color pass opaque static meshes
        BatchBuilder m_ShadowBatchBuilder;   // Shadow pass (CSM) static meshes
        BatchBuilder m_DepthPrepassBatchBuilder; // Depth + normal prepass static meshes
        FramePacket m_FramePacket;
        RenderGraph m_RenderGraph;
        RenderGraphResourcePool m_RenderGraphPool;
        GPUCuller *m_ActiveGPUCuller = nullptr;
        DebugRenderer m_DebugRenderer;

        std::array<GPUTimer, 6> m_GPUTimers;
        std::unordered_map<std::string, double> m_LastGPUTimingsMs;
        GI_GPUData m_GIGPUData{};

        struct SkyIBLState
        {
            bool valid = false;
            int32_t skyType = -1;
            nri::Texture *srcTexture = nullptr;
            glm::vec4 sunColor = glm::vec4(0.0f);
            glm::vec3 sunDir = glm::vec3(0.0f);
            uint64_t atmoHash = 0;
            float altitudeKm = 0.0f;
        } m_SkyIBLState;

        Ref<IBLPrefilter> m_IBLPrefilter;
        Ref<Texture> m_SkyRawCube;
        Ref<Texture> m_SkyPrefilterCube;

        struct SkySHReadbackSlot
        {
            nri::Buffer *readbackBuffer = nullptr;
            bool pending = false;
        };
        nri::Buffer *m_SkySHGpuBuffer = nullptr;
        nri::Descriptor *m_SkySHGpuUAV = nullptr;
        bool m_SkySHGpuWritten = false;
        std::array<SkySHReadbackSlot, 4> m_SkySHReadbacks{};
        gi::SHL2 m_CachedSkySH{};
        bool m_HasValidSkySH = false;

        std::vector<DebugProbeGPU> m_DebugProbes;
        nri::Buffer *m_DebugProbeBuffer = nullptr;
        nri::Descriptor *m_DebugProbeSRV = nullptr;
        uint8_t *m_DebugProbeMapped = nullptr;
        size_t m_DebugProbeCapacity = 0;
        BindingLayoutDesc m_DebugProbeLayout;
        nri::PipelineLayout *m_DebugProbePipelineLayout = nullptr;
        std::unordered_map<FramebufferKey, Ref<GraphicsPipeline>, FramebufferKeyHash> m_DebugProbePSOCache;

        Ref<IrradianceVolume> m_ActiveIrradianceVolume;
        std::string m_LoadedIrradiancePath;

        Ref<ReflectionProbeSet> m_ActiveReflectionProbeSet;
        std::string m_LoadedReflectionSignature;

        // 5D World-Space Patch SCGI (scene-wide persistent hash cache; updated once per frame)
        Ref<SCGISystem> m_SCGISystem;
        uint64_t m_SceneLightingHash = 0u;
        float m_SceneTotalDirectPower = 0.0f;

        // Virtualized Geometry (Nanite-like, no Mesh Shaders)
        Ref<VirtualGeometryPool> m_VirtualGeometryPool;
        std::vector<VirtualClusterCandidateGPU> m_VGeomCandidates;
        uint32_t m_VGeomLastCandidateCount = 0u;
        nri::PipelineLayout *m_VGeomHWPipelineLayout = nullptr;
        std::unordered_map<FramebufferKey, Ref<GraphicsPipeline>, FramebufferKeyHash> m_VGeomHWPSOCache;
        nri::PipelineLayout *m_VGeomSWClearPipelineLayout = nullptr;
        nri::Pipeline *m_VGeomSWClearPipeline = nullptr;
        nri::PipelineLayout *m_VGeomSWPipelineLayout = nullptr;
        nri::Pipeline *m_VGeomSWPipeline = nullptr;
        nri::PipelineLayout *m_VGeomMergePipelineLayout = nullptr;
        std::unordered_map<FramebufferKey, Ref<GraphicsPipeline>, FramebufferKeyHash> m_VGeomMergePSOCache;
        nri::PipelineLayout *m_VGeomNormalPrepassPipelineLayout = nullptr;
        std::unordered_map<FramebufferKey, Ref<GraphicsPipeline>, FramebufferKeyHash> m_VGeomNormalPrepassPSOCache;
        nri::PipelineLayout *m_VGeomResolvePipelineLayout = nullptr;
        std::unordered_map<FramebufferKey, Ref<GraphicsPipeline>, FramebufferKeyHash> m_VGeomResolvePSOCache;
        nri::PipelineLayout *m_VGeomDebugPipelineLayout = nullptr;
        nri::Pipeline *m_VGeomDebugPipeline = nullptr;
        Ref<Texture> m_VGeomDummyOverdrawTex;
        nri::Buffer *m_VGeomDummySWVisBuffer = nullptr;
        nri::Descriptor *m_VGeomDummySWVisUAV = nullptr;
        struct VGeomBindingCacheEntry
        {
            nri::PipelineLayout *layout = nullptr;
            uint32_t setIndex = 0u;
            BindingSetDesc desc;
            Ref<BindingSet> set;
        };
        std::unordered_map<uint64_t, std::vector<VGeomBindingCacheEntry>> m_VGeomBindingSetCache;
        uint64_t m_VGeomCachedPoolGen = 0u;
        Ref<BindingSet> GetOrCreateVGeomBindingSet(const BindingSetDesc &desc, nri::PipelineLayout *layout, uint32_t setIndex, const char *name);
        Ref<ConstantBuffer> m_VGeomSWClearCB;
        Ref<ConstantBuffer> m_VGeomSWCB[2];
        Ref<ConstantBuffer> m_VGeomMergeCB;
        Ref<ConstantBuffer> m_VGeomNormalPrepassCB;
        Ref<ConstantBuffer> m_VGeomResolveCB;
        Ref<ConstantBuffer> m_VGeomDebugCB;

        // Runtime Static (cached by hash) + Dynamic (movable casters) Point & Spot Light shadow cube arrays
        static constexpr uint32_t kMaxLocalShadowPointLights = 8;
        static constexpr uint32_t kMaxLocalShadowSpotLights = 4;
        static constexpr uint32_t kMaxLocalShadowLights = kMaxLocalShadowPointLights + kMaxLocalShadowSpotLights;
        static constexpr uint32_t kLocalShadowResolution = 1024;

        Ref<Texture> m_StaticLocalShadowCubeArray;
        Ref<Texture> m_StaticLocalShadowDepthTex;
        std::array<Ref<RenderTarget>, kMaxLocalShadowLights * 6> m_StaticLocalShadowFaceRTs;
        std::unordered_map<FrameContext *, std::array<Ref<ConstantBuffer>, kMaxLocalShadowLights * 6>> m_StaticLocalShadowFaceCameraBuffers;
        uint64_t m_StaticLocalShadowHash = 0;
        bool m_StaticLocalShadowValid = false;
        bool m_StaticLocalShadowInitialized = false;

        // CSM shadow-map cache & far-cascade staggering state (single shared CSM depth array)
        uint64_t m_CSMShadowStateHash = 0;
        bool m_CSMShadowCacheValid = false;
        uint32_t m_CSMUpdateCounter = 0;
        std::array<bool, NUM_CASCADES> m_CSMCascadeInitialized{ false, false, false, false };
        std::array<glm::mat4, NUM_CASCADES> m_CSMCachedLightViewProj{};
        std::array<float, NUM_CASCADES> m_CSMCachedCascadeSplits{};
        std::array<uint32_t, NUM_CASCADES> m_CSMCascadeLastUpdateFrame{ 0, 0, 0, 0 };
        ShadowMapQuality m_CSMLastQuality = ShadowMapQuality::COUNT;
        const Scene *m_CSMLastScene = nullptr;
        const ICamera *m_CSMLastCamera = nullptr;
        std::unordered_map<entt::entity, uint32_t> m_EntityLastSelectedLOD;

        uint32_t m_LocalShadowResolution = kLocalShadowResolution;
        uint32_t m_ActiveMaxLocalShadowLights = kMaxLocalShadowLights;

        uint32_t GetShadowQualityLevel() const;
        uint32_t GetTargetLocalShadowResolution() const;
        uint32_t GetTargetMaxLocalShadowLights() const;

        Ref<Texture> m_DynamicLocalShadowCubeArray;
        Ref<Texture> m_DynamicLocalShadowDepthTex;
        std::array<Ref<RenderTarget>, kMaxLocalShadowLights * 6> m_DynamicLocalShadowFaceRTs;
        std::unordered_map<FrameContext *, std::array<Ref<ConstantBuffer>, kMaxLocalShadowLights * 6>> m_DynamicLocalShadowFaceCameraBuffers;
        std::array<uint8_t, kMaxLocalShadowLights * 6> m_DynamicLocalShadowDirtySlices{};
        bool m_HasDynamicLocalShadows = false;
        bool m_DynamicLocalShadowInitialized = false;

        Ref<GraphicsPipeline> m_LocalShadowStaticPSO;
        Ref<GraphicsPipeline> m_LocalShadowAnimPSO;
        std::unordered_map<FrameContext *, std::array<Ref<BindingSet>, kMaxLocalShadowLights * 6>> m_StaticLocalShadowStaticBindingSets;
        std::unordered_map<FrameContext *, std::array<Ref<BindingSet>, kMaxLocalShadowLights * 6>> m_StaticLocalShadowAnimBindingSets;
        std::unordered_map<FrameContext *, std::array<Ref<BindingSet>, kMaxLocalShadowLights * 6>> m_DynamicLocalShadowStaticBindingSets;
        std::unordered_map<FrameContext *, std::array<Ref<BindingSet>, kMaxLocalShadowLights * 6>> m_DynamicLocalShadowAnimBindingSets;

        std::array<Ref<Texture>, 10> m_WorldIconTextures;
        bool m_WorldIconsInitialized = false;
        bool m_IsPrefabIsolationMode = false;

        Ref<GraphicsPipeline> GetOrCreateLocalShadowPSO(bool animated);
        Ref<BindingSet> GetOrCreateLocalShadowBindingSet(
            std::unordered_map<FrameContext *, std::array<Ref<BindingSet>, kMaxLocalShadowLights * 6>> &cache,
            FrameContext *frameContext, uint32_t slice, ConstantBuffer *camBuf, bool animated);
        void RenderLocalShadowPassCube(nri::CommandBuffer *cmd, FrameContext *frameContext,
            const std::vector<LocalShadowLightItem> &lights, bool staticOnly, bool includeMovableOnly,
            std::array<Ref<RenderTarget>, kMaxLocalShadowLights * 6> &faceRTs,
            std::unordered_map<FrameContext *, std::array<Ref<ConstantBuffer>, kMaxLocalShadowLights * 6>> &faceCamBufferCache,
            std::unordered_map<FrameContext *, std::array<Ref<BindingSet>, kMaxLocalShadowLights * 6>> &staticBindingCache,
            std::unordered_map<FrameContext *, std::array<Ref<BindingSet>, kMaxLocalShadowLights * 6>> &animBindingCache,
            const Ref<GraphicsPipeline> &staticPSO, const Ref<GraphicsPipeline> &animPSO);
    };
}

#endif
