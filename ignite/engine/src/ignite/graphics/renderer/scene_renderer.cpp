// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"

#include "renderer_2d.hpp"
#include "ignite/core/worker_manager.hpp"
#include "scene_renderer.hpp"
#include "passes/scene_renderer_internal.hpp"
#include <future>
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
#include "ignite/graphics/ui/game_ui_system.hpp"
#include "ignite/graphics/ui/rmlui_nri_backend.hpp"
#include "ignite/graphics/vfx/effekseer_system.hpp"
#include "ignite/graphics/vfx/trail_renderer.hpp"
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

    static glm::vec2 GetTAAJitter(uint64_t frameIndex, uint32_t width, uint32_t height, float renderScale = 1.0f)
    {
        if (width == 0 || height == 0)
            return { 0.0f, 0.0f };

        const float clampedScale = std::clamp(renderScale, 0.25f, 1.0f);
        const uint32_t phaseCount = std::clamp(static_cast<uint32_t>(std::ceil(8.0f / (clampedScale * clampedScale))), 8u, 32u);
        const auto haltonIndex = static_cast<uint32_t>(frameIndex % phaseCount) + 1u;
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
            timer.Initialize(m_Device, 64);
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

        if (m_SCGISystem)
        {
            m_SCGISystem->ResetWorldCache();
        }
        if (m_VirtualGeometryPool)
        {
            m_VirtualGeometryPool->Reset();
        }

        if (m_WorldEnvironment)
        {
            if (scene == nullptr && m_WorldEnvironment->environment)
            {
                m_WorldEnvironment->environment.reset();
            }
            m_WorldEnvironment = nullptr;
        }

        if (scene == nullptr)
        {
            m_DeferredRenderTargets.clear();
            m_ActiveIrradianceVolume.reset();
            m_ActiveReflectionProbeSet.reset();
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

        // Reset cached scene-wide GPU lighting & post-process state so nothing leaks across scenes.
        m_SceneGPUData.sunColor = glm::vec4(0.0f);
        m_SceneGPUData.sunDirection = glm::vec4(0.0f, 1.0f, 0.0f, 0.0f);
        m_SceneGPUData.exposure = 1.1f;
        m_SceneGPUData.gamma = 2.2f;
        m_SceneGPUData.ambient = 0.03f;
        m_SceneGPUData.skyType = 0;
        m_SceneGPUData.enableIBL = 0;
        m_PostProcessingData = {};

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

    void SceneRenderer::ResetTemporalHistory(ICamera *camera)
    {
        auto resetTarget = [](const Ref<CameraRenderTarget> &rt)
        {
            if (!rt)
                return;
            rt->taaHistoryValid = false;
            rt->ssrHistoryValid = false;
            rt->prevSceneColorValid = false;
            rt->prevViewProjValid = false;
            if (rt->volumetricClouds)
                rt->volumetricClouds->ResetHistory();
            if (rt->volumetricFog)
                rt->volumetricFog->ResetHistory();
            if (rt->fsrUpscaler)
                rt->fsrUpscaler->ResetHistory();
            if (rt->autoExposure)
                rt->autoExposure->Reset();
            if (rt->scgiViewState)
                rt->scgiViewState->ResetTemporalHistory();
            rt->vgeomPrevHiZValid = false;
        };

        if (camera)
        {
            if (auto it = m_RenderTargets.find(camera); it != m_RenderTargets.end())
                resetTarget(it->second);
            return;
        }

        for (auto &[_, rt] : m_RenderTargets)
        {
            resetTarget(rt);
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
        m_DebugRenderer.BeginFrame();
        if (m_RenderGraphPool.BeginFrame())
        {
            m_CompositeBindingSetCache.clear();
            m_OverlayCompositeBindingSetCache.clear();
            m_FXAABindingSetCache.clear();
            for (auto &kb : m_KawaseBuffers) kb.reset();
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
        EffekseerSystem::Get().Shutdown();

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
        m_OverlayCompositePSOCache.clear();
        m_TAAResolvePSOCache.clear();
        m_FXAAPSOCache.clear();
        m_KawaseDownPSOCache.clear();
        m_KawaseUpPSOCache.clear();
        m_DecalPSOCache.clear();
        m_TrailPSOCache.clear();
        m_DecalBoxCBs.clear();
        m_DecalUnitCubeVB.reset();
        m_DecalUnitCubeIB.reset();
        m_DecalCameraCB.reset();
        m_TrailCameraCB.reset();
        m_TrailVB.reset();
        m_TrailIB.reset();
        m_ObjectIdResolvePSOCache.clear();
        m_DebugGridPSOCache.clear();
        m_CompositeBindingSetCache.clear();
        m_OverlayCompositeBindingSetCache.clear();
        m_DebugGridBindingSetCache.clear();
        m_FXAABindingSetCache.clear();
        if (m_GizmoRenderer)
        {
            m_GizmoRenderer->ClearPipelineCache();
        }
        for (auto &[cam, rt] : m_RenderTargets)
        {
            DestroyVGeomTargetBuffers(rt.get());
        }
        m_RenderTargets.clear();

        ImGui_NRI::ClearTextureCache();

        m_EntityObjectIndexCache.clear();
        m_EntityBoneOffsetCache.clear();
        m_SocketObjectIndexCache.clear();
        m_EntityLastSelectedLOD.clear();
        m_CSMLastCamera = nullptr;
        m_CSMShadowCacheValid = false;
        m_CSMCascadeInitialized.fill(false);

        m_Blooms.clear();
        m_SSAOs.clear();
        m_GTAOs.clear();
        m_SSRs.clear();
        m_ActiveGPUCuller = nullptr;
        m_CompositeBindingSetCache.clear();
        m_FXAABindingSetCache.clear();
        m_DebugGridBindingSetCache.clear();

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
        ShutdownSCGIResources();
        ShutdownVGeomResources();
        ShutdownLocalShadowResources();

        m_ResolvedAssetsCache.clear();
        ClearRetainedCommandBufferAssets();
        m_OpaqueBatchBuilder.Clear();
        m_ShadowBatchBuilder.Clear();
        m_DepthPrepassBatchBuilder.Clear();
        if (m_OutlineJFA)
            m_OutlineJFA->ReleaseOutputTextures();
        if (m_Renderer2D)
            m_Renderer2D->ClearTransientResources();
        if (m_ScreenTextRenderer2D)
            m_ScreenTextRenderer2D->ClearTransientResources();
        if (m_DebugRenderer2D)
            m_DebugRenderer2D->ClearTransientResources();
        for (auto &icon : m_WorldIconTextures)
            icon.reset();
        m_WorldIconsInitialized = false;
        m_FramePacket.Clear();
        m_RenderGraph.Reset();
        m_RenderGraphPool.Clear();
        m_ScreenCameraBuffer.reset();

        if (m_RuntimeMaterial)
            m_RuntimeMaterial->InvalidateBindingSet();

        BindingCache::Clear();
        WidgetRenderer::ClearCache();
    }

    void SceneRenderer::ReleaseProjectResources()
    {
        IGN_PROFILE_FUNCTION();

        GPUUploadSync::DeviceWaitIdle(m_Device);

        if (m_SCGISystem)
        {
            m_SCGISystem->ResetWorldCache();
        }
        if (m_VirtualGeometryPool)
        {
            m_VirtualGeometryPool->Reset();
        }
        if (m_WorldEnvironment)
        {
            m_WorldEnvironment->environment.reset();
            m_WorldEnvironment = nullptr;
        }

        m_DeferredRenderTargets.clear();
        m_ActiveIrradianceVolume.reset();
        m_ActiveReflectionProbeSet.reset();

        ClearResources();

        if (m_CascadedShadowMap && m_CascadedShadowMap->GetQuality() != ShadowMapQuality::LOW)
        {
            m_CascadedShadowMap->Resize(ShadowMapQuality::LOW);
        }
        m_CSMLastQuality = ShadowMapQuality::COUNT;
        m_CSMShadowCacheValid = false;
        m_CSMCascadeInitialized.fill(false);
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
        plan.hasVfx = EffekseerSystem::Get().GetActiveInstanceCount() > 0 || !registry->view<VfxEffectComponent>().empty();
        plan.hasTrails = TrailRenderer::Get().GetActiveTrailCount() > 0;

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
                if (const auto *rc = registry->try_get<RenderingComponent>(e); rc && !rc->visible)
                    continue;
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

        // 7. Check for Selection / Object ID + World Icons
        bool hasWorldIcons = false;
        const bool isPlayMode = isGameCamera || (m_Scene && m_Scene->IsPlaying());
        if (drawDebug && !isPlayMode && sceneRenderSettings.showWorldIcons)
        {
            std::vector<WorldIconEntry> iconEntries;
            CollectWorldIconEntries(m_Scene.get(), camera, std::max(1u, m_ViewportHeight), m_SelectedEntities, iconEntries);
            hasWorldIcons = !iconEntries.empty();
            if (hasWorldIcons)
                plan.has2D = true;
        }
        plan.requiresObjectId = (plan.HasRenderables() && !isGameCamera) || !m_SelectedEntities.empty() || hasWorldIcons;

        // 8. Check for Debug Overlays (editor overlays disabled in Play mode; AI/Anim/Ragdoll overlays allowed in Play mode)
        const bool hasAIDebug = sceneRenderSettings.showNavMesh
            || sceneRenderSettings.showCrowdVelocities
            || sceneRenderSettings.showBTLabels
            || sceneRenderSettings.showPerceptionCones
            || sceneRenderSettings.showIKTargets
            || sceneRenderSettings.showRagdollColliders
            || sceneRenderSettings.showSkeletons;
        if (hasAIDebug)
        {
            plan.requiresDebugOverlay = true;
        }
        auto hasEditableCollider = [&]() -> bool
        {
            for (entt::entity e : registry->view<BoxColliderComponent>())
                if (registry->get<BoxColliderComponent>(e).editBounds) return true;
            for (entt::entity e : registry->view<PlaneColliderComponent>())
                if (registry->get<PlaneColliderComponent>(e).editBounds) return true;
            for (entt::entity e : registry->view<SphereColliderComponent>())
                if (registry->get<SphereColliderComponent>(e).editBounds) return true;
            for (entt::entity e : registry->view<CapsuleColliderComponent>())
                if (registry->get<CapsuleColliderComponent>(e).editBounds) return true;
            for (entt::entity e : registry->view<CharacterControllerComponent>())
                if (registry->get<CharacterControllerComponent>(e).editBounds) return true;
            for (entt::entity e : registry->view<BoxCollider2DComponent>())
                if (registry->get<BoxCollider2DComponent>(e).editBounds) return true;
            for (entt::entity e : registry->view<CircleCollider2DComponent>())
                if (registry->get<CircleCollider2DComponent>(e).editBounds) return true;
            return false;
        };
        const bool wantsEntityNames = !isGameCamera && ((drawDebug && !isPlayMode && sceneRenderSettings.showEntityNames) || m_Scene->showDebugEntityNames);
        const bool wantsBTLabels = !isGameCamera && sceneRenderSettings.showBTLabels;
        const bool wantsGizmoOverlayText = drawDebug && !isPlayMode && m_GizmoOverlayInfo.active;
        if (!isPlayMode)
        {
            const bool hasQueuedDebug = !m_Scene->GetDebugWorldTexts().empty() || !m_Scene->GetDebugLines().empty()
                || m_DebugRenderer.GetLineCount() > 0 || m_DebugRenderer.GetTextCount() > 0;
            const bool hasArrowsOrDecals = drawDebug
                && (!registry->view<ArrowComponent>().empty() || !registry->view<DecalComponent>().empty());
            if ((drawDebug && (sceneRenderSettings.showBoundingBox || sceneRenderSettings.showPhysicsCollider
                || sceneRenderSettings.showGIProbes || HasSelectedGIEntity() || hasEditableCollider()))
                || hasQueuedDebug || hasArrowsOrDecals)
            {
                plan.requiresDebugOverlay = true;
            }
        }
        else if (!m_Scene->GetDebugLines().empty() || !m_Scene->GetDebugWorldTexts().empty())
        {
            plan.requiresDebugOverlay = true;
        }

        // 9. Check for Grid (rendered inside DebugPass so it is excluded from post-processing)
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
            if (plan.requiresGrid)
            {
                plan.requiresDebugOverlay = true;
            }
        }

        // 10. Gizmo & Post processing requirements (native-res gizmoRT hosts 3D gizmos + projected overlay/entity/BT text)
        plan.requiresGizmo = !isGameCamera && (!m_GizmoDrawList.Empty() || wantsGizmoOverlayText || wantsEntityNames || wantsBTLabels);
        plan.requiresBloom = postProcessing.enableBloom && sceneRenderSettings.enableBloom;
        plan.requiresSSAO = postProcessing.enableSSAO;

        return plan;
    }

    void SceneRenderer::Render(ICamera *camera, FrameContext *frameContext, bool drawDebug, RenderTarget *targetFramebuffer)
    {
        IGN_PROFILE_FUNCTION();
        ScopedCPUTimer cpuRenderTotal(CPUTimingSlot::RenderTotal);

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

        if (!target->gpuCuller)
            target->gpuCuller = CreateRef<GPUCuller>();
        m_ActiveGPUCuller = target->gpuCuller.get();

        EnsureSceneEnvironmentMap();

        // Tier 2: Per-scene artistic post-processing defaults to clean PostProcessing{}
        // (enableBloom = false) when a scene has no primary CameraComponent.
        PostProcessing postProcessing{};
        CameraLens cameraLens = camera->lens;

        bool isGameCamera = false;
        if (Entity primaryCamera = m_Scene->GetPrimaryCamera())
        {
            const auto &cc = primaryCamera.GetComponent<CameraComponent>();
            postProcessing = cc.camera.postProcessing;
            cameraLens = cc.camera.lens;

            isGameCamera = camera == &cc.camera;
        }

        // Tier 1: Apply global Graphics Quality & Anti-Aliasing ceilings from GameSettings.ign.
        postProcessing.sampleMethod = sceneRenderSettings.sampleMethod;
        switch (sceneRenderSettings.sampleMethod)
        {
        case SampleMethod::NONE:
        default: break;

        case SampleMethod::FXAA:
            postProcessing.fxaaProperties.subpixQuality = sceneRenderSettings.fxaaProperties.subpixQuality;
            postProcessing.fxaaProperties.edgeThreshold = sceneRenderSettings.fxaaProperties.edgeThreshold;
            postProcessing.fxaaProperties.edgeThresholdMin = sceneRenderSettings.fxaaProperties.edgeThresholdMin;
            break;
        case SampleMethod::TAA:
            postProcessing.taaProperties.blendFactor = sceneRenderSettings.taaProperties.blendFactor;
            break;
        case SampleMethod::MSAA:
            postProcessing.msaaProperties.sampleCount = sceneRenderSettings.msaaProperties.sampleCount;
            break;
        }

        postProcessing.renderScale = glm::clamp(sceneRenderSettings.renderScale, 0.25f, 1.0f);
        postProcessing.upscalingMode = sceneRenderSettings.upscalingMode;
        postProcessing.enableBloom = postProcessing.enableBloom && sceneRenderSettings.enableBloom;

        const AOMode effectiveAOMode = (sceneRenderSettings.aoModeOverride >= 0)
            ? static_cast<AOMode>(std::clamp(sceneRenderSettings.aoModeOverride, 0, 2))
            : (postProcessing.enableSSAO ? postProcessing.aoMode : AOMode::Off);
        postProcessing.aoMode = effectiveAOMode;
        postProcessing.enableSSAO = (effectiveAOMode != AOMode::Off);
        const bool scgiActive = (sceneRenderSettings.giBackend == GIBackend::SurfaceCacheGI);
        const bool scgiDebugActive = IsSCGIDebugRenderMode(m_SceneGPUData.renderMode);
        const bool vgeomDebugActive = IsVGeomDebugRenderMode(m_SceneGPUData.renderMode);
        const bool needsPrepassConsumers = (effectiveAOMode == AOMode::GTAO) || sceneRenderSettings.enableSSR || scgiActive || scgiDebugActive;

        // 1. Build render plan before opening the command buffer so all render target /
        // post-process allocations & resizes happen while the GPU is synchronized.
        RenderPlan plan;
        {
            ScopedCPUTimer cpuBuildPlan(CPUTimingSlot::RenderBuildPlan);
            plan = BuildRenderPlan(camera, drawDebug, postProcessing, isGameCamera);
            if (m_CascadedShadowMap && m_Scene && m_Scene->registry && plan.hasActiveShadows)
            {
                auto dirLightView = m_Scene->registry->view<DirectionalLightComponent>();
                for (entt::entity _ : dirLightView)
                {
                    const auto quality = sceneRenderSettings.shadowQuality;
                    if (m_CascadedShadowMap->GetQuality() != quality)
                    {
                        m_CascadedShadowMap->Resize(quality);
                        m_ResizeWaitedThisFrame = true;
                    }
                    break;
                }
            }

            int desiredSampleCount = postProcessing.sampleMethod == SampleMethod::MSAA ? postProcessing.msaaProperties.sampleCount : 1;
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
                    if (!target->minZHiZ)
                        target->minZHiZ = CreateRef<MinZHiZPyramid>(renderWidth, renderHeight, sceneRenderSettings.ssrResolutionScale);
                    else
                        target->minZHiZ->Resize(renderWidth, renderHeight, sceneRenderSettings.ssrResolutionScale);
                    EnsurePrevSceneColor(target, renderWidth, renderHeight);
                    GetOrCreateSSRs(camera, renderWidth, renderHeight, sceneRenderSettings.ssrResolutionScale);
                }
                if (scgiActive || scgiDebugActive)
                {
                    EnsureSCGIResources();
                    if (!target->scgiViewState)
                        target->scgiViewState = CreateRef<SCGIViewState>();
                    target->scgiViewState->Resize(renderWidth, renderHeight, sceneRenderSettings.scgiIntegrateScale, sceneRenderSettings.scgiResolveHalfRes);
                }
            }

            if (plan.hasWidgets || plan.hasScreenText)
            {
                const bool hadWidgetRT = target->widgetRT != nullptr;
                EnsureWidgetRT(target, baseWidth, baseHeight);
                if (!hadWidgetRT && target->widgetRT)
                    m_CompositeBindingSetCache.clear();
            }
            if (plan.requiresDebugOverlay)
            {
                const bool hadDebugRT = target->debugRT != nullptr;
                EnsureDebugRT(target, renderWidth, renderHeight);
                if (!hadDebugRT && target->debugRT)
                    m_CompositeBindingSetCache.clear();
            }
            if (plan.requiresGizmo)
            {
                const bool hadGizmoRT = target->gizmoRT != nullptr;
                EnsureGizmoRT(target, baseWidth, baseHeight);
                if (!hadGizmoRT && target->gizmoRT)
                {
                    m_CompositeBindingSetCache.clear();
                    m_OverlayCompositeBindingSetCache.clear();
                }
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
            if (postProcessing.sampleMethod == SampleMethod::TAA)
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

            // Detect camera cuts (teleports, abrupt angle snaps, or scene mode camera switches)
            const glm::vec3 currForward = glm::normalize(camera->GetForwardDirection());
            if (target->prevViewProjValid)
            {
                const float moveDist = glm::distance(camera->position, target->prevCameraPos);
                const float forwardDot = glm::dot(currForward, target->prevCameraForward);
                if (moveDist > 5.0f || forwardDot < 0.7f)
                {
                    ResetTemporalHistory(camera);
                }
            }

            glm::mat4 projection = unjitteredProj;
            if ((postProcessing.sampleMethod == SampleMethod::TAA || postProcessing.upscalingMode == UpscalingMode::TAAU || postProcessing.upscalingMode == UpscalingMode::FSR3) && target->sceneRT)
            {
                const glm::vec2 jitter = GetTAAJitter(m_TAAFrameIndex, target->sceneRT->GetWidth(), target->sceneRT->GetHeight(), postProcessing.renderScale);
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
                ScopedCPUTimer cpuPreallocate(CPUTimingSlot::RenderPreallocateGPU);
                PreallocateGPUData(cmd, frameContext);
            }
            else
            {
                CPUTimings::Record(CPUTimingSlot::RenderPreallocateGPU, 0.0);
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
            const uint32_t vgeomFrameSlot = static_cast<uint32_t>(frameContext->frameIndexInFlight % GPUCuller::kFramesInFlight);
            const bool vgeomEligible = (sceneRenderSettings.enableVirtualGeometry || vgeomDebugActive)
                && m_ActiveGPUCuller && m_ActiveGPUCuller->IsSupported()
                && (!msaaActive || vgeomDebugActive)
                && plan.hasMeshes;
            const bool vgeomCanUseSW = sceneRenderSettings.vgeomEnableSWRaster
                && DeviceManager::GetInstance() && DeviceManager::GetInstance()->IsShaderBufferInt64AtomicsSupported()
                && sceneRenderSettings.vgeomSWMaxRectPx > 0.0f;
            const bool vgeomTrackOverdraw = (m_SceneGPUData.renderMode == RENDER_MODE_VGEOM_OVERDRAW);

            std::unordered_set<Material *> vgeomUploadedMaterials;
            bool vgeomActiveThisFrame = false;
            if (vgeomEligible)
            {
                const bool markForLegacy = !msaaActive;
                {
                    ScopedCPUTimer cpuVGeomCollect(CPUTimingSlot::RenderVGeomCollect);
                    vgeomActiveThisFrame = CollectVirtualGeometryCandidates(
                        cmd, camera, frameContext, vgeomFrameSlot, markForLegacy, m_VGeomCandidates, vgeomUploadedMaterials);
                }
                if (vgeomActiveThisFrame)
                {
                    EnsureVGeomTargets(target, renderWidth, renderHeight, vgeomTrackOverdraw, vgeomCanUseSW, /*useSeparateDepth=*/msaaActive);
                    if (!target->vgeomVisRT || !target->vgeomVisTex)
                    {
                        vgeomActiveThisFrame = false;
                        m_FramePacket.vgeomHandledSubmeshes.clear();
                        m_FramePacket.vgeomHandledAllStaticSubmeshes = false;
                    }
                }
            }
            else
            {
                CPUTimings::Record(CPUTimingSlot::RenderVGeomCollect, 0.0);
                m_FramePacket.vgeomHandledSubmeshes.clear();
                m_FramePacket.vgeomHandledAllStaticSubmeshes = false;
                m_VGeomLastCandidateCount = 0u;
            }
            const bool vgeomOwnsSceneDepth = vgeomActiveThisFrame && !msaaActive;

            const uint32_t currHistoryIndex = static_cast<uint32_t>(m_TAAFrameIndex & 1u);
            const uint32_t previousHistoryIndex = static_cast<uint32_t>((m_TAAFrameIndex ^ 1u) & 1u);
            RenderTarget *finalCompositeFB = targetFramebuffer ? targetFramebuffer : target->compositeRT->GetFramebuffer();
            const bool hasExternalTarget = targetFramebuffer && target->compositeRT && targetFramebuffer != target->compositeRT->GetFramebuffer();
            const bool mirrorCompositeForAgent = hasExternalTarget && AgentController::IsAutomationActive();
            const bool hasUI = plan.hasWidgets || plan.hasScreenText;
            const bool hasDebug = plan.requiresDebugOverlay;
            const bool taaUsesHistoryRT = postProcessing.sampleMethod == SampleMethod::TAA
                && sceneRenderSettings.sampleMethod != SampleMethod::FXAA
                && target->taaHistoryRT[currHistoryIndex] != nullptr;

            // Build RenderGraph for the frame
            m_RenderGraph.Reset();

            struct RGFrameState
            {
                bool gtaoActive = false;
                int32_t gtaoBindlessIdx = -1;
                bool ssrActive = false;
                int32_t ssrBindlessIdx = -1;
                bool scgiDiffuseActive = false;
                int32_t scgiDiffuseBindlessIdx = -1;
                Ref<Texture> edgeTexture;
                Ref<Texture> bloomTexture;
                Ref<Texture> ssaoTexture;
                Ref<Texture> gizmoTexture;
                Ref<Texture> autoExposureTexture;
                Ref<Texture> volumetricFogTexture;
                Ref<Texture> volumetricCloudTexture;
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
            const bool debugSharesSceneDepth = target->debugRT && target->debugRT->GetDepthAttachment() != nullptr
                && ((target->sceneRT && target->debugRT->GetDepthAttachment() == target->sceneRT->GetDepthAttachment())
                    || (target->depthPrepassRT && target->debugRT->GetDepthAttachment() == target->depthPrepassRT->GetDepthAttachment()));
            if (debugSharesSceneDepth && debugDepthH.IsValid())
            {
                if (target->sceneRT && target->debugRT->GetDepthAttachment() == target->sceneRT->GetDepthAttachment() && sceneDepthH.IsValid())
                    debugDepthH = sceneDepthH;
                else if (target->depthPrepassRT && target->debugRT->GetDepthAttachment() == target->depthPrepassRT->GetDepthAttachment() && prepassDepthH.IsValid())
                    debugDepthH = prepassDepthH;
            }
            RGTextureHandle gizmoColorH = importIfValid("Gizmo.Color", target->gizmoRT ? target->gizmoRT->GetColorAttachment(0) : nullptr);
            RGTextureHandle gizmoDepthH = importIfValid("Gizmo.Depth", target->gizmoRT ? target->gizmoRT->GetDepthAttachment() : nullptr);

            RGTextureHandle prevTaaHistoryH = importIfValid("TAA.PrevHistory", (target->taaHistoryValid && target->taaHistoryRT[previousHistoryIndex]) ? target->taaHistoryRT[previousHistoryIndex]->GetColorAttachment(0) : nullptr);
            RGTextureHandle currTaaHistoryH = importIfValid("TAA.CurrHistory", (taaUsesHistoryRT && target->taaHistoryRT[currHistoryIndex]) ? target->taaHistoryRT[currHistoryIndex]->GetColorAttachment(0) : nullptr);

            RGTextureHandle finalOutH = importIfValid("Composite.FinalOutput", (finalCompositeFB && finalCompositeFB->GetColorAttachmentCount() > 0) ? finalCompositeFB->GetColorAttachment(0) : nullptr);
            RGTextureHandle mirrorOutH = importIfValid("Composite.MirrorOutput",
                ((mirrorCompositeForAgent || (sceneRenderSettings.sampleMethod == SampleMethod::FXAA && postProcessing.sampleMethod == SampleMethod::TAA && hasExternalTarget))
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
                        if (!(plan.hasWidgets || plan.hasScreenText) && (target->previousPlan.hasWidgets || target->previousPlan.hasScreenText))
                        {
                            target->widgetRT->BeginRendering(c, true, target->widgetRT->HasDepthAttachment());
                            target->widgetRT->EndRendering(c);
                        }
                    }

                    if (target->debugRT)
                    {
                        target->debugRT->SetClearColorAttachmentFloat(glm::vec4(0.0f), 0);
                        target->debugRT->SetClearColorAttachmentUint(0xFFFFFFFFu, 1);
                        if (!plan.requiresDebugOverlay && target->previousPlan.requiresDebugOverlay)
                        {
                            target->debugRT->BeginRendering(c, true, !debugSharesSceneDepth && target->debugRT->HasDepthAttachment());
                            target->debugRT->EndRendering(c);
                        }
                    }

                    if (target->gizmoRT)
                    {
                        target->gizmoRT->SetClearColorAttachmentFloat(glm::vec4(0.0f), 0);
                        target->gizmoRT->SetClearDepthAttachment(1.0f, 0);
                        if (!plan.requiresGizmo && target->previousPlan.requiresGizmo)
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

            // 4b. 5D World-Space Patch SCGI acceleration structure update (once per frame)
            RGTextureHandle scgiDiffuseOutH{};
            const uint32_t scgiSlot = static_cast<uint32_t>(m_TAAFrameIndex % SCGISceneAccel::kFramesInFlight);
            SCGIRuntimeParams scgiParams = BuildSCGIRuntimeParams();
            scgiParams.lightingHash = m_SceneLightingHash;
            scgiParams.totalDirectPower = m_SceneTotalDirectPower;
            if ((scgiActive || scgiDebugActive) && m_ViewsRenderedThisFrame <= 1 && m_Scene && m_Scene->registry)
            {
                EnsureSCGIResources();
                if (m_SCGISystem)
                {
                    const glm::vec3 scgiCamPos = camera->position;
                    m_RenderGraph.AddPass("SCGI.AccelUpdate", RGPassType::Compute,
                        [&](RGPassBuilder &b)
                        {
                            b.SetGPUTimerZone("GI.SC.AccelUpdate");
                            b.HasSideEffects();
                        },
                        [&, scgiCamPos, scgiSlot, scgiParams](nri::CommandBuffer *c, const RGPassResources &)
                        {
                            IGN_PROFILE_SCOPE("SceneRenderer::SCGIAccelUpdate");
                            m_SCGISystem->DispatchAccelUpdate(c, m_Scene.get(), AssetManager::GetInstance(), scgiCamPos, scgiParams, scgiSlot);
                        });
                }
            }

            // 5. VGeom Cull+Raster + Depth-Normal Prepass + Min-Z Hi-Z + GTAO + SSR
            RGTextureHandle vgeomVisH = vgeomActiveThisFrame ? importIfValid("VGeom.VisBuffer", target->vgeomVisTex) : RGTextureHandle{};
            if (vgeomActiveThisFrame && target->vgeomVisRT)
            {
                m_RenderGraph.AddPass("VGeom.CullAndRaster", RGPassType::Graphics,
                    [&](RGPassBuilder &b)
                    {
                        b.SetGPUTimerZone("VGeom.CullAndRaster");
                        if (vgeomVisH.IsValid())
                            b.ProduceExternalTexture(vgeomVisH);
                        if (vgeomOwnsSceneDepth && sceneDepthH.IsValid())
                            b.WriteDepth(sceneDepthH);
                        b.HasSideEffects();
                    },
                    [&, vgeomFrameSlot, vgeomCanUseSW, vgeomTrackOverdraw, depthPrepassEnabled](nri::CommandBuffer *c, const RGPassResources &)
                    {
                        IGN_PROFILE_SCOPE("SceneRenderer::VGeomCullAndRaster");
                        RunVGeomCullAndRasterPass(
                            c, camera, frameContext, target.get(), m_VGeomCandidates,
                            vgeomFrameSlot, vgeomCanUseSW, vgeomTrackOverdraw, /*allowTwoPassHiZ=*/true);
                    });
            }

            RGTextureHandle gtaoOutH{};
            RGTextureHandle ssrOutH{};
            RGTextureHandle minZHiZH{};
            if (depthPrepassEnabled && target->depthPrepassRT)
            {
                const uint32_t effectSlot = target->prepassEffectSlotCursor++;

                m_RenderGraph.AddPass("DepthNormalPrepass", RGPassType::Graphics,
                    [&](RGPassBuilder &b)
                    {
                        b.SetGPUTimerZone("DepthNormalPrepass");
                        if (vgeomOwnsSceneDepth && vgeomVisH.IsValid())
                            b.ReadTexture(vgeomVisH, nri::StageBits::FRAGMENT_SHADER);
                        b.WriteColor(prepassNormalH);
                        b.WriteDepth(prepassDepthH);
                    },
                    [&, vgeomOwnsSceneDepth, vgeomFrameSlot](nri::CommandBuffer *c, const RGPassResources &)
                    {
                        IGN_PROFILE_SCOPE("SceneRenderer::DepthNormalPrepass");
                        if (vgeomOwnsSceneDepth)
                        {
                            RunVGeomNormalPrepass(c, frameContext, target.get(), target->depthPrepassRT->GetFramebuffer(), vgeomFrameSlot);
                            DepthPrepass(c, camera, frameContext, target->depthPrepassRT->GetFramebuffer(), /*clearColor=*/false, /*clearDepth=*/false);
                        }
                        else
                        {
                            DepthPrepass(c, camera, frameContext, target->depthPrepassRT->GetFramebuffer(), /*clearColor=*/true, /*clearDepth=*/true);
                        }
                    });

                if ((sceneRenderSettings.enableGPUCulling || vgeomActiveThisFrame) && m_ActiveGPUCuller && m_ActiveGPUCuller->IsSupported() && prepassDepthH.IsValid())
                {
                    m_RenderGraph.AddPass("HiZMaxPyramid", RGPassType::Compute,
                        [&](RGPassBuilder &b)
                        {
                            b.SetGPUTimerZone("HiZMaxPyramid");
                            b.ReadDepthTexture(prepassDepthH, nri::StageBits::COMPUTE_SHADER);
                            b.HasSideEffects();
                        },
                        [&](nri::CommandBuffer *c, const RGPassResources &)
                        {
                            IGN_PROFILE_SCOPE("SceneRenderer::HiZMaxPyramid");
                            if (m_ActiveGPUCuller && m_ActiveGPUCuller->BuildHiZMaxPyramid(c, target->depthPrepassRT->GetDepthAttachment()))
                            {
                                target->vgeomPrevHiZValid = true;
                            }
                        });
                }

                if (sceneRenderSettings.enableSSR && target->minZHiZ && target->minZHiZ->GetTexture() && prepassDepthH.IsValid())
                {
                    minZHiZH = importIfValid("HiZ.MinZ", target->minZHiZ->GetTexture());
                    Ref<MinZHiZPyramid> minZInstance = target->minZHiZ;
                    m_RenderGraph.AddPass("MinZHiZPyramid", RGPassType::Compute,
                        [&](RGPassBuilder &b)
                        {
                            b.SetGPUTimerZone("MinZHiZPyramid");
                            b.ReadDepthTexture(prepassDepthH, nri::StageBits::COMPUTE_SHADER);
                            b.ProduceExternalTexture(minZHiZH);
                        },
                        [&, minZInstance](nri::CommandBuffer *c, const RGPassResources &)
                        {
                            IGN_PROFILE_SCOPE("SceneRenderer::MinZHiZPyramid");
                            minZInstance->Build(c, target->depthPrepassRT->GetDepthAttachment());
                        });
                }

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
                                if (minZHiZH.IsValid()) b.ReadTexture(minZHiZH, nri::StageBits::COMPUTE_SHADER);
                                b.ProduceExternalTexture(ssrOutH);
                            },
                            [&, ssr, prevSsrTex, projection](nri::CommandBuffer *c, const RGPassResources &)
                            {
                                IGN_PROFILE_SCOPE("SceneRenderer::SSRPass");
                                ssr->Build(c, target->depthPrepassRT->GetDepthAttachment(), target->depthPrepassRT->GetColorAttachment(0),
                                    target->prevSceneColor, prevSsrTex, target->ssrHistoryValid, camera, projection, target->prevViewProj,
                                    sceneRenderSettings.ssrMaxRoughness, m_TAAFrameIndex,
                                    sceneRenderSettings.ssrMaxSteps, sceneRenderSettings.ssrBinarySearchSteps,
                                    target->minZHiZ ? target->minZHiZ->GetTexture() : nullptr);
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

                // 5b. 5D World-Space Patch SCGI (Alloc/Defrag -> LightPool -> Trace/Filter -> Resolve -> Denoise -> Upsample)
                if ((scgiActive || scgiDebugActive) && m_SCGISystem && target->scgiViewState && target->scgiViewState->IsInitialized()
                    && prepassDepthH.IsValid() && prepassNormalH.IsValid())
                {
                    scgiDiffuseOutH = importIfValid("SCGI.DiffuseOutput", target->scgiViewState->diffuseOutput);
                    Ref<SCGIViewState> viewRef = target->scgiViewState;
                    const glm::mat4 prevVP = target->prevViewProj;
                    const bool prevVPValid = target->prevViewProjValid;
                    const glm::vec3 camPos = camera->position;
                    const bool runWorldUpdate = (m_ViewsRenderedThisFrame <= 1);
                    const bool applyToColorPass = scgiActive;

                    m_RenderGraph.AddPass("SCGI.PatchGI", RGPassType::Compute,
                        [&](RGPassBuilder &b)
                        {
                            b.SetGPUTimerZone("GI.SC.PatchGI");
                            b.ReadDepthTexture(prepassDepthH, nri::StageBits::COMPUTE_SHADER);
                            b.ReadTexture(prepassNormalH, nri::StageBits::COMPUTE_SHADER);
                            if (csmDepthH.IsValid()) b.ReadDepthTexture(csmDepthH, nri::StageBits::COMPUTE_SHADER);
                            if (scgiDiffuseOutH.IsValid()) b.ProduceExternalTexture(scgiDiffuseOutH);
                        },
                        [&, viewRef, projection, prevVP, prevVPValid, camPos, scgiSlot, scgiParams, runWorldUpdate, applyToColorPass](nri::CommandBuffer *c, const RGPassResources &)
                        {
                            IGN_PROFILE_SCOPE("SceneRenderer::SCGIPatchGI");
                            const Ref<Texture> dTex = target->depthPrepassRT->GetDepthAttachment();
                            const Ref<Texture> nTex = target->depthPrepassRT->GetColorAttachment(0);
                            if (runWorldUpdate)
                            {
                                m_SCGISystem->DispatchPatchAllocAndDefrag(c, dTex, nTex, camera, projection, renderWidth, renderHeight, m_TAAFrameIndex, scgiParams);
                                m_SCGISystem->DispatchLightHitPool(c, m_SceneGPUData, frameContext, m_TAAFrameIndex, scgiSlot, scgiParams);
                                m_SCGISystem->DispatchTraceAndFilter(c, m_SceneGPUData, m_GIGPUData, frameContext, m_CascadedShadowMap.get(), camPos, m_TAAFrameIndex, scgiSlot, scgiParams);
                            }
                            m_SCGISystem->DispatchScreenResolve(c, *viewRef, dTex, nTex, camera, projection, m_SceneGPUData, m_GIGPUData, m_TAAFrameIndex, scgiParams);
                            m_SCGISystem->DispatchScreenDenoise(c, *viewRef, camera, projection, prevVP, prevVPValid, scgiParams);
                            m_SCGISystem->DispatchScreenUpsample(c, *viewRef, dTex, nTex, camera, projection);
                            if (applyToColorPass)
                            {
                                Ref<Texture> outTex = viewRef->diffuseOutput;
                                rgState.scgiDiffuseBindlessIdx = outTex ? static_cast<int32_t>(outTex->GetBindlessIndex()) : -1;
                                rgState.scgiDiffuseActive = (rgState.scgiDiffuseBindlessIdx > 0);
                            }
                        });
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
                    if (scgiDiffuseOutH.IsValid())
                        b.ReadTexture(scgiDiffuseOutH, nri::StageBits::FRAGMENT_SHADER);
                    if (vgeomOwnsSceneDepth && vgeomVisH.IsValid())
                        b.ReadTexture(vgeomVisH, nri::StageBits::FRAGMENT_SHADER);

                    b.WriteColor(sceneColorH);
                    if (sceneObjectIdH.IsValid())
                        b.WriteColor(sceneObjectIdH);
                    if (sceneDepthH.IsValid())
                    {
                        if (sharePrepassDepth || vgeomOwnsSceneDepth)
                            b.ReadDepthAttachment(sceneDepthH);
                        else
                            b.WriteDepth(sceneDepthH);
                    }
                    if (selectionColorH.IsValid())
                        b.WriteColor(selectionColorH);
                    if (selectionObjectIdH.IsValid())
                        b.WriteColor(selectionObjectIdH);
                },
                [&, postProcessing, depthPrepassEnabled, sharePrepassDepth, drawWorldEnv, renderWidth, renderHeight, vgeomOwnsSceneDepth, vgeomFrameSlot](nri::CommandBuffer *c, const RGPassResources &)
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
                    m_GIGPUData.giBackend = static_cast<int32_t>(sceneRenderSettings.giBackend);
                    m_GIGPUData.scgiIntensity = sceneRenderSettings.scgiIntensity;
                    m_GIGPUData.scgiDiffuseTextureIndex = rgState.scgiDiffuseActive ? rgState.scgiDiffuseBindlessIdx : -1;
                    m_GIGPUData.viewportInvSizeAndFlags = glm::vec4(
                        1.0f / static_cast<float>(std::max(renderWidth, 1u)),
                        1.0f / static_cast<float>(std::max(renderHeight, 1u)),
                        depthPrepassEnabled ? 1.0f : 0.0f,
                        1.0f);
                    frameContext->giBuffer.SetData(&m_GIGPUData, sizeof(m_GIGPUData));

                    bool sceneColorCleared = false;
                    bool sceneDepthCleared = sharePrepassDepth || vgeomOwnsSceneDepth;
                    m_ColorPassDepthReadOnly = sharePrepassDepth;

                    RenderTarget *sceneFramebuffer = target->sceneRT->GetFramebuffer();
                    RenderTarget *selectionFramebuffer = target->selectionRT ? target->selectionRT->GetFramebuffer() : nullptr;

                    if (vgeomOwnsSceneDepth)
                    {
                        RunVGeomResolvePass(c, frameContext, target.get(), sceneFramebuffer, vgeomFrameSlot, /*clearColor=*/true);
                        sceneColorCleared = true;
                        sceneDepthCleared = true;
                    }

                    ColorPass(c, camera, frameContext, sceneFramebuffer, selectionFramebuffer, drawDebug, plan.has2D, drawWorldEnv, sceneColorCleared, sceneDepthCleared);
                    m_ColorPassDepthReadOnly = false;
                });

            // 7b. Decal Pass (screen-space OBB decals projected onto scene depth)
            if (!m_FramePacket.decals.empty() && !msaaActive && target->sceneRT && target->sceneRT->GetDepthAttachment())
            {
                m_RenderGraph.AddPass("DecalPass", RGPassType::Graphics,
                    [&](RGPassBuilder &b)
                    {
                        b.SetGPUTimerZone("DecalPass");
                        b.WriteColor(sceneColorH);
                        if (sceneDepthH.IsValid())
                            b.ReadDepthTexture(sceneDepthH, nri::StageBits::FRAGMENT_SHADER);
                    },
                    [&](nri::CommandBuffer *c, const RGPassResources &)
                    {
                        RenderTarget *sceneFB = target->sceneRT->GetFramebuffer();
                        Ref<Texture> depthTex = target->sceneRT->GetDepthAttachment();
                        Ref<Texture> normTex = (target->depthPrepassRT && target->depthPrepassRT->GetColorAttachmentCount() > 0)
                            ? target->depthPrepassRT->GetColorAttachment(0)
                            : nullptr;
                        DecalPass(c, camera, sceneFB, depthTex, normTex);
                    });
            }

            // 7c. Effekseer VFX + Weapon Ribbon Trails
            if ((plan.hasVfx || plan.hasTrails) && !msaaActive && target->sceneRT)
            {
                m_RenderGraph.AddPass("VfxAndTrailsPass", RGPassType::Graphics,
                    [&](RGPassBuilder &b)
                    {
                        b.SetGPUTimerZone("VfxAndTrailsPass");
                        b.WriteColor(sceneColorH);
                        if (sceneDepthH.IsValid())
                            b.ReadDepthAttachment(sceneDepthH);
                    },
                    [&, renderWidth, renderHeight](nri::CommandBuffer *c, const RGPassResources &)
                    {
                        RenderTarget *sceneFB = target->sceneRT->GetFramebuffer();
                        if (plan.hasTrails)
                            TrailPass(c, camera, sceneFB);
                        if (plan.hasVfx && EffekseerSystem::Get().GetActiveInstanceCount() > 0)
                            EffekseerSystem::Get().RenderVulkan(c, sceneFB, camera, renderWidth, renderHeight);
                    });
            }

            if (!depthPrepassEnabled && vgeomActiveThisFrame && sceneRenderSettings.vgeomEnableHiZ && m_ActiveGPUCuller && m_ActiveGPUCuller->IsSupported())
            {
                Ref<Texture> hiZDepthTex = (vgeomOwnsSceneDepth && target->sceneRT)
                    ? target->sceneRT->GetDepthAttachment()
                    : (target->vgeomVisRT ? target->vgeomVisRT->GetDepthAttachment() : nullptr);
                if (hiZDepthTex)
                {
                    m_RenderGraph.AddPass("VGeom.HiZMaxPyramid", RGPassType::Compute,
                        [&](RGPassBuilder &b)
                        {
                            b.SetGPUTimerZone("HiZMaxPyramid");
                            if (vgeomOwnsSceneDepth && sceneDepthH.IsValid())
                                b.ReadDepthTexture(sceneDepthH, nri::StageBits::COMPUTE_SHADER);
                            b.HasSideEffects();
                        },
                        [&, hiZDepthTex](nri::CommandBuffer *c, const RGPassResources &)
                        {
                            if (m_ActiveGPUCuller && m_ActiveGPUCuller->BuildHiZMaxPyramid(c, hiZDepthTex))
                                target->vgeomPrevHiZValid = true;
                        });
                }
            }

            // 8. UI Pass (RmlUi + screen-space text). For Game Viewport with widgets, schedule
            // UIPass after 3D scene tonemap so live backdrop-filter: blur(...) can sample the scene.
            const bool deferGameUIPass = plan.hasWidgets && !drawDebug && target->widgetRT != nullptr;
            if ((plan.hasWidgets || plan.hasScreenText) && target->widgetRT && !deferGameUIPass)
            {
                m_RenderGraph.AddPass("UIPass", RGPassType::Graphics,
                    [&](RGPassBuilder &b)
                    {
                        b.SetGPUTimerZone("UIPass");
                        b.WriteColor(widgetColorH);
                        if (widgetDepthH.IsValid())
                            b.WriteDepth(widgetDepthH);
                    },
                    [&, drawDebug](nri::CommandBuffer *c, const RGPassResources &)
                    {
                        UIPass(c, camera, target->widgetRT->GetFramebuffer(), frameContext, drawDebug);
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
                        {
                            if (debugSharesSceneDepth)
                                b.ReadDepthAttachment(debugDepthH);
                            else
                                b.WriteDepth(debugDepthH);
                        }
                    },
                    [&, debugSharesSceneDepth](nri::CommandBuffer *c, const RGPassResources &)
                    {
                        RenderTarget *dbgFb = target->debugRT->GetFramebuffer();
                        dbgFb->SetClearColorAttachmentFloat(glm::vec4(0.0f), 0);
                        dbgFb->SetClearColorAttachmentUint(0xFFFFFFFFu, 1);
                        dbgFb->BeginRendering(c, true, !debugSharesSceneDepth && dbgFb->HasDepthAttachment());
                        dbgFb->EndRendering(c);
                        DebugPass(c, camera, dbgFb, frameContext);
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

            // 13a. Standalone Upscaler / TAA Resolve Pass (HDR -> RGBA16F history or FSR3 output, before AutoExposure, Bloom & Composite)
            RGTextureHandle resolvedSceneColorH = singleSampleSceneColorH;
            bool sceneColorOverridden = false;

            bool fsr3Active = false;
            if (vgeomDebugActive && vgeomActiveThisFrame && target->vgeomVisTex)
            {
                RGTextureDesc dbgDesc{};
                dbgDesc.width = std::max(1u, renderWidth);
                dbgDesc.height = std::max(1u, renderHeight);
                dbgDesc.format = nri::Format::RGBA16_SFLOAT;
                dbgDesc.isRenderTarget = false;
                dbgDesc.isUAV = true;
                RGTextureHandle vgeomDbgH = m_RenderGraph.CreateTexture("VGeom.DebugOut", dbgDesc);
                m_RenderGraph.AddPass("VGeom.DebugView", RGPassType::Compute,
                    [&](RGPassBuilder &b)
                    {
                        b.SetGPUTimerZone("VGeom.DebugView");
                        if (vgeomVisH.IsValid())
                            b.ReadTexture(vgeomVisH, nri::StageBits::COMPUTE_SHADER);
                        if (vgeomOwnsSceneDepth && sceneDepthH.IsValid())
                            b.ReadDepthTexture(sceneDepthH, nri::StageBits::COMPUTE_SHADER);
                        b.WriteStorageTexture(vgeomDbgH, nri::StageBits::COMPUTE_SHADER);
                    },
                    [&, vgeomDbgH, vgeomFrameSlot, vgeomTrackOverdraw](nri::CommandBuffer *c, const RGPassResources &res)
                    {
                        RunVGeomDebugView(c, target.get(), res.GetTexture(vgeomDbgH), vgeomFrameSlot, vgeomTrackOverdraw);
                    });
                resolvedSceneColorH = vgeomDbgH;
                sceneColorOverridden = true;
            }
            else if (scgiDebugActive && m_SCGISystem && target->depthPrepassRT)
            {
                RGTextureDesc dbgDesc{};
                dbgDesc.width = std::max(1u, renderWidth);
                dbgDesc.height = std::max(1u, renderHeight);
                dbgDesc.format = nri::Format::RGBA16_SFLOAT;
                dbgDesc.isRenderTarget = false;
                dbgDesc.isUAV = true;
                RGTextureHandle scgiDbgH = m_RenderGraph.CreateTexture("SCGI.DebugOut", dbgDesc);
                m_RenderGraph.AddPass("SCGI.DebugView", RGPassType::Compute,
                    [&](RGPassBuilder &b)
                    {
                        b.SetGPUTimerZone("GI.SC.DebugView");
                        if (prepassDepthH.IsValid()) b.ReadDepthTexture(prepassDepthH, nri::StageBits::COMPUTE_SHADER);
                        if (prepassNormalH.IsValid()) b.ReadTexture(prepassNormalH, nri::StageBits::COMPUTE_SHADER);
                        if (scgiDiffuseOutH.IsValid()) b.ReadTexture(scgiDiffuseOutH, nri::StageBits::COMPUTE_SHADER);
                        b.WriteStorageTexture(scgiDbgH, nri::StageBits::COMPUTE_SHADER);
                    },
                    [&, scgiDbgH, projection, scgiSlot](nri::CommandBuffer *c, const RGPassResources &res)
                    {
                        RunSCGIDebugView(c, camera, projection, target.get(), res.GetTexture(scgiDbgH), scgiSlot);
                    });
                resolvedSceneColorH = scgiDbgH;
                sceneColorOverridden = true;
            }

            const bool bypassDebugPost = (vgeomDebugActive && vgeomActiveThisFrame);
            const bool wantsFSR3 = !scgiDebugActive && !bypassDebugPost && (postProcessing.upscalingMode == UpscalingMode::FSR3)
                && !msaaActive
                && sceneDepthH.IsValid()
                && DeviceManager::GetInstance()->IsUpscalerSupported(nri::UpscalerType::FSR);
            if (wantsFSR3)
            {
                if (!target->fsrUpscaler)
                    target->fsrUpscaler = FSRUpscaler::Create();

                if (target->fsrUpscaler && target->fsrUpscaler->EnsureResources(renderWidth, renderHeight, width, height, postProcessing.renderScale))
                {
                    RGTextureHandle fsrOutH = importIfValid("FSR3.Output", target->fsrUpscaler->GetOutputTexture());
                    Ref<FSRUpscaler> fsrInstance = target->fsrUpscaler;
                    if (fsrOutH.IsValid())
                    {
                        m_RenderGraph.AddPass("FSR3Upscale", RGPassType::Compute,
                            [&](RGPassBuilder &b)
                            {
                                b.SetGPUTimerZone("FSR3Upscale");
                                b.ReadTexture(singleSampleSceneColorH, nri::StageBits::COMPUTE_SHADER);
                                b.ReadDepthTexture(sceneDepthH, nri::StageBits::COMPUTE_SHADER);
                                b.ProduceExternalTexture(fsrOutH);
                            },
                            [&, fsrInstance, singleSampleSceneColorH, sceneDepthH, postProcessing](nri::CommandBuffer *c, const RGPassResources &res)
                            {
                                IGN_PROFILE_SCOPE("SceneRenderer::FSR3UpscalePass");
                                Ref<Texture> colorTex = res.GetTexture(singleSampleSceneColorH);
                                Ref<Texture> depthTex = res.GetTexture(sceneDepthH);
                                fsrInstance->Build(c, colorTex, depthTex, camera, *target, postProcessing);
                            });

                        resolvedSceneColorH = fsrOutH;
                        sceneColorOverridden = true;
                        fsr3Active = true;
                    }
                }
            }

            if (!sceneColorOverridden && !bypassDebugPost && taaUsesHistoryRT)
            {
                Ref<RenderTarget> currHistoryRT = target->taaHistoryRT[currHistoryIndex];
                const bool taaHistoryValid = target->taaHistoryValid;
                const float taaBlendFactor = postProcessing.taaProperties.blendFactor;

                m_RenderGraph.AddPass("TAAResolvePass", RGPassType::Graphics,
                    [&](RGPassBuilder &b)
                    {
                        b.SetGPUTimerZone("TAAResolvePass");
                        b.ReadTexture(singleSampleSceneColorH, nri::StageBits::FRAGMENT_SHADER);
                        if (!msaaActive && sceneDepthH.IsValid())
                            b.ReadDepthTexture(sceneDepthH, nri::StageBits::FRAGMENT_SHADER);
                        if (prevTaaHistoryH.IsValid())
                            b.ReadTexture(prevTaaHistoryH, nri::StageBits::FRAGMENT_SHADER);
                        b.WriteColor(currTaaHistoryH);
                    },
                    [&, currHistoryRT, singleSampleSceneColorH, sceneDepthH, prevTaaHistoryH, msaaActive, taaBlendFactor, taaHistoryValid](nri::CommandBuffer *c, const RGPassResources &res)
                    {
                        IGN_PROFILE_SCOPE("SceneRenderer::TAAResolvePass");
                        Ref<Texture> colorTex = res.GetTexture(singleSampleSceneColorH);
                        Ref<Texture> depthTex = (!msaaActive && sceneDepthH.IsValid()) ? res.GetTexture(sceneDepthH) : nullptr;
                        Ref<Texture> prevHistTex = prevTaaHistoryH.IsValid() ? res.GetTexture(prevTaaHistoryH) : nullptr;
                        TAAResolvePass(c, target, currHistoryRT->GetFramebuffer(), colorTex, depthTex, prevHistTex, taaBlendFactor, taaHistoryValid);
                    });

                resolvedSceneColorH = currTaaHistoryH;
                sceneColorOverridden = true;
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
                            b.ReadTexture(resolvedSceneColorH, nri::StageBits::FRAGMENT_SHADER | nri::StageBits::COMPUTE_SHADER);
                            if (bloomOutH.IsValid())
                                b.ProduceExternalTexture(bloomOutH);
                        },
                        [&, bloomInstance, postProcessing, resolvedSceneColorH](nri::CommandBuffer *c, const RGPassResources &res)
                        {
                            IGN_PROFILE_SCOPE("SceneRenderer::BloomPass");
                            bloomInstance->settings.intensity = postProcessing.bloomIntensity;
                            bloomInstance->settings.knee = postProcessing.bloomKnee;
                            bloomInstance->settings.radius = postProcessing.bloomRadius;
                            bloomInstance->settings.threshold = postProcessing.bloomThreshold;
                            bloomInstance->settings.iterations = std::min(postProcessing.bloomIterations, sceneRenderSettings.bloomMaxIterations);

                            Ref<Texture> bloomSrc = res.GetTexture(resolvedSceneColorH);
                            bloomInstance->Build(c, bloomSrc, m_CompositeVertexBuffer);
                            rgState.bloomTexture = bloomInstance->GetBloomTexture();
                        });
                }
            }

            // 13b. Auto-Exposure (256-bin log2 luminance histogram + temporal eye adaptation)
            RGTextureHandle autoExpOutH{};
            if (postProcessing.autoExposure.enabled && resolvedSceneColorH.IsValid())
            {
                if (!target->autoExposure)
                    target->autoExposure = AutoExposure::Create();

                target->autoExposure->EnsureResources();
                autoExpOutH = importIfValid("Post.AutoExposure", target->autoExposure->GetExposureTexture());
                Ref<AutoExposure> aeInstance = target->autoExposure;
                if (aeInstance && autoExpOutH.IsValid())
                {
                    m_RenderGraph.AddPass("AutoExposure", RGPassType::Compute,
                        [&](RGPassBuilder &b)
                        {
                            b.SetGPUTimerZone("AutoExposure");
                            b.ReadTexture(resolvedSceneColorH, nri::StageBits::COMPUTE_SHADER);
                            b.ProduceExternalTexture(autoExpOutH);
                        },
                        [&, aeInstance, postProcessing, resolvedSceneColorH](nri::CommandBuffer *c, const RGPassResources &res)
                        {
                            IGN_PROFILE_SCOPE("SceneRenderer::AutoExposurePass");
                            Ref<Texture> hdrSrc = res.GetTexture(resolvedSceneColorH);
                            aeInstance->Build(c, hdrSrc, postProcessing.autoExposure);
                            rgState.autoExposureTexture = aeInstance->GetExposureTexture();
                        });
                }
            }

            // 13c. Volumetric Clouds (half-res procedural raymarching + temporal reprojection)
            RGTextureHandle vcloudOutH{};
            if (m_WorldEnvironment && m_WorldEnvironment->volumetricClouds.enabled)
            {
                if (!target->volumetricClouds)
                    target->volumetricClouds = VolumetricClouds::Create();

                if (target->volumetricClouds->EnsureResources(width, height))
                    m_CompositeBindingSetCache.clear();
                vcloudOutH = importIfValid("Atmosphere.VolumetricClouds", target->volumetricClouds->GetNextOutputTexture());
                Ref<VolumetricClouds> vcloudInstance = target->volumetricClouds;
                const auto cloudSettings = m_WorldEnvironment->volumetricClouds;
                const RGTextureHandle cloudDepthH = (!msaaActive && sceneDepthH.IsValid()) ? sceneDepthH : prepassDepthH;
                const bool useDepthForClouds = cloudDepthH.IsValid();
                const glm::mat4 prevVP = target->prevViewProj;
                const bool prevVPValid = target->prevViewProjValid;
                if (vcloudInstance && vcloudOutH.IsValid())
                {
                    m_RenderGraph.AddPass("VolumetricClouds", RGPassType::Compute,
                        [&](RGPassBuilder &b)
                        {
                            b.SetGPUTimerZone("VolumetricClouds");
                            if (useDepthForClouds)
                                b.ReadDepthTexture(cloudDepthH, nri::StageBits::COMPUTE_SHADER);
                            b.ProduceExternalTexture(vcloudOutH);
                        },
                        [&, vcloudInstance, cloudSettings, useDepthForClouds, cloudDepthH, prevVP, prevVPValid](nri::CommandBuffer *c, const RGPassResources &res)
                        {
                            IGN_PROFILE_SCOPE("SceneRenderer::VolumetricCloudsPass");
                            Ref<Texture> depthTex = useDepthForClouds ? res.GetTexture(cloudDepthH) : nullptr;
                            const glm::vec3 sunDir = glm::vec3(m_SceneGPUData.sunDirection);
                            const glm::vec3 sunColor = glm::vec3(m_SceneGPUData.sunColor);
                            const float sunIntensity = m_SceneGPUData.sunColor.w;
                            vcloudInstance->Build(c, cloudSettings, camera, prevVP, prevVPValid, sunDir, sunColor, sunIntensity, depthTex);
                            rgState.volumetricCloudTexture = vcloudInstance->GetOutputTexture();
                        });
                }
            }

            // 13d. Volumetric Fog (160x90x64 froxel injection + front-to-back scattering)
            RGTextureHandle vfogOutH{};
            if (m_WorldEnvironment && m_WorldEnvironment->volumetricFog.enabled)
            {
                if (!target->volumetricFog)
                    target->volumetricFog = VolumetricFogSystem::Create();

                target->volumetricFog->EnsureResources();
                vfogOutH = importIfValid("Atmosphere.VolumetricFog", target->volumetricFog->GetAccumulatedTexture());
                Ref<VolumetricFogSystem> vfogInstance = target->volumetricFog;
                const auto fogSettings = m_WorldEnvironment->volumetricFog;
                const glm::mat4 prevVP = target->prevViewProj;
                const bool prevVPValid = target->prevViewProjValid;
                if (vfogInstance && vfogOutH.IsValid())
                {
                    m_RenderGraph.AddPass("VolumetricFog", RGPassType::Compute,
                        [&](RGPassBuilder &b)
                        {
                            b.SetGPUTimerZone("VolumetricFog");
                            if (csmDepthH.IsValid())
                                b.ReadDepthTexture(csmDepthH, nri::StageBits::COMPUTE_SHADER);
                            b.ProduceExternalTexture(vfogOutH);
                        },
                        [&, vfogInstance, fogSettings, csmDepthH, prevVP, prevVPValid](nri::CommandBuffer *c, const RGPassResources &res)
                        {
                            IGN_PROFILE_SCOPE("SceneRenderer::VolumetricFogPass");
                            Ref<Texture> csmTex = csmDepthH.IsValid() ? res.GetTexture(csmDepthH) : nullptr;
                            const glm::vec3 sunDir = glm::vec3(m_SceneGPUData.sunDirection);
                            const glm::vec3 sunColor = glm::vec3(m_SceneGPUData.sunColor);
                            const float sunIntensity = m_SceneGPUData.sunColor.w;
                            const CSM_GPUData *csmData = m_CascadedShadowMap ? &m_CascadedShadowMap->GetGPUData() : nullptr;
                            vfogInstance->Build(
                                c,
                                fogSettings,
                                camera,
                                prevVP,
                                prevVPValid,
                                sunDir,
                                sunColor,
                                sunIntensity,
                                csmTex,
                                csmData ? csmData->lightViewProj : nullptr,
                                csmData ? csmData->cascadeSplits : nullptr);
                            rgState.volumetricFogTexture = vfogInstance->GetAccumulatedTexture();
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

            // 15. Gizmo Pass (3D gizmos + native-resolution FreeType overlay text)
            if (plan.requiresGizmo && target->gizmoRT)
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
                    [&, camera, target, frameContext](nri::CommandBuffer *c, const RGPassResources &)
                    {
                        IGN_PROFILE_SCOPE("SceneRenderer::GizmoPass");
                        RenderTarget *gizmoFb = target->gizmoRT->GetFramebuffer();
                        if (gizmoFb)
                        {
                            gizmoFb->SetClearColorAttachmentFloat(glm::vec4(0.0f), 0);
                            gizmoFb->SetClearDepthAttachment(1.0f, 0);
                            gizmoFb->BeginRendering(c, true, gizmoFb->HasDepthAttachment());
                            gizmoFb->EndRendering(c);
                        }

                        if (m_GizmoRenderer && !m_GizmoDrawList.Empty())
                        {
                            Ref<Texture> gizmoSceneDepth = (target->sceneRT && target->sceneRT->GetDepthAttachment() && target->msaaSampleCount == 1)
                                ? target->sceneRT->GetDepthAttachment()
                                : Renderer::GetWhiteTexture();

                            m_GizmoRenderer->Render(
                                c,
                                gizmoFb,
                                camera,
                                m_GizmoDrawList,
                                gizmoSceneDepth,
                                &m_SceneGPUData,
                                &m_FramePacket.pointLights,
                                &m_FramePacket.spotLights,
                                &m_GIGPUData);
                        }

                        RenderGizmoOverlayText(c, camera, target, gizmoFb, frameContext);
                        rgState.gizmoTexture = target->gizmoRT->GetColorAttachment(0);
                    });
            }

            // 16. Composite + AA Present
            auto addSceneOnlyCompositeReads = [&](RGPassBuilder &b)
            {
                b.ReadTexture(resolvedSceneColorH, nri::StageBits::FRAGMENT_SHADER);
                if (bloomOutH.IsValid())
                    b.ReadTexture(bloomOutH, nri::StageBits::FRAGMENT_SHADER);
                if (ssaoOutH.IsValid())
                    b.ReadTexture(ssaoOutH, nri::StageBits::FRAGMENT_SHADER);
                if (!msaaActive && sceneDepthH.IsValid())
                    b.ReadDepthTexture(sceneDepthH, nri::StageBits::FRAGMENT_SHADER);
                if (resolvedOrSceneObjectIdH.IsValid())
                    b.ReadTexture(resolvedOrSceneObjectIdH, nri::StageBits::FRAGMENT_SHADER);
                if (autoExpOutH.IsValid())
                    b.ReadTexture(autoExpOutH, nri::StageBits::FRAGMENT_SHADER);
                if (vfogOutH.IsValid())
                    b.ReadTexture(vfogOutH, nri::StageBits::FRAGMENT_SHADER);
                if (vcloudOutH.IsValid())
                    b.ReadTexture(vcloudOutH, nri::StageBits::FRAGMENT_SHADER);
            };

            auto addOverlayReads = [&](RGPassBuilder &b)
            {
                if (widgetColorH.IsValid())
                    b.ReadTexture(widgetColorH, nri::StageBits::FRAGMENT_SHADER);
                if (edgeOutH.IsValid())
                    b.ReadTexture(edgeOutH, nri::StageBits::FRAGMENT_SHADER);
                if (debugColorH.IsValid())
                    b.ReadTexture(debugColorH, nri::StageBits::FRAGMENT_SHADER);
                if (plan.requiresGizmo && gizmoColorH.IsValid())
                    b.ReadTexture(gizmoColorH, nri::StageBits::FRAGMENT_SHADER);
            };

            auto addCompositeInputReads = [&](RGPassBuilder &b)
            {
                addSceneOnlyCompositeReads(b);
                addOverlayReads(b);
            };

            const bool enableOutline = !isGameCamera && edgeOutH.IsValid();
            const bool hasGizmoOverlay = plan.requiresGizmo && gizmoColorH.IsValid();
            const bool hasAnyOverlays = hasUI || hasDebug || enableOutline || hasGizmoOverlay;

            PostProcessing compositePP = postProcessing;
            CameraLens compositeLens = cameraLens;
            Ref<Texture> compositeBloom = rgState.bloomTexture;
            Ref<Texture> compositeAutoExp = rgState.autoExposureTexture;
            Ref<Texture> compositeVFog = rgState.volumetricFogTexture;
            Ref<Texture> compositeVCloud = rgState.volumetricCloudTexture;
            if (bypassDebugPost)
            {
                compositePP.tonemapMode = static_cast<TonemapMode>(-1);
                compositePP.enableBloom = false;
                compositePP.enableVignette = false;
                compositePP.enableChromAb = false;
                compositePP.colorGrading.enabled = false;
                compositePP.sampleMethod = SampleMethod::NONE;
                compositeLens.enabledDOF = false;
                compositeBloom = nullptr;
                compositeAutoExp = nullptr;
                compositeVFog = nullptr;
                compositeVCloud = nullptr;
            }

            auto addDeferredGameUIWithBackdrop = [&](RGTextureHandle sceneLdrTexH)
            {
                RGTextureHandle blurredHalfH;
                RmlUiRenderInterface *rmlRI = GameUISystem::GetRenderInterface();
                const bool runBackdropBlur = rmlRI && rmlRI->HadBackdropFilterLastFrame() && width >= 4 && height >= 4;
                if (runBackdropBlur)
                {
                    RGTextureDesc halfDesc;
                    halfDesc.width = std::max(1u, width / 2u);
                    halfDesc.height = std::max(1u, height / 2u);
                    halfDesc.format = nri::Format::RGBA8_UNORM;
                    halfDesc.isRenderTarget = true;
                    halfDesc.isUAV = false;
                    RGTextureHandle downHalfH = m_RenderGraph.CreateTexture("UI.BackdropHalf", halfDesc);

                    RGTextureDesc qtrDesc = halfDesc;
                    qtrDesc.width = std::max(1u, width / 4u);
                    qtrDesc.height = std::max(1u, height / 4u);
                    RGTextureHandle downQtrH = m_RenderGraph.CreateTexture("UI.BackdropQuarter", qtrDesc);

                    blurredHalfH = m_RenderGraph.CreateTexture("UI.BackdropBlurredHalf", halfDesc);

                    m_RenderGraph.AddPass("UIBackdropBlur", RGPassType::Graphics,
                        [&](RGPassBuilder &b)
                        {
                            b.SetGPUTimerZone("UIBackdropBlur");
                            b.ReadTexture(sceneLdrTexH, nri::StageBits::FRAGMENT_SHADER);
                            b.WriteColor(downHalfH);
                        },
                        [&, sceneLdrTexH, downHalfH](nri::CommandBuffer *c, const RGPassResources &res)
                        {
                            Ref<RenderTarget> rt = m_RenderGraphPool.AcquireTransientRenderTarget(res.GetTexture(downHalfH), nullptr, "[RG] UI Backdrop Half");
                            KawaseBlurPass(c, rt.get(), res.GetTexture(sceneLdrTexH), false, 1.0f);
                        });

                    m_RenderGraph.AddPass("UIBackdropBlurQtr", RGPassType::Graphics,
                        [&](RGPassBuilder &b)
                        {
                            b.ReadTexture(downHalfH, nri::StageBits::FRAGMENT_SHADER);
                            b.WriteColor(downQtrH);
                        },
                        [&, downHalfH, downQtrH](nri::CommandBuffer *c, const RGPassResources &res)
                        {
                            Ref<RenderTarget> rt = m_RenderGraphPool.AcquireTransientRenderTarget(res.GetTexture(downQtrH), nullptr, "[RG] UI Backdrop Quarter");
                            KawaseBlurPass(c, rt.get(), res.GetTexture(downHalfH), false, 1.5f);
                        });

                    m_RenderGraph.AddPass("UIBackdropBlurUp", RGPassType::Graphics,
                        [&](RGPassBuilder &b)
                        {
                            b.ReadTexture(downQtrH, nri::StageBits::FRAGMENT_SHADER);
                            b.WriteColor(blurredHalfH);
                        },
                        [&, downQtrH, blurredHalfH](nri::CommandBuffer *c, const RGPassResources &res)
                        {
                            Ref<RenderTarget> rt = m_RenderGraphPool.AcquireTransientRenderTarget(res.GetTexture(blurredHalfH), nullptr, "[RG] UI Backdrop Blur Out");
                            KawaseBlurPass(c, rt.get(), res.GetTexture(downQtrH), true, 1.5f);
                        });
                }

                m_RenderGraph.AddPass("UIPass", RGPassType::Graphics,
                    [&](RGPassBuilder &b)
                    {
                        b.SetGPUTimerZone("UIPass");
                        b.ReadTexture(sceneLdrTexH, nri::StageBits::FRAGMENT_SHADER);
                        if (blurredHalfH.IsValid())
                            b.ReadTexture(blurredHalfH, nri::StageBits::FRAGMENT_SHADER);
                        b.WriteColor(widgetColorH);
                        if (widgetDepthH.IsValid())
                            b.WriteDepth(widgetDepthH);
                    },
                    [&, sceneLdrTexH, blurredHalfH](nri::CommandBuffer *c, const RGPassResources &res)
                    {
                        Ref<Texture> sceneTex = res.GetTexture(sceneLdrTexH);
                        Ref<Texture> blurTex = blurredHalfH.IsValid() ? res.GetTexture(blurredHalfH) : nullptr;
                        UIPass(c, camera, target->widgetRT->GetFramebuffer(), frameContext, false, sceneTex, blurTex);
                    });
            };

            const bool deferGameUIPassLocal = plan.hasWidgets && !drawDebug && target->widgetRT != nullptr;

            if (sceneRenderSettings.sampleMethod == SampleMethod::FXAA && !fsr3Active && !bypassDebugPost)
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
                        addSceneOnlyCompositeReads(b);
                        b.WriteColor(fxaaLdrH);
                    },
                    [&, cameraLens, postProcessing, msaaActive, sceneColorOverridden, resolvedSceneColorH](nri::CommandBuffer *c, const RGPassResources &res)
                    {
                        IGN_PROFILE_SCOPE("SceneRenderer::CompositePass");
                        Ref<RenderTarget> transientLdrRT = m_RenderGraphPool.AcquireTransientRenderTarget(res.GetTexture(fxaaLdrH), nullptr, "[RG] FXAA PostProcess RT");
                        Ref<Texture> sceneOverride = sceneColorOverridden ? res.GetTexture(resolvedSceneColorH) : nullptr;
                        // Output ONLY the tonemapped 3D scene before FXAA so UI, debug, outlines, and gizmo text are never blurred.
                        CompositePass(c, camera, frameContext, target, cameraLens, postProcessing, nullptr, rgState.bloomTexture, rgState.ssaoTexture, nullptr, msaaActive, transientLdrRT.get(), false, false, false, sceneOverride, rgState.autoExposureTexture, rgState.volumetricFogTexture, rgState.volumetricCloudTexture);
                    });

                if (!hasAnyOverlays)
                {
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
                else
                {
                    RGTextureHandle fxaaOutH = m_RenderGraph.CreateTexture("FXAA.LDROutput", fxaaLdrDesc);

                    m_RenderGraph.AddPass("FXAAPass", RGPassType::Graphics,
                        [&](RGPassBuilder &b)
                        {
                            b.ReadTexture(fxaaLdrH, nri::StageBits::FRAGMENT_SHADER);
                            b.WriteColor(fxaaOutH);
                        },
                        [&, fxaaLdrH, fxaaOutH](nri::CommandBuffer *c, const RGPassResources &res)
                        {
                            IGN_PROFILE_SCOPE("SceneRenderer::FXAAPass");
                            Ref<Texture> ldrInput = res.GetTexture(fxaaLdrH);
                            Ref<RenderTarget> transientFxaaOutRT = m_RenderGraphPool.AcquireTransientRenderTarget(res.GetTexture(fxaaOutH), nullptr, "[RG] FXAA Output RT");
                            FXAAPass(c, transientFxaaOutRT.get(), ldrInput);
                        });

                    if (deferGameUIPassLocal)
                        addDeferredGameUIWithBackdrop(fxaaOutH);

                    m_RenderGraph.AddPass("OverlayCompositePass", RGPassType::Graphics,
                        [&](RGPassBuilder &b)
                        {
                            b.SetGPUTimerZone("OverlayCompositePass");
                            b.ReadTexture(fxaaOutH, nri::StageBits::FRAGMENT_SHADER);
                            addOverlayReads(b);
                            if (finalOutH.IsValid())
                                b.WriteColor(finalOutH);
                            if (mirrorOutH.IsValid())
                                b.WriteColor(mirrorOutH);
                            b.HasSideEffects();
                        },
                        [&, target, finalCompositeFB, mirrorOutH, fxaaOutH, hasDebug, hasUI, enableOutline, hasGizmoOverlay](nri::CommandBuffer *c, const RGPassResources &res)
                        {
                            IGN_PROFILE_SCOPE("SceneRenderer::OverlayCompositePass");
                            Ref<Texture> baseTex = res.GetTexture(fxaaOutH);
                            Ref<Texture> uiTex = target->widgetRT ? target->widgetRT->GetColorAttachment(0) : nullptr;
                            Ref<Texture> dbgTex = target->debugRT ? target->debugRT->GetColorAttachment(0) : nullptr;
                            OverlayCompositePass(c, target, finalCompositeFB, baseTex, uiTex, rgState.edgeTexture, dbgTex, rgState.gizmoTexture, hasDebug, hasUI, enableOutline, hasGizmoOverlay);
                            if (mirrorOutH.IsValid())
                            {
                                OverlayCompositePass(c, target, target->compositeRT->GetFramebuffer(), baseTex, uiTex, rgState.edgeTexture, dbgTex, rgState.gizmoTexture, hasDebug, hasUI, enableOutline, hasGizmoOverlay);
                            }
                        });
                }
            }
            else if (deferGameUIPassLocal)
            {
                RGTextureDesc sceneLdrDesc;
                sceneLdrDesc.width = std::max(1u, width);
                sceneLdrDesc.height = std::max(1u, height);
                sceneLdrDesc.format = nri::Format::RGBA8_UNORM;
                sceneLdrDesc.isRenderTarget = true;
                sceneLdrDesc.isUAV = false;
                RGTextureHandle sceneLdrH = m_RenderGraph.CreateTexture("Scene.LDRForUI", sceneLdrDesc);

                m_RenderGraph.AddPass("CompositePass", RGPassType::Graphics,
                    [&](RGPassBuilder &b)
                    {
                        b.SetGPUTimerZone("CompositePass");
                        addSceneOnlyCompositeReads(b);
                        b.WriteColor(sceneLdrH);
                    },
                    [&, compositeLens, compositePP, compositeBloom, compositeAutoExp, compositeVFog, compositeVCloud, msaaActive, sceneColorOverridden, resolvedSceneColorH](nri::CommandBuffer *c, const RGPassResources &res)
                    {
                        IGN_PROFILE_SCOPE("SceneRenderer::CompositePass");
                        Ref<RenderTarget> transientLdrRT = m_RenderGraphPool.AcquireTransientRenderTarget(res.GetTexture(sceneLdrH), nullptr, "[RG] Scene LDR For UI");
                        Ref<Texture> sceneOverride = sceneColorOverridden ? res.GetTexture(resolvedSceneColorH) : nullptr;
                        CompositePass(c, camera, frameContext, target, compositeLens, compositePP, nullptr, compositeBloom, rgState.ssaoTexture, nullptr, msaaActive, transientLdrRT.get(), false, false, false, sceneOverride, compositeAutoExp, compositeVFog, compositeVCloud);
                    });

                addDeferredGameUIWithBackdrop(sceneLdrH);

                m_RenderGraph.AddPass("OverlayCompositePass", RGPassType::Graphics,
                    [&](RGPassBuilder &b)
                    {
                        b.SetGPUTimerZone("OverlayCompositePass");
                        b.ReadTexture(sceneLdrH, nri::StageBits::FRAGMENT_SHADER);
                        addOverlayReads(b);
                        if (finalOutH.IsValid())
                            b.WriteColor(finalOutH);
                        if (mirrorOutH.IsValid())
                            b.WriteColor(mirrorOutH);
                        b.HasSideEffects();
                    },
                    [&, target, finalCompositeFB, mirrorOutH, sceneLdrH, hasDebug, hasUI, enableOutline, hasGizmoOverlay](nri::CommandBuffer *c, const RGPassResources &res)
                    {
                        IGN_PROFILE_SCOPE("SceneRenderer::OverlayCompositePass");
                        Ref<Texture> baseTex = res.GetTexture(sceneLdrH);
                        Ref<Texture> uiTex = target->widgetRT ? target->widgetRT->GetColorAttachment(0) : nullptr;
                        Ref<Texture> dbgTex = target->debugRT ? target->debugRT->GetColorAttachment(0) : nullptr;
                        OverlayCompositePass(c, target, finalCompositeFB, baseTex, uiTex, rgState.edgeTexture, dbgTex, rgState.gizmoTexture, hasDebug, hasUI, enableOutline, hasGizmoOverlay);
                        if (mirrorOutH.IsValid())
                        {
                            OverlayCompositePass(c, target, target->compositeRT->GetFramebuffer(), baseTex, uiTex, rgState.edgeTexture, dbgTex, rgState.gizmoTexture, hasDebug, hasUI, enableOutline, hasGizmoOverlay);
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
                    [&, finalCompositeFB, mirrorOutH, compositeLens, compositePP, compositeBloom, compositeAutoExp, compositeVFog, compositeVCloud, msaaActive, enableOutline, hasUI, hasDebug, sceneColorOverridden, resolvedSceneColorH](nri::CommandBuffer *c, const RGPassResources &res)
                    {
                        IGN_PROFILE_SCOPE("SceneRenderer::CompositePass");
                        Ref<Texture> sceneOverride = sceneColorOverridden ? res.GetTexture(resolvedSceneColorH) : nullptr;
                        CompositePass(c, camera, frameContext, target, compositeLens, compositePP, rgState.edgeTexture, compositeBloom, rgState.ssaoTexture, rgState.gizmoTexture, msaaActive, finalCompositeFB, enableOutline, hasUI, hasDebug, sceneOverride, compositeAutoExp, compositeVFog, compositeVCloud);
                        if (mirrorOutH.IsValid())
                        {
                            CompositePass(c, camera, frameContext, target, compositeLens, compositePP, rgState.edgeTexture, compositeBloom, rgState.ssaoTexture, rgState.gizmoTexture, msaaActive, target->compositeRT->GetFramebuffer(), enableOutline, hasUI, hasDebug, sceneOverride, compositeAutoExp, compositeVFog, compositeVCloud);
                        }
                    });
            }

            if (finalOutH.IsValid())
                m_RenderGraph.MarkOutput(finalOutH);
            if (mirrorOutH.IsValid())
                m_RenderGraph.MarkOutput(mirrorOutH);

            m_RenderGraph.Compile(&m_RenderGraphPool);

            DeviceManager *dm = DeviceManager::GetInstance();
            CommandBufferSlot &slot = m_CommandBufferSlots[GetActiveCommandBufferSlotIndex()];
            const bool useAsyncCompute = dm && dm->HasDedicatedComputeQueue()
                && sceneRenderSettings.enableAsyncCompute
                && m_RenderGraph.HasAsyncComputeWork()
                && slot.computeCommandBuffer != nullptr
                && slot.overlapCommandBuffer != nullptr
                && slot.postAsyncCommandBuffer != nullptr
                && m_AsyncComputeFence != nullptr;

            {
                ScopedCPUTimer cpuRecordGraph(CPUTimingSlot::RenderRecordGraph);
                if (useAsyncCompute)
                {
                    const auto &nri = dm->GetCoreInterface();
                    nri::Queue *gfxQueue = dm->GetGraphicsQueue();
                    nri::Queue *cmpQueue = dm->GetComputeQueue();
                    nri::DescriptorPool *pool = BindlessSystem::GetDescriptorPool();

                    nri.BeginCommandBuffer(*slot.computeCommandBuffer, pool);
                    nri.BeginCommandBuffer(*slot.overlapCommandBuffer, pool);
                    nri.BeginCommandBuffer(*slot.postAsyncCommandBuffer, pool);

                    const uint64_t forkVal = m_NextAsyncFenceValue++;
                    const uint64_t joinVal = m_NextAsyncFenceValue++;

                    m_RenderGraph.ExecuteWithAsyncCompute(
                        cmd,
                        slot.computeCommandBuffer,
                        slot.overlapCommandBuffer,
                        slot.postAsyncCommandBuffer,
                        [&]()
                        {
                            SubmitQueueCommandBuffer(gfxQueue, cmd, nullptr, 0, nri::StageBits::NONE,
                                m_AsyncComputeFence, forkVal, nri::StageBits::ALL);
                        },
                        [&]()
                        {
                            SubmitQueueCommandBuffer(cmpQueue, slot.computeCommandBuffer,
                                m_AsyncComputeFence, forkVal, nri::StageBits::COMPUTE_SHADER,
                                m_AsyncComputeFence, joinVal, nri::StageBits::COMPUTE_SHADER);
                        },
                        [&]()
                        {
                            SubmitQueueCommandBuffer(gfxQueue, slot.overlapCommandBuffer,
                                nullptr, 0, nri::StageBits::NONE,
                                nullptr, 0, nri::StageBits::NONE);
                        },
                        &gpuTimer);

                    gpuTimer.Resolve(slot.postAsyncCommandBuffer);
                    const uint64_t frameSignal = m_NextFenceValue++;
                    SubmitQueueCommandBuffer(gfxQueue, slot.postAsyncCommandBuffer,
                        m_AsyncComputeFence, joinVal, nri::StageBits::COMPUTE_SHADER | nri::StageBits::FRAGMENT_SHADER,
                        m_CommandFence, frameSignal, nri::StageBits::ALL);
                    slot.fenceValue = frameSignal;
                    slot.asyncFenceValue = joinVal;
                    m_IsCommandBufferRecording = false;
                }
                else
                {
                    m_RenderGraph.Execute(cmd, &gpuTimer);
                }
            }

            if ((postProcessing.sampleMethod == SampleMethod::TAA || postProcessing.upscalingMode == UpscalingMode::TAAU || postProcessing.upscalingMode == UpscalingMode::FSR3) && (target->taaHistoryRT[currHistoryIndex] || target->fsrUpscaler))
            {
                target->taaHistoryValid = true;
                target->taaPrevUnjitteredViewProj = target->currUnjitteredViewProj;
                target->taaPrevJitterUV = target->taaCurrJitterUV;
            }
            else if (postProcessing.sampleMethod != SampleMethod::TAA && postProcessing.upscalingMode != UpscalingMode::TAAU && postProcessing.upscalingMode != UpscalingMode::FSR3)
            {
                target->taaHistoryValid = false;
            }
            ++m_TAAFrameIndex;

            target->prevViewProj = target->currUnjitteredViewProj;
            target->prevViewProjValid = true;
            target->prevCameraPos = camera->position;
            target->prevCameraForward = currForward;

            target->previousPlan = plan;
            if (useAsyncCompute)
            {
                m_FramePacket.stats.shadowDrawCalls = static_cast<uint32_t>(Renderer::Stats.shadowDrawCallCount);
                m_FramePacket.stats.colorDrawCalls = static_cast<uint32_t>(Renderer::Stats.drawCallCount);
                m_ResizeWaitedThisFrame = false;
                return;
            }
        }

        m_FramePacket.stats.shadowDrawCalls = static_cast<uint32_t>(Renderer::Stats.shadowDrawCallCount);
        m_FramePacket.stats.colorDrawCalls = static_cast<uint32_t>(Renderer::Stats.drawCallCount);

        gpuTimer.Resolve(cmd);
        {
            ScopedCPUTimer cpuSubmit(CPUTimingSlot::RenderSubmit);
            SubmitCommandBuffer(cmd);
        }
        m_ResizeWaitedThisFrame = false;
    }

    void SceneRenderer::CollectSceneLighting(FrameContext *frameContext)
    {
        IGN_PROFILE_FUNCTION();

        if (!m_Scene || !m_Scene->registry)
            return;

        // Reset environment fields to neutral defaults before scanning WorldEnvironment
        // so scenes without a WorldEnvironment never inherit the previous scene's lighting.
        m_SceneGPUData.exposure = 1.1f;
        m_SceneGPUData.gamma = 2.2f;
        m_SceneGPUData.ambient = 0.03f;
        m_SceneGPUData.skyType = 0;
        m_SceneGPUData.enableIBL = 0;
        auto fnvMixU32 = [](uint64_t &h, uint32_t v)
        {
            h ^= static_cast<uint64_t>(v);
            h *= 1099511628211ull;
        };
        auto fnvMixF = [&](uint64_t &h, float v, float scale)
        {
            const int32_t q = static_cast<int32_t>(std::lround(v * scale));
            fnvMixU32(h, static_cast<uint32_t>(q));
        };
        uint64_t lightingHash = 14695981039346656037ull;
        float totalDirectPower = 0.0f;

        auto worldEnvView = m_Scene->registry->view<WorldEnvironment>();
        for (entt::entity e : worldEnvView)
        {
            WorldEnvironment &world = worldEnvView.get<WorldEnvironment>(e);
            m_SceneGPUData.exposure = world.exposure;
            m_SceneGPUData.gamma = world.gamma;
            m_SceneGPUData.ambient = world.ambient;
            m_SceneGPUData.skyType = static_cast<int>(world.skyType);
            m_SceneGPUData.enableIBL = world.enableIBL ? 1 : 0;
            fnvMixU32(lightingHash, world.enableIBL ? 1u : 0u);
            fnvMixU32(lightingHash, static_cast<uint32_t>(world.skyType));
            fnvMixF(lightingHash, world.exposure, 100.0f);
            if (world.enableIBL)
                totalDirectPower += 1.0f;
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
                fnvMixU32(lightingHash, 1u);
                fnvMixF(lightingHash, tr.world.translation.x, 50.0f);
                fnvMixF(lightingHash, tr.world.translation.y, 50.0f);
                fnvMixF(lightingHash, tr.world.translation.z, 50.0f);
                fnvMixF(lightingHash, clampedRange, 10.0f);
                fnvMixF(lightingHash, light.color.r, 100.0f);
                fnvMixF(lightingHash, light.color.g, 100.0f);
                fnvMixF(lightingHash, light.color.b, 100.0f);
                fnvMixF(lightingHash, light.intensity, 100.0f);
                totalDirectPower += std::max(light.intensity, 0.0f);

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
                fnvMixU32(lightingHash, 2u);
                fnvMixF(lightingHash, tr.world.translation.x, 50.0f);
                fnvMixF(lightingHash, tr.world.translation.y, 50.0f);
                fnvMixF(lightingHash, tr.world.translation.z, 50.0f);
                fnvMixF(lightingHash, forward.x, 100.0f);
                fnvMixF(lightingHash, forward.y, 100.0f);
                fnvMixF(lightingHash, forward.z, 100.0f);
                fnvMixF(lightingHash, clampedRange, 10.0f);
                fnvMixF(lightingHash, light.color.r, 100.0f);
                fnvMixF(lightingHash, light.color.g, 100.0f);
                fnvMixF(lightingHash, light.color.b, 100.0f);
                fnvMixF(lightingHash, light.intensity, 100.0f);
                totalDirectPower += std::max(light.intensity, 0.0f);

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

        m_SceneGPUData.sunColor = glm::vec4(0.0f);
        m_SceneGPUData.sunDirection = glm::vec4(0.0f, 1.0f, 0.0f, 0.0f);
        if (m_CascadedShadowMap)
        {
            m_CascadedShadowMap->GetGPUData().shadowStrength = 0.0f;
        }

        glm::vec3 sunDirection =
        {
            glm::cos(m_SceneGPUData.sungAngles.y) * glm::sin(m_SceneGPUData.sungAngles.x),
            glm::sin(m_SceneGPUData.sungAngles.y),
            glm::cos(m_SceneGPUData.sungAngles.y) * glm::cos(m_SceneGPUData.sungAngles.x)
        };

        bool cascadeShadow = false;
        bool hasDirectionalLight = false;
        float shadowDist = 200.0f;
        auto lightView = m_Scene->registry->view<TransformComponent, DirectionalLightComponent>();
        for (entt::entity e : lightView)
        {
            if (const auto *rc = m_Scene->registry->try_get<RenderingComponent>(e); rc && !rc->visible)
                continue;
            const TransformComponent &tr = lightView.get<TransformComponent>(e);
            const DirectionalLightComponent &light = lightView.get<DirectionalLightComponent>(e);

            sunDirection = glm::normalize(tr.world.rotation * glm::vec3(0.0f, 0.0f, 1.0f));
            cascadeShadow = light.cascadeShadow;
            hasDirectionalLight = true;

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
            fnvMixU32(lightingHash, 3u);
            fnvMixF(lightingHash, sunDirection.x, 100.0f);
            fnvMixF(lightingHash, sunDirection.y, 100.0f);
            fnvMixF(lightingHash, sunDirection.z, 100.0f);
            fnvMixF(lightingHash, light.color.r, 100.0f);
            fnvMixF(lightingHash, light.color.g, 100.0f);
            fnvMixF(lightingHash, light.color.b, 100.0f);
            fnvMixF(lightingHash, light.intensity, 100.0f);
            totalDirectPower += std::max(light.intensity, 0.0f);

            break;
        }

        // Prefab Isolation Studio Fallback Lighting:
        // Keep prefab scenes free of injected light/environment entities while ensuring models are clearly lit.
        const bool usePrefabStudioLight = m_IsPrefabIsolationMode
            && !hasDirectionalLight
            && m_SceneGPUData.numPointLights == 0
            && m_SceneGPUData.numSpotLights == 0;
        if (usePrefabStudioLight)
        {
            sunDirection = glm::normalize(glm::vec3(0.55f, 0.72f, 0.42f));
            cascadeShadow = false;
            if (m_CascadedShadowMap)
                m_CascadedShadowMap->GetGPUData().shadowStrength = 0.0f;
            m_SceneGPUData.sunDirection = glm::vec4(sunDirection, 0.0f);
            m_SceneGPUData.sunColor = glm::vec4(1.0f, 0.98f, 0.94f, 2.8f);
            m_SceneGPUData.sungAngles.x = std::atan2(sunDirection.x, sunDirection.z);
            m_SceneGPUData.sungAngles.y = std::asin(glm::clamp(sunDirection.y, -1.0f, 1.0f));
            m_SceneGPUData.sunAngularRadius = glm::radians(1.0f);
            totalDirectPower += 2.8f;
        }

        const bool usePrefabStudioIBL = m_IsPrefabIsolationMode && m_WorldEnvironment == nullptr;
        if (usePrefabStudioIBL)
        {
            m_SceneGPUData.enableIBL = 1;
            m_SceneGPUData.skyType = 1;
        }

        m_SceneLightingHash = lightingHash;
        m_SceneTotalDirectPower = totalDirectPower;

        m_FramePacket.sunDirection = sunDirection;
        m_FramePacket.shadowDistance = shadowDist;
        m_FramePacket.cascadeShadow = cascadeShadow;
        m_FramePacket.stats.hasDirectionalShadow = cascadeShadow;

        if (frameContext)
        {
            const int32_t cachedSkyIdx = m_GIGPUData.skyPrefilterCubeIndex;
            const int32_t cachedSkyMips = m_GIGPUData.skyPrefilterMipCount;
            const bool allowSkyIBL = (m_SceneGPUData.enableIBL != 0 && m_WorldEnvironment != nullptr);

            m_GIGPUData = GI_GPUData{};
            m_GIGPUData.skyPrefilterCubeIndex = allowSkyIBL ? cachedSkyIdx : -1;
            m_GIGPUData.skyPrefilterMipCount = cachedSkyMips;
            if (m_HasValidSkySH && allowSkyIBL)
            {
                for (int i = 0; i < 9; ++i)
                {
                    m_GIGPUData.skySH[i] = glm::vec4(m_CachedSkySH.c[i], i == 0 ? 1.0f : 0.0f);
                }
            }
            else if (usePrefabStudioIBL)
            {
                // Soft neutral hemisphere fill for Prefab Isolation shadows & SCGI sky rays.
                m_GIGPUData.skySH[0] = glm::vec4(0.42f, 0.44f, 0.48f, 1.0f);
                m_GIGPUData.skySH[1] = glm::vec4(0.10f, 0.12f, 0.16f, 0.0f);
            }
            else
            {
                m_GIGPUData.skySH[0].w = 0.0f;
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
                        resolvedPath = m_Scene->GetProject()->GetProjectFilepath(resolvedPath);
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

    void SceneRenderer::PreallocateGPUData(nri::CommandBuffer *cmd, FrameContext *frameContext)
    {
        IGN_PROFILE_FUNCTION();

        m_EntityObjectIndexCache.clear();
        m_EntityBoneOffsetCache.clear();
        m_SocketObjectIndexCache.clear();
        m_FramePacket.Clear();
        m_FramePacket.Reserve();
        m_FramePacket.decals = DecalSystem::GatherDecals(m_Scene.get(), AssetManager::GetInstance());

        float globalLodBias = 0.0f;
        switch (sceneRenderSettings.scalability.overall)
        {
        case ScalabilityLevel::Low:    globalLodBias = 1.0f; break;
        case ScalabilityLevel::Medium: globalLodBias = 0.5f; break;
        case ScalabilityLevel::High:   globalLodBias = 0.0f; break;
        case ScalabilityLevel::Ultra:  globalLodBias = -0.25f; break;
        default: break;
        }
        const float projScaleY = std::abs(m_FramePacket.projection[1][1]);
        const glm::vec3 camPos = m_FramePacket.cameraPosition;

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
                if (primitive)
                {
                    bool needsWrite = (!primitive->vertexBuffer || !primitive->indexBuffer);
                    if (!needsWrite)
                    {
                        for (const auto &lod : primitive->lods)
                        {
                            if (!lod.indices.empty() && !lod.indexBuffer)
                            {
                                needsWrite = true;
                                break;
                            }
                        }
                    }
                    if (needsWrite)
                    {
                        primitive->WriteBuffer(cmd);
                    }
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

            auto prevSkelLodIt = m_EntityLastSelectedLOD.find(e);
            const int32_t prevSkelLOD = (prevSkelLodIt != m_EntityLastSelectedLOD.end())
                ? static_cast<int32_t>(prevSkelLodIt->second) : -1;
            const float skelScreenSize = MeshOptimizer::ComputeProjectedScreenSize(smc.worldAABB, camPos, projScaleY);
            const uint32_t skelAvailLods = skeletalMesh->GetLODCount();
            std::vector<float> skelThresholds;
            if (!instances.empty() && instances[0] && instances[0]->GetPrimitive())
            {
                for (const auto &lvl : instances[0]->GetPrimitive()->lods)
                    skelThresholds.push_back(lvl.screenSizeThreshold);
            }
            const uint32_t skelSelectedLOD = MeshOptimizer::SelectLOD(
                skeletalMesh->GetLODSettings(),
                skelAvailLods,
                skelThresholds,
                skelScreenSize,
                globalLodBias,
                smc.forcedLOD,
                smc.lodBias,
                prevSkelLOD);
            m_EntityLastSelectedLOD[e] = skelSelectedLOD;

            SkeletalMeshPacketItem skelItem;
            skelItem.entity = e;
            skelItem.objectID = objectID;
            skelItem.worldMatrix = tr.world.GetMatrix();
            skelItem.normalMatrix = smc.normalMatrix;
            skelItem.mesh = skeletalMesh.get();
            skelItem.component = &smc;
            skelItem.boneOffset = boneOffset;
            skelItem.selectedLOD = skelSelectedLOD;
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

        // 2. Preallocate and upload Static Meshes (parallel CPU extraction + main-thread GPU upload)
        {
            struct StaticMeshCandidate
            {
                entt::entity entity = entt::null;
                const TransformComponent *tr = nullptr;
                const RenderingComponent *rc = nullptr;
                const StaticMeshComponent *smc = nullptr;
                Ref<StaticMesh> mesh;
                uint32_t objectID = 0;
                int32_t previousLOD = -1;
            };
            struct StaticMeshPrepared
            {
                std::vector<Mesh_GPUData> submeshGPUData;
                std::vector<AABB> submeshAABBs;
                uint32_t selectedLOD = 0;
            };

            std::vector<StaticMeshCandidate> candidates;
            auto staticMeshView = m_Scene->registry->view<TransformComponent, RenderingComponent, StaticMeshComponent>();
            for (entt::entity e : staticMeshView)
            {
                const auto &[tr, rc, smc] = m_Scene->registry->get<TransformComponent, RenderingComponent, StaticMeshComponent>(e);
                if (!rc.visible || smc.handle == AssetHandle(0))
                    continue;
                auto staticMesh = ResolveAsset<StaticMesh>(smc.handle);
                if (!staticMesh)
                    continue;
                const uint32_t objectID = static_cast<uint32_t>(static_cast<uint64_t>(m_Scene->registry->get<IDComponent>(e).uuid));
                auto prevIt = m_EntityLastSelectedLOD.find(e);
                const int32_t prevLOD = (prevIt != m_EntityLastSelectedLOD.end()) ? static_cast<int32_t>(prevIt->second) : -1;
                candidates.push_back({ e, &tr, &rc, &smc, std::move(staticMesh), objectID, prevLOD });
            }

            std::vector<StaticMeshPrepared> prepared(candidates.size());
            auto isIdentityMat4 = [](const glm::mat4 &m) -> bool
            {
                return m[0][0] == 1.0f && m[1][1] == 1.0f && m[2][2] == 1.0f && m[3][3] == 1.0f
                    && m[0][1] == 0.0f && m[0][2] == 0.0f && m[0][3] == 0.0f
                    && m[1][0] == 0.0f && m[1][2] == 0.0f && m[1][3] == 0.0f
                    && m[2][0] == 0.0f && m[2][1] == 0.0f && m[2][3] == 0.0f
                    && m[3][0] == 0.0f && m[3][1] == 0.0f && m[3][2] == 0.0f;
            };
            auto prepareRange = [&](size_t start, size_t len)
            {
                thread_local std::vector<float> thresholds;
                for (size_t i = start; i < start + len; ++i)
                {
                    const auto &c = candidates[i];
                    auto &out = prepared[i];
                    const auto &instances = c.mesh->GetMeshInstances();
                    const glm::mat4 worldMat = c.tr->hasCachedWorld ? c.tr->cachedWorldMatrix : c.tr->world.GetMatrix();
                    out.submeshGPUData.resize(instances.size());
                    out.submeshAABBs.resize(instances.size());

                    const bool singleInstance = (instances.size() == 1);
                    for (size_t idx = 0; idx < instances.size(); ++idx)
                    {
                        const auto &meshInstance = instances[idx];
                        Mesh_GPUData gpuData;
                        if (idx < c.smc->cachedInstanceTransforms.size())
                        {
                            gpuData = c.smc->cachedInstanceTransforms[idx];
                            out.submeshAABBs[idx] = (meshInstance->localAABB.max.x >= meshInstance->localAABB.min.x)
                                ? meshInstance->localAABB.Transform(gpuData.transformation)
                                : c.smc->worldAABB;
                        }
                        else if (isIdentityMat4(meshInstance->global))
                        {
                            gpuData.transformation = worldMat;
                            gpuData.normal = c.smc->normalMatrix;
                            out.submeshAABBs[idx] = singleInstance
                                ? c.smc->worldAABB
                                : ((meshInstance->localAABB.max.x >= meshInstance->localAABB.min.x)
                                    ? meshInstance->localAABB.Transform(gpuData.transformation)
                                    : c.smc->worldAABB);
                        }
                        else
                        {
                            gpuData.transformation = worldMat * meshInstance->global;
                            const glm::mat3 upper3(gpuData.transformation);
                            const float det = glm::determinant(upper3);
                            gpuData.normal = (std::abs(det) > 1e-8f)
                                ? glm::mat4(glm::transpose(glm::inverse(upper3)))
                                : c.smc->normalMatrix;
                            out.submeshAABBs[idx] = (meshInstance->localAABB.max.x >= meshInstance->localAABB.min.x)
                                ? meshInstance->localAABB.Transform(gpuData.transformation)
                                : c.smc->worldAABB;
                        }
                        gpuData.objectID = c.objectID;
                        gpuData.boneOffset = 0;
                        gpuData.receiveShadow = c.rc->receiveShadow ? 1u : 0u;
                        out.submeshGPUData[idx] = gpuData;
                    }

                    const uint32_t availLods = c.mesh->GetLODCount();
                    if (availLods <= 1u)
                    {
                        out.selectedLOD = 0u;
                    }
                    else
                    {
                        const float screenSize = MeshOptimizer::ComputeProjectedScreenSize(c.smc->worldAABB, camPos, projScaleY);
                        thresholds.clear();
                        if (!instances.empty() && instances[0] && instances[0]->GetPrimitive())
                        {
                            const auto &lods = instances[0]->GetPrimitive()->lods;
                            thresholds.reserve(lods.size());
                            for (const auto &lvl : lods)
                                thresholds.push_back(lvl.screenSizeThreshold);
                        }
                        out.selectedLOD = MeshOptimizer::SelectLOD(
                            c.mesh->GetLODSettings(),
                            availLods,
                            thresholds,
                            screenSize,
                            globalLodBias,
                            c.smc->forcedLOD,
                            c.smc->lodBias,
                            c.previousLOD);
                    }
                }
            };

            if (candidates.size() >= 64)
            {
                ThreadPool &pool = WorkerManager::Get().GetGeneralPool();
                const size_t workers = std::max<size_t>(1u, pool.GetThreadCount());
                const size_t chunks = std::min<size_t>(workers, std::max<size_t>(1u, candidates.size() / 32u));
                if (chunks > 1u)
                {
                    const size_t chunkSize = (candidates.size() + chunks - 1u) / chunks;
                    std::vector<std::future<void>> futures;
                    futures.reserve(chunks);
                    for (size_t ch = 0; ch < chunks; ++ch)
                    {
                        const size_t start = ch * chunkSize;
                        if (start >= candidates.size())
                            break;
                        const size_t len = std::min(chunkSize, candidates.size() - start);
                        futures.push_back(pool.Enqueue(std::function<void()>([&, start, len]() { prepareRange(start, len); })));
                    }
                    for (auto &f : futures)
                        f.get();
                }
                else
                {
                    prepareRange(0, candidates.size());
                }
            }
            else if (!candidates.empty())
            {
                prepareRange(0, candidates.size());
            }

            // Main-thread GPU buffer creation & object allocator commits
            const bool deferLegacyStaticUpload = sceneRenderSettings.enableVirtualGeometry
                && m_ActiveGPUCuller && m_ActiveGPUCuller->IsSupported()
                && !m_FramePacket.cascadeShadow
                && m_FramePacket.localShadowLights.empty();

            for (size_t i = 0; i < candidates.size(); ++i)
            {
                const auto &c = candidates[i];
                const auto &prep = prepared[i];
                const auto &instances = c.mesh->GetMeshInstances();
                const uint32_t firstObjectOffset = static_cast<uint32_t>(m_FramePacket.staticMeshObjectIndices.size());
                std::vector<uint32_t> indices;
                indices.reserve(instances.size());

                for (size_t idx = 0; idx < instances.size(); ++idx)
                {
                    if (!deferLegacyStaticUpload)
                    {
                        auto &primitive = instances[idx]->GetPrimitive();
                        if (primitive)
                        {
                            bool needsWrite = (!primitive->vertexBuffer || !primitive->indexBuffer);
                            if (!needsWrite)
                            {
                                for (const auto &lod : primitive->lods)
                                {
                                    if (!lod.indices.empty() && !lod.indexBuffer)
                                    {
                                        needsWrite = true;
                                        break;
                                    }
                                }
                            }
                            if (needsWrite)
                            {
                                primitive->WriteBuffer(cmd);
                            }
                        }
                    }
                    const uint32_t objectIndex = frameContext->objectAllocator.Allocate(cmd, prep.submeshGPUData[idx]);
                    indices.push_back(objectIndex);
                    m_FramePacket.staticMeshObjectIndices.push_back(objectIndex);
                    m_FramePacket.staticSubmeshAABBs.push_back(prep.submeshAABBs[idx]);
                }
                m_EntityObjectIndexCache[c.entity] = indices;
                m_EntityLastSelectedLOD[c.entity] = prep.selectedLOD;

                StaticMeshPacketItem staticItem;
                staticItem.entity = c.entity;
                staticItem.objectID = c.objectID;
                staticItem.worldMatrix = c.tr->hasCachedWorld ? c.tr->cachedWorldMatrix : c.tr->world.GetMatrix();
                staticItem.normalMatrix = c.smc->normalMatrix;
                staticItem.mesh = c.mesh.get();
                staticItem.component = c.smc;
                staticItem.firstObjectIndexOffset = firstObjectOffset;
                staticItem.instanceCount = static_cast<uint32_t>(instances.size());
                staticItem.selectedLOD = prep.selectedLOD;
                staticItem.isStatic = (c.rc->mobility == EntityMobility::Static);
                staticItem.castShadow = c.rc->castShadow;
                staticItem.receiveShadow = c.rc->receiveShadow;
                m_FramePacket.staticMeshes.push_back(staticItem);
                AABB meshWorldAABB = c.smc->worldAABB;
                if (meshWorldAABB.min.x > meshWorldAABB.max.x && c.mesh->localAABB.min.x <= c.mesh->localAABB.max.x)
                {
                    meshWorldAABB = c.mesh->localAABB.Transform(staticItem.worldMatrix);
                }
                m_FramePacket.staticMeshAABBs.push_back(meshWorldAABB);
            }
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

    void SceneRenderer::SetCameraDpiScale(ICamera *camera, float dpiScale)
    {
        const float clamped = glm::clamp(dpiScale, 0.5f, 4.0f);
        if (!camera)
        {
            SetViewportDpiScale(clamped);
            return;
        }
        auto it = m_RenderTargets.find(camera);
        if (it != m_RenderTargets.end() && it->second)
        {
            it->second->dpiScale = clamped;
            it->second->hasDpiScaleOverride = true;
        }
    }

    float SceneRenderer::GetCameraDpiScale(ICamera *camera) const
    {
        if (camera)
        {
            auto it = m_RenderTargets.find(camera);
            if (it != m_RenderTargets.end() && it->second && it->second->hasDpiScaleOverride)
            {
                return glm::clamp(it->second->dpiScale, 0.5f, 4.0f);
            }
        }
        return glm::clamp(m_ViewportDpiScale, 0.5f, 4.0f);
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

    Ref<CameraRenderTarget> SceneRenderer::GetRenderTarget(ICamera *camera)
    {
        auto it = m_RenderTargets.find(camera);
        if (it != m_RenderTargets.end())
            return it->second;
        return nullptr;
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
        std::erase_if(m_SelectedEntities, [ &objectID ](uint32_t id)
        {
            return id == objectID;
        });
    }

    void SceneRenderer::ClearSelectedEntities()
    {
        m_SelectedEntities.clear();
    }

    // Helper to build a debug-grid pipeline per framebuffer (once)
    uint32_t SceneRenderer::GetOrAllocateObjectIndex(nri::CommandBuffer *cmd, FrameContext *frameContext, Mesh_GPUData &gpuData,
        const std::vector<glm::mat4> &boneTransforms, bool isSkeletal, size_t instanceIndex, entt::entity entity, const std::string &socketName)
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

    namespace
    {
        std::vector<uint8_t> BuildProceduralWorldIconRGBA(WorldIconKind kind, uint32_t size = 64)
        {
            std::vector<uint8_t> pixels(static_cast<size_t>(size) * size * 4u, 0u);
            auto setPx = [&](int x, int y, float r, float g, float b, float a)
            {
                if (x < 0 || y < 0 || x >= static_cast<int>(size) || y >= static_cast<int>(size))
                    return;
                const size_t idx = (static_cast<size_t>(y) * size + static_cast<size_t>(x)) * 4u;
                const float dstA = pixels[idx + 3] / 255.0f;
                const float outA = a + dstA * (1.0f - a);
                if (outA <= 1e-4f)
                    return;
                const float outR = (r * a + (pixels[idx + 0] / 255.0f) * dstA * (1.0f - a)) / outA;
                const float outG = (g * a + (pixels[idx + 1] / 255.0f) * dstA * (1.0f - a)) / outA;
                const float outB = (b * a + (pixels[idx + 2] / 255.0f) * dstA * (1.0f - a)) / outA;
                pixels[idx + 0] = static_cast<uint8_t>(std::clamp(outR * 255.0f, 0.0f, 255.0f));
                pixels[idx + 1] = static_cast<uint8_t>(std::clamp(outG * 255.0f, 0.0f, 255.0f));
                pixels[idx + 2] = static_cast<uint8_t>(std::clamp(outB * 255.0f, 0.0f, 255.0f));
                pixels[idx + 3] = static_cast<uint8_t>(std::clamp(outA * 255.0f, 0.0f, 255.0f));
            };

            auto distSeg = [](glm::vec2 p, glm::vec2 a, glm::vec2 b) -> float
            {
                const glm::vec2 ab = b - a;
                const float h = std::clamp(glm::dot(p - a, ab) / std::max(glm::dot(ab, ab), 1e-6f), 0.0f, 1.0f);
                return glm::length(p - (a + ab * h));
            };

            auto smoothAlpha = [](float d, float width) -> float
            {
                return std::clamp(1.0f - (d - width) / 0.035f, 0.0f, 1.0f);
            };

            const float badgeRadius = 0.44f;
            for (uint32_t py = 0; py < size; ++py)
            {
                for (uint32_t px = 0; px < size; ++px)
                {
                    const glm::vec2 uv((px + 0.5f) / size - 0.5f, (py + 0.5f) / size - 0.5f);
                    const float r = glm::length(uv);
                    // Crisp dark rounded circular badge backing for readability over bright sky or dark geometry
                    const float bgA = smoothAlpha(r, badgeRadius) * 0.78f;
                    if (bgA > 0.01f)
                        setPx(px, py, 0.08f, 0.09f, 0.12f, bgA);
                    const float rimDist = std::abs(r - badgeRadius);
                    const float rimA = smoothAlpha(rimDist, 0.014f) * 0.85f;
                    if (rimA > 0.01f)
                        setPx(px, py, 0.92f, 0.94f, 0.98f, rimA);

                    float glyphA = 0.0f;
                    switch (kind)
                    {
                    case WorldIconKind::Camera:
                    {
                        const float body = std::max(std::abs(uv.x + 0.06f) - 0.16f, std::abs(uv.y) - 0.11f);
                        const float lens = distSeg(uv, { 0.10f, 0.0f }, { 0.24f, -0.09f });
                        const float lens2 = distSeg(uv, { 0.10f, 0.0f }, { 0.24f, 0.09f });
                        const float lens3 = distSeg(uv, { 0.24f, -0.09f }, { 0.24f, 0.09f });
                        glyphA = std::max({ smoothAlpha(body, 0.0f), smoothAlpha(std::min({ lens, lens2, lens3 }), 0.024f) });
                        break;
                    }
                    case WorldIconKind::DirectionalLight:
                    {
                        glyphA = smoothAlpha(r, 0.13f);
                        for (int i = 0; i < 8; ++i)
                        {
                            const float ang = i * (6.2831853f / 8.0f);
                            const glm::vec2 dir(std::cos(ang), std::sin(ang));
                            glyphA = std::max(glyphA, smoothAlpha(distSeg(uv, dir * 0.19f, dir * 0.30f), 0.022f));
                        }
                        break;
                    }
                    case WorldIconKind::PointLight:
                    {
                        const float bulb = glm::length(uv - glm::vec2(0.0f, -0.04f)) - 0.15f;
                        const float base = std::max(std::abs(uv.x) - 0.08f, std::abs(uv.y - 0.17f) - 0.06f);
                        glyphA = std::max(smoothAlpha(bulb, 0.0f), smoothAlpha(base, 0.0f));
                        for (int i = 0; i < 6; ++i)
                        {
                            const float ang = -3.14159f + i * (3.14159f / 5.0f);
                            const glm::vec2 dir(std::cos(ang), std::sin(ang));
                            glyphA = std::max(glyphA, smoothAlpha(distSeg(uv, glm::vec2(0.0f, -0.04f) + dir * 0.21f, glm::vec2(0.0f, -0.04f) + dir * 0.29f), 0.018f));
                        }
                        break;
                    }
                    case WorldIconKind::SpotLight:
                    {
                        const float head = glm::length(uv - glm::vec2(-0.14f, -0.10f)) - 0.09f;
                        const float d1 = distSeg(uv, { -0.08f, -0.05f }, { 0.24f, 0.02f });
                        const float d2 = distSeg(uv, { -0.10f, -0.01f }, { 0.10f, 0.26f });
                        const float d3 = distSeg(uv, { 0.24f, 0.02f }, { 0.10f, 0.26f });
                        glyphA = std::max({ smoothAlpha(head, 0.0f), smoothAlpha(std::min({ d1, d2, d3 }), 0.022f) });
                        break;
                    }
                    case WorldIconKind::PointLight2D:
                    {
                        const float core = smoothAlpha(r, 0.11f);
                        const float ring = smoothAlpha(std::abs(r - 0.23f), 0.022f);
                        glyphA = std::max(core, ring);
                        break;
                    }
                    case WorldIconKind::IrradianceVolume:
                    case WorldIconKind::NavMesh:
                    {
                        const glm::vec2 v0(0.0f, -0.26f), v1(0.24f, -0.12f), v2(0.24f, 0.14f), v3(0.0f, 0.28f), v4(-0.24f, 0.14f), v5(-0.24f, -0.12f), vc(0.0f, 0.01f);
                        const float d = std::min({
                            distSeg(uv, v0, v1), distSeg(uv, v1, v2), distSeg(uv, v2, v3),
                            distSeg(uv, v3, v4), distSeg(uv, v4, v5), distSeg(uv, v5, v0),
                            distSeg(uv, v0, vc), distSeg(uv, v1, vc), distSeg(uv, v5, vc), distSeg(uv, vc, v3)
                        });
                        glyphA = smoothAlpha(d, 0.022f);
                        break;
                    }
                    case WorldIconKind::ReflectionProbe:
                    {
                        const float ring = smoothAlpha(std::abs(r - 0.24f), 0.024f);
                        const float core = smoothAlpha(r, 0.19f) * (0.45f + 0.55f * std::clamp(1.0f - (uv.y + 0.15f) * 3.0f, 0.0f, 1.0f));
                        const float glint = smoothAlpha(glm::length(uv - glm::vec2(-0.08f, -0.09f)), 0.05f);
                        glyphA = std::max({ ring, core * 0.72f, glint });
                        break;
                    }
                    case WorldIconKind::WorldEnvironment:
                    {
                        const float globe = smoothAlpha(std::abs(r - 0.24f), 0.022f);
                        const float eq = smoothAlpha(std::max(std::abs(uv.y) - 0.018f, std::abs(uv.x) - 0.23f), 0.0f);
                        const float mer = smoothAlpha(std::abs(glm::length(glm::vec2(uv.x * 2.1f, uv.y)) - 0.23f), 0.024f);
                        glyphA = std::max({ globe, eq, mer });
                        break;
                    }
                    case WorldIconKind::AudioSource:
                    {
                        const float box = std::max(std::abs(uv.x + 0.14f) - 0.07f, std::abs(uv.y) - 0.10f);
                        const float c1 = distSeg(uv, { -0.08f, -0.08f }, { 0.06f, -0.20f });
                        const float c2 = distSeg(uv, { -0.08f, 0.08f }, { 0.06f, 0.20f });
                        const float c3 = distSeg(uv, { 0.06f, -0.20f }, { 0.06f, 0.20f });
                        const float wave = (uv.x > 0.10f) ? smoothAlpha(std::abs(glm::length(uv - glm::vec2(0.02f, 0.0f)) - 0.16f), 0.020f) : 0.0f;
                        glyphA = std::max({ smoothAlpha(box, 0.0f), smoothAlpha(std::min({ c1, c2, c3 }), 0.022f), wave });
                        break;
                    }
                    }

                    if (glyphA > 0.01f)
                        setPx(px, py, 1.0f, 1.0f, 1.0f, glyphA);
                }
            }
            return pixels;
        }
    }

    void SceneRenderer::EnsureWorldIconsLoaded(nri::CommandBuffer *cmd)
    {
        if (m_WorldIconsInitialized)
            return;
        m_WorldIconsInitialized = true;

        auto loadOrProcedural = [&](WorldIconKind kind, const char *path) -> Ref<Texture>
        {
            if (path && std::filesystem::exists(path))
            {
                TextureCreateInfo ci{};
                ci.format = nri::Format::RGBA8_UNORM;
                ci.mipLevels = 1;
                ci.samplerAddressU = nri::AddressMode::CLAMP_TO_EDGE;
                ci.samplerAddressV = nri::AddressMode::CLAMP_TO_EDGE;
                if (Ref<Texture> loaded = Texture::Create(std::filesystem::path(path), ci, cmd, std::string("[WorldIcon] ") + path); loaded && loaded->GetHandle())
                    return loaded;
            }
            const std::vector<uint8_t> pixels = BuildProceduralWorldIconRGBA(kind, 64);
            TextureCreateInfo ci{};
            ci.width = 64;
            ci.height = 64;
            ci.format = nri::Format::RGBA8_UNORM;
            ci.mipLevels = 1;
            ci.samplerAddressU = nri::AddressMode::CLAMP_TO_EDGE;
            ci.samplerAddressV = nri::AddressMode::CLAMP_TO_EDGE;
            return Texture::Create(pixels, ci, cmd, "[WorldIcon Procedural]");
        };

        m_WorldIconTextures[static_cast<size_t>(WorldIconKind::Camera)] = loadOrProcedural(WorldIconKind::Camera, "resources/ui/world/ic_world_camera.png");
        m_WorldIconTextures[static_cast<size_t>(WorldIconKind::DirectionalLight)] = loadOrProcedural(WorldIconKind::DirectionalLight, "resources/ui/world/ic_world_lighting.png");
        m_WorldIconTextures[static_cast<size_t>(WorldIconKind::PointLight)] = loadOrProcedural(WorldIconKind::PointLight, nullptr);
        m_WorldIconTextures[static_cast<size_t>(WorldIconKind::SpotLight)] = loadOrProcedural(WorldIconKind::SpotLight, nullptr);
        m_WorldIconTextures[static_cast<size_t>(WorldIconKind::PointLight2D)] = loadOrProcedural(WorldIconKind::PointLight2D, nullptr);
        m_WorldIconTextures[static_cast<size_t>(WorldIconKind::IrradianceVolume)] = loadOrProcedural(WorldIconKind::IrradianceVolume, nullptr);
        m_WorldIconTextures[static_cast<size_t>(WorldIconKind::ReflectionProbe)] = loadOrProcedural(WorldIconKind::ReflectionProbe, nullptr);
        m_WorldIconTextures[static_cast<size_t>(WorldIconKind::NavMesh)] = loadOrProcedural(WorldIconKind::NavMesh, nullptr);
        m_WorldIconTextures[static_cast<size_t>(WorldIconKind::WorldEnvironment)] = loadOrProcedural(WorldIconKind::WorldEnvironment, nullptr);
        m_WorldIconTextures[static_cast<size_t>(WorldIconKind::AudioSource)] = loadOrProcedural(WorldIconKind::AudioSource, "resources/ui/editor/ic_editor_audio.png");
    }

    Ref<Texture> SceneRenderer::GetWorldIconTexture(WorldIconKind kind) const
    {
        const size_t idx = static_cast<size_t>(kind);
        return idx < m_WorldIconTextures.size() ? m_WorldIconTextures[idx] : nullptr;
    }

    void SceneRenderer::CollectWorldIconEntries(Scene *scene, ICamera *camera, uint32_t viewportHeight, const std::vector<uint32_t> &selectedIDs, std::vector<WorldIconEntry> &outIcons)
    {
        outIcons.clear();
        if (!scene || !scene->registry || !camera)
            return;

        const glm::mat4 invView = glm::inverse(camera->GetView());
        const glm::vec3 camPos = glm::vec3(invView[3]);
        const float vpH = static_cast<float>(std::max(1u, viewportHeight));
        const float tanHalfFov = std::tan(glm::radians(glm::clamp(camera->fov, 10.0f, 160.0f)) * 0.5f);
        const bool isOrtho = (camera->projectionType == ProjectionType::Orthographic);

        auto isSelected = [&](uint32_t objId) -> bool
        {
            return std::find(selectedIDs.begin(), selectedIDs.end(), objId) != selectedIDs.end();
        };

        auto computeSize = [&](const glm::vec3 &worldPos) -> float
        {
            constexpr float kIconPx = 34.0f;
            if (isOrtho)
                return std::clamp(camera->orthoSize * (kIconPx / vpH), 0.15f, 8.0f);
            const float dist = std::max(glm::distance(camPos, worldPos), 0.2f);
            return std::clamp(dist * 2.0f * tanHalfFov * (kIconPx / vpH), 0.16f, 6.0f);
        };

        std::unordered_set<entt::entity> emitted;
        auto pushIcon = [&](entt::entity e, WorldIconKind kind, const glm::vec4 &tint)
        {
            if (emitted.contains(e))
                return;
            if (const auto *rc = scene->registry->try_get<RenderingComponent>(e); rc && !rc->visible)
                return;
            const auto *tr = scene->registry->try_get<TransformComponent>(e);
            const auto *id = scene->registry->try_get<IDComponent>(e);
            if (!tr || !id || id->IsInType(EntityType_Folder))
                return;

            emitted.insert(e);
            WorldIconEntry entry;
            entry.entity = e;
            entry.uuid = id->uuid;
            entry.worldPos = tr->world.translation;
            entry.worldSize = computeSize(entry.worldPos);
            entry.tintColor = tint;
            entry.kind = kind;
            entry.selected = isSelected(static_cast<uint32_t>(static_cast<uint64_t>(id->uuid)));
            outIcons.push_back(entry);
        };

        for (entt::entity e : scene->registry->view<TransformComponent, CameraComponent>())
            pushIcon(e, WorldIconKind::Camera, glm::vec4(0.88f, 0.92f, 0.98f, 1.0f));
        for (entt::entity e : scene->registry->view<TransformComponent, DirectionalLightComponent>())
        {
            const auto &lc = scene->registry->get<DirectionalLightComponent>(e);
            pushIcon(e, WorldIconKind::DirectionalLight, glm::vec4(glm::clamp(glm::vec3(lc.color), 0.25f, 1.0f), 1.0f));
        }
        for (entt::entity e : scene->registry->view<TransformComponent, SpotLightComponent>())
        {
            const auto &lc = scene->registry->get<SpotLightComponent>(e);
            pushIcon(e, WorldIconKind::SpotLight, glm::vec4(glm::clamp(glm::vec3(lc.color), 0.25f, 1.0f), 1.0f));
        }
        for (entt::entity e : scene->registry->view<TransformComponent, PointLightComponent>())
        {
            const auto &lc = scene->registry->get<PointLightComponent>(e);
            pushIcon(e, WorldIconKind::PointLight, glm::vec4(glm::clamp(glm::vec3(lc.color), 0.25f, 1.0f), 1.0f));
        }
        for (entt::entity e : scene->registry->view<TransformComponent, PointLight2DComponent>())
        {
            const auto &lc = scene->registry->get<PointLight2DComponent>(e);
            pushIcon(e, WorldIconKind::PointLight2D, glm::vec4(glm::clamp(glm::vec3(lc.color), 0.25f, 1.0f), 1.0f));
        }
        for (entt::entity e : scene->registry->view<TransformComponent, IrradianceVolumeComponent>())
            pushIcon(e, WorldIconKind::IrradianceVolume, glm::vec4(0.28f, 0.88f, 1.0f, 1.0f));
        for (entt::entity e : scene->registry->view<TransformComponent, ReflectionProbeComponent>())
            pushIcon(e, WorldIconKind::ReflectionProbe, glm::vec4(0.95f, 0.78f, 0.28f, 1.0f));
        for (entt::entity e : scene->registry->view<TransformComponent, NavMeshComponent>())
            pushIcon(e, WorldIconKind::NavMesh, glm::vec4(0.22f, 0.92f, 0.56f, 1.0f));
        for (entt::entity e : scene->registry->view<TransformComponent, WorldEnvironment>())
            pushIcon(e, WorldIconKind::WorldEnvironment, glm::vec4(0.58f, 0.78f, 1.0f, 1.0f));
        for (entt::entity e : scene->registry->view<TransformComponent, AudioSourceComponent>())
            pushIcon(e, WorldIconKind::AudioSource, glm::vec4(0.96f, 0.62f, 0.26f, 1.0f));
    }

    UUID SceneRenderer::PickWorldIcon(Scene *scene, ICamera *camera, float mouseX, float mouseY, uint32_t viewportWidth, uint32_t viewportHeight)
    {
        if (!scene || !camera || viewportWidth == 0 || viewportHeight == 0)
            return UUID(0);

        std::vector<uint32_t> emptySel;
        std::vector<WorldIconEntry> icons;
        CollectWorldIconEntries(scene, camera, viewportHeight, emptySel, icons);
        if (icons.empty())
            return UUID(0);

        const glm::mat4 vp = camera->GetProjection() * camera->GetView();
        float bestDistSq = 20.0f * 20.0f;
        float bestDepth = std::numeric_limits<float>::max();
        UUID bestUuid(0);

        for (const WorldIconEntry &icon : icons)
        {
            const glm::vec4 clip = vp * glm::vec4(icon.worldPos, 1.0f);
            if (clip.w <= 1e-4f)
                continue;
            const glm::vec3 ndc = glm::vec3(clip) / clip.w;
            if (ndc.z < 0.0f || ndc.z > 1.0f)
                continue;
            const float sx = (ndc.x * 0.5f + 0.5f) * static_cast<float>(viewportWidth);
            const float sy = (1.0f - (ndc.y * 0.5f + 0.5f)) * static_cast<float>(viewportHeight);
            const float dx = mouseX - sx;
            const float dy = mouseY - sy;
            const float dSq = dx * dx + dy * dy;
            if (dSq <= bestDistSq && (dSq < bestDistSq - 4.0f || clip.w < bestDepth))
            {
                bestDistSq = dSq;
                bestDepth = clip.w;
                bestUuid = icon.uuid;
            }
        }
        return bestUuid;
    }
}
