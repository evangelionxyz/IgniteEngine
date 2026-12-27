// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"

#include "asset_scene_renderer.hpp"

#include "renderer_2d.hpp"
#include "ignite/graphics/vertex_data.hpp"
#include "ignite/graphics/objects/shadow_map.hpp"
#include "ignite/graphics/renderer.hpp"
#include "ignite/graphics/shader.hpp"
#include "ignite/graphics/gpu_data.hpp"
#include "ignite/graphics/gpu_upload_sync.hpp"
#include "ignite/graphics/binding_cache.hpp"
#include "ignite/project/project.hpp"
#include "ignite/graphics/ui/widget_renderer.hpp"
#include "ignite/graphics/objects/environment.hpp"
#include "ignite/graphics/objects/procedural_sky.hpp"
#include "volumetric_fog.hpp"
#include "volumetric_clouds.hpp"
#include "ignite/graphics/bindless_system.hpp"

#include "ignite/scene/icamera.hpp"

#include <type_traits>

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

    Ref<Texture> AssetSceneRenderer::m_DefaultEnvTexture;

    AssetSceneRenderer::AssetSceneRenderer()
    {
        nri::SamplerDesc samplerDesc = {};
        samplerDesc.filters = { nri::Filter::NEAREST, nri::Filter::NEAREST, nri::Filter::NEAREST };
        samplerDesc.addressModes = { nri::AddressMode::CLAMP_TO_EDGE, nri::AddressMode::CLAMP_TO_EDGE, nri::AddressMode::CLAMP_TO_EDGE };
        samplerDesc.mipMax = 16.0f;
        DeviceManager::GetInstance()->GetCoreInterface().CreateSampler(*m_Device, samplerDesc, m_CompositeSampler);

        m_PreviewStaticMesh   = nullptr;
        m_PreviewSkeletalMesh = nullptr;
        m_PreviewWidget       = nullptr;
        m_SourceMaterial      = nullptr;
        m_RuntimeMaterial     = CreateRef<Material>();

        m_SceneGPUData.sunColor   = glm::vec4(1.0f, 0.98f, 0.92f, 3.0f);
        m_SceneGPUData.sungAngles = glm::vec2(glm::radians(45.0f), glm::radians(35.0f));
        m_SceneGPUData.ambient    = 0.5f;
        m_SceneGPUData.exposure   = 1.1f;
        m_SceneGPUData.gamma      = 2.2f;
    }

    AssetSceneRenderer::~AssetSceneRenderer()
    {
        GPUUploadSync::DeviceWaitIdle(m_Device);
        ClearRetainedCommandBufferAssets();

        m_FrameUniforms.clear();

        m_StaticGeometryPipelineCache.clear();
        m_StaticTransparentPipelineCache.clear();
        m_StaticWireframePipelineCache.clear();
        m_SkeletalGeometryPipelineCache.clear();
        m_SkeletalTransparentPipelineCache.clear();
        m_SkeletalWireframePipelineCache.clear();
        m_EnvironmentPipelineCache.clear();
        m_CompositePipelineCache.clear();
        m_CachedCompositeBindingSet.reset();
        for (auto &bs : m_RetiredCompositeBindingSets) bs.reset();
        m_CachedCompSceneTex.reset();
        m_CachedCompUITex.reset();
        m_CachedCompGizmoTex.reset();
        m_CachedCompPostProcessDesc = nullptr;
        m_GizmoRT.reset();
        m_Environment = nullptr;

        if (m_DefaultEnvTexture && m_DefaultEnvTexture.use_count() == 1)
        {
            m_DefaultEnvTexture = nullptr;
        }
    }

    void AssetSceneRenderer::BeginFrame()
    {
        m_Has2DPreRenderCache = false;
    }

    AssetSceneRenderer::PreviewFrameUniforms *AssetSceneRenderer::EnsureFrameUniforms(FrameContext *frameContext)
    {
        if (!frameContext)
            return nullptr;

        if (auto it = m_FrameUniforms.find(frameContext); it != m_FrameUniforms.end())
            return it->second.get();

        // Allocate per-FrameContext uniform buffers owned by this AssetSceneRenderer so preview
        // rendering never overwrites the main SceneRenderer's in-flight camera/scene/lighting UBOs.
        auto uniforms = CreateRef<PreviewFrameUniforms>();
        uniforms->reflectionProbeBuffer.Initialize(MAX_REFLECTION_PROBES, m_Device);
        GI_GPUData defaultGI{};
        uniforms->giBuffer.SetData(&defaultGI, sizeof(defaultGI));

        BindingSetDesc staticDesc;
        staticDesc.AddItem(BindingSetItem::PushConstants(0, sizeof(uint32_t)));
        staticDesc.AddItem(BindingSetItem::ConstantBuffer(1, uniforms->cameraBuffer.GetDescriptor()));
        staticDesc.AddItem(BindingSetItem::StructuredBuffer_SRV(2, frameContext->objectBuffer.GetDescriptor()));
        staticDesc.AddItem(BindingSetItem::StructuredBuffer_SRV(3, frameContext->instanceIndexBuffer.GetDescriptor()));
        staticDesc.AddItem(BindingSetItem::ConstantBuffer(4, uniforms->sceneBuffer.GetDescriptor()));
        staticDesc.AddItem(BindingSetItem::ConstantBuffer(5, uniforms->csmBuffer.GetDescriptor()));
        staticDesc.AddItem(BindingSetItem::ConstantBuffer(6, uniforms->pointLightBuffer.GetDescriptor()));
        staticDesc.AddItem(BindingSetItem::ConstantBuffer(7, uniforms->spotLightBuffer.GetDescriptor()));
        staticDesc.AddItem(BindingSetItem::ConstantBuffer(8, uniforms->giBuffer.GetDescriptor()));
        staticDesc.AddItem(BindingSetItem::StructuredBuffer_SRV(9, uniforms->reflectionProbeBuffer.GetDescriptor()));
        uniforms->staticMeshBindingSet = BindingSet::Create(staticDesc, Renderer::GetPipelineLayout(EBindingLayout::MESH_STATIC), 0);

        BindingSetDesc animDesc;
        animDesc.AddItem(BindingSetItem::PushConstants(0, sizeof(uint32_t)));
        animDesc.AddItem(BindingSetItem::ConstantBuffer(1, uniforms->cameraBuffer.GetDescriptor()));
        animDesc.AddItem(BindingSetItem::StructuredBuffer_SRV(2, frameContext->objectBuffer.GetDescriptor()));
        animDesc.AddItem(BindingSetItem::StructuredBuffer_SRV(3, frameContext->boneBuffer.GetDescriptor()));
        animDesc.AddItem(BindingSetItem::ConstantBuffer(4, uniforms->sceneBuffer.GetDescriptor()));
        animDesc.AddItem(BindingSetItem::ConstantBuffer(5, uniforms->csmBuffer.GetDescriptor()));
        animDesc.AddItem(BindingSetItem::ConstantBuffer(6, uniforms->pointLightBuffer.GetDescriptor()));
        animDesc.AddItem(BindingSetItem::ConstantBuffer(7, uniforms->spotLightBuffer.GetDescriptor()));
        animDesc.AddItem(BindingSetItem::ConstantBuffer(8, uniforms->giBuffer.GetDescriptor()));
        animDesc.AddItem(BindingSetItem::StructuredBuffer_SRV(9, uniforms->reflectionProbeBuffer.GetDescriptor()));
        uniforms->animatedBindingSet = BindingSet::Create(animDesc, Renderer::GetPipelineLayout(EBindingLayout::MESH_ANIM), 0);

        PreviewFrameUniforms *ptr = uniforms.get();
        m_FrameUniforms.emplace(frameContext, std::move(uniforms));
        return ptr;
    }

    void AssetSceneRenderer::SetPreviewMaterial(const Ref<Material> &material)
    {
        m_UseEnvironment = true;
        if (!m_Environment)
        {
            m_Environment = Environment::Create();
            m_EnvironmentTextureLoadAttempted = false;
        }
        m_SourceMaterial = material;
        if (!m_SourceMaterial)
        {
            m_RuntimeMaterial = CreateRef<Material>();
        }
        else
        {
            SyncRuntimeMaterialFromSource();
        }
    }

    void AssetSceneRenderer::SetPreviewSkeletalMesh(const Ref<SkeletalMesh> &mesh)
    {
        m_UseEnvironment = true;
        if (!m_Environment)
        {
            m_Environment = Environment::Create();
            m_EnvironmentTextureLoadAttempted = false;
        }
        if (!m_CascadedShadowMap)
        {
            // Asset previews do not run a shadow pass; keep the placeholder CSM array minimal (512^2 D16).
            m_CascadedShadowMap = CreateRef<CascadedShadowMap>(ShadowMapQuality::LOW);
        }
        m_PreviewSkeletalMesh = mesh;
    }

    void AssetSceneRenderer::SetPreviewStaticMesh(const Ref<StaticMesh> &mesh)
    {
        m_UseEnvironment = true;
        if (!m_Environment)
        {
            m_Environment = Environment::Create();
            m_EnvironmentTextureLoadAttempted = false;
        }
        if (!m_CascadedShadowMap)
        {
            m_CascadedShadowMap = CreateRef<CascadedShadowMap>(ShadowMapQuality::LOW);
        }
        m_PreviewStaticMesh = mesh;
    }

    void AssetSceneRenderer::SetPreviewPrefabMeshes(std::vector<PreviewMeshItem> items)
    {
        m_PreviewPrefabMeshes = std::move(items);
        if (!m_PreviewPrefabMeshes.empty())
        {
            m_UseEnvironment = true;
            if (!m_Environment)
            {
                m_Environment = Environment::Create();
                m_EnvironmentTextureLoadAttempted = false;
            }
            if (!m_CascadedShadowMap)
            {
                m_CascadedShadowMap = CreateRef<CascadedShadowMap>(ShadowMapQuality::LOW);
            }
        }
    }

    void AssetSceneRenderer::SetBoneTransforms(const std::vector<glm::mat4> &boneTransforms)
    {
        m_BoneTransforms = boneTransforms;
    }

    void AssetSceneRenderer::SetEnvironmentTexture(AssetHandle textureHandle)
    {
        m_EnvTexHandle = textureHandle;
        m_UseEnvironment = true;
        m_EnvironmentTextureLoadAttempted = false;
    }

    void AssetSceneRenderer::SetPreviewWidget(const Ref<WidgetCanvas> &widget)
    {
        m_UseEnvironment = false;
        m_PreviewWidget = widget;

        if (!m_WidgetRenderer)
        {
            m_WidgetRenderer = WidgetRenderer::Create(1280, 720);
        }

        if (m_WidgetRenderer)
        {
            m_WidgetRenderer->SetActiveWidget(widget);
        }
    }

    void AssetSceneRenderer::SetPreviewMouseState(uint32_t mouseX, uint32_t mouseY, bool hovered)
    {
        m_PreviewMouseX       = mouseX;
        m_PreviewMouseY       = mouseY;
        m_PreviewMouseHovered = hovered;
    }

    void AssetSceneRenderer::SetPreviewCanvasTransform(uint32_t canvasWidth, uint32_t canvasHeight, const glm::vec2 &pan, float zoom)
    {
        m_PreviewCanvasWidth  = canvasWidth;
        m_PreviewCanvasHeight = canvasHeight;
        m_PreviewPan          = pan;
        m_PreviewZoom         = std::max(zoom, 0.01f);
    }

    void AssetSceneRenderer::SetPreviewInteractionEnabled(bool enabled)
    {
        if (m_WidgetRenderer)
        {
            m_WidgetRenderer->SetPreviewInteractionEnabled(enabled);
        }
    }

    void AssetSceneRenderer::ProcessPreviewMouseWheel(float wheelX, float wheelY)
    {
        if (m_WidgetRenderer)
        {
            m_WidgetRenderer->ProcessMouseWheel(wheelX, wheelY);
        }
    }

    void AssetSceneRenderer::Render(ICamera *camera, FrameContext *frameContext, const Ref<RenderTarget> &sceneRT, const Ref<RenderTarget> &uiRT, const Ref<RenderTarget> &compositeRT)
    {
        SyncRuntimeMaterialFromSource();

        // A mesh preview is valid whenever a static or skeletal mesh is set.
        // Per-instance materials on the mesh remove the hard requirement for m_RuntimeMaterial.
        const bool hasMeshPreview   = m_PreviewStaticMesh != nullptr || m_PreviewSkeletalMesh != nullptr || !m_PreviewPrefabMeshes.empty();
        const bool hasWidgetPreview = m_PreviewWidget && m_WidgetRenderer;
        if (!camera || !sceneRT || !uiRT || !compositeRT || (!hasMeshPreview && !hasWidgetPreview))
        {
            return;
        }

        nri::CommandBuffer *cmd = BeginCommandBuffer();
        if (!cmd)
            return;
        RetainRenderTargetForCurrentCommandBuffer(sceneRT);
        RetainRenderTargetForCurrentCommandBuffer(uiRT);
        RetainRenderTargetForCurrentCommandBuffer(compositeRT);

        // Reload environment
        if (!m_EnvironmentTextureLoadAttempted && m_UseEnvironment)
        {
            m_EnvironmentTextureLoadAttempted = true;
            if (!m_DefaultEnvTexture && m_EnvTexHandle == AssetHandle(0))
            {
                TextureCreateInfo textureCI;
                textureCI.dimension       = nri::TextureType::TEXTURE_2D;
                textureCI.format          = nri::Format::RGBA32_SFLOAT;
                textureCI.flip            = true;
                textureCI.keepInitialState = true;
                textureCI.initialLayout   = nri::Layout::SHADER_RESOURCE;
                textureCI.initialAccess   = nri::AccessBits::SHADER_RESOURCE;
                m_DefaultEnvTexture       = Texture::Create("resources/hdr/snowy_field_2k.hdr", textureCI, cmd, "Asset Preview HDR");
                m_DefaultEnvTexture->SetReadyFlag(true);
            }

            Ref<Texture> envTex;
            if (m_Environment)
            {
                envTex = (m_EnvTexHandle != AssetHandle(0))
                    ? AssetManager::GetInstance()->GetAsset<Texture>(m_EnvTexHandle)
                    : ((m_DefaultEnvTexture && *m_DefaultEnvTexture) ? m_DefaultEnvTexture : Renderer::GetBlackTexture());

                if (!envTex)
                {
                    m_EnvironmentTextureLoadAttempted = false;
                }
                else
                {
                    m_Environment->SetTexture(envTex);
                    m_EnvTextureInvalidating = true;
                }
            }

            if (m_RuntimeMaterial && envTex)
            {
                m_RuntimeMaterial->InvalidateBindingSet();
            }
        }

        PreviewFrameUniforms *uniforms = EnsureFrameUniforms(frameContext);
        if (!uniforms)
        {
            SubmitCommandBuffer(cmd);
            return;
        }

        // Asset preview does not run a shadow pass; ensure the CSM depth array is in SHADER_RESOURCE
        // layout before mesh shaders sample/bind it.
        if (m_CascadedShadowMap)
        {
            m_CascadedShadowMap->EnsureShaderResourceLayout(cmd, 0);
        }

        CameraBufferData cameraBufferData = { camera->GetProjection(), camera->GetView(), glm::vec4(camera->position, 1.0f) };
        uniforms->cameraBuffer.SetData(cmd, &cameraBufferData, sizeof(CameraBufferData));
        uniforms->sceneBuffer.SetData(cmd, &m_SceneGPUData, sizeof(Scene_GPUData));
        {
            // Cascaded Shadow Map — disabled in preview (shadowStrength = 0)
            CSM_GPUData csmGpuData = {};
            csmGpuData.cascadeIndex = -1;
            csmGpuData.shadowStrength = 0.0f;
            uniforms->csmBuffer.SetData(cmd, &csmGpuData, sizeof(csmGpuData));

            PointLightBufferData pointLightData = {};
            SpotLightBufferData spotLightData = {};
            uniforms->pointLightBuffer.SetData(cmd, &pointLightData, sizeof(pointLightData));
            uniforms->spotLightBuffer.SetData(cmd, &spotLightData, sizeof(spotLightData));
        }

        // Upload mesh vertex/index/LOD buffers BEFORE opening sceneRT's dynamic rendering pass
        // (CmdCopyBuffer and transfer barriers are invalid inside an active render pass).
        if (hasMeshPreview)
        {
            PreparePreviewMeshBuffers(m_PreviewStaticMesh, cmd);
            PreparePreviewMeshBuffers(m_PreviewSkeletalMesh, cmd);
            for (const auto &item : m_PreviewPrefabMeshes)
            {
                PreparePreviewMeshBuffers(item.staticMesh, cmd);
                PreparePreviewMeshBuffers(item.skeletalMesh, cmd);
            }
        }

        // Fold all scene clears into ONE dynamic rendering pass covering environment + all preview meshes.
        // Skip clearing uiRT entirely when no widget is being previewed.
        sceneRT->SetClearColorAttachmentFloat(glm::vec4(0.1f, 0.1f, 0.1f, 1.0f), 0);
        sceneRT->SetClearColorAttachmentUint(0xFFFFFFFFu, 1);
        sceneRT->SetClearDepthAttachment(1.0f, 0);
        sceneRT->BeginRendering(cmd, true, true);

        if (m_Environment && m_UseEnvironment)
        {
            DrawEnvironment(cmd, camera, sceneRT.get(), *uniforms);
        }

        if (hasMeshPreview)
        {
            m_LastPreviewLOD = 0;
            m_LastPreviewScreenSize = 1.0f;
            m_LastPreviewTriangleCount = 0;
            m_LastPreviewVertexCount = 0;
            DrawPreviewStaticMesh(cmd, camera, sceneRT.get(), frameContext, *uniforms);
            DrawPreviewSkeletalMesh(cmd, camera, sceneRT.get(), frameContext, *uniforms);
            for (const auto &item : m_PreviewPrefabMeshes)
            {
                if (item.staticMesh)
                {
                    DrawPreviewMeshImpl(item.staticMesh, cmd, camera, sceneRT.get(), frameContext, *uniforms,
                        "resources/shaders/mesh_static.vertex.hlsl",
                        "resources/shaders/mesh_static.pixel.hlsl",
                        EBindingLayout::MESH_STATIC,
                        m_StaticGeometryPipelineCache,
                        m_StaticTransparentPipelineCache,
                        m_StaticWireframePipelineCache,
                        item.worldTransform);
                }
                if (item.skeletalMesh)
                {
                    DrawPreviewMeshImpl(item.skeletalMesh, cmd, camera, sceneRT.get(), frameContext, *uniforms,
                        "resources/shaders/mesh_anim.vertex.hlsl",
                        "resources/shaders/mesh_anim.pixel.hlsl",
                        EBindingLayout::MESH_ANIM,
                        m_SkeletalGeometryPipelineCache,
                        m_SkeletalTransparentPipelineCache,
                        m_SkeletalWireframePipelineCache,
                        item.worldTransform);
                }
            }
        }

        if (sceneRT->IsRendering())
        {
            sceneRT->EndRendering(cmd);
        }

        Ref<Texture> uiTexture = Renderer::GetBlackTexture();
        if (m_PreviewWidget)
        {
            uiRT->SetClearColorAttachmentFloat(glm::vec4(0.0f), 0);
            uiRT->SetClearColorAttachmentUint(0xFFFFFFFFu, 1);
            uiRT->SetClearDepthAttachment(1.0f, 0);
            uiRT->BeginRendering(cmd, true, true);
            uiRT->EndRendering(cmd);

            const uint32_t width  = std::max(1u, uiRT->GetWidth());
            const uint32_t height = std::max(1u, uiRT->GetHeight());

            if (m_WidgetRenderer->GetWidth() != width || m_WidgetRenderer->GetHeight() != height)
            {
                m_WidgetRenderer->Resize(width, height);
            }

            const uint32_t canvasW = m_PreviewCanvasWidth > 0 ? m_PreviewCanvasWidth : width;
            const uint32_t canvasH = m_PreviewCanvasHeight > 0 ? m_PreviewCanvasHeight : height;
            m_WidgetRenderer->SetCanvasSize(canvasW, canvasH);

            const glm::mat4 view = glm::translate(glm::mat4(1.0f), glm::vec3(m_PreviewPan.x, m_PreviewPan.y, 0.0f))
                * glm::scale(glm::mat4(1.0f), glm::vec3(m_PreviewZoom, m_PreviewZoom, 1.0f));
            m_WidgetRenderer->SetViewMatrix(view);

            m_WidgetRenderer->SetMouseHovered(m_PreviewMouseHovered);
            if (m_PreviewMouseHovered)
            {
                m_WidgetRenderer->SetMousePosition(m_PreviewMouseX, m_PreviewMouseY);
            }
            else
            {
                constexpr uint32_t offscreen = std::numeric_limits<uint32_t>::max() / 2u;
                m_WidgetRenderer->SetMousePosition(offscreen, offscreen);
            }

            m_WidgetRenderer->Update(1.0f / 60.0f);
            m_WidgetRenderer->Render(cmd, uiRT.get());
            uiTexture = uiRT->GetColorAttachment(0);
        }

        Ref<Texture> gizmoTexture = nullptr;
        if (!m_GizmoDrawList.Empty() && m_GizmoRenderer)
        {
            const uint32_t gW = std::max(1u, compositeRT->GetWidth());
            const uint32_t gH = std::max(1u, compositeRT->GetHeight());
            if (!m_GizmoRT)
            {
                RenderTargetCreateInfo gInfo = {};
                gInfo.width = gW;
                gInfo.height = gH;
                gInfo.attachments =
                {
                    FramebufferAttachments{ "[AssetPreview Gizmo Depth]", nri::Format::D32_SFLOAT_S8_UINT, nri::Layout::DEPTH_STENCIL_ATTACHMENT },
                    FramebufferAttachments{ "[AssetPreview Gizmo Color]", nri::Format::RGBA8_UNORM, nri::Layout::COLOR_ATTACHMENT },
                };
                m_GizmoRT = RenderTarget::Create(gInfo, "[AssetSceneRenderer] Gizmo RT");
            }
            else if (m_GizmoRT->GetWidth() != gW || m_GizmoRT->GetHeight() != gH)
            {
                m_GizmoRT->Resize(gW, gH);
            }

            if (m_GizmoRT)
            {
                m_GizmoRT->ClearColorAttachmentFloat(cmd, 0, glm::vec4(0.0f));
                m_GizmoRT->ClearDepthAttachment(cmd, 1.0f, 0);

                Ref<Texture> gizmoDepth = (sceneRT->GetDepthAttachment() && sceneRT->GetSampleCount() == 1)
                    ? sceneRT->GetDepthAttachment()
                    : Renderer::GetWhiteTexture();
                if (gizmoDepth && gizmoDepth->GetHandle() && gizmoDepth->GetCurrentLayout() != nri::Layout::SHADER_RESOURCE)
                {
                    const nri::Format fmt = gizmoDepth->GetFormat();
                    const bool isDepth = (fmt == nri::Format::D16_UNORM || fmt == nri::Format::D32_SFLOAT
                        || fmt == nri::Format::D24_UNORM_S8_UINT || fmt == nri::Format::D32_SFLOAT_S8_UINT);
                    const bool hasStencil = (fmt == nri::Format::D24_UNORM_S8_UINT || fmt == nri::Format::D32_SFLOAT_S8_UINT);

                    nri::TextureBarrierDesc b = {};
                    b.texture = gizmoDepth->GetHandle();
                    b.before = { gizmoDepth->GetCurrentAccess(), gizmoDepth->GetCurrentLayout(), gizmoDepth->GetCurrentStages() };
                    if (b.before.layout == nri::Layout::UNDEFINED)
                        b.before = { nri::AccessBits::NONE, nri::Layout::UNDEFINED, nri::StageBits::NONE };
                    b.after = { nri::AccessBits::SHADER_RESOURCE, nri::Layout::SHADER_RESOURCE, nri::StageBits::ALL };
                    b.mipOffset = 0;
                    b.mipNum = nri::REMAINING;
                    b.layerOffset = 0;
                    b.layerNum = nri::REMAINING;
                    b.planes = isDepth
                        ? (hasStencil ? (nri::PlaneBits::DEPTH | nri::PlaneBits::STENCIL) : nri::PlaneBits::DEPTH)
                        : nri::PlaneBits::ALL;

                    nri::BarrierDesc bd = {};
                    bd.textures = &b;
                    bd.textureNum = 1;
                    DeviceManager::GetInstance()->GetCoreInterface().CmdBarrier(*cmd, bd);
                    gizmoDepth->SetCurrentState(b.after.layout, b.after.access, b.after.stages);
                }

                m_GizmoRenderer->Render(cmd, m_GizmoRT->GetFramebuffer(), camera, m_GizmoDrawList, gizmoDepth, &m_SceneGPUData);
                gizmoTexture = m_GizmoRT->GetColorAttachment(0);
            }
        }

        CompositePass(cmd, camera, compositeRT.get(), sceneRT->GetColorAttachment(0), uiTexture, gizmoTexture, uniforms->compositePostProcessBuffer);
        SubmitCommandBuffer(cmd);
    }

    Ref<Texture> AssetSceneRenderer::GetEnvironmentMapColorTexture()
    {
        if (!m_Environment)
            return m_DefaultEnvTexture ? m_DefaultEnvTexture : nullptr;

        if (m_Environment->GetSkyType() == SkyType::ProceduralSky)
        {
            Ref<ProceduralSky> proceduralSky = m_Environment->GetProceduralSky();
            if (proceduralSky && proceduralSky->GetSkyViewLUT())
                return proceduralSky->GetSkyViewLUT();
        }

        if (m_Environment->GetHDRTexture())
            return m_Environment->GetHDRTexture();

        return m_DefaultEnvTexture ? m_DefaultEnvTexture : nullptr;
    }

    void AssetSceneRenderer::SyncRuntimeMaterialFromSource()
    {
        if (!m_SourceMaterial)
        {
            return;
        }

        if (!m_RuntimeMaterial)
        {
            m_RuntimeMaterial = CreateRef<Material>();
        }

        m_RuntimeMaterial->name                   = m_SourceMaterial->name;
        m_RuntimeMaterial->gpuData                = m_SourceMaterial->gpuData;
        m_RuntimeMaterial->baseColorTextureHandle = m_SourceMaterial->baseColorTextureHandle;
        m_RuntimeMaterial->emissiveTextureHandle  = m_SourceMaterial->emissiveTextureHandle;
        m_RuntimeMaterial->metallicTextureHandle  = m_SourceMaterial->metallicTextureHandle;
        m_RuntimeMaterial->roughnessTextureHandle = m_SourceMaterial->roughnessTextureHandle;
        m_RuntimeMaterial->normalTextureHandle    = m_SourceMaterial->normalTextureHandle;
        m_RuntimeMaterial->occlusionTextureHandle = m_SourceMaterial->occlusionTextureHandle;
        m_RuntimeMaterial->SetType(m_SourceMaterial->GetType());
        m_RuntimeMaterial->SetCullMode(m_SourceMaterial->GetCullMode());
        m_RuntimeMaterial->SetDirtyFlag(m_SourceMaterial->IsDirty());
        if (!m_RuntimeMaterial->GetBindingSet())
        {
            m_RuntimeMaterial->InvalidateBindingSet();
        }
    }

    // ---------------------------------------------------------------------------
    // DrawEnvironment
    // ---------------------------------------------------------------------------
    void AssetSceneRenderer::DrawEnvironment(nri::CommandBuffer *cmd, [[maybe_unused]] ICamera *camera, RenderTarget *rt, PreviewFrameUniforms &uniforms)
    {
        Ref<GraphicsPipeline> envPipeline;
        const FramebufferKey envKey = MakeFramebufferKey(rt, nri::FillMode::SOLID, nri::CullMode::FRONT);
        if (auto it = m_EnvironmentPipelineCache.find(envKey); it != m_EnvironmentPipelineCache.end())
        {
            envPipeline = it->second;
        }
        else
        {
            const bool hasDepthAttachment = rt->HasDepthAttachment();

            GraphicsPipelineParams params;
            params.enableBlend        = true;
            params.enableDepthWrite   = hasDepthAttachment;
            params.enableDepthTest    = hasDepthAttachment;
            params.enableDepthStencil = false;
            params.fillMode           = nri::FillMode::SOLID;
            params.cullMode           = nri::CullMode::FRONT;
            params.depthFunc          = nri::CompareOp::ALWAYS;

            Ref<Shader> vertexShader = Shader::Create("resources/shaders/skybox.vertex.hlsl", UMBRA_SHADER_TYPE_VERTEX, false);
            Ref<Shader> pixelShader  = Shader::Create("resources/shaders/skybox.pixel.hlsl",  UMBRA_SHADER_TYPE_PIXEL,  false);

            envPipeline = GraphicsPipeline::Create("Asset Preview Environment Pipeline");
            envPipeline->SetShaders({ vertexShader, pixelShader })
                .AddBindingLayout(Renderer::GetBindingLayout(EBindingLayout::ENVIRONMENT))
                .Build(rt, params);

            m_EnvironmentPipelineCache[envKey] = envPipeline;
        }

        if (m_EnvTextureInvalidating)
        {
            Ref<Texture> tex = m_Environment->GetHDRTexture();
            if (tex && tex->IsReady())
            {
                m_Environment->WriteBuffer(cmd);
                m_EnvTextureInvalidating = false;
            }
        }

        m_Environment->Draw(cmd, rt, envPipeline, uniforms.cameraBuffer, uniforms.sceneBuffer);
    }

    template<typename MeshT>
    void AssetSceneRenderer::PreparePreviewMeshBuffers(const Ref<MeshT> &mesh, nri::CommandBuffer *cmd)
    {
        if (!mesh)
            return;

        for (auto &meshInstance : mesh->GetMeshInstances())
        {
            auto &primitive = meshInstance->GetPrimitive();
            if (!primitive)
                continue;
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
                primitive->WriteBuffer(cmd);
        }
    }

    template<typename MeshT>
    void AssetSceneRenderer::DrawPreviewMeshImpl(const Ref<MeshT> &mesh, nri::CommandBuffer *cmd, ICamera *camera, RenderTarget *rt,
        FrameContext *frameContext, PreviewFrameUniforms &uniforms,
        const char *vertexShaderPath, const char *pixelShaderPath, EBindingLayout meshBindingLayout,
        std::unordered_map<FramebufferKey, Ref<GraphicsPipeline>, FramebufferKeyHash> &opaqueCache,
        std::unordered_map<FramebufferKey, Ref<GraphicsPipeline>, FramebufferKeyHash> &transparentCache,
        std::unordered_map<FramebufferKey, Ref<GraphicsPipeline>, FramebufferKeyHash> &wireframeCache,
        const glm::mat4 &rootTransform)
    {
        constexpr bool isSkeletal = std::is_same_v<MeshT, SkeletalMesh>;

        static_assert(std::is_same_v<MeshT, StaticMesh> || std::is_same_v<MeshT, SkeletalMesh>,
            "DrawPreviewMeshImpl: MeshT must be StaticMesh or SkeletalMesh");

        if (!mesh || !m_RuntimeMaterial || !rt)
            return;

        if (!m_RuntimeMaterial->UpdateBindingSet(GetEnvironmentMapColorTexture(), GetCascadedShadowMapDepthTexture()))
            return;

        RetainAssetForCurrentCommandBuffer(m_RuntimeMaterial);
        m_RuntimeMaterial->UploadToGpu(cmd);

        if (!rt->IsRendering())
        {
            PreparePreviewMeshBuffers(mesh, cmd);
        }

        const float projScaleY = camera ? std::abs(camera->GetProjection()[1][1]) : 1.0f;
        const glm::vec3 camPos = camera ? camera->position : glm::vec3(0.0f);
        const float screenSize = MeshOptimizer::ComputeProjectedScreenSize(mesh->localAABB, camPos, projScaleY);
        m_LastPreviewScreenSize = screenSize;

        // Pre-build bone matrix array (only for skeletal meshes)
        glm::mat4 bones[MAX_BONES];
        if constexpr (isSkeletal)
        {
            if (!m_BoneTransforms.empty())
            {
                const size_t boneCount = std::min(static_cast<size_t>(MAX_BONES), m_BoneTransforms.size());
                std::memcpy(bones, m_BoneTransforms.data(), boneCount * sizeof(glm::mat4));
                if (boneCount < MAX_BONES)
                {
                    std::memcpy(&bones[boneCount], &s_IdentitySkeleton[boneCount],
                        (MAX_BONES - boneCount) * sizeof(glm::mat4));
                }
            }
            else
            {
                std::memcpy(bones, s_IdentitySkeleton.data(), sizeof(bones));
            }
        }

        uint32_t boneOffset = 0;
        if constexpr (isSkeletal)
        {
            boneOffset = frameContext->boneAllocator.Allocate(cmd, bones, MAX_BONES);
        }

        const auto &nri = DeviceManager::GetInstance()->GetCoreInterface();
        const bool startedRendering = !rt->IsRendering();
        if (startedRendering)
            rt->BeginRendering(cmd, false, false);

        for (auto &meshInstance : mesh->GetMeshInstances())
        {
            auto &primitive = meshInstance->GetPrimitive();
            if (!primitive || !primitive->vertexBuffer || !primitive->indexBuffer)
                continue;

            Ref<Material> material;
            if (!m_SourceMaterial)
            {
                const AssetHandle materialHandle = meshInstance->GetMaterialAssetHandle();
                if (materialHandle != AssetHandle(0))
                {
                    material = ResolveAsset<Material>(materialHandle);
                    if (material)
                    {
                        if (material->UpdateBindingSet(GetEnvironmentMapColorTexture(), GetCascadedShadowMapDepthTexture()))
                            material->UploadToGpu(cmd);
                    }
                }
            }

            const MaterialType materialType = material ? material->GetType() : m_RuntimeMaterial->GetType();
            const bool isTransparent = materialType == MaterialType::Transparent;
            auto &pipelineCache = m_PreviewWireframe
                ? wireframeCache
                : (isTransparent ? transparentCache : opaqueCache);

            Ref<GraphicsPipeline> geopPipeline;
            const nri::FillMode fillMode = m_PreviewWireframe ? nri::FillMode::WIREFRAME : nri::FillMode::SOLID;
            const FramebufferKey fbKey = MakeFramebufferKey(rt, fillMode, nri::CullMode::NONE);
            if (auto it = pipelineCache.find(fbKey); it != pipelineCache.end())
            {
                geopPipeline = it->second;
            }
            else
            {
                GraphicsPipelineParams params;
                params.enableDepthTest = true;
                params.enableDepthStencil = false;
                params.fillMode = fillMode;
                params.cullMode = nri::CullMode::NONE;
                params.depthFunc = nri::CompareOp::LESS_EQUAL;
                params.enableBlend = (!m_PreviewWireframe && isTransparent);

                if (params.enableBlend)
                {
                    params.srcBlend = nri::BlendFactor::SRC_ALPHA;
                    params.destBlend = nri::BlendFactor::ONE_MINUS_SRC_ALPHA;
                    params.srcBlendAlpha = nri::BlendFactor::ONE;
                    params.destBlendAlpha = nri::BlendFactor::ONE_MINUS_SRC_ALPHA;
                    params.enableDepthWrite = false;
                }
                else
                {
                    params.enableDepthWrite = true;
                }

                Ref<Shader> vertexShader = Shader::Create(vertexShaderPath, UMBRA_SHADER_TYPE_VERTEX, false);
                Ref<Shader> pixelShader = Shader::Create(pixelShaderPath, UMBRA_SHADER_TYPE_PIXEL, false);

                geopPipeline = GraphicsPipeline::Create("Asset Preview Mesh Pipeline");
                geopPipeline->SetShaders({ vertexShader, pixelShader })
                    .AddBindingLayout(Renderer::GetBindingLayout(meshBindingLayout))
                    .AddBindingLayout(Renderer::GetBindingLayout(EBindingLayout::MATERIAL))
                    .AddBindingLayout(BindlessSystem::GetBindingLayout())
                    .Build(rt, params);

                pipelineCache[fbKey] = geopPipeline;
            }

            // Build per-instance GPU transform
            Mesh_GPUData gpuData;
            glm::mat4 meshTransform = rootTransform * meshInstance->global;

            if constexpr (isSkeletal)
            {
                // Apply the bone's world transform for meshes linked to a skeleton joint
                if (meshInstance->linkedJointIndex >= 0 && !m_BoneTransforms.empty())
                {
                    const auto ji = static_cast<size_t>(meshInstance->linkedJointIndex);
                    if (ji < m_BoneTransforms.size())
                        meshTransform = m_BoneTransforms[ji] * meshTransform;
                }
            }

            gpuData.transformation = meshTransform;
            if (glm::abs(glm::determinant(gpuData.transformation)) < 0.000001f)
                gpuData.transformation = glm::mat4(1.0f);

            const glm::mat3 normalMat3 = glm::transpose(glm::inverse(glm::mat3(gpuData.transformation)));
            gpuData.normal = glm::mat4(normalMat3);
            gpuData.objectID = 0xFFFFFFFFu;
            gpuData.boneOffset = boneOffset;

            // Allocate a unique object ID for this mesh instance and store it in the GPU data
            const uint32_t PushConstant_ObjectIndex = frameContext->objectAllocator.Allocate(cmd, gpuData);

            uint32_t baseOffset = 0;
            if constexpr (!isSkeletal)
            {
                baseOffset = frameContext->instanceIndexAllocator.Allocate(cmd, &PushConstant_ObjectIndex, 1);
            }

            Ref<BindingSet> meshBindingSet = uniforms.staticMeshBindingSet;
            if constexpr (isSkeletal)
            {
                meshBindingSet = uniforms.animatedBindingSet;
            }

            const Ref<BindingSet> materialBindingSet = (material && material->GetBindingSet())
                ? material->GetBindingSet()
                : m_RuntimeMaterial->GetBindingSet();

            if (meshBindingSet && materialBindingSet && geopPipeline && geopPipeline->GetHandle())
            {
                nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::GRAPHICS, *geopPipeline->GetPipelineLayout());
                nri.CmdSetPipeline(*cmd, *geopPipeline->GetHandle());

                nri::SetDescriptorSetDesc set0 = { 0, meshBindingSet->GetHandle(), nri::BindPoint::GRAPHICS };
                nri::SetDescriptorSetDesc set1 = { 1, materialBindingSet->GetHandle(), nri::BindPoint::GRAPHICS };
                nri::SetDescriptorSetDesc set2 = { 2, BindlessSystem::GetDescriptorSet(), nri::BindPoint::GRAPHICS };
                nri.CmdSetDescriptorSet(*cmd, set0);
                nri.CmdSetDescriptorSet(*cmd, set1);
                nri.CmdSetDescriptorSet(*cmd, set2);

                std::vector<float> thresholds;
                thresholds.reserve(primitive->lods.size());
                for (const auto &lvl : primitive->lods)
                    thresholds.push_back(lvl.screenSizeThreshold);

                const uint32_t selectedLOD = MeshOptimizer::SelectLOD(
                    mesh->GetLODSettings(),
                    primitive->GetLODCount(),
                    thresholds,
                    screenSize,
                    0.0f,
                    m_PreviewForcedLOD,
                    0.0f);
                const Ref<IndexBuffer> activeIndexBuffer = primitive->GetLODIndexBuffer(selectedLOD);
                m_LastPreviewLOD = std::max(m_LastPreviewLOD, selectedLOD);
                m_LastPreviewVertexCount += static_cast<uint32_t>(primitive->vertices.size());
                m_LastPreviewTriangleCount += activeIndexBuffer ? (activeIndexBuffer->GetCount() / 3u) : primitive->GetLODTriangleCount(selectedLOD);

                constexpr uint32_t vertexStride = isSkeletal ? static_cast<uint32_t>(sizeof(VertexMeshAnim)) : static_cast<uint32_t>(sizeof(VertexMeshStatic));
                nri::VertexBufferDesc vbDesc = {};
                vbDesc.buffer = primitive->vertexBuffer->GetHandle();
                vbDesc.offset = 0;
                vbDesc.stride = vertexStride;
                nri.CmdSetVertexBuffers(*cmd, 0, &vbDesc, 1);
                nri.CmdSetIndexBuffer(*cmd, *activeIndexBuffer->GetHandle(), 0, nri::IndexType::UINT32);

                // Push the object ID to the shader via push constants
                const uint32_t rootConstantVal = isSkeletal ? PushConstant_ObjectIndex : baseOffset;
                nri::SetRootConstantsDesc rootConstDesc = {};
                rootConstDesc.rootConstantIndex = 0;
                rootConstDesc.data = &rootConstantVal;
                rootConstDesc.size = sizeof(uint32_t);
                rootConstDesc.offset = 0;
                rootConstDesc.bindPoint = nri::BindPoint::GRAPHICS;
                nri.CmdSetRootConstants(*cmd, rootConstDesc);

                nri::DrawIndexedDesc drawDesc = {};
                drawDesc.indexNum = activeIndexBuffer->GetCount();
                drawDesc.instanceNum = 1;
                nri.CmdDrawIndexed(*cmd, drawDesc);
            }
        }

        if (startedRendering)
            rt->EndRendering(cmd);
    }

    // ---------------------------------------------------------------------------
    // DrawPreviewStaticMesh — delegates to the generic template.
    // Uses the static-mesh shaders and its own pipeline cache pair so it never
    // collides with the skeletal-mesh pipeline cache.
    // ---------------------------------------------------------------------------
    void AssetSceneRenderer::DrawPreviewStaticMesh(nri::CommandBuffer *cmd, ICamera *camera, RenderTarget *rt, FrameContext *frameContext, PreviewFrameUniforms &uniforms)
    {
        DrawPreviewMeshImpl(m_PreviewStaticMesh, cmd, camera, rt, frameContext, uniforms,
            "resources/shaders/mesh_static.vertex.hlsl",
            "resources/shaders/mesh_static.pixel.hlsl",
            EBindingLayout::MESH_STATIC,
            m_StaticGeometryPipelineCache,
            m_StaticTransparentPipelineCache,
            m_StaticWireframePipelineCache);
    }

    // ---------------------------------------------------------------------------
    // DrawPreviewSkeletalMesh — delegates to the generic template.
    // Uses the animated-mesh shaders and its own pipeline cache pair.
    // ---------------------------------------------------------------------------
    void AssetSceneRenderer::DrawPreviewSkeletalMesh(nri::CommandBuffer *cmd, ICamera *camera, RenderTarget *rt, FrameContext *frameContext, PreviewFrameUniforms &uniforms)
    {
        DrawPreviewMeshImpl(m_PreviewSkeletalMesh, cmd, camera, rt, frameContext, uniforms,
            "resources/shaders/mesh_anim.vertex.hlsl",
            "resources/shaders/mesh_anim.pixel.hlsl",
            EBindingLayout::MESH_ANIM,
            m_SkeletalGeometryPipelineCache,
            m_SkeletalTransparentPipelineCache,
            m_SkeletalWireframePipelineCache);
    }

    // ---------------------------------------------------------------------------
    // CompositePass
    // ---------------------------------------------------------------------------
    void AssetSceneRenderer::CompositePass(nri::CommandBuffer *cmd, ICamera *camera, RenderTarget *rt, Ref<Texture> sceneTexture, Ref<Texture> uiTexture, Ref<Texture> gizmoTexture, ConstantBuffer &postProcessBuffer)
    {
        if (!cmd || !rt || !sceneTexture || !uiTexture)
            return;

        m_PostProcessingData.flags.x = 0.0f;
        m_PostProcessingData.flags.y = m_PostProcessing.bloomIntensity;
        m_PostProcessingData.flags.z = m_PostProcessing.enableVignette ? 1.0f : 0.0f;
        m_PostProcessingData.flags.w = m_PostProcessing.enableChromAb ? 1.0f : 0.0f;
        m_PostProcessingData.tonemapMode = static_cast<int>(m_PostProcessing.tonemapMode);
        m_PostProcessingData.vignetteParams = glm::vec4(
            m_PostProcessing.vignetteRadius,
            glm::max(m_PostProcessing.vignetteSoftness, 0.001f),
            m_PostProcessing.vignetteIntensity,
            m_PostProcessing.chromAbAmount
        );

        m_PostProcessingData.chromAbParams = glm::vec4(m_PostProcessing.chromAbRadial, 0.0f, m_PostProcessing.aoIntensity, 0.0f);
        m_PostProcessingData.vignetteColor = glm::vec4(m_PostProcessing.vignetteColor, 1.0f);
        m_PostProcessingData.taaParams = glm::vec4(0.0f);
        m_PostProcessingData.enableDOF = camera && camera->lens.enabledDOF ? 1 : 0;

        if (camera)
        {
            m_PostProcessingData.projectionInv = glm::inverse(camera->GetProjection());
            m_PostProcessingData.focalLength = camera->lens.focalLength;
            m_PostProcessingData.focalDistance = camera->lens.focalDistance;
            m_PostProcessingData.fStop = camera->lens.fStop;
            m_PostProcessingData.focusRange = camera->lens.focusRange;
            m_PostProcessingData.blurAmount = camera->lens.blurAmount;
        }

        postProcessBuffer.SetData(cmd, &m_PostProcessingData, sizeof(m_PostProcessingData));

        Ref<GraphicsPipeline> pipeline;
        const FramebufferKey compKey = MakeFramebufferKey(rt, nri::FillMode::SOLID, nri::CullMode::NONE);
        if (auto it = m_CompositePipelineCache.find(compKey); it != m_CompositePipelineCache.end())
        {
            pipeline = it->second;
        }
        else
        {
            m_CompositeBindingLayout = BindingLayoutDesc{};
            m_CompositeBindingLayout.SetRegisterSpace(0);
            m_CompositeBindingLayout.SetVisibility(nri::StageBits::ALL);
            m_CompositeBindingLayout.AddItem(BindingLayoutItem::TextureSRV(0)); // scene
            m_CompositeBindingLayout.AddItem(BindingLayoutItem::TextureSRV(1)); // ui
            m_CompositeBindingLayout.AddItem(BindingLayoutItem::TextureSRV(2)); // edge
            m_CompositeBindingLayout.AddItem(BindingLayoutItem::TextureSRV(3)); // bloom
            m_CompositeBindingLayout.AddItem(BindingLayoutItem::TextureSRV(4)); // ssao
            m_CompositeBindingLayout.AddItem(BindingLayoutItem::TextureSRV(5)); // depth
            m_CompositeBindingLayout.AddItem(BindingLayoutItem::TextureSRV(6)); // debug
            m_CompositeBindingLayout.AddItem(BindingLayoutItem::TextureSRV(7)); // objectID
            m_CompositeBindingLayout.AddItem(BindingLayoutItem::TextureSRV(8)); // TAA history
            m_CompositeBindingLayout.AddItem(BindingLayoutItem::TextureSRV(9)); // gizmo
            m_CompositeBindingLayout.AddItem(BindingLayoutItem::TextureSRV(10)); // auto exposure (white fallback)
            m_CompositeBindingLayout.AddItem(BindingLayoutItem::TextureSRV(11)); // volumetric fog (fallback)
            m_CompositeBindingLayout.AddItem(BindingLayoutItem::TextureSRV(12)); // volumetric clouds (fallback)
            m_CompositeBindingLayout.AddItem(BindingLayoutItem::VolatileConstantBuffer(0)); // post-process params
            m_CompositeBindingLayout.AddItem(BindingLayoutItem::Sampler(0));

            GraphicsPipelineParams params;
            params.enableBlend        = false;
            params.enableDepthWrite   = false;
            params.enableDepthTest    = false;
            params.enableDepthStencil = false;
            params.fillMode           = nri::FillMode::SOLID;
            params.cullMode           = nri::CullMode::NONE;

            Ref<Shader> vertexShader = Shader::Create("resources/shaders/composite.vertex.hlsl", UMBRA_SHADER_TYPE_VERTEX, false);
            Ref<Shader> pixelShader  = Shader::Create("resources/shaders/composite.pixel.hlsl",  UMBRA_SHADER_TYPE_PIXEL,  false);

            pipeline = GraphicsPipeline::Create("Asset Preview Composite Pipeline");
            pipeline->SetShaders({ vertexShader, pixelShader })
                .AddBindingLayout(m_CompositeBindingLayout)
                .Build(rt, params);

            m_CompositePipelineCache[compKey] = pipeline;
        }

        Ref<Texture> safeGizmo = gizmoTexture ? gizmoTexture : Renderer::GetBlackTexture();
        if (gizmoTexture && gizmoTexture->GetHandle() && gizmoTexture->GetCurrentLayout() != nri::Layout::SHADER_RESOURCE)
        {
            nri::TextureBarrierDesc b = {};
            b.texture = gizmoTexture->GetHandle();
            b.before = { gizmoTexture->GetCurrentAccess(), gizmoTexture->GetCurrentLayout(), gizmoTexture->GetCurrentStages() };
            b.after = { nri::AccessBits::SHADER_RESOURCE, nri::Layout::SHADER_RESOURCE, nri::StageBits::ALL };
            b.mipOffset = 0;
            b.mipNum = nri::REMAINING;
            b.layerOffset = 0;
            b.layerNum = nri::REMAINING;
            b.planes = nri::PlaneBits::ALL;
            nri::BarrierDesc bd = {};
            bd.textures = &b;
            bd.textureNum = 1;
            DeviceManager::GetInstance()->GetCoreInterface().CmdBarrier(*cmd, bd);
            gizmoTexture->SetCurrentState(b.after.layout, b.after.access, b.after.stages);
        }

        // Cache composite descriptor set per-AssetSceneRenderer using strong Ref<Texture> handles
        // instead of the global BindingCache so resized/freed SRV pointers never alias stale descriptors.
        nri::Descriptor *postProcDesc = postProcessBuffer.GetDescriptor();
        const bool needNewBindingSet = !m_CachedCompositeBindingSet
            || m_CachedCompSceneTex != sceneTexture
            || m_CachedCompUITex != uiTexture
            || m_CachedCompGizmoTex != safeGizmo
            || m_CachedCompPostProcessDesc != postProcDesc;
        if (needNewBindingSet)
        {
            if (m_CachedCompositeBindingSet)
            {
                m_RetiredCompositeBindingSets[m_RetiredCompositeSlot] = std::move(m_CachedCompositeBindingSet);
                m_RetiredCompositeSlot = (m_RetiredCompositeSlot + 1u) % static_cast<uint32_t>(m_RetiredCompositeBindingSets.size());
            }

            BindingSetDesc bindingSetDesc;
            bindingSetDesc.AddItem(BindingSetItem::TextureSRV(0, sceneTexture->GetShaderResourceView()));
            bindingSetDesc.AddItem(BindingSetItem::TextureSRV(1, uiTexture->GetShaderResourceView()));
            bindingSetDesc.AddItem(BindingSetItem::TextureSRV(2, Renderer::GetBlackTexture()->GetShaderResourceView()));
            bindingSetDesc.AddItem(BindingSetItem::TextureSRV(3, Renderer::GetBlackTexture()->GetShaderResourceView()));
            bindingSetDesc.AddItem(BindingSetItem::TextureSRV(4, Renderer::GetWhiteTexture()->GetShaderResourceView()));
            bindingSetDesc.AddItem(BindingSetItem::TextureSRV(5, Renderer::GetBlackTexture()->GetShaderResourceView()));
            bindingSetDesc.AddItem(BindingSetItem::TextureSRV(6, Renderer::GetBlackTexture()->GetShaderResourceView()));
            bindingSetDesc.AddItem(BindingSetItem::TextureSRV(7, Renderer::GetBlackUIntTexture()->GetShaderResourceView()));
            bindingSetDesc.AddItem(BindingSetItem::TextureSRV(8, Renderer::GetBlackTexture()->GetShaderResourceView()));
            bindingSetDesc.AddItem(BindingSetItem::TextureSRV(9, safeGizmo->GetShaderResourceView()));
            bindingSetDesc.AddItem(BindingSetItem::TextureSRV(10, Renderer::GetWhiteTexture()->GetShaderResourceView()));
            bindingSetDesc.AddItem(BindingSetItem::TextureSRV(11, VolumetricFogSystem::GetFallbackVolumeTexture()->GetShaderResourceView()));
            bindingSetDesc.AddItem(BindingSetItem::TextureSRV(12, VolumetricClouds::GetFallbackTexture()->GetShaderResourceView()));
            bindingSetDesc.AddItem(BindingSetItem::ConstantBuffer(0, postProcDesc));
            bindingSetDesc.AddItem(BindingSetItem::Sampler(0, m_CompositeSampler));

            m_CachedCompositeBindingSet = BindingSet::Create(bindingSetDesc, pipeline->GetPipelineLayout(), 0, "AssetPreview Composite");
            m_CachedCompSceneTex = sceneTexture;
            m_CachedCompUITex = uiTexture;
            m_CachedCompGizmoTex = safeGizmo;
            m_CachedCompPostProcessDesc = postProcDesc;
        }

        Ref<BindingSet> bindingSet = m_CachedCompositeBindingSet;
        if (!bindingSet || !pipeline || !pipeline->GetHandle())
            return;

        const bool startedRendering = !rt->IsRendering();
        if (startedRendering)
        {
            rt->SetClearColorAttachmentFloat(glm::vec4(0.0f, 0.0f, 0.0f, 1.0f), 0);
            rt->BeginRendering(cmd, true, false);
        }

        const auto &nri = DeviceManager::GetInstance()->GetCoreInterface();
        nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::GRAPHICS, *pipeline->GetPipelineLayout());
        nri.CmdSetPipeline(*cmd, *pipeline->GetHandle());

        nri::SetDescriptorSetDesc setDesc = {};
        setDesc.setIndex = 0;
        setDesc.descriptorSet = bindingSet->GetHandle();
        setDesc.bindPoint = nri::BindPoint::GRAPHICS;
        nri.CmdSetDescriptorSet(*cmd, setDesc);

        nri::VertexBufferDesc vbDesc = {};
        vbDesc.buffer = m_CompositeVertexBuffer->GetHandle();
        vbDesc.offset = 0;
        vbDesc.stride = sizeof(VertexScreen);
        nri.CmdSetVertexBuffers(*cmd, 0, &vbDesc, 1);

        nri::DrawDesc drawDesc = {};
        drawDesc.vertexNum = 6;
        drawDesc.instanceNum = 1;
        nri.CmdDraw(*cmd, drawDesc);

        if (startedRendering)
            rt->EndRendering(cmd);
    }

    namespace
    {
        template<typename MeshT>
        void AccumulatePreviewMeshAABB(const Ref<MeshT> &mesh, const glm::mat4 &rootTransform, glm::vec3 &outMin, glm::vec3 &outMax, bool &outValid)
        {
            if (!mesh)
                return;

            auto expandPoint = [&](const glm::vec3 &p)
            {
                if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z))
                    return;
                outMin = glm::min(outMin, p);
                outMax = glm::max(outMax, p);
                outValid = true;
            };

            auto expandBox = [&](const AABB &local, const glm::mat4 &world)
            {
                for (int c = 0; c < 8; ++c)
                {
                    const glm::vec3 corner(
                        (c & 1) ? local.max.x : local.min.x,
                        (c & 2) ? local.max.y : local.min.y,
                        (c & 4) ? local.max.z : local.min.z);
                    expandPoint(glm::vec3(world * glm::vec4(corner, 1.0f)));
                }
            };

            bool anySubmesh = false;
            for (const auto &mi : mesh->GetMeshInstances())
            {
                if (!mi)
                    continue;
                const glm::mat4 world = rootTransform * mi->global;
                if (mi->GetPrimitive() && !mi->GetPrimitive()->vertices.empty())
                {
                    for (const auto &v : mi->GetPrimitive()->vertices)
                        expandPoint(glm::vec3(world * glm::vec4(v.position, 1.0f)));
                    anySubmesh = true;
                }
                else
                {
                    const glm::vec3 sz = mi->localAABB.GetSize();
                    if (mi->localAABB.min.x <= mi->localAABB.max.x && std::isfinite(sz.x) && glm::length(sz) > 1e-6f)
                    {
                        expandBox(mi->localAABB, world);
                        anySubmesh = true;
                    }
                }
            }

            if (!anySubmesh)
            {
                const AABB &local = (glm::length(mesh->localAABB.GetSize()) > 1e-6f)
                    ? mesh->localAABB
                    : mesh->CalculateLocalAABB();
                const glm::vec3 sz = local.GetSize();
                if (local.min.x <= local.max.x && std::isfinite(sz.x) && glm::length(sz) > 1e-6f)
                    expandBox(local, rootTransform);
            }
        }
    }

    bool AssetSceneRenderer::ComputePreviewAABB(AABB &outAABB) const
    {
        glm::vec3 mn(std::numeric_limits<float>::max());
        glm::vec3 mx(std::numeric_limits<float>::lowest());
        bool valid = false;

        if (m_PreviewStaticMesh)
            AccumulatePreviewMeshAABB(m_PreviewStaticMesh, glm::mat4(1.0f), mn, mx, valid);
        if (m_PreviewSkeletalMesh)
            AccumulatePreviewMeshAABB(m_PreviewSkeletalMesh, glm::mat4(1.0f), mn, mx, valid);
        for (const auto &item : m_PreviewPrefabMeshes)
        {
            if (item.staticMesh)
                AccumulatePreviewMeshAABB(item.staticMesh, item.worldTransform, mn, mx, valid);
            if (item.skeletalMesh)
                AccumulatePreviewMeshAABB(item.skeletalMesh, item.worldTransform, mn, mx, valid);
        }

        if (!valid)
            return false;

        outAABB = AABB::FromMinMax(mn, mx);
        return true;
    }

    AssetSceneRenderer::PreviewBoundsInfo AssetSceneRenderer::ComputePreviewBounds(float fovDeg) const
    {
        PreviewBoundsInfo info;
        AABB aabb;
        if (!ComputePreviewAABB(aabb))
            return info;

        info.valid = true;
        info.aabb = aabb;
        info.center = aabb.GetCenter();
        info.size = glm::max(aabb.GetSize(), glm::vec3(1e-4f));
        info.radius = glm::max(glm::length(info.size) * 0.5f, 1e-4f);
        info.minDistance = glm::max(info.radius * 0.08f, 0.002f);
        info.maxDistance = glm::max(info.radius * 25.0f, 10.0f);
        const float halfTan = glm::max(std::tan(glm::radians(glm::clamp(fovDeg, 10.0f, 120.0f)) * 0.5f), 0.1f);
        info.defaultDistance = glm::clamp((info.radius / halfTan) * 1.35f, info.minDistance * 2.0f, info.maxDistance);
        info.nearPlane = glm::clamp(info.minDistance * 0.15f, 0.0005f, 0.1f);
        info.farPlane = glm::max(info.maxDistance * 4.0f, 500.0f);
        return info;
    }
}
