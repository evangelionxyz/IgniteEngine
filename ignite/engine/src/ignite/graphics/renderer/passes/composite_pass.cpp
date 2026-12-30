// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"
#include "scene_renderer_internal.hpp"

namespace ignite
{
    void SceneRenderer::CompositePass(nri::CommandBuffer *cmd, ICamera *camera, FrameContext *frameContext,
        Ref<CameraRenderTarget> target, const CameraLens &lens, const PostProcessing &postProcessing,
        Ref<Texture> edgeTexture, Ref<Texture> bloomTexture, Ref<Texture> ssaoTexture, Ref<Texture> gizmoTexture, bool msaaResolved,
        RenderTarget *targetFramebuffer, bool enableOutline, bool hasUI, bool hasDebug, Ref<Texture> sceneColorOverride, Ref<Texture> autoExposureTexture,
        Ref<Texture> volumetricFogTexture, Ref<Texture> volumetricCloudTexture)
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
            const bool bypassPost = (m_PostProcessingData.tonemapMode < 0);
            if (bypassPost)
            {
                m_PostProcessingData.flags.x = 0.0f;
                m_PostProcessingData.flags.z = 0.0f;
                m_PostProcessingData.flags.w = 0.0f;
            }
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
            const bool enableTAA = postProcessing.sampleMethod == SampleMethod::TAA && target->taaHistoryValid;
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
                m_PostProcessingData.exposure = m_WorldEnvironment->exposure * postProcessing.colorGrading.exposure;
                m_PostProcessingData.gamma = postProcessing.colorGrading.gamma;

                m_PostProcessingData.fogColor = m_WorldEnvironment->fogColor;
                m_PostProcessingData.fogDensity = m_WorldEnvironment->fogDensity;
                m_PostProcessingData.fogStart = m_WorldEnvironment->fogStart;
                m_PostProcessingData.fogEnd = m_WorldEnvironment->fogEnd;

                const bool hasVFog = m_WorldEnvironment->volumetricFog.enabled && volumetricFogTexture != nullptr;
                m_PostProcessingData.volumetricFogParams = glm::vec4(
                    hasVFog ? 1.0f : 0.0f,
                    std::max(10.0f, m_WorldEnvironment->volumetricFog.maxDistance),
                    std::max(0.05f, camera ? camera->nearPlane : 0.1f),
                    m_WorldEnvironment->volumetricFog.lightShaftIntensity);

