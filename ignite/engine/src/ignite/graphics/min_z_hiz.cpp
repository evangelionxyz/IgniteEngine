// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"

#include "min_z_hiz.hpp"
#include "binding_cache.hpp"
#include "ignite/core/device/device_manager.hpp"
#include "ignite/core/profiler/profiler.hpp"
#include "ignite/graphics/gpu_upload_sync.hpp"
#include "ignite/graphics/shader.hpp"
#include "ignite/graphics/texture.hpp"

#include <algorithm>
#include <cmath>

namespace ignite
{
    namespace
    {
        nri::PlaneBits GetMinZPlanesForFormat(nri::Format fmt)
        {
            if (fmt == nri::Format::D16_UNORM || fmt == nri::Format::D32_SFLOAT)
                return nri::PlaneBits::DEPTH;
            if (fmt == nri::Format::D24_UNORM_S8_UINT || fmt == nri::Format::D32_SFLOAT_S8_UINT)
                return nri::PlaneBits::DEPTH | nri::PlaneBits::STENCIL;
            return nri::PlaneBits::ALL;
        }

        void TransitionDepthInputToSRV(nri::CommandBuffer *cmd, const Ref<Texture> &texture)
        {
            if (!cmd || !texture || !texture->GetHandle())
                return;

            const nri::Layout beforeLayout = texture->GetCurrentLayout();
            const nri::AccessBits beforeAccess = texture->GetCurrentAccess();
            const nri::StageBits beforeStages = texture->GetCurrentStages();
            const bool readableByCompute = beforeLayout == nri::Layout::SHADER_RESOURCE
                && (beforeAccess & nri::AccessBits::SHADER_RESOURCE) != 0
                && (beforeStages & nri::StageBits::COMPUTE_SHADER) != 0;
            if (readableByCompute)
                return;

            nri::TextureBarrierDesc barrier = {};
            barrier.texture = texture->GetHandle();
            barrier.before = (beforeLayout == nri::Layout::UNDEFINED)
                ? nri::AccessLayoutStage{ nri::AccessBits::NONE, nri::Layout::UNDEFINED, nri::StageBits::NONE }
                : nri::AccessLayoutStage{ beforeAccess, beforeLayout, beforeStages };
            barrier.after = { nri::AccessBits::SHADER_RESOURCE, nri::Layout::SHADER_RESOURCE,
                nri::StageBits::COMPUTE_SHADER | nri::StageBits::FRAGMENT_SHADER };
            barrier.mipOffset = 0;
            barrier.mipNum = nri::REMAINING;
            barrier.layerOffset = 0;
            barrier.layerNum = nri::REMAINING;
            barrier.planes = GetMinZPlanesForFormat(texture->GetFormat());

            nri::BarrierDesc bd = {};
            bd.textures = &barrier;
            bd.textureNum = 1;
            DeviceManager::GetInstance()->GetCoreInterface().CmdBarrier(*cmd, bd);
            texture->SetCurrentState(barrier.after.layout, barrier.after.access, barrier.after.stages);
        }
    }

    MinZHiZPyramid::MinZHiZPyramid(uint32_t fullWidth, uint32_t fullHeight, float resolutionScale)
    {
        m_HiZLayout.SetVisibility(nri::StageBits::COMPUTE_SHADER)
            .AddItem(BindingLayoutItem::VolatileConstantBuffer(0))
            .AddItem(BindingLayoutItem::TextureSRV(0))
            .AddItem(BindingLayoutItem::TextureUAV(0));

        for (uint32_t m = 0; m < kMaxDepthMips; ++m)
        {
            m_HiZCBs[m] = ConstantBuffer::Create(sizeof(HiZCB), true, 1, "MinZHiZ CB " + std::to_string(m));
        }

        m_HiZShader = Shader::Create("resources/shaders/ssr_hiz.compute.hlsl", UMBRA_SHADER_TYPE_COMPUTE, false);
        CreateTextures(fullWidth, fullHeight, resolutionScale);
    }

    MinZHiZPyramid::~MinZHiZPyramid()
    {
        if (auto *dm = DeviceManager::GetInstance(); dm && dm->GetDevice())
        {
            GPUUploadSync::DeviceWaitIdle(dm->GetDevice());
        }

        InvalidatePipeline();
        m_HiZDepth.reset();
    }

