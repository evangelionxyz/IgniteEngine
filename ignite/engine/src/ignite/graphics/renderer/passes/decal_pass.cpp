// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"
#include "scene_renderer_internal.hpp"
#include "ignite/graphics/renderer/decal_system.hpp"

#include <glm/gtc/matrix_transform.hpp>

namespace ignite
{
    namespace
    {
        struct DecalCameraParams
        {
            glm::mat4 viewProj;
            glm::mat4 invViewProj;
            glm::vec2 screenSize;
            glm::vec2 invScreenSize;
        };

        struct DecalBoxParams
        {
            glm::mat4 worldMatrix;
            glm::mat4 invWorldMatrix;
            glm::vec4 tint;
            glm::vec4 params;
            glm::uvec4 textureIndices;
        };
    }

    void SceneRenderer::DecalPass(nri::CommandBuffer *cmd, ICamera *camera, RenderTarget *framebuffer, Ref<Texture> depthTexture, Ref<Texture> normalTexture)
    {
        IGN_PROFILE_FUNCTION();
        if (!cmd || !camera || !framebuffer || !depthTexture || m_FramePacket.decals.empty())
            return;

        if (!m_DecalUnitCubeVB || !m_DecalUnitCubeIB)
        {
            const float v[] = {
                -0.5f, -0.5f, -0.5f,  0.5f, -0.5f, -0.5f,  0.5f,  0.5f, -0.5f, -0.5f,  0.5f, -0.5f,
                -0.5f, -0.5f,  0.5f,  0.5f, -0.5f,  0.5f,  0.5f,  0.5f,  0.5f, -0.5f,  0.5f,  0.5f,
            };
            const uint32_t idx[] = {
                0,1,2, 2,3,0,  5,4,7, 7,6,5,
                4,0,3, 3,7,4,  1,5,6, 6,2,1,
                3,2,6, 6,7,3,  4,5,1, 1,0,4,
            };
            m_DecalUnitCubeVB = VertexBuffer::Create(sizeof(v));
            m_DecalUnitCubeVB->SetData(const_cast<float *>(v), sizeof(v));
            m_DecalUnitCubeIB = IndexBuffer::Create(sizeof(idx));
            m_DecalUnitCubeIB->SetData(const_cast<uint32_t *>(idx), sizeof(idx));
        }

        const uint32_t w = std::max<uint32_t>(1u, framebuffer->GetWidth());
        const uint32_t h = std::max<uint32_t>(1u, framebuffer->GetHeight());
        const glm::mat4 vp = camera->GetProjection() * camera->GetView();

        if (!m_DecalCameraCB)
            m_DecalCameraCB = ConstantBuffer::Create(sizeof(DecalCameraParams), true, 1, "Decal Camera CB");

        DecalCameraParams camData;
        camData.viewProj = vp;
        camData.invViewProj = glm::inverse(vp);
        camData.screenSize = glm::vec2(static_cast<float>(w), static_cast<float>(h));
        camData.invScreenSize = glm::vec2(1.0f / camData.screenSize.x, 1.0f / camData.screenSize.y);
        m_DecalCameraCB->SetData(&camData, sizeof(camData));

        auto key = MakeFramebufferKey(framebuffer, nri::FillMode::SOLID, nri::CullMode::FRONT);
        Ref<GraphicsPipeline> pso;
        if (auto it = m_DecalPSOCache.find(key); it != m_DecalPSOCache.end())
        {
            pso = it->second;
        }
        else
        {
            BindingLayoutDesc layoutDesc = {};
            layoutDesc.SetVisibility(nri::StageBits::ALL);
            layoutDesc.AddItem(BindingLayoutItem::TextureSRV(0));
            layoutDesc.AddItem(BindingLayoutItem::TextureSRV(1));
            layoutDesc.AddItem(BindingLayoutItem::Sampler(0));
            layoutDesc.AddItem(BindingLayoutItem::VolatileConstantBuffer(0));
            layoutDesc.AddItem(BindingLayoutItem::VolatileConstantBuffer(1));

            GraphicsPipelineParams params;
            params.enableBlend = true;
            params.enableDepthWrite = false;
            params.enableDepthTest = false;
            params.enableDepthStencil = false;
            params.fillMode = nri::FillMode::SOLID;
            params.cullMode = nri::CullMode::FRONT;
            params.vertexStrideOverride = sizeof(float) * 3;

            Ref<Shader> vs = Shader::Create("resources/shaders/decal.vertex.hlsl", UMBRA_SHADER_TYPE_VERTEX, false);
            Ref<Shader> ps = Shader::Create("resources/shaders/decal.pixel.hlsl", UMBRA_SHADER_TYPE_PIXEL, false);

            pso = GraphicsPipeline::Create("DecalPass");
            pso->SetShaders({ vs, ps })
                .AddBindingLayout(layoutDesc)
                .Build(framebuffer, params);
            m_DecalPSOCache[key] = pso;
        }

        if (!pso || !pso->GetHandle())
            return;

        if (m_DecalBoxCBs.size() < m_FramePacket.decals.size())
        {
            const size_t oldSize = m_DecalBoxCBs.size();
            m_DecalBoxCBs.resize(m_FramePacket.decals.size());
            for (size_t i = oldSize; i < m_DecalBoxCBs.size(); ++i)
                m_DecalBoxCBs[i] = ConstantBuffer::Create(sizeof(DecalBoxParams), true, 1, "Decal Box CB");
        }

        Ref<Texture> normalSrc = normalTexture ? normalTexture : depthTexture;
        const auto &nri = DeviceManager::GetInstance()->GetCoreInterface();

        const bool startedRendering = !framebuffer->IsRendering();
        if (startedRendering)
            framebuffer->BeginRendering(cmd, false, false, false);

        nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::GRAPHICS, *pso->GetPipelineLayout());
        nri.CmdSetPipeline(*cmd, *pso->GetHandle());

