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
}