    void MinZHiZPyramid::CreateTextures(uint32_t fullWidth, uint32_t fullHeight, float resolutionScale)
    {
        if (m_HiZDepth)
        {
            if (auto *dm = DeviceManager::GetInstance(); dm && dm->GetDevice())
            {
                GPUUploadSync::DeviceWaitIdle(dm->GetDevice());
            }
            m_HiZDepth.reset();
            BindingCache::Clear();
        }

        m_FullWidth = std::max(1u, fullWidth);
        m_FullHeight = std::max(1u, fullHeight);
        m_ResolutionScale = std::clamp(resolutionScale, 0.25f, 1.0f);
        if (std::abs(m_ResolutionScale - 0.5f) < 1e-4f)
        {
            m_HalfWidth = std::max(1u, (m_FullWidth + 1u) / 2u);
            m_HalfHeight = std::max(1u, (m_FullHeight + 1u) / 2u);
        }
        else
        {
            m_HalfWidth = std::max(1u, static_cast<uint32_t>(std::round(static_cast<float>(m_FullWidth) * m_ResolutionScale)));
            m_HalfHeight = std::max(1u, static_cast<uint32_t>(std::round(static_cast<float>(m_FullHeight) * m_ResolutionScale)));
        }
        m_DepthMipCount = std::min(kMaxDepthMips, std::max(1u, Texture::CalculateMaxMipLevels(m_HalfWidth, m_HalfHeight, 1)));

        TextureCreateInfo hizInfo;
        hizInfo.width = m_HalfWidth;
        hizInfo.height = m_HalfHeight;
        hizInfo.depth = 1;
        hizInfo.mipLevels = m_DepthMipCount;
        hizInfo.arraySize = 1;
        hizInfo.sampleCount = 1;
        hizInfo.dimension = nri::TextureType::TEXTURE_2D;
        hizInfo.format = nri::Format::R32_SFLOAT;
        hizInfo.isUAV = true;
        hizInfo.isRenderTarget = false;
        hizInfo.bindless = false;
        hizInfo.samplerLinearFiltering = false;
        hizInfo.samplerAddressU = nri::AddressMode::CLAMP_TO_EDGE;
        hizInfo.samplerAddressV = nri::AddressMode::CLAMP_TO_EDGE;
        m_HiZDepth = Texture::Create(hizInfo, "[Shared MinZ HiZ Depth]");
    }

    void MinZHiZPyramid::Resize(uint32_t fullWidth, uint32_t fullHeight, float resolutionScale)
    {
        const uint32_t safeW = std::max(1u, fullWidth);
        const uint32_t safeH = std::max(1u, fullHeight);
        const float safeScale = std::clamp(resolutionScale, 0.25f, 1.0f);
        if (m_FullWidth == safeW && m_FullHeight == safeH && std::abs(m_ResolutionScale - safeScale) < 1e-4f && m_HiZDepth)
        {
            return;
        }
        CreateTextures(safeW, safeH, safeScale);
    }

    void MinZHiZPyramid::InvalidatePipeline()
    {
        auto *dm = DeviceManager::GetInstance();
        if (!dm || !dm->GetDevice())
            return;

        const auto &nri = dm->GetCoreInterface();
        if (m_HiZPipeline)
        {
            nri.DestroyPipeline(m_HiZPipeline);
            m_HiZPipeline = nullptr;
        }
        if (m_HiZPipelineLayout)
        {
            BindingSet::OnPipelineLayoutDestroyed(m_HiZPipelineLayout);
            nri.DestroyPipelineLayout(m_HiZPipelineLayout);
            m_HiZPipelineLayout = nullptr;
        }
    }

    void MinZHiZPyramid::EnsurePipeline()
    {
        if (m_HiZPipeline)
            return;

        auto *dm = DeviceManager::GetInstance();
        if (!dm || !dm->GetDevice())
            return;
        nri::Device *device = dm->GetDevice();
        const auto &nri = dm->GetCoreInterface();

        if (!m_HiZPipelineLayout)
            m_HiZPipelineLayout = m_HiZLayout.CreatePipelineLayout(nri::StageBits::COMPUTE_SHADER, device);
        if (!m_HiZPipeline && m_HiZShader && m_HiZShader->IsValid())
        {
            nri::ComputePipelineDesc desc = {};
            desc.pipelineLayout = m_HiZPipelineLayout;
            desc.shader = m_HiZShader->GetShaderDesc();
            nri.CreateComputePipeline(*device, desc, m_HiZPipeline);
        }
    }

