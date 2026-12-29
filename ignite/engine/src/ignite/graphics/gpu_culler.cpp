// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"
#include "gpu_culler.hpp"

#include "ignite/core/device/device_manager.hpp"
#include "ignite/core/profiler/profiler.hpp"
#include "ignite/graphics/shader.hpp"
#include "ignite/graphics/binding_set.hpp"
#include "ignite/graphics/gpu_upload_sync.hpp"
#include "ignite/graphics/renderer/batch_builder.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace ignite
{
    namespace
    {
        struct HiZMaxCB
        {
            glm::uvec2 srcSize{ 1, 1 };
            glm::uvec2 dstSize{ 1, 1 };
            uint32_t passMode = 0;
            uint32_t _pad[3] = {};
        };

        struct MeshCullCB
        {
            glm::vec4 frustumPlanes[6]{};
            glm::mat4 viewProj{ 1.0f };
            glm::uvec2 hizSize{ 1, 1 };
            uint32_t maxHiZMip = 0;
            uint32_t instanceCount = 0;
            uint32_t enableHiZ = 0;
            float hizBias = 0.001f;
            uint32_t _pad[2] = {};
        };

        uint32_t ComputeHiZMipLevels(uint32_t w, uint32_t h)
        {
            const uint32_t maxDim = std::max(w, h);
            uint32_t levels = 1;
            while ((maxDim >> levels) > 0 && levels < GPUCuller::kMaxHiZMips)
                ++levels;
            return std::max(1u, levels);
        }
    }

    GPUCuller::~GPUCuller()
    {
        Shutdown();
    }

    bool GPUCuller::IsSupported() const
    {
        auto *dm = DeviceManager::GetInstance();
        if (!dm || !dm->GetDevice())
            return false;
        const nri::DeviceDesc &desc = dm->GetCoreInterface().GetDeviceDesc(*dm->GetDevice());
        return desc.other.drawIndirectMaxNum > 0;
    }

    void GPUCuller::Shutdown()
    {
        auto *dm = DeviceManager::GetInstance();
        nri::Device *device = dm ? dm->GetDevice() : nullptr;

        if (device)
        {
            GPUUploadSync::DeviceWaitIdle(device);
            const auto &nri = dm->GetCoreInterface();

            if (m_HiZPipeline) { nri.DestroyPipeline(m_HiZPipeline); m_HiZPipeline = nullptr; }
            if (m_HiZPipelineLayout) { BindingSet::OnPipelineLayoutDestroyed(m_HiZPipelineLayout); nri.DestroyPipelineLayout(m_HiZPipelineLayout); m_HiZPipelineLayout = nullptr; }
            if (m_MeshCullPipeline) { nri.DestroyPipeline(m_MeshCullPipeline); m_MeshCullPipeline = nullptr; }
            if (m_MeshCullPipelineLayout) { BindingSet::OnPipelineLayoutDestroyed(m_MeshCullPipelineLayout); nri.DestroyPipelineLayout(m_MeshCullPipelineLayout); m_MeshCullPipelineLayout = nullptr; }
            if (m_TerrainCullPipeline) { nri.DestroyPipeline(m_TerrainCullPipeline); m_TerrainCullPipeline = nullptr; }
            if (m_TerrainCullPipelineLayout) { BindingSet::OnPipelineLayoutDestroyed(m_TerrainCullPipelineLayout); nri.DestroyPipelineLayout(m_TerrainCullPipelineLayout); m_TerrainCullPipelineLayout = nullptr; }
            if (m_VGeomCullPipeline) { nri.DestroyPipeline(m_VGeomCullPipeline); m_VGeomCullPipeline = nullptr; }
            if (m_VGeomCullPipelineLayout) { BindingSet::OnPipelineLayoutDestroyed(m_VGeomCullPipelineLayout); nri.DestroyPipelineLayout(m_VGeomCullPipelineLayout); m_VGeomCullPipelineLayout = nullptr; }

            auto destroyBufView = [&](nri::Buffer *&buf, nri::Descriptor *&srv, nri::Descriptor *&uav, uint8_t *&mapped)
            {
                if (srv) { nri.DestroyDescriptor(srv); srv = nullptr; }
                if (uav) { nri.DestroyDescriptor(uav); uav = nullptr; }
                if (buf)
                {
                    if (mapped) { nri.UnmapBuffer(*buf); mapped = nullptr; }
                    nri.DestroyBuffer(buf);
                    buf = nullptr;
                }
            };
            nri::Descriptor *nullDesc = nullptr;
            uint8_t *nullMap = nullptr;

            for (auto &vfb : m_VGeomFrameBuffers)
            {
                destroyBufView(vfb.candidateUpload, vfb.candidateSRV, nullDesc, vfb.candidateMapped);
                destroyBufView(vfb.visibleHWBuffer, vfb.visibleHWSRV, vfb.visibleHWUAV, nullMap);
                destroyBufView(vfb.visibleSWBuffer, vfb.visibleSWSRV, vfb.visibleSWUAV, nullMap);
                destroyBufView(vfb.occludedBuffer, nullDesc, vfb.occludedUAV, nullMap);
                destroyBufView(vfb.pass2HWRemapBuffer, vfb.pass2HWRemapSRV, vfb.pass2HWRemapUAV, nullMap);
                destroyBufView(vfb.pass2SWRemapBuffer, vfb.pass2SWRemapSRV, vfb.pass2SWRemapUAV, nullMap);

                destroyBufView(vfb.hwDrawArgsUpload, nullDesc, nullDesc, vfb.hwDrawArgsMapped);
                destroyBufView(vfb.hwDrawArgsBuffer, nullDesc, vfb.hwDrawArgsUAV, nullMap);
                destroyBufView(vfb.swDispatchArgsUpload, nullDesc, nullDesc, vfb.swDispatchArgsMapped);
                destroyBufView(vfb.swDispatchArgsBuffer, nullDesc, vfb.swDispatchArgsUAV, nullMap);
                destroyBufView(vfb.countersUpload, nullDesc, nullDesc, vfb.countersMapped);
                destroyBufView(vfb.countersBuffer, nullDesc, vfb.countersUAV, nullMap);
                destroyBufView(vfb.pass2CullArgsUpload, nullDesc, nullDesc, vfb.pass2CullArgsMapped);
                destroyBufView(vfb.pass2CullArgsBuffer, nullDesc, vfb.pass2CullArgsUAV, nullMap);

                vfb.bindingSets.clear();
                vfb.candidateCapacity = 0;
                vfb.visibleCapacity = 0;
                vfb.fixedInitialized = false;
            }

            for (auto &fb : m_FrameBuffers)
            {
                if (fb.instanceSRV) { nri.DestroyDescriptor(fb.instanceSRV); fb.instanceSRV = nullptr; }
                if (fb.instanceUpload)
                {
                    if (fb.instanceMapped) { nri.UnmapBuffer(*fb.instanceUpload); fb.instanceMapped = nullptr; }
                    nri.DestroyBuffer(fb.instanceUpload);
                    fb.instanceUpload = nullptr;
                }
                if (fb.drawArgsUAV) { nri.DestroyDescriptor(fb.drawArgsUAV); fb.drawArgsUAV = nullptr; }
                if (fb.drawArgsBuffer) { nri.DestroyBuffer(fb.drawArgsBuffer); fb.drawArgsBuffer = nullptr; }
                if (fb.drawArgsUpload)
                {
                    if (fb.drawArgsMapped) { nri.UnmapBuffer(*fb.drawArgsUpload); fb.drawArgsMapped = nullptr; }
                    nri.DestroyBuffer(fb.drawArgsUpload);
                    fb.drawArgsUpload = nullptr;
                }
                if (fb.visibleIndicesSRV) { nri.DestroyDescriptor(fb.visibleIndicesSRV); fb.visibleIndicesSRV = nullptr; }
                if (fb.visibleIndicesUAV) { nri.DestroyDescriptor(fb.visibleIndicesUAV); fb.visibleIndicesUAV = nullptr; }
                if (fb.visibleIndicesBuffer) { nri.DestroyBuffer(fb.visibleIndicesBuffer); fb.visibleIndicesBuffer = nullptr; }
                fb.meshCullBindingSets.clear();
                fb.instanceCapacity = 0;
                fb.batchCapacity = 0;
                fb.visibleIndexCapacity = 0;
            }
        }

        m_HiZBindingSets.clear();
        m_HiZMaxTexture.reset();
        for (auto &cb : m_HiZCBs)
            cb.reset();
        m_HiZWidth = 0;
        m_HiZHeight = 0;
        m_HiZMipCount = 0;
    }

    bool GPUCuller::EnsureHiZResources(uint32_t depthWidth, uint32_t depthHeight)
    {
        auto *dm = DeviceManager::GetInstance();
        nri::Device *device = dm ? dm->GetDevice() : nullptr;
        if (!device)
            return false;

        const uint32_t targetW = std::max(1u, depthWidth);
        const uint32_t targetH = std::max(1u, depthHeight);
        if (m_HiZMaxTexture && m_HiZWidth == targetW && m_HiZHeight == targetH)
            return true;

        if (m_HiZMaxTexture)
        {
            GPUUploadSync::DeviceWaitIdle(device);
        }
        m_HiZBindingSets.clear();
        for (auto &fb : m_FrameBuffers)
            fb.meshCullBindingSets.clear();
        for (auto &vfb : m_VGeomFrameBuffers)
            vfb.bindingSets.clear();

        m_HiZWidth = targetW;
        m_HiZHeight = targetH;
        m_HiZMipCount = ComputeHiZMipLevels(targetW, targetH);

        TextureCreateInfo ci = {};
        ci.width = m_HiZWidth;
        ci.height = m_HiZHeight;
        ci.mipLevels = m_HiZMipCount;
        ci.format = nri::Format::R32_SFLOAT;
        ci.isUAV = true;
        ci.isRenderTarget = false;
        ci.samplerLinearFiltering = false;
        ci.initialLayout = nri::Layout::SHADER_RESOURCE;
        ci.initialAccess = nri::AccessBits::SHADER_RESOURCE;
        ci.initialStages = nri::StageBits::COMPUTE_SHADER;
        ci.keepInitialState = true;
        m_HiZMaxTexture = Texture::Create(ci, "GPUCuller HiZ Max Pyramid");

        for (uint32_t m = 0; m < m_HiZMipCount; ++m)
        {
            if (!m_HiZCBs[m])
                m_HiZCBs[m] = ConstantBuffer::Create(sizeof(HiZMaxCB), true, 1, "GPUCuller HiZ CB " + std::to_string(m));
        }

        return m_HiZMaxTexture && m_HiZMaxTexture->GetHandle();
    }

    bool GPUCuller::EnsureCullPipelines()
    {
        auto *dm = DeviceManager::GetInstance();
        nri::Device *device = dm ? dm->GetDevice() : nullptr;
        if (!device)
            return false;
        const auto &nri = dm->GetCoreInterface();

        if (!m_HiZPipeline)
        {
            BindingLayoutDesc layout;
            layout.SetVisibility(nri::StageBits::COMPUTE_SHADER)
                .AddItem(BindingLayoutItem::VolatileConstantBuffer(0))
                .AddItem(BindingLayoutItem::TextureSRV(0))
                .AddItem(BindingLayoutItem::TextureUAV(0));
            m_HiZPipelineLayout = layout.CreatePipelineLayout(nri::StageBits::COMPUTE_SHADER, device);
            Ref<Shader> shader = Shader::Create("resources/shaders/hiz_max_pyramid.compute.hlsl", UMBRA_SHADER_TYPE_COMPUTE, false);
            if (m_HiZPipelineLayout && shader && shader->IsValid())
            {
                nri::ComputePipelineDesc desc = {};
                desc.pipelineLayout = m_HiZPipelineLayout;
                desc.shader = shader->GetShaderDesc();
                nri.CreateComputePipeline(*device, desc, m_HiZPipeline);
            }
        }

        if (!m_MeshCullPipeline)
        {
            BindingLayoutDesc layout;
            layout.SetVisibility(nri::StageBits::COMPUTE_SHADER)
                .AddItem(BindingLayoutItem::VolatileConstantBuffer(0))
                .AddItem(BindingLayoutItem::StructuredBufferSRV(0))
                .AddItem(BindingLayoutItem::TextureSRV(1))
                .AddItem(BindingLayoutItem::StructuredBufferUAV(0))
                .AddItem(BindingLayoutItem::StructuredBufferUAV(1));
            m_MeshCullPipelineLayout = layout.CreatePipelineLayout(nri::StageBits::COMPUTE_SHADER, device);
            Ref<Shader> shader = Shader::Create("resources/shaders/mesh_cull.compute.hlsl", UMBRA_SHADER_TYPE_COMPUTE, false);
            if (m_MeshCullPipelineLayout && shader && shader->IsValid())
            {
                nri::ComputePipelineDesc desc = {};
                desc.pipelineLayout = m_MeshCullPipelineLayout;
                desc.shader = shader->GetShaderDesc();
                nri.CreateComputePipeline(*device, desc, m_MeshCullPipeline);
            }
        }

        if (!m_TerrainCullPipeline)
        {
            BindingLayoutDesc layout;
            layout.SetVisibility(nri::StageBits::COMPUTE_SHADER)
                .AddItem(BindingLayoutItem::VolatileConstantBuffer(0))
                .AddItem(BindingLayoutItem::StructuredBufferSRV(0))
                .AddItem(BindingLayoutItem::TextureSRV(1))
                .AddItem(BindingLayoutItem::StructuredBufferUAV(0))
                .AddItem(BindingLayoutItem::StructuredBufferUAV(1));
            m_TerrainCullPipelineLayout = layout.CreatePipelineLayout(nri::StageBits::COMPUTE_SHADER, device);
            Ref<Shader> shader = Shader::Create("resources/shaders/terrain_cull.compute.hlsl", UMBRA_SHADER_TYPE_COMPUTE, false);
            if (m_TerrainCullPipelineLayout && shader && shader->IsValid())
            {
                nri::ComputePipelineDesc desc = {};
                desc.pipelineLayout = m_TerrainCullPipelineLayout;
                desc.shader = shader->GetShaderDesc();
                nri.CreateComputePipeline(*device, desc, m_TerrainCullPipeline);
            }
        }

        return m_HiZPipeline && m_MeshCullPipeline;
    }

    bool GPUCuller::EnsureFrameBuffers(uint32_t frameSlot, size_t instanceCount, size_t batchCount)
    {
        auto *dm = DeviceManager::GetInstance();
        nri::Device *device = dm ? dm->GetDevice() : nullptr;
        if (!device)
            return false;
        const auto &nri = dm->GetCoreInterface();

        FrameBuffers &fb = m_FrameBuffers[frameSlot % kFramesInFlight];
        const size_t reqInstances = std::max<size_t>(256, instanceCount);
        const size_t reqBatches = std::max<size_t>(64, batchCount);

        if (reqInstances > fb.instanceCapacity)
        {
            if (fb.instanceSRV) { nri.DestroyDescriptor(fb.instanceSRV); fb.instanceSRV = nullptr; }
            if (fb.instanceUpload)
            {
                if (fb.instanceMapped) { nri.UnmapBuffer(*fb.instanceUpload); fb.instanceMapped = nullptr; }
                nri.DestroyBuffer(fb.instanceUpload);
                fb.instanceUpload = nullptr;
            }
            if (fb.visibleIndicesSRV) { nri.DestroyDescriptor(fb.visibleIndicesSRV); fb.visibleIndicesSRV = nullptr; }
            if (fb.visibleIndicesUAV) { nri.DestroyDescriptor(fb.visibleIndicesUAV); fb.visibleIndicesUAV = nullptr; }
            if (fb.visibleIndicesBuffer) { nri.DestroyBuffer(fb.visibleIndicesBuffer); fb.visibleIndicesBuffer = nullptr; }
            fb.meshCullBindingSets.clear();

            fb.instanceCapacity = reqInstances * 2;
            fb.visibleIndexCapacity = fb.instanceCapacity;

            nri::BufferDesc instDesc = {};
            instDesc.size = fb.instanceCapacity * sizeof(CullMeshInstanceGPU);
            instDesc.usage = nri::BufferUsageBits::SHADER_RESOURCE;
            instDesc.structureStride = sizeof(CullMeshInstanceGPU);
            if (nri.CreateCommittedBuffer(*device, nri::MemoryLocation::HOST_UPLOAD, 1.0f, instDesc, fb.instanceUpload) != nri::Result::SUCCESS || !fb.instanceUpload)
                return false;
            fb.instanceMapped = static_cast<uint8_t *>(nri.MapBuffer(*fb.instanceUpload, 0, instDesc.size));

            nri::BufferViewDesc instSrvDesc = {};
            instSrvDesc.buffer = fb.instanceUpload;
            instSrvDesc.type = nri::BufferView::STRUCTURED_BUFFER;
            instSrvDesc.size = instDesc.size;
            instSrvDesc.structureStride = sizeof(CullMeshInstanceGPU);
            nri.CreateBufferView(instSrvDesc, fb.instanceSRV);

            nri::BufferDesc visDesc = {};
            visDesc.size = fb.visibleIndexCapacity * sizeof(uint32_t);
            visDesc.usage = nri::BufferUsageBits::SHADER_RESOURCE | nri::BufferUsageBits::SHADER_RESOURCE_STORAGE;
            visDesc.structureStride = sizeof(uint32_t);
            if (nri.CreateCommittedBuffer(*device, nri::MemoryLocation::DEVICE, 1.0f, visDesc, fb.visibleIndicesBuffer) != nri::Result::SUCCESS || !fb.visibleIndicesBuffer)
                return false;

            nri::BufferViewDesc visSrvDesc = {};
            visSrvDesc.buffer = fb.visibleIndicesBuffer;
            visSrvDesc.type = nri::BufferView::STRUCTURED_BUFFER;
            visSrvDesc.size = visDesc.size;
            visSrvDesc.structureStride = sizeof(uint32_t);
            nri.CreateBufferView(visSrvDesc, fb.visibleIndicesSRV);

            nri::BufferViewDesc visUavDesc = {};
            visUavDesc.buffer = fb.visibleIndicesBuffer;
            visUavDesc.type = nri::BufferView::STORAGE_STRUCTURED_BUFFER;
            visUavDesc.size = visDesc.size;
            visUavDesc.structureStride = sizeof(uint32_t);
            nri.CreateBufferView(visUavDesc, fb.visibleIndicesUAV);
        }

        if (reqBatches > fb.batchCapacity)
        {
            if (fb.drawArgsUAV) { nri.DestroyDescriptor(fb.drawArgsUAV); fb.drawArgsUAV = nullptr; }
            if (fb.drawArgsBuffer) { nri.DestroyBuffer(fb.drawArgsBuffer); fb.drawArgsBuffer = nullptr; }
            if (fb.drawArgsUpload)
            {
                if (fb.drawArgsMapped) { nri.UnmapBuffer(*fb.drawArgsUpload); fb.drawArgsMapped = nullptr; }
                nri.DestroyBuffer(fb.drawArgsUpload);
                fb.drawArgsUpload = nullptr;
            }

            fb.batchCapacity = reqBatches * 2;
            const size_t bytes = fb.batchCapacity * sizeof(DrawIndexedIndirectCmd);

            nri::BufferDesc upDesc = {};
            upDesc.size = bytes;
            upDesc.usage = nri::BufferUsageBits::NONE;
            if (nri.CreateCommittedBuffer(*device, nri::MemoryLocation::HOST_UPLOAD, 1.0f, upDesc, fb.drawArgsUpload) != nri::Result::SUCCESS || !fb.drawArgsUpload)
                return false;
            fb.drawArgsMapped = static_cast<uint8_t *>(nri.MapBuffer(*fb.drawArgsUpload, 0, bytes));

            nri::BufferDesc argDesc = {};
            argDesc.size = bytes;
            argDesc.usage = nri::BufferUsageBits::ARGUMENT | nri::BufferUsageBits::SHADER_RESOURCE_STORAGE;
            argDesc.structureStride = sizeof(DrawIndexedIndirectCmd);
            if (nri.CreateCommittedBuffer(*device, nri::MemoryLocation::DEVICE, 1.0f, argDesc, fb.drawArgsBuffer) != nri::Result::SUCCESS || !fb.drawArgsBuffer)
                return false;

            nri::BufferViewDesc argUavDesc = {};
            argUavDesc.buffer = fb.drawArgsBuffer;
            argUavDesc.type = nri::BufferView::STORAGE_STRUCTURED_BUFFER;
            argUavDesc.size = bytes;
            argUavDesc.structureStride = sizeof(DrawIndexedIndirectCmd);
            nri.CreateBufferView(argUavDesc, fb.drawArgsUAV);
        }

        return fb.instanceMapped && fb.drawArgsMapped && fb.drawArgsBuffer && fb.visibleIndicesBuffer;
    }

    bool GPUCuller::BuildHiZMaxPyramid(nri::CommandBuffer *cmd, const Ref<Texture> &depthTexture)
    {
        IGN_PROFILE_FUNCTION();

        if (!cmd || !depthTexture || !depthTexture->GetHandle() || !depthTexture->GetShaderResourceView())
            return false;

        if (!EnsureCullPipelines() || !EnsureHiZResources(static_cast<uint32_t>(depthTexture->GetWidth()), static_cast<uint32_t>(depthTexture->GetHeight())))
            return false;

        if (!m_HiZPipeline || !m_HiZPipelineLayout || !m_HiZMaxTexture)
            return false;

        const auto &nri = DeviceManager::GetInstance()->GetCoreInterface();

        // Transition Hi-Z pyramid all mips to SHADER_RESOURCE_STORAGE before writing
        {
            nri::TextureBarrierDesc b = {};
            b.texture = m_HiZMaxTexture->GetHandle();
            b.before = { m_HiZMaxTexture->GetCurrentAccess(), m_HiZMaxTexture->GetCurrentLayout(), m_HiZMaxTexture->GetCurrentStages() };
            b.after = { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::Layout::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER };
            b.mipOffset = 0;
            b.mipNum = nri::REMAINING;
            b.layerOffset = 0;
            b.layerNum = 1;
            b.planes = nri::PlaneBits::ALL;
            nri::BarrierDesc bd = {};
            bd.textures = &b;
            bd.textureNum = 1;
            nri.CmdBarrier(*cmd, bd);
            m_HiZMaxTexture->SetCurrentState(b.after.layout, b.after.access, b.after.stages);
        }

        nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::COMPUTE, *m_HiZPipelineLayout);
        nri.CmdSetPipeline(*cmd, *m_HiZPipeline);

        uint32_t srcW = static_cast<uint32_t>(std::max(depthTexture->GetWidth(), 1));
        uint32_t srcH = static_cast<uint32_t>(std::max(depthTexture->GetHeight(), 1));
        uint32_t dstW = m_HiZWidth;
        uint32_t dstH = m_HiZHeight;

        nri::Descriptor *baseDepthSRV = depthTexture->GetShaderResourceView();
        auto &mipBindings = m_HiZBindingSets[baseDepthSRV];

        for (uint32_t mip = 0; mip < m_HiZMipCount; ++mip)
        {
            HiZMaxCB cb{};
            cb.srcSize = glm::uvec2(srcW, srcH);
            cb.dstSize = glm::uvec2(dstW, dstH);
            cb.passMode = (mip == 0u) ? 0u : 1u;
            m_HiZCBs[mip]->SetData(&cb, sizeof(cb));

            nri::Descriptor *srcSRV = (mip == 0u)
                ? baseDepthSRV
                : m_HiZMaxTexture->GetMipShaderResourceView(mip - 1u);
            nri::Descriptor *dstUAV = m_HiZMaxTexture->GetStorageView(mip);
            if (!srcSRV || !dstUAV)
                break;

            Ref<BindingSet> &bs = mipBindings[mip];
            if (!bs || !bs->GetHandle())
            {
                BindingSetDesc bsDesc;
                bsDesc.AddItem(BindingSetItem::ConstantBuffer(0, m_HiZCBs[mip]->GetDescriptor()));
                bsDesc.AddItem(BindingSetItem::TextureSRV(0, srcSRV));
                bsDesc.AddItem(BindingSetItem::TextureUAV(0, dstUAV));
                bs = BindingSet::Create("GPUCuller HiZ", m_HiZPipelineLayout, 0, bsDesc);
            }
            if (!bs || !bs->GetHandle())
                return false;

            nri::SetDescriptorSetDesc setDesc = { 0, bs->GetHandle(), nri::BindPoint::COMPUTE };
            nri.CmdSetDescriptorSet(*cmd, setDesc);
            nri.CmdDispatch(*cmd, { (dstW + 7u) / 8u, (dstH + 7u) / 8u, 1u });

            nri::TextureBarrierDesc mipDone = {};
            mipDone.texture = m_HiZMaxTexture->GetHandle();
            mipDone.before = { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::Layout::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER };
            mipDone.after = { nri::AccessBits::SHADER_RESOURCE, nri::Layout::SHADER_RESOURCE, nri::StageBits::COMPUTE_SHADER };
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

        m_HiZMaxTexture->SetCurrentState(nri::Layout::SHADER_RESOURCE, nri::AccessBits::SHADER_RESOURCE, nri::StageBits::COMPUTE_SHADER);
        return true;
    }

    bool GPUCuller::CullBatches(
        nri::CommandBuffer *cmd,
        uint32_t frameSlot,
        const Frustum &frustum,
        const glm::mat4 &viewProj,
        const std::vector<DrawBatch> &batches,
        const std::vector<CullMeshInstanceGPU> &instances,
        bool enableHiZ,
        std::vector<uint32_t> &outBatchBaseOffsets)
    {
        IGN_PROFILE_FUNCTION();

        if (!cmd || batches.empty() || instances.empty() || !IsSupported())
            return false;

        if (!EnsureCullPipelines() || !EnsureFrameBuffers(frameSlot, instances.size(), batches.size()))
            return false;

        FrameBuffers &fb = m_FrameBuffers[frameSlot % kFramesInFlight];
        const auto &nri = DeviceManager::GetInstance()->GetCoreInterface();

        // Populate instance upload buffer and initial indirect draw args (instanceCount = 0)
        std::memcpy(fb.instanceMapped, instances.data(), instances.size() * sizeof(CullMeshInstanceGPU));

        outBatchBaseOffsets.resize(batches.size());
        uint32_t runningOffset = 0;
        auto *argsOut = reinterpret_cast<DrawIndexedIndirectCmd *>(fb.drawArgsMapped);
        for (size_t b = 0; b < batches.size(); ++b)
        {
            outBatchBaseOffsets[b] = runningOffset;
            argsOut[b].indexCount = batches[b].indexCount;
            argsOut[b].instanceCount = 0;
            argsOut[b].firstIndex = 0;
            argsOut[b].baseVertex = 0;
            argsOut[b].firstInstance = 0;
            runningOffset += static_cast<uint32_t>(batches[b].objectIndices.size());
        }

        const uint64_t copyBytes = batches.size() * sizeof(DrawIndexedIndirectCmd);

        // Transition drawArgsBuffer -> COPY_DESTINATION, copy reset args, then transition -> SHADER_RESOURCE_STORAGE
        {
            nri::BufferBarrierDesc preCopy[2] = {};
            preCopy[0].buffer = fb.drawArgsBuffer;
            preCopy[0].before = { nri::AccessBits::NONE, nri::StageBits::ALL };
            preCopy[0].after = { nri::AccessBits::COPY_DESTINATION, nri::StageBits::COPY };
            preCopy[1].buffer = fb.visibleIndicesBuffer;
            preCopy[1].before = { nri::AccessBits::NONE, nri::StageBits::ALL };
            preCopy[1].after = { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER };
            nri::BarrierDesc bd = {};
            bd.buffers = preCopy;
            bd.bufferNum = 2;
            nri.CmdBarrier(*cmd, bd);
        }

        nri.CmdCopyBuffer(*cmd, *fb.drawArgsBuffer, 0, *fb.drawArgsUpload, 0, copyBytes);

        {
            nri::BufferBarrierDesc preDispatch = {};
            preDispatch.buffer = fb.drawArgsBuffer;
            preDispatch.before = { nri::AccessBits::COPY_DESTINATION, nri::StageBits::COPY };
            preDispatch.after = { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER };
            nri::BarrierDesc bd = {};
            bd.buffers = &preDispatch;
            bd.bufferNum = 1;
            nri.CmdBarrier(*cmd, bd);
        }

        MeshCullCB cb{};
        const auto &planes = frustum.GetPlanes();
        for (int i = 0; i < 6; ++i)
        {
            cb.frustumPlanes[i] = planes[i];
        }
        cb.viewProj = viewProj;
        const bool useHiZ = enableHiZ && m_HiZMaxTexture && m_HiZMaxTexture->GetShaderResourceView();
        cb.hizSize = useHiZ ? glm::uvec2(m_HiZWidth, m_HiZHeight) : glm::uvec2(0, 0);
        cb.maxHiZMip = useHiZ ? (m_HiZMipCount > 0 ? m_HiZMipCount - 1u : 0u) : 0u;
        cb.instanceCount = static_cast<uint32_t>(instances.size());
        cb.enableHiZ = useHiZ ? 1u : 0u;
        cb.hizBias = 0.002f;
        fb.cullCB.SetData(&cb, sizeof(cb));

        nri::Descriptor *hizSRV = useHiZ ? m_HiZMaxTexture->GetShaderResourceView() : nullptr;
        if (!hizSRV)
        {
            // Fallback to a valid SRV if HiZ is not built yet
            if (EnsureHiZResources(1, 1))
                hizSRV = m_HiZMaxTexture->GetShaderResourceView();
        }
        if (!hizSRV)
            return false;

        Ref<BindingSet> &bs = fb.meshCullBindingSets[hizSRV];
        if (!bs || !bs->GetHandle())
        {
            BindingSetDesc bsDesc;
            bsDesc.AddItem(BindingSetItem::ConstantBuffer(0, fb.cullCB.GetDescriptor()));
            bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(0, fb.instanceSRV));
            bsDesc.AddItem(BindingSetItem::TextureSRV(1, hizSRV));
            bsDesc.AddItem(BindingSetItem::StructuredBufferUAV(0, fb.visibleIndicesUAV));
            bsDesc.AddItem(BindingSetItem::StructuredBufferUAV(1, fb.drawArgsUAV));
            bs = BindingSet::Create("GPUCuller MeshCull", m_MeshCullPipelineLayout, 0, bsDesc);
        }
        if (!bs || !bs->GetHandle())
            return false;

        nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::COMPUTE, *m_MeshCullPipelineLayout);
        nri.CmdSetPipeline(*cmd, *m_MeshCullPipeline);
        nri::SetDescriptorSetDesc dsDesc = { 0, bs->GetHandle(), nri::BindPoint::COMPUTE };
        nri.CmdSetDescriptorSet(*cmd, dsDesc);

        const uint32_t groups = static_cast<uint32_t>((instances.size() + 63u) / 64u);
        nri.CmdDispatch(*cmd, { groups, 1u, 1u });

        // Transition drawArgsBuffer -> ARGUMENT_BUFFER/INDIRECT and visibleIndicesBuffer -> SHADER_RESOURCE/VERTEX_SHADER
        {
            nri::BufferBarrierDesc postDispatch[2] = {};
            postDispatch[0].buffer = fb.drawArgsBuffer;
            postDispatch[0].before = { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER };
            postDispatch[0].after = { nri::AccessBits::ARGUMENT_BUFFER, nri::StageBits::INDIRECT };
            postDispatch[1].buffer = fb.visibleIndicesBuffer;
            postDispatch[1].before = { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER };
            postDispatch[1].after = { nri::AccessBits::SHADER_RESOURCE, nri::StageBits::VERTEX_SHADER };
            nri::BarrierDesc bd = {};
            bd.buffers = postDispatch;
            bd.bufferNum = 2;
            nri.CmdBarrier(*cmd, bd);
        }

        return true;
    }

    nri::Buffer *GPUCuller::GetDrawArgsBuffer(uint32_t frameSlot) const
    {
        return m_FrameBuffers[frameSlot % kFramesInFlight].drawArgsBuffer;
    }

    nri::Descriptor *GPUCuller::GetVisibleObjectIndicesSRV(uint32_t frameSlot) const
    {
        return m_FrameBuffers[frameSlot % kFramesInFlight].visibleIndicesSRV;
    }

    bool GPUCuller::EnsureVGeomPipeline()
    {
        if (m_VGeomCullPipeline && m_VGeomCullPipelineLayout)
            return true;

        auto *dm = DeviceManager::GetInstance();
        nri::Device *device = dm ? dm->GetDevice() : nullptr;
        if (!device)
            return false;
        const auto &nri = dm->GetCoreInterface();

        BindingLayoutDesc layout;
        layout.SetRegisterSpace(0)
            .SetVisibility(nri::StageBits::COMPUTE_SHADER)
            .AddItem(BindingLayoutItem::VolatileConstantBuffer(0))   // b0: VGeomCullParams
            .AddItem(BindingLayoutItem::StructuredBufferSRV(0))      // t0: t_Candidates
            .AddItem(BindingLayoutItem::StructuredBufferSRV(1))      // t1: t_Clusters
            .AddItem(BindingLayoutItem::StructuredBufferSRV(2))      // t2: t_Objects
            .AddItem(BindingLayoutItem::TextureSRV(3))               // t3: t_HiZMaxPyramid
            .AddItem(BindingLayoutItem::StructuredBufferUAV(0))      // u0: u_VisibleHWClusters
            .AddItem(BindingLayoutItem::StructuredBufferUAV(1))      // u1: u_HWDrawArgs
            .AddItem(BindingLayoutItem::StructuredBufferUAV(2))      // u2: u_VisibleSWClusters
            .AddItem(BindingLayoutItem::StructuredBufferUAV(3))      // u3: u_SWDispatchArgs
            .AddItem(BindingLayoutItem::StructuredBufferUAV(4))      // u4: u_OccludedCandidates
            .AddItem(BindingLayoutItem::StructuredBufferUAV(5))      // u5: u_Counters
            .AddItem(BindingLayoutItem::StructuredBufferUAV(6))      // u6: u_Pass2HWRemap
            .AddItem(BindingLayoutItem::StructuredBufferUAV(7))      // u7: u_Pass2SWRemap
            .AddItem(BindingLayoutItem::StructuredBufferUAV(8));     // u8: u_Pass2CullArgs

        m_VGeomCullPipelineLayout = layout.CreatePipelineLayout(nri::StageBits::COMPUTE_SHADER, device);
        Ref<Shader> shader = Shader::Create("resources/shaders/vgeom_cull.compute.hlsl", UMBRA_SHADER_TYPE_COMPUTE, false);
        if (m_VGeomCullPipelineLayout && shader && shader->IsValid())
        {
            nri::ComputePipelineDesc desc = {};
            desc.pipelineLayout = m_VGeomCullPipelineLayout;
            desc.shader = shader->GetShaderDesc();
            nri.CreateComputePipeline(*device, desc, m_VGeomCullPipeline);
        }

        return m_VGeomCullPipeline && m_VGeomCullPipelineLayout;
    }

    bool GPUCuller::EnsureVGeomFrameBuffers(uint32_t frameSlot, size_t candidateCount)
    {
        auto *dm = DeviceManager::GetInstance();
        nri::Device *device = dm ? dm->GetDevice() : nullptr;
        if (!device)
            return false;
        const auto &nri = dm->GetCoreInterface();

        VGeomFrameBuffers &vfb = m_VGeomFrameBuffers[frameSlot % kFramesInFlight];

        auto createDeviceStructured = [&](size_t count, uint32_t stride, nri::BufferUsageBits extraUsage,
            nri::Buffer *&outBuf, nri::Descriptor *&outSRV, nri::Descriptor *&outUAV, bool needSRV, const char *name) -> bool
        {
            const uint64_t bytes = static_cast<uint64_t>(count) * stride;
            nri::BufferDesc desc = {};
            desc.size = bytes;
            desc.usage = nri::BufferUsageBits::SHADER_RESOURCE_STORAGE | extraUsage | (needSRV ? nri::BufferUsageBits::SHADER_RESOURCE : nri::BufferUsageBits::NONE);
            desc.structureStride = stride;
            if (nri.CreateCommittedBuffer(*device, nri::MemoryLocation::DEVICE, 1.0f, desc, outBuf) != nri::Result::SUCCESS || !outBuf)
                return false;
            nri.SetDebugName(outBuf, name);

            if (needSRV)
            {
                nri::BufferViewDesc srvDesc = {};
                srvDesc.buffer = outBuf;
                srvDesc.type = nri::BufferView::STRUCTURED_BUFFER;
                srvDesc.size = bytes;
                srvDesc.structureStride = stride;
                if (nri.CreateBufferView(srvDesc, outSRV) != nri::Result::SUCCESS || !outSRV)
                    return false;
            }
            nri::BufferViewDesc uavDesc = {};
            uavDesc.buffer = outBuf;
            uavDesc.type = nri::BufferView::STORAGE_STRUCTURED_BUFFER;
            uavDesc.size = bytes;
            uavDesc.structureStride = stride;
            return nri.CreateBufferView(uavDesc, outUAV) == nri::Result::SUCCESS && outUAV;
        };

        auto createUpload = [&](size_t count, uint32_t stride, nri::Buffer *&outBuf, uint8_t *&outMapped, const char *name) -> bool
        {
            const uint64_t bytes = static_cast<uint64_t>(count) * stride;
            nri::BufferDesc desc = {};
            desc.size = bytes;
            desc.usage = nri::BufferUsageBits::NONE;
            if (nri.CreateCommittedBuffer(*device, nri::MemoryLocation::HOST_UPLOAD, 1.0f, desc, outBuf) != nri::Result::SUCCESS || !outBuf)
                return false;
            nri.SetDebugName(outBuf, name);
            outMapped = static_cast<uint8_t *>(nri.MapBuffer(*outBuf, 0, bytes));
            return outMapped != nullptr;
        };

        if (!vfb.fixedInitialized)
        {
            nri::Descriptor *unusedSRV = nullptr;
            bool ok = true;
            ok &= createUpload(2, sizeof(DrawIndirectCmd), vfb.hwDrawArgsUpload, vfb.hwDrawArgsMapped, "VGeom HWDrawArgs Upload");
            ok &= createDeviceStructured(2, sizeof(DrawIndirectCmd), nri::BufferUsageBits::ARGUMENT, vfb.hwDrawArgsBuffer, unusedSRV, vfb.hwDrawArgsUAV, false, "VGeom HWDrawArgs");
            ok &= createUpload(2, sizeof(DispatchIndirectCmd), vfb.swDispatchArgsUpload, vfb.swDispatchArgsMapped, "VGeom SWDispatchArgs Upload");
            ok &= createDeviceStructured(2, sizeof(DispatchIndirectCmd), nri::BufferUsageBits::ARGUMENT, vfb.swDispatchArgsBuffer, unusedSRV, vfb.swDispatchArgsUAV, false, "VGeom SWDispatchArgs");
            ok &= createUpload(4, sizeof(uint32_t), vfb.countersUpload, vfb.countersMapped, "VGeom Counters Upload");
            ok &= createDeviceStructured(4, sizeof(uint32_t), nri::BufferUsageBits::NONE, vfb.countersBuffer, unusedSRV, vfb.countersUAV, false, "VGeom Counters");
            ok &= createUpload(1, sizeof(DispatchIndirectCmd), vfb.pass2CullArgsUpload, vfb.pass2CullArgsMapped, "VGeom Pass2CullArgs Upload");
            ok &= createDeviceStructured(1, sizeof(DispatchIndirectCmd), nri::BufferUsageBits::ARGUMENT, vfb.pass2CullArgsBuffer, unusedSRV, vfb.pass2CullArgsUAV, false, "VGeom Pass2CullArgs");
            vfb.fixedInitialized = ok;
            if (!ok)
                return false;
        }

        const size_t reqCandidates = std::max<size_t>(512, candidateCount);
        if (reqCandidates > vfb.candidateCapacity)
        {
            GPUUploadSync::DeviceWaitIdle(device);
            auto destroyBufView = [&](nri::Buffer *&buf, nri::Descriptor *&srv, nri::Descriptor *&uav, uint8_t *&mapped)
            {
                if (srv) { nri.DestroyDescriptor(srv); srv = nullptr; }
                if (uav) { nri.DestroyDescriptor(uav); uav = nullptr; }
                if (buf)
                {
                    if (mapped) { nri.UnmapBuffer(*buf); mapped = nullptr; }
                    nri.DestroyBuffer(buf);
                    buf = nullptr;
                }
            };
            nri::Descriptor *unusedSRV = nullptr;
            uint8_t *unusedMap = nullptr;
            destroyBufView(vfb.candidateUpload, vfb.candidateSRV, unusedSRV, vfb.candidateMapped);
            destroyBufView(vfb.visibleHWBuffer, vfb.visibleHWSRV, vfb.visibleHWUAV, unusedMap);
            destroyBufView(vfb.visibleSWBuffer, vfb.visibleSWSRV, vfb.visibleSWUAV, unusedMap);
            destroyBufView(vfb.occludedBuffer, unusedSRV, vfb.occludedUAV, unusedMap);
            destroyBufView(vfb.pass2HWRemapBuffer, vfb.pass2HWRemapSRV, vfb.pass2HWRemapUAV, unusedMap);
            destroyBufView(vfb.pass2SWRemapBuffer, vfb.pass2SWRemapSRV, vfb.pass2SWRemapUAV, unusedMap);
            vfb.bindingSets.clear();

            size_t newCap = vfb.candidateCapacity > 0 ? vfb.candidateCapacity : reqCandidates;
            while (newCap < reqCandidates)
                newCap *= 2;
            newCap = std::max(newCap, size_t(1024));

            const uint64_t candBytes = static_cast<uint64_t>(newCap) * sizeof(VirtualClusterCandidateGPU);
            nri::BufferDesc cDesc = {};
            cDesc.size = candBytes;
            cDesc.usage = nri::BufferUsageBits::SHADER_RESOURCE;
            cDesc.structureStride = sizeof(VirtualClusterCandidateGPU);
            if (nri.CreateCommittedBuffer(*device, nri::MemoryLocation::HOST_UPLOAD, 1.0f, cDesc, vfb.candidateUpload) != nri::Result::SUCCESS || !vfb.candidateUpload)
                return false;
            nri.SetDebugName(vfb.candidateUpload, "VGeom Candidates Upload");
            vfb.candidateMapped = static_cast<uint8_t *>(nri.MapBuffer(*vfb.candidateUpload, 0, candBytes));

            nri::BufferViewDesc cSrvDesc = {};
            cSrvDesc.buffer = vfb.candidateUpload;
            cSrvDesc.type = nri::BufferView::STRUCTURED_BUFFER;
            cSrvDesc.size = candBytes;
            cSrvDesc.structureStride = sizeof(VirtualClusterCandidateGPU);
            if (nri.CreateBufferView(cSrvDesc, vfb.candidateSRV) != nri::Result::SUCCESS || !vfb.candidateSRV)
                return false;

            bool ok = true;
            ok &= createDeviceStructured(newCap, sizeof(VisibleClusterGPU), nri::BufferUsageBits::NONE, vfb.visibleHWBuffer, vfb.visibleHWSRV, vfb.visibleHWUAV, true, "VGeom VisibleHW");
            ok &= createDeviceStructured(newCap, sizeof(VisibleClusterGPU), nri::BufferUsageBits::NONE, vfb.visibleSWBuffer, vfb.visibleSWSRV, vfb.visibleSWUAV, true, "VGeom VisibleSW");
            ok &= createDeviceStructured(newCap, sizeof(uint32_t), nri::BufferUsageBits::NONE, vfb.occludedBuffer, unusedSRV, vfb.occludedUAV, false, "VGeom Occluded");
            ok &= createDeviceStructured(newCap, sizeof(uint32_t), nri::BufferUsageBits::NONE, vfb.pass2HWRemapBuffer, vfb.pass2HWRemapSRV, vfb.pass2HWRemapUAV, true, "VGeom Pass2HWRemap");
            ok &= createDeviceStructured(newCap, sizeof(uint32_t), nri::BufferUsageBits::NONE, vfb.pass2SWRemapBuffer, vfb.pass2SWRemapSRV, vfb.pass2SWRemapUAV, true, "VGeom Pass2SWRemap");
            if (!ok)
                return false;

            vfb.candidateCapacity = newCap;
            vfb.visibleCapacity = newCap;
        }

        return vfb.fixedInitialized && vfb.candidateMapped && vfb.visibleHWBuffer && vfb.visibleSWBuffer;
    }

    bool GPUCuller::CullVirtualGeometryPass1(
        nri::CommandBuffer *cmd,
        uint32_t frameSlot,
        const VGeomCullParams &inParams,
        const std::vector<VirtualClusterCandidateGPU> &candidates,
        nri::Descriptor *clusterHeaderSRV,
        nri::Descriptor *objectBufferSRV,
        uint64_t poolGeneration,
        bool useHiZ)
    {
        IGN_PROFILE_FUNCTION();

        if (!cmd || candidates.empty() || !clusterHeaderSRV || !objectBufferSRV || !IsSupported())
            return false;

        if (!EnsureVGeomPipeline() || !EnsureVGeomFrameBuffers(frameSlot, candidates.size()))
            return false;

        VGeomFrameBuffers &vfb = m_VGeomFrameBuffers[frameSlot % kFramesInFlight];
        const auto &nri = DeviceManager::GetInstance()->GetCoreInterface();

        std::memcpy(vfb.candidateMapped, candidates.data(), candidates.size() * sizeof(VirtualClusterCandidateGPU));

        // Reset indirect draw args (Pass 1 & Pass 2), dispatch args, counters, and Pass 2 cull args.
        auto *hwArgs = reinterpret_cast<DrawIndirectCmd *>(vfb.hwDrawArgsMapped);
        hwArgs[0] = { 384u, 0u, 0u, 0u };
        hwArgs[1] = { 384u, 0u, 0u, 0u };

        auto *swArgs = reinterpret_cast<DispatchIndirectCmd *>(vfb.swDispatchArgsMapped);
        swArgs[0] = { 0u, 1u, 1u };
        swArgs[1] = { 0u, 1u, 1u };

        auto *counters = reinterpret_cast<uint32_t *>(vfb.countersMapped);
        counters[0] = 0u;
        counters[1] = 0u;
        counters[2] = 0u;
        counters[3] = 0u;

        auto *p2Args = reinterpret_cast<DispatchIndirectCmd *>(vfb.pass2CullArgsMapped);
        p2Args[0] = { 0u, 1u, 1u };

        // Transition buffers -> COPY_DESTINATION / SHADER_RESOURCE_STORAGE
        {
            nri::BufferBarrierDesc pre[9] = {};
            pre[0] = { vfb.hwDrawArgsBuffer, { nri::AccessBits::NONE, nri::StageBits::ALL }, { nri::AccessBits::COPY_DESTINATION, nri::StageBits::COPY } };
            pre[1] = { vfb.swDispatchArgsBuffer, { nri::AccessBits::NONE, nri::StageBits::ALL }, { nri::AccessBits::COPY_DESTINATION, nri::StageBits::COPY } };
            pre[2] = { vfb.countersBuffer, { nri::AccessBits::NONE, nri::StageBits::ALL }, { nri::AccessBits::COPY_DESTINATION, nri::StageBits::COPY } };
            pre[3] = { vfb.pass2CullArgsBuffer, { nri::AccessBits::NONE, nri::StageBits::ALL }, { nri::AccessBits::COPY_DESTINATION, nri::StageBits::COPY } };
            pre[4] = { vfb.visibleHWBuffer, { nri::AccessBits::NONE, nri::StageBits::ALL }, { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER } };
            pre[5] = { vfb.visibleSWBuffer, { nri::AccessBits::NONE, nri::StageBits::ALL }, { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER } };
            pre[6] = { vfb.occludedBuffer, { nri::AccessBits::NONE, nri::StageBits::ALL }, { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER } };
            pre[7] = { vfb.pass2HWRemapBuffer, { nri::AccessBits::NONE, nri::StageBits::ALL }, { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER } };
            pre[8] = { vfb.pass2SWRemapBuffer, { nri::AccessBits::NONE, nri::StageBits::ALL }, { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER } };
            nri::BarrierDesc bd = {};
            bd.buffers = pre;
            bd.bufferNum = 9;
            nri.CmdBarrier(*cmd, bd);
        }

        nri.CmdCopyBuffer(*cmd, *vfb.hwDrawArgsBuffer, 0, *vfb.hwDrawArgsUpload, 0, 2 * sizeof(DrawIndirectCmd));
        nri.CmdCopyBuffer(*cmd, *vfb.swDispatchArgsBuffer, 0, *vfb.swDispatchArgsUpload, 0, 2 * sizeof(DispatchIndirectCmd));
        nri.CmdCopyBuffer(*cmd, *vfb.countersBuffer, 0, *vfb.countersUpload, 0, 4 * sizeof(uint32_t));
        nri.CmdCopyBuffer(*cmd, *vfb.pass2CullArgsBuffer, 0, *vfb.pass2CullArgsUpload, 0, sizeof(DispatchIndirectCmd));

        {
            nri::BufferBarrierDesc preDisp[4] = {};
            preDisp[0] = { vfb.hwDrawArgsBuffer, { nri::AccessBits::COPY_DESTINATION, nri::StageBits::COPY }, { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER } };
            preDisp[1] = { vfb.swDispatchArgsBuffer, { nri::AccessBits::COPY_DESTINATION, nri::StageBits::COPY }, { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER } };
            preDisp[2] = { vfb.countersBuffer, { nri::AccessBits::COPY_DESTINATION, nri::StageBits::COPY }, { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER } };
            preDisp[3] = { vfb.pass2CullArgsBuffer, { nri::AccessBits::COPY_DESTINATION, nri::StageBits::COPY }, { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER } };
            nri::BarrierDesc bd = {};
            bd.buffers = preDisp;
            bd.bufferNum = 4;
            nri.CmdBarrier(*cmd, bd);
        }

        const bool hizValid = useHiZ && m_HiZMaxTexture && m_HiZMaxTexture->GetShaderResourceView();
        nri::Descriptor *hizSRV = hizValid ? m_HiZMaxTexture->GetShaderResourceView() : nullptr;
        if (!hizSRV)
        {
            if (EnsureHiZResources(1, 1))
                hizSRV = m_HiZMaxTexture->GetShaderResourceView();
        }
        if (!hizSRV)
            return false;

        VGeomCullParams params = inParams;
        params.hizSize = hizValid ? glm::uvec2(m_HiZWidth, m_HiZHeight) : ((inParams.hizSize.x > 0u && inParams.hizSize.y > 0u) ? inParams.hizSize : glm::uvec2(1280u, 720u));
        params.maxHiZMip = hizValid ? (m_HiZMipCount > 0 ? m_HiZMipCount - 1u : 0u) : 0u;
        params.candidateCount = static_cast<uint32_t>(candidates.size());
        params.enableHiZ = hizValid ? 1u : 0u;
        params.passMode = 0u;
        params.twoPassHiZ = (hizValid && inParams.twoPassHiZ != 0u) ? 1u : 0u;
        params.maxVisibleHW = static_cast<uint32_t>(vfb.visibleCapacity);
        params.maxVisibleSW = static_cast<uint32_t>(vfb.visibleCapacity);
        params.maxOccluded = static_cast<uint32_t>(vfb.visibleCapacity);
        vfb.cullCB[0].SetData(&params, sizeof(params));

        VGeomBindingKey key{ poolGeneration, clusterHeaderSRV, objectBufferSRV, hizSRV, 0u };
        Ref<BindingSet> &bs = vfb.bindingSets[key];
        if (!bs || !bs->GetHandle())
        {
            BindingSetDesc bsDesc;
            bsDesc.AddItem(BindingSetItem::ConstantBuffer(0, vfb.cullCB[0].GetDescriptor()));
            bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(0, vfb.candidateSRV));
            bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(1, clusterHeaderSRV));
            bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(2, objectBufferSRV));
            bsDesc.AddItem(BindingSetItem::TextureSRV(3, hizSRV));
            bsDesc.AddItem(BindingSetItem::StructuredBufferUAV(0, vfb.visibleHWUAV));
            bsDesc.AddItem(BindingSetItem::StructuredBufferUAV(1, vfb.hwDrawArgsUAV));
            bsDesc.AddItem(BindingSetItem::StructuredBufferUAV(2, vfb.visibleSWUAV));
            bsDesc.AddItem(BindingSetItem::StructuredBufferUAV(3, vfb.swDispatchArgsUAV));
            bsDesc.AddItem(BindingSetItem::StructuredBufferUAV(4, vfb.occludedUAV));
            bsDesc.AddItem(BindingSetItem::StructuredBufferUAV(5, vfb.countersUAV));
            bsDesc.AddItem(BindingSetItem::StructuredBufferUAV(6, vfb.pass2HWRemapUAV));
            bsDesc.AddItem(BindingSetItem::StructuredBufferUAV(7, vfb.pass2SWRemapUAV));
            bsDesc.AddItem(BindingSetItem::StructuredBufferUAV(8, vfb.pass2CullArgsUAV));
            bs = BindingSet::Create("VGeom Cull P1", m_VGeomCullPipelineLayout, 0, bsDesc);
        }
        if (!bs || !bs->GetHandle())
            return false;

        nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::COMPUTE, *m_VGeomCullPipelineLayout);
        nri.CmdSetPipeline(*cmd, *m_VGeomCullPipeline);
        nri::SetDescriptorSetDesc dsDesc = { 0, bs->GetHandle(), nri::BindPoint::COMPUTE };
        nri.CmdSetDescriptorSet(*cmd, dsDesc);

        const uint32_t groups = static_cast<uint32_t>((candidates.size() + 63u) / 64u);
        nri.CmdDispatch(*cmd, { groups, 1u, 1u });

        {
            nri::BufferBarrierDesc post[7] = {};
            post[0] = { vfb.hwDrawArgsBuffer, { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER }, { nri::AccessBits::ARGUMENT_BUFFER, nri::StageBits::INDIRECT } };
            post[1] = { vfb.swDispatchArgsBuffer, { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER }, { nri::AccessBits::ARGUMENT_BUFFER, nri::StageBits::INDIRECT } };
            post[2] = { vfb.visibleHWBuffer, { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER }, { nri::AccessBits::SHADER_RESOURCE, nri::StageBits::VERTEX_SHADER | nri::StageBits::FRAGMENT_SHADER | nri::StageBits::COMPUTE_SHADER } };
            post[3] = { vfb.visibleSWBuffer, { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER }, { nri::AccessBits::SHADER_RESOURCE, nri::StageBits::VERTEX_SHADER | nri::StageBits::FRAGMENT_SHADER | nri::StageBits::COMPUTE_SHADER } };
            post[4] = { vfb.pass2CullArgsBuffer, { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER }, { nri::AccessBits::ARGUMENT_BUFFER, nri::StageBits::INDIRECT } };
            post[5] = { vfb.pass2HWRemapBuffer, { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER }, { nri::AccessBits::SHADER_RESOURCE, nri::StageBits::VERTEX_SHADER } };
            post[6] = { vfb.pass2SWRemapBuffer, { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER }, { nri::AccessBits::SHADER_RESOURCE, nri::StageBits::COMPUTE_SHADER } };
            nri::BarrierDesc bd = {};
            bd.buffers = post;
            bd.bufferNum = 7;
            nri.CmdBarrier(*cmd, bd);
        }

        return true;
    }

    bool GPUCuller::CullVirtualGeometryPass2(
        nri::CommandBuffer *cmd,
        uint32_t frameSlot,
        const VGeomCullParams &inParams,
        nri::Descriptor *clusterHeaderSRV,
        nri::Descriptor *objectBufferSRV,
        uint64_t poolGeneration)
    {
        IGN_PROFILE_FUNCTION();

        if (!cmd || !clusterHeaderSRV || !objectBufferSRV || !m_HiZMaxTexture || !m_HiZMaxTexture->GetShaderResourceView())
            return false;

        if (!m_VGeomCullPipeline || !m_VGeomCullPipelineLayout)
            return false;

        VGeomFrameBuffers &vfb = m_VGeomFrameBuffers[frameSlot % kFramesInFlight];
        if (!vfb.fixedInitialized || vfb.candidateCapacity == 0)
            return false;

        const auto &nri = DeviceManager::GetInstance()->GetCoreInterface();
        nri::Descriptor *hizSRV = m_HiZMaxTexture->GetShaderResourceView();

        VGeomCullParams params = inParams;
        params.hizSize = glm::uvec2(m_HiZWidth, m_HiZHeight);
        params.maxHiZMip = (m_HiZMipCount > 0) ? (m_HiZMipCount - 1u) : 0u;
        params.enableHiZ = 1u;
        params.passMode = 1u;
        params.twoPassHiZ = 0u;
        params.maxVisibleHW = static_cast<uint32_t>(vfb.visibleCapacity);
        params.maxVisibleSW = static_cast<uint32_t>(vfb.visibleCapacity);
        params.maxOccluded = static_cast<uint32_t>(vfb.visibleCapacity);
        vfb.cullCB[1].SetData(&params, sizeof(params));

        VGeomBindingKey key{ poolGeneration, clusterHeaderSRV, objectBufferSRV, hizSRV, 1u };
        Ref<BindingSet> &bs = vfb.bindingSets[key];
        if (!bs || !bs->GetHandle())
        {
            BindingSetDesc bsDesc;
            bsDesc.AddItem(BindingSetItem::ConstantBuffer(0, vfb.cullCB[1].GetDescriptor()));
            bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(0, vfb.candidateSRV));
            bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(1, clusterHeaderSRV));
            bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(2, objectBufferSRV));
            bsDesc.AddItem(BindingSetItem::TextureSRV(3, hizSRV));
            bsDesc.AddItem(BindingSetItem::StructuredBufferUAV(0, vfb.visibleHWUAV));
            bsDesc.AddItem(BindingSetItem::StructuredBufferUAV(1, vfb.hwDrawArgsUAV));
            bsDesc.AddItem(BindingSetItem::StructuredBufferUAV(2, vfb.visibleSWUAV));
            bsDesc.AddItem(BindingSetItem::StructuredBufferUAV(3, vfb.swDispatchArgsUAV));
            bsDesc.AddItem(BindingSetItem::StructuredBufferUAV(4, vfb.occludedUAV));
            bsDesc.AddItem(BindingSetItem::StructuredBufferUAV(5, vfb.countersUAV));
            bsDesc.AddItem(BindingSetItem::StructuredBufferUAV(6, vfb.pass2HWRemapUAV));
            bsDesc.AddItem(BindingSetItem::StructuredBufferUAV(7, vfb.pass2SWRemapUAV));
            bsDesc.AddItem(BindingSetItem::StructuredBufferUAV(8, vfb.pass2CullArgsUAV));
            bs = BindingSet::Create("VGeom Cull P2", m_VGeomCullPipelineLayout, 0, bsDesc);
        }
        if (!bs || !bs->GetHandle())
            return false;

        {
            nri::BufferBarrierDesc pre[8] = {};
            pre[0] = { vfb.hwDrawArgsBuffer, { nri::AccessBits::ARGUMENT_BUFFER, nri::StageBits::INDIRECT }, { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER } };
            pre[1] = { vfb.swDispatchArgsBuffer, { nri::AccessBits::ARGUMENT_BUFFER, nri::StageBits::INDIRECT }, { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER } };
            pre[2] = { vfb.visibleHWBuffer, { nri::AccessBits::SHADER_RESOURCE, nri::StageBits::VERTEX_SHADER | nri::StageBits::FRAGMENT_SHADER | nri::StageBits::COMPUTE_SHADER }, { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER } };
            pre[3] = { vfb.visibleSWBuffer, { nri::AccessBits::SHADER_RESOURCE, nri::StageBits::VERTEX_SHADER | nri::StageBits::FRAGMENT_SHADER | nri::StageBits::COMPUTE_SHADER }, { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER } };
            pre[4] = { vfb.occludedBuffer, { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER }, { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER } };
            pre[5] = { vfb.countersBuffer, { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER }, { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER } };
            pre[6] = { vfb.pass2HWRemapBuffer, { nri::AccessBits::SHADER_RESOURCE, nri::StageBits::VERTEX_SHADER }, { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER } };
            pre[7] = { vfb.pass2SWRemapBuffer, { nri::AccessBits::SHADER_RESOURCE, nri::StageBits::COMPUTE_SHADER }, { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER } };
            nri::BarrierDesc bd = {};
            bd.buffers = pre;
            bd.bufferNum = 8;
            nri.CmdBarrier(*cmd, bd);
        }

        nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::COMPUTE, *m_VGeomCullPipelineLayout);
        nri.CmdSetPipeline(*cmd, *m_VGeomCullPipeline);
        nri::SetDescriptorSetDesc dsDesc = { 0, bs->GetHandle(), nri::BindPoint::COMPUTE };
        nri.CmdSetDescriptorSet(*cmd, dsDesc);

        nri.CmdDispatchIndirect(*cmd, *vfb.pass2CullArgsBuffer, 0);

        {
            nri::BufferBarrierDesc post[6] = {};
            post[0] = { vfb.hwDrawArgsBuffer, { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER }, { nri::AccessBits::ARGUMENT_BUFFER, nri::StageBits::INDIRECT } };
            post[1] = { vfb.swDispatchArgsBuffer, { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER }, { nri::AccessBits::ARGUMENT_BUFFER, nri::StageBits::INDIRECT } };
            post[2] = { vfb.visibleHWBuffer, { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER }, { nri::AccessBits::SHADER_RESOURCE, nri::StageBits::VERTEX_SHADER | nri::StageBits::FRAGMENT_SHADER | nri::StageBits::COMPUTE_SHADER } };
            post[3] = { vfb.visibleSWBuffer, { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER }, { nri::AccessBits::SHADER_RESOURCE, nri::StageBits::VERTEX_SHADER | nri::StageBits::FRAGMENT_SHADER | nri::StageBits::COMPUTE_SHADER } };
            post[4] = { vfb.pass2HWRemapBuffer, { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER }, { nri::AccessBits::SHADER_RESOURCE, nri::StageBits::VERTEX_SHADER } };
            post[5] = { vfb.pass2SWRemapBuffer, { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER }, { nri::AccessBits::SHADER_RESOURCE, nri::StageBits::COMPUTE_SHADER } };
            nri::BarrierDesc bd = {};
            bd.buffers = post;
            bd.bufferNum = 6;
            nri.CmdBarrier(*cmd, bd);
        }

        return true;
    }

    nri::Buffer *GPUCuller::GetVGeomHWDrawArgsBuffer(uint32_t frameSlot) const
    {
        return m_VGeomFrameBuffers[frameSlot % kFramesInFlight].hwDrawArgsBuffer;
    }

    nri::Buffer *GPUCuller::GetVGeomSWDispatchArgsBuffer(uint32_t frameSlot) const
    {
        return m_VGeomFrameBuffers[frameSlot % kFramesInFlight].swDispatchArgsBuffer;
    }

    nri::Descriptor *GPUCuller::GetVGeomVisibleHWClustersSRV(uint32_t frameSlot) const
    {
        return m_VGeomFrameBuffers[frameSlot % kFramesInFlight].visibleHWSRV;
    }

    nri::Descriptor *GPUCuller::GetVGeomVisibleSWClustersSRV(uint32_t frameSlot) const
    {
        return m_VGeomFrameBuffers[frameSlot % kFramesInFlight].visibleSWSRV;
    }

    nri::Descriptor *GPUCuller::GetVGeomPass2HWRemapSRV(uint32_t frameSlot) const
    {
        return m_VGeomFrameBuffers[frameSlot % kFramesInFlight].pass2HWRemapSRV;
    }

    nri::Descriptor *GPUCuller::GetVGeomPass2SWRemapSRV(uint32_t frameSlot) const
    {
        return m_VGeomFrameBuffers[frameSlot % kFramesInFlight].pass2SWRemapSRV;
    }
}
