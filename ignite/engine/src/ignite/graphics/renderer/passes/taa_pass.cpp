// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"
#include "scene_renderer_internal.hpp"

namespace ignite
{
    Ref<GraphicsPipeline> SceneRenderer::GetTAAResolvePSO(RenderTarget *framebuffer)
    {
        if (!framebuffer)
            return nullptr;

        const FramebufferKey key = MakeFramebufferKey(framebuffer, nri::FillMode::SOLID, nri::CullMode::NONE);
        if (auto it = m_TAAResolvePSOCache.find(key); it != m_TAAResolvePSOCache.end())
        {
            return it->second;
        }

        GraphicsPipelineParams params;
        params.enableBlend = false;
        params.enableDepthTest = false;
        params.enableDepthWrite = false;
        params.enableDepthStencil = false;
        params.fillMode = nri::FillMode::SOLID;
        params.cullMode = nri::CullMode::NONE;

        Ref<Shader> vs = Shader::Create("resources/shaders/composite.vertex.hlsl", UMBRA_SHADER_TYPE_VERTEX, false);
        Ref<Shader> ps = Shader::Create("resources/shaders/taa_resolve.pixel.hlsl", UMBRA_SHADER_TYPE_PIXEL, false);

        BindingLayoutDesc layoutDesc;
        layoutDesc.AddItem(BindingLayoutItem::TextureSRV(0));
        layoutDesc.AddItem(BindingLayoutItem::TextureSRV(1));
        layoutDesc.AddItem(BindingLayoutItem::TextureSRV(2));
        layoutDesc.AddItem(BindingLayoutItem::ConstantBuffer(0));
        layoutDesc.AddItem(BindingLayoutItem::Sampler(0));

        Ref<GraphicsPipeline> pso = GraphicsPipeline::Create("TAA Resolve Pipeline");
        pso->SetShaders({ vs, ps })
            .AddBindingLayout(layoutDesc)
            .Build(framebuffer, params);

        m_TAAResolvePSOCache.emplace(key, pso);
        return pso;
    }

    void SceneRenderer::TAAResolvePass(
        nri::CommandBuffer *cmd,
        Ref<CameraRenderTarget> target,
        RenderTarget *destHistoryRT,
        Ref<Texture> sceneColorTex,
        Ref<Texture> depthTex,
        Ref<Texture> prevHistoryTex,
        float blendFactor,
        bool historyValid)
    {
        IGN_PROFILE_FUNCTION();

        if (!cmd || !target || !destHistoryRT)
            return;

        Ref<GraphicsPipeline> pso = GetTAAResolvePSO(destHistoryRT);
        if (!pso || !pso->GetHandle())
            return;

        auto isTextureReady = [](const Ref<Texture> &tex) -> bool
        {
            return tex && tex->GetHandle() && tex->GetShaderResourceView() && tex->GetCurrentLayout() != nri::Layout::UNDEFINED;
        };

        Ref<Texture> safeColor = isTextureReady(sceneColorTex) ? sceneColorTex : Renderer::GetBlackTexture();
        Ref<Texture> safeDepth = isTextureReady(depthTex) ? depthTex : Renderer::GetBlackTexture();
        Ref<Texture> safePrevHistory = (historyValid && isTextureReady(prevHistoryTex)) ? prevHistoryTex : Renderer::GetBlackTexture();

        TAAResolve_GPUData gpuData{};
        gpuData.taaParams = glm::vec4(
            1.0f,
            glm::clamp(blendFactor, 0.01f, 1.0f),
            (historyValid && isTextureReady(prevHistoryTex)) ? 1.0f : 0.0f,
            0.0f);
        gpuData.taaJitter = glm::vec4(target->taaCurrJitterUV, target->taaPrevJitterUV);
        gpuData.taaReprojection = target->taaHistoryValid
            ? (target->taaPrevUnjitteredViewProj * glm::inverse(target->currUnjitteredViewProj))
            : glm::mat4(1.0f);

        m_TAAResolveBuffer.SetData(&gpuData, sizeof(gpuData));

        BindingSetDesc setDesc;
        setDesc.AddItem(BindingSetItem::TextureSRV(0, safeColor->GetShaderResourceView()));
        setDesc.AddItem(BindingSetItem::TextureSRV(1, safeDepth->GetShaderResourceView()));
        setDesc.AddItem(BindingSetItem::TextureSRV(2, safePrevHistory->GetShaderResourceView()));
        setDesc.AddItem(BindingSetItem::ConstantBuffer(0, m_TAAResolveBuffer.GetDescriptor()));
        setDesc.AddItem(BindingSetItem::Sampler(0, m_CompositeSampler));

        Ref<BindingSet> bindingSet = BindingCache::GetOrCreateBindingSet(setDesc, pso->GetPipelineLayout(), 0);
        if (!bindingSet || !bindingSet->GetHandle())
            return;

        const bool startedRendering = !destHistoryRT->IsRendering();
        if (startedRendering)
            destHistoryRT->BeginRendering(cmd, false, false);

        const auto &nri = DeviceManager::GetInstance()->GetCoreInterface();
        nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::GRAPHICS, *pso->GetPipelineLayout());
        nri.CmdSetPipeline(*cmd, *pso->GetHandle());

        nri::SetDescriptorSetDesc dsDesc = { 0, bindingSet->GetHandle(), nri::BindPoint::GRAPHICS };
        nri.CmdSetDescriptorSet(*cmd, dsDesc);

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
            destHistoryRT->EndRendering(cmd);
    }
}