                const bool hasVClouds = m_WorldEnvironment->volumetricClouds.enabled && volumetricCloudTexture != nullptr;
                const float bottomAlt = std::max(10.0f, m_WorldEnvironment->volumetricClouds.cloudBottomAltitude);
                const float topAlt = std::max(bottomAlt + 40.0f, m_WorldEnvironment->volumetricClouds.cloudTopAltitude);
                m_PostProcessingData.volumetricCloudParams = glm::vec4(
                    hasVClouds ? 1.0f : 0.0f,
                    bottomAlt,
                    topAlt,
                    camera ? camera->position.y : 0.0f);
                const glm::mat4 viewInv = glm::inverse(camera->GetView());
                m_PostProcessingData.volumetricCloudViewUp = glm::vec4(viewInv[0][1], viewInv[1][1], viewInv[2][1], 0.0f);
            }
            else
            {
                m_PostProcessingData.exposure = postProcessing.colorGrading.exposure;
                m_PostProcessingData.gamma = postProcessing.colorGrading.gamma;
                m_PostProcessingData.fogDensity = 0.0f;
                m_PostProcessingData.volumetricFogParams = glm::vec4(0.0f);
                m_PostProcessingData.volumetricCloudParams = glm::vec4(0.0f);
                m_PostProcessingData.volumetricCloudViewUp = glm::vec4(0.0f, 1.0f, 0.0f, 0.0f);
            }

            if (postProcessing.autoExposure.enabled && !autoExposureTexture)
            {
                const float evBias = std::pow(2.0f, postProcessing.autoExposure.exposureCompensation);
                m_PostProcessingData.exposure *= evBias;
            }

            if (bypassPost)
            {
                m_PostProcessingData.fogDensity = 0.0f;
                m_PostProcessingData.volumetricFogParams = glm::vec4(0.0f);
                m_PostProcessingData.volumetricCloudParams = glm::vec4(0.0f);
                m_PostProcessingData.colorGradingGain.w = 0.0f;
                m_PostProcessingData.enableDOF = 0;
            }
            const auto &cg = postProcessing.colorGrading;
            m_PostProcessingData.colorGradingParams0 = glm::vec4(cg.temperature, cg.tint, cg.contrast, cg.saturation);
            m_PostProcessingData.colorGradingLift = glm::vec4(cg.lift, cg.vibrance);
            m_PostProcessingData.colorGradingGamma = glm::vec4(cg.gammaColor, cg.lutIntensity);
            m_PostProcessingData.colorGradingGain = glm::vec4(cg.gain, (!bypassPost && cg.enabled) ? 1.0f : 0.0f);

            // Pack active overlay presence bits into padding_fog (bit3=mask enabled, bit0=UI, bit1=Debug, bit2=Gizmo)
            // so composite.pixel.hlsl skips full-screen texture fetches for inactive overlay passes.
            const bool hasGizmo = (gizmoTexture != nullptr);
            uint32_t overlayMask = 8u;
            if (hasUI) overlayMask |= 1u;
            if (hasDebug) overlayMask |= 2u;
            if (hasGizmo) overlayMask |= 4u;
            m_PostProcessingData.padding_fog = static_cast<float>(overlayMask);
        }

        const uint32_t cbSlot = target->compositePostProcessSlot;
        target->compositePostProcessSlot = (target->compositePostProcessSlot + 1u) % static_cast<uint32_t>(target->compositePostProcessBuffers.size());
        if (!target->compositePostProcessBuffers[cbSlot])
        {
            target->compositePostProcessBuffers[cbSlot] = ConstantBuffer::Create(sizeof(CompositePostProcess_GPUData), true, 1, "Composite PostProcess Buffer");
        }
        ConstantBuffer &postProcessCB = target->compositePostProcessBuffers[cbSlot]
            ? *target->compositePostProcessBuffers[cbSlot]
            : m_CompositePostProcessBuffer;
        postProcessCB.SetData(&m_PostProcessingData, sizeof(m_PostProcessingData));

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
            edgeTexture, bloomTexture, ssaoTexture, taaHistoryTexture, gizmoTexture, postProcessCB, m_CompositeSampler, msaaResolved, sceneColorOverride, autoExposureTexture,
            volumetricFogTexture, volumetricCloudTexture);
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

        std::array<nri::TextureBarrierDesc, 12> batchedBarriers{};
        std::array<Ref<Texture>, 12> batchedTextures{};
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
        Ref<Texture> compositeColor = sceneColorOverride
            ? sceneColorOverride
            : (hasResolved ? (target->sceneResolvedRT ? target->sceneResolvedRT->GetColorAttachment(0) : nullptr) : (target->sceneRT ? target->sceneRT->GetColorAttachment(0) : nullptr));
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
        queueTransitionToSRV(volumetricCloudTexture);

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
        layoutDesc.AddItem(BindingLayoutItem::TextureSRV(10)); // auto exposure (1x1 R32F or white)
        layoutDesc.AddItem(BindingLayoutItem::TextureSRV(11)); // volumetric fog 3D LUT
        layoutDesc.AddItem(BindingLayoutItem::TextureSRV(12)); // volumetric clouds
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

    Ref<GraphicsPipeline> SceneRenderer::GetKawasePSO(RenderTarget *framebuffer, bool isUpsample)
    {
        auto &cache = isUpsample ? m_KawaseUpPSOCache : m_KawaseDownPSOCache;
        auto key = MakeFramebufferKey(framebuffer, nri::FillMode::SOLID, nri::CullMode::NONE);
        auto it = cache.find(key);
        if (it != cache.end())
            return it->second;

        BindingLayoutDesc layoutDesc = {};
        layoutDesc.SetVisibility(nri::StageBits::ALL);
        layoutDesc.AddItem(BindingLayoutItem::TextureSRV(0));
        layoutDesc.AddItem(BindingLayoutItem::Sampler(0));
        layoutDesc.AddItem(BindingLayoutItem::VolatileConstantBuffer(0));

        GraphicsPipelineParams params;
        params.enableBlend = false;
        params.enableDepthWrite = false;
        params.enableDepthTest = false;
        params.enableDepthStencil = false;
        params.fillMode = nri::FillMode::SOLID;
        params.cullMode = nri::CullMode::NONE;

        Ref<Shader> vertexShader = Shader::Create("resources/shaders/fxaa.vertex.hlsl", UMBRA_SHADER_TYPE_VERTEX, false);
        Ref<Shader> pixelShader = Shader::Create(
            isUpsample ? "resources/shaders/kawase_upsample.pixel.hlsl" : "resources/shaders/kawase_downsample.pixel.hlsl",
            UMBRA_SHADER_TYPE_PIXEL, false);

        Ref<GraphicsPipeline> gp = GraphicsPipeline::Create(isUpsample ? "KawaseUpsamplePass" : "KawaseDownsamplePass");
        gp->SetShaders({ vertexShader, pixelShader })
            .AddBindingLayout(layoutDesc)
            .Build(framebuffer, params);

        cache.emplace(key, gp);
        return gp;
    }

    void SceneRenderer::KawaseBlurPass(nri::CommandBuffer *cmd, RenderTarget *framebuffer, Ref<Texture> inputTexture, bool isUpsample, float offsetScale)
    {
        IGN_PROFILE_FUNCTION();
        if (!cmd || !framebuffer || !inputTexture || !inputTexture->GetHandle())
            return;

        if (inputTexture->GetCurrentLayout() != nri::Layout::UNDEFINED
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

        const uint32_t slot = m_KawaseBufferSlot;
        m_KawaseBufferSlot = (m_KawaseBufferSlot + 1u) % static_cast<uint32_t>(m_KawaseBuffers.size());
        if (!m_KawaseBuffers[slot])
            m_KawaseBuffers[slot] = ConstantBuffer::Create(sizeof(glm::vec4), true, 1, "Kawase Blur Buffer");

        const glm::vec4 paramsData(
            1.0f / static_cast<float>(std::max<uint32_t>(static_cast<uint32_t>(inputTexture->GetWidth()), 1u)),
            1.0f / static_cast<float>(std::max<uint32_t>(static_cast<uint32_t>(inputTexture->GetHeight()), 1u)),
            offsetScale,
            0.0f);
        m_KawaseBuffers[slot]->SetData(&paramsData, sizeof(paramsData));

        Ref<GraphicsPipeline> pso = GetKawasePSO(framebuffer, isUpsample);
        if (!pso || !pso->GetHandle())
            return;

        BindingSetDesc desc = BindingSetDesc()
            .AddItem(BindingSetItem::TextureSRV(0, inputTexture->GetShaderResourceView()))
            .AddItem(BindingSetItem::Sampler(0, m_CompositeSampler))
            .AddItem(BindingSetItem::ConstantBuffer(0, m_KawaseBuffers[slot]->GetDescriptor()));

        Ref<BindingSet> bindingSet = BindingSet::Create("Kawase Binding Set", BindingSet::AllocateAndUpdate(pso->GetPipelineLayout(), 0, desc));
        if (!bindingSet || !bindingSet->GetHandle())
            return;

        const bool startedRendering = !framebuffer->IsRendering();
        if (startedRendering)
            framebuffer->BeginRendering(cmd, false, false, true);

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
            Ref<Texture> bloomTexture, Ref<Texture> ssaoTexture, Ref<Texture> taaHistoryTexture, Ref<Texture> gizmoTexture, const ConstantBuffer &postProcessBuffer, nri::Descriptor *sampler, bool useResolvedScene, Ref<Texture> sceneColorOverride, Ref<Texture> autoExposureTexture,
            Ref<Texture> volumetricFogTexture, Ref<Texture> volumetricCloudTexture)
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
        Ref<Texture> autoExp = isTextureReady(autoExposureTexture) ? autoExposureTexture : Renderer::GetWhiteTexture();
        Ref<Texture> vFog = isTextureReady(volumetricFogTexture) ? volumetricFogTexture : VolumetricFogSystem::GetFallbackVolumeTexture();
        Ref<Texture> vCloud = isTextureReady(volumetricCloudTexture) ? volumetricCloudTexture : VolumetricClouds::GetFallbackTexture();
        Ref<Texture> rawDebug = target->debugRT ? target->debugRT->GetColorAttachment(0) : nullptr;
        Ref<Texture> debug = isTextureReady(rawDebug) ? rawDebug : Renderer::GetBlackTexture();
        Ref<Texture> rawWidget = target->widgetRT ? target->widgetRT->GetColorAttachment(0) : nullptr;
        Ref<Texture> widget = isTextureReady(rawWidget) ? rawWidget : Renderer::GetBlackTexture();
        if (rawWidget)
        {
            static bool s_LoggedWidgetComposite = false;
            if (!s_LoggedWidgetComposite)
            {
                LOG_INFO("[CompositePass] widgetRT ready={}, layout={}, size={}x{}, usingFallback={}",
                    isTextureReady(rawWidget), static_cast<int>(rawWidget->GetCurrentLayout()),
                    rawWidget->GetWidth(), rawWidget->GetHeight(), !isTextureReady(rawWidget));
                s_LoggedWidgetComposite = true;
            }
        }

        // When MSAA is active use the resolved single-sample textures for the composite pass
        const bool hasResolved = useResolvedScene && target->sceneResolvedRT;
        Ref<Texture> rawDepth = (target->sceneRT && !hasResolved) ? target->sceneRT->GetDepthAttachment() : nullptr;
        Ref<Texture> depth = isTextureReady(rawDepth) ? rawDepth : Renderer::GetBlackTexture();
        Ref<Texture> rawSceneColor = sceneColorOverride
            ? sceneColorOverride
            : (hasResolved
                ? target->sceneResolvedRT->GetColorAttachment(0)
                : (target->sceneRT ? target->sceneRT->GetColorAttachment(0) : nullptr));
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
            autoExp->GetShaderResourceView(),
            vFog->GetShaderResourceView(),
            vCloud->GetShaderResourceView(),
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
        bindingSetDesc.AddItem(BindingSetItem::TextureSRV(10, autoExp->GetShaderResourceView()));
        bindingSetDesc.AddItem(BindingSetItem::TextureSRV(11, vFog->GetShaderResourceView()));
        bindingSetDesc.AddItem(BindingSetItem::TextureSRV(12, vCloud->GetShaderResourceView()));
        bindingSetDesc.AddItem(BindingSetItem::ConstantBuffer(0, postProcessBuffer.GetDescriptor()));
        bindingSetDesc.AddItem(BindingSetItem::Sampler(0, sampler));

        Ref<BindingSet> bindingSet = BindingSet::Create("Composite Binding Set", BindingSet::AllocateAndUpdate(pipelineLayout, 0, bindingSetDesc));
        LOG_ASSERT(bindingSet && bindingSet->GetHandle(), "[Composite] Failed to create Composite Binding Set");

        m_CompositeBindingSetCache.emplace(key, bindingSet);
        if (m_CompositeBindingSetCache.size() == 65)
        {
            LOG_WARN("[Composite] BindingSet cache grew unexpectedly to {}", m_CompositeBindingSetCache.size());
        }

        return bindingSet;
    }

    Ref<GraphicsPipeline> SceneRenderer::GetOverlayCompositePSO(RenderTarget *framebuffer)
    {
        auto key = MakeFramebufferKey(framebuffer, nri::FillMode::SOLID, nri::CullMode::NONE);
        auto it = m_OverlayCompositePSOCache.find(key);
        if (it != m_OverlayCompositePSOCache.end())
            return it->second;

        BindingLayoutDesc layoutDesc = {};
        layoutDesc.SetRegisterSpace(0);
        layoutDesc.SetVisibility(nri::StageBits::ALL);
        layoutDesc.AddItem(BindingLayoutItem::TextureSRV(0)); // baseTexture (FXAA'd LDR scene)
        layoutDesc.AddItem(BindingLayoutItem::TextureSRV(1)); // uiTexture (widgetRT)
        layoutDesc.AddItem(BindingLayoutItem::TextureSRV(2)); // edgeDetection (selection outline)
        layoutDesc.AddItem(BindingLayoutItem::TextureSRV(3)); // debugTexture (debugRT)
        layoutDesc.AddItem(BindingLayoutItem::TextureSRV(4)); // gizmoTexture (gizmoRT)
        layoutDesc.AddItem(BindingLayoutItem::VolatileConstantBuffer(0)); // OverlayCompositeParams
        layoutDesc.AddItem(BindingLayoutItem::Sampler(0)); // linearSampler

        GraphicsPipelineParams params;
        params.enableBlend = false;
        params.enableDepthWrite = false;
        params.enableDepthTest = false;
        params.enableDepthStencil = false;
        params.fillMode = nri::FillMode::SOLID;
        params.cullMode = nri::CullMode::NONE;

        Ref<Shader> vertexShader = Shader::Create("resources/shaders/composite.vertex.hlsl", UMBRA_SHADER_TYPE_VERTEX, false);
        Ref<Shader> pixelShader = Shader::Create("resources/shaders/overlay_composite.pixel.hlsl", UMBRA_SHADER_TYPE_PIXEL, false);

        Ref<GraphicsPipeline> gp = GraphicsPipeline::Create("Overlay Composite Pipeline");
        gp->SetShaders({ vertexShader, pixelShader })
            .AddBindingLayout(layoutDesc)
            .Build(framebuffer, params);

        m_OverlayCompositePSOCache.emplace(key, gp);
        return gp;
    }

    void SceneRenderer::OverlayCompositePass(
        nri::CommandBuffer *cmd,
        Ref<CameraRenderTarget> target,
        RenderTarget *targetFramebuffer,
        Ref<Texture> baseTexture,
        Ref<Texture> uiTexture,
        Ref<Texture> edgeTexture,
        Ref<Texture> debugTexture,
        Ref<Texture> gizmoTexture,
        bool hasDebug,
        bool hasUI,
        bool enableOutline,
        bool hasGizmo)
    {
        IGN_PROFILE_FUNCTION();

        if (!cmd || !target || !targetFramebuffer || !baseTexture)
            return;

        Ref<GraphicsPipeline> pso = GetOverlayCompositePSO(targetFramebuffer);
        if (!pso || !pso->GetHandle())
            return;

        auto isTextureReady = [](const Ref<Texture> &tex) -> bool
        {
            return tex && tex->GetHandle() && tex->GetShaderResourceView() && tex->GetCurrentLayout() != nri::Layout::UNDEFINED;
        };

        std::array<nri::TextureBarrierDesc, 5> barriers{};
        std::array<Ref<Texture>, 5> barrierTexs{};
        uint32_t barrierCount = 0;
        auto queueToSRV = [&](Ref<Texture> tex)
        {
            if (tex && tex->GetHandle()
                && tex->GetCurrentLayout() != nri::Layout::UNDEFINED
                && tex->GetCurrentLayout() != nri::Layout::SHADER_RESOURCE
                && barrierCount < barriers.size())
            {
                for (uint32_t i = 0; i < barrierCount; ++i)
                {
                    if (barriers[i].texture == tex->GetHandle())
                        return;
                }
                nri::TextureBarrierDesc &b = barriers[barrierCount];
                b = {};
                b.texture = tex->GetHandle();
                b.before = { tex->GetCurrentAccess(), tex->GetCurrentLayout(), tex->GetCurrentStages() };
                b.after = { nri::AccessBits::SHADER_RESOURCE, nri::Layout::SHADER_RESOURCE, nri::StageBits::FRAGMENT_SHADER };
                b.mipOffset = 0;
                b.mipNum = nri::REMAINING;
                b.layerOffset = 0;
                b.layerNum = nri::REMAINING;
                b.planes = nri::PlaneBits::ALL;
                barrierTexs[barrierCount] = std::move(tex);
                ++barrierCount;
            }
        };

        queueToSRV(baseTexture);
        queueToSRV(uiTexture);
        queueToSRV(edgeTexture);
        queueToSRV(debugTexture);
        queueToSRV(gizmoTexture);

        if (barrierCount > 0)
        {
            nri::BarrierDesc bd = {};
            bd.textures = barriers.data();
            bd.textureNum = barrierCount;
            DeviceManager::GetInstance()->GetCoreInterface().CmdBarrier(*cmd, bd);
            for (uint32_t i = 0; i < barrierCount; ++i)
            {
                barrierTexs[i]->SetCurrentState(barriers[i].after.layout, barriers[i].after.access, barriers[i].after.stages);
            }
        }

        const uint32_t cbSlot = target->overlayCompositeSlot;
        target->overlayCompositeSlot = (target->overlayCompositeSlot + 1u) % static_cast<uint32_t>(target->overlayCompositeBuffers.size());
        if (!target->overlayCompositeBuffers[cbSlot])
        {
            target->overlayCompositeBuffers[cbSlot] = ConstantBuffer::Create(sizeof(glm::vec4), true, 1, "Overlay Composite Params");
        }
        ConstantBuffer &paramsCB = *target->overlayCompositeBuffers[cbSlot];
        const glm::vec4 flags(
            (hasDebug && isTextureReady(debugTexture)) ? 1.0f : 0.0f,
            (hasUI && isTextureReady(uiTexture)) ? 1.0f : 0.0f,
            (enableOutline && isTextureReady(edgeTexture)) ? 1.0f : 0.0f,
            (hasGizmo && isTextureReady(gizmoTexture)) ? 1.0f : 0.0f);
        paramsCB.SetData(&flags, sizeof(flags));

        Ref<Texture> base = isTextureReady(baseTexture) ? baseTexture : Renderer::GetBlackTexture();
        Ref<Texture> ui = isTextureReady(uiTexture) ? uiTexture : Renderer::GetBlackTexture();
        Ref<Texture> edge = isTextureReady(edgeTexture) ? edgeTexture : Renderer::GetBlackTexture();
        Ref<Texture> dbg = isTextureReady(debugTexture) ? debugTexture : Renderer::GetBlackTexture();
        Ref<Texture> gz = isTextureReady(gizmoTexture) ? gizmoTexture : Renderer::GetBlackTexture();

        nri::PipelineLayout *layout = pso->GetPipelineLayout();
        OverlayCompositeBindingKey key{
            layout,
            base->GetShaderResourceView(),
            ui->GetShaderResourceView(),
            edge->GetShaderResourceView(),
            dbg->GetShaderResourceView(),
            gz->GetShaderResourceView(),
            paramsCB.GetDescriptor(),
            m_CompositeSampler
        };

        Ref<BindingSet> bindingSet;
        if (auto it = m_OverlayCompositeBindingSetCache.find(key); it != m_OverlayCompositeBindingSetCache.end())
        {
            bindingSet = it->second;
        }
        else
        {
            BindingSetDesc desc;
            desc.AddItem(BindingSetItem::TextureSRV(0, base->GetShaderResourceView()));
            desc.AddItem(BindingSetItem::TextureSRV(1, ui->GetShaderResourceView()));
            desc.AddItem(BindingSetItem::TextureSRV(2, edge->GetShaderResourceView()));
            desc.AddItem(BindingSetItem::TextureSRV(3, dbg->GetShaderResourceView()));
            desc.AddItem(BindingSetItem::TextureSRV(4, gz->GetShaderResourceView()));
            desc.AddItem(BindingSetItem::ConstantBuffer(0, paramsCB.GetDescriptor()));
            desc.AddItem(BindingSetItem::Sampler(0, m_CompositeSampler));

            bindingSet = BindingSet::Create("Overlay Composite Binding Set", BindingSet::AllocateAndUpdate(layout, 0, desc));
            LOG_ASSERT(bindingSet && bindingSet->GetHandle(), "[OverlayComposite] Failed to create Binding Set");
            m_OverlayCompositeBindingSetCache.emplace(key, bindingSet);
        }

        if (!bindingSet || !bindingSet->GetHandle())
            return;

        const bool startedRendering = !targetFramebuffer->IsRendering();
        if (startedRendering)
            targetFramebuffer->BeginRendering(cmd, false, false, true);

        const auto &nri = DeviceManager::GetInstance()->GetCoreInterface();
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

        if (startedRendering)
            targetFramebuffer->EndRendering(cmd);
    }


}