    void MinZHiZPyramid::Build(nri::CommandBuffer *cmd, const Ref<Texture> &depthTexture)
    {
        IGN_PROFILE_FUNCTION();

        if (!cmd || !depthTexture || !depthTexture->GetHandle() || !m_HiZDepth)
            return;

        EnsurePipeline();
        if (!m_HiZPipeline)
            return;

        const auto &nri = DeviceManager::GetInstance()->GetCoreInterface();
        TransitionDepthInputToSRV(cmd, depthTexture);

        {
            nri::TextureBarrierDesc barrier = {};
            barrier.texture = m_HiZDepth->GetHandle();
            barrier.before = (m_HiZDepth->GetCurrentLayout() == nri::Layout::UNDEFINED)
                ? nri::AccessLayoutStage{ nri::AccessBits::NONE, nri::Layout::UNDEFINED, nri::StageBits::NONE }
                : nri::AccessLayoutStage{ m_HiZDepth->GetCurrentAccess(), m_HiZDepth->GetCurrentLayout(), m_HiZDepth->GetCurrentStages() };
            barrier.after = { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::Layout::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER };
            barrier.mipNum = static_cast<nri::Dim_t>(m_DepthMipCount);
            barrier.layerNum = 1;
            barrier.planes = nri::PlaneBits::ALL;

            nri::BarrierDesc bd = {};
            bd.textures = &barrier;
            bd.textureNum = 1;
            nri.CmdBarrier(*cmd, bd);
        }

        nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::COMPUTE, *m_HiZPipelineLayout);
        nri.CmdSetPipeline(*cmd, *m_HiZPipeline);

        uint32_t srcW = static_cast<uint32_t>(std::max(depthTexture->GetWidth(), 1));
        uint32_t srcH = static_cast<uint32_t>(std::max(depthTexture->GetHeight(), 1));
        uint32_t dstW = m_HalfWidth;
        uint32_t dstH = m_HalfHeight;

        for (uint32_t mip = 0; mip < m_DepthMipCount; ++mip)
        {
            HiZCB cb{};
            cb.srcSize = glm::uvec2(srcW, srcH);
            cb.dstSize = glm::uvec2(dstW, dstH);
            cb.passMode = (mip == 0u) ? 0u : 1u;
            m_HiZCBs[mip]->SetData(&cb, sizeof(cb));

            nri::Descriptor *srcSRV = (mip == 0u)
                ? depthTexture->GetShaderResourceView()
                : m_HiZDepth->GetMipShaderResourceView(mip - 1u);
            nri::Descriptor *dstUAV = m_HiZDepth->GetStorageView(mip);
            if (!srcSRV || !dstUAV)
                break;

            BindingSetDesc bsDesc;
            bsDesc.AddItem(BindingSetItem::ConstantBuffer(0, m_HiZCBs[mip]->GetDescriptor()));
            bsDesc.AddItem(BindingSetItem::TextureSRV(0, srcSRV));
            bsDesc.AddItem(BindingSetItem::TextureUAV(0, dstUAV));
            Ref<BindingSet> bs = BindingCache::GetOrCreateBindingSet(bsDesc, m_HiZPipelineLayout, 0, "MinZHiZ");
            if (!bs || !bs->GetHandle())
                return;

            nri::SetDescriptorSetDesc setDesc = { 0, bs->GetHandle(), nri::BindPoint::COMPUTE };
            nri.CmdSetDescriptorSet(*cmd, setDesc);
            nri.CmdDispatch(*cmd, { (dstW + 7u) / 8u, (dstH + 7u) / 8u, 1u });

            nri::TextureBarrierDesc mipDone = {};
            mipDone.texture = m_HiZDepth->GetHandle();
            mipDone.before = { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::Layout::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER };
            mipDone.after = { nri::AccessBits::SHADER_RESOURCE, nri::Layout::SHADER_RESOURCE,
                nri::StageBits::COMPUTE_SHADER | nri::StageBits::FRAGMENT_SHADER };
            mipDone.mipOffset = static_cast<nri::Dim_t>(mip);
            mipDone.mipNum = 1;
            mipDone.layerNum = 1;
            mipDone.planes = nri::PlaneBits::ALL;

            nri::BarrierDesc bd = {};
            bd.textures = &mipDone;
            bd.textureNum = 1;
            nri.CmdBarrier(*cmd, bd);

            srcW = dstW;
            srcH = dstH;
            dstW = std::max(1u, dstW / 2u);
            dstH = std::max(1u, dstH / 2u);
        }

        m_HiZDepth->SetCurrentState(nri::Layout::SHADER_RESOURCE, nri::AccessBits::SHADER_RESOURCE,
            nri::StageBits::COMPUTE_SHADER | nri::StageBits::FRAGMENT_SHADER);
    }
}
