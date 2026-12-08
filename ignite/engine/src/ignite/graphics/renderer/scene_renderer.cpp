// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"

#include "renderer_2d.hpp"
#include "scene_renderer.hpp"
#include "ignite/terrain/terrain_material.hpp"
#include "ignite/terrain/terrain_culling.hpp"
#include "ignite/graphics/bindless_system.hpp"
#include "ignite/graphics/binding_cache.hpp"
#include "ignite/math/frustum.hpp"
#include "ignite/animation/animator/animator_controller.hpp"
#include "ignite/animation/skeleton.hpp"
#include "ignite/physics/2d/physics_2d_component.hpp"
#include "ignite/physics/3d/physics_3d.hpp"
#include "ignite/core/application.hpp"
#include "ignite/core/agent_controller.hpp"
#include "ignite/core/profiler/profiler.hpp"
#include "ignite/core/input/input_system.hpp"
#include "ignite/core/signal_bus.hpp"
#include "ignite/core/signals/asset_signal.hpp"
#include "ignite/project/project.hpp"
#include "ignite/graphics/font.hpp"
#include "ignite/graphics/gpu_upload_sync.hpp"
#include "ignite/graphics/renderer.hpp"
#include "ignite/graphics/ui/widget_renderer.hpp"
#include "ignite/scene/entity.hpp"
#include "ignite/scene/component.hpp"
#include "ignite/scene/scene.hpp"
#include "ignite/scene/scene_manager.hpp"
#include "ignite/graphics/objects/mesh.hpp"
#include "ignite/graphics/objects/material.hpp"
#include "ignite/graphics/objects/material_2d.hpp"
#include "ignite/graphics/objects/shadow_map.hpp"
#include "ignite/graphics/texture.hpp"
#include "ignite/graphics/bindless_system.hpp"
#include "ignite/graphics/gi/gi_baker.hpp"
#include "ignite/graphics/gi/scene_capture_renderer.hpp"
#include "ignite/graphics/objects/procedural_sky.hpp"
#include "ignite/imgui/imgui_nri.hpp"

namespace ignite
{
    static const std::array<glm::mat4, MAX_BONES> s_IdentitySkeleton = []()
    {
        std::array<glm::mat4, MAX_BONES> buf;
        for (int i = 0; i < MAX_BONES; ++i)
        {
            buf[i] = glm::mat4(1.0f);
        }
        return buf;
    }();

    static float Halton(uint32_t index, uint32_t base)
    {
        float result = 0.0f;
        float fraction = 1.0f / static_cast<float>(base);
        while (index > 0)
        {
            result += static_cast<float>(index % base) * fraction;
            index /= base;
            fraction /= static_cast<float>(base);
        }
        return result;
    }

    static glm::vec2 GetTAAJitter(uint64_t frameIndex, uint32_t width, uint32_t height)
    {
        if (width == 0 || height == 0)
            return { 0.0f, 0.0f };

        const auto haltonIndex = static_cast<uint32_t>(frameIndex % 8u) + 1u;
        const glm::vec2 halton = glm::vec2(Halton(haltonIndex, 2), Halton(haltonIndex, 3));
        return (halton * 2.0f - 1.0f) / glm::vec2(static_cast<float>(width), static_cast<float>(height));
    }

    // ===============================
    // Scene Renderer Implementation
    // ===============================
    SceneRenderer::SceneRenderer()
    {
        const auto &nri = DeviceManager::GetInstance()->GetCoreInterface();

        nri::SamplerDesc compositeSamplerDesc = {};
        compositeSamplerDesc.filters = { nri::Filter::LINEAR, nri::Filter::LINEAR, nri::Filter::LINEAR };
        compositeSamplerDesc.addressModes = { nri::AddressMode::CLAMP_TO_EDGE, nri::AddressMode::CLAMP_TO_EDGE, nri::AddressMode::CLAMP_TO_EDGE };
        compositeSamplerDesc.mipMax = 16.0f;
        nri.CreateSampler(*m_Device, compositeSamplerDesc, m_CompositeSampler);

        m_Renderer2D = Renderer2D::Create();
        m_ScreenTextRenderer2D = Renderer2D::Create();
        m_DebugRenderer2D = Renderer2D::Create();
        m_OutlineJFA = OutlineJFA::Create();
        m_OutlineJFA->CreatePipeline();

        m_CascadedShadowMap = CreateRef<CascadedShadowMap>(ShadowMapQuality::MEDIUM);
        m_RuntimeMaterial   = CreateRef<Material>();

        m_TerrainRenderer = CreateRef<TerrainRenderer>();
        m_TerrainRenderer->Init();

        for (auto &timer : m_GPUTimers)
        {
            timer.Initialize(m_Device, 32);
        }
    }

    SceneRenderer::~SceneRenderer()
    {
        m_WidgetRenderer = nullptr;
        m_WorldEnvironment = nullptr;

        GPUUploadSync::DeviceWaitIdle(m_Device);

        for (auto &timer : m_GPUTimers)
        {
            timer.Shutdown();
        }

        ClearResources();
        m_DeferredRenderTargets.clear();
        m_RuntimeMaterial.reset();
        m_ScreenCameraBuffer.reset();
        m_ScreenTextRenderer2D.reset();
        m_DebugRenderer2D.reset();
        m_TerrainRenderer.reset();

        if (m_Scene)
        {
            m_Scene->SetSceneRenderer(nullptr);
            m_Scene.reset();
        }
    }

    void SceneRenderer::SetActiveScene(const Ref<Scene> &scene)
    {
        if (m_Scene == scene)
        {
            return;
        }

        if (m_Scene)
        {
            GPUUploadSync::DeviceWaitIdle(m_Device);
            m_Scene->SetSceneRenderer(nullptr);
        }

        if (m_WorldEnvironment)
        {
            if (scene == nullptr && m_WorldEnvironment->environment)
            {
                m_WorldEnvironment->environment.reset();
            }
            m_WorldEnvironment = nullptr;
        }

        m_Scene = scene;

        if (scene != nullptr && !m_RenderTargets.empty())
        {
            for (auto &[cam, rt] : m_RenderTargets)
            {
                if (rt)
                    m_DeferredRenderTargets.emplace_back(2u, std::move(rt));
            }
        }

        ClearResources();

        if (m_RuntimeMaterial)
        {
            m_RuntimeMaterial->InvalidateBindingSet();
        }

        if (m_Renderer2D)
        {
            m_Renderer2D->InvalidatePreRenderCache();
        }
        if (m_ScreenTextRenderer2D)
        {
            m_ScreenTextRenderer2D->InvalidatePreRenderCache();
        }
        if (m_DebugRenderer2D)
        {
            m_DebugRenderer2D->InvalidatePreRenderCache();
        }

        if (m_Scene)
        {
            m_Scene->SetSceneRenderer(this);
        }
    }

    void SceneRenderer::BeginFrame()
    {
        for (auto it = m_DeferredRenderTargets.begin(); it != m_DeferredRenderTargets.end();)
        {
            if (it->first <= 1)
                it = m_DeferredRenderTargets.erase(it);
            else
            {
                --(it->first);
                ++it;
            }
        }

        m_ResizeWaitedThisFrame = false;
        m_ViewsRenderedThisFrame = 0;
        if (m_RenderGraphPool.BeginFrame())
        {
            m_CompositeBindingSetCache.clear();
            m_FXAABindingSetCache.clear();
            BindingCache::Clear();
        }
        m_Has2DPreRenderCache = false;
        if (m_Renderer2D)
        {
            m_Renderer2D->InvalidatePreRenderCache();
        }
        if (m_ScreenTextRenderer2D)
        {
            m_ScreenTextRenderer2D->InvalidatePreRenderCache();
        }
        if (m_DebugRenderer2D)
        {
            m_DebugRenderer2D->InvalidatePreRenderCache();
        }
    }

    void SceneRenderer::ClearResources()
    {
        m_SelectedEntities.clear();
        m_Has2DPreRenderCache = false;

        m_AnimatedPSOCache.clear();
        m_AnimatedMaskedPSOCache.clear();
        m_TransparentAnimatedPSOCache.clear();
        m_AnimatedCSMPSOCache.clear();
        m_StaticPSOCache.clear();
        m_StaticMaskedPSOCache.clear();
        m_TransparentStaticPSOCache.clear();
        m_StaticCSMPSOCache.clear();
        m_SelectStaticPSOCache.clear();
        m_SelectAnimatedPSOCache.clear();
        m_EnvironmentPSOCache.clear();
        m_CompositePSOCache.clear();
        m_FXAAPSOCache.clear();
        m_ObjectIdResolvePSOCache.clear();
        m_DebugGridPSOCache.clear();
        m_CompositeBindingSetCache.clear();
        m_DebugGridBindingSetCache.clear();
        m_FXAABindingSetCache.clear();
        if (m_GizmoRenderer)
        {
            m_GizmoRenderer->ClearPipelineCache();
        }
        m_RenderTargets.clear();

        ImGui_NRI::ClearTextureCache();

        m_EntityObjectIndexCache.clear();
        m_EntityBoneOffsetCache.clear();
        m_SocketObjectIndexCache.clear();

        m_Blooms.clear();
        m_SSAOs.clear();
        m_GTAOs.clear();
        m_SSRs.clear();

        m_StaticDepthPrepassPSOCache.clear();
        m_StaticMaskedDepthPrepassPSOCache.clear();
        m_AnimatedDepthPrepassPSOCache.clear();
        m_AnimatedMaskedDepthPrepassPSOCache.clear();
        m_StaticReadOnlyDepthPSOCache.clear();
        m_StaticMaskedReadOnlyDepthPSOCache.clear();
        m_TerrainPSOCache.clear();
        m_TerrainReadOnlyDepthPSOCache.clear();
        m_AnimatedReadOnlyDepthPSOCache.clear();
        m_AnimatedMaskedReadOnlyDepthPSOCache.clear();
        m_ColorPassDepthReadOnly = false;

        m_IBLPrefilter.reset();
        m_SkyRawCube.reset();
        m_SkyPrefilterCube.reset();
        m_SkyIBLState = {};
        ShutdownGIResources();
        ShutdownLocalShadowResources();

        m_ResolvedAssetsCache.clear();
        ClearRetainedCommandBufferAssets();
        m_FramePacket.Clear();
        m_RenderGraph.Reset();
        m_RenderGraphPool.Clear();
        m_ScreenCameraBuffer.reset();

        if (m_RuntimeMaterial)
            m_RuntimeMaterial->InvalidateBindingSet();

        BindingCache::Clear();
        WidgetRenderer::ClearCache();
    }

    RenderPlan SceneRenderer::BuildRenderPlan(ICamera *camera, bool drawDebug, const PostProcessing &postProcessing, bool isGameCamera)
    {
        RenderPlan plan;
        plan.isGameCamera = isGameCamera;

        if (!m_Scene || !m_Scene->registry)
            return plan;

        auto registry = m_Scene->registry;

        // 1. Check for Meshes (Static & Skeletal)
        {
            auto staticMeshView = registry->view<TransformComponent, RenderingComponent, StaticMeshComponent>();
            for (entt::entity e : staticMeshView)
            {
                const auto &[tr, rc, smc] = registry->get<TransformComponent, RenderingComponent, StaticMeshComponent>(e);
                if (rc.visible && smc.handle != AssetHandle(0))
                {
                    plan.hasMeshes = true;
                    break;
                }
            }

            if (!plan.hasMeshes)
            {
                auto skelMeshView = registry->view<TransformComponent, RenderingComponent, SkeletalMeshComponent>();
                for (entt::entity e : skelMeshView)
                {
                    const auto &[tr, rc, smc] = registry->get<TransformComponent, RenderingComponent, SkeletalMeshComponent>(e);
                    if (rc.visible && smc.handle != AssetHandle(0))
                    {
                        plan.hasMeshes = true;
                        break;
                    }
                }
            }
        }

        // 2. Check for 2D Renderables (Sprites, Circles, Text)
        {
            auto spriteView = registry->view<TransformComponent, RenderingComponent, Sprite2DComponent>();
            for (entt::entity e : spriteView)
            {
                const auto &[tr, rc, sprite] = registry->get<TransformComponent, RenderingComponent, Sprite2DComponent>(e);
                if (rc.visible)
                {
                    plan.has2D = true;
                    break;
                }
            }

            if (!plan.has2D)
            {
                auto circleView = registry->view<TransformComponent, RenderingComponent, Circle2DComponent>();
                for (entt::entity e : circleView)
                {
                    const auto &[tr, rc, circle] = registry->get<TransformComponent, RenderingComponent, Circle2DComponent>(e);
                    if (rc.visible)
                    {
                        plan.has2D = true;
                        break;
                    }
                }
            }

            if (!plan.has2D)
            {
                auto textView = registry->view<TransformComponent, RenderingComponent, TextComponent>();
                for (entt::entity e : textView)
                {
                    const auto &[tr, rc, text] = registry->get<TransformComponent, RenderingComponent, TextComponent>(e);
                    if (rc.visible && !text.text.empty() && !text.screenSpace)
                    {
                        plan.has2D = true;
                        break;
                    }
                }
            }
        }

        // 3. Check for Terrain
        {
            auto terrainView = registry->view<TransformComponent, RenderingComponent, TerrainComponent>();
            for (entt::entity e : terrainView)
            {
                const auto &[tr, rc, tc] = registry->get<TransformComponent, RenderingComponent, TerrainComponent>(e);
                if (rc.visible && tc.data && !tc.data->heightmap.empty())
                {
                    plan.hasTerrain = true;
                    break;
                }
            }
        }

        // Check for Particle Systems
        {
            auto particleView = registry->view<TransformComponent, RenderingComponent, ParticleSystemComponent>();
            for (entt::entity e : particleView)
            {
                const auto &[tr, rc, pc] = registry->get<TransformComponent, RenderingComponent, ParticleSystemComponent>(e);
                if (rc.visible && pc.isPlaying)
                {
                    plan.hasParticles = true;
                    break;
                }
            }
        }

        // 4. Check for World Environment / Sky
        if (m_WorldEnvironment && m_WorldEnvironment->environment && !m_WorldEnvironment->dirtyEnvironment)
        {
            plan.hasEnvironment = true;
        }

        // 5. Check for Widgets & Screen Space Text (only on non-debug / gameplay camera views)
        if (!drawDebug)
        {
            if (m_Scene->GetRootWidget() != nullptr)
            {
                plan.hasWidgets = true;
            }

            if (!m_Scene->GetDebugScreenTexts().empty())
            {
                plan.hasScreenText = true;
            }
            else
            {
                auto textView = registry->view<TransformComponent, RenderingComponent, TextComponent>();
                for (entt::entity e : textView)
                {
                    const auto &[tr, rc, text] = registry->get<TransformComponent, RenderingComponent, TextComponent>(e);
                    if (rc.visible && !text.text.empty() && text.screenSpace)
                    {
                        plan.hasScreenText = true;
                        break;
                    }
                }
            }
        }

        // 6. Check for Active Directional / Point / Spot Lights with Shadows
        {
            auto lightView = registry->view<TransformComponent, DirectionalLightComponent>();
            for (entt::entity e : lightView)
            {
                const auto &light = registry->get<DirectionalLightComponent>(e);
                if (light.cascadeShadow)
                {
                    plan.hasActiveShadows = true;
                    break;
                }
            }
            if (!plan.hasActiveShadows)
            {
                auto ptView = registry->view<TransformComponent, RenderingComponent, PointLightComponent>();
                for (entt::entity e : ptView)
                {
                    const auto &[tr, rc, light] = ptView.get<TransformComponent, RenderingComponent, PointLightComponent>(e);
                    if (rc.visible && light.enabled && light.castShadow)
                    {
                        plan.hasActiveShadows = true;
                        break;
                    }
                }
            }
            if (!plan.hasActiveShadows)
            {
                auto spView = registry->view<TransformComponent, RenderingComponent, SpotLightComponent>();
                for (entt::entity e : spView)
                {
                    const auto &[tr, rc, light] = spView.get<TransformComponent, RenderingComponent, SpotLightComponent>(e);
                    if (rc.visible && light.enabled && light.castShadow)
                    {
                        plan.hasActiveShadows = true;
                        break;
                    }
                }
            }
        }

        // 7. Check for Selection / Object ID
        plan.requiresObjectId = (plan.HasRenderables() && !isGameCamera) || !m_SelectedEntities.empty();

        // 8. Check for Debug Overlays
        const bool wantsEntityNames = (drawDebug && sceneRenderSettings.showEntityNames) || m_Scene->showDebugEntityNames;
        const bool hasQueuedDebug = !m_Scene->GetDebugWorldTexts().empty() || !m_Scene->GetDebugLines().empty();
        if ((drawDebug && (sceneRenderSettings.showBoundingBox || sceneRenderSettings.showPhysicsCollider
            || sceneRenderSettings.showGIProbes || HasSelectedGIEntity())) || wantsEntityNames || hasQueuedDebug)
        {
            plan.requiresDebugOverlay = true;
        }

        // 9. Check for Grid
        if (drawDebug)
        {
            if (camera && camera->projectionType == ProjectionType::Orthographic)
            {
                plan.requiresGrid = sceneRenderSettings.worldGrid2D.enabled;
            }
            else
            {
                plan.requiresGrid = sceneRenderSettings.worldGrid3D.enabled;
            }
        }

        // 10. Gizmo & Post processing requirements
        plan.requiresGizmo = !isGameCamera && !m_GizmoDrawList.Empty();
        plan.requiresBloom = postProcessing.enableBloom && sceneRenderSettings.enableBloom;
        plan.requiresSSAO = postProcessing.enableSSAO;
        plan.requiresTAA = postProcessing.taaProperties.enable;

        return plan;
    }

    void SceneRenderer::Render(ICamera *camera, FrameContext *frameContext, bool drawDebug, RenderTarget *targetFramebuffer)
    {
        IGN_PROFILE_FUNCTION();

        if (!camera)
            return;

        if (m_ViewsRenderedThisFrame > 0)
        {
            // When rendering multiple viewports in the same frame (e.g. Editor Viewport + Game Viewport),
            // wait for the previous camera's command buffer to complete before modifying shared
            // FrameContext constant buffers (cameraBuffer, csmBuffer, etc.) and shared CSM depth maps.
            WaitForPreviousCommandBuffer();
            if (frameContext)
            {
                frameContext->objectAllocator.BeginFrame();
                frameContext->boneAllocator.BeginFrame();
                frameContext->instanceIndexAllocator.BeginFrame();
            }
        }
        ++m_ViewsRenderedThisFrame;

        Ref<CameraRenderTarget> target = GetOrCreateRenderTarget(camera);
        if (!target)
            return;

        EnsureSceneEnvironmentMap();

        // Scene post processing
        PostProcessing postProcessing = camera->postProcessing;
        CameraLens cameraLens = camera->lens;

        bool isGameCamera = false;
        if (Entity primaryCamera = m_Scene->GetPrimaryCamera())
        {
            const auto &cc = primaryCamera.GetComponent<CameraComponent>();
            postProcessing = cc.camera.postProcessing;
            cameraLens = cc.camera.lens;

            isGameCamera = camera == &cc.camera;
        }

        switch (sceneRenderSettings.sampleMethod)
        {
        case SampleMethod::NONE:
            postProcessing.taaProperties.enable = false;
            postProcessing.msaaProperties.enable = false;
            postProcessing.enableFXAA = false;
            sceneRenderSettings.enableFXAA = false;
            break;
        case SampleMethod::TAA:
            postProcessing.taaProperties.enable = true;
            postProcessing.taaProperties.blendFactor = sceneRenderSettings.taaProperties.blendFactor;
            postProcessing.msaaProperties.enable = false;
            postProcessing.enableFXAA = false;
            sceneRenderSettings.enableFXAA = false;
            break;
        case SampleMethod::MSAA:
            postProcessing.taaProperties.enable = false;
            postProcessing.msaaProperties.enable = true;
            postProcessing.msaaProperties.sampleCount = sceneRenderSettings.msaaProperties.sampleCount;
            postProcessing.enableFXAA = false;
            sceneRenderSettings.enableFXAA = false;
            break;
        case SampleMethod::FXAA:
            postProcessing.taaProperties.enable = false;
            postProcessing.msaaProperties.enable = false;
            postProcessing.enableFXAA = true;
            sceneRenderSettings.enableFXAA = true;
            break;
        }

        postProcessing.renderScale = glm::clamp(sceneRenderSettings.renderScale, 0.25f, 1.0f);
        postProcessing.enableBloom = postProcessing.enableBloom && sceneRenderSettings.enableBloom;

        const AOMode effectiveAOMode = (sceneRenderSettings.aoModeOverride >= 0)
            ? static_cast<AOMode>(std::clamp(sceneRenderSettings.aoModeOverride, 0, 2))
            : (postProcessing.enableSSAO ? postProcessing.aoMode : AOMode::Off);
        postProcessing.aoMode = effectiveAOMode;
        postProcessing.enableSSAO = (effectiveAOMode != AOMode::Off);
        const bool needsPrepassConsumers = (effectiveAOMode == AOMode::GTAO) || sceneRenderSettings.enableSSR;

        // 1. Build render plan before opening the command buffer so all render target /
        // post-process allocations & resizes happen while the GPU is synchronized.
        RenderPlan plan = BuildRenderPlan(camera, drawDebug, postProcessing, isGameCamera);

        {
            if (m_CascadedShadowMap && m_Scene && m_Scene->registry && plan.hasActiveShadows)
            {
                auto dirLightView = m_Scene->registry->view<DirectionalLightComponent>();
                for (entt::entity e : dirLightView)
                {
                    (void)e;
                    const auto quality = sceneRenderSettings.shadowQuality;
                    if (m_CascadedShadowMap->GetQuality() != quality)
                    {
                        m_CascadedShadowMap->Resize(quality);
                        m_ResizeWaitedThisFrame = true;
                    }
                    break;
                }
            }

            const bool msaaEnabled = postProcessing.msaaProperties.enable;
            int desiredSampleCount = msaaEnabled ? postProcessing.msaaProperties.sampleCount : 1;
            if (desiredSampleCount <= 1) desiredSampleCount = 1;
            else if (desiredSampleCount <= 2) desiredSampleCount = 2;
            else if (desiredSampleCount <= 4) desiredSampleCount = 4;
            else desiredSampleCount = 8;

            const uint32_t baseWidth = target->compositeRT ? target->compositeRT->GetWidth() : m_ViewportWidth;
            const uint32_t baseHeight = target->compositeRT ? target->compositeRT->GetHeight() : m_ViewportHeight;
            const uint32_t renderWidth = std::max(1u, static_cast<uint32_t>(std::round(static_cast<float>(baseWidth) * postProcessing.renderScale)));
            const uint32_t renderHeight = std::max(1u, static_cast<uint32_t>(std::round(static_cast<float>(baseHeight) * postProcessing.renderScale)));

            EnsureMSAARenderTargets(target, desiredSampleCount, renderWidth, renderHeight);
            if (target->sceneRT && (target->sceneRT->GetWidth() != renderWidth || target->sceneRT->GetHeight() != renderHeight))
            {
                if (!m_ResizeWaitedThisFrame)
                {
                    GPUUploadSync::DeviceWaitIdle(m_Device);
                    BindingCache::Clear();
                    ImGui_NRI::ClearTextureCache();
                    m_ResizeWaitedThisFrame = true;
                }
                target->sceneRT->Resize(renderWidth, renderHeight, false);
                if (target->selectionRT)
                    target->selectionRT->Resize(renderWidth, renderHeight, false);
                if (target->sceneResolvedRT)
                    target->sceneResolvedRT->Resize(renderWidth, renderHeight, false);
                target->debugRT = nullptr;
                target->depthPrepassRT = nullptr;
                target->prevSceneColor.reset();
                target->prevSceneColorValid = false;
                m_CompositeBindingSetCache.clear();
            }
            const bool depthPrepassWillRun = sceneRenderSettings.enableDepthPrepass && needsPrepassConsumers;
            if (depthPrepassWillRun)
            {
                EnsureDepthPrepassRT(target, renderWidth, renderHeight);
                if (effectiveAOMode == AOMode::GTAO)
                {
                    GetOrCreateGTAOs(camera, renderWidth, renderHeight, sceneRenderSettings.gtaoResolutionScale);
                }
                if (sceneRenderSettings.enableSSR)
                {
                    GetOrCreateSSRs(camera, renderWidth, renderHeight, sceneRenderSettings.ssrResolutionScale);
                    EnsurePrevSceneColor(target, renderWidth, renderHeight);
                }
            }

            if (plan.hasWidgets || plan.hasScreenText)
            {
                EnsureWidgetRT(target, baseWidth, baseHeight);
            }
            if (plan.requiresDebugOverlay)
            {
                EnsureDebugRT(target, renderWidth, renderHeight);
            }
            if (plan.requiresGizmo)
            {
                EnsureGizmoRT(target, baseWidth, baseHeight);
            }
            if (desiredSampleCount > 1 && plan.requiresObjectId)
            {
                if (!target->objectIdResolveRT)
                {
                    RenderTargetCreateInfo createInfo = {};
                    createInfo.width = renderWidth;
                    createInfo.height = renderHeight;
                    createInfo.sampleCount = 1;
                    FramebufferAttachments objIdResolveAtt{ "[Scene Object ID Resolve]", nri::Format::R32_UINT, nri::Layout::COLOR_ATTACHMENT };
                    objIdResolveAtt.allowHostReadback = true;
                    createInfo.attachments = { objIdResolveAtt };
                    target->objectIdResolveRT = RenderTarget::Create(createInfo, "[Scene Renderer] Object ID Resolve RT");
                }
                else if (target->objectIdResolveRT->GetWidth() != renderWidth || target->objectIdResolveRT->GetHeight() != renderHeight)
                {
                    target->objectIdResolveRT->Resize(renderWidth, renderHeight, false);
                }
            }
            if (!isGameCamera && !m_SelectedEntities.empty())
            {
                EnsureSelectionRT(target, renderWidth, renderHeight);
            }
            if (postProcessing.taaProperties.enable)
            {
                EnsureTAAHistoryRT(target, baseWidth, baseHeight);
            }
            if (!isGameCamera && m_OutlineJFA && !m_SelectedEntities.empty())
            {
                if (!m_OutlineJFA->GetOutputTexture()
                    || m_OutlineJFA->GetOutputTexture()->GetWidth() != static_cast<int>(renderWidth)
                    || m_OutlineJFA->GetOutputTexture()->GetHeight() != static_cast<int>(renderHeight))
                {
                    m_OutlineJFA->CreateOutputTexture(renderWidth, renderHeight);
                }
            }
            if (postProcessing.enableBloom)
            {
                const uint32_t bloomWidth = std::max(1u, static_cast<uint32_t>(std::round(static_cast<float>(renderWidth) * sceneRenderSettings.bloomResolutionScale)));
                const uint32_t bloomHeight = std::max(1u, static_cast<uint32_t>(std::round(static_cast<float>(renderHeight) * sceneRenderSettings.bloomResolutionScale)));
                const auto &blooms = GetOrCreateBlooms(camera);
                for (const auto &b : blooms)
                {
                    if (b)
                        b->Resize(bloomWidth, bloomHeight);
                }
            }
            if (effectiveAOMode == AOMode::SSAO && target->msaaSampleCount == 1)
            {
                // Ensure SSAOs are resized before recording if already created
                if (auto it = m_SSAOs.find(camera); it != m_SSAOs.end())
                {
                    for (const auto &s : it->second)
                    {
                        if (s)
                            s->Resize(renderWidth, renderHeight);
                    }
                }
            }
        }

        // Create fresh command buffer for this frame
        nri::CommandBuffer *cmd = BeginCommandBuffer();
        if (!cmd)
            return;

        GPUTimer &gpuTimer = m_GPUTimers[GetActiveCommandBufferSlotIndex()];
        gpuTimer.BeginFrame(cmd);
        if (!gpuTimer.GetResultsMs().empty())
        {
            m_LastGPUTimingsMs = gpuTimer.GetResultsMs();
        }
        {
            IGN_PROFILE_SCOPE("SceneRenderer::RecordEditorCommandList");

            const glm::mat4 camView = camera->GetView();
            const glm::mat4 unjitteredProj = camera->GetProjection();
            target->currUnjitteredViewProj = unjitteredProj * camView;
            target->taaCurrJitterUV = glm::vec2(0.0f);

            glm::mat4 projection = unjitteredProj;
            if (postProcessing.taaProperties.enable && target->sceneRT)
            {
                const glm::vec2 jitter = GetTAAJitter(m_TAAFrameIndex, target->sceneRT->GetWidth(), target->sceneRT->GetHeight());
                if (camera->projectionType == ProjectionType::Orthographic)
                {
                    projection[3][0] += jitter.x;
                    projection[3][1] += jitter.y;
                    target->taaCurrJitterUV = glm::vec2(jitter.x * 0.5f, jitter.y * 0.5f);
                }
                else
                {
                    projection[2][0] += jitter.x;
                    projection[2][1] += jitter.y;
                    target->taaCurrJitterUV = glm::vec2(-jitter.x * 0.5f, -jitter.y * 0.5f);
                }
            }

            // 2. Empty-Scene Fast Path
            if (plan.IsEmptyScene())
            {
                IGN_PROFILE_SCOPE("SceneRenderer::EmptySceneFastPath");

                CameraBufferData cameraData = { projection, camera->GetView(), glm::vec4(camera->position, 1.0f) };
                frameContext->cameraBuffer.SetData(&cameraData, sizeof(cameraData));
                frameContext->sceneBuffer.SetData(&m_SceneGPUData, sizeof(m_SceneGPUData));

                CSM_GPUData sceneCascadeData = {};
                sceneCascadeData.cascadeIndex = -1;
                sceneCascadeData.shadowStrength = 0.0f;
                frameContext->csmBuffer.SetData(&sceneCascadeData, sizeof(sceneCascadeData));

                if (targetFramebuffer)
                {
                    targetFramebuffer->SetClearColorAttachmentFloat(glm::vec4(0.0f), 0);
                    targetFramebuffer->BeginRendering(cmd, true, false);
                    targetFramebuffer->EndRendering(cmd);
                }
                else
                {
                    target->compositeRT->SetClearColorAttachmentFloat(glm::vec4(0.0f), 0);
                    target->compositeRT->BeginRendering(cmd, true, false);
                    target->compositeRT->EndRendering(cmd);
                }

                if (target->previousPlan.requiresDebugOverlay && target->debugRT)
                {
                    target->debugRT->SetClearColorAttachmentFloat(glm::vec4(0.0f), 0);
                    target->debugRT->SetClearColorAttachmentUint(0xFFFFFFFFu, 1);
                    target->debugRT->BeginRendering(cmd, true, target->debugRT->HasDepthAttachment());
                    target->debugRT->EndRendering(cmd);
                }

                if ((target->previousPlan.hasWidgets || target->previousPlan.hasScreenText) && target->widgetRT)
                {
                    target->widgetRT->SetClearColorAttachmentFloat(glm::vec4(0.0f), 0);
                    target->widgetRT->SetClearDepthAttachment(1.0f, 0);
                    target->widgetRT->BeginRendering(cmd, true, target->widgetRT->HasDepthAttachment());
                    target->widgetRT->EndRendering(cmd);
                }

                if (target->previousPlan.requiresGizmo && target->gizmoRT)
                {
                    target->gizmoRT->SetClearColorAttachmentFloat(glm::vec4(0.0f), 0);
                    target->gizmoRT->SetClearDepthAttachment(1.0f, 0);
                    target->gizmoRT->BeginRendering(cmd, true, target->gizmoRT->HasDepthAttachment());
                    target->gizmoRT->EndRendering(cmd);
                }

                if (plan.requiresGrid)
                {
                    RenderTarget *destFb = targetFramebuffer ? targetFramebuffer : target->compositeRT->GetFramebuffer();
                    int gridPlaneMode = 0;
                    if (camera && camera->projectionType == ProjectionType::Orthographic)
                    {
                        const glm::vec3 fwd = camera->GetForwardDirection();
                        if (std::abs(fwd.z) > 0.995f)
                            gridPlaneMode = 1;
                        else if (std::abs(fwd.x) > 0.995f)
                            gridPlaneMode = 2;
                    }
                    const bool use2DGridStyle = (gridPlaneMode == 1);
                    DrawDebugGrid(cmd, destFb, frameContext, use2DGridStyle ? sceneRenderSettings.worldGrid2D : sceneRenderSettings.worldGrid3D, gridPlaneMode);
                }

                SubmitCommandBuffer(cmd);
                target->previousPlan = plan;
                return;
            }

            // Full render path
            CollectSceneLighting(frameContext);

            CameraBufferData cameraData = { projection, camera->GetView(), glm::vec4(camera->position, 1.0f) };
            {
                IGN_PROFILE_SCOPE("SceneRenderer::WriteFrameData");
                frameContext->cameraBuffer.SetData(&cameraData, sizeof(cameraData));
                frameContext->sceneBuffer.SetData(&m_SceneGPUData, sizeof(m_SceneGPUData));
            }

            m_FramePacket.view = camera->GetView();
            m_FramePacket.projection = projection;
            m_FramePacket.viewProjection = projection * m_FramePacket.view;
            m_FramePacket.cameraPosition = camera->position;
            m_FramePacket.isGameCamera = isGameCamera;
            m_FramePacket.drawDebug = drawDebug;

            if (plan.hasMeshes || plan.hasTerrain)
            {
                PreallocateGPUData(cmd, frameContext);
            }
            else
            {
                m_FramePacket.Clear();
            }

            if (m_WorldEnvironment && m_WorldEnvironment->environment && !m_WorldEnvironment->gpuInitialized && !m_WorldEnvironment->dirtyEnvironment)
            {
                m_WorldEnvironment->environment->WriteBuffer(cmd);
                m_WorldEnvironment->gpuInitialized = true;
            }

            const auto width = target->compositeRT ? target->compositeRT->GetWidth() : m_ViewportWidth;
            const auto height = target->compositeRT ? target->compositeRT->GetHeight() : m_ViewportHeight;
            const auto renderWidth = target->sceneRT ? target->sceneRT->GetWidth() : width;
            const auto renderHeight = target->sceneRT ? target->sceneRT->GetHeight() : height;
            const bool depthPrepassEnabled = sceneRenderSettings.enableDepthPrepass && needsPrepassConsumers
                && (plan.hasMeshes || plan.hasTerrain) && target->depthPrepassRT != nullptr;
            const bool sharePrepassDepth = depthPrepassEnabled && target->msaaSampleCount == 1;
            const bool drawWorldEnv = m_WorldEnvironment && m_WorldEnvironment->environment && !m_WorldEnvironment->dirtyEnvironment;
            const bool msaaActive = target->msaaSampleCount > 1 && target->sceneResolvedRT;

            const uint32_t currHistoryIndex = static_cast<uint32_t>(m_TAAFrameIndex & 1u);
            const uint32_t previousHistoryIndex = static_cast<uint32_t>((m_TAAFrameIndex ^ 1u) & 1u);
            RenderTarget *finalCompositeFB = targetFramebuffer ? targetFramebuffer : target->compositeRT->GetFramebuffer();
            const bool hasExternalTarget = targetFramebuffer && target->compositeRT && targetFramebuffer != target->compositeRT->GetFramebuffer();
            const bool mirrorCompositeForAgent = hasExternalTarget && AgentController::IsAutomationActive();
            const bool hasUI = plan.hasWidgets || plan.hasScreenText;
            const bool hasDebug = plan.requiresDebugOverlay;
            const bool taaUsesHistoryRT = postProcessing.taaProperties.enable
                && !sceneRenderSettings.enableFXAA
                && target->taaHistoryRT[currHistoryIndex] != nullptr;

            // Build RenderGraph for the frame
            m_RenderGraph.Reset();

            struct RGFrameState
            {
                bool gtaoActive = false;
                int32_t gtaoBindlessIdx = -1;
                bool ssrActive = false;
                int32_t ssrBindlessIdx = -1;
                Ref<Texture> edgeTexture;
                Ref<Texture> bloomTexture;
                Ref<Texture> ssaoTexture;
                Ref<Texture> gizmoTexture;
            } rgState;

            auto importIfValid = [&](const std::string &name, const Ref<Texture> &tex) -> RGTextureHandle
            {
                return tex ? m_RenderGraph.ImportTexture(name, tex) : RGTextureHandle{};
            };

            RGTextureHandle sceneColorH = importIfValid("Scene.Color", target->sceneRT ? target->sceneRT->GetColorAttachment(0) : nullptr);
            RGTextureHandle sceneObjectIdH = importIfValid("Scene.ObjectID", (target->sceneRT && target->sceneRT->GetColorAttachmentCount() > 1) ? target->sceneRT->GetColorAttachment(1) : nullptr);
            RGTextureHandle sceneDepthH = importIfValid("Scene.Depth", target->sceneRT ? target->sceneRT->GetDepthAttachment() : nullptr);
            RGTextureHandle sceneResolvedH = importIfValid("Scene.ResolvedColor", msaaActive ? target->sceneResolvedRT->GetColorAttachment(0) : nullptr);
            RGTextureHandle objectIdResolveH = importIfValid("Scene.ObjectIDResolved", (msaaActive && plan.requiresObjectId && target->objectIdResolveRT) ? target->objectIdResolveRT->GetColorAttachment(0) : nullptr);

            RGTextureHandle selectionColorH = importIfValid("Selection.Color", (!isGameCamera && !m_SelectedEntities.empty() && target->selectionRT) ? target->selectionRT->GetColorAttachment(0) : nullptr);
            RGTextureHandle selectionObjectIdH = importIfValid("Selection.ObjectID", (!isGameCamera && !m_SelectedEntities.empty() && target->selectionRT && target->selectionRT->GetColorAttachmentCount() > 1) ? target->selectionRT->GetColorAttachment(1) : nullptr);

            RGTextureHandle prepassNormalH = importIfValid("Prepass.Normal", (depthPrepassEnabled && target->depthPrepassRT) ? target->depthPrepassRT->GetColorAttachment(0) : nullptr);
            RGTextureHandle prepassDepthH = importIfValid("Prepass.Depth", (depthPrepassEnabled && target->depthPrepassRT) ? target->depthPrepassRT->GetDepthAttachment() : nullptr);
            if (sharePrepassDepth && prepassDepthH.IsValid())
            {
                prepassDepthH = sceneDepthH;
            }

            RGTextureHandle prevSceneColorH = importIfValid("SSR.PrevSceneColor", (sceneRenderSettings.enableSSR && target->prevSceneColor) ? target->prevSceneColor : nullptr);
            RGTextureHandle widgetColorH = importIfValid("UI.WidgetColor", target->widgetRT ? target->widgetRT->GetColorAttachment(0) : nullptr);
            RGTextureHandle widgetDepthH = importIfValid("UI.WidgetDepth", target->widgetRT ? target->widgetRT->GetDepthAttachment() : nullptr);
            RGTextureHandle debugColorH = importIfValid("Debug.Color", target->debugRT ? target->debugRT->GetColorAttachment(0) : nullptr);
            RGTextureHandle debugObjectIdH = importIfValid("Debug.ObjectID", (target->debugRT && target->debugRT->GetColorAttachmentCount() > 1) ? target->debugRT->GetColorAttachment(1) : nullptr);
            RGTextureHandle debugDepthH = importIfValid("Debug.Depth", target->debugRT ? target->debugRT->GetDepthAttachment() : nullptr);
            RGTextureHandle gizmoColorH = importIfValid("Gizmo.Color", target->gizmoRT ? target->gizmoRT->GetColorAttachment(0) : nullptr);
            RGTextureHandle gizmoDepthH = importIfValid("Gizmo.Depth", target->gizmoRT ? target->gizmoRT->GetDepthAttachment() : nullptr);

            RGTextureHandle prevTaaHistoryH = importIfValid("TAA.PrevHistory", (target->taaHistoryValid && target->taaHistoryRT[previousHistoryIndex]) ? target->taaHistoryRT[previousHistoryIndex]->GetColorAttachment(0) : nullptr);
            RGTextureHandle currTaaHistoryH = importIfValid("TAA.CurrHistory", (taaUsesHistoryRT && target->taaHistoryRT[currHistoryIndex]) ? target->taaHistoryRT[currHistoryIndex]->GetColorAttachment(0) : nullptr);

            RGTextureHandle finalOutH = importIfValid("Composite.FinalOutput", (finalCompositeFB && finalCompositeFB->GetColorAttachmentCount() > 0) ? finalCompositeFB->GetColorAttachment(0) : nullptr);
            RGTextureHandle mirrorOutH = importIfValid("Composite.MirrorOutput",
                ((mirrorCompositeForAgent || (sceneRenderSettings.enableFXAA && postProcessing.taaProperties.enable && hasExternalTarget))
                    && target->compositeRT && target->compositeRT->GetFramebuffer() != finalCompositeFB
                    && target->compositeRT->GetColorAttachmentCount() > 0)
                ? target->compositeRT->GetColorAttachment(0)
                : nullptr);

            RGTextureHandle csmDepthH = importIfValid("Shadow.CSMDepth", m_CascadedShadowMap ? m_CascadedShadowMap->GetDepthTexture(frameContext->frameIndexInFlight) : nullptr);
            RGTextureHandle skyEnvH = importIfValid("Sky.EnvironmentLUT", GetEnvironmentMapColorTexture());

            // 1. Auxiliary Target Clears
            m_RenderGraph.AddPass("AuxTargetClear", RGPassType::Graphics,
                [&](RGPassBuilder &b)
                {
                    b.HasSideEffects();
                },
                [&](nri::CommandBuffer *c, const RGPassResources &)
                {
                    target->sceneRT->SetClearColorAttachmentFloat(glm::vec4(0.0f), 0);
                    if (target->sceneRT->GetColorAttachmentCount() > 1)
                        target->sceneRT->SetClearColorAttachmentUint(0xFFFFFFFFu, 1);
                    target->sceneRT->SetClearDepthAttachment(1.0f, 0);

                    if (depthPrepassEnabled && target->depthPrepassRT)
                    {
                        target->depthPrepassRT->SetClearColorAttachmentFloat(glm::vec4(0.0f), 0);
                        target->depthPrepassRT->SetClearDepthAttachment(1.0f, 0);
                    }

                    if (target->widgetRT)
                    {
                        target->widgetRT->SetClearColorAttachmentFloat(glm::vec4(0.0f), 0);
                        target->widgetRT->SetClearDepthAttachment(1.0f, 0);
                        if ((plan.hasWidgets || plan.hasScreenText) || (target->previousPlan.hasWidgets || target->previousPlan.hasScreenText))
                        {
                            target->widgetRT->BeginRendering(c, true, target->widgetRT->HasDepthAttachment());
                            target->widgetRT->EndRendering(c);
                        }
                    }

                    if (target->debugRT)
                    {
                        target->debugRT->SetClearColorAttachmentFloat(glm::vec4(0.0f), 0);
                        target->debugRT->SetClearColorAttachmentUint(0xFFFFFFFFu, 1);
                        if (plan.requiresDebugOverlay || target->previousPlan.requiresDebugOverlay)
                        {
                            target->debugRT->BeginRendering(c, true, target->debugRT->HasDepthAttachment());
                            target->debugRT->EndRendering(c);
                        }
                    }

                    if (target->gizmoRT)
                    {
                        target->gizmoRT->SetClearColorAttachmentFloat(glm::vec4(0.0f), 0);
                        target->gizmoRT->SetClearDepthAttachment(1.0f, 0);
                        if (plan.requiresGizmo || target->previousPlan.requiresGizmo)
                        {
                            target->gizmoRT->BeginRendering(c, true, target->gizmoRT->HasDepthAttachment());
                            target->gizmoRT->EndRendering(c);
                        }
                    }
                });

            // 2. Shadow Pass
            m_RenderGraph.AddPass("ShadowPass", RGPassType::Graphics,
                [&](RGPassBuilder &b)
                {
                    b.SetGPUTimerZone("ShadowPass");
                    if (csmDepthH.IsValid())
                        b.ProduceExternalTexture(csmDepthH);
                    b.HasSideEffects();
                },
                [&](nri::CommandBuffer *c, const RGPassResources &)
                {
                    ShadowPass(c, camera, frameContext);
                });

            // 3. Procedural Sky LUT
            if (drawWorldEnv && m_WorldEnvironment->skyType == SkyType::ProceduralSky && m_WorldEnvironment->environment->GetProceduralSky())
            {
                m_RenderGraph.AddPass("ProceduralSkyLUT", RGPassType::Compute,
                    [&](RGPassBuilder &b)
                    {
                        b.SetGPUTimerZone("ProceduralSkyLUT");
                        if (skyEnvH.IsValid())
                            b.ProduceExternalTexture(skyEnvH);
                        b.HasSideEffects();
                    },
                    [&](nri::CommandBuffer *c, const RGPassResources &)
                    {
                        glm::vec3 sunDir = glm::vec3(m_SceneGPUData.sunDirection);
                        glm::vec3 sunCol = glm::vec3(m_SceneGPUData.sunColor);
                        float sunIntensity = glm::clamp(m_SceneGPUData.sunColor.a, 0.1f, 5.0f);
                        float sunRadius = m_SceneGPUData.sunAngularRadius;

                        m_WorldEnvironment->environment->GetProceduralSky()->GetParams() = m_WorldEnvironment->atmosphereParams;
                        m_WorldEnvironment->environment->GetProceduralSky()->RenderLUTs(c, sunDir, sunCol, sunIntensity, sunRadius, camera->position);
                    });
            }

            // 4. Sky IBL
            m_RenderGraph.AddPass("SkyIBL", RGPassType::Compute,
                [&](RGPassBuilder &b)
                {
                    b.SetGPUTimerZone("SkyIBL");
                    if (skyEnvH.IsValid())
                        b.ReadTexture(skyEnvH, nri::StageBits::COMPUTE_SHADER);
                    b.HasSideEffects();
                },
                [&](nri::CommandBuffer *c, const RGPassResources &)
                {
                    IGN_PROFILE_SCOPE("SceneRenderer::UpdateSkyIBL");
                    UpdateSkyIBL(c, camera, frameContext);
                });

            // 5. Depth-Normal Prepass + GTAO + SSR
            RGTextureHandle gtaoOutH{};
            RGTextureHandle ssrOutH{};
            if (depthPrepassEnabled && target->depthPrepassRT)
            {
                const uint32_t effectSlot = target->prepassEffectSlotCursor++;

                m_RenderGraph.AddPass("DepthNormalPrepass", RGPassType::Graphics,
                    [&](RGPassBuilder &b)
                    {
                        b.SetGPUTimerZone("DepthNormalPrepass");
                        b.WriteColor(prepassNormalH);
                        b.WriteDepth(prepassDepthH);
                    },
                    [&](nri::CommandBuffer *c, const RGPassResources &)
                    {
                        IGN_PROFILE_SCOPE("SceneRenderer::DepthNormalPrepass");
                        DepthPrepass(c, camera, frameContext, target->depthPrepassRT->GetFramebuffer());
                    });

                if (effectiveAOMode == AOMode::GTAO)
                {
                    auto gtaoIt = m_GTAOs.find(camera);
                    Ref<GTAO> gtao = (gtaoIt != m_GTAOs.end() && !gtaoIt->second.empty())
                        ? gtaoIt->second[effectSlot % gtaoIt->second.size()] : nullptr;
                    if (gtao && gtao->GetAOTexture() && prepassDepthH.IsValid())
                    {
                        gtaoOutH = importIfValid("GTAO.Output", gtao->GetAOTexture());
                        m_RenderGraph.AddPass("GTAO", RGPassType::Compute,
                            [&](RGPassBuilder &b)
                            {
                                b.SetGPUTimerZone("GTAO");
                                b.ReadDepthTexture(prepassDepthH, nri::StageBits::COMPUTE_SHADER);
                                b.ReadTexture(prepassNormalH, nri::StageBits::COMPUTE_SHADER);
                                b.ProduceExternalTexture(gtaoOutH);
                            },
                            [&, gtao, postProcessing](nri::CommandBuffer *c, const RGPassResources &)
                            {
                                IGN_PROFILE_SCOPE("SceneRenderer::GTAOPass");
                                GTAOQualitySettings gtaoQuality;
                                gtaoQuality.sliceCount = sceneRenderSettings.gtaoSliceCount;
                                gtaoQuality.stepsPerSlice = sceneRenderSettings.gtaoStepsPerSlice;
                                gtaoQuality.denoiseRadius = sceneRenderSettings.gtaoDenoiseRadius;
                                gtaoQuality.upsampleMode = sceneRenderSettings.gtaoUpsampleMode;
                                gtao->Build(c, target->depthPrepassRT->GetDepthAttachment(), target->depthPrepassRT->GetColorAttachment(0),
                                    camera, postProcessing, m_TAAFrameIndex, gtaoQuality);
                                Ref<Texture> gtaoTex = gtao->GetAOTexture();
                                rgState.gtaoBindlessIdx = gtaoTex ? static_cast<int32_t>(gtaoTex->GetBindlessIndex()) : -1;
                                rgState.gtaoActive = (rgState.gtaoBindlessIdx > 0);
                            });
                    }
                }

                if (sceneRenderSettings.enableSSR && target->prevSceneColorValid && prevSceneColorH.IsValid() && prepassDepthH.IsValid())
                {
                    auto ssrIt = m_SSRs.find(camera);
                    const size_t ssrCount = (ssrIt != m_SSRs.end()) ? ssrIt->second.size() : 0;
                    Ref<SSR> ssr = (ssrCount > 0) ? ssrIt->second[effectSlot % ssrCount] : nullptr;
                    Ref<SSR> prevSsr = (ssrCount > 1) ? ssrIt->second[(effectSlot + ssrCount - 1) % ssrCount] : nullptr;
                    Ref<Texture> prevSsrTex = prevSsr ? prevSsr->GetSSRTexture() : nullptr;
                    if (ssr && ssr->GetSSRTexture())
                    {
                        ssrOutH = importIfValid("SSR.Output", ssr->GetSSRTexture());
                        m_RenderGraph.AddPass("SSR", RGPassType::Compute,
                            [&](RGPassBuilder &b)
                            {
                                b.SetGPUTimerZone("SSR");
                                b.ReadDepthTexture(prepassDepthH, nri::StageBits::COMPUTE_SHADER);
                                b.ReadTexture(prepassNormalH, nri::StageBits::COMPUTE_SHADER);
                                b.ReadTexture(prevSceneColorH, nri::StageBits::COMPUTE_SHADER);
                                b.ProduceExternalTexture(ssrOutH);
                            },
                            [&, ssr, prevSsrTex, projection](nri::CommandBuffer *c, const RGPassResources &)
                            {
                                IGN_PROFILE_SCOPE("SceneRenderer::SSRPass");
                                ssr->Build(c, target->depthPrepassRT->GetDepthAttachment(), target->depthPrepassRT->GetColorAttachment(0),
                                    target->prevSceneColor, prevSsrTex, target->ssrHistoryValid, camera, projection, target->prevViewProj,
                                    sceneRenderSettings.ssrMaxRoughness, m_TAAFrameIndex,
                                    sceneRenderSettings.ssrMaxSteps, sceneRenderSettings.ssrBinarySearchSteps);
                                rgState.ssrBindlessIdx = static_cast<int32_t>(ssr->GetSSRTexture()->GetBindlessIndex());
                                rgState.ssrActive = (rgState.ssrBindlessIdx > 0);
                                target->ssrHistoryValid = rgState.ssrActive;
                            });
                    }
                }
                else
                {
                    target->ssrHistoryValid = false;
                }
            }

            // 6. Particle Simulation (Compute)
            if (plan.hasParticles && m_Scene && m_Scene->registry)
            {
                m_RenderGraph.AddPass("ParticleSimulate", RGPassType::Compute,
                    [&](RGPassBuilder &b)
                    {
                        b.HasSideEffects();
                    },
                    [&](nri::CommandBuffer *c, const RGPassResources &)
                    {
                        const float dt = Application::GetDeltaTime();
                        auto particleView = m_Scene->registry->view<TransformComponent, RenderingComponent, ParticleSystemComponent>();
                        for (entt::entity e : particleView)
                        {
                            auto [tr, rc, pc] = particleView.get<TransformComponent, RenderingComponent, ParticleSystemComponent>(e);
                            if (!rc.visible || !pc.isPlaying)
                                continue;

                            if (!pc.system)
                            {
                                pc.system = ParticleSystem::Create(pc.settings.maxParticles);
                                pc.system->Reset(c);
                            }

                            if (m_ViewsRenderedThisFrame <= 1)
                            {
                                pc.system->Simulate(c, dt, tr.world.translation, pc.settings);
                            }
                        }
                    });
            }

            // 7. Color Pass
            m_RenderGraph.AddPass("ColorPass", RGPassType::Graphics,
                [&](RGPassBuilder &b)
                {
                    b.SetGPUTimerZone("ColorPass");
                    if (csmDepthH.IsValid())
                        b.ReadDepthTexture(csmDepthH, nri::StageBits::FRAGMENT_SHADER);
                    if (gtaoOutH.IsValid())
                        b.ReadTexture(gtaoOutH, nri::StageBits::FRAGMENT_SHADER);
                    if (ssrOutH.IsValid())
                        b.ReadTexture(ssrOutH, nri::StageBits::FRAGMENT_SHADER);

                    b.WriteColor(sceneColorH);
                    if (sceneObjectIdH.IsValid())
                        b.WriteColor(sceneObjectIdH);
                    if (sceneDepthH.IsValid())
                    {
                        if (sharePrepassDepth)
                            b.ReadDepthAttachment(sceneDepthH);
                        else
                            b.WriteDepth(sceneDepthH);
                    }
                    if (selectionColorH.IsValid())
                        b.WriteColor(selectionColorH);
                    if (selectionObjectIdH.IsValid())
                        b.WriteColor(selectionObjectIdH);
                },
                [&, postProcessing, depthPrepassEnabled, sharePrepassDepth, drawWorldEnv, renderWidth, renderHeight](nri::CommandBuffer *c, const RGPassResources &)
                {
                    m_GIGPUData.aoMode = rgState.gtaoActive ? static_cast<int32_t>(AOMode::GTAO) : static_cast<int32_t>(AOMode::Off);
                    m_GIGPUData.aoIntensity = postProcessing.aoIntensity;
                    m_GIGPUData.aoPower = postProcessing.aoPower;
                    m_GIGPUData.gtaoTextureIndex = rgState.gtaoActive ? rgState.gtaoBindlessIdx : -1;
                    m_GIGPUData.ssrTextureIndex = rgState.ssrActive ? rgState.ssrBindlessIdx : -1;
                    m_GIGPUData.ssrIntensity = sceneRenderSettings.ssrIntensity;
                    m_GIGPUData.ssrMaxRoughness = sceneRenderSettings.ssrMaxRoughness;
                    m_GIGPUData.renderFeatureFlags =
                        (sceneRenderSettings.enableSpecularAA ? 1u : 0u) |
                        (sceneRenderSettings.enableSSR ? 2u : 0u);
                    m_GIGPUData.viewportInvSizeAndFlags = glm::vec4(
                        1.0f / static_cast<float>(std::max(renderWidth, 1u)),
                        1.0f / static_cast<float>(std::max(renderHeight, 1u)),
                        depthPrepassEnabled ? 1.0f : 0.0f,
                        1.0f);
                    frameContext->giBuffer.SetData(&m_GIGPUData, sizeof(m_GIGPUData));

                    bool sceneColorCleared = false;
                    bool sceneDepthCleared = sharePrepassDepth;
                    m_ColorPassDepthReadOnly = sharePrepassDepth;

                    RenderTarget *sceneFramebuffer = target->sceneRT->GetFramebuffer();
                    RenderTarget *selectionFramebuffer = target->selectionRT ? target->selectionRT->GetFramebuffer() : nullptr;
                    ColorPass(c, camera, frameContext, sceneFramebuffer, selectionFramebuffer, drawDebug, plan.has2D, drawWorldEnv, sceneColorCleared, sceneDepthCleared);
                    m_ColorPassDepthReadOnly = false;
                });

            // 8. UI Pass (RmlUi + screen-space text)
            if ((plan.hasWidgets || plan.hasScreenText) && target->widgetRT)
            {
                m_RenderGraph.AddPass("UIPass", RGPassType::Graphics,
                    [&](RGPassBuilder &b)
                    {
                        b.SetGPUTimerZone("UIPass");
                        b.WriteColor(widgetColorH);
                        if (widgetDepthH.IsValid())
                            b.WriteDepth(widgetDepthH);
                    },
                    [&](nri::CommandBuffer *c, const RGPassResources &)
                    {
                        UIPass(c, camera, target->widgetRT->GetFramebuffer(), frameContext);
                    });
            }

            // 9. Debug Pass
            if (plan.requiresDebugOverlay && target->debugRT)
            {
                m_RenderGraph.AddPass("DebugPass", RGPassType::Graphics,
                    [&](RGPassBuilder &b)
                    {
                        b.SetGPUTimerZone("DebugPass");
                        b.WriteColor(debugColorH);
                        if (debugObjectIdH.IsValid())
                            b.WriteColor(debugObjectIdH);
                        if (debugDepthH.IsValid())
                            b.WriteDepth(debugDepthH);
                    },
                    [&](nri::CommandBuffer *c, const RGPassResources &)
                    {
                        DebugPass(c, camera, target->debugRT->GetFramebuffer(), frameContext);
                    });
            }

            // 10. MSAA Resolve (Color + ObjectID)
            if (msaaActive)
            {
                m_RenderGraph.AddPass("MSAAResolve", RGPassType::Transfer,
                    [&](RGPassBuilder &b)
                    {
                        b.SetGPUTimerZone("MSAAResolve");
                        b.ResolveSource(sceneColorH);
                        b.ResolveDest(sceneResolvedH);
                        if (plan.requiresObjectId && sceneObjectIdH.IsValid() && objectIdResolveH.IsValid())
                        {
                            b.ReadTexture(sceneObjectIdH, nri::StageBits::FRAGMENT_SHADER);
                            b.WriteColor(objectIdResolveH);
                        }
                    },
                    [&](nri::CommandBuffer *c, const RGPassResources &)
                    {
                        IGN_PROFILE_SCOPE("SceneRenderer::MSAAResolve");
                        Ref<Texture> msaaColor = target->sceneRT->GetColorAttachment(0);
                        Ref<Texture> resolvedColor = target->sceneResolvedRT->GetColorAttachment(0);
                        if (msaaColor && resolvedColor && msaaColor->GetHandle() && resolvedColor->GetHandle())
                        {
                            const auto &nri = DeviceManager::GetInstance()->GetCoreInterface();
                            nri.CmdResolveTexture(*c, *resolvedColor->GetHandle(), nullptr, *msaaColor->GetHandle(), nullptr, nri::ResolveOp::AVERAGE);
                        }

                        if (plan.requiresObjectId)
                        {
                            ObjectIdResolvePass(c, target);
                        }
                    });
            }

            RGTextureHandle singleSampleSceneColorH = msaaActive ? sceneResolvedH : sceneColorH;
            RGTextureHandle resolvedOrSceneObjectIdH = (msaaActive && objectIdResolveH.IsValid()) ? objectIdResolveH : sceneObjectIdH;

            // 11. Copy Single-Sample HDR Scene Color for next frame's SSR
            if (sceneRenderSettings.enableSSR && prevSceneColorH.IsValid() && singleSampleSceneColorH.IsValid())
            {
                m_RenderGraph.AddPass("SSRCopyPrevColor", RGPassType::Transfer,
                    [&](RGPassBuilder &b)
                    {
                        b.SetGPUTimerZone("SSRCopyPrevColor");
                        b.CopySource(singleSampleSceneColorH);
                        b.CopyDest(prevSceneColorH);
                        b.HasSideEffects();
                    },
                    [&](nri::CommandBuffer *c, const RGPassResources &res)
                    {
                        IGN_PROFILE_SCOPE("SceneRenderer::SSRCopyPrevColor");
                        Ref<Texture> srcColor = res.GetTexture(singleSampleSceneColorH);
                        if (srcColor && srcColor->GetHandle() && target->prevSceneColor && target->prevSceneColor->GetHandle()
                            && srcColor->GetWidth() == target->prevSceneColor->GetWidth()
                            && srcColor->GetHeight() == target->prevSceneColor->GetHeight())
                        {
                            const auto &nri = DeviceManager::GetInstance()->GetCoreInterface();
                            nri.CmdCopyTexture(*c, *target->prevSceneColor->GetHandle(), nullptr, *srcColor->GetHandle(), nullptr);
                            target->prevViewProj = camera->GetProjection() * camera->GetView();
                            target->prevSceneColorValid = true;
                        }
                    });
            }

            // 12. Selection Outline JFA
            RGTextureHandle edgeOutH{};
            if (!isGameCamera && m_OutlineJFA && !m_SelectedEntities.empty() && selectionObjectIdH.IsValid()
                && m_OutlineJFA->GetOutputTexture()
                && m_OutlineJFA->GetOutputTexture()->GetWidth() == static_cast<int>(renderWidth)
                && m_OutlineJFA->GetOutputTexture()->GetHeight() == static_cast<int>(renderHeight))
            {
                edgeOutH = importIfValid("Selection.OutlineEdge", m_OutlineJFA->GetOutputTexture());
                m_RenderGraph.AddPass("OutlineJFA", RGPassType::Compute,
                    [&](RGPassBuilder &b)
                    {
                        b.ReadTexture(selectionObjectIdH, nri::StageBits::COMPUTE_SHADER);
                        b.ProduceExternalTexture(edgeOutH);
                    },
                    [&, renderWidth, renderHeight](nri::CommandBuffer *c, const RGPassResources &)
                    {
                        Ref<Texture> edgeObjIDSrc = target->selectionRT ? target->selectionRT->GetColorAttachment(1) : nullptr;
                        m_OutlineJFA->UpdateBindingSet(edgeObjIDSrc);

                        constexpr uint32_t kMaxSelectedIDs = 100;
                        const uint32_t selectedCount = static_cast<uint32_t>(std::min(m_SelectedEntities.size(), static_cast<size_t>(kMaxSelectedIDs)));
                        if (selectedCount > 0)
                        {
                            m_OutlineJFA->SetSelectedIDs(m_SelectedEntities.data(), selectedCount);

                            OutlineJFAParameter jfaParams;
                            jfaParams.outlineWidth = 2.5f;
                            jfaParams.outlineColor = m_SelectionOutlineColor;
                            jfaParams.selectedCount = selectedCount;

                            m_OutlineJFA->ExecuteCompute(c, jfaParams, renderWidth, renderHeight);
                            rgState.edgeTexture = m_OutlineJFA->GetOutputTexture();
                        }
                    });
            }

            // 13. Bloom
            RGTextureHandle bloomOutH{};
            if (postProcessing.enableBloom)
            {
                const auto &blooms = GetOrCreateBlooms(camera);
                Ref<Bloom> bloomInstance = blooms[frameContext->frameIndexInFlight % blooms.size()];
                bloomOutH = importIfValid("Post.Bloom", bloomInstance ? bloomInstance->GetBloomTexture() : nullptr);
                if (bloomInstance)
                {
                    m_RenderGraph.AddPass("Bloom", RGPassType::Graphics,
                        [&](RGPassBuilder &b)
                        {
                            b.SetGPUTimerZone("Bloom");
                            b.ReadTexture(singleSampleSceneColorH, nri::StageBits::FRAGMENT_SHADER | nri::StageBits::COMPUTE_SHADER);
                            if (bloomOutH.IsValid())
                                b.ProduceExternalTexture(bloomOutH);
                        },
                        [&, bloomInstance, postProcessing](nri::CommandBuffer *c, const RGPassResources &res)
                        {
                            IGN_PROFILE_SCOPE("SceneRenderer::BloomPass");
                            bloomInstance->settings.intensity = postProcessing.bloomIntensity;
                            bloomInstance->settings.knee = postProcessing.bloomKnee;
                            bloomInstance->settings.radius = postProcessing.bloomRadius;
                            bloomInstance->settings.threshold = postProcessing.bloomThreshold;
                            bloomInstance->settings.iterations = std::min(postProcessing.bloomIterations, sceneRenderSettings.bloomMaxIterations);

                            Ref<Texture> bloomSrc = res.GetTexture(singleSampleSceneColorH);
                            bloomInstance->Build(c, bloomSrc, m_CompositeVertexBuffer);
                            rgState.bloomTexture = bloomInstance->GetBloomTexture();
                        });
                }
            }

            // 14. Legacy SSAO (when selected)
            RGTextureHandle ssaoOutH{};
            if (effectiveAOMode == AOMode::SSAO && !msaaActive)
            {
                const auto &SSAOs = GetOrCreateSSAOs(cmd, camera);
                Ref<SSAO> ssaoInstance = SSAOs[frameContext->frameIndexInFlight % SSAOs.size()];
                ssaoOutH = importIfValid("Post.SSAO", ssaoInstance ? ssaoInstance->GetAOTexture() : nullptr);
                if (ssaoInstance)
                {
                    m_RenderGraph.AddPass("LegacySSAO", RGPassType::Graphics,
                        [&](RGPassBuilder &b)
                        {
                            b.ReadDepthTexture(sceneDepthH, nri::StageBits::FRAGMENT_SHADER);
                            if (ssaoOutH.IsValid())
                                b.ProduceExternalTexture(ssaoOutH);
                        },
                        [&, ssaoInstance, postProcessing](nri::CommandBuffer *c, const RGPassResources &)
                        {
                            IGN_PROFILE_SCOPE_COLOR("SceneRenderer::HBAOPass", 0x404040FF);
                            ssaoInstance->Build(c, target->sceneRT->GetDepthAttachment(), camera, postProcessing, m_CompositeVertexBuffer);
                            rgState.ssaoTexture = ssaoInstance->GetAOTexture();
                        });
                }
            }

            // 15. Gizmo Pass
            if (plan.requiresGizmo && m_GizmoRenderer && target->gizmoRT)
            {
                m_RenderGraph.AddPass("GizmoPass", RGPassType::Graphics,
                    [&](RGPassBuilder &b)
                    {
                        if (target->msaaSampleCount == 1 && sceneDepthH.IsValid())
                            b.ReadDepthTexture(sceneDepthH, nri::StageBits::FRAGMENT_SHADER);
                        b.WriteColor(gizmoColorH);
                        if (gizmoDepthH.IsValid())
                            b.WriteDepth(gizmoDepthH);
                    },
                    [&](nri::CommandBuffer *c, const RGPassResources &)
                    {
                        IGN_PROFILE_SCOPE("SceneRenderer::GizmoPass");
                        Ref<Texture> gizmoSceneDepth = (target->sceneRT && target->sceneRT->GetDepthAttachment() && target->msaaSampleCount == 1)
                            ? target->sceneRT->GetDepthAttachment()
                            : Renderer::GetWhiteTexture();

                        m_GizmoRenderer->Render(
                            c,
                            target->gizmoRT->GetFramebuffer(),
                            camera,
                            m_GizmoDrawList,
                            gizmoSceneDepth,
                            &m_SceneGPUData,
                            &m_FramePacket.pointLights,
                            &m_FramePacket.spotLights,
                            &m_GIGPUData);

                        rgState.gizmoTexture = target->gizmoRT->GetColorAttachment(0);
                    });
            }

            // 16. Composite + AA Present
            auto addCompositeInputReads = [&](RGPassBuilder &b)
            {
                b.ReadTexture(singleSampleSceneColorH, nri::StageBits::FRAGMENT_SHADER);
                if (widgetColorH.IsValid())
                    b.ReadTexture(widgetColorH, nri::StageBits::FRAGMENT_SHADER);
                if (edgeOutH.IsValid())
                    b.ReadTexture(edgeOutH, nri::StageBits::FRAGMENT_SHADER);
                if (bloomOutH.IsValid())
                    b.ReadTexture(bloomOutH, nri::StageBits::FRAGMENT_SHADER);
                if (ssaoOutH.IsValid())
                    b.ReadTexture(ssaoOutH, nri::StageBits::FRAGMENT_SHADER);
                if (!msaaActive && sceneDepthH.IsValid())
                    b.ReadDepthTexture(sceneDepthH, nri::StageBits::FRAGMENT_SHADER);
                if (debugColorH.IsValid())
                    b.ReadTexture(debugColorH, nri::StageBits::FRAGMENT_SHADER);
                if (resolvedOrSceneObjectIdH.IsValid())
                    b.ReadTexture(resolvedOrSceneObjectIdH, nri::StageBits::FRAGMENT_SHADER);
                if (prevTaaHistoryH.IsValid())
                    b.ReadTexture(prevTaaHistoryH, nri::StageBits::FRAGMENT_SHADER);
                if (plan.requiresGizmo && gizmoColorH.IsValid())
                    b.ReadTexture(gizmoColorH, nri::StageBits::FRAGMENT_SHADER);
            };

            const bool enableOutline = !isGameCamera && edgeOutH.IsValid();

            if (sceneRenderSettings.enableFXAA)
            {
                RGTextureDesc fxaaLdrDesc;
                fxaaLdrDesc.width = std::max(1u, width);
                fxaaLdrDesc.height = std::max(1u, height);
                fxaaLdrDesc.format = nri::Format::RGBA8_UNORM;
                fxaaLdrDesc.isRenderTarget = true;
                fxaaLdrDesc.isUAV = false;
                RGTextureHandle fxaaLdrH = m_RenderGraph.CreateTexture("FXAA.LDRInput", fxaaLdrDesc);

                m_RenderGraph.AddPass("CompositePass", RGPassType::Graphics,
                    [&](RGPassBuilder &b)
                    {
                        b.SetGPUTimerZone("CompositePass");
                        addCompositeInputReads(b);
                        b.WriteColor(fxaaLdrH);
                    },
                    [&, cameraLens, postProcessing, msaaActive, enableOutline, hasUI, hasDebug](nri::CommandBuffer *c, const RGPassResources &res)
                    {
                        IGN_PROFILE_SCOPE("SceneRenderer::CompositePass");
                        Ref<RenderTarget> transientLdrRT = m_RenderGraphPool.AcquireTransientRenderTarget(res.GetTexture(fxaaLdrH), nullptr, "[RG] FXAA PostProcess RT");
                        CompositePass(c, camera, frameContext, target, cameraLens, postProcessing, rgState.edgeTexture, rgState.bloomTexture, rgState.ssaoTexture, rgState.gizmoTexture, msaaActive, transientLdrRT.get(), enableOutline, hasUI, hasDebug);
                    });

                m_RenderGraph.AddPass("FXAAPass", RGPassType::Graphics,
                    [&](RGPassBuilder &b)
                    {
                        b.ReadTexture(fxaaLdrH, nri::StageBits::FRAGMENT_SHADER);
                        if (finalOutH.IsValid())
                            b.WriteColor(finalOutH);
                        if (mirrorOutH.IsValid())
                            b.WriteColor(mirrorOutH);
                        b.HasSideEffects();
                    },
                    [&, finalCompositeFB, mirrorOutH](nri::CommandBuffer *c, const RGPassResources &res)
                    {
                        IGN_PROFILE_SCOPE("SceneRenderer::FXAAPass");
                        Ref<Texture> ldrInput = res.GetTexture(fxaaLdrH);
                        FXAAPass(c, finalCompositeFB, ldrInput);
                        if (mirrorOutH.IsValid())
                        {
                            FXAAPass(c, target->compositeRT->GetFramebuffer(), ldrInput);
                        }
                    });
            }
            else if (taaUsesHistoryRT)
            {
                // Render TAA directly into RGBA16F history RT to prevent 8-bit quantization/oil-painting
                // artifacts at low blendFactor, then present to finalCompositeFB (and compositeRT if mirrored).
                Ref<RenderTarget> currHistoryRT = target->taaHistoryRT[currHistoryIndex];

                m_RenderGraph.AddPass("CompositePass", RGPassType::Graphics,
                    [&](RGPassBuilder &b)
                    {
                        b.SetGPUTimerZone("CompositePass");
                        addCompositeInputReads(b);
                        b.WriteColor(currTaaHistoryH);
                    },
                    [&, currHistoryRT, cameraLens, postProcessing, msaaActive, enableOutline, hasUI, hasDebug](nri::CommandBuffer *c, const RGPassResources &)
                    {
                        IGN_PROFILE_SCOPE("SceneRenderer::CompositePass");
                        CompositePass(c, camera, frameContext, target, cameraLens, postProcessing, rgState.edgeTexture, rgState.bloomTexture, rgState.ssaoTexture, rgState.gizmoTexture, msaaActive, currHistoryRT->GetFramebuffer(), enableOutline, hasUI, hasDebug);
                    });

                m_RenderGraph.AddPass("TAAPresentPass", RGPassType::Graphics,
                    [&](RGPassBuilder &b)
                    {
                        b.ReadTexture(currTaaHistoryH, nri::StageBits::FRAGMENT_SHADER);
                        if (finalOutH.IsValid())
                            b.WriteColor(finalOutH);
                        if (mirrorOutH.IsValid())
                            b.WriteColor(mirrorOutH);
                        b.HasSideEffects();
                    },
                    [&, currHistoryRT, finalCompositeFB, mirrorOutH](nri::CommandBuffer *c, const RGPassResources &)
                    {
                        Ref<Texture> historyColor = currHistoryRT->GetColorAttachment(0);
                        FXAAPass(c, finalCompositeFB, historyColor, true);
                        if (mirrorOutH.IsValid())
                        {
                            FXAAPass(c, target->compositeRT->GetFramebuffer(), historyColor, true);
                        }
                    });
            }
            else
            {
                m_RenderGraph.AddPass("CompositePass", RGPassType::Graphics,
                    [&](RGPassBuilder &b)
                    {
                        b.SetGPUTimerZone("CompositePass");
                        addCompositeInputReads(b);
                        if (finalOutH.IsValid())
                            b.WriteColor(finalOutH);
                        if (mirrorOutH.IsValid())
                            b.WriteColor(mirrorOutH);
                        b.HasSideEffects();
                    },
                    [&, finalCompositeFB, mirrorOutH, cameraLens, postProcessing, msaaActive, enableOutline, hasUI, hasDebug](nri::CommandBuffer *c, const RGPassResources &)
                    {
                        IGN_PROFILE_SCOPE("SceneRenderer::CompositePass");
                        CompositePass(c, camera, frameContext, target, cameraLens, postProcessing, rgState.edgeTexture, rgState.bloomTexture, rgState.ssaoTexture, rgState.gizmoTexture, msaaActive, finalCompositeFB, enableOutline, hasUI, hasDebug);
                        if (mirrorOutH.IsValid())
                        {
                            CompositePass(c, camera, frameContext, target, cameraLens, postProcessing, rgState.edgeTexture, rgState.bloomTexture, rgState.ssaoTexture, rgState.gizmoTexture, msaaActive, target->compositeRT->GetFramebuffer(), enableOutline, hasUI, hasDebug);
                        }
                    });
            }

            if (finalOutH.IsValid())
                m_RenderGraph.MarkOutput(finalOutH);
            if (mirrorOutH.IsValid())
                m_RenderGraph.MarkOutput(mirrorOutH);

            m_RenderGraph.Compile(&m_RenderGraphPool);
            m_RenderGraph.Execute(cmd, &gpuTimer);

            if (postProcessing.taaProperties.enable && target->taaHistoryRT[currHistoryIndex])
            {
                target->taaHistoryValid = true;
                target->taaPrevUnjitteredViewProj = target->currUnjitteredViewProj;
                target->taaPrevJitterUV = target->taaCurrJitterUV;
            }
            else if (!postProcessing.taaProperties.enable)
            {
                target->taaHistoryValid = false;
            }
            ++m_TAAFrameIndex;

            target->previousPlan = plan;
        }

        m_FramePacket.stats.shadowDrawCalls = static_cast<uint32_t>(Renderer::Stats.shadowDrawCallCount);
        m_FramePacket.stats.colorDrawCalls = static_cast<uint32_t>(Renderer::Stats.drawCallCount);

        gpuTimer.Resolve(cmd);
        SubmitCommandBuffer(cmd);
        m_ResizeWaitedThisFrame = false;
    }

    void SceneRenderer::CollectSceneLighting(FrameContext *frameContext)
    {
        IGN_PROFILE_FUNCTION();

        if (!m_Scene || !m_Scene->registry)
            return;

        m_SceneGPUData.enableIBL = 1;
        auto worldEnvView = m_Scene->registry->view<WorldEnvironment>();
        for (entt::entity e : worldEnvView)
        {
            WorldEnvironment &world = worldEnvView.get<WorldEnvironment>(e);
            m_SceneGPUData.exposure = world.exposure;
            m_SceneGPUData.gamma = world.gamma;
            m_SceneGPUData.ambient = world.ambient;
            m_SceneGPUData.skyType = static_cast<int>(world.skyType);
            m_SceneGPUData.enableIBL = world.enableIBL ? 1 : 0;
            break;
        }

        m_FramePacket.localShadowLights.clear();

        // Collect point lights
        {
            PointLightBufferData &pointLightData = m_FramePacket.pointLights;
            pointLightData = {};
            int pointLightCount = 0;
            uint32_t nextPointShadowSlot = 0;

            auto pointLightView = m_Scene->registry->view<TransformComponent, RenderingComponent, PointLightComponent>();
            for (entt::entity e : pointLightView)
            {
                if (pointLightCount >= MAX_POINT_LIGHTS)
                    break;

                const auto &[tr, rc, light] = pointLightView.get<TransformComponent, RenderingComponent, PointLightComponent>(e);
                if (!rc.visible || !light.enabled)
                    continue;

                PointLight_GPUData &gpu = pointLightData.lights[pointLightCount];
                const float clampedRange = std::max(light.range, 0.001f);
                gpu.positionAndRange = glm::vec4(tr.world.translation, clampedRange);
                gpu.color = glm::vec4(light.color.r, light.color.g, light.color.b, light.intensity);
                gpu.attenuation = glm::vec4(std::max(light.constantAttenuation, 0.001f), light.linearAttenuation, light.quadraticAttenuation, 0.0f);

                if (light.castShadow && nextPointShadowSlot < kMaxLocalShadowPointLights)
                {
                    const uint32_t slot = nextPointShadowSlot++;
                    gpu.shadowParams = glm::vec4(static_cast<float>(slot), light.shadowBias,
                        light.softShadows ? light.pcfRadius : 0.0f, light.shadowStrength);

                    LocalShadowLightItem shadowLight;
                    shadowLight.slot = slot;
                    shadowLight.position = tr.world.translation;
                    shadowLight.range = clampedRange;
                    shadowLight.isSpot = false;
                    shadowLight.castShadow = true;
                    shadowLight.bakeStaticShadow = light.bakeStaticShadow;
                    m_FramePacket.localShadowLights.push_back(shadowLight);
                }
                else
                {
                    gpu.shadowParams = glm::vec4(-1.0f, light.shadowBias, 0.0f, 0.0f);
                }
                ++pointLightCount;
            }

            m_SceneGPUData.numPointLights = pointLightCount;
            m_FramePacket.stats.pointLightCount = static_cast<uint32_t>(pointLightCount);
            frameContext->pointLightBuffer.SetData(&pointLightData, sizeof(pointLightData));
        }

        // Collect spot lights
        {
            SpotLightBufferData &spotLightData = m_FramePacket.spotLights;
            spotLightData = {};
            int spotLightCount = 0;
            uint32_t nextSpotShadowSlot = 0;

            auto spotLightView = m_Scene->registry->view<TransformComponent, RenderingComponent, SpotLightComponent>();
            for (entt::entity e : spotLightView)
            {
                if (spotLightCount >= MAX_SPOT_LIGHTS)
                    break;

                const auto &[tr, rc, light] = spotLightView.get<TransformComponent, RenderingComponent, SpotLightComponent>(e);
                if (!rc.visible || !light.enabled)
                    continue;

                glm::vec3 forward = tr.world.rotation * glm::vec3(0.0f, 0.0f, 1.0f);
                forward = glm::dot(forward, forward) > 1e-6f ? glm::normalize(forward) : glm::vec3(0.0f, 0.0f, 1.0f);

                SpotLight_GPUData &gpu = spotLightData.lights[spotLightCount];
                const float clampedRange = std::max(light.range, 0.001f);
                gpu.positionAndRange = glm::vec4(tr.world.translation, clampedRange);
                gpu.directionAndAngle = glm::vec4(forward, glm::cos(glm::radians(light.outerConeAngle)));
                gpu.color = glm::vec4(light.color.r, light.color.g, light.color.b, light.intensity);
                gpu.attenuation = glm::vec4(std::max(light.constantAttenuation, 0.001f), light.linearAttenuation, light.quadraticAttenuation,
                    glm::cos(glm::radians(light.innerConeAngle)));

                if (light.castShadow && nextSpotShadowSlot < kMaxLocalShadowSpotLights)
                {
                    const uint32_t slot = kMaxLocalShadowPointLights + nextSpotShadowSlot++;
                    gpu.shadowParams = glm::vec4(static_cast<float>(slot), light.shadowBias,
                        light.softShadows ? light.pcfRadius : 0.0f, light.shadowStrength);

                    LocalShadowLightItem shadowLight;
                    shadowLight.slot = slot;
                    shadowLight.position = tr.world.translation;
                    shadowLight.range = clampedRange;
                    shadowLight.isSpot = true;
                    shadowLight.direction = forward;
                    shadowLight.cosOuterAngle = gpu.directionAndAngle.w;
                    shadowLight.castShadow = true;
                    shadowLight.bakeStaticShadow = light.bakeStaticShadow;
                    m_FramePacket.localShadowLights.push_back(shadowLight);
                }
                else
                {
                    gpu.shadowParams = glm::vec4(-1.0f, light.shadowBias, 0.0f, 0.0f);
                }
                ++spotLightCount;
            }

            m_SceneGPUData.numSpotLights = spotLightCount;
            m_FramePacket.stats.spotLightCount = static_cast<uint32_t>(spotLightCount);
            frameContext->spotLightBuffer.SetData(&spotLightData, sizeof(spotLightData));
        }

        glm::vec3 sunDirection =
        {
            glm::cos(m_SceneGPUData.sungAngles.y) * glm::sin(m_SceneGPUData.sungAngles.x),
            glm::sin(m_SceneGPUData.sungAngles.y),
            glm::cos(m_SceneGPUData.sungAngles.y) * glm::cos(m_SceneGPUData.sungAngles.x)
        };

        bool cascadeShadow = false;
        float shadowDist = 200.0f;
        auto lightView = m_Scene->registry->view<TransformComponent, DirectionalLightComponent>();
        for (entt::entity e : lightView)
        {
            const TransformComponent &tr = lightView.get<TransformComponent>(e);
            const DirectionalLightComponent &light = lightView.get<DirectionalLightComponent>(e);

            sunDirection = glm::normalize(tr.world.rotation * glm::vec3(0.0f, 0.0f, 1.0f));
            cascadeShadow = light.cascadeShadow;

            auto &csmData = m_CascadedShadowMap->GetGPUData();
            csmData.shadowStrength = light.cascadeShadow ? light.shadowStrength : 0.0f;
            csmData.minBias = std::min(light.shadowMinBias, light.shadowMaxBias);
            csmData.maxBias = std::max(light.shadowMinBias, light.shadowMaxBias);
            csmData.pcfRadius = light.pcfRadius;
            csmData.softShadows = light.softShadows ? 1 : 0;
            shadowDist = light.shadowDistance;

            m_SceneGPUData.sunColor = glm::vec4(light.color.r, light.color.g, light.color.b, light.intensity);
            m_SceneGPUData.sungAngles.x = std::atan2(sunDirection.x, sunDirection.z);
            m_SceneGPUData.sungAngles.y = std::asin(glm::clamp(sunDirection.y, -1.0f, 1.0f));
            m_SceneGPUData.sunAngularRadius = glm::radians(light.angularRadius);
            m_SceneGPUData.sunDirection = glm::vec4(sunDirection, 0.0f);

            break;
        }

        m_FramePacket.sunDirection = sunDirection;
        m_FramePacket.shadowDistance = shadowDist;
        m_FramePacket.cascadeShadow = cascadeShadow;
        m_FramePacket.stats.hasDirectionalShadow = cascadeShadow;

        if (frameContext)
        {
            const int32_t cachedSkyIdx = m_GIGPUData.skyPrefilterCubeIndex;
            const int32_t cachedSkyMips = m_GIGPUData.skyPrefilterMipCount;

            m_GIGPUData = GI_GPUData{};
            m_GIGPUData.skyPrefilterCubeIndex = cachedSkyIdx;
            m_GIGPUData.skyPrefilterMipCount = cachedSkyMips;
            if (m_HasValidSkySH)
            {
                for (int i = 0; i < 9; ++i)
                {
                    m_GIGPUData.skySH[i] = glm::vec4(m_CachedSkySH.c[i], i == 0 ? 1.0f : 0.0f);
                }
            }
            m_GIGPUData.captureMode = 0;
            m_GIGPUData.giMode = 1;
            m_GIGPUData.biasAndFade.w = 0.0f;
            m_GIGPUData.aoMode = 1;

            const IrradianceVolumeComponent *activeVolComp = nullptr;
            if (m_Scene && m_Scene->registry)
            {
                int bestPriority = std::numeric_limits<int>::min();
                auto volView = m_Scene->registry->view<TransformComponent, IrradianceVolumeComponent>();
                for (entt::entity e : volView)
                {
                    const auto &vc = volView.get<IrradianceVolumeComponent>(e);
                    if (!activeVolComp || vc.priority > bestPriority)
                    {
                        activeVolComp = &vc;
                        bestPriority = vc.priority;
                    }
                }

                if (activeVolComp && !activeVolComp->bakedAssetPath.empty())
                {
                    std::filesystem::path resolvedPath(activeVolComp->bakedAssetPath);
                    if (resolvedPath.is_relative() && m_Scene->GetProject())
                    {
                        resolvedPath = m_Scene->GetProject()->GetDirectory() / resolvedPath;
                    }

                    const std::string resolvedStr = resolvedPath.lexically_normal().string();
                    if (resolvedStr != m_LoadedIrradiancePath)
                    {
                        std::error_code ec;
                        if (std::filesystem::exists(resolvedPath, ec))
                        {
                            Ref<IrradianceVolume> loaded = CreateRef<IrradianceVolume>();
                            if (loaded->LoadFromFile(resolvedPath))
                            {
                                SetIrradianceVolume(loaded, resolvedStr);
                            }
                        }
                    }
                }
            }

            if (m_ActiveIrradianceVolume && m_ActiveIrradianceVolume->IsValid())
            {
                m_ActiveIrradianceVolume->FillGIGPUData(m_GIGPUData, activeVolComp);
            }
            if (sceneRenderSettings.giModeOverride >= 0)
                m_GIGPUData.giMode = std::clamp(sceneRenderSettings.giModeOverride, 0, 2);

            m_GIGPUData.reflectionCubeArrayIndex = -1;
            m_GIGPUData.reflectionProbeCount = 0;
            m_GIGPUData.reflectionMipCount = 1;
            if (m_Scene && m_Scene->registry)
            {
                std::string reflSig;
                auto rpView = m_Scene->registry->view<TransformComponent, ReflectionProbeComponent>();
                for (entt::entity e : rpView)
                {
                    const auto &rp = rpView.get<ReflectionProbeComponent>(e);
                    if (rp.bakedAssetPath.empty())
                    {
                        continue;
                    }
                    uint64_t uuidVal = static_cast<uint64_t>(entt::to_integral(e));
                    if (const auto *id = m_Scene->registry->try_get<IDComponent>(e))
                    {
                        uuidVal = static_cast<uint64_t>(id->uuid);
                    }
                    reflSig += std::to_string(uuidVal) + ":" + rp.bakedAssetPath + ":"
                        + std::to_string(rp.priority) + ":" + std::to_string(rp.bakeHash) + ":"
                        + std::to_string(rp.resolution) + "|";
                }

                if (reflSig.empty())
                {
                    if (m_ActiveReflectionProbeSet)
                    {
                        ClearReflectionProbeSet();
                    }
                }
                else
                {
                    if (reflSig != m_LoadedReflectionSignature)
                    {
                        std::filesystem::path projRoot;
                        if (m_Scene->GetProject())
                        {
                            projRoot = m_Scene->GetProject()->GetDirectory();
                        }
                        Ref<ReflectionProbeSet> loadedSet = CreateRef<ReflectionProbeSet>();
                        if (loadedSet->BuildFromScene(m_Scene.get(), projRoot))
                        {
                            m_ActiveReflectionProbeSet = loadedSet;
                            m_LoadedReflectionSignature = reflSig;
                        }
                    }

                    if (m_ActiveReflectionProbeSet && m_ActiveReflectionProbeSet->IsValid())
                    {
                        m_ActiveReflectionProbeSet->UpdateProbeTransformsFromScene(m_Scene.get());
                        m_ActiveReflectionProbeSet->FillGIGPUData(m_GIGPUData);
                        const auto &probesGPU = m_ActiveReflectionProbeSet->GetProbesGPU();
                        frameContext->reflectionProbeBuffer.SetData(probesGPU.data(), static_cast<uint32_t>(probesGPU.size()));
                    }
                }
            }

            frameContext->giBuffer.SetData(&m_GIGPUData, sizeof(m_GIGPUData));
        }
    }

    void SceneRenderer::SetReflectionProbeSet(const Ref<ReflectionProbeSet> &probeSet)
    {
        m_ActiveReflectionProbeSet = probeSet;
        m_LoadedReflectionSignature.clear();
    }

    void SceneRenderer::ClearReflectionProbeSet()
    {
        m_ActiveReflectionProbeSet.reset();
        m_LoadedReflectionSignature.clear();
    }

    void SceneRenderer::SetIrradianceVolume(const Ref<IrradianceVolume> &volume, const std::string &sourcePath)
    {
        m_ActiveIrradianceVolume = volume;
        m_LoadedIrradiancePath = sourcePath;
        if (m_ActiveIrradianceVolume && m_ActiveIrradianceVolume->IsValid())
        {
            SetDebugProbes(m_ActiveIrradianceVolume->BuildDebugProbes());
        }
        else
        {
            ClearDebugProbes();
        }
    }

    void SceneRenderer::ClearIrradianceVolume()
    {
        m_ActiveIrradianceVolume.reset();
        m_LoadedIrradiancePath.clear();
        ClearDebugProbes();
    }

    void SceneRenderer::SetDebugProbes(std::vector<DebugProbeGPU> probes)
    {
        m_DebugProbes = std::move(probes);
    }

    void SceneRenderer::ClearDebugProbes()
    {
        m_DebugProbes.clear();
    }

    void SceneRenderer::EnsureSkySHBuffers()
    {
        if (m_SkySHGpuBuffer && m_SkySHGpuUAV && m_SkySHReadbacks[0].readbackBuffer)
        {
            return;
        }

        auto *dm = DeviceManager::GetInstance();
        if (!dm || !dm->GetDevice())
        {
            return;
        }

        const auto &nri = dm->GetCoreInterface();
        nri::Device *device = dm->GetDevice();

        if (!m_SkySHGpuBuffer)
        {
            nri::BufferDesc gpuDesc = {};
            gpuDesc.size = sizeof(ProbeSHOutputGPU);
            gpuDesc.structureStride = sizeof(ProbeSHOutputGPU);
            gpuDesc.usage = nri::BufferUsageBits::SHADER_RESOURCE_STORAGE;
            nri.CreateCommittedBuffer(*device, nri::MemoryLocation::DEVICE, 1.0f, gpuDesc, m_SkySHGpuBuffer);

            nri::BufferViewDesc viewDesc = {};
            viewDesc.buffer = m_SkySHGpuBuffer;
            viewDesc.type = nri::BufferView::STORAGE_STRUCTURED_BUFFER;
            viewDesc.offset = 0;
            viewDesc.size = sizeof(ProbeSHOutputGPU);
            viewDesc.structureStride = sizeof(ProbeSHOutputGPU);
            nri.CreateBufferView(viewDesc, m_SkySHGpuUAV);
        }

        for (auto &slot : m_SkySHReadbacks)
        {
            if (!slot.readbackBuffer)
            {
                nri::BufferDesc rbDesc = {};
                rbDesc.size = sizeof(ProbeSHOutputGPU);
                rbDesc.usage = nri::BufferUsageBits::NONE;
                nri.CreateCommittedBuffer(*device, nri::MemoryLocation::HOST_READBACK, 1.0f, rbDesc, slot.readbackBuffer);
                slot.pending = false;
            }
        }
    }

    void SceneRenderer::EnsureDebugProbeBuffers(size_t requiredCount)
    {
        if (requiredCount == 0)
        {
            return;
        }
        if (m_DebugProbeBuffer && m_DebugProbeSRV && m_DebugProbeMapped && requiredCount <= m_DebugProbeCapacity)
        {
            return;
        }

        auto *dm = DeviceManager::GetInstance();
        if (!dm || !dm->GetDevice())
        {
            return;
        }

        const auto &nri = dm->GetCoreInterface();
        nri::Device *device = dm->GetDevice();

        if (m_DebugProbeBuffer)
        {
            GPUUploadSync::DeviceWaitIdle(device);
            if (m_DebugProbeMapped)
            {
                nri.UnmapBuffer(*m_DebugProbeBuffer);
                m_DebugProbeMapped = nullptr;
            }
            if (m_DebugProbeSRV)
            {
                nri.DestroyDescriptor(m_DebugProbeSRV);
                m_DebugProbeSRV = nullptr;
            }
            nri.DestroyBuffer(m_DebugProbeBuffer);
            m_DebugProbeBuffer = nullptr;
        }

        m_DebugProbeCapacity = std::max<size_t>(requiredCount, 64u);
        const uint64_t byteSize = static_cast<uint64_t>(m_DebugProbeCapacity) * sizeof(DebugProbeGPU);

        nri::BufferDesc bufDesc = {};
        bufDesc.size = byteSize;
        bufDesc.structureStride = sizeof(DebugProbeGPU);
        bufDesc.usage = nri::BufferUsageBits::SHADER_RESOURCE;
        nri.CreateCommittedBuffer(*device, nri::MemoryLocation::HOST_UPLOAD, 1.0f, bufDesc, m_DebugProbeBuffer);

        nri::BufferViewDesc viewDesc = {};
        viewDesc.buffer = m_DebugProbeBuffer;
        viewDesc.type = nri::BufferView::STRUCTURED_BUFFER;
        viewDesc.offset = 0;
        viewDesc.size = byteSize;
        viewDesc.structureStride = sizeof(DebugProbeGPU);
        nri.CreateBufferView(viewDesc, m_DebugProbeSRV);

        m_DebugProbeMapped = static_cast<uint8_t *>(nri.MapBuffer(*m_DebugProbeBuffer, 0, byteSize));
    }

    void SceneRenderer::ShutdownGIResources()
    {
        m_DebugProbePSOCache.clear();
        m_DebugProbes.clear();
        m_ActiveIrradianceVolume.reset();
        m_LoadedIrradiancePath.clear();
        m_ActiveReflectionProbeSet.reset();
        m_LoadedReflectionSignature.clear();

        auto *dm = DeviceManager::GetInstance();
        if (!dm)
        {
            return;
        }
        const auto &nri = dm->GetCoreInterface();

        if (m_SkySHGpuUAV) { nri.DestroyDescriptor(m_SkySHGpuUAV); m_SkySHGpuUAV = nullptr; }
        if (m_SkySHGpuBuffer) { nri.DestroyBuffer(m_SkySHGpuBuffer); m_SkySHGpuBuffer = nullptr; }
        for (auto &slot : m_SkySHReadbacks)
        {
            if (slot.readbackBuffer) { nri.DestroyBuffer(slot.readbackBuffer); slot.readbackBuffer = nullptr; }
            slot.pending = false;
        }
        m_SkySHGpuWritten = false;
        m_HasValidSkySH = false;

        if (m_DebugProbeMapped && m_DebugProbeBuffer)
        {
            nri.UnmapBuffer(*m_DebugProbeBuffer);
            m_DebugProbeMapped = nullptr;
        }
        if (m_DebugProbeSRV) { nri.DestroyDescriptor(m_DebugProbeSRV); m_DebugProbeSRV = nullptr; }
        if (m_DebugProbeBuffer) { nri.DestroyBuffer(m_DebugProbeBuffer); m_DebugProbeBuffer = nullptr; }
        m_DebugProbeCapacity = 0;

        if (m_DebugProbePipelineLayout)
        {
            BindingSet::OnPipelineLayoutDestroyed(m_DebugProbePipelineLayout);
            nri.DestroyPipelineLayout(m_DebugProbePipelineLayout);
            m_DebugProbePipelineLayout = nullptr;
        }
    }

    void SceneRenderer::UpdateSkyIBL(nri::CommandBuffer *cmd, ICamera *camera, FrameContext *frameContext)
    {
        IGN_PROFILE_FUNCTION();

        if (!cmd || !frameContext)
        {
            return;
        }

        if (m_SceneGPUData.enableIBL == 0 || !m_WorldEnvironment || !m_WorldEnvironment->environment || m_WorldEnvironment->dirtyEnvironment)
        {
            m_GIGPUData.skyPrefilterCubeIndex = -1;
            m_GIGPUData.skyPrefilterMipCount = 1;
            m_GIGPUData.skySH[0].w = 0.0f;
            frameContext->giBuffer.SetData(&m_GIGPUData, sizeof(m_GIGPUData));
            return;
        }

        const uint32_t slotIdx = std::min<uint32_t>(frameContext->frameIndexInFlight, static_cast<uint32_t>(m_SkySHReadbacks.size() - 1u));
        if (m_SkySHReadbacks[slotIdx].pending && m_SkySHReadbacks[slotIdx].readbackBuffer)
        {
            const auto &nri = DeviceManager::GetInstance()->GetCoreInterface();
            if (const void *mapped = nri.MapBuffer(*m_SkySHReadbacks[slotIdx].readbackBuffer, 0, sizeof(ProbeSHOutputGPU)))
            {
                ProbeSHOutputGPU gpuOut{};
                std::memcpy(&gpuOut, mapped, sizeof(ProbeSHOutputGPU));
                nri.UnmapBuffer(*m_SkySHReadbacks[slotIdx].readbackBuffer);
                for (int i = 0; i < 9; ++i)
                {
                    m_CachedSkySH.c[i] = glm::vec3(gpuOut.coeff[i]);
                }
                m_HasValidSkySH = true;
            }
            m_SkySHReadbacks[slotIdx].pending = false;
        }

        Ref<Texture> srcEnvTex = GetEnvironmentMapColorTexture();
        if (!srcEnvTex || !srcEnvTex->IsReady() || !srcEnvTex->GetHandle())
        {
            m_GIGPUData.skyPrefilterCubeIndex = -1;
            m_GIGPUData.skyPrefilterMipCount = 1;
            m_GIGPUData.skySH[0].w = 0.0f;
            frameContext->giBuffer.SetData(&m_GIGPUData, sizeof(m_GIGPUData));
            return;
        }

        const int32_t skyType = static_cast<int32_t>(m_WorldEnvironment->skyType);
        const glm::vec4 sunColor = m_SceneGPUData.sunColor;
        const glm::vec3 sunDir = glm::vec3(m_SceneGPUData.sunDirection);
        const float altitudeBucketKm = camera ? (std::round(camera->position.y * 0.02f) * 0.05f) : 0.0f;

        uint64_t atmoHash = 0;
        if (m_WorldEnvironment->skyType == SkyType::ProceduralSky)
        {
            const auto *bytes = reinterpret_cast<const uint8_t *>(&m_WorldEnvironment->atmosphereParams);
            atmoHash = 14695981039346656037ull;
            for (size_t i = 0; i < sizeof(AtmosphereParams); ++i)
            {
                atmoHash ^= bytes[i];
                atmoHash *= 1099511628211ull;
            }
        }

        const bool changed = !m_SkyIBLState.valid
            || !m_SkyRawCube
            || !m_SkyPrefilterCube
            || m_SkyIBLState.skyType != skyType
            || m_SkyIBLState.srcTexture != srcEnvTex->GetHandle()
            || m_SkyIBLState.sunColor != sunColor
            || m_SkyIBLState.sunDir != sunDir
            || m_SkyIBLState.atmoHash != atmoHash
            || m_SkyIBLState.altitudeKm != altitudeBucketKm;

        if (changed)
        {
            if (!m_IBLPrefilter)
            {
                m_IBLPrefilter = CreateRef<IBLPrefilter>();
            }

            constexpr uint32_t kSkyCubeSize = 128;
            constexpr uint32_t kSkyRawMips = 8;
            constexpr uint32_t kSkyPrefilterMips = 6;

            if (!m_SkyRawCube)
            {
                TextureCreateInfo rawInfo;
                rawInfo.width = kSkyCubeSize;
                rawInfo.height = kSkyCubeSize;
                rawInfo.depth = 1;
                rawInfo.mipLevels = kSkyRawMips;
                rawInfo.arraySize = 6;
                rawInfo.sampleCount = 1;
                rawInfo.dimension = nri::TextureType::TEXTURE_2D;
                rawInfo.format = nri::Format::RGBA16_SFLOAT;
                rawInfo.isCubeMap = true;
                rawInfo.isRenderTarget = false;
                rawInfo.isUAV = true;
                rawInfo.bindless = false;
                m_SkyRawCube = Texture::Create(rawInfo, "[SceneRenderer SkyRawCube]");
            }

            if (!m_SkyPrefilterCube)
            {
                TextureCreateInfo preInfo;
                preInfo.width = kSkyCubeSize;
                preInfo.height = kSkyCubeSize;
                preInfo.depth = 1;
                preInfo.mipLevels = kSkyPrefilterMips;
                preInfo.arraySize = 6;
                preInfo.sampleCount = 1;
                preInfo.dimension = nri::TextureType::TEXTURE_2D;
                preInfo.format = nri::Format::RGBA16_SFLOAT;
                preInfo.isCubeMap = true;
                preInfo.isRenderTarget = false;
                preInfo.isUAV = true;
                preInfo.bindless = true;
                preInfo.forceBindless = true;
                preInfo.samplerLinearFiltering = true;
                m_SkyPrefilterCube = Texture::Create(preInfo, "[SceneRenderer SkyPrefilterCube]");
            }

            const float cameraAltitudeKm = camera ? (camera->position.y * 0.001f) : 0.0f;
            m_IBLPrefilter->ConvertEnv2DToCube(cmd, srcEnvTex, m_SkyRawCube, skyType, cameraAltitudeKm);
            m_IBLPrefilter->GenerateCubeMips(cmd, m_SkyRawCube);
            m_IBLPrefilter->PrefilterGGX(cmd, m_SkyRawCube, m_SkyPrefilterCube, 64);

            EnsureSkySHBuffers();
            if (m_SkySHGpuBuffer && m_SkySHGpuUAV && m_SkySHReadbacks[slotIdx].readbackBuffer)
            {
                const auto &nri = DeviceManager::GetInstance()->GetCoreInterface();
                if (m_SkySHGpuWritten)
                {
                    nri::BufferBarrierDesc preB = {};
                    preB.buffer = m_SkySHGpuBuffer;
                    preB.before = { nri::AccessBits::COPY_SOURCE, nri::StageBits::COPY };
                    preB.after = { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER };
                    nri::BarrierDesc bDesc = {};
                    bDesc.buffers = &preB;
                    bDesc.bufferNum = 1;
                    nri.CmdBarrier(*cmd, bDesc);
                }

                m_IBLPrefilter->ProjectCubeToSH(cmd, m_SkyRawCube, m_SkySHGpuUAV, 0u, true, 6.0f);

                nri::BufferBarrierDesc postB = {};
                postB.buffer = m_SkySHGpuBuffer;
                postB.before = { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER };
                postB.after = { nri::AccessBits::COPY_SOURCE, nri::StageBits::COPY };
                nri::BarrierDesc bDesc = {};
                bDesc.buffers = &postB;
                bDesc.bufferNum = 1;
                nri.CmdBarrier(*cmd, bDesc);

                nri.CmdCopyBuffer(*cmd, *m_SkySHReadbacks[slotIdx].readbackBuffer, 0, *m_SkySHGpuBuffer, 0, sizeof(ProbeSHOutputGPU));
                m_SkySHGpuWritten = true;
                m_SkySHReadbacks[slotIdx].pending = true;
            }

            BindlessSystem::FlushPendingWrites();

            m_SkyIBLState.valid = true;
            m_SkyIBLState.skyType = skyType;
            m_SkyIBLState.srcTexture = srcEnvTex->GetHandle();
            m_SkyIBLState.sunColor = sunColor;
            m_SkyIBLState.sunDir = sunDir;
            m_SkyIBLState.atmoHash = atmoHash;
            m_SkyIBLState.altitudeKm = altitudeBucketKm;
        }

        if (m_SkyPrefilterCube && m_SkyPrefilterCube->GetBindlessIndex() != UINT32_MAX)
        {
            m_GIGPUData.skyPrefilterCubeIndex = static_cast<int32_t>(m_SkyPrefilterCube->GetBindlessIndex());
            m_GIGPUData.skyPrefilterMipCount = static_cast<int32_t>(m_SkyPrefilterCube->GetCreateInfo().mipLevels);
        }
        else
        {
            m_GIGPUData.skyPrefilterCubeIndex = -1;
            m_GIGPUData.skyPrefilterMipCount = 1;
        }

        if (m_HasValidSkySH)
        {
            for (int i = 0; i < 9; ++i)
            {
                m_GIGPUData.skySH[i] = glm::vec4(m_CachedSkySH.c[i], i == 0 ? 1.0f : 0.0f);
            }
        }
        else
        {
            m_GIGPUData.skySH[0].w = 0.0f;
        }

        frameContext->giBuffer.SetData(&m_GIGPUData, sizeof(m_GIGPUData));
    }

    Ref<GraphicsPipeline> SceneRenderer::GetDebugProbePSO(RenderTarget *framebuffer, nri::FillMode fillMode)
    {
        auto key = MakeFramebufferKey(framebuffer, fillMode);
        if (auto it = m_DebugProbePSOCache.find(key); it != m_DebugProbePSOCache.end())
        {
            return it->second;
        }

        if (!m_DebugProbePipelineLayout)
        {
            m_DebugProbeLayout.SetVisibility(nri::StageBits::ALL);
            m_DebugProbeLayout.bindings = {
                BindingLayoutItem::VolatileConstantBuffer(0),
                BindingLayoutItem::StructuredBufferSRV(1)
            };
            m_DebugProbePipelineLayout = m_DebugProbeLayout.CreatePipelineLayout(nri::StageBits::ALL);
        }

        GraphicsPipelineParams params;
        params.enableBlend = false;
        params.enableDepthTest = true;
        params.enableDepthWrite = true;
        params.enableDepthStencil = false;
        params.fillMode = fillMode;
        params.cullMode = nri::CullMode::FRONT;
        params.depthFunc = nri::CompareOp::LESS_EQUAL;

        Ref<Shader> vertexShader = Shader::Create("resources/shaders/gi_debug_probe.vertex.hlsl", UMBRA_SHADER_TYPE_VERTEX, false);
        Ref<Shader> pixelShader = Shader::Create("resources/shaders/gi_debug_probe.pixel.hlsl", UMBRA_SHADER_TYPE_PIXEL, false);

        Ref<GraphicsPipeline> gp = GraphicsPipeline::Create("GI Debug Probe Pipeline");
        gp->SetShaders({ vertexShader, pixelShader })
            .AddBindingLayout(m_DebugProbeLayout)
            .Build(framebuffer, params);

        m_DebugProbePSOCache.emplace(key, gp);
        return gp;
    }

    void SceneRenderer::RenderDebugProbes(nri::CommandBuffer *cmd, RenderTarget *framebuffer, FrameContext *frameContext)
    {
        if (!cmd || !framebuffer || !frameContext)
        {
            return;
        }

        std::vector<DebugProbeGPU> fallbackProbes;
        const std::vector<DebugProbeGPU> *probes = &m_DebugProbes;
        if (probes->empty())
        {
            if (!m_HasValidSkySH)
            {
                return;
            }
            DebugProbeGPU skyProbe{};
            skyProbe.posAndRadius = glm::vec4(0.0f, 1.5f, 0.0f, 0.35f);
            for (int i = 0; i < 9; ++i)
            {
                skyProbe.sh[i] = glm::vec4(m_CachedSkySH.c[i], 0.0f);
            }
            skyProbe.stateAndFlags = glm::vec4(1.0f, 0.0f, 0.0f, 0.0f);
            fallbackProbes.push_back(skyProbe);
            probes = &fallbackProbes;
        }

        Ref<StaticMesh> sphereMesh = Renderer::GetDefaultMesh(EMeshType::SPHERE);
        if (!sphereMesh || sphereMesh->GetMeshInstances().empty())
        {
            return;
        }
        auto &primitive = sphereMesh->GetMeshInstances()[0]->GetPrimitive();
        if (!primitive)
        {
            return;
        }
        if (!primitive->vertexBuffer || !primitive->indexBuffer)
        {
            primitive->WriteBuffer(cmd);
        }
        if (!primitive->vertexBuffer || !primitive->indexBuffer)
        {
            return;
        }

        EnsureDebugProbeBuffers(probes->size());
        if (!m_DebugProbeMapped || !m_DebugProbeSRV)
        {
            return;
        }
        std::memcpy(m_DebugProbeMapped, probes->data(), probes->size() * sizeof(DebugProbeGPU));

        Ref<GraphicsPipeline> pso = GetDebugProbePSO(framebuffer, sceneRenderSettings.fillMode);
        if (!pso || !pso->GetHandle())
        {
            return;
        }

        BindingSetDesc bsDesc;
        bsDesc.bindings = {
            BindingSetItem::ConstantBuffer(0, frameContext->cameraBuffer.GetDescriptor()),
            BindingSetItem::StructuredBufferSRV(1, m_DebugProbeSRV)
        };
        Ref<BindingSet> bindingSet = BindingCache::GetOrCreateBindingSet(bsDesc, pso->GetPipelineLayout(), 0, "[GI Debug Probe Set0]");
        if (!bindingSet)
        {
            return;
        }

        const auto &nri = DeviceManager::GetInstance()->GetCoreInterface();
        const bool startedRendering = !framebuffer->IsRendering();
        if (startedRendering)
        {
            framebuffer->BeginRendering(cmd, false, false);
        }

        nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::GRAPHICS, *pso->GetPipelineLayout());
        nri.CmdSetPipeline(*cmd, *pso->GetHandle());

        nri::SetDescriptorSetDesc set0 = { 0, bindingSet->GetHandle(), nri::BindPoint::GRAPHICS };
        nri.CmdSetDescriptorSet(*cmd, set0);

        nri::VertexBufferDesc vbDesc = {};
        vbDesc.buffer = primitive->vertexBuffer->GetHandle();
        vbDesc.offset = 0;
        vbDesc.stride = sizeof(VertexMeshStatic);
        nri.CmdSetVertexBuffers(*cmd, 0, &vbDesc, 1);
        nri.CmdSetIndexBuffer(*cmd, *primitive->indexBuffer->GetHandle(), 0, nri::IndexType::UINT32);

        nri::DrawIndexedDesc drawDesc = {};
        drawDesc.indexNum = primitive->indexBuffer->GetCount();
        drawDesc.instanceNum = static_cast<uint32_t>(probes->size());
        nri.CmdDrawIndexed(*cmd, drawDesc);

        if (startedRendering)
        {
            framebuffer->EndRendering(cmd);
        }
    }

    void SceneRenderer::PreallocateGPUData(nri::CommandBuffer *cmd, FrameContext *frameContext)
    {
        IGN_PROFILE_FUNCTION();

        m_EntityObjectIndexCache.clear();
        m_EntityBoneOffsetCache.clear();
        m_SocketObjectIndexCache.clear();
        m_FramePacket.Clear();
        m_FramePacket.Reserve();

        // 1. Preallocate and upload Skeletal Meshes (including bone data)
        auto skeletalMeshView = m_Scene->registry->view<TransformComponent, RenderingComponent, SkeletalMeshComponent>();
        for (entt::entity e : skeletalMeshView)
        {
            const auto &[tr, rc, smc] = m_Scene->registry->get<TransformComponent, RenderingComponent, SkeletalMeshComponent>(e);
            if (!rc.visible || smc.handle == AssetHandle(0))
                continue;

            auto skeletalMesh = ResolveAsset<SkeletalMesh>(smc.handle);
            if (!skeletalMesh)
                continue;

            glm::mat4 bones[MAX_BONES];
            FillBoneArray(bones, smc.finalBoneTransforms);
            uint32_t boneOffset = frameContext->boneAllocator.Allocate(cmd, bones, MAX_BONES);
            m_EntityBoneOffsetCache[e] = boneOffset;

            const auto &instances = skeletalMesh->GetMeshInstances();
            std::vector<uint32_t> indices;
            indices.reserve(instances.size());

            const uint32_t objectID = static_cast<uint32_t>(static_cast<uint64_t>(m_Scene->registry->get<IDComponent>(e).uuid));

            for (size_t idx = 0; idx < instances.size(); ++idx)
            {
                auto &meshInstance = instances[idx];
                auto &primitive = meshInstance->GetPrimitive();
                if (primitive && (!primitive->vertexBuffer || !primitive->indexBuffer))
                {
                    primitive->WriteBuffer(cmd);
                }

                Mesh_GPUData gpuData;
                if (idx < smc.cachedInstanceTransforms.size())
                {
                    gpuData = smc.cachedInstanceTransforms[idx];
                }
                else
                {
                    glm::mat4 meshTransform = meshInstance->global;
                    if (meshInstance->linkedJointIndex >= 0 && !smc.finalBoneTransforms.empty())
                    {
                        const size_t ji = static_cast<size_t>(meshInstance->linkedJointIndex);
                        if (ji < smc.finalBoneTransforms.size())
                        {
                            meshTransform = smc.finalBoneTransforms[ji] * meshTransform;
                        }
                    }
                    gpuData.transformation = tr.world.GetMatrix() * meshTransform;
                    gpuData.normal = smc.normalMatrix;
                }
                gpuData.objectID = objectID;
                gpuData.boneOffset = boneOffset;
                gpuData.receiveShadow = rc.receiveShadow ? 1u : 0u;

                uint32_t objectIndex = frameContext->objectAllocator.Allocate(cmd, gpuData);
                indices.push_back(objectIndex);
            }
            m_EntityObjectIndexCache[e] = indices;

            SkeletalMeshPacketItem skelItem;
            skelItem.entity = e;
            skelItem.objectID = objectID;
            skelItem.worldMatrix = tr.world.GetMatrix();
            skelItem.normalMatrix = smc.normalMatrix;
            skelItem.mesh = skeletalMesh.get();
            skelItem.component = &smc;
            skelItem.boneOffset = boneOffset;
            skelItem.isStatic = (rc.mobility == EntityMobility::Static);
            skelItem.castShadow = rc.castShadow;
            skelItem.receiveShadow = rc.receiveShadow;
            m_FramePacket.skeletalMeshes.push_back(skelItem);
            m_FramePacket.skeletalMeshAABBs.push_back(smc.worldAABB);

            // Handle socket attachments
            if (skeletalMesh->GetSkeletonHandle() != AssetHandle(0))
            {
                Ref<Skeleton> skeleton = ResolveAsset<Skeleton>(skeletalMesh->GetSkeletonHandle());
                if (skeleton)
                {
                    for (const auto &[socketName, attachedMeshHandle] : smc.socketAttachments)
                    {
                        if (attachedMeshHandle == AssetHandle(0))
                            continue;

                        auto attachedMeshAsset = ResolveAsset<Asset>(attachedMeshHandle);
                        if (!attachedMeshAsset)
                            continue;

                        glm::mat4 socketWorld = smc.GetSocketWorldTransform(tr.world.GetMatrix(), *skeleton, socketName);
                        glm::mat4 normalMatrix = glm::transpose(glm::inverse(glm::mat3(socketWorld)));

                        auto attachedStaticMesh = std::dynamic_pointer_cast<StaticMesh>(attachedMeshAsset);
                        if (attachedStaticMesh)
                        {
                            const auto &attachedInstances = attachedStaticMesh->GetMeshInstances();
                            std::vector<uint32_t> attachedIndices;
                            attachedIndices.reserve(attachedInstances.size());

                            for (size_t idx = 0; idx < attachedInstances.size(); ++idx)
                            {
                                auto &meshInstance = attachedInstances[idx];
                                auto &primitive = meshInstance->GetPrimitive();
                                if (primitive && (!primitive->vertexBuffer || !primitive->indexBuffer))
                                {
                                    primitive->WriteBuffer(cmd);
                                }

                                Mesh_GPUData gpuData;
                                if (idx < smc.cachedInstanceTransforms.size())
                                {
                                    gpuData = smc.cachedInstanceTransforms[idx];
                                }
                                else
                                {
                                    glm::mat4 meshTransform = meshInstance->global;
                                    gpuData.transformation = socketWorld * meshTransform;
                                    gpuData.normal = normalMatrix;
                                }
                                gpuData.objectID = objectID;
                                gpuData.boneOffset = 0;

                                uint32_t objectIndex = frameContext->objectAllocator.Allocate(cmd, gpuData);
                                attachedIndices.push_back(objectIndex);
                            }
                            m_SocketObjectIndexCache[std::make_pair(e, socketName)] = attachedIndices;
                        }
                        else
                        {
                            auto attachedSkeletalMesh = std::dynamic_pointer_cast<SkeletalMesh>(attachedMeshAsset);
                            if (attachedSkeletalMesh)
                            {
                                const auto &attachedInstances = attachedSkeletalMesh->GetMeshInstances();
                                std::vector<uint32_t> attachedIndices;
                                attachedIndices.reserve(attachedInstances.size());

                                for (size_t idx = 0; idx < attachedInstances.size(); ++idx)
                                {
                                    auto &meshInstance = attachedInstances[idx];
                                    auto &primitive = meshInstance->GetPrimitive();
                                    if (primitive && (!primitive->vertexBuffer || !primitive->indexBuffer))
                                    {
                                        primitive->WriteBuffer(cmd);
                                    }

                                    Mesh_GPUData gpuData;
                                    if (idx < smc.cachedInstanceTransforms.size())
                                    {
                                        gpuData = smc.cachedInstanceTransforms[idx];
                                    }
                                    else
                                    {
                                        glm::mat4 meshTransform = meshInstance->global;
                                        gpuData.transformation = socketWorld * meshTransform;
                                        gpuData.normal = normalMatrix;
                                    }
                                    gpuData.objectID = objectID;
                                    gpuData.boneOffset = 0;

                                    uint32_t objectIndex = frameContext->objectAllocator.Allocate(cmd, gpuData);
                                    attachedIndices.push_back(objectIndex);
                                }
                                m_SocketObjectIndexCache[std::make_pair(e, socketName)] = attachedIndices;
                            }
                        }
                    }
                }
            }
        }
        m_FramePacket.stats.totalSkeletalMeshes = static_cast<uint32_t>(m_FramePacket.skeletalMeshes.size());

        // 2. Preallocate and upload Static Meshes
        auto staticMeshView = m_Scene->registry->view<TransformComponent, RenderingComponent, StaticMeshComponent>();
        for (entt::entity e : staticMeshView)
        {
            const auto &[tr, rc, smc] = m_Scene->registry->get<TransformComponent, RenderingComponent, StaticMeshComponent>(e);
            if (!rc.visible || smc.handle == AssetHandle(0))
                continue;

            auto staticMesh = ResolveAsset<StaticMesh>(smc.handle);
            if (!staticMesh)
                continue;

            const auto &instances = staticMesh->GetMeshInstances();
            const uint32_t firstObjectOffset = static_cast<uint32_t>(m_FramePacket.staticMeshObjectIndices.size());
            std::vector<uint32_t> indices;
            indices.reserve(instances.size());

            const uint32_t objectID = static_cast<uint32_t>(static_cast<uint64_t>(m_Scene->registry->get<IDComponent>(e).uuid));

            for (size_t idx = 0; idx < instances.size(); ++idx)
            {
                auto &meshInstance = instances[idx];
                auto &primitive = meshInstance->GetPrimitive();
                if (primitive && (!primitive->vertexBuffer || !primitive->indexBuffer))
                {
                    primitive->WriteBuffer(cmd);
                }

                Mesh_GPUData gpuData;
                if (idx < smc.cachedInstanceTransforms.size())
                {
                    gpuData = smc.cachedInstanceTransforms[idx];
                }
                else
                {
                    glm::mat4 meshTransform = meshInstance->global;
                    gpuData.transformation = tr.world.GetMatrix() * meshTransform;
                    const glm::mat3 upper3(gpuData.transformation);
                    const float det = glm::determinant(upper3);
                    gpuData.normal = (std::abs(det) > 1e-8f)
                        ? glm::mat4(glm::transpose(glm::inverse(upper3)))
                        : smc.normalMatrix;
                }
                gpuData.objectID = objectID;
                gpuData.boneOffset = 0;
                gpuData.receiveShadow = rc.receiveShadow ? 1u : 0u;

                uint32_t objectIndex = frameContext->objectAllocator.Allocate(cmd, gpuData);
                indices.push_back(objectIndex);
                m_FramePacket.staticMeshObjectIndices.push_back(objectIndex);

                const AABB subAABB = (meshInstance->localAABB.max.x >= meshInstance->localAABB.min.x)
                    ? meshInstance->localAABB.Transform(gpuData.transformation)
                    : smc.worldAABB;
                m_FramePacket.staticSubmeshAABBs.push_back(subAABB);
            }
            m_EntityObjectIndexCache[e] = indices;

            StaticMeshPacketItem staticItem;
            staticItem.entity = e;
            staticItem.objectID = objectID;
            staticItem.worldMatrix = tr.world.GetMatrix();
            staticItem.normalMatrix = smc.normalMatrix;
            staticItem.mesh = staticMesh.get();
            staticItem.component = &smc;
            staticItem.firstObjectIndexOffset = firstObjectOffset;
            staticItem.instanceCount = static_cast<uint32_t>(instances.size());
            staticItem.isStatic = (rc.mobility == EntityMobility::Static);
            staticItem.castShadow = rc.castShadow;
            staticItem.receiveShadow = rc.receiveShadow;
            m_FramePacket.staticMeshes.push_back(staticItem);
            m_FramePacket.staticMeshAABBs.push_back(smc.worldAABB);
        }
        m_FramePacket.stats.totalStaticMeshes = static_cast<uint32_t>(m_FramePacket.staticMeshes.size());

        // 3. Preallocate and upload Terrain Meshes
        auto terrainView = m_Scene->registry->view<TransformComponent, RenderingComponent, TerrainComponent>();
        for (entt::entity e : terrainView)
        {
            auto [tr, rc, tc] = terrainView.get<TransformComponent, RenderingComponent, TerrainComponent>(e);
            if (!rc.visible)
                continue;

            if (m_TerrainRenderer)
            {
                m_TerrainRenderer->SyncGPU(cmd, tc, tr.world.GetMatrix());
            }

            const uint32_t objectID = static_cast<uint32_t>(static_cast<uint64_t>(m_Scene->registry->get<IDComponent>(e).uuid));

            const glm::mat4 worldMat = tr.world.GetMatrix();
            const glm::mat4 normalMat = glm::transpose(glm::inverse(glm::mat3(worldMat)));

            Mesh_GPUData gpuData;
            gpuData.transformation = worldMat;
            gpuData.normal = normalMat;
            gpuData.objectID = objectID;
            gpuData.boneOffset = 0;
            gpuData.receiveShadow = rc.receiveShadow ? 1u : 0u;

            const uint32_t objectIndex = frameContext->objectAllocator.Allocate(cmd, gpuData);
            m_EntityObjectIndexCache[e] = { objectIndex };

            TerrainPacketItem terrainItem;
            terrainItem.entity = e;
            terrainItem.objectID = objectID;
            terrainItem.worldMatrix = worldMat;
            terrainItem.normalMatrix = normalMat;
            terrainItem.component = &tc;
            Ref<Material> mat = ResolveAsset<Material>(tc.materialHandle);
            terrainItem.material = mat ? mat.get() : nullptr;
            terrainItem.isStatic = (rc.mobility == EntityMobility::Static);
            terrainItem.castShadow = rc.castShadow;
            terrainItem.receiveShadow = rc.receiveShadow;
            m_FramePacket.terrains.push_back(terrainItem);
        }
        m_FramePacket.stats.totalTerrains = static_cast<uint32_t>(m_FramePacket.terrains.size());
    }

    void SceneRenderer::ShadowPass(nri::CommandBuffer *cmd, ICamera *camera, FrameContext *frameContext)
    {
        IGN_PROFILE_FUNCTION();

        // If no directional light has cascaded shadows enabled, write default disabled CSM buffer,
        // still render local point/spot light shadows, and return.
        if (!m_FramePacket.cascadeShadow)
        {
            CSM_GPUData sceneCascadeData = {};
            sceneCascadeData.cascadeIndex = -1;
            sceneCascadeData.shadowStrength = 0.0f;
            frameContext->csmBuffer.SetData(&sceneCascadeData, sizeof(sceneCascadeData));
            if (m_CascadedShadowMap)
            {
                m_CascadedShadowMap->EnsureShaderResourceLayout(cmd, 0);
                if (frameContext && frameContext->frameIndexInFlight != 0)
                    m_CascadedShadowMap->EnsureShaderResourceLayout(cmd, frameContext->frameIndexInFlight);
            }
            LocalLightShadowPass(cmd, frameContext);
            return;
        }

        // Static
        Ref<GraphicsPipeline> staticCSMPSO = GetStaticCSMPSO();

        // Animated
        Ref<GraphicsPipeline> animatedCSMPSO = GetAnimatedCSMPSO();

        {
            int activeCascades = NUM_CASCADES;
            float effectiveShadowDist = m_FramePacket.shadowDistance;
            switch (sceneRenderSettings.shadowQuality)
            {
                case ShadowMapQuality::LOW:
                    activeCascades = 2;
                    effectiveShadowDist = std::min(m_FramePacket.shadowDistance, 80.0f);
                    break;
                case ShadowMapQuality::MEDIUM:
                    activeCascades = 3;
                    effectiveShadowDist = std::min(m_FramePacket.shadowDistance, 140.0f);
                    break;
                case ShadowMapQuality::HIGH:
                case ShadowMapQuality::ULTRA:
                case ShadowMapQuality::ULTIMATE:
                default:
                    activeCascades = NUM_CASCADES;
                    effectiveShadowDist = m_FramePacket.shadowDistance;
                    break;
            }

            // Clamp cascade splits stably by shadowQuality and m_FramePacket.shadowDistance
            // (avoid camera-view-space receiver depth clamping or far-cascade staggering that causes 1-frame flicker on camera movement).
            Ref<Texture> depthTex = m_CascadedShadowMap->GetDepthTexture(frameContext->frameIndexInFlight);
            const bool qualityOrSceneChanged = (m_CSMLastQuality != m_CascadedShadowMap->GetQuality())
                || (m_CSMLastScene != m_Scene.get())
                || !depthTex
                || depthTex->GetCurrentLayout() == nri::Layout::UNDEFINED;
            if (qualityOrSceneChanged)
            {
                m_CSMShadowCacheValid = false;
                m_CSMCascadeInitialized.fill(false);
                m_CSMLastQuality = m_CascadedShadowMap->GetQuality();
                m_CSMLastScene = m_Scene.get();
            }

            if (depthTex && depthTex->GetCurrentLayout() == nri::Layout::UNDEFINED)
            {
                for (int inactive = activeCascades; inactive < NUM_CASCADES; ++inactive)
                {
                    if (RenderTarget *inactiveFB = m_CascadedShadowMap->GetCascadeFramebuffer(inactive, frameContext->frameIndexInFlight))
                    {
                        inactiveFB->BeginRendering(cmd, false, true);
                        inactiveFB->EndRendering(cmd);
                    }
                }
            }

            m_CascadedShadowMap->ComputeMatrices(camera, m_FramePacket.sunDirection, effectiveShadowDist, activeCascades);

            // Compute fast 64-bit state hash across cascades, camera, sun, and all shadow casters.
            // When stationary (e.g. menus, paused, inspecting a scene), reuse the already-rendered CSM depth array.
            uint64_t csmHash = 14695981039346656037ull;
            auto hashBytes = [&](const void *ptr, size_t len)
            {
                const uint8_t *b = static_cast<const uint8_t *>(ptr);
                for (size_t k = 0; k < len; ++k)
                {
                    csmHash ^= static_cast<uint64_t>(b[k]);
                    csmHash *= 1099511628211ull;
                }
            };
            hashBytes(&activeCascades, sizeof(activeCascades));
            hashBytes(&effectiveShadowDist, sizeof(effectiveShadowDist));
            hashBytes(&m_FramePacket.sunDirection, sizeof(m_FramePacket.sunDirection));
            const CSM_GPUData &computedCSM = m_CascadedShadowMap->GetGPUData();
            hashBytes(computedCSM.lightViewProj, sizeof(computedCSM.lightViewProj));
            hashBytes(&computedCSM.cascadeSplits, sizeof(computedCSM.cascadeSplits));
            for (const StaticMeshPacketItem &item : m_FramePacket.staticMeshes)
            {
                if (!item.castShadow || !item.mesh) continue;
                const void *meshPtr = item.mesh;
                hashBytes(&meshPtr, sizeof(meshPtr));
                hashBytes(&item.worldMatrix, sizeof(item.worldMatrix));
            }
            for (const SkeletalMeshPacketItem &item : m_FramePacket.skeletalMeshes)
            {
                if (!item.castShadow || !item.mesh) continue;
                const void *meshPtr = item.mesh;
                hashBytes(&meshPtr, sizeof(meshPtr));
                hashBytes(&item.worldMatrix, sizeof(item.worldMatrix));
                const size_t boneCount = item.component ? item.component->finalBoneTransforms.size() : 0;
                hashBytes(&boneCount, sizeof(boneCount));
                if (boneCount > 0)
                {
                    // Animated skeletal meshes invalidate shadow cache every frame
                    const uint32_t animTick = m_CSMUpdateCounter + 1u;
                    hashBytes(&animTick, sizeof(animTick));
                }
            }
            for (const TerrainPacketItem &tItem : m_FramePacket.terrains)
            {
                if (!tItem.castShadow || !tItem.component) continue;
                const size_t chunkCount = tItem.component->chunks.size();
                hashBytes(&chunkCount, sizeof(chunkCount));
                hashBytes(&tItem.worldMatrix, sizeof(tItem.worldMatrix));
            }

            const bool csmCacheHit = m_CSMShadowCacheValid && csmHash == m_CSMShadowStateHash
                && depthTex && depthTex->GetCurrentLayout() == nri::Layout::SHADER_RESOURCE;
            if (csmCacheHit)
            {
                CSM_GPUData cachedSceneCascadeData = m_CascadedShadowMap->GetGPUData();
                cachedSceneCascadeData.cascadeIndex = -1;
                frameContext->csmBuffer.SetData(&cachedSceneCascadeData, sizeof(cachedSceneCascadeData));
            }
            else
            {
                ++m_CSMUpdateCounter;

                // Share cascade data with the main scene pass (cascadeIndex is unused there).
                CSM_GPUData sceneCascadeData = m_CascadedShadowMap->GetGPUData();
                sceneCascadeData.cascadeIndex = -1;

                // Write the cascade data to the frame context buffer for use in the main scene pass
                frameContext->csmBuffer.SetData(&sceneCascadeData, sizeof(sceneCascadeData));

                for (int i = 0; i < activeCascades; ++i)
                {
                    m_CSMCascadeInitialized[i] = true;
                    IGN_PROFILE_SCOPE("Prefetch per-cascaded GPU data");

                CSM_GPUData cascadeGpuData = sceneCascadeData;
                cascadeGpuData.cascadeIndex = i;
                frameContext->csmPerCascadeBuffers[i].SetData(&cascadeGpuData, sizeof(cascadeGpuData));

                RenderTarget *csmFramebuffer = m_CascadedShadowMap->GetCascadeFramebuffer(i, frameContext->frameIndexInFlight);
                if (!csmFramebuffer)
                    break;

                bool cascadeCleared = false;
                Frustum cascadeFrustum(cascadeGpuData.lightViewProj[i]);
                const float cascadeTexelSize = m_CascadedShadowMap->GetCascadeTexelSize(i);
                const float minFarCascadeSizeSq = (i >= 2 && cascadeTexelSize > 0.0f) ? (cascadeTexelSize * cascadeTexelSize * 9.0f) : 0.0f;

                // Static Mesh Shadows — batch instanced from pre-extracted FramePacket
                {
                    IGN_PROFILE_SCOPE("SceneRenderer::StaticMeshShadow::BatchCollect");

                    m_ShadowBatchBuilder.Clear();

                    const size_t staticCount = m_FramePacket.staticMeshes.size();
                    if (staticCount > 0)
                    {
                        m_FramePacket.visibilityScratch.resize(staticCount);
                        cascadeFrustum.IsAABBVisibleBatch(m_FramePacket.staticMeshAABBs.data(), staticCount, m_FramePacket.visibilityScratch.data());

                        for (size_t cIdx = 0; cIdx < staticCount; ++cIdx)
                        {
                            if (!m_FramePacket.visibilityScratch[cIdx])
                                continue;

                            const StaticMeshPacketItem &item = m_FramePacket.staticMeshes[cIdx];
                            if (!item.mesh || !item.castShadow)
                                continue;

                            const auto &instances = item.mesh->GetMeshInstances();
                            const bool testSubmesh = (item.instanceCount > 1 || minFarCascadeSizeSq > 0.0f);
                            for (size_t idx = 0; idx < instances.size() && idx < item.instanceCount; ++idx)
                            {
                                auto &meshInstance = instances[idx];
                                auto &primitive = meshInstance->GetPrimitive();
                                if (!primitive || !primitive->vertexBuffer || !primitive->indexBuffer)
                                    continue;

                                if (testSubmesh && (item.firstObjectIndexOffset + idx) < m_FramePacket.staticSubmeshAABBs.size())
                                {
                                    const AABB &subAABB = m_FramePacket.staticSubmeshAABBs[item.firstObjectIndexOffset + idx];
                                    if (item.instanceCount > 1 && !cascadeFrustum.IsAABBVisible(subAABB))
                                        continue;
                                    if (minFarCascadeSizeSq > 0.0f)
                                    {
                                        const glm::vec3 ext = subAABB.max - subAABB.min;
                                        if (glm::dot(ext, ext) < minFarCascadeSizeSq)
                                            continue;
                                    }
                                }

                                const uint32_t objectIndex = m_FramePacket.staticMeshObjectIndices[item.firstObjectIndexOffset + idx];

                                BatchKey key;
                                key.vertexBuffer = *primitive->vertexBuffer;
                                key.indexBuffer = *primitive->indexBuffer;
                                key.meshBindingSet = frameContext->staticMeshCSMBindingSet[i]->GetHandle();
                                key.materialBindingSet = nullptr; // CSM draws have no material binding
                                key.pipeline = staticCSMPSO ? staticCSMPSO->GetHandle() : nullptr;

                                m_ShadowBatchBuilder.Submit(key,
                                    *primitive->vertexBuffer, *primitive->indexBuffer,
                                    frameContext->staticMeshCSMBindingSet[i],
                                    nullptr, staticCSMPSO, primitive->indexBuffer->GetCount(), objectIndex);
                            }
                        }
                    }

                    // Terrain Shadows from FramePacket
                    for (const TerrainPacketItem &tItem : m_FramePacket.terrains)
                    {
                        if (!tItem.component || !tItem.castShadow)
                            continue;

                        auto cacheIt = m_EntityObjectIndexCache.find(tItem.entity);
                        if (cacheIt == m_EntityObjectIndexCache.end() || cacheIt->second.empty())
                            continue;

                        const uint32_t objectIndex = cacheIt->second[0];
                        const uint32_t maxLod = std::min(std::max(1u, tItem.component->lodLevels), kMaxTerrainLods) - 1u;
                        const auto &chunks = tItem.component->chunks;
                        for (size_t idx = 0; idx < chunks.size(); ++idx)
                        {
                            const auto &chunk = chunks[idx];
                            if (!chunk.primitive || !chunk.primitive->vertexBuffer || !chunk.primitive->indexBuffer)
                                continue;

                            AABB worldBounds = chunk.bounds.Transform(tItem.worldMatrix);
                            if (!cascadeFrustum.IsAABBVisible(worldBounds))
                                continue;

                            const uint32_t shadowLod = std::min(chunk.activeLod + static_cast<uint32_t>(i) + 1u, maxLod);
                            const Ref<IndexBuffer> &ib = chunk.lodIndexBuffers[shadowLod] ? chunk.lodIndexBuffers[shadowLod] : chunk.primitive->indexBuffer;
                            const uint32_t idxCount = chunk.lodIndexBuffers[shadowLod] ? chunk.lodIndexCounts[shadowLod] : chunk.primitive->indexBuffer->GetCount();

                            BatchKey key;
                            key.vertexBuffer = *chunk.primitive->vertexBuffer;
                            key.indexBuffer = *ib;
                            key.meshBindingSet = frameContext->staticMeshCSMBindingSet[i]->GetHandle();
                            key.materialBindingSet = nullptr;
                            key.pipeline = staticCSMPSO ? staticCSMPSO->GetHandle() : nullptr;

                            m_ShadowBatchBuilder.Submit(key,
                                *chunk.primitive->vertexBuffer, *ib,
                                frameContext->staticMeshCSMBindingSet[i],
                                nullptr, staticCSMPSO, idxCount, objectIndex);
                        }
                    }

                    // Flush instanced shadow draws for this cascade (folds clear into first BeginRendering)
                    if (FlushShadowBatches(cmd, frameContext, static_cast<uint32_t>(i), !cascadeCleared))
                    {
                        cascadeCleared = true;
                    }
                }

                // Skeletal Mesh Shadows from FramePacket
                {
                    IGN_PROFILE_SCOPE("SceneRenderer::SkeletalMeshShadow");

                    const size_t skelCount = m_FramePacket.skeletalMeshes.size();
                    if (skelCount > 0)
                    {
                        m_FramePacket.visibilityScratch.resize(skelCount);
                        cascadeFrustum.IsAABBVisibleBatch(m_FramePacket.skeletalMeshAABBs.data(), skelCount, m_FramePacket.visibilityScratch.data());

                        bool startedSkelShadowPass = false;

                        for (size_t cIdx = 0; cIdx < skelCount; ++cIdx)
                        {
                            if (!m_FramePacket.visibilityScratch[cIdx])
                                continue;

                            const SkeletalMeshPacketItem &item = m_FramePacket.skeletalMeshes[cIdx];
                            if (!item.mesh || !item.component || !item.castShadow)
                                continue;

                            Ref<SkeletalMesh> skeletalMesh = ResolveAsset<SkeletalMesh>(item.component->handle);
                            if (!skeletalMesh)
                                continue;

                            if (!startedSkelShadowPass && !csmFramebuffer->IsRendering())
                            {
                                csmFramebuffer->BeginRendering(cmd, false, !cascadeCleared);
                                startedSkelShadowPass = true;
                                cascadeCleared = true;
                            }

                            DrawMeshShadow(cmd, frameContext, csmFramebuffer, skeletalMesh, item.worldMatrix, item.normalMatrix, item.objectID,
                                item.component->finalBoneTransforms, item.component->cachedInstanceTransforms, animatedCSMPSO, i, item.entity);

                            // --- SOCKET SYSTEM: Render attached meshes for Shadows ---
                            if (skeletalMesh->GetSkeletonHandle() != AssetHandle(0))
                            {
                                Ref<Skeleton> skeleton = ResolveAsset<Skeleton>(skeletalMesh->GetSkeletonHandle());
                                if (skeleton)
                                {
                                    for (const auto &[socketName, attachedMeshHandle] : item.component->socketAttachments)
                                    {
                                        if (attachedMeshHandle == AssetHandle(0))
                                            continue;

                                        auto attachedMeshAsset = ResolveAsset<Asset>(attachedMeshHandle);
                                        if (!attachedMeshAsset)
                                            continue;

                                        glm::mat4 socketWorld = item.component->GetSocketWorldTransform(item.worldMatrix, *skeleton, socketName);
                                        glm::mat4 normalMatrix = glm::transpose(glm::inverse(glm::mat3(socketWorld)));

                                        if (attachedMeshAsset->GetAssetType() == AssetType::SkeletalMesh)
                                        {
                                            auto attachedMesh = attachedMeshAsset->As<SkeletalMesh>();
                                            DrawMeshShadow(cmd, frameContext, csmFramebuffer, attachedMesh, socketWorld, normalMatrix, item.objectID,
                                                item.component->finalBoneTransforms, std::vector<Mesh_GPUData>(), animatedCSMPSO, i, item.entity, socketName);
                                        }
                                        else if (attachedMeshAsset->GetAssetType() == AssetType::StaticMesh)
                                        {
                                            auto attachedMesh = attachedMeshAsset->As<StaticMesh>();
                                            DrawMeshShadow(cmd, frameContext, csmFramebuffer, attachedMesh, socketWorld, normalMatrix, item.objectID,
                                                std::vector<glm::mat4>(), std::vector<Mesh_GPUData>(), staticCSMPSO, i, item.entity, socketName);
                                        }
                                    }
                                }
                            }
                        }

                        if (startedSkelShadowPass && csmFramebuffer->IsRendering())
                            csmFramebuffer->EndRendering(cmd);
                    }
                }

                if (!cascadeCleared)
                {
                    csmFramebuffer->BeginRendering(cmd, false, true);
                    csmFramebuffer->EndRendering(cmd);
                }
                }

                m_CascadedShadowMap->EnsureShaderResourceLayout(cmd, 0);
                m_CSMShadowStateHash = csmHash;
                m_CSMShadowCacheValid = true;
            }
        }

        LocalLightShadowPass(cmd, frameContext);
    }

    void SceneRenderer::ShutdownLocalShadowResources()
    {
        m_LocalShadowStaticPSO.reset();
        m_LocalShadowAnimPSO.reset();
        m_StaticLocalShadowStaticBindingSets.clear();
        m_StaticLocalShadowAnimBindingSets.clear();
        m_DynamicLocalShadowStaticBindingSets.clear();
        m_DynamicLocalShadowAnimBindingSets.clear();

        for (auto &rt : m_StaticLocalShadowFaceRTs) rt.reset();
        for (auto &cb : m_StaticLocalShadowFaceCameraBuffers) cb.reset();
        m_StaticLocalShadowCubeArray.reset();
        m_StaticLocalShadowDepthTex.reset();
        m_StaticLocalShadowHash = 0;
        m_StaticLocalShadowValid = false;
        m_StaticLocalShadowInitialized = false;

        for (auto &rt : m_DynamicLocalShadowFaceRTs) rt.reset();
        for (auto &cbArray : m_DynamicLocalShadowFaceCameraBuffers)
        {
            for (auto &cb : cbArray) cb.reset();
        }
        m_DynamicLocalShadowDirtySlices.fill(1);
        m_DynamicLocalShadowCubeArray.reset();
        m_DynamicLocalShadowDepthTex.reset();
        m_HasDynamicLocalShadows = false;
        m_DynamicLocalShadowInitialized = false;
    }

    void SceneRenderer::EnsureLocalShadowResources()
    {
        auto createCubeResources = [](const char *debugPrefix,
            Ref<Texture> &outCubeArray,
            Ref<Texture> &outDepthTex,
            std::array<Ref<RenderTarget>, kMaxLocalShadowLights * 6> &outFaceRTs,
            std::array<Ref<ConstantBuffer>, kMaxLocalShadowLights * 6> &outFaceCBs)
        {
            if (!outCubeArray)
            {
                TextureCreateInfo cubeInfo;
                cubeInfo.width = kLocalShadowResolution;
                cubeInfo.height = kLocalShadowResolution;
                cubeInfo.depth = 1;
                cubeInfo.mipLevels = 1;
                cubeInfo.arraySize = kMaxLocalShadowLights * 6;
                cubeInfo.sampleCount = 1;
                cubeInfo.dimension = nri::TextureType::TEXTURE_2D;
                cubeInfo.format = nri::Format::R16_UNORM;
                cubeInfo.isCubeMap = true;
                cubeInfo.isRenderTarget = true;
                cubeInfo.isUAV = false;
                cubeInfo.bindless = true;
                cubeInfo.forceBindless = true;
                cubeInfo.samplerLinearFiltering = true;
                cubeInfo.samplerAddressU = nri::AddressMode::CLAMP_TO_EDGE;
                cubeInfo.samplerAddressV = nri::AddressMode::CLAMP_TO_EDGE;
                cubeInfo.samplerAddressW = nri::AddressMode::CLAMP_TO_EDGE;
                outCubeArray = Texture::Create(cubeInfo, std::string(debugPrefix) + " CubeArray");
            }

            if (!outDepthTex)
            {
                TextureCreateInfo depthInfo;
                depthInfo.width = kLocalShadowResolution;
                depthInfo.height = kLocalShadowResolution;
                depthInfo.depth = 1;
                depthInfo.mipLevels = 1;
                depthInfo.arraySize = 1;
                depthInfo.sampleCount = 1;
                depthInfo.dimension = nri::TextureType::TEXTURE_2D;
                depthInfo.format = nri::Format::D32_SFLOAT;
                depthInfo.isCubeMap = false;
                depthInfo.isRenderTarget = true;
                depthInfo.isUAV = false;
                depthInfo.bindless = false;
                outDepthTex = Texture::Create(depthInfo, std::string(debugPrefix) + " Depth");
            }

            if (!outCubeArray || !outDepthTex)
            {
                return;
            }

            for (uint32_t slice = 0; slice < kMaxLocalShadowLights * 6; ++slice)
            {
                if (!outFaceRTs[slice])
                {
                    RenderTargetCreateInfo rtInfo;
                    rtInfo.width = kLocalShadowResolution;
                    rtInfo.height = kLocalShadowResolution;
                    rtInfo.sampleCount = 1;
                    rtInfo.attachments = {
                        FramebufferAttachments{ "LocalShadowDist", nri::Format::R16_UNORM, nri::Layout::COLOR_ATTACHMENT, 0, slice, 1 },
                        FramebufferAttachments{ "LocalShadowDepth", nri::Format::D32_SFLOAT, nri::Layout::DEPTH_STENCIL_ATTACHMENT, 0, 0, 1 }
                    };
                    rtInfo.colorAttachmentOverrides = { outCubeArray };
                    rtInfo.depthAttachmentOverride = outDepthTex;

                    outFaceRTs[slice] = RenderTarget::Create(rtInfo, std::string(debugPrefix) + " FaceRT");
                    outFaceRTs[slice]->SetClearColorAttachmentFloat(glm::vec4(1.0f), 0);
                    outFaceRTs[slice]->SetClearDepthAttachment(1.0f, 0);
                }

                if (!outFaceCBs[slice])
                {
                    outFaceCBs[slice] = ConstantBuffer::Create(sizeof(CameraBufferData), true, 1, std::string(debugPrefix) + " Cam");
                }
            }
        };

        createCubeResources("[SceneRenderer StaticLocalShadow]",
            m_StaticLocalShadowCubeArray, m_StaticLocalShadowDepthTex, m_StaticLocalShadowFaceRTs, m_StaticLocalShadowFaceCameraBuffers);
        createCubeResources("[SceneRenderer DynamicLocalShadow]",
            m_DynamicLocalShadowCubeArray, m_DynamicLocalShadowDepthTex, m_DynamicLocalShadowFaceRTs, m_DynamicLocalShadowFaceCameraBuffers[0]);

        for (uint32_t f = 1; f < 3; ++f)
        {
            for (uint32_t slice = 0; slice < kMaxLocalShadowLights * 6; ++slice)
            {
                if (!m_DynamicLocalShadowFaceCameraBuffers[f][slice])
                {
                    m_DynamicLocalShadowFaceCameraBuffers[f][slice] = ConstantBuffer::Create(sizeof(CameraBufferData), true, 1, "[SceneRenderer DynamicLocalShadow] Cam");
                }
            }
        }

        BindlessSystem::FlushPendingWrites();
    }

    Ref<GraphicsPipeline> SceneRenderer::GetOrCreateLocalShadowPSO(bool animated)
    {
        Ref<GraphicsPipeline> &psoRef = animated ? m_LocalShadowAnimPSO : m_LocalShadowStaticPSO;
        if (psoRef)
        {
            return psoRef;
        }

        RenderTarget *sampleRT = m_StaticLocalShadowFaceRTs[0] ? m_StaticLocalShadowFaceRTs[0].get() : m_DynamicLocalShadowFaceRTs[0].get();
        if (!sampleRT)
        {
            return nullptr;
        }

        GraphicsPipelineParams params;
        params.enableBlend = false;
        params.enableDepthTest = true;
        params.enableDepthWrite = true;
        params.enableDepthStencil = false;
        params.fillMode = nri::FillMode::SOLID;
        params.cullMode = nri::CullMode::NONE;
        params.depthFunc = nri::CompareOp::LESS_EQUAL;

        Ref<Shader> vertexShader = Shader::Create(
            animated ? "resources/shaders/gi_point_shadow_anim.vertex.hlsl" : "resources/shaders/gi_point_shadow.vertex.hlsl",
            UMBRA_SHADER_TYPE_VERTEX, false);
        Ref<Shader> pixelShader = Shader::Create("resources/shaders/gi_point_shadow.pixel.hlsl", UMBRA_SHADER_TYPE_PIXEL, false);

        psoRef = GraphicsPipeline::Create(animated ? "SceneRenderer LocalShadow Anim PSO" : "SceneRenderer LocalShadow Static PSO");
        psoRef->SetShaders({ vertexShader, pixelShader })
            .AddBindingLayout(Renderer::GetBindingLayout(animated ? EBindingLayout::MESH_ANIM : EBindingLayout::MESH_STATIC))
            .Build(sampleRT, params);

        return psoRef;
    }

    Ref<BindingSet> SceneRenderer::GetOrCreateLocalShadowBindingSet(
        std::unordered_map<FrameContext *, std::array<Ref<BindingSet>, kMaxLocalShadowLights * 6>> &cache,
        FrameContext *frameContext, uint32_t slice, ConstantBuffer *camBuf, bool animated)
    {
        if (!frameContext || !camBuf || slice >= kMaxLocalShadowLights * 6)
        {
            return nullptr;
        }

        auto &arr = cache[frameContext];
        if (arr[slice])
        {
            return arr[slice];
        }

        nri::PipelineLayout *layout = Renderer::GetPipelineLayout(animated ? EBindingLayout::MESH_ANIM : EBindingLayout::MESH_STATIC);
        if (!layout)
        {
            return nullptr;
        }

        BindingSetDesc desc;
        desc.AddItem(BindingSetItem::PushConstants(0, sizeof(uint32_t)));
        desc.AddItem(BindingSetItem::ConstantBuffer(1, camBuf->GetDescriptor()));
        desc.AddItem(BindingSetItem::StructuredBufferSRV(2, frameContext->objectBuffer.GetDescriptor()));
        desc.AddItem(BindingSetItem::StructuredBufferSRV(3, animated ? frameContext->boneBuffer.GetDescriptor() : frameContext->instanceIndexBuffer.GetDescriptor()));
        desc.AddItem(BindingSetItem::ConstantBuffer(4, frameContext->sceneBuffer.GetDescriptor()));
        desc.AddItem(BindingSetItem::ConstantBuffer(5, frameContext->csmBuffer.GetDescriptor()));
        desc.AddItem(BindingSetItem::ConstantBuffer(6, frameContext->pointLightBuffer.GetDescriptor()));
        desc.AddItem(BindingSetItem::ConstantBuffer(7, frameContext->spotLightBuffer.GetDescriptor()));
        desc.AddItem(BindingSetItem::ConstantBuffer(8, frameContext->giBuffer.GetDescriptor()));
        desc.AddItem(BindingSetItem::StructuredBufferSRV(9, frameContext->reflectionProbeBuffer.GetDescriptor()));
        arr[slice] = BindingSet::Create(animated ? "SceneRenderer LocalShadow Anim Set0" : "SceneRenderer LocalShadow Static Set0", layout, 0, desc);
        return arr[slice];
    }

    void SceneRenderer::RenderLocalShadowPassCube(nri::CommandBuffer *cmd, FrameContext *frameContext,
        const std::vector<LocalShadowLightItem> &lights, bool staticOnly, bool includeMovableOnly,
        std::array<Ref<RenderTarget>, kMaxLocalShadowLights * 6> &faceRTs,
        std::array<Ref<ConstantBuffer>, kMaxLocalShadowLights * 6> &faceCamBuffers,
        std::unordered_map<FrameContext *, std::array<Ref<BindingSet>, kMaxLocalShadowLights * 6>> &staticBindingCache,
        std::unordered_map<FrameContext *, std::array<Ref<BindingSet>, kMaxLocalShadowLights * 6>> &animBindingCache,
        const Ref<GraphicsPipeline> &staticPSO, const Ref<GraphicsPipeline> &animPSO)
    {
        const auto &nri = DeviceManager::GetInstance()->GetCoreInterface();
        const size_t staticCount = m_FramePacket.staticMeshes.size();
        const size_t skelCount = m_FramePacket.skeletalMeshes.size();

        for (const LocalShadowLightItem &light : lights)
        {
            if (light.slot >= kMaxLocalShadowLights)
            {
                continue;
            }

            const float range = std::max(light.range, 0.5f);
            const AABB lightAABB = AABB::FromMinMax(light.position - glm::vec3(range), light.position + glm::vec3(range));
            AABB spotConeAABB = lightAABB;
            if (light.isSpot)
            {
                const glm::vec3 dir = glm::dot(light.direction, light.direction) > 1e-6f
                    ? glm::normalize(light.direction)
                    : glm::vec3(0.0f, 0.0f, 1.0f);
                const float cosOuter = glm::clamp(light.cosOuterAngle, 0.0f, 0.9999f);
                const float sinOuter = std::sqrt(std::max(0.0f, 1.0f - cosOuter * cosOuter));
                const float coneRadius = (cosOuter > 1e-3f) ? (range * (sinOuter / cosOuter)) : range;
                const glm::vec3 coneTip = light.position;
                const glm::vec3 coneBase = light.position + dir * range;
                const glm::vec3 diskExt = glm::vec3(
                    std::sqrt(std::max(0.0f, 1.0f - dir.x * dir.x)),
                    std::sqrt(std::max(0.0f, 1.0f - dir.y * dir.y)),
                    std::sqrt(std::max(0.0f, 1.0f - dir.z * dir.z))) * coneRadius;
                spotConeAABB.min = glm::max(lightAABB.min, glm::min(coneTip, coneBase - diskExt));
                spotConeAABB.max = glm::min(lightAABB.max, glm::max(coneTip, coneBase + diskExt));
            }

            for (uint32_t face = 0; face < 6; ++face)
            {
                const uint32_t slice = light.slot * 6u + face;
                RenderTarget *rt = faceRTs[slice].get();
                ConstantBuffer *camBuf = faceCamBuffers[slice].get();
                if (!rt || !camBuf)
                {
                    continue;
                }

                glm::mat4 faceView(1.0f);
                glm::mat4 faceProj(1.0f);
                SceneCaptureRenderer::GetCubemapFaceViewProj(light.position, face, 0.05f, range, faceView, faceProj);
                const Frustum faceFrustum(faceProj * faceView);

                if (light.isSpot && !faceFrustum.IsAABBVisible(spotConeAABB))
                {
                    if (!staticOnly && m_DynamicLocalShadowDirtySlices[slice])
                    {
                        rt->BeginRendering(cmd, true, true);
                        rt->EndRendering(cmd);
                        m_DynamicLocalShadowDirtySlices[slice] = 0;
                    }
                    continue;
                }

                CameraBufferData camData{};
                camData.viewProjection = faceProj;
                camData.view = faceView;
                camData.position = glm::vec4(light.position, std::max(light.range, 1e-4f));
                camBuf->SetData(&camData, sizeof(camData));

                rt->BeginRendering(cmd, true, true);
                if (!staticOnly)
                {
                    m_DynamicLocalShadowDirtySlices[slice] = 1;
                }

                Ref<BindingSet> staticSet = GetOrCreateLocalShadowBindingSet(staticBindingCache, frameContext, slice, camBuf, false);
                if (staticPSO && staticPSO->GetHandle() && staticSet)
                {
                    m_ShadowBatchBuilder.Clear();

                    if (staticCount > 0)
                    {
                        m_FramePacket.visibilityScratch.resize(staticCount);
                        faceFrustum.IsAABBVisibleBatch(m_FramePacket.staticMeshAABBs.data(), staticCount, m_FramePacket.visibilityScratch.data());

                        for (size_t cIdx = 0; cIdx < staticCount; ++cIdx)
                        {
                            if (!m_FramePacket.visibilityScratch[cIdx])
                                continue;

                            const StaticMeshPacketItem &item = m_FramePacket.staticMeshes[cIdx];
                            if (!item.mesh || !item.castShadow)
                                continue;
                            if (staticOnly && !item.isStatic)
                                continue;
                            if (includeMovableOnly && item.isStatic)
                                continue;

                            const auto &instances = item.mesh->GetMeshInstances();
                            for (size_t idx = 0; idx < instances.size() && idx < item.instanceCount; ++idx)
                            {
                                auto &meshInstance = instances[idx];
                                auto &primitive = meshInstance->GetPrimitive();
                                if (!primitive || !primitive->vertexBuffer || !primitive->indexBuffer)
                                    continue;

                                if (item.instanceCount > 1 && (item.firstObjectIndexOffset + idx) < m_FramePacket.staticSubmeshAABBs.size())
                                {
                                    if (!faceFrustum.IsAABBVisible(m_FramePacket.staticSubmeshAABBs[item.firstObjectIndexOffset + idx]))
                                        continue;
                                }

                                const uint32_t objectIndex = m_FramePacket.staticMeshObjectIndices[item.firstObjectIndexOffset + idx];
                                BatchKey key;
                                key.vertexBuffer = *primitive->vertexBuffer;
                                key.indexBuffer = *primitive->indexBuffer;
                                key.meshBindingSet = staticSet->GetHandle();
                                key.materialBindingSet = nullptr;
                                key.pipeline = staticPSO->GetHandle();

                                m_ShadowBatchBuilder.Submit(key,
                                    *primitive->vertexBuffer, *primitive->indexBuffer,
                                    staticSet, nullptr, staticPSO,
                                    primitive->indexBuffer->GetCount(), objectIndex);
                            }
                        }
                    }

                    for (const TerrainPacketItem &tItem : m_FramePacket.terrains)
                    {
                        if (!tItem.component || !tItem.castShadow)
                            continue;
                        if (staticOnly && !tItem.isStatic)
                            continue;
                        if (includeMovableOnly && tItem.isStatic)
                            continue;

                        auto cacheIt = m_EntityObjectIndexCache.find(tItem.entity);
                        if (cacheIt == m_EntityObjectIndexCache.end() || cacheIt->second.empty())
                            continue;

                        const uint32_t objectIndex = cacheIt->second[0];
                        const uint32_t maxLod = std::min(std::max(1u, tItem.component->lodLevels), kMaxTerrainLods) - 1u;
                        const auto &chunks = tItem.component->chunks;
                        for (size_t idx = 0; idx < chunks.size(); ++idx)
                        {
                            const auto &chunk = chunks[idx];
                            if (!chunk.primitive || !chunk.primitive->vertexBuffer || !chunk.primitive->indexBuffer)
                                continue;

                            const AABB worldBounds = chunk.bounds.Transform(tItem.worldMatrix);
                            if (!faceFrustum.IsAABBVisible(worldBounds))
                                continue;

                            const uint32_t shadowLod = std::min(chunk.activeLod + 1u, maxLod);
                            const Ref<IndexBuffer> &ib = chunk.lodIndexBuffers[shadowLod] ? chunk.lodIndexBuffers[shadowLod] : chunk.primitive->indexBuffer;
                            const uint32_t idxCount = chunk.lodIndexBuffers[shadowLod] ? chunk.lodIndexCounts[shadowLod] : chunk.primitive->indexBuffer->GetCount();

                            BatchKey key;
                            key.vertexBuffer = *chunk.primitive->vertexBuffer;
                            key.indexBuffer = *ib;
                            key.meshBindingSet = staticSet->GetHandle();
                            key.materialBindingSet = nullptr;
                            key.pipeline = staticPSO->GetHandle();

                            m_ShadowBatchBuilder.Submit(key,
                                *chunk.primitive->vertexBuffer, *ib,
                                staticSet, nullptr, staticPSO,
                                idxCount, objectIndex);
                        }
                    }

                    if (!m_ShadowBatchBuilder.IsEmpty())
                    {
                        m_ShadowBatchBuilder.Finalize();
                        const auto &batches = m_ShadowBatchBuilder.GetBatches();

                        std::vector<uint32_t> allObjectIndices;
                        std::vector<uint32_t> batchBaseOffsets;
                        batchBaseOffsets.reserve(batches.size());
                        for (const DrawBatch &batch : batches)
                        {
                            batchBaseOffsets.push_back(static_cast<uint32_t>(allObjectIndices.size()));
                            allObjectIndices.insert(allObjectIndices.end(), batch.objectIndices.begin(), batch.objectIndices.end());
                        }

                        const uint32_t globalBaseOffset = frameContext->instanceIndexAllocator.Allocate(
                            cmd, allObjectIndices.data(), static_cast<uint32_t>(allObjectIndices.size()));

                        nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::GRAPHICS, *staticPSO->GetPipelineLayout());
                        nri.CmdSetPipeline(*cmd, *staticPSO->GetHandle());
                        nri::SetDescriptorSetDesc set0 = { 0, staticSet->GetHandle(), nri::BindPoint::GRAPHICS };
                        nri.CmdSetDescriptorSet(*cmd, set0);

                        for (size_t bIdx = 0; bIdx < batches.size(); ++bIdx)
                        {
                            const DrawBatch &batch = batches[bIdx];
                            if (!batch.vertexBuffer || !batch.indexBuffer)
                                continue;

                            const uint32_t baseOffset = globalBaseOffset + batchBaseOffsets[bIdx];
                            nri::VertexBufferDesc vbDesc = {};
                            vbDesc.buffer = batch.vertexBuffer;
                            vbDesc.offset = 0;
                            vbDesc.stride = batch.vertexStride ? batch.vertexStride : static_cast<uint32_t>(sizeof(VertexMeshStatic));
                            nri.CmdSetVertexBuffers(*cmd, 0, &vbDesc, 1);
                            nri.CmdSetIndexBuffer(*cmd, *batch.indexBuffer, 0, nri::IndexType::UINT32);

                            nri::SetRootConstantsDesc rootConstDesc = {};
                            rootConstDesc.rootConstantIndex = 0;
                            rootConstDesc.data = &baseOffset;
                            rootConstDesc.size = sizeof(baseOffset);
                            rootConstDesc.offset = 0;
                            rootConstDesc.bindPoint = nri::BindPoint::GRAPHICS;
                            nri.CmdSetRootConstants(*cmd, rootConstDesc);

                            nri::DrawIndexedDesc drawDesc = {};
                            drawDesc.indexNum = batch.indexCount;
                            drawDesc.instanceNum = batch.GetInstanceCount();
                            nri.CmdDrawIndexed(*cmd, drawDesc);
                            Renderer::Stats.shadowDrawCallCount++;
                        }
                    }
                }

                if (skelCount > 0 && animPSO && animPSO->GetHandle())
                {
                    Ref<BindingSet> animSet = GetOrCreateLocalShadowBindingSet(animBindingCache, frameContext, slice, camBuf, true);
                    if (animSet && animSet->GetHandle())
                    {
                        m_FramePacket.visibilityScratch.resize(skelCount);
                        faceFrustum.IsAABBVisibleBatch(m_FramePacket.skeletalMeshAABBs.data(), skelCount, m_FramePacket.visibilityScratch.data());

                        nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::GRAPHICS, *animPSO->GetPipelineLayout());
                        nri.CmdSetPipeline(*cmd, *animPSO->GetHandle());
                        nri::SetDescriptorSetDesc set0 = { 0, animSet->GetHandle(), nri::BindPoint::GRAPHICS };
                        nri.CmdSetDescriptorSet(*cmd, set0);

                        for (size_t cIdx = 0; cIdx < skelCount; ++cIdx)
                        {
                            if (!m_FramePacket.visibilityScratch[cIdx])
                                continue;

                            const SkeletalMeshPacketItem &item = m_FramePacket.skeletalMeshes[cIdx];
                            if (!item.mesh || !item.component || !item.castShadow)
                                continue;
                            if (staticOnly && !item.isStatic)
                                continue;
                            if (includeMovableOnly && item.isStatic)
                                continue;

                            auto cacheIt = m_EntityObjectIndexCache.find(item.entity);
                            if (cacheIt == m_EntityObjectIndexCache.end())
                                continue;

                            const auto &instances = item.mesh->GetMeshInstances();
                            for (size_t idx = 0; idx < instances.size() && idx < cacheIt->second.size(); ++idx)
                            {
                                auto &primitive = instances[idx]->GetPrimitive();
                                if (!primitive || !primitive->vertexBuffer || !primitive->indexBuffer)
                                    continue;

                                nri::VertexBufferDesc vbDesc = {};
                                vbDesc.buffer = primitive->vertexBuffer->GetHandle();
                                vbDesc.offset = 0;
                                vbDesc.stride = static_cast<uint32_t>(sizeof(VertexMeshAnim));
                                nri.CmdSetVertexBuffers(*cmd, 0, &vbDesc, 1);
                                nri.CmdSetIndexBuffer(*cmd, *primitive->indexBuffer->GetHandle(), 0, nri::IndexType::UINT32);

                                uint32_t objectIndex = cacheIt->second[idx];
                                nri::SetRootConstantsDesc rootConstDesc = {};
                                rootConstDesc.rootConstantIndex = 0;
                                rootConstDesc.data = &objectIndex;
                                rootConstDesc.size = sizeof(objectIndex);
                                rootConstDesc.offset = 0;
                                rootConstDesc.bindPoint = nri::BindPoint::GRAPHICS;
                                nri.CmdSetRootConstants(*cmd, rootConstDesc);

                                nri::DrawIndexedDesc drawDesc = {};
                                drawDesc.indexNum = primitive->indexBuffer->GetCount();
                                drawDesc.instanceNum = 1;
                                nri.CmdDrawIndexed(*cmd, drawDesc);
                                Renderer::Stats.shadowDrawCallCount++;
                            }
                        }
                    }
                }

                rt->EndRendering(cmd);
            }
        }
    }

    void SceneRenderer::LocalLightShadowPass(nri::CommandBuffer *cmd, FrameContext *frameContext)
    {
        IGN_PROFILE_FUNCTION();

        m_GIGPUData.bakePointShadowCubeArrayIndex = -1;
        m_GIGPUData.dynamicPointShadowCubeArrayIndex = -1;

        if (!cmd || !frameContext || m_FramePacket.localShadowLights.empty())
        {
            return;
        }

        EnsureLocalShadowResources();
        if (!m_StaticLocalShadowCubeArray || !m_DynamicLocalShadowCubeArray)
        {
            return;
        }

        if (!m_StaticLocalShadowInitialized)
        {
            for (auto &rt : m_StaticLocalShadowFaceRTs)
            {
                if (rt)
                {
                    rt->BeginRendering(cmd, true, true);
                    rt->EndRendering(cmd);
                }
            }
            m_StaticLocalShadowInitialized = true;
        }
        if (!m_DynamicLocalShadowInitialized)
        {
            for (auto &rt : m_DynamicLocalShadowFaceRTs)
            {
                if (rt)
                {
                    rt->BeginRendering(cmd, true, true);
                    rt->EndRendering(cmd);
                }
            }
            m_DynamicLocalShadowInitialized = true;
            m_DynamicLocalShadowDirtySlices.fill(0);
        }

        auto aabbIntersects = [](const AABB &a, const AABB &b) -> bool
        {
            return a.min.x <= b.max.x && a.max.x >= b.min.x
                && a.min.y <= b.max.y && a.max.y >= b.min.y
                && a.min.z <= b.max.z && a.max.z >= b.min.z;
        };

        auto hasMovableInLightBounds = [&](const LocalShadowLightItem &light) -> bool
        {
            const float range = std::max(light.range, 0.5f);
            const AABB lightAABB = AABB::FromMinMax(light.position - glm::vec3(range), light.position + glm::vec3(range));

            for (size_t i = 0; i < m_FramePacket.staticMeshes.size(); ++i)
            {
                const auto &item = m_FramePacket.staticMeshes[i];
                if (item.castShadow && !item.isStatic && aabbIntersects(m_FramePacket.staticMeshAABBs[i], lightAABB))
                    return true;
            }
            for (size_t i = 0; i < m_FramePacket.skeletalMeshes.size(); ++i)
            {
                const auto &item = m_FramePacket.skeletalMeshes[i];
                if (item.castShadow && !item.isStatic && aabbIntersects(m_FramePacket.skeletalMeshAABBs[i], lightAABB))
                    return true;
            }
            for (const auto &item : m_FramePacket.terrains)
            {
                if (item.castShadow && !item.isStatic)
                    return true;
            }
            return false;
        };

        std::vector<LocalShadowLightItem> staticBakedLights;
        std::vector<LocalShadowLightItem> unbakedDynamicLights;
        std::vector<LocalShadowLightItem> movableOverlayLights;
        std::vector<LocalShadowLightItem> idleBakedLights;
        staticBakedLights.reserve(m_FramePacket.localShadowLights.size());
        unbakedDynamicLights.reserve(m_FramePacket.localShadowLights.size());
        movableOverlayLights.reserve(m_FramePacket.localShadowLights.size());
        idleBakedLights.reserve(m_FramePacket.localShadowLights.size());

        for (const LocalShadowLightItem &light : m_FramePacket.localShadowLights)
        {
            if (light.bakeStaticShadow)
            {
                staticBakedLights.push_back(light);
                if (hasMovableInLightBounds(light))
                {
                    movableOverlayLights.push_back(light);
                }
                else
                {
                    idleBakedLights.push_back(light);
                }
            }
            else
            {
                unbakedDynamicLights.push_back(light);
            }
        }

        // Compute deterministic content hash for static local shadows (static casters + shadow lights)
        uint64_t staticHash = 14695981039346656037ull;
        auto mixBytes = [&staticHash](const void *data, size_t size)
        {
            const auto *bytes = static_cast<const uint8_t *>(data);
            for (size_t i = 0; i < size; ++i)
            {
                staticHash ^= bytes[i];
                staticHash *= 1099511628211ull;
            }
        };

        for (const LocalShadowLightItem &l : m_FramePacket.localShadowLights)
        {
            mixBytes(&l.slot, sizeof(l.slot));
            mixBytes(&l.position, sizeof(l.position));
            mixBytes(&l.range, sizeof(l.range));
            mixBytes(&l.isSpot, sizeof(l.isSpot));
            mixBytes(&l.bakeStaticShadow, sizeof(l.bakeStaticShadow));
        }
        for (const auto &item : m_FramePacket.staticMeshes)
        {
            if (!item.castShadow || !item.isStatic) continue;
            mixBytes(&item.objectID, sizeof(item.objectID));
            mixBytes(&item.worldMatrix, sizeof(item.worldMatrix));
            const void *meshPtr = item.mesh;
            mixBytes(&meshPtr, sizeof(meshPtr));
        }
        for (const auto &item : m_FramePacket.terrains)
        {
            if (!item.castShadow || !item.isStatic) continue;
            mixBytes(&item.objectID, sizeof(item.objectID));
            mixBytes(&item.worldMatrix, sizeof(item.worldMatrix));
        }

        const bool needStaticRebuild = !staticBakedLights.empty() && (!m_StaticLocalShadowValid || staticHash != m_StaticLocalShadowHash);
        const bool needDynamicRender = !unbakedDynamicLights.empty() || !movableOverlayLights.empty();

        Ref<GraphicsPipeline> staticPSO = GetOrCreateLocalShadowPSO(false);
        Ref<GraphicsPipeline> animPSO = GetOrCreateLocalShadowPSO(true);

        if (needStaticRebuild)
        {
            // Clear slices belonging to non-baked lights so min(static, dynamic) never applies stale static data
            for (const LocalShadowLightItem &unbaked : unbakedDynamicLights)
            {
                if (unbaked.slot < kMaxLocalShadowLights)
                {
                    for (uint32_t face = 0; face < 6; ++face)
                    {
                        RenderTarget *rt = m_StaticLocalShadowFaceRTs[unbaked.slot * 6u + face].get();
                        if (rt)
                        {
                            rt->BeginRendering(cmd, true, true);
                            rt->EndRendering(cmd);
                        }
                    }
                }
            }

            RenderLocalShadowPassCube(cmd, frameContext, staticBakedLights, true, false,
                m_StaticLocalShadowFaceRTs, m_StaticLocalShadowFaceCameraBuffers,
                m_StaticLocalShadowStaticBindingSets, m_StaticLocalShadowAnimBindingSets,
                staticPSO, animPSO);

            m_StaticLocalShadowHash = staticHash;
            m_StaticLocalShadowValid = true;
        }
        else if (staticBakedLights.empty())
        {
            m_StaticLocalShadowValid = false;
            m_StaticLocalShadowHash = 0;
        }

        if (needDynamicRender)
        {
            // Clear only previously dirty dynamic slices belonging to now-idle baked lights
            for (const LocalShadowLightItem &baked : idleBakedLights)
            {
                if (baked.slot < kMaxLocalShadowLights)
                {
                    for (uint32_t face = 0; face < 6; ++face)
                    {
                        const uint32_t slice = baked.slot * 6u + face;
                        if (!m_DynamicLocalShadowDirtySlices[slice])
                            continue;

                        RenderTarget *rt = m_DynamicLocalShadowFaceRTs[slice].get();
                        if (rt)
                        {
                            rt->BeginRendering(cmd, true, true);
                            rt->EndRendering(cmd);
                        }
                        m_DynamicLocalShadowDirtySlices[slice] = 0;
                    }
                }
            }

            auto &dynCamCBs = m_DynamicLocalShadowFaceCameraBuffers[frameContext->frameIndexInFlight % 3u];
            if (!unbakedDynamicLights.empty())
            {
                RenderLocalShadowPassCube(cmd, frameContext, unbakedDynamicLights, false, false,
                    m_DynamicLocalShadowFaceRTs, dynCamCBs,
                    m_DynamicLocalShadowStaticBindingSets, m_DynamicLocalShadowAnimBindingSets,
                    staticPSO, animPSO);
            }

            if (!movableOverlayLights.empty())
            {
                RenderLocalShadowPassCube(cmd, frameContext, movableOverlayLights, false, true,
                    m_DynamicLocalShadowFaceRTs, dynCamCBs,
                    m_DynamicLocalShadowStaticBindingSets, m_DynamicLocalShadowAnimBindingSets,
                    staticPSO, animPSO);
            }

            m_HasDynamicLocalShadows = true;
        }
        else
        {
            m_HasDynamicLocalShadows = false;
        }

        if (!staticBakedLights.empty() && m_StaticLocalShadowValid && m_StaticLocalShadowCubeArray->GetBindlessIndex() != UINT32_MAX)
        {
            m_GIGPUData.bakePointShadowCubeArrayIndex = static_cast<int32_t>(m_StaticLocalShadowCubeArray->GetBindlessIndex());
        }
        if (m_HasDynamicLocalShadows && m_DynamicLocalShadowCubeArray->GetBindlessIndex() != UINT32_MAX)
        {
            m_GIGPUData.dynamicPointShadowCubeArrayIndex = static_cast<int32_t>(m_DynamicLocalShadowCubeArray->GetBindlessIndex());
        }
    }

    Ref<GraphicsPipeline> SceneRenderer::GetOrCreateDepthPrepassPSO(
        std::unordered_map<FramebufferKey, Ref<GraphicsPipeline>, FramebufferKeyHash> &cache,
        RenderTarget *framebuffer, nri::CullMode cullMode, const char *vertexShaderPath, const char *pixelShaderPath, EBindingLayout meshLayout)
    {
        if (!framebuffer)
            return nullptr;

        const FramebufferKey key = MakeFramebufferKey(framebuffer, nri::FillMode::SOLID, cullMode);
        if (auto it = cache.find(key); it != cache.end())
            return it->second;

        GraphicsPipelineParams params;
        params.enableBlend = false;
        params.enableDepthTest = framebuffer->HasDepthAttachment();
        params.enableDepthWrite = framebuffer->HasDepthAttachment();
        params.enableDepthStencil = false;
        params.depthFunc = nri::CompareOp::LESS;
        params.fillMode = nri::FillMode::SOLID;
        params.cullMode = cullMode;

        Ref<Shader> vertexShader = Shader::Create(vertexShaderPath, UMBRA_SHADER_TYPE_VERTEX, false);
        Ref<Shader> pixelShader = Shader::Create(pixelShaderPath, UMBRA_SHADER_TYPE_PIXEL, false);

        Ref<GraphicsPipeline> pipeline = GraphicsPipeline::Create("GI Depth Normal Prepass");
        pipeline->SetShaders({ vertexShader, pixelShader })
            .AddBindingLayout(Renderer::GetBindingLayout(meshLayout))
            .AddBindingLayout(Renderer::GetBindingLayout(EBindingLayout::MATERIAL))
            .AddBindingLayout(BindlessSystem::GetBindingLayout())
            .Build(framebuffer, params);

        cache.emplace(key, pipeline);
        return pipeline;
    }

    Ref<GraphicsPipeline> SceneRenderer::GetStaticDepthPrepassPSO(RenderTarget *framebuffer, nri::CullMode cullMode, bool masked)
    {
        auto &cache = masked ? m_StaticMaskedDepthPrepassPSOCache : m_StaticDepthPrepassPSOCache;
        const char *ps = masked ? "resources/shaders/depth_prepass.pixel.hlsl" : "resources/shaders/depth_prepass_opaque.pixel.hlsl";
        return GetOrCreateDepthPrepassPSO(cache, framebuffer, cullMode,
            "resources/shaders/depth_prepass.vertex.hlsl", ps, EBindingLayout::MESH_STATIC);
    }

    Ref<GraphicsPipeline> SceneRenderer::GetAnimatedDepthPrepassPSO(RenderTarget *framebuffer, nri::CullMode cullMode, bool masked)
    {
        auto &cache = masked ? m_AnimatedMaskedDepthPrepassPSOCache : m_AnimatedDepthPrepassPSOCache;
        const char *ps = masked ? "resources/shaders/depth_prepass.pixel.hlsl" : "resources/shaders/depth_prepass_opaque.pixel.hlsl";
        return GetOrCreateDepthPrepassPSO(cache, framebuffer, cullMode,
            "resources/shaders/depth_prepass_anim.vertex.hlsl", ps, EBindingLayout::MESH_ANIM);
    }

    bool SceneRenderer::IsEntitySelected(entt::entity e) const
    {
        if (!m_Scene || !m_Scene->registry || !m_Scene->registry->valid(e))
            return false;
        const auto *id = m_Scene->registry->try_get<IDComponent>(e);
        if (!id)
            return false;
        const uint32_t objectID = static_cast<uint32_t>(static_cast<uint64_t>(id->uuid));
        return std::ranges::find(m_SelectedEntities, objectID) != m_SelectedEntities.end();
    }

    bool SceneRenderer::HasSelectedGIEntity() const
    {
        if (!m_Scene || !m_Scene->registry)
            return false;
        for (entt::entity e : m_Scene->registry->view<IDComponent>())
        {
            if (IsEntitySelected(e) && (m_Scene->registry->all_of<IrradianceVolumeComponent>(e)
                || m_Scene->registry->all_of<ReflectionProbeComponent>(e)))
                return true;
        }
        return false;
    }

    void SceneRenderer::DepthPrepass(nri::CommandBuffer *cmd, ICamera *camera, FrameContext *frameContext, RenderTarget *depthPrepassFB)
    {
        if (!cmd || !camera || !frameContext || !depthPrepassFB || !m_Scene || !m_Scene->registry)
            return;

        IGN_PROFILE_SCOPE("SceneRenderer::DepthPrepass");
        Frustum frustum(camera);
        std::unordered_set<Material *> uploadedMaterials;
        m_DepthPrepassBatchBuilder.Clear();

        if (m_RuntimeMaterial)
        {
            RetainAssetForCurrentCommandBuffer(m_RuntimeMaterial);
            m_RuntimeMaterial->UpdateBindingSet(GetEnvironmentMapColorTexture(), GetCascadedShadowMapDepthTexture());
        }

        if (!m_FramePacket.staticMeshes.empty())
        {
            m_FramePacket.visibilityScratch.resize(m_FramePacket.staticMeshes.size());
            frustum.IsAABBVisibleBatch(m_FramePacket.staticMeshAABBs.data(), m_FramePacket.staticMeshes.size(),
                m_FramePacket.visibilityScratch.data());

            for (size_t cIdx = 0; cIdx < m_FramePacket.staticMeshes.size(); ++cIdx)
            {
                if (!m_FramePacket.visibilityScratch[cIdx])
                    continue;
                const StaticMeshPacketItem &item = m_FramePacket.staticMeshes[cIdx];
                if (!item.mesh || !item.component)
                    continue;

                const auto &instances = item.mesh->GetMeshInstances();
                for (size_t idx = 0; idx < instances.size() && idx < item.instanceCount; ++idx)
                {
                    auto &meshInstance = instances[idx];
                    auto &primitive = meshInstance->GetPrimitive();
                    if (!primitive || !primitive->vertexBuffer || !primitive->indexBuffer)
                        continue;

                    if (item.instanceCount > 1 && (item.firstObjectIndexOffset + idx) < m_FramePacket.staticSubmeshAABBs.size())
                    {
                        if (!frustum.IsAABBVisible(m_FramePacket.staticSubmeshAABBs[item.firstObjectIndexOffset + idx]))
                            continue;
                    }

                    const AssetHandle matHandle = item.component->ResolveMaterialHandle(idx, meshInstance->GetMaterialAssetHandle());
                    Ref<Material> material = ResolveMeshMaterial(matHandle);
                    if (material && material->GetType() == MaterialType::Transparent)
                        continue;
                    if (material)
                    {
                        if (uploadedMaterials.insert(material.get()).second)
                            material->UploadToGpu(cmd);
                    }
                    else if (m_RuntimeMaterial)
                    {
                        if (uploadedMaterials.insert(m_RuntimeMaterial.get()).second)
                            m_RuntimeMaterial->UploadToGpu(cmd);
                    }

                    Ref<BindingSet> materialSet = material && material->GetBindingSet()
                        ? material->GetBindingSet() : (m_RuntimeMaterial ? m_RuntimeMaterial->GetBindingSet() : nullptr);
                    if (!materialSet || item.firstObjectIndexOffset + idx >= m_FramePacket.staticMeshObjectIndices.size())
                        continue;

                    const nri::CullMode cullMode = material ? material->GetCullMode() : nri::CullMode::FRONT;
                    const bool masked = material && material->GetType() == MaterialType::Masked;
                    const Ref<GraphicsPipeline> staticPSO = GetStaticDepthPrepassPSO(depthPrepassFB, cullMode, masked);
                    if (!staticPSO || !staticPSO->GetHandle())
                        continue;

                    const uint32_t objectIndex = m_FramePacket.staticMeshObjectIndices[item.firstObjectIndexOffset + idx];
                    BatchKey key;
                    key.vertexBuffer = primitive->vertexBuffer->GetHandle();
                    key.indexBuffer = primitive->indexBuffer->GetHandle();
                    key.meshBindingSet = frameContext->staticMeshBindingSet->GetHandle();
                    key.materialBindingSet = materialSet->GetHandle();
                    key.pipeline = staticPSO->GetHandle();
                    m_DepthPrepassBatchBuilder.Submit(key, *primitive->vertexBuffer, *primitive->indexBuffer,
                        frameContext->staticMeshBindingSet, materialSet, staticPSO,
                        primitive->indexBuffer->GetCount(), objectIndex, sizeof(VertexMeshStatic));
                }
            }
        }

        if (!m_FramePacket.terrains.empty())
        {
            const Ref<GraphicsPipeline> terrainPSO = GetStaticDepthPrepassPSO(depthPrepassFB, nri::CullMode::FRONT);
            if (terrainPSO && terrainPSO->GetHandle())
            {
                for (const TerrainPacketItem &tItem : m_FramePacket.terrains)
                {
                    if (!tItem.component)
                        continue;
                    auto cacheIt = m_EntityObjectIndexCache.find(tItem.entity);
                    if (cacheIt == m_EntityObjectIndexCache.end() || cacheIt->second.empty())
                        continue;

                    Material *material = tItem.material;
                    if (material && uploadedMaterials.insert(material).second)
                        material->UploadToGpu(cmd);
                    if (material && !material->UpdateBindingSet(GetEnvironmentMapColorTexture(), GetCascadedShadowMapDepthTexture()))
                        continue;

                    const Ref<BindingSet> materialSet = (material && material->GetBindingSet())
                        ? material->GetBindingSet() : (m_RuntimeMaterial ? m_RuntimeMaterial->GetBindingSet() : nullptr);
                    if (!materialSet)
                        continue;

                    const bool terrainMasked = material && material->GetType() == MaterialType::Masked;
                    const Ref<GraphicsPipeline> chunkPSO = terrainMasked
                        ? GetStaticDepthPrepassPSO(depthPrepassFB, nri::CullMode::FRONT, true)
                        : terrainPSO;
                    if (!chunkPSO || !chunkPSO->GetHandle())
                        continue;

                    const uint32_t objectIndex = cacheIt->second[0];
                    const auto &chunks = tItem.component->chunks;
                    for (size_t idx = 0; idx < chunks.size(); ++idx)
                    {
                        const auto &chunk = chunks[idx];
                        if (!chunk.primitive || !chunk.primitive->vertexBuffer || !chunk.primitive->indexBuffer)
                            continue;

                        if (TerrainCulling::TestChunkVisibility(
                                chunk, tItem.worldMatrix, frustum, camera->position,
                                tItem.component->maxVisibleDistance,
                                tItem.component->enableFrustumCulling,
                                tItem.component->enableHorizonCulling,
                                false) != TerrainCullResult::Visible)
                        {
                            continue;
                        }

                        const uint32_t lod = TerrainRenderer::SelectChunkLOD(
                            chunk, tItem.worldMatrix, camera->position,
                            static_cast<float>(m_FramePacket.viewportHeight),
                            glm::radians(camera->fov),
                            tItem.component->lodMaxPixelError,
                            tItem.component->lodBias,
                            tItem.component->lodLevels,
                            chunk.activeLod);
                        const Ref<IndexBuffer> &ib = chunk.lodIndexBuffers[lod] ? chunk.lodIndexBuffers[lod] : chunk.primitive->indexBuffer;
                        const uint32_t idxCount = chunk.lodIndexBuffers[lod] ? chunk.lodIndexCounts[lod] : chunk.primitive->indexBuffer->GetCount();

                        BatchKey key;
                        key.vertexBuffer = chunk.primitive->vertexBuffer->GetHandle();
                        key.indexBuffer = ib->GetHandle();
                        key.meshBindingSet = frameContext->staticMeshBindingSet->GetHandle();
                        key.materialBindingSet = materialSet->GetHandle();
                        key.pipeline = chunkPSO->GetHandle();
                        m_DepthPrepassBatchBuilder.Submit(key, *chunk.primitive->vertexBuffer, *ib,
                            frameContext->staticMeshBindingSet, materialSet, chunkPSO,
                            idxCount, objectIndex, sizeof(VertexMeshStatic));
                    }
                }
            }
        }

        bool prepassCleared = FlushBatches(m_DepthPrepassBatchBuilder, cmd, frameContext, depthPrepassFB, true, true);

        if (!m_FramePacket.skeletalMeshes.empty())
        {
            struct SkelPrepassDraw
            {
                Ref<GraphicsPipeline> pso;
                Ref<BindingSet> materialSet;
                nri::Buffer *vb = nullptr;
                nri::Buffer *ib = nullptr;
                uint32_t indexCount = 0;
                uint32_t objectIndex = 0;
            };
            std::vector<SkelPrepassDraw> skelDraws;

            m_FramePacket.visibilityScratch.resize(m_FramePacket.skeletalMeshes.size());
            frustum.IsAABBVisibleBatch(m_FramePacket.skeletalMeshAABBs.data(), m_FramePacket.skeletalMeshes.size(),
                m_FramePacket.visibilityScratch.data());

            for (size_t cIdx = 0; cIdx < m_FramePacket.skeletalMeshes.size(); ++cIdx)
            {
                if (!m_FramePacket.visibilityScratch[cIdx])
                    continue;
                const SkeletalMeshPacketItem &item = m_FramePacket.skeletalMeshes[cIdx];
                if (!item.mesh || !item.component)
                    continue;
                Ref<SkeletalMesh> mesh = ResolveAsset<SkeletalMesh>(item.component->handle);
                if (!mesh)
                    continue;

                const auto objectIt = m_EntityObjectIndexCache.find(item.entity);
                if (objectIt == m_EntityObjectIndexCache.end())
                    continue;

                const auto &instances = mesh->GetMeshInstances();
                // SkeletalMeshPacketItem has one cached object index per mesh instance;
                // unlike static packets it does not carry a separate instanceCount.
                for (size_t idx = 0; idx < instances.size() && idx < objectIt->second.size(); ++idx)
                {
                    auto &primitive = instances[idx]->GetPrimitive();
                    if (!primitive || !primitive->vertexBuffer || !primitive->indexBuffer)
                        continue;

                    const AssetHandle matHandle = item.component->ResolveMaterialHandle(idx, instances[idx]->GetMaterialAssetHandle());
                    Ref<Material> material = ResolveMeshMaterial(matHandle);
                    if (material && material->GetType() == MaterialType::Transparent)
                        continue;
                    if (material)
                    {
                        if (uploadedMaterials.insert(material.get()).second)
                            material->UploadToGpu(cmd);
                    }
                    else if (m_RuntimeMaterial)
                    {
                        if (uploadedMaterials.insert(m_RuntimeMaterial.get()).second)
                            m_RuntimeMaterial->UploadToGpu(cmd);
                    }
                    Ref<BindingSet> materialSet = material && material->GetBindingSet()
                        ? material->GetBindingSet() : (m_RuntimeMaterial ? m_RuntimeMaterial->GetBindingSet() : nullptr);
                    if (!materialSet)
                        continue;

                    const nri::CullMode cullMode = material ? material->GetCullMode() : nri::CullMode::FRONT;
                    const bool masked = material && material->GetType() == MaterialType::Masked;
                    const Ref<GraphicsPipeline> animatedPSO = GetAnimatedDepthPrepassPSO(depthPrepassFB, cullMode, masked);
                    if (!animatedPSO || !animatedPSO->GetHandle())
                        continue;

                    SkelPrepassDraw drawCall;
                    drawCall.pso = animatedPSO;
                    drawCall.materialSet = materialSet;
                    drawCall.vb = primitive->vertexBuffer->GetHandle();
                    drawCall.ib = primitive->indexBuffer->GetHandle();
                    drawCall.indexCount = primitive->indexBuffer->GetCount();
                    drawCall.objectIndex = objectIt->second[idx];
                    skelDraws.push_back(std::move(drawCall));
                }
            }

            if (!skelDraws.empty())
            {
                const bool startedRendering = !depthPrepassFB->IsRendering();
                if (startedRendering)
                {
                    depthPrepassFB->BeginRendering(cmd, !prepassCleared, !prepassCleared);
                    prepassCleared = true;
                }

                const auto &nri = DeviceManager::GetInstance()->GetCoreInterface();
                for (const SkelPrepassDraw &dc : skelDraws)
                {
                    nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::GRAPHICS, *dc.pso->GetPipelineLayout());
                    nri.CmdSetPipeline(*cmd, *dc.pso->GetHandle());
                    nri::SetDescriptorSetDesc set0 = { 0, frameContext->animatedBindingSet->GetHandle(), nri::BindPoint::GRAPHICS };
                    nri::SetDescriptorSetDesc set1 = { 1, dc.materialSet->GetHandle(), nri::BindPoint::GRAPHICS };
                    nri::SetDescriptorSetDesc set2 = { 2, BindlessSystem::GetDescriptorSet(), nri::BindPoint::GRAPHICS };
                    nri.CmdSetDescriptorSet(*cmd, set0);
                    nri.CmdSetDescriptorSet(*cmd, set1);
                    nri.CmdSetDescriptorSet(*cmd, set2);

                    nri::VertexBufferDesc vbDesc = {};
                    vbDesc.buffer = dc.vb;
                    vbDesc.stride = sizeof(VertexMeshAnim);
                    nri.CmdSetVertexBuffers(*cmd, 0, &vbDesc, 1);
                    nri.CmdSetIndexBuffer(*cmd, *dc.ib, 0, nri::IndexType::UINT32);

                    nri::SetRootConstantsDesc root = {};
                    root.rootConstantIndex = 0;
                    root.data = &dc.objectIndex;
                    root.size = sizeof(dc.objectIndex);
                    root.bindPoint = nri::BindPoint::GRAPHICS;
                    nri.CmdSetRootConstants(*cmd, root);

                    nri::DrawIndexedDesc draw = {};
                    draw.indexNum = dc.indexCount;
                    draw.instanceNum = 1;
                    nri.CmdDrawIndexed(*cmd, draw);
                }

                if (startedRendering)
                    depthPrepassFB->EndRendering(cmd);
            }
        }

        if (!prepassCleared)
        {
            depthPrepassFB->BeginRendering(cmd, true, true);
            depthPrepassFB->EndRendering(cmd);
        }
    }

    void SceneRenderer::ColorPass(nri::CommandBuffer *cmd, ICamera *camera, FrameContext *frameContext, RenderTarget *framebuffer, RenderTarget *selectionFramebuffer, bool drawDebug, bool has2D, bool drawSky, bool &sceneColorCleared, bool &sceneDepthCleared)
    {
        IGN_PROFILE_FUNCTION();

        Frustum frustum(camera);

        std::unordered_set<Material *> uploadedMaterialsThisPass;

        if (m_RuntimeMaterial)
        {
            RetainAssetForCurrentCommandBuffer(m_RuntimeMaterial);
            m_RuntimeMaterial->UpdateBindingSet(GetEnvironmentMapColorTexture(), GetCascadedShadowMapDepthTexture());
        }

        // Static
        auto staticPSO = GetStaticPSO(framebuffer, sceneRenderSettings.fillMode);
        auto staticTransparentPSO = GetStaticTransparentPSO(framebuffer, sceneRenderSettings.fillMode);

        // Animated
        auto animatedPSO = GetAnimatedPSO(framebuffer, sceneRenderSettings.fillMode);
        auto animatedTransparentPSO = GetAnimatedTransparentPSO(framebuffer, sceneRenderSettings.fillMode);

        std::vector<TransparentDrawCall> transparentDrawCalls;

        // Static Meshes — collected from pre-extracted FramePacket into the batch builder for instanced dispatch
        {
            IGN_PROFILE_SCOPE("SceneRenderer::StaticMeshColor::BatchCollect");

            m_OpaqueBatchBuilder.Clear();

            const size_t staticCount = m_FramePacket.staticMeshes.size();
            if (staticCount > 0)
            {
                m_FramePacket.visibilityScratch.resize(staticCount);
                frustum.IsAABBVisibleBatch(m_FramePacket.staticMeshAABBs.data(), staticCount, m_FramePacket.visibilityScratch.data());

                for (size_t cIdx = 0; cIdx < staticCount; ++cIdx)
                {
                    if (!m_FramePacket.visibilityScratch[cIdx])
                        continue;

                    const StaticMeshPacketItem &item = m_FramePacket.staticMeshes[cIdx];
                    if (!item.mesh || !item.component)
                        continue;

                    m_FramePacket.stats.visibleStaticMeshes++;

                    // For each sub-mesh primitive, look up the pre-allocated object index and submit to batch builder
                    const auto &instances = item.mesh->GetMeshInstances();
                    for (size_t idx = 0; idx < instances.size() && idx < item.instanceCount; ++idx)
                    {
                        auto &meshInstance = instances[idx];
                        auto &primitive = meshInstance->GetPrimitive();
                        if (!primitive || !primitive->vertexBuffer || !primitive->indexBuffer)
                            continue;

                        const AABB *subAABBPtr = ((item.firstObjectIndexOffset + idx) < m_FramePacket.staticSubmeshAABBs.size())
                            ? &m_FramePacket.staticSubmeshAABBs[item.firstObjectIndexOffset + idx]
                            : nullptr;
                        if (item.instanceCount > 1 && subAABBPtr && !frustum.IsAABBVisible(*subAABBPtr))
                            continue;

                        const uint32_t objectIndex = m_FramePacket.staticMeshObjectIndices[item.firstObjectIndexOffset + idx];

                        const AssetHandle matHandle = item.component->ResolveMaterialHandle(idx, meshInstance->GetMaterialAssetHandle());
                    Ref<Material> material = ResolveMeshMaterial(matHandle);
                        if (material)
                        {
                            if (uploadedMaterialsThisPass.insert(material.get()).second)
                                material->UploadToGpu(cmd);
                        }
                        else if (m_RuntimeMaterial)
                        {
                            if (uploadedMaterialsThisPass.insert(m_RuntimeMaterial.get()).second)
                                m_RuntimeMaterial->UploadToGpu(cmd);
                        }

                        const Ref<BindingSet> materialBindingSet = (material && material->GetBindingSet())
                            ? material->GetBindingSet()
                            : (m_RuntimeMaterial ? m_RuntimeMaterial->GetBindingSet() : nullptr);

                        if (!materialBindingSet)
                            continue;

                        MaterialType matType = material ? material->GetType() : (m_RuntimeMaterial ? m_RuntimeMaterial->GetType() : MaterialType::Opaque);
                        nri::CullMode matCullMode = material ? material->GetCullMode() : nri::CullMode::FRONT;

                        if (matType == MaterialType::Transparent)
                        {
                            TransparentDrawCall dc;
                            dc.meshBindingSet = frameContext->staticMeshBindingSet;
                            dc.materialBindingSet = materialBindingSet;
                            dc.vertexBuffer = primitive->vertexBuffer->GetHandle();
                            dc.indexBuffer = primitive->indexBuffer->GetHandle();
                            dc.indexCount = primitive->indexBuffer->GetCount();
                            dc.pushConstants_ObjectIndex = objectIndex;

                            const AABB worldAABB = subAABBPtr ? *subAABBPtr : meshInstance->localAABB.Transform(item.worldMatrix);
                            glm::vec3 worldCenter = worldAABB.GetCenter();
                            dc.distanceToCamera = glm::dot(worldCenter - camera->position, camera->GetForwardDirection());

                            dc.isSkeletal = false;
                            dc.gpuData.transformation = item.worldMatrix;
                            dc.gpuData.normal = item.normalMatrix;
                            dc.gpuData.objectID = item.objectID;
                            dc.meshInstance = meshInstance;
                            dc.cullMode = matCullMode;
                            transparentDrawCalls.push_back(dc);
                            continue;
                        }

                        const bool masked = (matType == MaterialType::Masked);
                        auto meshPSO = GetStaticPSO(framebuffer, sceneRenderSettings.fillMode, matCullMode, masked);

                        const glm::vec3 subCenter = subAABBPtr ? subAABBPtr->GetCenter() : glm::vec3(item.worldMatrix[3]);
                        const glm::vec3 toCam = subCenter - camera->position;
                        const float distSq = glm::dot(toCam, toCam);

                        BatchKey key;
                        key.vertexBuffer = *primitive->vertexBuffer;
                        key.indexBuffer = *primitive->indexBuffer;
                        key.meshBindingSet = frameContext->staticMeshBindingSet->GetHandle();
                        key.materialBindingSet = materialBindingSet->GetHandle();
                        key.pipeline = meshPSO ? meshPSO->GetHandle() : nullptr;

                        m_OpaqueBatchBuilder.Submit(
                            key, *primitive->vertexBuffer, *primitive->indexBuffer,
                            frameContext->staticMeshBindingSet,
                            materialBindingSet, meshPSO,
                            primitive->indexBuffer->GetCount(), objectIndex, sizeof(VertexMeshStatic), distSq);
                    }
                    Renderer::Stats.staticMeshCount++;
                }
            }

            // Terrain Meshes from FramePacket
            for (const TerrainPacketItem &tItem : m_FramePacket.terrains)
            {
                if (!tItem.component)
                    continue;

                auto cacheIt = m_EntityObjectIndexCache.find(tItem.entity);
                if (cacheIt == m_EntityObjectIndexCache.end())
                    continue;

                Material *material = tItem.material;
                if (material && uploadedMaterialsThisPass.insert(material).second)
                    material->UploadToGpu(cmd);

                if (material && !material->UpdateBindingSet(GetEnvironmentMapColorTexture(), GetCascadedShadowMapDepthTexture()))
                    continue;

                Ref<BindingSet> materialBindingSet = (material && material->GetBindingSet())
                    ? material->GetBindingSet() : nullptr;

                Ref<GraphicsPipeline> terrainPSO = nullptr;
                if (materialBindingSet)
                {
                    const bool terrainMasked = material && material->GetType() == MaterialType::Masked;
                    terrainPSO = terrainMasked
                        ? GetStaticPSO(framebuffer, sceneRenderSettings.fillMode, nri::CullMode::FRONT, true)
                        : staticPSO;
                }
                else
                {
                    auto *tcMut = const_cast<TerrainComponent *>(tItem.component);
                    const Ref<Texture> envTex = GetEnvironmentMapColorTexture();
                    const Ref<Texture> csmTex = GetCascadedShadowMapDepthTexture();
                    nri::Descriptor *defSampler = m_RuntimeMaterial ? m_RuntimeMaterial->sampler : nullptr;
                    if (TerrainMaterialUtils::EnsureTerrainBindingSet(
                            *tcMut,
                            Renderer::GetPipelineLayout(EBindingLayout::MATERIAL),
                            envTex,
                            csmTex,
                            defSampler,
                            csmTex ? csmTex->GetSampler() : nullptr))
                    {
                        materialBindingSet = tcMut->terrainBindingSet;
                        terrainPSO = GetTerrainPSO(framebuffer, sceneRenderSettings.fillMode, nri::CullMode::FRONT);
                    }
                    else if (m_RuntimeMaterial && m_RuntimeMaterial->GetBindingSet())
                    {
                        materialBindingSet = m_RuntimeMaterial->GetBindingSet();
                        terrainPSO = staticPSO;
                    }
                }

                if (!materialBindingSet || !terrainPSO)
                    continue;

                if (cacheIt == m_EntityObjectIndexCache.end() || cacheIt->second.empty())
                    continue;

                const uint32_t objectIndex = cacheIt->second[0];
                auto &chunks = const_cast<TerrainComponent *>(tItem.component)->chunks;
                for (size_t idx = 0; idx < chunks.size(); ++idx)
                {
                    auto &chunk = chunks[idx];
                    if (!chunk.primitive || !chunk.primitive->vertexBuffer || !chunk.primitive->indexBuffer)
                        continue;

                    if (TerrainCulling::TestChunkVisibility(
                            chunk, tItem.worldMatrix, frustum, camera->position,
                            tItem.component->maxVisibleDistance,
                            tItem.component->enableFrustumCulling,
                            tItem.component->enableHorizonCulling,
                            false) != TerrainCullResult::Visible)
                    {
                        m_FramePacket.stats.terrainChunksCulled++;
                        continue;
                    }

                    const uint32_t lod = TerrainRenderer::SelectChunkLOD(
                        chunk, tItem.worldMatrix, camera->position,
                        static_cast<float>(m_FramePacket.viewportHeight),
                        glm::radians(camera->fov),
                        tItem.component->lodMaxPixelError,
                        tItem.component->lodBias,
                        tItem.component->lodLevels,
                        chunk.activeLod);
                    chunk.activeLod = lod;

                    const Ref<IndexBuffer> &ib = chunk.lodIndexBuffers[lod] ? chunk.lodIndexBuffers[lod] : chunk.primitive->indexBuffer;
                    const uint32_t idxCount = chunk.lodIndexBuffers[lod] ? chunk.lodIndexCounts[lod] : chunk.primitive->indexBuffer->GetCount();

                    const AABB worldBounds = chunk.bounds.Transform(tItem.worldMatrix);
                    const glm::vec3 toCam = worldBounds.GetCenter() - camera->position;
                    const float distSq = glm::dot(toCam, toCam);

                    BatchKey key;
                    key.vertexBuffer = *chunk.primitive->vertexBuffer;
                    key.indexBuffer = *ib;
                    key.meshBindingSet = frameContext->staticMeshBindingSet->GetHandle();
                    key.materialBindingSet = materialBindingSet->GetHandle();
                    key.pipeline = terrainPSO ? terrainPSO->GetHandle() : nullptr;

                    m_OpaqueBatchBuilder.Submit(
                        key, *chunk.primitive->vertexBuffer, *ib,
                        frameContext->staticMeshBindingSet,
                        materialBindingSet, terrainPSO,
                        idxCount, objectIndex, sizeof(VertexMeshStatic), distSq);

                    m_FramePacket.stats.terrainChunksDrawn++;
                    m_FramePacket.stats.terrainTrianglesDrawn += idxCount / 3u;
                    if (lod < 5u)
                        m_FramePacket.stats.terrainChunksPerLod[lod]++;
                }
            }

            // Flush all opaque static mesh batches (folds color/depth clear into first BeginRendering)
            if (FlushOpaqueBatches(cmd, frameContext, framebuffer, !sceneColorCleared, !sceneDepthCleared, !m_ColorPassDepthReadOnly))
            {
                sceneColorCleared = true;
                sceneDepthCleared = true;
            }
        }

        if (framebuffer && !sceneColorCleared)
        {
            framebuffer->BeginRendering(cmd, true, !sceneDepthCleared);
            framebuffer->EndRendering(cmd);
            sceneColorCleared = true;
            sceneDepthCleared = true;
        }

        // Skeletal Meshes from FramePacket
        {
            IGN_PROFILE_SCOPE("SceneRenderer::SkeletalMeshColor");

            const size_t skelCount = m_FramePacket.skeletalMeshes.size();
            if (skelCount > 0)
            {
                m_FramePacket.visibilityScratch.resize(skelCount);
                frustum.IsAABBVisibleBatch(m_FramePacket.skeletalMeshAABBs.data(), skelCount, m_FramePacket.visibilityScratch.data());

                const bool startedSkelColorPass = framebuffer && !framebuffer->IsRendering();
                if (startedSkelColorPass)
                    framebuffer->BeginRendering(cmd, false, false);

                for (size_t cIdx = 0; cIdx < skelCount; ++cIdx)
                {
                    if (!m_FramePacket.visibilityScratch[cIdx])
                        continue;

                    const SkeletalMeshPacketItem &item = m_FramePacket.skeletalMeshes[cIdx];
                    if (!item.mesh || !item.component)
                        continue;

                    Ref<SkeletalMesh> skeletalMesh = ResolveAsset<SkeletalMesh>(item.component->handle);
                    if (!skeletalMesh)
                        continue;

                    m_FramePacket.stats.visibleSkeletalMeshes++;

                    DrawMesh(cmd, frameContext, framebuffer, skeletalMesh, item.worldMatrix, item.normalMatrix, item.objectID,
                        item.component->finalBoneTransforms, item.component->cachedInstanceTransforms,
                        camera, animatedPSO, transparentDrawCalls, uploadedMaterialsThisPass, item.entity, "", &item.component->materialOverrides);
                    Renderer::Stats.skeletalMeshCount++;

                    // --- SOCKET SYSTEM: Render attached meshes ---
                    if (skeletalMesh->GetSkeletonHandle() != AssetHandle(0))
                    {
                        Ref<Skeleton> skeleton = ResolveAsset<Skeleton>(skeletalMesh->GetSkeletonHandle());
                        if (skeleton)
                        {
                            for (const auto &[socketName, attachedMeshHandle] : item.component->socketAttachments)
                            {
                                if (attachedMeshHandle == AssetHandle(0))
                                    continue;

                                auto attachedMeshAsset = ResolveAsset<Asset>(attachedMeshHandle);
                                if (!attachedMeshAsset)
                                    continue;

                                glm::mat4 socketWorld = item.component->GetSocketWorldTransform(item.worldMatrix, *skeleton, socketName);
                                glm::mat4 normalMatrix = glm::transpose(glm::inverse(glm::mat3(socketWorld)));

                                if (attachedMeshAsset->GetAssetType() == AssetType::SkeletalMesh)
                                {
                                    auto attachedMesh = attachedMeshAsset->As<SkeletalMesh>();
                                    DrawMesh(cmd, frameContext, framebuffer, attachedMesh, socketWorld, normalMatrix, item.objectID,
                                        item.component->finalBoneTransforms, std::vector<Mesh_GPUData>(),
                                        camera, animatedPSO, transparentDrawCalls, uploadedMaterialsThisPass, item.entity, socketName);
                                }
                                else if (attachedMeshAsset->GetAssetType() == AssetType::StaticMesh)
                                {
                                    auto attachedMesh = attachedMeshAsset->As<StaticMesh>();
                                    DrawMesh(cmd, frameContext, framebuffer, attachedMesh, socketWorld, normalMatrix, item.objectID,
                                        std::vector<glm::mat4>(), std::vector<Mesh_GPUData>(),
                                        camera, staticPSO, transparentDrawCalls, uploadedMaterialsThisPass, item.entity, socketName);
                                }
                            }
                        }
                    }
                }

                if (startedSkelColorPass && framebuffer->IsRendering())
                    framebuffer->EndRendering(cmd);
            }
        }

        // Sky/environment: drawn after opaque geometry so the depth buffer rejects
        // every pixel the scene already covered. The sky shader writes a constant
        // far-plane depth, so it only shades pixels still at the cleared depth.
        if (drawSky && framebuffer && m_WorldEnvironment && m_WorldEnvironment->environment)
        {
            GPUTimer &gpuTimer = m_GPUTimers[GetActiveCommandBufferSlotIndex()];
            const uint32_t skyZone = gpuTimer.BeginZone(cmd, "SkyPass");
            const Ref<GraphicsPipeline> envPSO = GetEnvironmentPSO(framebuffer, sceneRenderSettings.fillMode);
            if (m_WorldEnvironment->environment->Draw(cmd, framebuffer, envPSO,
                frameContext->cameraBuffer, frameContext->sceneBuffer,
                !sceneColorCleared, !sceneDepthCleared))
            {
                sceneColorCleared = true;
                sceneDepthCleared = true;
            }
            gpuTimer.EndZone(cmd, skyZone);
        }

        // Draw debug grid directly into scene framebuffer before transparent meshes
        if (drawDebug)
        {
            int gridPlaneMode = 0;
            if (camera && camera->projectionType == ProjectionType::Orthographic)
            {
                const glm::vec3 fwd = camera->GetForwardDirection();
                if (std::abs(fwd.z) > 0.995f)
                    gridPlaneMode = 1;
                else if (std::abs(fwd.x) > 0.995f)
                    gridPlaneMode = 2;
            }
            const bool use2DGridStyle = (gridPlaneMode == 1);
            DrawDebugGrid(cmd, framebuffer, frameContext, use2DGridStyle ? sceneRenderSettings.worldGrid2D : sceneRenderSettings.worldGrid3D, gridPlaneMode);

            if (sceneRenderSettings.showGIProbes)
            {
                RenderDebugProbes(cmd, framebuffer, frameContext);
            }
        }

        // Transparent sub-pass: sorted back-to-front, alpha blending, no depth write
        if (!transparentDrawCalls.empty())
        {
            IGN_PROFILE_SCOPE("SceneRenderer::TransparentMeshes");

            // Sort back-to-front (farthest first)
            std::ranges::sort(transparentDrawCalls, [](const TransparentDrawCall &a, const TransparentDrawCall &b) {
                if (a.distanceToCamera != b.distanceToCamera)
                    return a.distanceToCamera > b.distanceToCamera;
                return a.pushConstants_ObjectIndex < b.pushConstants_ObjectIndex;
            });

            const bool startedRendering = framebuffer && !framebuffer->IsRendering();
            if (startedRendering)
                framebuffer->BeginRendering(cmd, false, false);

            const auto &nri = DeviceManager::GetInstance()->GetCoreInterface();
            for (const auto &dc : transparentDrawCalls)
            {
                auto pipeline = dc.isSkeletal
                    ? GetAnimatedTransparentPSO(framebuffer, sceneRenderSettings.fillMode, dc.cullMode)
                    : GetStaticTransparentPSO(framebuffer, sceneRenderSettings.fillMode, dc.cullMode);
                if (!pipeline || !pipeline->GetHandle() || !dc.meshBindingSet || !dc.materialBindingSet)
                    continue;

                nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::GRAPHICS, *pipeline->GetPipelineLayout());
                nri.CmdSetPipeline(*cmd, *pipeline->GetHandle());

                nri::SetDescriptorSetDesc set0 = { 0, dc.meshBindingSet->GetHandle(), nri::BindPoint::GRAPHICS };
                nri::SetDescriptorSetDesc set1 = { 1, dc.materialBindingSet->GetHandle(), nri::BindPoint::GRAPHICS };
                nri::SetDescriptorSetDesc set2 = { 2, BindlessSystem::GetDescriptorSet(), nri::BindPoint::GRAPHICS };
                nri.CmdSetDescriptorSet(*cmd, set0);
                nri.CmdSetDescriptorSet(*cmd, set1);
                nri.CmdSetDescriptorSet(*cmd, set2);

                const uint32_t vertexStride = dc.isSkeletal ? static_cast<uint32_t>(sizeof(VertexMeshAnim)) : static_cast<uint32_t>(sizeof(VertexMeshStatic));
                nri::VertexBufferDesc vbDesc = {};
                vbDesc.buffer = dc.vertexBuffer;
                vbDesc.offset = 0;
                vbDesc.stride = vertexStride;
                nri.CmdSetVertexBuffers(*cmd, 0, &vbDesc, 1);
                nri.CmdSetIndexBuffer(*cmd, *dc.indexBuffer, 0, nri::IndexType::UINT32);

                uint32_t rootConstantVal = dc.pushConstants_ObjectIndex;
                if (!dc.isSkeletal)
                {
                    rootConstantVal = frameContext->instanceIndexAllocator.Allocate(cmd, &dc.pushConstants_ObjectIndex, 1);
                }

                nri::SetRootConstantsDesc rootConstDesc = {};
                rootConstDesc.rootConstantIndex = 0;
                rootConstDesc.data = &rootConstantVal;
                rootConstDesc.size = sizeof(uint32_t);
                rootConstDesc.offset = 0;
                rootConstDesc.bindPoint = nri::BindPoint::GRAPHICS;
                nri.CmdSetRootConstants(*cmd, rootConstDesc);

                nri::DrawIndexedDesc drawDesc = {};
                drawDesc.indexNum = dc.indexCount;
                drawDesc.instanceNum = 1;
                nri.CmdDrawIndexed(*cmd, drawDesc);

                Renderer::Stats.drawCallCount++;
                Renderer::Stats.indexCount3D += dc.indexCount;
            }

            if (startedRendering)
                framebuffer->EndRendering(cmd);
        }

        // Particle Systems Pass (Smoke, Fire, Sparks, etc.)
        {
            IGN_PROFILE_SCOPE("SceneRenderer::ColorPass::ParticleSystems");
            auto particleView = m_Scene->registry->view<TransformComponent, RenderingComponent, ParticleSystemComponent>();
            for (entt::entity e : particleView)
            {
                auto [tr, rc, pc] = particleView.get<TransformComponent, RenderingComponent, ParticleSystemComponent>(e);
                if (!rc.visible || !pc.isPlaying || !pc.system)
                    continue;

                const uint32_t objectID = static_cast<uint32_t>(static_cast<uint64_t>(m_Scene->registry->get<IDComponent>(e).uuid));
                pc.system->Render(cmd, camera, framebuffer, pc.settings, objectID);
            }
        }

        // 2D Pass
        if (has2D)
        {
            std::vector<PointLight2D_GPUData> pointLights2D;
            {
                IGN_PROFILE_SCOPE("SceneRenderer::2DPass::PointLightsView");

                auto pointLight2DView = m_Scene->registry->view<TransformComponent, RenderingComponent, PointLight2DComponent>();
                for (entt::entity e : pointLight2DView)
                {
                    const auto &[tr, rc, light] = m_Scene->registry->get<TransformComponent, RenderingComponent, PointLight2DComponent>(e);

                    if (!rc.visible || !light.enabled)
                        continue;

                    PointLight2D_GPUData gpuLight;
                    gpuLight.position = glm::vec4(tr.world.translation, 1.0f);
                    gpuLight.color = light.color;
                    gpuLight.radius = light.radius;
                    gpuLight.intensity = light.intensity;
                    pointLights2D.push_back(gpuLight);
                }
            }

            m_Renderer2D->SetPointLights2D(pointLights2D);
            m_Renderer2D->Begin(cmd);
            {
                IGN_PROFILE_SCOPE("SceneRenderer::2DPass::Circle2DView");

                auto circle2DView = m_Scene->registry->view<TransformComponent, RenderingComponent, Circle2DComponent>();
                for (entt::entity e : circle2DView)
                {
                    const auto &[tr, rc, circle] = m_Scene->registry->get<TransformComponent, RenderingComponent, Circle2DComponent>(e);
                    if (!rc.visible)
                        continue;

                    const uint32_t objectID = static_cast<uint32_t>(static_cast<uint64_t>(m_Scene->registry->get<IDComponent>(e).uuid));
                    m_Renderer2D->DrawCircle(tr.world.GetMatrix(), circle.color, circle.thickness, circle.fade, objectID);
                }
            }
            {
                IGN_PROFILE_SCOPE("SceneRenderer::2DPass::Quad2DView");
                auto quad2DView = m_Scene->registry->view<TransformComponent, RenderingComponent, Sprite2DComponent>();
                for (entt::entity e : quad2DView)
                {
                    const auto &[tr, rc, sprite] = m_Scene->registry->get<TransformComponent, RenderingComponent, Sprite2DComponent>(e);
                    if (!rc.visible)
                        continue;

                    const uint32_t objectID = static_cast<uint32_t>(static_cast<uint64_t>(m_Scene->registry->get<IDComponent>(e).uuid));

                    // Copy UV
                    glm::vec2 uv0 = sprite.uv0;
                    glm::vec2 uv1 = sprite.uv1;

                    if (sprite.flipY)
                    {
                        std::swap(uv0.y, uv1.y);
                    }

                    if (sprite.flipX)
                    {
                        std::swap(uv0.x, uv1.x);
                    }

                    // Find material if available (use frame cache avoids repeated AssetManager map lookups)
                    Ref<Material2D> mat2d = ResolveAsset<Material2D>(sprite.materialHandle);

                    // Render with Material2D
                    if (mat2d)
                    {
                        Ref<Texture> texture = ResolveAsset<Texture>(mat2d->textureHandle);
                        m_Renderer2D->DrawQuad(tr.world.GetMatrix(), mat2d->data.baseColor,
                            mat2d->data.additiveColor, mat2d->data.type, texture, uv0, uv1,
                            mat2d->data.tilingFactor, objectID);
                    }
                    else // Render with default
                    {
                        Ref<Texture> texture = ResolveAsset<Texture>(sprite.handle);
                        m_Renderer2D->DrawQuad(tr.world.GetMatrix(), sprite.color,
                            texture, uv0, uv1, sprite.tilingFactor, objectID);
                    }

                }
            }

            {
                IGN_PROFILE_SCOPE("SceneRenderer::2DPass::TextView");

                const glm::mat4 camView = camera ? camera->GetView() : glm::mat4(1.0f);
                const glm::vec3 camRight(camView[0][0], camView[1][0], camView[2][0]);
                const glm::vec3 camUp(camView[0][1], camView[1][1], camView[2][1]);
                const glm::vec3 camFwd = glm::cross(camRight, camUp);
                glm::mat4 billboardRot(1.0f);
                billboardRot[0] = glm::vec4(camRight, 0.0f);
                billboardRot[1] = glm::vec4(camUp, 0.0f);
                billboardRot[2] = glm::vec4(camFwd, 0.0f);

                auto textView = m_Scene->registry->view<TransformComponent, RenderingComponent, TextComponent>();
                for (entt::entity e : textView)
                {
                    const auto &[tr, rc, text] = m_Scene->registry->get<TransformComponent, RenderingComponent, TextComponent>(e);
                    if (!rc.visible || text.screenSpace || text.text.empty())
                        continue;

                    const uint32_t objectID = static_cast<uint32_t>(static_cast<uint64_t>(m_Scene->registry->get<IDComponent>(e).uuid));

                    Ref<Font> font = text.fontHandle != AssetHandle(0) ? ResolveAsset<Font>(text.fontHandle) : nullptr;
                    if (!font)
                        font = Renderer::GetDefaultFont();
                    if (!font || !font->IsReady())
                        continue;

                    Ref<Texture> fontAtlas = font->GetAtlasTexture();
                    if (!fontAtlas || !fontAtlas->IsReady())
                        continue;

                    glm::vec4 textColor = text.color;
                    if (text.material2dHandle != AssetHandle(0))
                    {
                        if (auto material2d = ResolveAsset<Material2D>(text.material2dHandle))
                        {
                            textColor = text.color + material2d->data.baseColor;
                        }
                    }

                    const glm::mat4 worldMat = text.billboard
                        ? (glm::translate(glm::mat4(1.0f), tr.world.translation) * billboardRot * glm::scale(glm::mat4(1.0f), tr.world.scale))
                        : tr.world.GetMatrix();

                    m_Renderer2D->DrawString(text.text, font, textColor, worldMat, text.kerning, text.lineSpacing, objectID, false, text.centerAlign);
                }
            }

            m_Renderer2D->Flush(framebuffer, frameContext->cameraBuffer);
            // m_Renderer2D->BuildPreRenderCache();
            m_Has2DPreRenderCache = true;
            m_Renderer2D->End();
        }

        if (!m_SelectedEntities.empty() && !m_FramePacket.isGameCamera && selectionFramebuffer)
        {
            RenderSelectedEntitiesIDOverlay(cmd, camera, frameContext, selectionFramebuffer, uploadedMaterialsThisPass);
        }
    }

    void SceneRenderer::UIPass(nri::CommandBuffer *cmd, ICamera *camera, RenderTarget *framebuffer, FrameContext *frameContext)
    {
        IGN_PROFILE_FUNCTION();
        (void)frameContext;

        if (!m_Scene || !framebuffer)
            return;

        const uint32_t width = std::max(1u, framebuffer->GetWidth());
        const uint32_t height = std::max(1u, framebuffer->GetHeight());

        // Set root widget
        if (auto rootWidget = m_Scene->GetRootWidget())
        {
            m_WidgetRenderer->SetActiveWidget(rootWidget);

            if (m_WidgetRenderer->GetWidth() != width || m_WidgetRenderer->GetHeight() != height)
            {
                m_WidgetRenderer->Resize(width, height);
            }

            uint32_t mouseX = 0;
            uint32_t mouseY = 0;
            bool isHovered = false;
            bool useOverride = false;

            // Check per-camera input map first
            auto it = m_CameraInputStates.find(camera);
            if (it != m_CameraInputStates.end() && it->second.useOverride)
            {
                mouseX = it->second.mouseX;
                mouseY = it->second.mouseY;
                isHovered = it->second.hovered;
                useOverride = true;
            }
            else
            {
                // Fallback to legacy Editor/Gameplay mouse state
                bool isGameCamera = false;
                if (m_Scene)
                {
                    if (Entity primaryCamera = m_Scene->GetPrimaryCamera())
                    {
                        const auto &cc = primaryCamera.GetComponent<CameraComponent>();
                        if (camera == &cc.camera)
                        {
                            isGameCamera = true;
                        }
                    }
                }

                useOverride = isGameCamera ? m_UseGameplayWidgetMouseOverride : m_UseEditorWidgetMouseOverride;
                if (useOverride)
                {
                    mouseX = isGameCamera ? m_GameplayWidgetMouseX : m_EditorWidgetMouseX;
                    mouseY = isGameCamera ? m_GameplayWidgetMouseY : m_EditorWidgetMouseY;
                    isHovered = isGameCamera ? m_GameplayWidgetMouseHovered : m_EditorWidgetMouseHovered;
                }
            }

            if (useOverride)
            {
                m_WidgetRenderer->SetMouseHovered(isHovered);
                if (isHovered)
                {
                    m_WidgetRenderer->SetMousePosition(mouseX, mouseY);
                }
                else
                {
                    constexpr auto offscreen = std::numeric_limits<uint32_t>::max() / 2u;
                    m_WidgetRenderer->SetMousePosition(offscreen, offscreen);
                }
            }
            else
            {
                m_WidgetRenderer->SetMouseHovered(true);
                const glm::ivec2 mousePos = glm::max(InputSystem::GetMousePosition(), glm::ivec2(0));
                m_WidgetRenderer->SetMousePosition(mousePos.x, mousePos.y);
            }

            m_WidgetRenderer->Update(Application::GetDeltaTime());
            m_WidgetRenderer->Render(cmd, framebuffer);
        }

        // Screen-space TextComponents and queued debug screen texts
        if (m_ScreenTextRenderer2D && m_Scene->registry)
        {
            bool hasScreenItems = !m_Scene->GetDebugScreenTexts().empty();
            if (!hasScreenItems)
            {
                auto textView = m_Scene->registry->view<TransformComponent, RenderingComponent, TextComponent>();
                for (entt::entity e : textView)
                {
                    const auto &[tr, rc, text] = m_Scene->registry->get<TransformComponent, RenderingComponent, TextComponent>(e);
                    if (rc.visible && text.screenSpace && !text.text.empty())
                    {
                        hasScreenItems = true;
                        break;
                    }
                }
            }

            if (hasScreenItems)
            {
                if (!m_ScreenCameraBuffer)
                {
                    m_ScreenCameraBuffer = ConstantBuffer::Create(sizeof(CameraBufferData), false, 1, "[SceneRenderer] Screen Text Camera");
                }

                CameraBufferData screenCamData;
                screenCamData.viewProjection = glm::ortho(0.0f, static_cast<float>(width), static_cast<float>(height), 0.0f, -1.0f, 1.0f);
                screenCamData.view = glm::mat4(1.0f);
                screenCamData.position = glm::vec4(0.0f, 0.0f, 0.0f, 1.0f);
                m_ScreenCameraBuffer->SetData(&screenCamData, sizeof(screenCamData));

                m_ScreenTextRenderer2D->Begin(cmd);

                auto textView = m_Scene->registry->view<TransformComponent, RenderingComponent, TextComponent>();
                for (entt::entity e : textView)
                {
                    const auto &[tr, rc, text] = m_Scene->registry->get<TransformComponent, RenderingComponent, TextComponent>(e);
                    if (!rc.visible || !text.screenSpace || text.text.empty())
                        continue;

                    Ref<Font> font = text.fontHandle != AssetHandle(0) ? ResolveAsset<Font>(text.fontHandle) : nullptr;
                    if (!font)
                        font = Renderer::GetDefaultFont();
                    if (!font || !font->IsReady() || !font->GetAtlasTexture() || !font->GetAtlasTexture()->IsReady())
                        continue;

                    glm::vec4 textColor = text.color;
                    if (text.material2dHandle != AssetHandle(0))
                    {
                        if (auto material2d = ResolveAsset<Material2D>(text.material2dHandle))
                        {
                            textColor = text.color + material2d->data.baseColor;
                        }
                    }

                    const uint32_t objectID = static_cast<uint32_t>(static_cast<uint64_t>(m_Scene->registry->get<IDComponent>(e).uuid));
                    const float pxSize = std::max(text.fontSize, 1.0f);
                    const glm::mat4 screenTransform = glm::translate(glm::mat4(1.0f), glm::vec3(tr.world.translation.x, tr.world.translation.y, 0.0f))
                        * glm::toMat4(tr.world.rotation)
                        * glm::scale(glm::mat4(1.0f), glm::vec3(pxSize * tr.world.scale.x, pxSize * tr.world.scale.y, 1.0f));

                    m_ScreenTextRenderer2D->DrawString(text.text, font, textColor, screenTransform, text.kerning, text.lineSpacing, objectID, true, text.centerAlign);
                }

                if (Ref<Font> debugFont = Renderer::GetDefaultFont(); debugFont && debugFont->IsReady() && debugFont->GetAtlasTexture() && debugFont->GetAtlasTexture()->IsReady())
                {
                    for (const auto &item : m_Scene->GetDebugScreenTexts())
                    {
                        if (item.text.empty())
                            continue;

                        const float pxSize = std::max(item.fontSize, 4.0f);
                        const glm::mat4 screenTransform = glm::translate(glm::mat4(1.0f), glm::vec3(item.position.x, item.position.y, 0.0f))
                            * glm::scale(glm::mat4(1.0f), glm::vec3(pxSize, pxSize, 1.0f));

                        m_ScreenTextRenderer2D->DrawString(item.text, debugFont, item.color, screenTransform, 0.0f, 0.0f, 0xFFFFFFFFu, true, item.center);
                    }
                }

                m_ScreenTextRenderer2D->Flush(framebuffer, m_ScreenCameraBuffer->GetDescriptor(), false);
                m_ScreenTextRenderer2D->End();
            }
        }
    }

    void SceneRenderer::DebugPass(nri::CommandBuffer *cmd, ICamera *camera, RenderTarget *framebuffer, FrameContext *frameContext)
    {
        DrawDebug2D(cmd, framebuffer, frameContext);
        DrawDebug3D(cmd, camera, framebuffer, frameContext);
    }

    void SceneRenderer::SetCameraWidgetMousePosition(ICamera *camera, uint32_t mouseX, uint32_t mouseY, bool hovered)
    {
        if (!camera)
            return;

        auto &state = m_CameraInputStates[camera];
        state.mouseX = mouseX;
        state.mouseY = mouseY;
        state.hovered = hovered;
        state.useOverride = true;
    }

    void SceneRenderer::SetEditorWidgetMousePosition(uint32_t mouseX, uint32_t mouseY, bool hovered)
    {
        m_EditorWidgetMouseX = mouseX;
        m_EditorWidgetMouseY = mouseY;
        m_EditorWidgetMouseHovered = hovered;
        m_UseEditorWidgetMouseOverride = true;
    }

    void SceneRenderer::SetGameplayWidgetMousePosition(uint32_t mouseX, uint32_t mouseY, bool hovered)
    {
        m_GameplayWidgetMouseX = mouseX;
        m_GameplayWidgetMouseY = mouseY;
        m_GameplayWidgetMouseHovered = hovered;
        m_UseGameplayWidgetMouseOverride = true;
    }

    void SceneRenderer::DrawDebugGrid(nri::CommandBuffer *cmd, RenderTarget *framebuffer, FrameContext *frameContext, const DebugGridStyle &style, int planeMode)
    {
        IGN_PROFILE_FUNCTION();

        if (!framebuffer)
            return;

        if (!style.enabled)
            return;

        DebugGrid_GPUData gpuData;
        gpuData.thinColor = style.thinColor;
        gpuData.thickColor = style.thickColor;
        gpuData.xAxisColor = style.xAxisColor;
        gpuData.yAxisColor = style.yAxisColor;
        gpuData.zAxisColor = style.zAxisColor;
        gpuData.settings0 = glm::vec4(glm::max(style.cellSize, 0.0001f), glm::max(style.minPixelsBetweenCells, 0.1f), glm::max(style.gridSize, 1.0f), glm::max(style.majorLineScale, 1.0f));
        gpuData.settings1 = glm::vec4(static_cast<float>(planeMode), style.enableXAxis ? 1.0f : 0.0f, style.enableYAxis ? 1.0f : 0.0f, style.enableZAxis ? 1.0f : 0.0f);

        // Set buffer data before bind it
        m_DebugGridBuffer.SetData(&gpuData, sizeof(gpuData));

        // Bind buffer
        Ref<GraphicsPipeline> gridPipeline = GetDebugGridPSO(framebuffer);
        if (!gridPipeline || !gridPipeline->GetHandle())
            return;

        Ref<BindingSet> bindingSet = GetOrCreateDebugGridBindingSet(gridPipeline->GetPipelineLayout(),
            frameContext->cameraBuffer, m_DebugGridBuffer);
        if (!bindingSet || !bindingSet->GetHandle())
            return;

        const bool startedRendering = !framebuffer->IsRendering();
        if (startedRendering)
            framebuffer->BeginRendering(cmd, false, false);

        const auto &nri = DeviceManager::GetInstance()->GetCoreInterface();
        nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::GRAPHICS, *gridPipeline->GetPipelineLayout());
        nri.CmdSetPipeline(*cmd, *gridPipeline->GetHandle());

        nri::SetDescriptorSetDesc setDesc = { 0, bindingSet->GetHandle(), nri::BindPoint::GRAPHICS };
        nri.CmdSetDescriptorSet(*cmd, setDesc);

        nri::DrawDesc drawDesc = {};
        drawDesc.instanceNum = 1;
        drawDesc.vertexNum = 6;
        nri.CmdDraw(*cmd, drawDesc);

        if (startedRendering)
            framebuffer->EndRendering(cmd);
    }

    void SceneRenderer::DrawDebug2D(nri::CommandBuffer *cmd, RenderTarget *framebuffer, FrameContext *frameContext)
    {
        IGN_PROFILE_FUNCTION();

        if (!framebuffer || !m_DebugRenderer2D)
            return;

        m_DebugRenderer2D->Begin(cmd);

        // 2D Physics debug draw
        const glm::vec4 kPhysicsDebugColor = glm::vec4(0.0f, 1.0f, 0.0f, 1.0f);
        constexpr int kCircleDebugSegments = 24;
        constexpr float kTwoPi = 6.28318530718f;

        if (m_FramePacket.drawDebug && sceneRenderSettings.showPhysicsCollider)
        {
            auto boxCollider2DView = m_Scene->registry->view<TransformComponent, RenderingComponent, BoxCollider2DComponent>();
            for (entt::entity e : boxCollider2DView)
            {
                const auto &[tr, rc, box] = m_Scene->registry->get<TransformComponent, RenderingComponent, BoxCollider2DComponent>(e);

                if (!rc.visible)
                    continue;

                const glm::mat4 world = tr.world.GetMatrix();

                const glm::vec2 halfExtents = box.size;
                const glm::vec2 offset = box.offset;

                const glm::vec4 c0 = world * glm::vec4(offset.x - halfExtents.x, offset.y - halfExtents.y, 0.0f, 1.0f);
                const glm::vec4 c1 = world * glm::vec4(offset.x + halfExtents.x, offset.y - halfExtents.y, 0.0f, 1.0f);
                const glm::vec4 c2 = world * glm::vec4(offset.x + halfExtents.x, offset.y + halfExtents.y, 0.0f, 1.0f);
                const glm::vec4 c3 = world * glm::vec4(offset.x - halfExtents.x, offset.y + halfExtents.y, 0.0f, 1.0f);

                m_DebugRenderer2D->DrawLine(glm::vec3(c0), glm::vec3(c1), kPhysicsDebugColor);
                m_DebugRenderer2D->DrawLine(glm::vec3(c1), glm::vec3(c2), kPhysicsDebugColor);
                m_DebugRenderer2D->DrawLine(glm::vec3(c2), glm::vec3(c3), kPhysicsDebugColor);
                m_DebugRenderer2D->DrawLine(glm::vec3(c3), glm::vec3(c0), kPhysicsDebugColor);
            }

            auto circleCollider2DView = m_Scene->registry->view<TransformComponent, RenderingComponent, CircleCollider2DComponent>();
            for (entt::entity e : circleCollider2DView)
            {
                const auto &[tr, rc, circle] = m_Scene->registry->get<TransformComponent, RenderingComponent, CircleCollider2DComponent>(e);

                if (!rc.visible)
                    continue;

                const glm::mat4 world = tr.world.GetMatrix();
                const glm::vec3 centerWorld = glm::vec3(world * glm::vec4(circle.center, 0.0f, 1.0f));

                const float worldScaleX = glm::length(glm::vec2(world[0]));
                const float worldScaleY = glm::length(glm::vec2(world[1]));
                const float scaledRadius = circle.radius * glm::max(worldScaleX, worldScaleY);

                for (int i = 0; i < kCircleDebugSegments; ++i)
                {
                    const float t0 = (static_cast<float>(i) / static_cast<float>(kCircleDebugSegments)) * kTwoPi;
                    const float t1 = (static_cast<float>(i + 1) / static_cast<float>(kCircleDebugSegments)) * kTwoPi;

                    const glm::vec3 p0 = centerWorld + glm::vec3(std::cos(t0) * scaledRadius, std::sin(t0) * scaledRadius, 0.0f);
                    const glm::vec3 p1 = centerWorld + glm::vec3(std::cos(t1) * scaledRadius, std::sin(t1) * scaledRadius, 0.0f);

                    m_DebugRenderer2D->DrawLine(p0, p1, kPhysicsDebugColor);
                }
            }
        }
        m_DebugRenderer2D->Flush(framebuffer, frameContext->cameraBuffer);
        m_DebugRenderer2D->End();
    }

    void SceneRenderer::DrawDebug3D(nri::CommandBuffer *cmd, ICamera *camera, RenderTarget *framebuffer, FrameContext *frameContext)
    {
        IGN_PROFILE_FUNCTION();

        if (!framebuffer || !m_DebugRenderer2D || !m_Scene || !m_Scene->registry)
            return;

        const glm::vec4 kPhysicsDebugColor = glm::vec4(0.5f, 1.0f, 1.0f, 1.0f);
        constexpr int kCircleSegments = 24;
        constexpr float kTwoPi = 6.28318530718f;
        constexpr float kPi = 3.14159265359f;

        auto DrawCircleRing = [ this, kTwoPi ](const glm::vec3 &center, const glm::vec3 &axisA, const glm::vec3 &axisB, int segments, const glm::vec4 &color)
        {
            for (int i = 0; i < segments; ++i)
            {
                const float t0 = (static_cast<float>(i) / static_cast<float>(segments)) * kTwoPi;
                const float t1 = (static_cast<float>(i + 1) / static_cast<float>(segments)) * kTwoPi;

                const glm::vec3 p0 = center + axisA * std::cos(t0) + axisB * std::sin(t0);
                const glm::vec3 p1 = center + axisA * std::cos(t1) + axisB * std::sin(t1);
                m_DebugRenderer2D->DrawLine(p0, p1, color);
            }
        };

        auto DrawArc = [ this, kPi ](const glm::vec3 &center, const glm::vec3 &axisA, const glm::vec3 &axisB, int segments, const glm::vec4 &color)
        {
            for (int i = 0; i < segments; ++i)
            {
                const float t0 = (static_cast<float>(i) / static_cast<float>(segments)) * kPi;
                const float t1 = (static_cast<float>(i + 1) / static_cast<float>(segments)) * kPi;

                const glm::vec3 p0 = center + axisA * std::cos(t0) + axisB * std::sin(t0);
                const glm::vec3 p1 = center + axisA * std::cos(t1) + axisB * std::sin(t1);
                m_DebugRenderer2D->DrawLine(p0, p1, color);
            }
        };

        const glm::vec4 colliderColor(0.2f, 0.9f, 0.2f, 1.0f);
        const glm::vec4 boundsColor(0.7f, 0.2f, 0.8f, 1.0f);

        const bool drawSelectedGI = m_FramePacket.drawDebug && HasSelectedGIEntity();
        const bool drawWireDebug = m_FramePacket.drawDebug && (sceneRenderSettings.showBoundingBox || sceneRenderSettings.showPhysicsCollider || sceneRenderSettings.showGIProbes || drawSelectedGI);
        const bool drawEntityNames = (m_FramePacket.drawDebug && sceneRenderSettings.showEntityNames) || m_Scene->showDebugEntityNames;
        const bool hasQueuedDebug = !m_Scene->GetDebugWorldTexts().empty() || !m_Scene->GetDebugLines().empty();

        if (drawWireDebug || drawEntityNames || hasQueuedDebug)
        {
            m_DebugRenderer2D->Begin(cmd);
        }

        if (m_FramePacket.drawDebug && (sceneRenderSettings.showGIProbes || drawSelectedGI))
        {
            const glm::vec4 giVolColor(0.2f, 0.85f, 1.0f, 1.0f);
            for (entt::entity e : m_Scene->registry->view<TransformComponent, IrradianceVolumeComponent>())
            {
                if (!sceneRenderSettings.showGIProbes && !IsEntitySelected(e))
                    continue;
                const auto &[tr, vc] = m_Scene->registry->get<TransformComponent, IrradianceVolumeComponent>(e);
                const glm::vec3 halfExt = glm::max(glm::abs(vc.extents * tr.world.scale), glm::vec3(0.5f));
                const AABB volAABB = AABB::FromMinMax(tr.world.translation - halfExt, tr.world.translation + halfExt);
                m_DebugRenderer2D->DrawAABB(volAABB, giVolColor);
            }

            auto drawOBB = [&](const glm::vec3 &center, const glm::quat &rot, const glm::vec3 &halfExt, const glm::vec4 &color)
            {
                const glm::mat3 r = glm::mat3_cast(rot);
                const glm::vec3 ax = r * glm::vec3(halfExt.x, 0.0f, 0.0f);
                const glm::vec3 ay = r * glm::vec3(0.0f, halfExt.y, 0.0f);
                const glm::vec3 az = r * glm::vec3(0.0f, 0.0f, halfExt.z);
                const glm::vec3 c[8] = {
                    center - ax - ay - az, center + ax - ay - az,
                    center + ax + ay - az, center - ax + ay - az,
                    center - ax - ay + az, center + ax - ay + az,
                    center + ax + ay + az, center - ax + ay + az
                };
                static constexpr int edges[12][2] = {
                    {0,1},{1,2},{2,3},{3,0},
                    {4,5},{5,6},{6,7},{7,4},
                    {0,4},{1,5},{2,6},{3,7}
                };
                for (const auto &edge : edges)
                {
                    m_DebugRenderer2D->DrawLine(c[edge[0]], c[edge[1]], color);
                }
            };

            const glm::vec4 rpInfColor(0.15f, 0.95f, 0.85f, 1.0f);
            const glm::vec4 rpProjColor(1.0f, 0.72f, 0.15f, 1.0f);
            for (entt::entity e : m_Scene->registry->view<TransformComponent, ReflectionProbeComponent>())
            {
                if (!sceneRenderSettings.showGIProbes && !IsEntitySelected(e))
                    continue;
                const auto &[tr, rp] = m_Scene->registry->get<TransformComponent, ReflectionProbeComponent>(e);
                const glm::vec3 worldScale = glm::abs(tr.world.scale);
                const glm::vec3 infExt = glm::max(glm::abs(rp.influenceExtents) * worldScale, glm::vec3(0.05f));
                const glm::vec3 projExt = glm::max(glm::abs(rp.projectionExtents) * worldScale, glm::vec3(0.05f));
                drawOBB(tr.world.translation, tr.world.rotation, infExt, rpInfColor);
                drawOBB(tr.world.translation, tr.world.rotation, projExt, rpProjColor);
            }
        }

        if (m_FramePacket.drawDebug && sceneRenderSettings.showBoundingBox)
        {
            // Draw bounding boxes
            for (entt::entity e : m_Scene->registry->view<TransformComponent, RenderingComponent, StaticMeshComponent>())
            {
                const auto &[tr, rc, smc] = m_Scene->registry->get<TransformComponent, RenderingComponent, StaticMeshComponent>(e);
                if (!rc.visible || smc.handle == AssetHandle(0))
                    continue;
                m_DebugRenderer2D->DrawAABB(smc.worldAABB, boundsColor);
            }

            for (entt::entity e : m_Scene->registry->view<TransformComponent, RenderingComponent, SkeletalMeshComponent>())
            {
                const auto &[tr, rc, smc] = m_Scene->registry->get<TransformComponent, RenderingComponent, SkeletalMeshComponent>(e);
                if (!rc.visible || smc.handle == AssetHandle(0))
                    continue;
                m_DebugRenderer2D->DrawAABB(smc.worldAABB, boundsColor);
            }

            for (entt::entity e : m_Scene->registry->view<TransformComponent, RenderingComponent, TerrainComponent>())
            {
                const auto &[tr, rc, tc] = m_Scene->registry->get<TransformComponent, RenderingComponent, TerrainComponent>(e);
                if (!rc.visible)
                    continue;

                glm::vec3 minPos = glm::vec3(std::numeric_limits<float>::max());
                glm::vec3 maxPos = glm::vec3(std::numeric_limits<float>::min());
                for (size_t idx = 0; idx < tc.chunks.size(); ++idx)
                {
                    auto &chunk = tc.chunks[idx];
                    if (!chunk.primitive || !chunk.primitive->vertexBuffer || !chunk.primitive->indexBuffer)
                        continue;

                    AABB worldBounds = chunk.bounds.Transform(tr.world.GetMatrix());
                    minPos = glm::min(minPos, worldBounds.min);
                    maxPos = glm::max(maxPos, worldBounds.max);
                    m_DebugRenderer2D->DrawAABB(worldBounds, { 0.9f, 0.9f, 0.9, 0.5f });
                }

                m_DebugRenderer2D->DrawAABB(AABB::FromMinMax(minPos, maxPos), boundsColor);
            }
        }

        if (m_FramePacket.drawDebug && sceneRenderSettings.showPhysicsCollider)
        {
            // Box Colliders
            for (entt::entity e : m_Scene->registry->view<TransformComponent, BoxColliderComponent>())
            {
                if (const auto *rc = m_Scene->registry->try_get<RenderingComponent>(e); rc && !rc->visible)
                    continue;

                const auto &[tr, box] = m_Scene->registry->get<TransformComponent, BoxColliderComponent>(e);
                const glm::vec3 centerWorld = tr.world.translation + tr.world.rotation * (box.center * tr.world.scale);
                const glm::vec3 sizeWorld = glm::abs(box.scale * tr.world.scale) * 2.0f;
                const glm::mat4 boxTransform = glm::translate(glm::mat4(1.0f), centerWorld)
                    * glm::toMat4(tr.world.rotation)
                    * glm::scale(glm::mat4(1.0f), sizeWorld);
                m_DebugRenderer2D->DrawBox(boxTransform, colliderColor);
            }

            // Sphere Colliders
            for (entt::entity e : m_Scene->registry->view<TransformComponent, SphereColliderComponent>())
            {
                if (const auto *rc = m_Scene->registry->try_get<RenderingComponent>(e); rc && !rc->visible)
                    continue;

                const auto &[tr, sphere] = m_Scene->registry->get<TransformComponent, SphereColliderComponent>(e);
                const glm::vec3 centerWorld = tr.world.translation + tr.world.rotation * (sphere.center * tr.world.scale);
                const float maxScale = glm::compMax(glm::abs(tr.world.scale));
                const float radiusWorld = sphere.radius * maxScale;

                const glm::vec3 axisX = (tr.world.rotation * glm::vec3(1.0f, 0.0f, 0.0f)) * radiusWorld;
                const glm::vec3 axisY = (tr.world.rotation * glm::vec3(0.0f, 1.0f, 0.0f)) * radiusWorld;
                const glm::vec3 axisZ = (tr.world.rotation * glm::vec3(0.0f, 0.0f, 1.0f)) * radiusWorld;

                DrawCircleRing(centerWorld, axisX, axisY, kCircleSegments, colliderColor);
                DrawCircleRing(centerWorld, axisX, axisZ, kCircleSegments, colliderColor);
                DrawCircleRing(centerWorld, axisY, axisZ, kCircleSegments, colliderColor);
            }

            // Capsule Colliders
            for (entt::entity e : m_Scene->registry->view<TransformComponent, CapsuleColliderComponent>())
            {
                if (const auto *rc = m_Scene->registry->try_get<RenderingComponent>(e); rc && !rc->visible)
                    continue;

                const auto &[tr, capsule] = m_Scene->registry->get<TransformComponent, CapsuleColliderComponent>(e);
                const float maxAxis = glm::compMax(glm::abs(tr.world.scale));
                const float scaledRadius = capsule.radius * maxAxis;
                const float scaledHalfHeight = glm::max(capsule.height * 0.5f - capsule.radius, 0.0f) * maxAxis;

                const glm::vec3 center = tr.world.translation + tr.world.rotation * (capsule.center * tr.world.scale);
                const glm::vec3 right = (tr.world.rotation * glm::vec3(1.0f, 0.0f, 0.0f)) * scaledRadius;
                const glm::vec3 forward = (tr.world.rotation * glm::vec3(0.0f, 0.0f, 1.0f)) * scaledRadius;
                const glm::vec3 upHeight = (tr.world.rotation * glm::vec3(0.0f, 1.0f, 0.0f)) * scaledHalfHeight;
                const glm::vec3 upRadius = (tr.world.rotation * glm::vec3(0.0f, 1.0f, 0.0f)) * scaledRadius;

                const glm::vec3 topCenter = center + upHeight;
                const glm::vec3 bottomCenter = center - upHeight;

                // Draw capsule as two circle rings and connecting lines
                DrawCircleRing(topCenter, right, forward, kCircleSegments, colliderColor);
                DrawCircleRing(bottomCenter, right, forward, kCircleSegments, colliderColor);

                // Draw connecting lines between the top and bottom circles
                m_DebugRenderer2D->DrawLine(topCenter + forward, bottomCenter + forward, colliderColor);
                m_DebugRenderer2D->DrawLine(topCenter - forward, bottomCenter - forward, colliderColor);
                m_DebugRenderer2D->DrawLine(topCenter + right, bottomCenter + right, colliderColor);
                m_DebugRenderer2D->DrawLine(topCenter - right, bottomCenter - right, colliderColor);

                // Draw arcs to represent the rounded ends of the capsule
                DrawArc(topCenter, forward, upRadius, kCircleSegments / 2, colliderColor);
                DrawArc(topCenter, right, upRadius, kCircleSegments / 2, colliderColor);
                DrawArc(bottomCenter, forward, -upRadius, kCircleSegments / 2, colliderColor);
                DrawArc(bottomCenter, right, -upRadius, kCircleSegments / 2, colliderColor);
            }

            // Character Controllers
            for (entt::entity e : m_Scene->registry->view<TransformComponent, CharacterControllerComponent>())
            {
                if (const auto *rc = m_Scene->registry->try_get<RenderingComponent>(e); rc && !rc->visible)
                    continue;

                const auto &[tr, cc] = m_Scene->registry->get<TransformComponent, CharacterControllerComponent>(e);
                const float maxAxis = glm::compMax(glm::abs(tr.world.scale));
                const float scaledRadius = cc.radius * maxAxis;
                const float scaledHalfHeight = glm::max(cc.height * 0.5f - cc.radius, 0.0f) * maxAxis;

                const glm::vec3 center = tr.world.translation + tr.world.rotation * (cc.center * tr.world.scale);
                const glm::vec3 right = (tr.world.rotation * glm::vec3(1.0f, 0.0f, 0.0f)) * scaledRadius;
                const glm::vec3 forward = (tr.world.rotation * glm::vec3(0.0f, 0.0f, 1.0f)) * scaledRadius;
                const glm::vec3 upHeight = (tr.world.rotation * glm::vec3(0.0f, 1.0f, 0.0f)) * scaledHalfHeight;
                const glm::vec3 upRadius = (tr.world.rotation * glm::vec3(0.0f, 1.0f, 0.0f)) * scaledRadius;

                const glm::vec3 topCenter = center + upHeight;
                const glm::vec3 bottomCenter = center - upHeight;

                // Draw capsule as two circle rings and connecting lines
                DrawCircleRing(topCenter, right, forward, kCircleSegments, colliderColor);
                DrawCircleRing(bottomCenter, right, forward, kCircleSegments, colliderColor);

                // Draw connecting lines between the top and bottom circles
                m_DebugRenderer2D->DrawLine(topCenter + forward, bottomCenter + forward, colliderColor);
                m_DebugRenderer2D->DrawLine(topCenter - forward, bottomCenter - forward, colliderColor);
                m_DebugRenderer2D->DrawLine(topCenter + right, bottomCenter + right, colliderColor);
                m_DebugRenderer2D->DrawLine(topCenter - right, bottomCenter - right, colliderColor);

                // Draw arcs to represent the rounded ends of the capsule
                DrawArc(topCenter, forward, upRadius, kCircleSegments / 2, colliderColor);
                DrawArc(topCenter, right, upRadius, kCircleSegments / 2, colliderColor);
                DrawArc(bottomCenter, forward, -upRadius, kCircleSegments / 2, colliderColor);
                DrawArc(bottomCenter, right, -upRadius, kCircleSegments / 2, colliderColor);
            }

            // Plane Colliders
            for (entt::entity e : m_Scene->registry->view<TransformComponent, PlaneColliderComponent>())
            {
                if (const auto *rc = m_Scene->registry->try_get<RenderingComponent>(e); rc && !rc->visible)
                    continue;

                const auto &[tr, plane] = m_Scene->registry->get<TransformComponent, PlaneColliderComponent>(e);
                const glm::vec3 centerWorld = tr.world.translation + tr.world.rotation * (plane.center * tr.world.scale);
                const glm::vec3 scaleWorld = glm::abs(plane.scale * tr.world.scale);
                const glm::mat4 planeMat = glm::translate(glm::mat4(1.0f), centerWorld) * glm::toMat4(tr.world.rotation);

                glm::vec3 p0 = glm::vec3(planeMat * glm::vec4(-0.5f * scaleWorld.x, 0.0f, -0.5f * scaleWorld.z, 1.0f));
                glm::vec3 p1 = glm::vec3(planeMat * glm::vec4(0.5f * scaleWorld.x, 0.0f, -0.5f * scaleWorld.z, 1.0f));
                glm::vec3 p2 = glm::vec3(planeMat * glm::vec4(0.5f * scaleWorld.x, 0.0f, 0.5f * scaleWorld.z, 1.0f));
                glm::vec3 p3 = glm::vec3(planeMat * glm::vec4(-0.5f * scaleWorld.x, 0.0f, 0.5f * scaleWorld.z, 1.0f));

                m_DebugRenderer2D->DrawLine(p0, p1, colliderColor);
                m_DebugRenderer2D->DrawLine(p1, p2, colliderColor);
                m_DebugRenderer2D->DrawLine(p2, p3, colliderColor);
                m_DebugRenderer2D->DrawLine(p3, p0, colliderColor);

                glm::vec3 normStart = centerWorld;
                glm::vec3 normEnd = centerWorld + (tr.world.rotation * glm::vec3(0.0f, 1.0f, 0.0f));
                m_DebugRenderer2D->DrawLine(normStart, normEnd, colliderColor);
            }

            // Mesh Colliders
            for (entt::entity e : m_Scene->registry->view<TransformComponent, MeshColliderComponent>())
            {
                if (const auto *rc = m_Scene->registry->try_get<RenderingComponent>(e); rc && !rc->visible)
                    continue;

                const auto &[tr, mc] = m_Scene->registry->get<TransformComponent, MeshColliderComponent>(e);
                const glm::vec3 centerWorld = tr.world.translation + tr.world.rotation * (mc.center * tr.world.scale);
                const glm::mat4 meshMat = glm::translate(glm::mat4(1.0f), centerWorld)
                    * glm::toMat4(tr.world.rotation)
                    * glm::scale(glm::mat4(1.0f), tr.world.scale);

                if (!mc.vertices.empty() && !mc.indices.empty())
                {
                    for (size_t i = 0; i + 2 < mc.indices.size(); i += 3)
                    {
                        glm::vec3 v0 = glm::vec3(meshMat * glm::vec4(mc.vertices[mc.indices[i]], 1.0f));
                        glm::vec3 v1 = glm::vec3(meshMat * glm::vec4(mc.vertices[mc.indices[i + 1]], 1.0f));
                        glm::vec3 v2 = glm::vec3(meshMat * glm::vec4(mc.vertices[mc.indices[i + 2]], 1.0f));

                        m_DebugRenderer2D->DrawLine(v0, v1, colliderColor);
                        m_DebugRenderer2D->DrawLine(v1, v2, colliderColor);
                        m_DebugRenderer2D->DrawLine(v2, v0, colliderColor);
                    }
                }
                else
                {
                    m_DebugRenderer2D->DrawBox(meshMat, colliderColor);
                }
            }

            // HeightField Colliders
            for (entt::entity e : m_Scene->registry->view<TransformComponent, RenderingComponent, HeightFieldColliderComponent>())
            {
                const auto &[tr, rc, hfc] = m_Scene->registry->get<TransformComponent, RenderingComponent, HeightFieldColliderComponent>(e);
                if (!rc.visible || hfc.sampleCount < 2 || hfc.heights.empty() || hfc.heights.size() != static_cast<size_t>(hfc.sampleCount) * static_cast<size_t>(hfc.sampleCount))
                    continue;

                const uint32_t sampleCount = hfc.sampleCount;
                const uint32_t stride = std::max(1u, sampleCount / 64u);
                const glm::mat4 worldMat = tr.world.GetMatrix();

                for (uint32_t z = 0; z < sampleCount - 1; z += stride)
                {
                    const uint32_t nextZ = std::min(z + stride, sampleCount - 1);
                    for (uint32_t x = 0; x < sampleCount - 1; x += stride)
                    {
                        const uint32_t nextX = std::min(x + stride, sampleCount - 1);

                        auto getPos = [&](uint32_t ix, uint32_t iz) -> glm::vec3
                        {
                            float h = hfc.heights[iz * sampleCount + ix];
                            glm::vec3 loc = hfc.center + glm::vec3(static_cast<float>(ix), h, static_cast<float>(iz)) * hfc.scale;
                            return glm::vec3(worldMat * glm::vec4(loc, 1.0f));
                        };

                        glm::vec3 v00 = getPos(x, z);
                        glm::vec3 v10 = getPos(nextX, z);
                        glm::vec3 v01 = getPos(x, nextZ);
                        glm::vec3 v11 = getPos(nextX, nextZ);

                        m_DebugRenderer2D->DrawLine(v00, v10, colliderColor);
                        m_DebugRenderer2D->DrawLine(v00, v01, colliderColor);
                        m_DebugRenderer2D->DrawLine(v10, v01, colliderColor);
                        m_DebugRenderer2D->DrawLine(v10, v11, colliderColor);
                        m_DebugRenderer2D->DrawLine(v01, v11, colliderColor);
                    }
                }
            }

            // Terrain HeightField Colliders Debug Draw
            for (entt::entity e : m_Scene->registry->view<TransformComponent, RenderingComponent, TerrainComponent>())
            {
                const auto &[tr, rc, tc] = m_Scene->registry->get<TransformComponent, RenderingComponent, TerrainComponent>(e);
                if (!rc.visible || !tc.data || tc.data->heightmap.empty() || tc.data->resolution < 2)
                    continue;

                const uint32_t res = tc.data->resolution;
                const uint32_t stride = std::max(1u, res / 64u);
                const float step = tc.worldSize / static_cast<float>(res - 1);
                const float halfSize = tc.worldSize * 0.5f;
                const glm::mat4 worldMat = tr.world.GetMatrix();

                for (uint32_t z = 0; z < res - 1; z += stride)
                {
                    const uint32_t nextZ = std::min(z + stride, res - 1);
                    for (uint32_t x = 0; x < res - 1; x += stride)
                    {
                        const uint32_t nextX = std::min(x + stride, res - 1);

                        auto getPos = [&](uint32_t ix, uint32_t iz) -> glm::vec3
                        {
                            float posX = static_cast<float>(ix) * step - halfSize;
                            float posZ = static_cast<float>(iz) * step - halfSize;
                            float posY = tc.data->GetHeight(ix, iz) * tc.maxHeight;
                            return glm::vec3(worldMat * glm::vec4(posX, posY, posZ, 1.0f));
                        };

                        glm::vec3 v00 = getPos(x, z);
                        glm::vec3 v10 = getPos(nextX, z);
                        glm::vec3 v01 = getPos(x, nextZ);
                        glm::vec3 v11 = getPos(nextX, nextZ);

                        m_DebugRenderer2D->DrawLine(v00, v10, colliderColor);
                        m_DebugRenderer2D->DrawLine(v00, v01, colliderColor);
                        m_DebugRenderer2D->DrawLine(v10, v01, colliderColor);
                        m_DebugRenderer2D->DrawLine(v10, v11, colliderColor);
                        m_DebugRenderer2D->DrawLine(v01, v11, colliderColor);
                    }
                }
            }

            // Physics Joint debug visualization
            for (const entt::entity e : m_Scene->registry->view<TransformComponent, PhysicsJointComponent>())
            {
                const auto &[trA, jointComp] = m_Scene->registry->get<TransformComponent, PhysicsJointComponent>(e);
                const auto &d = jointComp.desc;

                bool isBroken = false;
                if (auto rtJoint = jointComp.runtimeJoint.lock())
                {
                    isBroken = rtJoint->IsBroken();
                }

                const glm::vec4 jointColor = (!d.enabled || isBroken)
                    ? glm::vec4(0.95f, 0.25f, 0.25f, 1.0f)
                    : glm::vec4(1.0f, 0.65f, 0.1f, 1.0f);
                const glm::vec4 linkColor = glm::vec4(0.2f, 0.85f, 1.0f, 1.0f);
                const glm::vec4 axisColor = glm::vec4(0.95f, 0.2f, 0.85f, 1.0f);

                glm::vec3 anchorA = (d.space == physics::JointSpace::Local)
                    ? (trA.world.translation + trA.world.rotation * (trA.world.scale * d.localAnchorA))
                    : d.localAnchorA;

                glm::vec3 axisA = (d.space == physics::JointSpace::Local)
                    ? (trA.world.rotation * d.localAxisA)
                    : d.localAxisA;
                if (glm::length2(axisA) > 1e-6f)
                    axisA = glm::normalize(axisA);
                else
                    axisA = glm::vec3(1.0f, 0.0f, 0.0f);

                glm::vec3 normalA = (d.space == physics::JointSpace::Local)
                    ? (trA.world.rotation * d.localNormalA)
                    : d.localNormalA;
                normalA = normalA - glm::dot(normalA, axisA) * axisA;
                if (glm::length2(normalA) > 1e-6f)
                    normalA = glm::normalize(normalA);
                else
                    normalA = glm::abs(axisA.y) < 0.9f ? glm::normalize(glm::cross(axisA, glm::vec3(0.0f, 1.0f, 0.0f))) : glm::normalize(glm::cross(axisA, glm::vec3(1.0f, 0.0f, 0.0f)));

                // Draw marker at anchorA
                constexpr float markerSize = 0.12f;
                m_DebugRenderer2D->DrawLine(anchorA - glm::vec3(markerSize, 0.0f, 0.0f), anchorA + glm::vec3(markerSize, 0.0f, 0.0f), jointColor);
                m_DebugRenderer2D->DrawLine(anchorA - glm::vec3(0.0f, markerSize, 0.0f), anchorA + glm::vec3(0.0f, markerSize, 0.0f), jointColor);
                m_DebugRenderer2D->DrawLine(anchorA - glm::vec3(0.0f, 0.0f, markerSize), anchorA + glm::vec3(0.0f, 0.0f, markerSize), jointColor);

                // Line from entity A origin to anchor A
                m_DebugRenderer2D->DrawLine(trA.world.translation, anchorA, jointColor);

                // Connected entity visualization
                if (jointComp.connectedEntity != UUID(0))
                {
                    Entity connected = SceneManager::GetEntity(m_Scene.get(), jointComp.connectedEntity);
                    if (connected.IsValid())
                    {
                        const auto &trB = connected.GetTransform();
                        glm::vec3 anchorB = anchorA;
                        if (!d.autoConfigureConnected || d.type == physics::JointType::Distance)
                        {
                            anchorB = (d.space == physics::JointSpace::Local)
                                ? (trB.world.translation + trB.world.rotation * (trB.world.scale * d.localAnchorB))
                                : d.localAnchorB;
                        }

                        m_DebugRenderer2D->DrawLine(anchorA, anchorB, linkColor);
                        m_DebugRenderer2D->DrawLine(anchorB, trB.world.translation, linkColor);
                    }
                }

                // Joint-type specific gizmos
                if (d.type == physics::JointType::Hinge)
                {
                    m_DebugRenderer2D->DrawLine(anchorA - axisA * 0.35f, anchorA + axisA * 0.35f, axisColor);
                    m_DebugRenderer2D->DrawLine(anchorA, anchorA + normalA * 0.3f, jointColor);
                    if (d.enableLimits)
                    {
                        const glm::vec3 minDir = glm::angleAxis(glm::radians(d.limitsMin), axisA) * normalA;
                        const glm::vec3 maxDir = glm::angleAxis(glm::radians(d.limitsMax), axisA) * normalA;
                        m_DebugRenderer2D->DrawLine(anchorA, anchorA + minDir * 0.3f, linkColor);
                        m_DebugRenderer2D->DrawLine(anchorA, anchorA + maxDir * 0.3f, linkColor);
                    }
                }
                else if (d.type == physics::JointType::Slider)
                {
                    const float minLim = d.enableLimits ? d.limitsMin : -0.5f;
                    const float maxLim = d.enableLimits ? d.limitsMax : 0.5f;
                    const glm::vec3 pMin = anchorA + axisA * minLim;
                    const glm::vec3 pMax = anchorA + axisA * maxLim;
                    m_DebugRenderer2D->DrawLine(pMin, pMax, axisColor);
                    m_DebugRenderer2D->DrawLine(pMin - normalA * 0.1f, pMin + normalA * 0.1f, jointColor);
                    m_DebugRenderer2D->DrawLine(pMax - normalA * 0.1f, pMax + normalA * 0.1f, jointColor);
                }
                else if (d.type == physics::JointType::Cone)
                {
                    const float coneLen = 0.4f;
                    const float halfAngleRad = glm::radians(glm::clamp(d.halfConeAngle, 0.0f, 180.0f));
                    const glm::vec3 biNormalA = glm::normalize(glm::cross(axisA, normalA));
                    const glm::vec3 r0 = glm::angleAxis(halfAngleRad, normalA) * axisA;
                    const glm::vec3 r1 = glm::angleAxis(-halfAngleRad, normalA) * axisA;
                    const glm::vec3 r2 = glm::angleAxis(halfAngleRad, biNormalA) * axisA;
                    const glm::vec3 r3 = glm::angleAxis(-halfAngleRad, biNormalA) * axisA;
                    m_DebugRenderer2D->DrawLine(anchorA, anchorA + axisA * coneLen, axisColor);
                    m_DebugRenderer2D->DrawLine(anchorA, anchorA + r0 * coneLen, jointColor);
                    m_DebugRenderer2D->DrawLine(anchorA, anchorA + r1 * coneLen, jointColor);
                    m_DebugRenderer2D->DrawLine(anchorA, anchorA + r2 * coneLen, jointColor);
                    m_DebugRenderer2D->DrawLine(anchorA, anchorA + r3 * coneLen, jointColor);
                }
            }
        }

        for (const auto &line : m_Scene->GetDebugLines())
        {
            m_DebugRenderer2D->DrawLine(line.p0, line.p1, line.color);
        }

        if (drawEntityNames || !m_Scene->GetDebugWorldTexts().empty())
        {
            Ref<Font> debugFont = Renderer::GetDefaultFont();
            if (debugFont && debugFont->IsReady() && debugFont->GetAtlasTexture() && debugFont->GetAtlasTexture()->IsReady())
            {
                const glm::mat4 camView = camera ? camera->GetView() : glm::mat4(1.0f);
                const glm::vec3 camRight(camView[0][0], camView[1][0], camView[2][0]);
                const glm::vec3 camUp(camView[0][1], camView[1][1], camView[2][1]);
                const glm::vec3 camFwd = glm::cross(camRight, camUp);
                glm::mat4 billboardRot(1.0f);
                billboardRot[0] = glm::vec4(camRight, 0.0f);
                billboardRot[1] = glm::vec4(camUp, 0.0f);
                billboardRot[2] = glm::vec4(camFwd, 0.0f);
                const glm::vec3 camPos = camera ? camera->position : glm::vec3(0.0f);

                if (drawEntityNames)
                {
                    for (entt::entity e : m_Scene->registry->view<IDComponent, TransformComponent>())
                    {
                        if (const auto *rc = m_Scene->registry->try_get<RenderingComponent>(e); rc && !rc->visible)
                            continue;
                        if (const auto *cam = m_Scene->registry->try_get<CameraComponent>(e); cam && cam->primary)
                            continue;
                        if (m_Scene->registry->any_of<TextComponent>(e))
                            continue;

                        const auto &[id, tr] = m_Scene->registry->get<IDComponent, TransformComponent>(e);
                        if (id.name.empty())
                            continue;

                        glm::vec3 labelPos = tr.world.translation + glm::vec3(0.0f, 0.5f, 0.0f);
                        glm::vec4 labelColor(0.92f, 0.94f, 0.98f, 0.95f);

                        if (const auto *smc = m_Scene->registry->try_get<StaticMeshComponent>(e); smc && smc->handle != AssetHandle(0))
                        {
                            labelPos = glm::vec3((smc->worldAABB.min.x + smc->worldAABB.max.x) * 0.5f, smc->worldAABB.max.y + 0.3f, (smc->worldAABB.min.z + smc->worldAABB.max.z) * 0.5f);
                        }
                        if (const auto *skc = m_Scene->registry->try_get<SkeletalMeshComponent>(e); skc && skc->handle != AssetHandle(0))
                        {
                            labelPos = glm::vec3((skc->worldAABB.min.x + skc->worldAABB.max.x) * 0.5f, skc->worldAABB.max.y + 0.35f, (skc->worldAABB.min.z + skc->worldAABB.max.z) * 0.5f);
                            labelColor = glm::vec4(1.0f, 0.86f, 0.35f, 1.0f);
                        }
                        if (const auto *cc = m_Scene->registry->try_get<CharacterControllerComponent>(e))
                        {
                            labelPos = tr.world.translation + glm::vec3(0.0f, cc->height * 0.5f + 0.55f, 0.0f);
                            labelColor = glm::vec4(0.35f, 0.95f, 1.0f, 1.0f);
                        }
                        else if (const auto *rb = m_Scene->registry->try_get<RigidbodyComponent>(e); rb && rb->bodyType == physics::BodyType::Dynamic)
                        {
                            labelColor = glm::vec4(0.45f, 1.0f, 0.55f, 1.0f);
                        }

                        const float dist = glm::distance(camPos, labelPos);
                        if (dist > 60.0f)
                            continue;

                        const float textScale = glm::clamp(dist * 0.03f, 0.24f, 0.85f);
                        const glm::mat4 mat = glm::translate(glm::mat4(1.0f), labelPos)
                            * billboardRot
                            * glm::scale(glm::mat4(1.0f), glm::vec3(textScale));

                        m_DebugRenderer2D->DrawString(id.name, debugFont, labelColor, mat, 0.0f, 0.0f, 0xFFFFFFFFu, false, true);
                    }
                }

                for (const auto &item : m_Scene->GetDebugWorldTexts())
                {
                    if (item.text.empty())
                        continue;

                    const glm::mat4 mat = item.billboard
                        ? (glm::translate(glm::mat4(1.0f), item.position) * billboardRot * glm::scale(glm::mat4(1.0f), glm::vec3(item.scale)))
                        : (glm::translate(glm::mat4(1.0f), item.position) * glm::scale(glm::mat4(1.0f), glm::vec3(item.scale)));

                    m_DebugRenderer2D->DrawString(item.text, debugFont, item.color, mat, 0.0f, 0.0f, 0xFFFFFFFFu, false, item.center);
                }
            }
        }

        if (drawWireDebug || drawEntityNames || hasQueuedDebug)
        {
            m_DebugRenderer2D->Flush(framebuffer, frameContext->cameraBuffer, true);
            m_DebugRenderer2D->End();
        }
    }

    Ref<CameraRenderTarget> SceneRenderer::GetRenderTarget(ICamera *camera)
    {
        auto it = m_RenderTargets.find(camera);
        if (it != m_RenderTargets.end())
            return it->second;
        return nullptr;
    }

    void SceneRenderer::CompositePass(nri::CommandBuffer *cmd, ICamera *camera, FrameContext *frameContext,
        Ref<CameraRenderTarget> target, const CameraLens &lens, const PostProcessing &postProcessing,
        Ref<Texture> edgeTexture, Ref<Texture> bloomTexture, Ref<Texture> ssaoTexture, Ref<Texture> gizmoTexture, bool msaaResolved,
        RenderTarget *targetFramebuffer, bool enableOutline, bool hasUI, bool hasDebug)
    {
        IGN_PROFILE_FUNCTION();

        RenderTarget *compositeFramebuffer = targetFramebuffer ? targetFramebuffer : target->compositeRT->GetFramebuffer();

        // Setup Post Processing settings
        if (camera)
        {
            m_PostProcessingData.flags.x = (postProcessing.enableBloom && bloomTexture) ? 1.0f : 0.0f;
            m_PostProcessingData.flags.y = (postProcessing.enableBloom && bloomTexture) ? postProcessing.bloomIntensity : 1.0f;
            m_PostProcessingData.flags.z = postProcessing.enableVignette ? 1.0f : 0.0f;
            m_PostProcessingData.flags.w = postProcessing.enableChromAb ? 1.0f : 0.0f;
            m_PostProcessingData.tonemapMode = static_cast<int>(postProcessing.tonemapMode);
            m_PostProcessingData.vignetteParams = glm::vec4(
                postProcessing.vignetteRadius,
                glm::max(postProcessing.vignetteSoftness, 0.001f),
                postProcessing.vignetteIntensity,
                postProcessing.chromAbAmount);
            m_PostProcessingData.chromAbParams.x = postProcessing.chromAbRadial;
            // Screen-space AO is consumed by the forward GI shader. It must not
            // multiply the already-lit composite, otherwise direct light and
            // emissive surfaces would be darkened as well.
            m_PostProcessingData.chromAbParams.y = 0.0f;
            m_PostProcessingData.chromAbParams.z = postProcessing.aoIntensity;
            m_PostProcessingData.vignetteColor = glm::vec4(postProcessing.vignetteColor, 1.0f);
            const bool enableTAA = postProcessing.taaProperties.enable && target->taaHistoryValid;
            m_PostProcessingData.taaParams = glm::vec4(
                enableTAA ? 1.0f : 0.0f,
                glm::clamp(postProcessing.taaProperties.blendFactor, 0.01f, 1.0f),
                target->taaHistoryValid ? 1.0f : 0.0f,
                enableOutline ? 1.0f : 0.0f
            );
            m_PostProcessingData.taaJitter = glm::vec4(target->taaCurrJitterUV, target->taaPrevJitterUV);
            m_PostProcessingData.taaReprojection = target->taaHistoryValid
                ? (target->taaPrevUnjitteredViewProj * glm::inverse(target->currUnjitteredViewProj))
                : glm::mat4(1.0f);
            m_PostProcessingData.projectionInv = glm::inverse(camera->GetProjection());
            m_PostProcessingData.enableDOF = lens.enabledDOF ? 1 : 0;
            m_PostProcessingData.focalLength = lens.focalLength;
            m_PostProcessingData.focalDistance = lens.focalDistance;
            m_PostProcessingData.fStop = lens.fStop;
            m_PostProcessingData.focusRange = lens.focusRange;
            m_PostProcessingData.blurAmount = lens.blurAmount;

            if (m_WorldEnvironment)
            {
                m_PostProcessingData.exposure = m_WorldEnvironment->exposure;
                m_PostProcessingData.gamma = m_WorldEnvironment->gamma;

                m_PostProcessingData.fogColor = m_WorldEnvironment->fogColor;
                m_PostProcessingData.fogDensity = m_WorldEnvironment->fogDensity;
                m_PostProcessingData.fogStart = m_WorldEnvironment->fogStart;
                m_PostProcessingData.fogEnd = m_WorldEnvironment->fogEnd;
            }
            else
            {
                m_PostProcessingData.exposure = 1.0f;
                m_PostProcessingData.gamma = 2.2f;
                m_PostProcessingData.fogDensity = 0.0f;
            }

            // Pack active overlay presence bits into padding_fog (bit3=mask enabled, bit0=UI, bit1=Debug, bit2=Gizmo)
            // so composite.pixel.hlsl skips full-screen texture fetches for inactive overlay passes.
            const bool hasGizmo = (gizmoTexture != nullptr);
            uint32_t overlayMask = 8u;
            if (hasUI) overlayMask |= 1u;
            if (hasDebug) overlayMask |= 2u;
            if (hasGizmo) overlayMask |= 4u;
            m_PostProcessingData.padding_fog = static_cast<float>(overlayMask);
        }

        m_CompositePostProcessBuffer.SetData(&m_PostProcessingData, sizeof(m_PostProcessingData));

        auto isTextureReady = [](const Ref<Texture> &tex) -> bool
        {
            return tex && tex->GetHandle() && tex->GetShaderResourceView() && tex->GetCurrentLayout() != nri::Layout::UNDEFINED;
        };

        const uint32_t previousHistoryIndex = static_cast<uint32_t>((m_TAAFrameIndex ^ 1u) & 1u);
        Ref<Texture> rawTaaHistory = target->taaHistoryRT[previousHistoryIndex]
            ? target->taaHistoryRT[previousHistoryIndex]->GetColorAttachment(0)
            : nullptr;
        Ref<Texture> taaHistoryTexture = (target->taaHistoryValid && isTextureReady(rawTaaHistory))
            ? rawTaaHistory
            : Renderer::GetBlackTexture();

        Ref<GraphicsPipeline> compositePipeline = GetCompositePSO(compositeFramebuffer, nri::FillMode::SOLID);
        if (!compositePipeline || !compositePipeline->GetHandle())
            return;

        Ref<BindingSet> bindingSet = GetOrCreateCompositeBindingSet(compositePipeline->GetPipelineLayout(), target,
            edgeTexture, bloomTexture, ssaoTexture, taaHistoryTexture, gizmoTexture, m_CompositePostProcessBuffer, m_CompositeSampler, msaaResolved);
        if (!bindingSet || !bindingSet->GetHandle())
            return;

        auto isDepthFormat = [](nri::Format format) -> bool
        {
            return format == nri::Format::D16_UNORM || format == nri::Format::D32_SFLOAT ||
                   format == nri::Format::D24_UNORM_S8_UINT || format == nri::Format::D32_SFLOAT_S8_UINT;
        };

        auto hasStencil = [](nri::Format format) -> bool
        {
            return format == nri::Format::D24_UNORM_S8_UINT || format == nri::Format::D32_SFLOAT_S8_UINT;
        };

        std::array<nri::TextureBarrierDesc, 10> batchedBarriers{};
        std::array<Ref<Texture>, 10> batchedTextures{};
        uint32_t batchedCount = 0;
        auto queueTransitionToSRV = [&](Ref<Texture> tex)
        {
            if (tex && tex->GetHandle()
                && tex->GetCurrentLayout() != nri::Layout::UNDEFINED
                && tex->GetCurrentLayout() != nri::Layout::SHADER_RESOURCE
                && batchedCount < batchedBarriers.size())
            {
                for (uint32_t i = 0; i < batchedCount; ++i)
                {
                    if (batchedBarriers[i].texture == tex->GetHandle())
                        return;
                }
                nri::TextureBarrierDesc &b = batchedBarriers[batchedCount];
                b = {};
                b.texture = tex->GetHandle();
                b.before = { tex->GetCurrentAccess(), tex->GetCurrentLayout(), tex->GetCurrentStages() };
                b.after = { nri::AccessBits::SHADER_RESOURCE, nri::Layout::SHADER_RESOURCE, nri::StageBits::FRAGMENT_SHADER };
                b.mipOffset = 0;
                b.mipNum = nri::REMAINING;
                b.layerOffset = 0;
                b.layerNum = nri::REMAINING;
                b.planes = isDepthFormat(tex->GetFormat())
                    ? (hasStencil(tex->GetFormat()) ? (nri::PlaneBits::DEPTH | nri::PlaneBits::STENCIL) : nri::PlaneBits::DEPTH)
                    : nri::PlaneBits::ALL;
                batchedTextures[batchedCount] = std::move(tex);
                ++batchedCount;
            }
        };

        const bool hasResolved = msaaResolved && target->sceneResolvedRT;
        Ref<Texture> compositeDepth = (target->sceneRT && target->sceneRT->GetDepthAttachment() && !hasResolved) ? target->sceneRT->GetDepthAttachment() : nullptr;
        Ref<Texture> compositeColor = hasResolved ? (target->sceneResolvedRT ? target->sceneResolvedRT->GetColorAttachment(0) : nullptr) : (target->sceneRT ? target->sceneRT->GetColorAttachment(0) : nullptr);
        Ref<Texture> compositeObjectID = (hasResolved && target->sceneResolvedRT && target->sceneResolvedRT->GetColorAttachmentCount() > 1)
            ? target->sceneResolvedRT->GetColorAttachment(1)
            : ((hasResolved && target->objectIdResolveRT)
                ? target->objectIdResolveRT->GetColorAttachment(0)
                : ((target->sceneRT && target->sceneRT->GetColorAttachmentCount() > 1) ? target->sceneRT->GetColorAttachment(1) : nullptr));
        Ref<Texture> compositeDebug = (target->debugRT ? target->debugRT->GetColorAttachment(0) : nullptr);
        Ref<Texture> compositeWidget = (target->widgetRT ? target->widgetRT->GetColorAttachment(0) : nullptr);

        queueTransitionToSRV(compositeColor);
        queueTransitionToSRV(compositeWidget);
        queueTransitionToSRV(edgeTexture);
        queueTransitionToSRV(bloomTexture);
        queueTransitionToSRV(ssaoTexture);
        queueTransitionToSRV(compositeDepth);
        queueTransitionToSRV(compositeDebug);
        queueTransitionToSRV(compositeObjectID);
        queueTransitionToSRV(taaHistoryTexture);
        queueTransitionToSRV(gizmoTexture);

        if (batchedCount > 0)
        {
            nri::BarrierDesc bd = {};
            bd.textures = batchedBarriers.data();
            bd.textureNum = batchedCount;
            DeviceManager::GetInstance()->GetCoreInterface().CmdBarrier(*cmd, bd);
            for (uint32_t i = 0; i < batchedCount; ++i)
            {
                batchedTextures[i]->SetCurrentState(batchedBarriers[i].after.layout, batchedBarriers[i].after.access, batchedBarriers[i].after.stages);
            }
        }

        const bool startedRendering = compositeFramebuffer && !compositeFramebuffer->IsRendering();
        if (startedRendering)
        {
            const bool hasDepth = compositeFramebuffer->HasDepthAttachment();
            if (hasDepth)
                compositeFramebuffer->SetClearDepthAttachment(1.0f, 0);
            compositeFramebuffer->BeginRendering(cmd, false, hasDepth, true);
        }

        const auto &nri = DeviceManager::GetInstance()->GetCoreInterface();
        nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::GRAPHICS, *compositePipeline->GetPipelineLayout());
        nri.CmdSetPipeline(*cmd, *compositePipeline->GetHandle());

        nri::SetDescriptorSetDesc setDesc = { 0, bindingSet->GetHandle(), nri::BindPoint::GRAPHICS };
        nri.CmdSetDescriptorSet(*cmd, setDesc);

        nri::VertexBufferDesc vbDesc = {};
        vbDesc.buffer = m_CompositeVertexBuffer->GetHandle();
        vbDesc.offset = 0;
        vbDesc.stride = sizeof(VertexScreen);
        nri.CmdSetVertexBuffers(*cmd, 0, &vbDesc, 1);

        nri::DrawDesc drawDesc = {};
        drawDesc.instanceNum = 1;
        drawDesc.vertexNum = 6;
        nri.CmdDraw(*cmd, drawDesc);

        if (startedRendering)
            compositeFramebuffer->EndRendering(cmd);
    }

    Ref<Texture> SceneRenderer::GetCascadedShadowMapDepthTexture()
    {
        FrameContext *frameContext = Renderer::GetCurrentFrameContext();
        return m_CascadedShadowMap ? m_CascadedShadowMap->GetDepthTexture(frameContext->frameIndexInFlight) : nullptr;
    }

    Ref<CascadedShadowMap> SceneRenderer::GetCascadedShadowMap()
    {
        return m_CascadedShadowMap;
    }

    Ref<Texture> SceneRenderer::GetEnvironmentMapColorTexture()
    {
        if (!m_WorldEnvironment || !m_WorldEnvironment->environment)
            return nullptr;

        if (m_WorldEnvironment->skyType == SkyType::ProceduralSky)
        {
            Ref<ProceduralSky> proceduralSky = m_WorldEnvironment->environment->GetProceduralSky();
            if (proceduralSky && proceduralSky->GetSkyViewLUT())
                return proceduralSky->GetSkyViewLUT();
        }

        return m_WorldEnvironment->environment->GetHDRTexture();
    }

    void SceneRenderer::SetFillMode(nri::FillMode mode)
    {
        sceneRenderSettings.fillMode = mode;

        // Recreate pipelines

        // ANIMATED
        m_AnimatedPSOCache.clear();
        m_TransparentAnimatedPSOCache.clear();
        m_AnimatedCSMPSOCache.clear();

        // STATIC
        m_StaticPSOCache.clear();
        m_TransparentStaticPSOCache.clear();
        m_StaticCSMPSOCache.clear();

        // ENV & Debug
        m_EnvironmentPSOCache.clear();
        m_CompositePSOCache.clear();
        m_DebugGridPSOCache.clear();

        m_CompositePSOCache.clear();
        m_DebugGridPSOCache.clear();

        m_CompositeBindingSetCache.clear();
        m_DebugGridBindingSetCache.clear();

        // m_Renderer2D->SetFillMode(mode);
    }

    void SceneRenderer::SetSelectedEntity(const Entity &entity)
    {
        const uint32_t objectID = static_cast<uint32_t>(static_cast<uint64_t>(entity.GetUUID()));
        const auto it = std::ranges::find_if(m_SelectedEntities, [&](const uint32_t id)
        {
            return id == objectID;
        });

        // push back if not found
        if (it == m_SelectedEntities.end())
        {
            m_SelectedEntities.push_back(objectID);
        }
    }

    void SceneRenderer::UnselectEntity(const Entity &entity)
    {
        const uint32_t objectID = static_cast<uint32_t>(static_cast<uint64_t>(entity.GetUUID()));
        std::erase_if(m_SelectedEntities, [&objectID](uint32_t id)
        {
            return id == objectID;
        });
    }

    void SceneRenderer::ClearSelectedEntities()
    {
        m_SelectedEntities.clear();
    }

    // Helper to build a debug-grid pipeline per framebuffer (once)
    Ref<GraphicsPipeline> SceneRenderer::GetDebugGridPSO(RenderTarget *framebuffer)
    {
        if (!framebuffer)
            return nullptr;

        auto key = MakeFramebufferKey(framebuffer, nri::FillMode::SOLID);
        auto it = m_DebugGridPSOCache.find(key);
        if (it != m_DebugGridPSOCache.end())
        {
            return it->second;
        }

        const bool hasDepthAttachment = framebuffer->HasDepthAttachment();

        GraphicsPipelineParams params;
        params.enableBlend = true;
        params.srcBlend = nri::BlendFactor::SRC_ALPHA;
        params.destBlend = nri::BlendFactor::ONE_MINUS_SRC_ALPHA;
        params.srcBlendAlpha = nri::BlendFactor::ONE;
        params.destBlendAlpha = nri::BlendFactor::ONE_MINUS_SRC_ALPHA;
        params.enableDepthWrite = false;
        params.enableDepthTest = hasDepthAttachment;
        params.enableDepthStencil = false;
        params.fillMode = nri::FillMode::SOLID;
        params.cullMode = nri::CullMode::NONE;
        params.depthFunc = nri::CompareOp::LESS_EQUAL;

        BindingLayoutDesc bindingLayoutDesc;
        bindingLayoutDesc.SetRegisterSpace(0);
        bindingLayoutDesc.SetVisibility(nri::StageBits::ALL);
        bindingLayoutDesc.AddItem(BindingLayoutItem::VolatileConstantBuffer(0));
        bindingLayoutDesc.AddItem(BindingLayoutItem::VolatileConstantBuffer(1));

        Ref<Shader> vertexShader = Shader::Create("resources/shaders/infinite_grid.vertex.hlsl", UMBRA_SHADER_TYPE_VERTEX, false);
        Ref<Shader> pixelShader = Shader::Create("resources/shaders/infinite_grid.pixel.hlsl", UMBRA_SHADER_TYPE_PIXEL, false);

        auto gp = GraphicsPipeline::Create("Infinite Grid Pipeline");
        gp->SetShaders({ vertexShader, pixelShader })
            .AddBindingLayout(bindingLayoutDesc)
            .Build(framebuffer, params);

        m_DebugGridPSOCache.emplace(key, gp);
        return gp;
    }

    Ref<BindingSet> SceneRenderer::GetOrCreateDebugGridBindingSet(nri::PipelineLayout *pipelineLayout, const ConstantBuffer &cameraBuffer, const ConstantBuffer &gridBuffer)
    {
        DebugGridBindingKey key{ pipelineLayout, cameraBuffer.GetDescriptor(), gridBuffer.GetDescriptor() };
        auto it = m_DebugGridBindingSetCache.find(key);
        if (it != m_DebugGridBindingSetCache.end())
        {
            return it->second;
        }

        auto bindingSetDesc = BindingSetDesc();
        bindingSetDesc.AddItem(BindingSetItem::ConstantBuffer(0, cameraBuffer.GetDescriptor())); // volatile
        bindingSetDesc.AddItem(BindingSetItem::ConstantBuffer(1, gridBuffer.GetDescriptor())); // volatile

        Ref<BindingSet> bindingSet = BindingSet::Create("Debug Grid Binding Set", BindingSet::AllocateAndUpdate(pipelineLayout, 0, bindingSetDesc));
        LOG_ASSERT(bindingSet && bindingSet->GetHandle(), "[Debug Grid] Failed to create binding set");
        if (bindingSet && bindingSet->GetHandle())
        {
            m_DebugGridBindingSetCache.emplace(key, bindingSet);
        }

        return bindingSet;
    }

    Ref<GraphicsPipeline> SceneRenderer::GetOrCreateMeshPSO(
        std::unordered_map<FramebufferKey, Ref<GraphicsPipeline>, FramebufferKeyHash> &cache,
        RenderTarget *framebuffer,
        nri::FillMode fillMode,
        nri::CullMode cullMode,
        const char *vertexShaderPath,
        const char *pixelShaderPath,
        EBindingLayout meshLayout,
        bool transparent,
        bool depthWrite)
    {
        if (!framebuffer)
            return nullptr;

        auto key = MakeFramebufferKey(framebuffer, fillMode, cullMode);
        auto it = cache.find(key);
        if (it != cache.end())
        {
            return it->second;
        }

        const bool hasDepthAttachment = framebuffer->HasDepthAttachment();

        GraphicsPipelineParams params;
        params.enableBlend = transparent;
        params.enableDepthTest = hasDepthAttachment;
        params.enableDepthStencil = false;
        params.fillMode = fillMode;
        params.cullMode = cullMode;
        params.depthFunc = nri::CompareOp::LESS_EQUAL;

        if (transparent)
        {
            params.srcBlend = nri::BlendFactor::SRC_ALPHA;
            params.destBlend = nri::BlendFactor::ONE_MINUS_SRC_ALPHA;
            params.srcBlendAlpha = nri::BlendFactor::ONE;
            params.destBlendAlpha = nri::BlendFactor::ONE_MINUS_SRC_ALPHA;
            params.enableDepthWrite = false;
        }
        else
        {
            params.enableDepthWrite = hasDepthAttachment && depthWrite;
        }

        Ref<Shader> vertexShader = Shader::Create(vertexShaderPath, UMBRA_SHADER_TYPE_VERTEX, false);
        Ref<Shader> pixelShader = Shader::Create(pixelShaderPath, UMBRA_SHADER_TYPE_PIXEL, false);

        auto gp = GraphicsPipeline::Create("Mesh Pipeline");
        gp->SetShaders({ vertexShader, pixelShader })
            .AddBindingLayout(Renderer::GetBindingLayout(meshLayout))
            .AddBindingLayout(Renderer::GetBindingLayout(EBindingLayout::MATERIAL))
            .AddBindingLayout(BindlessSystem::GetBindingLayout())
            .Build(framebuffer, params);

        cache.emplace(key, gp);
        return gp;
    }

    Ref<GraphicsPipeline> SceneRenderer::GetOrCreateCMSPSO(
        std::unordered_map<FramebufferKey, Ref<GraphicsPipeline>, FramebufferKeyHash> &cache,
        RenderTarget *framebuffer, const char *vertexShaderPath, const char *pixelShaderPath,
        EBindingLayout meshLayout)
    {
        if (!framebuffer)
            return nullptr;

        auto key = MakeFramebufferKey(framebuffer, nri::FillMode::SOLID);
        auto it = cache.find(key);
        if (it != cache.end())
        {
            return it->second;
        }

        GraphicsPipelineParams params;
        params.enableDepthWrite = true;
        params.enableDepthTest = true;
        params.enableDepthClip = false;
        params.depthFunc = nri::CompareOp::LESS;
        params.cullMode = nri::CullMode::NONE;
        params.fillMode = nri::FillMode::SOLID;

        Ref<Shader> vertexShader = Shader::Create(vertexShaderPath, UMBRA_SHADER_TYPE_VERTEX, false);
        (void)pixelShaderPath;

        Ref<GraphicsPipeline> pipeline = GraphicsPipeline::Create("CSM Shadow Pipeline");
        pipeline->SetShaders({ vertexShader })
            .AddBindingLayout(Renderer::GetBindingLayout(meshLayout))
            .Build(framebuffer, params);

        if (pipeline)
        {
            cache.emplace(key, pipeline);
        }

        return pipeline;
    }

    // Helper to build a geometry pipeline for a framebuffer (once) and cache it.
    Ref<GraphicsPipeline> SceneRenderer::GetAnimatedPSO(RenderTarget *framebuffer, nri::FillMode fillMode, nri::CullMode cullMode, bool masked)
    {
        auto &cache = masked
            ? (m_ColorPassDepthReadOnly ? m_AnimatedMaskedReadOnlyDepthPSOCache : m_AnimatedMaskedPSOCache)
            : (m_ColorPassDepthReadOnly ? m_AnimatedReadOnlyDepthPSOCache : m_AnimatedPSOCache);
        const char *ps = masked ? "resources/shaders/mesh_anim.pixel.hlsl" : "resources/shaders/mesh_anim_opaque.pixel.hlsl";
        return GetOrCreateMeshPSO(cache, framebuffer, fillMode, cullMode,
            "resources/shaders/mesh_anim.vertex.hlsl", ps,
            EBindingLayout::MESH_ANIM, false, !m_ColorPassDepthReadOnly);
    }

    Ref<GraphicsPipeline> SceneRenderer::GetAnimatedTransparentPSO(RenderTarget *framebuffer, nri::FillMode fillMode, nri::CullMode cullMode)
    {
        return GetOrCreateMeshPSO(m_TransparentAnimatedPSOCache, framebuffer, fillMode, cullMode,
            "resources/shaders/mesh_anim.vertex.hlsl", "resources/shaders/mesh_anim.pixel.hlsl",
            EBindingLayout::MESH_ANIM, true);
    }

    Ref<GraphicsPipeline> SceneRenderer::GetStaticPSO(RenderTarget *framebuffer, nri::FillMode fillMode, nri::CullMode cullMode, bool masked)
    {
        auto &cache = masked
            ? (m_ColorPassDepthReadOnly ? m_StaticMaskedReadOnlyDepthPSOCache : m_StaticMaskedPSOCache)
            : (m_ColorPassDepthReadOnly ? m_StaticReadOnlyDepthPSOCache : m_StaticPSOCache);
        const char *ps = masked ? "resources/shaders/mesh_static.pixel.hlsl" : "resources/shaders/mesh_static_opaque.pixel.hlsl";
        return GetOrCreateMeshPSO(cache, framebuffer, fillMode, cullMode,
            "resources/shaders/mesh_static.vertex.hlsl", ps,
            EBindingLayout::MESH_STATIC, false, !m_ColorPassDepthReadOnly);
    }

    Ref<GraphicsPipeline> SceneRenderer::GetStaticTransparentPSO(RenderTarget *framebuffer, nri::FillMode fillMode, nri::CullMode cullMode)
    {
        return GetOrCreateMeshPSO(m_TransparentStaticPSOCache, framebuffer, fillMode, cullMode,
            "resources/shaders/mesh_static.vertex.hlsl", "resources/shaders/mesh_static.pixel.hlsl",
            EBindingLayout::MESH_STATIC, true);
    }

    Ref<GraphicsPipeline> SceneRenderer::GetTerrainPSO(RenderTarget *framebuffer, nri::FillMode fillMode, nri::CullMode cullMode)
    {
        auto &cache = m_ColorPassDepthReadOnly ? m_TerrainReadOnlyDepthPSOCache : m_TerrainPSOCache;
        return GetOrCreateMeshPSO(cache, framebuffer, fillMode, cullMode,
            "resources/shaders/mesh_static.vertex.hlsl", "resources/shaders/terrain_opaque.pixel.hlsl",
            EBindingLayout::MESH_STATIC, false, !m_ColorPassDepthReadOnly);
    }

    Ref<GraphicsPipeline> SceneRenderer::GetOrCreateSelectMeshPSO(
        std::unordered_map<FramebufferKey, Ref<GraphicsPipeline>, FramebufferKeyHash> &cache,
        RenderTarget *framebuffer, nri::FillMode fillMode,
        const char *vertexShaderPath, const char *pixelShaderPath,
        EBindingLayout meshLayout)
    {
        if (!framebuffer)
            return nullptr;

        auto key = MakeFramebufferKey(framebuffer, fillMode);
        auto it = cache.find(key);
        if (it != cache.end())
        {
            return it->second;
        }

        GraphicsPipelineParams params;
        params.enableBlend = false;
        params.enableDepthTest = false;
        params.enableDepthWrite = false;
        params.enableDepthStencil = false;
        params.fillMode = fillMode;
        params.depthFunc = nri::CompareOp::ALWAYS;
        params.cullMode = nri::CullMode::FRONT;
        params.colorWriteMask[0] = nri::ColorWriteBits::NONE;

        Ref<Shader> vertexShader = Shader::Create(vertexShaderPath, UMBRA_SHADER_TYPE_VERTEX, false);
        Ref<Shader> pixelShader = Shader::Create(pixelShaderPath, UMBRA_SHADER_TYPE_PIXEL, false);

        auto gp = GraphicsPipeline::Create("Mesh Select Pipeline");
        gp->SetShaders({ vertexShader, pixelShader })
            .AddBindingLayout(Renderer::GetBindingLayout(meshLayout))
            .AddBindingLayout(Renderer::GetBindingLayout(EBindingLayout::MATERIAL))
            .AddBindingLayout(BindlessSystem::GetBindingLayout())
            .Build(framebuffer, params);

        cache.emplace(key, gp);
        return gp;
    }

    Ref<GraphicsPipeline> SceneRenderer::GetStaticSelectPSO(RenderTarget *framebuffer, nri::FillMode fillMode)
    {
        return GetOrCreateSelectMeshPSO(m_SelectStaticPSOCache, framebuffer, fillMode,
            "resources/shaders/mesh_static.vertex.hlsl", "resources/shaders/mesh_static.pixel.hlsl",
            EBindingLayout::MESH_STATIC);
    }

    Ref<GraphicsPipeline> SceneRenderer::GetAnimatedSelectPSO(RenderTarget *framebuffer, nri::FillMode fillMode)
    {
        return GetOrCreateSelectMeshPSO(m_SelectAnimatedPSOCache, framebuffer, fillMode,
            "resources/shaders/mesh_anim.vertex.hlsl", "resources/shaders/mesh_anim.pixel.hlsl",
            EBindingLayout::MESH_ANIM);
    }

    void SceneRenderer::RenderSelectedEntitiesIDOverlay(nri::CommandBuffer *cmd, ICamera *camera, FrameContext *frameContext, RenderTarget *framebuffer, std::unordered_set<Material *> &uploadedMaterialsThisPass)
    {
        if (m_SelectedEntities.empty() || !m_Scene || !framebuffer)
            return;

        IGN_PROFILE_FUNCTION();

        auto staticSelectPSO = GetStaticSelectPSO(framebuffer, sceneRenderSettings.fillMode);
        auto animatedSelectPSO = GetAnimatedSelectPSO(framebuffer, sceneRenderSettings.fillMode);

        const auto &nri = DeviceManager::GetInstance()->GetCoreInterface();
        const bool startedRendering = !framebuffer->IsRendering();
        if (startedRendering)
        {
            framebuffer->SetClearColorAttachmentFloat(glm::vec4(0.0f), 0);
            if (framebuffer->GetColorAttachmentCount() > 1)
                framebuffer->SetClearColorAttachmentUint(0xFFFFFFFFu, 1);
            framebuffer->BeginRendering(cmd, true, false);
        }

        // 1. Draw selected static meshes
        auto staticMeshView = m_Scene->registry->view<TransformComponent, RenderingComponent, StaticMeshComponent>();
        for (entt::entity e : staticMeshView)
        {
            const uint32_t objectID = static_cast<uint32_t>(static_cast<uint64_t>(m_Scene->registry->get<IDComponent>(e).uuid));
            if (std::ranges::find(m_SelectedEntities, objectID) == m_SelectedEntities.end())
                continue;

            const auto &[tr, rc, smc] = staticMeshView.get<TransformComponent, RenderingComponent, StaticMeshComponent>(e);
            if (!rc.visible || smc.handle == AssetHandle(0))
                continue;

            auto staticMesh = ResolveAsset<StaticMesh>(smc.handle);
            if (!staticMesh)
                continue;

            auto cacheIt = m_EntityObjectIndexCache.find(e);
            if (cacheIt == m_EntityObjectIndexCache.end())
                continue;

            const auto &instances = staticMesh->GetMeshInstances();
            for (size_t idx = 0; idx < instances.size(); ++idx)
            {
                if (idx >= cacheIt->second.size())
                    break;

                auto &meshInstance = instances[idx];
                auto &primitive = meshInstance->GetPrimitive();
                if (!primitive || !primitive->vertexBuffer || !primitive->indexBuffer)
                    continue;

                const uint32_t objectIndex = cacheIt->second[idx];

                // Pre-allocate instance index BEFORE setting graphics state to avoid buffer write inside render pass
                uint32_t baseOffset = frameContext->instanceIndexAllocator.Allocate(cmd, &objectIndex, 1);

                const AssetHandle matHandle = smc.ResolveMaterialHandle(idx, meshInstance->GetMaterialAssetHandle());
                Ref<Material> material = ResolveMeshMaterial(matHandle);
                if (material && uploadedMaterialsThisPass.insert(material.get()).second)
                {
                    material->UploadToGpu(cmd);
                }

                const Ref<BindingSet> materialBindingSet = (material && material->GetBindingSet())
                    ? material->GetBindingSet()
                    : m_RuntimeMaterial->GetBindingSet();

                if (!materialBindingSet || !staticSelectPSO || !staticSelectPSO->GetHandle())
                    continue;

                nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::GRAPHICS, *staticSelectPSO->GetPipelineLayout());
                nri.CmdSetPipeline(*cmd, *staticSelectPSO->GetHandle());

                nri::SetDescriptorSetDesc set0 = { 0, frameContext->staticMeshBindingSet->GetHandle(), nri::BindPoint::GRAPHICS };
                nri::SetDescriptorSetDesc set1 = { 1, materialBindingSet->GetHandle(), nri::BindPoint::GRAPHICS };
                nri::SetDescriptorSetDesc set2 = { 2, BindlessSystem::GetDescriptorSet(), nri::BindPoint::GRAPHICS };
                nri.CmdSetDescriptorSet(*cmd, set0);
                nri.CmdSetDescriptorSet(*cmd, set1);
                nri.CmdSetDescriptorSet(*cmd, set2);

                nri::VertexBufferDesc vbDesc = {};
                vbDesc.buffer = primitive->vertexBuffer->GetHandle();
                vbDesc.offset = 0;
                vbDesc.stride = sizeof(VertexMeshStatic);
                nri.CmdSetVertexBuffers(*cmd, 0, &vbDesc, 1);
                nri.CmdSetIndexBuffer(*cmd, *primitive->indexBuffer->GetHandle(), 0, nri::IndexType::UINT32);

                nri::SetRootConstantsDesc rootConstDesc = {};
                rootConstDesc.rootConstantIndex = 0;
                rootConstDesc.data = &baseOffset;
                rootConstDesc.size = sizeof(baseOffset);
                rootConstDesc.offset = 0;
                rootConstDesc.bindPoint = nri::BindPoint::GRAPHICS;
                nri.CmdSetRootConstants(*cmd, rootConstDesc);

                nri::DrawIndexedDesc drawDesc = {};
                drawDesc.indexNum = primitive->indexBuffer->GetCount();
                drawDesc.instanceNum = 1;
                nri.CmdDrawIndexed(*cmd, drawDesc);
            }
        }

        // 2. Draw selected skeletal meshes
        auto skelMeshView = m_Scene->registry->view<TransformComponent, RenderingComponent, SkeletalMeshComponent>();
        for (entt::entity e : skelMeshView)
        {
            const uint32_t objectID = static_cast<uint32_t>(static_cast<uint64_t>(m_Scene->registry->get<IDComponent>(e).uuid));
            if (std::ranges::find(m_SelectedEntities, objectID) == m_SelectedEntities.end())
                continue;

            const auto &[tr, rc, smc] = skelMeshView.get<TransformComponent, RenderingComponent, SkeletalMeshComponent>(e);
            if (!rc.visible || smc.handle == AssetHandle(0))
                continue;

            auto skeletalMesh = ResolveAsset<SkeletalMesh>(smc.handle);
            if (!skeletalMesh)
                continue;

            auto cacheIt = m_EntityObjectIndexCache.find(e);
            if (cacheIt == m_EntityObjectIndexCache.end())
                continue;

            const auto &instances = skeletalMesh->GetMeshInstances();
            for (size_t idx = 0; idx < instances.size(); ++idx)
            {
                if (idx >= cacheIt->second.size())
                    break;

                auto &meshInstance = instances[idx];
                auto &primitive = meshInstance->GetPrimitive();
                if (!primitive || !primitive->vertexBuffer || !primitive->indexBuffer)
                    continue;

                const uint32_t objectIndex = cacheIt->second[idx];

                const AssetHandle matHandle = smc.ResolveMaterialHandle(idx, meshInstance->GetMaterialAssetHandle());
                Ref<Material> material = ResolveMeshMaterial(matHandle);
                if (material && uploadedMaterialsThisPass.insert(material.get()).second)
                {
                    material->UploadToGpu(cmd);
                }

                const Ref<BindingSet> materialBindingSet = (material && material->GetBindingSet())
                    ? material->GetBindingSet()
                    : m_RuntimeMaterial->GetBindingSet();

                if (!materialBindingSet || !animatedSelectPSO || !animatedSelectPSO->GetHandle())
                    continue;

                nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::GRAPHICS, *animatedSelectPSO->GetPipelineLayout());
                nri.CmdSetPipeline(*cmd, *animatedSelectPSO->GetHandle());

                nri::SetDescriptorSetDesc set0 = { 0, frameContext->animatedBindingSet->GetHandle(), nri::BindPoint::GRAPHICS };
                nri::SetDescriptorSetDesc set1 = { 1, materialBindingSet->GetHandle(), nri::BindPoint::GRAPHICS };
                nri::SetDescriptorSetDesc set2 = { 2, BindlessSystem::GetDescriptorSet(), nri::BindPoint::GRAPHICS };
                nri.CmdSetDescriptorSet(*cmd, set0);
                nri.CmdSetDescriptorSet(*cmd, set1);
                nri.CmdSetDescriptorSet(*cmd, set2);

                nri::VertexBufferDesc vbDesc = {};
                vbDesc.buffer = primitive->vertexBuffer->GetHandle();
                vbDesc.offset = 0;
                vbDesc.stride = sizeof(VertexMeshAnim);
                nri.CmdSetVertexBuffers(*cmd, 0, &vbDesc, 1);
                nri.CmdSetIndexBuffer(*cmd, *primitive->indexBuffer->GetHandle(), 0, nri::IndexType::UINT32);

                nri::SetRootConstantsDesc rootConstDesc = {};
                rootConstDesc.rootConstantIndex = 0;
                rootConstDesc.data = &objectIndex;
                rootConstDesc.size = sizeof(objectIndex);
                rootConstDesc.offset = 0;
                rootConstDesc.bindPoint = nri::BindPoint::GRAPHICS;
                nri.CmdSetRootConstants(*cmd, rootConstDesc);

                nri::DrawIndexedDesc drawDesc = {};
                drawDesc.indexNum = primitive->indexBuffer->GetCount();
                drawDesc.instanceNum = 1;
                nri.CmdDrawIndexed(*cmd, drawDesc);
            }

            // Socket attachments
            if (skeletalMesh && skeletalMesh->GetSkeletonHandle() != AssetHandle(0))
            {
                Ref<Skeleton> skeleton = ResolveAsset<Skeleton>(skeletalMesh->GetSkeletonHandle());
                if (skeleton)
                {
                    for (const auto &[socketName, attachedMeshHandle] : smc.socketAttachments)
                    {
                        if (attachedMeshHandle == AssetHandle(0))
                            continue;

                        auto attachedMeshAsset = ResolveAsset<Asset>(attachedMeshHandle);
                        if (!attachedMeshAsset)
                            continue;

                        auto attachedStaticMesh = std::dynamic_pointer_cast<StaticMesh>(attachedMeshAsset);
                        if (attachedStaticMesh)
                        {
                            auto socketCacheIt = m_SocketObjectIndexCache.find(std::make_pair(e, socketName));
                            if (socketCacheIt == m_SocketObjectIndexCache.end())
                                continue;

                            const auto &attachedInstances = attachedStaticMesh->GetMeshInstances();
                            for (size_t attIdx = 0; attIdx < attachedInstances.size(); ++attIdx)
                            {
                                if (attIdx >= socketCacheIt->second.size())
                                    break;

                                auto &meshInstance = attachedInstances[attIdx];
                                auto &primitive = meshInstance->GetPrimitive();
                                if (!primitive || !primitive->vertexBuffer || !primitive->indexBuffer)
                                    continue;

                                const uint32_t objectIndex = socketCacheIt->second[attIdx];
                                uint32_t baseOffset = frameContext->instanceIndexAllocator.Allocate(cmd, &objectIndex, 1);

                                Ref<Material> material = ResolveMeshMaterial(meshInstance->GetMaterialAssetHandle());
                                if (material && uploadedMaterialsThisPass.insert(material.get()).second)
                                {
                                    material->UploadToGpu(cmd);
                                }

                                const Ref<BindingSet> materialBindingSet = (material && material->GetBindingSet())
                                    ? material->GetBindingSet()
                                    : m_RuntimeMaterial->GetBindingSet();

                                if (!materialBindingSet || !staticSelectPSO || !staticSelectPSO->GetHandle())
                                    continue;

                                nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::GRAPHICS, *staticSelectPSO->GetPipelineLayout());
                                nri.CmdSetPipeline(*cmd, *staticSelectPSO->GetHandle());

                                nri::SetDescriptorSetDesc set0 = { 0, frameContext->staticMeshBindingSet->GetHandle(), nri::BindPoint::GRAPHICS };
                                nri::SetDescriptorSetDesc set1 = { 1, materialBindingSet->GetHandle(), nri::BindPoint::GRAPHICS };
                                nri::SetDescriptorSetDesc set2 = { 2, BindlessSystem::GetDescriptorSet(), nri::BindPoint::GRAPHICS };
                                nri.CmdSetDescriptorSet(*cmd, set0);
                                nri.CmdSetDescriptorSet(*cmd, set1);
                                nri.CmdSetDescriptorSet(*cmd, set2);

                                nri::VertexBufferDesc vbDesc = {};
                                vbDesc.buffer = primitive->vertexBuffer->GetHandle();
                                vbDesc.offset = 0;
                                vbDesc.stride = sizeof(VertexMeshStatic);
                                nri.CmdSetVertexBuffers(*cmd, 0, &vbDesc, 1);
                                nri.CmdSetIndexBuffer(*cmd, *primitive->indexBuffer->GetHandle(), 0, nri::IndexType::UINT32);

                                nri::SetRootConstantsDesc rootConstDesc = {};
                                rootConstDesc.rootConstantIndex = 0;
                                rootConstDesc.data = &baseOffset;
                                rootConstDesc.size = sizeof(baseOffset);
                                rootConstDesc.offset = 0;
                                rootConstDesc.bindPoint = nri::BindPoint::GRAPHICS;
                                nri.CmdSetRootConstants(*cmd, rootConstDesc);

                                nri::DrawIndexedDesc drawDesc = {};
                                drawDesc.indexNum = primitive->indexBuffer->GetCount();
                                drawDesc.instanceNum = 1;
                                nri.CmdDrawIndexed(*cmd, drawDesc);
                            }
                        }
                    }
                }
            }
        }

        // 3. Draw selected terrain
        auto terrainView = m_Scene->registry->view<TransformComponent, RenderingComponent, TerrainComponent>();
        for (entt::entity e : terrainView)
        {
            const uint32_t objectID = static_cast<uint32_t>(static_cast<uint64_t>(m_Scene->registry->get<IDComponent>(e).uuid));
            if (std::ranges::find(m_SelectedEntities, objectID) == m_SelectedEntities.end())
                continue;

            const auto &[tr, rc, tc] = terrainView.get<TransformComponent, RenderingComponent, TerrainComponent>(e);
            if (!rc.visible)
                continue;

            auto cacheIt = m_EntityObjectIndexCache.find(e);
            if (cacheIt == m_EntityObjectIndexCache.end() || cacheIt->second.empty())
                continue;

            const uint32_t objectIndex = cacheIt->second[0];

            Ref<Material> material = ResolveAsset<Material>(tc.materialHandle);
            if (material && uploadedMaterialsThisPass.insert(material.get()).second)
            {
                material->UploadToGpu(cmd);
            }

            const Ref<BindingSet> materialBindingSet = (material && material->GetBindingSet())
                ? material->GetBindingSet()
                : m_RuntimeMaterial->GetBindingSet();

            if (!materialBindingSet || !staticSelectPSO || !staticSelectPSO->GetHandle())
                continue;

            for (size_t idx = 0; idx < tc.chunks.size(); ++idx)
            {
                auto &chunk = tc.chunks[idx];
                if (!chunk.primitive || !chunk.primitive->vertexBuffer || !chunk.primitive->indexBuffer)
                    continue;

                const uint32_t lod = std::min(chunk.activeLod, kMaxTerrainLods - 1u);
                const Ref<IndexBuffer> &ib = chunk.lodIndexBuffers[lod] ? chunk.lodIndexBuffers[lod] : chunk.primitive->indexBuffer;
                const uint32_t idxCount = chunk.lodIndexBuffers[lod] ? chunk.lodIndexCounts[lod] : chunk.primitive->indexBuffer->GetCount();

                uint32_t baseOffset = frameContext->instanceIndexAllocator.Allocate(cmd, &objectIndex, 1);

                nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::GRAPHICS, *staticSelectPSO->GetPipelineLayout());
                nri.CmdSetPipeline(*cmd, *staticSelectPSO->GetHandle());

                nri::SetDescriptorSetDesc set0 = { 0, frameContext->staticMeshBindingSet->GetHandle(), nri::BindPoint::GRAPHICS };
                nri::SetDescriptorSetDesc set1 = { 1, materialBindingSet->GetHandle(), nri::BindPoint::GRAPHICS };
                nri::SetDescriptorSetDesc set2 = { 2, BindlessSystem::GetDescriptorSet(), nri::BindPoint::GRAPHICS };
                nri.CmdSetDescriptorSet(*cmd, set0);
                nri.CmdSetDescriptorSet(*cmd, set1);
                nri.CmdSetDescriptorSet(*cmd, set2);

                nri::VertexBufferDesc vbDesc = {};
                vbDesc.buffer = chunk.primitive->vertexBuffer->GetHandle();
                vbDesc.offset = 0;
                vbDesc.stride = sizeof(VertexMeshStatic);
                nri.CmdSetVertexBuffers(*cmd, 0, &vbDesc, 1);
                nri.CmdSetIndexBuffer(*cmd, *ib->GetHandle(), 0, nri::IndexType::UINT32);

                nri::SetRootConstantsDesc rootConstDesc = {};
                rootConstDesc.rootConstantIndex = 0;
                rootConstDesc.data = &baseOffset;
                rootConstDesc.size = sizeof(baseOffset);
                rootConstDesc.offset = 0;
                rootConstDesc.bindPoint = nri::BindPoint::GRAPHICS;
                nri.CmdSetRootConstants(*cmd, rootConstDesc);

                nri::DrawIndexedDesc drawDesc = {};
                drawDesc.indexNum = idxCount;
                drawDesc.instanceNum = 1;
                nri.CmdDrawIndexed(*cmd, drawDesc);
            }
        }

        if (startedRendering)
            framebuffer->EndRendering(cmd);

        // Particle Systems Pass (Selected outline mask)
        {
            auto particleView = m_Scene->registry->view<TransformComponent, RenderingComponent, ParticleSystemComponent>();
            for (entt::entity e : particleView)
            {
                const uint32_t objectID = static_cast<uint32_t>(static_cast<uint64_t>(m_Scene->registry->get<IDComponent>(e).uuid));
                if (std::ranges::find(m_SelectedEntities, objectID) == m_SelectedEntities.end())
                    continue;

                auto [tr, rc, pc] = particleView.get<TransformComponent, RenderingComponent, ParticleSystemComponent>(e);
                if (!rc.visible || !pc.isPlaying)
                    continue;

                if (pc.system)
                {
                    pc.system->Render(cmd, camera, framebuffer, pc.settings, objectID);
                }
            }
        }

        // 4. Draw selected 2D renderables (Circles, Quads/Sprites, Text)
        if (m_Renderer2D)
        {
            bool hasSelected2D = false;
            m_Renderer2D->Begin(cmd);

            auto circle2DView = m_Scene->registry->view<TransformComponent, RenderingComponent, Circle2DComponent>();
            for (entt::entity e : circle2DView)
            {
                const uint32_t objectID = static_cast<uint32_t>(static_cast<uint64_t>(m_Scene->registry->get<IDComponent>(e).uuid));
                if (std::ranges::find(m_SelectedEntities, objectID) == m_SelectedEntities.end())
                    continue;

                const auto &[tr, rc, circle] = m_Scene->registry->get<TransformComponent, RenderingComponent, Circle2DComponent>(e);
                if (!rc.visible)
                    continue;

                m_Renderer2D->DrawCircle(tr.world.GetMatrix(), circle.color, circle.thickness, circle.fade, objectID);
                hasSelected2D = true;
            }

            auto quad2DView = m_Scene->registry->view<TransformComponent, RenderingComponent, Sprite2DComponent>();
            for (entt::entity e : quad2DView)
            {
                const uint32_t objectID = static_cast<uint32_t>(static_cast<uint64_t>(m_Scene->registry->get<IDComponent>(e).uuid));
                if (std::ranges::find(m_SelectedEntities, objectID) == m_SelectedEntities.end())
                    continue;

                const auto &[tr, rc, sprite] = m_Scene->registry->get<TransformComponent, RenderingComponent, Sprite2DComponent>(e);
                if (!rc.visible)
                    continue;

                glm::vec2 uv0 = sprite.uv0;
                glm::vec2 uv1 = sprite.uv1;
                if (sprite.flipY)
                {
                    std::swap(uv0.y, uv1.y);
                }
                if (sprite.flipX)
                {
                    std::swap(uv0.x, uv1.x);
                }

                Ref<Material2D> mat2d = ResolveAsset<Material2D>(sprite.materialHandle);
                if (mat2d)
                {
                    Ref<Texture> texture = ResolveAsset<Texture>(mat2d->textureHandle);
                    m_Renderer2D->DrawQuad(tr.world.GetMatrix(), mat2d->data.baseColor,
                        mat2d->data.additiveColor, mat2d->data.type, texture, uv0, uv1,
                        mat2d->data.tilingFactor, objectID);
                }
                else
                {
                    Ref<Texture> texture = ResolveAsset<Texture>(sprite.handle);
                    m_Renderer2D->DrawQuad(tr.world.GetMatrix(), sprite.color,
                        texture, uv0, uv1, sprite.tilingFactor, objectID);
                }
                hasSelected2D = true;
            }

            auto textView = m_Scene->registry->view<TransformComponent, RenderingComponent, TextComponent>();
            for (entt::entity e : textView)
            {
                const uint32_t objectID = static_cast<uint32_t>(static_cast<uint64_t>(m_Scene->registry->get<IDComponent>(e).uuid));
                if (std::ranges::find(m_SelectedEntities, objectID) == m_SelectedEntities.end())
                    continue;

                const auto &[tr, rc, text] = m_Scene->registry->get<TransformComponent, RenderingComponent, TextComponent>(e);
                if (!rc.visible || text.screenSpace || text.text.empty())
                    continue;

                Ref<Font> font = text.fontHandle != AssetHandle(0) ? ResolveAsset<Font>(text.fontHandle) : Renderer::GetDefaultFont();
                if (!font || !font->IsReady())
                    continue;

                Ref<Texture> fontAtlas = font->GetAtlasTexture();
                if (!fontAtlas || !fontAtlas->IsReady())
                    continue;

                glm::vec4 textColor = text.color;
                if (text.material2dHandle != AssetHandle(0))
                {
                    if (auto material2d = ResolveAsset<Material2D>(text.material2dHandle))
                    {
                        textColor = text.color + material2d->data.baseColor;
                    }
                }

                m_Renderer2D->DrawString(text.text, font, textColor, tr.world.GetMatrix(), text.kerning, text.lineSpacing, objectID);
                hasSelected2D = true;
            }

            if (hasSelected2D)
            {
                m_Renderer2D->FlushSelect(framebuffer, frameContext->cameraBuffer);
            }
            m_Renderer2D->End();
        }
    }

    Ref<GraphicsPipeline> SceneRenderer::GetAnimatedCSMPSO()
    {
        RenderTarget *framebuffer = m_CascadedShadowMap->GetCascadeFramebuffer(0);
        return GetOrCreateCMSPSO(m_AnimatedCSMPSOCache, framebuffer,
            "resources/shaders/csm_anim.vertex.hlsl", "resources/shaders/csm.pixel.hlsl",
            EBindingLayout::MESH_ANIM);
    }

    Ref<GraphicsPipeline> SceneRenderer::GetStaticCSMPSO()
    {
        RenderTarget *framebuffer = m_CascadedShadowMap->GetCascadeFramebuffer(0);
        return GetOrCreateCMSPSO(m_StaticCSMPSOCache, framebuffer,
            "resources/shaders/csm_static.vertex.hlsl", "resources/shaders/csm.pixel.hlsl",
            EBindingLayout::MESH_STATIC);
    }

    // Helper to build an environment pipeline per framebuffer (once)
    Ref<GraphicsPipeline> SceneRenderer::GetEnvironmentPSO(RenderTarget *framebuffer, nri::FillMode fillMode)
    {
        auto key = MakeFramebufferKey(framebuffer, fillMode);
        auto it = m_EnvironmentPSOCache.find(key);
        if (it != m_EnvironmentPSOCache.end())
        {
            return it->second;
        }

        const bool hasDepthAttachment = framebuffer->HasDepthAttachment();

        GraphicsPipelineParams params;
        params.enableBlend = true;
        params.enableDepthWrite = false;
        params.enableDepthTest = hasDepthAttachment;
        params.enableDepthStencil = false;
        params.fillMode = fillMode;
        params.cullMode = nri::CullMode::FRONT;
        params.depthFunc = nri::CompareOp::LESS_EQUAL;

        Ref<Shader> vertexShader = Shader::Create("resources/shaders/skybox.vertex.hlsl", UMBRA_SHADER_TYPE_VERTEX, false);
        Ref<Shader> pixelShader = Shader::Create("resources/shaders/skybox.pixel.hlsl", UMBRA_SHADER_TYPE_PIXEL, false);

        auto gp = GraphicsPipeline::Create("Skybox Pipeline");
        gp->SetShaders({ vertexShader, pixelShader })
            .AddBindingLayout(Renderer::GetBindingLayout(EBindingLayout::ENVIRONMENT))
            .Build(framebuffer, params);

        m_EnvironmentPSOCache.emplace(key, gp);
        return gp;
    }

    // Helper to build a composite pipeline per framebuffer (once)
    Ref<GraphicsPipeline> SceneRenderer::GetCompositePSO(RenderTarget *framebuffer, nri::FillMode fillMode)
    {
        auto key = MakeFramebufferKey(framebuffer, fillMode, nri::CullMode::NONE);
        auto it = m_CompositePSOCache.find(key);

        if (it != m_CompositePSOCache.end())
        {
            return it->second;
        }

        // Binding layout
        BindingLayoutDesc layoutDesc = {};
        layoutDesc.SetRegisterSpace(0);
        layoutDesc.SetVisibility(nri::StageBits::ALL);
        layoutDesc.AddItem(BindingLayoutItem::TextureSRV(0)); // scene
        layoutDesc.AddItem(BindingLayoutItem::TextureSRV(1)); // ui
        layoutDesc.AddItem(BindingLayoutItem::TextureSRV(2)); // edge
        layoutDesc.AddItem(BindingLayoutItem::TextureSRV(3)); // bloom
        layoutDesc.AddItem(BindingLayoutItem::TextureSRV(4)); // ssao
        layoutDesc.AddItem(BindingLayoutItem::TextureSRV(5)); // depth
        layoutDesc.AddItem(BindingLayoutItem::TextureSRV(6)); // debug
        layoutDesc.AddItem(BindingLayoutItem::TextureSRV(7)); // objectID
        layoutDesc.AddItem(BindingLayoutItem::TextureSRV(8)); // TAA history
        layoutDesc.AddItem(BindingLayoutItem::TextureSRV(9)); // gizmo
        layoutDesc.AddItem(BindingLayoutItem::VolatileConstantBuffer(0)); // post-process params
        layoutDesc.AddItem(BindingLayoutItem::Sampler(0)); // sampler

        const bool hasDepthAttachment = framebuffer->HasDepthAttachment();

        GraphicsPipelineParams params;
        params.enableBlend = false;
        params.enableDepthWrite = hasDepthAttachment;
        params.enableDepthTest = hasDepthAttachment;
        params.enableDepthStencil = false;
        params.fillMode = fillMode;
        params.cullMode = nri::CullMode::NONE;

        // Create pipeline
        Ref<Shader> vertexShader = Shader::Create("resources/shaders/composite.vertex.hlsl", UMBRA_SHADER_TYPE_VERTEX, false);
        Ref<Shader> pixelShader = Shader::Create("resources/shaders/composite.pixel.hlsl", UMBRA_SHADER_TYPE_PIXEL, false);

        auto gp = GraphicsPipeline::Create("Composite Pipeline");
        gp->SetShaders({ vertexShader, pixelShader })
            .AddBindingLayout(layoutDesc)
            .Build(framebuffer, params);

        LOG_INFO("[Composite] Created new pipeline with forced shader recompilation");

        m_CompositePSOCache.emplace(key, gp);

        return gp;
    }

    Ref<GraphicsPipeline> SceneRenderer::GetObjectIdResolvePSO(RenderTarget *framebuffer)
    {
        auto key = MakeFramebufferKey(framebuffer, nri::FillMode::SOLID, nri::CullMode::NONE);
        auto it = m_ObjectIdResolvePSOCache.find(key);
        if (it != m_ObjectIdResolvePSOCache.end())
            return it->second;

        BindingLayoutDesc layoutDesc = {};
        layoutDesc.SetVisibility(nri::StageBits::ALL);
        layoutDesc.AddItem(BindingLayoutItem::TextureSRV(0)); // MSAA object-ID texture

        GraphicsPipelineParams params;
        params.enableBlend = false;
        params.enableDepthWrite = false;
        params.enableDepthTest = false;
        params.enableDepthStencil = false;
        params.fillMode = nri::FillMode::SOLID;
        params.cullMode = nri::CullMode::NONE;

        Ref<Shader> vertexShader = Shader::Create("resources/shaders/fxaa.vertex.hlsl", UMBRA_SHADER_TYPE_VERTEX, false);
        Ref<Shader> pixelShader = Shader::Create("resources/shaders/object_id_resolve.pixel.hlsl", UMBRA_SHADER_TYPE_PIXEL, false);

        Ref<GraphicsPipeline> gp = GraphicsPipeline::Create("ObjectIdResolvePass");
        gp->SetShaders({ vertexShader, pixelShader })
            .AddBindingLayout(layoutDesc)
            .Build(framebuffer, params);

        m_ObjectIdResolvePSOCache.emplace(key, gp);
        return gp;
    }

    void SceneRenderer::ObjectIdResolvePass(nri::CommandBuffer *cmd, Ref<CameraRenderTarget> target)
    {
        IGN_PROFILE_FUNCTION();

        if (!cmd || !target || !target->sceneRT || target->msaaSampleCount <= 1 || target->sceneRT->GetColorAttachmentCount() < 2)
            return;

        Ref<Texture> msaaObjectId = target->sceneRT->GetColorAttachment(1);
        if (!msaaObjectId || !msaaObjectId->GetHandle() || !msaaObjectId->GetShaderResourceView())
            return;

        const uint32_t width = static_cast<uint32_t>(std::max(target->sceneRT->GetWidth(), 1u));
        const uint32_t height = static_cast<uint32_t>(std::max(target->sceneRT->GetHeight(), 1u));
        if (!target->objectIdResolveRT)
        {
            RenderTargetCreateInfo createInfo = {};
            createInfo.width = width;
            createInfo.height = height;
            createInfo.sampleCount = 1;
            FramebufferAttachments objIdResolveAtt{ "[Scene Object ID Resolve]", nri::Format::R32_UINT, nri::Layout::COLOR_ATTACHMENT };
            objIdResolveAtt.allowHostReadback = true;
            createInfo.attachments = { objIdResolveAtt };
            target->objectIdResolveRT = RenderTarget::Create(createInfo, "[Scene Renderer] Object ID Resolve RT");
        }
        else if (target->objectIdResolveRT->GetWidth() != width || target->objectIdResolveRT->GetHeight() != height)
        {
            target->objectIdResolveRT->Resize(width, height);
        }

        RenderTarget *framebuffer = target->objectIdResolveRT.get();
        if (!framebuffer)
            return;

        Ref<GraphicsPipeline> pso = GetObjectIdResolvePSO(framebuffer);
        if (!pso || !pso->GetHandle())
            return;

        const auto &nri = DeviceManager::GetInstance()->GetCoreInterface();

        nri::PipelineLayout *layout = pso->GetPipelineLayout();
        FXAABindingKey bindKey{ layout, msaaObjectId->GetShaderResourceView() };
        Ref<BindingSet> bindingSet;
        if (auto it = m_FXAABindingSetCache.find(bindKey); it != m_FXAABindingSetCache.end())
        {
            bindingSet = it->second;
        }
        else
        {
            BindingSetDesc desc = BindingSetDesc().AddItem(BindingSetItem::TextureSRV(0, msaaObjectId->GetShaderResourceView()));
            bindingSet = BindingSet::Create("ObjectIdResolve Binding Set", BindingSet::AllocateAndUpdate(layout, 0, desc));
            m_FXAABindingSetCache.emplace(bindKey, bindingSet);
        }
        if (!bindingSet || !bindingSet->GetHandle())
            return;

        framebuffer->BeginRendering(cmd, false, false, true);

        nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::GRAPHICS, *layout);
        nri.CmdSetPipeline(*cmd, *pso->GetHandle());
        nri::SetDescriptorSetDesc setDesc = { 0, bindingSet->GetHandle(), nri::BindPoint::GRAPHICS };
        nri.CmdSetDescriptorSet(*cmd, setDesc);

        nri::VertexBufferDesc vbDesc = {};
        vbDesc.buffer = m_CompositeVertexBuffer->GetHandle();
        vbDesc.offset = 0;
        vbDesc.stride = sizeof(VertexScreen);
        nri.CmdSetVertexBuffers(*cmd, 0, &vbDesc, 1);

        nri::DrawDesc drawDesc = {};
        drawDesc.instanceNum = 1;
        drawDesc.vertexNum = 6;
        nri.CmdDraw(*cmd, drawDesc);

        framebuffer->EndRendering(cmd);
    }

    Ref<GraphicsPipeline> SceneRenderer::GetFXAAPSO(RenderTarget *framebuffer)
    {
        auto key = MakeFramebufferKey(framebuffer, nri::FillMode::SOLID, nri::CullMode::NONE);
        auto it = m_FXAAPSOCache.find(key);
        if (it != m_FXAAPSOCache.end())
            return it->second;

        BindingLayoutDesc layoutDesc = {};
        layoutDesc.SetVisibility(nri::StageBits::ALL);
        layoutDesc.AddItem(BindingLayoutItem::TextureSRV(0)); // inputTexture
        layoutDesc.AddItem(BindingLayoutItem::Sampler(0));     // sampler
        layoutDesc.AddItem(BindingLayoutItem::VolatileConstantBuffer(0)); // FXAABuffer

        GraphicsPipelineParams params;
        params.enableBlend = false;
        params.enableDepthWrite = false;
        params.enableDepthTest = false;
        params.enableDepthStencil = false;
        params.fillMode = nri::FillMode::SOLID;
        params.cullMode = nri::CullMode::NONE;

        // Create pipeline
        Ref<Shader> vertexShader = Shader::Create("resources/shaders/fxaa.vertex.hlsl", UMBRA_SHADER_TYPE_VERTEX, false);
        Ref<Shader> pixelShader = Shader::Create("resources/shaders/fxaa.pixel.hlsl", UMBRA_SHADER_TYPE_PIXEL, false);

        Ref<GraphicsPipeline> gp = GraphicsPipeline::Create("FXAAPass");
        gp->SetShaders({vertexShader, pixelShader })
            .AddBindingLayout(layoutDesc)
            .Build(framebuffer, params);

        m_FXAAPSOCache.emplace(key, gp);
        return gp;
    }

    void SceneRenderer::FXAAPass(nri::CommandBuffer *cmd, RenderTarget *framebuffer, Ref<Texture> inputTexture, bool bypass)
    {
        IGN_PROFILE_FUNCTION();

        if (!framebuffer || !inputTexture)
            return;

        if (inputTexture->GetHandle()
            && inputTexture->GetCurrentLayout() != nri::Layout::UNDEFINED
            && inputTexture->GetCurrentLayout() != nri::Layout::SHADER_RESOURCE)
        {
            nri::TextureBarrierDesc b = {};
            b.texture = inputTexture->GetHandle();
            b.before = { inputTexture->GetCurrentAccess(), inputTexture->GetCurrentLayout(), inputTexture->GetCurrentStages() };
            b.after = { nri::AccessBits::SHADER_RESOURCE, nri::Layout::SHADER_RESOURCE, nri::StageBits::FRAGMENT_SHADER };
            b.mipOffset = 0;
            b.mipNum = nri::REMAINING;
            b.layerOffset = 0;
            b.layerNum = nri::REMAINING;
            b.planes = nri::PlaneBits::ALL;

            nri::BarrierDesc bd = {};
            bd.textures = &b;
            bd.textureNum = 1;
            DeviceManager::GetInstance()->GetCoreInterface().CmdBarrier(*cmd, bd);
            inputTexture->SetCurrentState(b.after.layout, b.after.access, b.after.stages);
        }

        FXAA_GPUData gpuData;
        gpuData.inverseScreenSize = glm::vec2(
            1.0f / static_cast<float>(std::max(framebuffer->GetWidth(), 1u)),
            1.0f / static_cast<float>(std::max(framebuffer->GetHeight(), 1u)));
        gpuData.subpixCap = sceneRenderSettings.fxaaProperties.subpixQuality;
        gpuData.edgeThreshold = sceneRenderSettings.fxaaProperties.edgeThreshold;
        gpuData.edgeThresholdMin = sceneRenderSettings.fxaaProperties.edgeThresholdMin;
        gpuData.bypass = bypass ? 1.0f : 0.0f;
        m_FXAABuffer.SetData(&gpuData, sizeof(FXAA_GPUData));

        Ref<GraphicsPipeline> pso = GetFXAAPSO(framebuffer);
        if (!pso || !pso->GetHandle())
            return;

        nri::PipelineLayout *layout = pso->GetPipelineLayout();

        FXAABindingKey key { layout, inputTexture->GetShaderResourceView() };
        auto it = m_FXAABindingSetCache.find(key);
        Ref<BindingSet> bindingSet;
        if (it != m_FXAABindingSetCache.end())
        {
            bindingSet = it->second;
        }
        else
        {
            BindingSetDesc desc = BindingSetDesc()
                .AddItem(BindingSetItem::TextureSRV(0, inputTexture->GetShaderResourceView()))
                .AddItem(BindingSetItem::Sampler(0, m_CompositeSampler))
                .AddItem(BindingSetItem::ConstantBuffer(0, m_FXAABuffer.GetDescriptor()));

            bindingSet = BindingSet::Create("FXAA Binding Set", BindingSet::AllocateAndUpdate(layout, 0, desc));
            LOG_ASSERT(bindingSet && bindingSet->GetHandle(), "[FXAA] Failed to create FXAA Binding Set");
            m_FXAABindingSetCache.emplace(key, bindingSet);
        }

        if (!bindingSet || !bindingSet->GetHandle())
            return;

        const bool startedRendering = !framebuffer->IsRendering();
        if (startedRendering)
        {
            framebuffer->BeginRendering(cmd, false, false, true);
        }

        const auto &nri = DeviceManager::GetInstance()->GetCoreInterface();
        nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::GRAPHICS, *pso->GetPipelineLayout());
        nri.CmdSetPipeline(*cmd, *pso->GetHandle());

        nri::SetDescriptorSetDesc setDesc = { 0, bindingSet->GetHandle(), nri::BindPoint::GRAPHICS };
        nri.CmdSetDescriptorSet(*cmd, setDesc);

        nri::VertexBufferDesc vbDesc = {};
        vbDesc.buffer = m_CompositeVertexBuffer->GetHandle();
        vbDesc.offset = 0;
        vbDesc.stride = sizeof(VertexScreen);
        nri.CmdSetVertexBuffers(*cmd, 0, &vbDesc, 1);

        nri::DrawDesc drawDesc = {};
        drawDesc.instanceNum = 1;
        drawDesc.vertexNum = 6;
        nri.CmdDraw(*cmd, drawDesc);

        if (startedRendering)
            framebuffer->EndRendering(cmd);
    }

    Ref<BindingSet> SceneRenderer::GetOrCreateCompositeBindingSet(nri::PipelineLayout *pipelineLayout, Ref<CameraRenderTarget> target, Ref<Texture> edgeTexture,
            Ref<Texture> bloomTexture, Ref<Texture> ssaoTexture, Ref<Texture> taaHistoryTexture, Ref<Texture> gizmoTexture, const ConstantBuffer &postProcessBuffer, nri::Descriptor *sampler, bool useResolvedScene)
    {
        auto isTextureReady = [](const Ref<Texture> &tex) -> bool
        {
            return tex && tex->GetHandle() && tex->GetShaderResourceView() && tex->GetCurrentLayout() != nri::Layout::UNDEFINED;
        };

        Ref<Texture> edge = isTextureReady(edgeTexture) ? edgeTexture : Renderer::GetBlackTexture();
        Ref<Texture> bloom = isTextureReady(bloomTexture) ? bloomTexture : Renderer::GetBlackTexture();
        Ref<Texture> ssao = isTextureReady(ssaoTexture) ? ssaoTexture : Renderer::GetWhiteTexture();
        Ref<Texture> taaHistory = isTextureReady(taaHistoryTexture) ? taaHistoryTexture : Renderer::GetBlackTexture();
        Ref<Texture> gizmo = isTextureReady(gizmoTexture) ? gizmoTexture : Renderer::GetBlackTexture();
        Ref<Texture> rawDebug = target->debugRT ? target->debugRT->GetColorAttachment(0) : nullptr;
        Ref<Texture> debug = isTextureReady(rawDebug) ? rawDebug : Renderer::GetBlackTexture();
        Ref<Texture> rawWidget = target->widgetRT ? target->widgetRT->GetColorAttachment(0) : nullptr;
        Ref<Texture> widget = isTextureReady(rawWidget) ? rawWidget : Renderer::GetBlackTexture();

        // When MSAA is active use the resolved single-sample textures for the composite pass
        const bool hasResolved = useResolvedScene && target->sceneResolvedRT;
        Ref<Texture> rawDepth = (target->sceneRT && !hasResolved) ? target->sceneRT->GetDepthAttachment() : nullptr;
        Ref<Texture> depth = isTextureReady(rawDepth) ? rawDepth : Renderer::GetBlackTexture();
        Ref<Texture> rawSceneColor = hasResolved
            ? target->sceneResolvedRT->GetColorAttachment(0)
            : (target->sceneRT ? target->sceneRT->GetColorAttachment(0) : nullptr);
        Ref<Texture> sceneColor = isTextureReady(rawSceneColor) ? rawSceneColor : Renderer::GetBlackTexture();
        Ref<Texture> rawObjectIDTex = (hasResolved && target->sceneResolvedRT->GetColorAttachmentCount() > 1)
            ? target->sceneResolvedRT->GetColorAttachment(1)
            : ((hasResolved && target->objectIdResolveRT)
                ? target->objectIdResolveRT->GetColorAttachment(0)
                : ((target->sceneRT && target->sceneRT->GetColorAttachmentCount() > 1) ? target->sceneRT->GetColorAttachment(1) : nullptr));
        Ref<Texture> objectIDTex = isTextureReady(rawObjectIDTex) ? rawObjectIDTex : Renderer::GetBlackUIntTexture();

        CompositeBindingKey key
        {
            pipelineLayout,
            sceneColor->GetShaderResourceView(),
            widget->GetShaderResourceView(),
            edge->GetShaderResourceView(),
            bloom->GetShaderResourceView(),
            ssao->GetShaderResourceView(),
            depth->GetShaderResourceView(),
            debug->GetShaderResourceView(),
            objectIDTex->GetShaderResourceView(),
            taaHistory->GetShaderResourceView(),
            gizmo->GetShaderResourceView(),
            postProcessBuffer.GetDescriptor(),
            sampler
        };

        auto it = m_CompositeBindingSetCache.find(key);
        if (it != m_CompositeBindingSetCache.end())
        {
            return it->second;
        }

        // Composite Binding set
        auto bindingSetDesc = BindingSetDesc();
        bindingSetDesc.AddItem(BindingSetItem::TextureSRV(0, sceneColor->GetShaderResourceView()));
        bindingSetDesc.AddItem(BindingSetItem::TextureSRV(1, widget->GetShaderResourceView()));
        bindingSetDesc.AddItem(BindingSetItem::TextureSRV(2, edge->GetShaderResourceView()));
        bindingSetDesc.AddItem(BindingSetItem::TextureSRV(3, bloom->GetShaderResourceView()));
        bindingSetDesc.AddItem(BindingSetItem::TextureSRV(4, ssao->GetShaderResourceView()));
        bindingSetDesc.AddItem(BindingSetItem::TextureSRV(5, depth->GetShaderResourceView()));
        bindingSetDesc.AddItem(BindingSetItem::TextureSRV(6, debug->GetShaderResourceView()));
        bindingSetDesc.AddItem(BindingSetItem::TextureSRV(7, objectIDTex->GetShaderResourceView()));
        bindingSetDesc.AddItem(BindingSetItem::TextureSRV(8, taaHistory->GetShaderResourceView()));
        bindingSetDesc.AddItem(BindingSetItem::TextureSRV(9, gizmo->GetShaderResourceView()));
        bindingSetDesc.AddItem(BindingSetItem::ConstantBuffer(0, postProcessBuffer.GetDescriptor()));
        bindingSetDesc.AddItem(BindingSetItem::Sampler(0, sampler));

        Ref<BindingSet> bindingSet = BindingSet::Create("Composite Binding Set", BindingSet::AllocateAndUpdate(pipelineLayout, 0, bindingSetDesc));
        LOG_ASSERT(bindingSet && bindingSet->GetHandle(), "[Composite] Failed to create Composite Binding Set");

        m_CompositeBindingSetCache.emplace(key, bindingSet);

        return bindingSet;
    }

    bool SceneRenderer::FlushBatches(BatchBuilder &builder, nri::CommandBuffer *cmd, FrameContext *frameContext,
        RenderTarget *framebuffer, bool clearColor, bool clearDepth, bool sortFrontToBack, bool updateDrawStatistics)
    {
        if (builder.IsEmpty() || !cmd || !frameContext || !framebuffer)
            return false;

        builder.Finalize(sortFrontToBack);
        const auto &batches = builder.GetBatches();
        std::vector<uint32_t> allObjectIndices;
        std::vector<uint32_t> baseOffsets;
        baseOffsets.reserve(batches.size());
        for (const DrawBatch &batch : batches)
        {
            baseOffsets.push_back(static_cast<uint32_t>(allObjectIndices.size()));
            allObjectIndices.insert(allObjectIndices.end(), batch.objectIndices.begin(), batch.objectIndices.end());
        }
        if (allObjectIndices.empty())
            return false;

        const uint32_t globalBase = frameContext->instanceIndexAllocator.Allocate(cmd, allObjectIndices.data(),
            static_cast<uint32_t>(allObjectIndices.size()));
        const bool startedRendering = !framebuffer->IsRendering();
        if (startedRendering)
            framebuffer->BeginRendering(cmd, clearColor, clearDepth);

        const auto &nri = DeviceManager::GetInstance()->GetCoreInterface();
        nri::PipelineLayout *lastLayout = nullptr;
        nri::Pipeline *lastPipeline = nullptr;
        nri::DescriptorSet *lastSet0 = nullptr;
        nri::DescriptorSet *lastSet1 = nullptr;
        bool boundSet2 = false;
        nri::Buffer *lastVB = nullptr;
        uint32_t lastStride = 0;
        nri::Buffer *lastIB = nullptr;
        nri::DescriptorSet *bindlessSet = BindlessSystem::GetDescriptorSet();

        for (size_t i = 0; i < batches.size(); ++i)
        {
            const DrawBatch &batch = batches[i];
            if (!batch.meshBindingSet || !batch.materialBindingSet || !batch.vertexBuffer || !batch.indexBuffer
                || !batch.pipeline || !batch.pipeline->GetHandle())
                continue;

            nri::PipelineLayout *layout = batch.pipeline->GetPipelineLayout();
            if (layout != lastLayout)
            {
                nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::GRAPHICS, *layout);
                lastLayout = layout;
                lastSet0 = nullptr;
                lastSet1 = nullptr;
                boundSet2 = false;
            }
            if (batch.pipeline->GetHandle() != lastPipeline)
            {
                nri.CmdSetPipeline(*cmd, *batch.pipeline->GetHandle());
                lastPipeline = batch.pipeline->GetHandle();
            }
            if (batch.meshBindingSet->GetHandle() != lastSet0)
            {
                nri::SetDescriptorSetDesc set0 = { 0, batch.meshBindingSet->GetHandle(), nri::BindPoint::GRAPHICS };
                nri.CmdSetDescriptorSet(*cmd, set0);
                lastSet0 = batch.meshBindingSet->GetHandle();
            }
            if (batch.materialBindingSet->GetHandle() != lastSet1)
            {
                nri::SetDescriptorSetDesc set1 = { 1, batch.materialBindingSet->GetHandle(), nri::BindPoint::GRAPHICS };
                nri.CmdSetDescriptorSet(*cmd, set1);
                lastSet1 = batch.materialBindingSet->GetHandle();
            }
            if (!boundSet2)
            {
                nri::SetDescriptorSetDesc set2 = { 2, bindlessSet, nri::BindPoint::GRAPHICS };
                nri.CmdSetDescriptorSet(*cmd, set2);
                boundSet2 = true;
            }

            const uint32_t stride = batch.vertexStride ? batch.vertexStride : sizeof(VertexMeshStatic);
            if (batch.vertexBuffer != lastVB || stride != lastStride)
            {
                nri::VertexBufferDesc vbDesc = {};
                vbDesc.buffer = batch.vertexBuffer;
                vbDesc.stride = stride;
                nri.CmdSetVertexBuffers(*cmd, 0, &vbDesc, 1);
                lastVB = batch.vertexBuffer;
                lastStride = stride;
            }
            if (batch.indexBuffer != lastIB)
            {
                nri.CmdSetIndexBuffer(*cmd, *batch.indexBuffer, 0, nri::IndexType::UINT32);
                lastIB = batch.indexBuffer;
            }

            const uint32_t base = globalBase + baseOffsets[i];
            nri::SetRootConstantsDesc root = {};
            root.rootConstantIndex = 0;
            root.data = &base;
            root.size = sizeof(base);
            root.bindPoint = nri::BindPoint::GRAPHICS;
            nri.CmdSetRootConstants(*cmd, root);

            nri::DrawIndexedDesc draw = {};
            draw.indexNum = batch.indexCount;
            draw.instanceNum = batch.GetInstanceCount();
            nri.CmdDrawIndexed(*cmd, draw);

            if (updateDrawStatistics)
            {
                Renderer::Stats.drawCallCount++;
                Renderer::Stats.indexCount3D += batch.indexCount * batch.GetInstanceCount();
            }
        }

        if (startedRendering)
            framebuffer->EndRendering(cmd);

        return true;
    }

    // FlushOpaqueBatches - dispatch all opaque static mesh batches as instanced draws.
    // Each DrawBatch contains N instances sharing the same vertex buffer, index buffer,
    // material binding set, and PSO. The object indices are uploaded to the
    // InstanceIndexBuffer and referenced via push constant base offset.
    bool SceneRenderer::FlushOpaqueBatches(nri::CommandBuffer *cmd, FrameContext *frameContext, RenderTarget *framebuffer, bool clearColor, bool clearDepth, bool sortFrontToBack)
    {
        IGN_PROFILE_SCOPE("SceneRenderer::FlushOpaqueBatches");
        return FlushBatches(m_OpaqueBatchBuilder, cmd, frameContext, framebuffer, clearColor, clearDepth,
            sortFrontToBack, true);
    }

    // ---------------------------------------------------------------------------
    // FlushShadowBatches - dispatch all CSM shadow batches as instanced draws.
    // Similar to FlushOpaqueBatches but uses the CSM framebuffer and no material
    // binding set (shadow pass only writes depth).
    // ---------------------------------------------------------------------------
    bool SceneRenderer::FlushShadowBatches(nri::CommandBuffer *cmd, FrameContext *frameContext, uint32_t cascadeIndex, bool clearDepth)
    {
        if (m_ShadowBatchBuilder.IsEmpty())
            return false;

        IGN_PROFILE_SCOPE("SceneRenderer::FlushShadowBatches");

        m_ShadowBatchBuilder.Finalize();
        const auto &batches = m_ShadowBatchBuilder.GetBatches();

        // Batch upload all instance indices upfront in a single contiguous writeBuffer call
        std::vector<uint32_t> allObjectIndices;
        std::vector<uint32_t> batchBaseOffsets;
        batchBaseOffsets.reserve(batches.size());

        for (const DrawBatch &batch : batches)
        {
            const auto offset = static_cast<uint32_t>(allObjectIndices.size());
            batchBaseOffsets.push_back(offset);
            allObjectIndices.insert(allObjectIndices.end(), batch.objectIndices.begin(), batch.objectIndices.end());
        }
        if (allObjectIndices.empty())
            return false;

        const uint32_t globalBaseOffset = frameContext->instanceIndexAllocator.Allocate(
            cmd,
            allObjectIndices.data(),
            static_cast<uint32_t>(allObjectIndices.size()));

        RenderTarget *csmFramebuffer = m_CascadedShadowMap->GetCascadeFramebuffer(cascadeIndex, frameContext->frameIndexInFlight);
        if (!csmFramebuffer)
            return false;

        const bool startedRendering = !csmFramebuffer->IsRendering();
        if (startedRendering)
            csmFramebuffer->BeginRendering(cmd, false, clearDepth);

        const auto &nri = DeviceManager::GetInstance()->GetCoreInterface();
        nri::PipelineLayout *lastLayout = nullptr;
        nri::Pipeline *lastPipeline = nullptr;
        nri::DescriptorSet *lastSet0 = nullptr;
        nri::Buffer *lastVB = nullptr;
        uint32_t lastStride = 0;
        nri::Buffer *lastIB = nullptr;

        for (size_t i = 0; i < batches.size(); ++i)
        {
            const DrawBatch &batch = batches[i];
            if (!batch.meshBindingSet || !batch.vertexBuffer || !batch.indexBuffer || !batch.pipeline || !batch.pipeline->GetHandle())
                continue;

            const uint32_t baseOffset = globalBaseOffset + batchBaseOffsets[i];

            nri::PipelineLayout *layout = batch.pipeline->GetPipelineLayout();
            if (layout != lastLayout)
            {
                nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::GRAPHICS, *layout);
                lastLayout = layout;
                lastSet0 = nullptr;
            }
            if (batch.pipeline->GetHandle() != lastPipeline)
            {
                nri.CmdSetPipeline(*cmd, *batch.pipeline->GetHandle());
                lastPipeline = batch.pipeline->GetHandle();
            }

            if (batch.meshBindingSet->GetHandle() != lastSet0)
            {
                nri::SetDescriptorSetDesc set0 = { 0, batch.meshBindingSet->GetHandle(), nri::BindPoint::GRAPHICS };
                nri.CmdSetDescriptorSet(*cmd, set0);
                lastSet0 = batch.meshBindingSet->GetHandle();
            }

            const uint32_t stride = batch.vertexStride ? batch.vertexStride : static_cast<uint32_t>(sizeof(VertexMeshStatic));
            if (batch.vertexBuffer != lastVB || stride != lastStride)
            {
                nri::VertexBufferDesc vbDesc = {};
                vbDesc.buffer = batch.vertexBuffer;
                vbDesc.offset = 0;
                vbDesc.stride = stride;
                nri.CmdSetVertexBuffers(*cmd, 0, &vbDesc, 1);
                lastVB = batch.vertexBuffer;
                lastStride = stride;
            }
            if (batch.indexBuffer != lastIB)
            {
                nri.CmdSetIndexBuffer(*cmd, *batch.indexBuffer, 0, nri::IndexType::UINT32);
                lastIB = batch.indexBuffer;
            }

            nri::SetRootConstantsDesc rootConstDesc = {};
            rootConstDesc.rootConstantIndex = 0;
            rootConstDesc.data = &baseOffset;
            rootConstDesc.size = sizeof(baseOffset);
            rootConstDesc.offset = 0;
            rootConstDesc.bindPoint = nri::BindPoint::GRAPHICS;
            nri.CmdSetRootConstants(*cmd, rootConstDesc);

            nri::DrawIndexedDesc drawDesc = {};
            drawDesc.indexNum = batch.indexCount;
            drawDesc.instanceNum = batch.GetInstanceCount();
            nri.CmdDrawIndexed(*cmd, drawDesc);

            Renderer::Stats.shadowDrawCallCount++;
        }

        if (startedRendering)
            csmFramebuffer->EndRendering(cmd);

        return true;
    }

    uint32_t SceneRenderer::GetOrAllocateObjectIndex(nri::CommandBuffer *cmd, FrameContext *frameContext,
        Mesh_GPUData &gpuData, const std::vector<glm::mat4> &boneTransforms, bool isSkeletal,
        size_t instanceIndex, entt::entity entity, const std::string &socketName)
    {
        if (entity != entt::null)
        {
            if (!socketName.empty())
            {
                const auto cacheIt = m_SocketObjectIndexCache.find(std::make_pair(entity, socketName));
                if (cacheIt != m_SocketObjectIndexCache.end() && instanceIndex < cacheIt->second.size())
                    return cacheIt->second[instanceIndex];
            }
            else
            {
                const auto cacheIt = m_EntityObjectIndexCache.find(entity);
                if (cacheIt != m_EntityObjectIndexCache.end() && instanceIndex < cacheIt->second.size())
                    return cacheIt->second[instanceIndex];
            }
        }

        if (isSkeletal)
        {
            glm::mat4 bones[MAX_BONES];
            FillBoneArray(bones, boneTransforms);
            gpuData.boneOffset = frameContext->boneAllocator.Allocate(cmd, bones, MAX_BONES);
        }
        else
        {
            gpuData.boneOffset = 0;
        }

        return frameContext->objectAllocator.Allocate(cmd, gpuData);
    }

    template<typename MeshT>
    void SceneRenderer::DrawMesh(nri::CommandBuffer *cmd, FrameContext *frameContext, RenderTarget *framebuffer,
        const Ref<MeshT> &mesh, const glm::mat4 &parentTransform, const glm::mat4 &normalMatrix, uint32_t objectID,
        const std::vector<glm::mat4> &boneTransforms,
        const std::vector<Mesh_GPUData> &cachedInstanceTransforms, ICamera *camera, Ref<GraphicsPipeline> opaquePSO,
        std::vector<TransparentDrawCall> &transparentDrawCalls, std::unordered_set<Material *> &uploadedMaterialsThisPass,
        entt::entity entity, const std::string &socketName, const std::vector<AssetHandle> *materialOverrides)
    {
        (void)opaquePSO;
        if (!framebuffer)
            return;

        constexpr bool isSkeletal = std::is_same_v<MeshT, SkeletalMesh>;

        static_assert(std::is_same_v<MeshT, StaticMesh> || std::is_same_v<MeshT, SkeletalMesh>,
            "DrawPreviewMeshImpl: MeshT must be StaticMesh or SkeletalMesh");

        const auto &instances = mesh->GetMeshInstances();
        for (const auto &meshInstance : instances)
        {
            auto &primitive = meshInstance->GetPrimitive();
            if (primitive && (!primitive->vertexBuffer || !primitive->indexBuffer))
            {
                primitive->WriteBuffer(cmd);
            }
        }

        const bool startedRendering = !framebuffer->IsRendering();
        if (startedRendering)
            framebuffer->BeginRendering(cmd, false, false);

        const auto &nri = DeviceManager::GetInstance()->GetCoreInterface();

        for (size_t idx = 0; idx < instances.size(); ++idx)
        {
            auto &meshInstance = instances[idx];

            Mesh_GPUData gpuData;
            if (idx < cachedInstanceTransforms.size())
            {
                gpuData = cachedInstanceTransforms[idx];
            }
            else
            {
                glm::mat4 meshTransform = meshInstance->global;
                if constexpr (isSkeletal)
                {
                    if (meshInstance->linkedJointIndex >= 0 && !boneTransforms.empty())
                    {
                        const size_t ji = static_cast<size_t>(meshInstance->linkedJointIndex);
                        if (ji < boneTransforms.size())
                        {
                            meshTransform = boneTransforms[ji] * meshTransform;
                        }
                    }
                }

                gpuData.transformation = parentTransform * meshTransform;
                const glm::mat3 upper3(gpuData.transformation);
                const float det = glm::determinant(upper3);
                gpuData.normal = (std::abs(det) > 1e-8f)
                    ? glm::mat4(glm::transpose(glm::inverse(upper3)))
                    : normalMatrix;
            }

            gpuData.objectID = objectID;

            const uint32_t PushConstant_ObjectIndex = GetOrAllocateObjectIndex(cmd, frameContext, gpuData,
                boneTransforms, isSkeletal, idx, entity, socketName);

            Ref<BindingSet> meshBindingSet = frameContext->staticMeshBindingSet;
            if constexpr (isSkeletal)
            {
                meshBindingSet = frameContext->animatedBindingSet;
            }

            auto &primitive = meshInstance->GetPrimitive();

            AssetHandle matHandle = meshInstance->GetMaterialAssetHandle();
            if (materialOverrides && idx < materialOverrides->size() && (*materialOverrides)[idx] != AssetHandle(0))
            {
                matHandle = (*materialOverrides)[idx];
            }
            Ref<Material> material = ResolveMeshMaterial(matHandle);

            const Ref<BindingSet> materialBindingSet = (material && material->GetBindingSet())
                ? material->GetBindingSet()
                : m_RuntimeMaterial->GetBindingSet();

            if (meshBindingSet && materialBindingSet && primitive && primitive->vertexBuffer && primitive->indexBuffer)
            {
                if (material)
                {
                    if (uploadedMaterialsThisPass.insert(material.get()).second)
                    {
                        material->UploadToGpu(cmd);
                    }
                }
                else
                {
                    if (uploadedMaterialsThisPass.insert(m_RuntimeMaterial.get()).second)
                    {
                        m_RuntimeMaterial->UploadToGpu(cmd);
                    }
                }

                MaterialType materialType = material ? material->GetType() : m_RuntimeMaterial->GetType();

                if (materialType == MaterialType::Transparent)
                {
                    TransparentDrawCall dc;
                    dc.meshBindingSet = meshBindingSet;
                    dc.materialBindingSet = materialBindingSet;
                    dc.vertexBuffer = primitive->vertexBuffer->GetHandle();
                    dc.indexBuffer = primitive->indexBuffer->GetHandle();
                    dc.indexCount = primitive->indexBuffer->GetCount();
                    dc.pushConstants_ObjectIndex = PushConstant_ObjectIndex;

                    AABB localAABB = meshInstance->localAABB;
                    AABB worldAABB = localAABB.Transform(gpuData.transformation);
                    glm::vec3 worldCenter = worldAABB.GetCenter();
                    dc.distanceToCamera = glm::dot(worldCenter - camera->position, camera->GetForwardDirection());

                    dc.isSkeletal = isSkeletal;
                    dc.gpuData = gpuData;
                    dc.meshInstance = meshInstance;
                    dc.cullMode = material ? material->GetCullMode() : (isSkeletal ? nri::CullMode::FRONT : nri::CullMode::NONE);
                    if constexpr (isSkeletal)
                    {
                        // Bones are indexed via pushConstants_ObjectIndex and GPU buffer allocator
                    }
                    transparentDrawCalls.push_back(dc);
                }
                else
                {
                    const bool masked = (materialType == MaterialType::Masked);
                    auto meshPSO = isSkeletal
                        ? GetAnimatedPSO(framebuffer, sceneRenderSettings.fillMode, material ? material->GetCullMode() : nri::CullMode::FRONT, masked)
                        : GetStaticPSO(framebuffer, sceneRenderSettings.fillMode, material ? material->GetCullMode() : nri::CullMode::FRONT, masked);
                    if (!meshPSO || !meshPSO->GetHandle())
                        continue;

                    nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::GRAPHICS, *meshPSO->GetPipelineLayout());
                    nri.CmdSetPipeline(*cmd, *meshPSO->GetHandle());

                    nri::SetDescriptorSetDesc set0 = { 0, meshBindingSet->GetHandle(), nri::BindPoint::GRAPHICS };
                    nri::SetDescriptorSetDesc set1 = { 1, materialBindingSet->GetHandle(), nri::BindPoint::GRAPHICS };
                    nri::SetDescriptorSetDesc set2 = { 2, BindlessSystem::GetDescriptorSet(), nri::BindPoint::GRAPHICS };
                    nri.CmdSetDescriptorSet(*cmd, set0);
                    nri.CmdSetDescriptorSet(*cmd, set1);
                    nri.CmdSetDescriptorSet(*cmd, set2);

                    constexpr uint32_t vertexStride = isSkeletal ? static_cast<uint32_t>(sizeof(VertexMeshAnim)) : static_cast<uint32_t>(sizeof(VertexMeshStatic));
                    nri::VertexBufferDesc vbDesc = {};
                    vbDesc.buffer = primitive->vertexBuffer->GetHandle();
                    vbDesc.offset = 0;
                    vbDesc.stride = vertexStride;
                    nri.CmdSetVertexBuffers(*cmd, 0, &vbDesc, 1);
                    nri.CmdSetIndexBuffer(*cmd, *primitive->indexBuffer->GetHandle(), 0, nri::IndexType::UINT32);

                    uint32_t rootConstantVal = PushConstant_ObjectIndex;
                    if constexpr (!isSkeletal)
                    {
                        rootConstantVal = frameContext->instanceIndexAllocator.Allocate(cmd, &PushConstant_ObjectIndex, 1);
                    }

                    nri::SetRootConstantsDesc rootConstDesc = {};
                    rootConstDesc.rootConstantIndex = 0;
                    rootConstDesc.data = &rootConstantVal;
                    rootConstDesc.size = sizeof(rootConstantVal);
                    rootConstDesc.offset = 0;
                    rootConstDesc.bindPoint = nri::BindPoint::GRAPHICS;
                    nri.CmdSetRootConstants(*cmd, rootConstDesc);

                    const uint32_t idxCount = primitive->indexBuffer->GetCount();
                    nri::DrawIndexedDesc drawDesc = {};
                    drawDesc.indexNum = idxCount;
                    drawDesc.instanceNum = 1;
                    nri.CmdDrawIndexed(*cmd, drawDesc);

                    Renderer::Stats.drawCallCount++;
                    Renderer::Stats.indexCount3D += idxCount;
                    Renderer::Stats.vertexCount3D += primitive->vertexBuffer->GetByteSize() / sizeof(float); // approx
                }
            }
        }

        if (startedRendering)
            framebuffer->EndRendering(cmd);
    }

    template<typename MeshT>
    void SceneRenderer::DrawMeshShadow(nri::CommandBuffer *cmd, FrameContext *frameContext, RenderTarget *csmFramebuffer,
        const Ref<MeshT> &mesh, const glm::mat4 &parentTransform, const glm::mat4 &normalMatrix, uint32_t objectID,
        const std::vector<glm::mat4> &boneTransforms, const std::vector<Mesh_GPUData> &cachedInstanceTransforms,
        const Ref<GraphicsPipeline> &csmPSO, uint32_t cascadeIndex, entt::entity entity, const std::string &socketName)
    {
        if (!csmFramebuffer || !csmPSO || !csmPSO->GetHandle())
            return;

        constexpr bool isSkeletal = std::is_same_v<MeshT, SkeletalMesh>;

        const auto &instances = mesh->GetMeshInstances();
        for (const auto &meshInstance : instances)
        {
            auto &primitive = meshInstance->GetPrimitive();
            if (primitive && (!primitive->vertexBuffer || !primitive->indexBuffer))
                primitive->WriteBuffer(cmd);
        }

        const bool startedRendering = !csmFramebuffer->IsRendering();
        if (startedRendering)
            csmFramebuffer->BeginRendering(cmd, false, false);

        const auto &nri = DeviceManager::GetInstance()->GetCoreInterface();

        for (size_t idx = 0; idx < instances.size(); ++idx)
        {
            auto &meshInstance = instances[idx];

            auto &primitive = meshInstance->GetPrimitive();
            if (!primitive || !primitive->vertexBuffer || !primitive->indexBuffer)
                continue;

            Mesh_GPUData gpuData;
            if (idx < cachedInstanceTransforms.size())
            {
                gpuData = cachedInstanceTransforms[idx];
            }
            else
            {
                glm::mat4 meshTransform = meshInstance->global;
                if constexpr (isSkeletal)
                {
                    if (meshInstance->linkedJointIndex >= 0 && !boneTransforms.empty())
                    {
                        const auto ji = static_cast<size_t>(meshInstance->linkedJointIndex);
                        if (ji < boneTransforms.size())
                        {
                            meshTransform = boneTransforms[ji] * meshTransform;
                        }
                    }
                }
                gpuData.transformation = parentTransform * meshTransform;
                gpuData.objectID = objectID;
                gpuData.normal = normalMatrix;
            }

            const uint32_t PushConstant_ObjectIndex = GetOrAllocateObjectIndex(cmd, frameContext, gpuData,
                boneTransforms, isSkeletal, idx, entity, socketName);

            Ref<BindingSet> meshBindingSet = frameContext->staticMeshCSMBindingSet[cascadeIndex];
            if constexpr (isSkeletal)
            {
                meshBindingSet = frameContext->animatedMeshCSMBindingSet[cascadeIndex];
            }

            if (meshBindingSet && meshBindingSet->GetHandle())
            {
                nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::GRAPHICS, *csmPSO->GetPipelineLayout());
                nri.CmdSetPipeline(*cmd, *csmPSO->GetHandle());

                nri::SetDescriptorSetDesc set0 = { 0, meshBindingSet->GetHandle(), nri::BindPoint::GRAPHICS };
                nri.CmdSetDescriptorSet(*cmd, set0);

                constexpr uint32_t vertexStride = isSkeletal ? static_cast<uint32_t>(sizeof(VertexMeshAnim)) : static_cast<uint32_t>(sizeof(VertexMeshStatic));
                nri::VertexBufferDesc vbDesc = {};
                vbDesc.buffer = primitive->vertexBuffer->GetHandle();
                vbDesc.offset = 0;
                vbDesc.stride = vertexStride;
                nri.CmdSetVertexBuffers(*cmd, 0, &vbDesc, 1);
                nri.CmdSetIndexBuffer(*cmd, *primitive->indexBuffer->GetHandle(), 0, nri::IndexType::UINT32);

                uint32_t rootConstantVal = PushConstant_ObjectIndex;
                if constexpr (!isSkeletal)
                {
                    rootConstantVal = frameContext->instanceIndexAllocator.Allocate(cmd, &PushConstant_ObjectIndex, 1);
                }

                nri::SetRootConstantsDesc rootConstDesc = {};
                rootConstDesc.rootConstantIndex = 0;
                rootConstDesc.data = &rootConstantVal;
                rootConstDesc.size = sizeof(rootConstantVal);
                rootConstDesc.offset = 0;
                rootConstDesc.bindPoint = nri::BindPoint::GRAPHICS;
                nri.CmdSetRootConstants(*cmd, rootConstDesc);

                const uint32_t idxCount = primitive->indexBuffer->GetCount();
                nri::DrawIndexedDesc drawDesc = {};
                drawDesc.indexNum = idxCount;
                drawDesc.instanceNum = 1;
                nri.CmdDrawIndexed(*cmd, drawDesc);

                Renderer::Stats.shadowDrawCallCount++;
            }
        }

        if (startedRendering)
            csmFramebuffer->EndRendering(cmd);
    }

    // Explicit template instantiations
    template void SceneRenderer::DrawMesh<StaticMesh>(
        nri::CommandBuffer *, FrameContext *, RenderTarget *, const Ref<StaticMesh> &, const glm::mat4 &, const glm::mat4 &, uint32_t,
        const std::vector<glm::mat4> &, const std::vector<Mesh_GPUData> &,
        ICamera *, Ref<GraphicsPipeline>, std::vector<TransparentDrawCall> &, std::unordered_set<Material *> &, entt::entity, const std::string &, const std::vector<AssetHandle> *);

    template void SceneRenderer::DrawMesh<SkeletalMesh>(
        nri::CommandBuffer *, FrameContext *, RenderTarget *, const Ref<SkeletalMesh> &, const glm::mat4 &, const glm::mat4 &, uint32_t,
        const std::vector<glm::mat4> &, const std::vector<Mesh_GPUData> &,
        ICamera *, Ref<GraphicsPipeline>, std::vector<TransparentDrawCall> &, std::unordered_set<Material *> &, entt::entity, const std::string &, const std::vector<AssetHandle> *);

    template void SceneRenderer::DrawMeshShadow<StaticMesh>(
        nri::CommandBuffer *, FrameContext *, RenderTarget *, const Ref<StaticMesh> &, const glm::mat4 &, const glm::mat4 &, uint32_t,
        const std::vector<glm::mat4> &, const std::vector<Mesh_GPUData> &, const Ref<GraphicsPipeline> &, uint32_t, entt::entity, const std::string &);

    template void SceneRenderer::DrawMeshShadow<SkeletalMesh>(
        nri::CommandBuffer *, FrameContext *, RenderTarget *, const Ref<SkeletalMesh> &, const glm::mat4 &, const glm::mat4 &, uint32_t,
        const std::vector<glm::mat4> &, const std::vector<Mesh_GPUData> &, const Ref<GraphicsPipeline> &, uint32_t, entt::entity, const std::string &);
}
