// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"
#include "scene_renderer_internal.hpp"
#include "ignite/graphics/vfx/trail_renderer.hpp"

namespace ignite
{
    namespace
    {
        struct TrailCameraParams
        {
            glm::mat4 viewProj;
            uint32_t useTexture = 0;
            uint32_t textureBindlessIndex = 0;
            uint32_t _pad[2] = { 0, 0 };
        };
    }

    void SceneRenderer::TrailPass(nri::CommandBuffer *cmd, ICamera *camera, RenderTarget *framebuffer)
    {
        IGN_PROFILE_FUNCTION();
        if (!cmd || !camera || !framebuffer || !m_Scene || !m_Scene->registry)
            return;
        if (TrailRenderer::Get().GetActiveTrailCount() == 0)
            return;

        auto key = MakeFramebufferKey(framebuffer, nri::FillMode::SOLID, nri::CullMode::NONE);
        Ref<GraphicsPipeline> pso;
        if (auto it = m_TrailPSOCache.find(key); it != m_TrailPSOCache.end())
        {
            pso = it->second;
        }
        else
        {
            BindingLayoutDesc layoutDesc = {};
            layoutDesc.SetVisibility(nri::StageBits::ALL);
            layoutDesc.AddItem(BindingLayoutItem::Sampler(0));
            layoutDesc.AddItem(BindingLayoutItem::VolatileConstantBuffer(0));

            GraphicsPipelineParams params;
            params.enableBlend = true;
            params.enableDepthWrite = false;
            params.enableDepthTest = true;
            params.enableDepthStencil = false;
            params.fillMode = nri::FillMode::SOLID;
            params.cullMode = nri::CullMode::NONE;
            params.vertexStrideOverride = sizeof(TrailVertex);

            Ref<Shader> vs = Shader::Create("resources/shaders/trail.vertex.hlsl", UMBRA_SHADER_TYPE_VERTEX, false);
            Ref<Shader> ps = Shader::Create("resources/shaders/trail.pixel.hlsl", UMBRA_SHADER_TYPE_PIXEL, false);

            pso = GraphicsPipeline::Create("TrailPass");
            pso->SetShaders({ vs, ps })
                .AddBindingLayout(layoutDesc)
                .Build(framebuffer, params);
            m_TrailPSOCache[key] = pso;
        }

        if (!pso || !pso->GetHandle())
            return;

        if (!m_TrailCameraCB)
            m_TrailCameraCB = ConstantBuffer::Create(sizeof(TrailCameraParams), true, 1, "Trail CB");

        std::vector<TrailVertex> verts;
        std::vector<uint32_t> indices;
        const glm::mat4 vp = camera->GetProjection() * camera->GetView();

        const bool startedRendering = !framebuffer->IsRendering();
        if (startedRendering)
            framebuffer->BeginRendering(cmd, false, false, false);

        const auto &nri = DeviceManager::GetInstance()->GetCoreInterface();
        nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::GRAPHICS, *pso->GetPipelineLayout());
        nri.CmdSetPipeline(*cmd, *pso->GetHandle());

        nri::SetDescriptorSetDesc set2 = { 2, BindlessSystem::GetDescriptorSet(), nri::BindPoint::GRAPHICS };
        if (set2.descriptorSet)
            nri.CmdSetDescriptorSet(*cmd, set2);

        auto view = m_Scene->registry->view<IDComponent, TrailRendererComponent>();
        for (entt::entity e : view)
        {
            const auto &idComp = view.get<IDComponent>(e);
            const auto &tc = view.get<TrailRendererComponent>(e);
            const auto *pts = TrailRenderer::Get().GetTrailPoints(idComp.uuid);
            if (!pts || pts->size() < 2)
                continue;

            TrailRenderer::BuildRibbonGeometry(*pts, camera->position, tc, verts, indices);
            if (verts.empty() || indices.empty())
                continue;

            const size_t vbBytes = verts.size() * sizeof(TrailVertex);
            const size_t ibBytes = indices.size() * sizeof(uint32_t);
            if (!m_TrailVB || m_TrailVB->GetByteSize() < vbBytes)
                m_TrailVB = VertexBuffer::Create(std::max<size_t>(vbBytes, 64 * 1024));
            if (!m_TrailIB || m_TrailIB->GetByteSize() < ibBytes)
                m_TrailIB = IndexBuffer::Create(std::max<size_t>(ibBytes, 32 * 1024));
            m_TrailVB->SetData(verts.data(), vbBytes);
            m_TrailIB->SetData(indices.data(), ibBytes);

            TrailCameraParams cp;
            cp.viewProj = vp;
            if (tc.textureHandle != AssetHandle(0))
            {
                if (Ref<Texture> tex = ResolveAsset<Texture>(tc.textureHandle))
                {
                    cp.useTexture = 1u;
                    cp.textureBindlessIndex = tex->GetBindlessIndex();
                }
            }
            m_TrailCameraCB->SetData(&cp, sizeof(cp));

            BindingSetDesc bsDesc = BindingSetDesc()
                .AddItem(BindingSetItem::Sampler(0, m_CompositeSampler))
                .AddItem(BindingSetItem::ConstantBuffer(0, m_TrailCameraCB->GetDescriptor()));
            Ref<BindingSet> bs = BindingSet::Create("Trail BS", BindingSet::AllocateAndUpdate(pso->GetPipelineLayout(), 0, bsDesc));
            if (!bs || !bs->GetHandle())
                continue;

            nri::SetDescriptorSetDesc set0 = { 0, bs->GetHandle(), nri::BindPoint::GRAPHICS };
            nri.CmdSetDescriptorSet(*cmd, set0);

            nri::VertexBufferDesc vbDesc = {};
            vbDesc.buffer = m_TrailVB->GetHandle();
            vbDesc.offset = 0;
            vbDesc.stride = sizeof(TrailVertex);
            nri.CmdSetVertexBuffers(*cmd, 0, &vbDesc, 1);
            nri.CmdSetIndexBuffer(*cmd, *m_TrailIB->GetHandle(), 0, nri::IndexType::UINT32);

            nri::DrawIndexedDesc drawDesc = {};
            drawDesc.indexNum = static_cast<uint32_t>(indices.size());
            drawDesc.instanceNum = 1;
            nri.CmdDrawIndexed(*cmd, drawDesc);
        }

        if (startedRendering)
            framebuffer->EndRendering(cmd);
    }
}