        nri::SetDescriptorSetDesc set2 = { 2, BindlessSystem::GetDescriptorSet(), nri::BindPoint::GRAPHICS };
        if (set2.descriptorSet)
            nri.CmdSetDescriptorSet(*cmd, set2);

        nri::VertexBufferDesc vbDesc = {};
        vbDesc.buffer = m_DecalUnitCubeVB->GetHandle();
        vbDesc.offset = 0;
        vbDesc.stride = sizeof(float) * 3;
        nri.CmdSetVertexBuffers(*cmd, 0, &vbDesc, 1);
        nri.CmdSetIndexBuffer(*cmd, *m_DecalUnitCubeIB->GetHandle(), 0, nri::IndexType::UINT32);

        for (size_t i = 0; i < m_FramePacket.decals.size(); ++i)
        {
            const Decal_GPUData &d = m_FramePacket.decals[i];
            DecalBoxParams bp;
            bp.worldMatrix = d.worldMatrix;
            bp.invWorldMatrix = d.invWorldMatrix;
            bp.tint = d.tint;
            bp.params = d.params;
            bp.textureIndices = d.textureIndices;
            m_DecalBoxCBs[i]->SetData(&bp, sizeof(bp));

            BindingSetDesc bsDesc = BindingSetDesc()
                .AddItem(BindingSetItem::TextureSRV(0, depthTexture->GetShaderResourceView()))
                .AddItem(BindingSetItem::TextureSRV(1, normalSrc->GetShaderResourceView()))
                .AddItem(BindingSetItem::Sampler(0, m_CompositeSampler))
                .AddItem(BindingSetItem::ConstantBuffer(0, m_DecalCameraCB->GetDescriptor()))
                .AddItem(BindingSetItem::ConstantBuffer(1, m_DecalBoxCBs[i]->GetDescriptor()));

            Ref<BindingSet> bs = BindingSet::Create("Decal BS", BindingSet::AllocateAndUpdate(pso->GetPipelineLayout(), 0, bsDesc));
            if (!bs || !bs->GetHandle())
                continue;

            nri::SetDescriptorSetDesc set0 = { 0, bs->GetHandle(), nri::BindPoint::GRAPHICS };
            nri.CmdSetDescriptorSet(*cmd, set0);

            nri::DrawIndexedDesc drawDesc = {};
            drawDesc.indexNum = 36;
            drawDesc.instanceNum = 1;
            nri.CmdDrawIndexed(*cmd, drawDesc);
        }

        if (startedRendering)
            framebuffer->EndRendering(cmd);
    }
}
