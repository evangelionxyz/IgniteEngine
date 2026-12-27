// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"

#include "scgi_patch_cache.hpp"
#include "ignite/core/device/device_manager.hpp"
#include "ignite/core/profiler/profiler.hpp"
#include "ignite/graphics/binding_cache.hpp"
#include "ignite/graphics/gpu_upload_sync.hpp"
#include "ignite/graphics/shader.hpp"
#include "ignite/graphics/texture.hpp"
#include "ignite/scene/icamera.hpp"

#include <algorithm>
#include <cstring>

namespace ignite
{
    void SCGIPatchCache::CreateBuffer(GPUBuffer &out, uint64_t bytes, uint32_t stride, const char *name)
    {
        auto *dm = DeviceManager::GetInstance();
        if (!dm || !dm->GetDevice())
            return;
        const auto &nri = dm->GetCoreInterface();

        nri::BufferDesc bd{};
        bd.size = bytes;
        bd.structureStride = stride;
        bd.usage = nri::BufferUsageBits::SHADER_RESOURCE | nri::BufferUsageBits::SHADER_RESOURCE_STORAGE;
        if (nri.CreateCommittedBuffer(*dm->GetDevice(), nri::MemoryLocation::DEVICE, 1.0f, bd, out.buf) != nri::Result::SUCCESS)
            return;
        nri.SetDebugName(reinterpret_cast<nri::Object *>(out.buf), name);

        nri::BufferViewDesc sd{};
        sd.buffer = out.buf;
        sd.type = nri::BufferView::STRUCTURED_BUFFER;
        sd.size = bytes;
        sd.structureStride = stride;
        nri.CreateBufferView(sd, out.srv);

        nri::BufferViewDesc ud{};
        ud.buffer = out.buf;
        ud.type = nri::BufferView::STORAGE_STRUCTURED_BUFFER;
        ud.size = bytes;
        ud.structureStride = stride;
        nri.CreateBufferView(ud, out.uav);
    }

    void SCGIPatchCache::DestroyBuffer(GPUBuffer &b)
    {
        auto *dm = DeviceManager::GetInstance();
        if (dm && dm->GetDevice())
        {
            const auto &nri = dm->GetCoreInterface();
            if (b.srv) nri.DestroyDescriptor(b.srv);
            if (b.uav) nri.DestroyDescriptor(b.uav);
            if (b.buf) nri.DestroyBuffer(b.buf);
        }
        b = {};
    }

    SCGIPatchCache::~SCGIPatchCache()
    {
        Shutdown();
    }

    void SCGIPatchCache::Initialize()
    {
        if (m_Initialized)
            return;

        CreateBuffer(m_HashTable, uint64_t(kSCGIHashCapacity) * sizeof(SCGIPatchHashSlot), sizeof(SCGIPatchHashSlot), "[SCGI HashTable]");
        CreateBuffer(m_PatchMeta, uint64_t(kSCGIMaxPatches) * sizeof(SCGIPatchMeta), sizeof(SCGIPatchMeta), "[SCGI PatchMeta]");
        CreateBuffer(m_ActiveStamp, uint64_t(kSCGIMaxPatches) * sizeof(uint32_t), sizeof(uint32_t), "[SCGI ActiveStamp]");
        CreateBuffer(m_FreeStack, uint64_t(kSCGIMaxPatches) * sizeof(uint32_t), sizeof(uint32_t), "[SCGI FreeStack]");
        CreateBuffer(m_FreeCounter, 16u, sizeof(uint32_t), "[SCGI FreeCounter]");
        CreateBuffer(m_ActiveList, uint64_t(kSCGIMaxPatches) * sizeof(uint32_t), sizeof(uint32_t), "[SCGI ActiveList]");
        CreateBuffer(m_ActiveCount, 16u, sizeof(uint32_t), "[SCGI ActiveCount]");
        CreateBuffer(m_PatchSHRaw, uint64_t(kSCGIMaxPatches) * sizeof(SCGIPatchSHL1), sizeof(SCGIPatchSHL1), "[SCGI PatchSHRaw]");
        CreateBuffer(m_PatchSH[0], uint64_t(kSCGIMaxPatches) * sizeof(SCGIPatchSHL1), sizeof(SCGIPatchSHL1), "[SCGI PatchSH0]");
        CreateBuffer(m_PatchSH[1], uint64_t(kSCGIMaxPatches) * sizeof(SCGIPatchSHL1), sizeof(SCGIPatchSHL1), "[SCGI PatchSH1]");

        m_Initialized = (m_HashTable.buf && m_PatchMeta.buf && m_PatchSH[0].buf && m_PatchSH[1].buf);
        m_NeedsClear = true;
        m_NeedsSHClear = false;
        m_DefragCursor = 0u;
        m_CurrSHIndex = 0u;
    }

    void SCGIPatchCache::Shutdown()
    {
        auto *dm = DeviceManager::GetInstance();
        if (dm && dm->GetDevice())
        {
            GPUUploadSync::DeviceWaitIdle(dm->GetDevice());
            BindingCache::Clear();
            const auto &nri = dm->GetCoreInterface();
            if (m_ClearPipe) { nri.DestroyPipeline(m_ClearPipe); m_ClearPipe = nullptr; }
            if (m_AllocPipe) { nri.DestroyPipeline(m_AllocPipe); m_AllocPipe = nullptr; }
            if (m_DefragPipe) { nri.DestroyPipeline(m_DefragPipe); m_DefragPipe = nullptr; }
            auto dl = [&](nri::PipelineLayout *&pl)
            {
                if (pl) { BindingSet::OnPipelineLayoutDestroyed(pl); nri.DestroyPipelineLayout(pl); pl = nullptr; }
            };
            dl(m_ClearPL);
            dl(m_AllocPL);
            dl(m_DefragPL);
        }

        DestroyBuffer(m_HashTable);
        DestroyBuffer(m_PatchMeta);
        DestroyBuffer(m_ActiveStamp);
        DestroyBuffer(m_FreeStack);
        DestroyBuffer(m_FreeCounter);
        DestroyBuffer(m_ActiveList);
        DestroyBuffer(m_ActiveCount);
        DestroyBuffer(m_PatchSHRaw);
        DestroyBuffer(m_PatchSH[0]);
        DestroyBuffer(m_PatchSH[1]);

        for (auto &cb : m_ClearCBs) cb.reset();
        for (auto &cb : m_ClearActiveOnlyCBs) cb.reset();
        for (auto &cb : m_AllocCBs) cb.reset();
        for (auto &cb : m_DefragCBs) cb.reset();
        m_ClearShader.reset();
        m_AllocShader.reset();
        m_DefragShader.reset();
        m_Initialized = false;
    }

    void SCGIPatchCache::EnsurePipelines()
    {
        if (m_ClearPipe && m_AllocPipe && m_DefragPipe)
            return;
        auto *dm = DeviceManager::GetInstance();
        if (!dm || !dm->GetDevice())
            return;
        const auto &nri = dm->GetCoreInterface();
        nri::Device *device = dm->GetDevice();

        for (uint32_t i = 0; i < kCBSlots; ++i)
        {
            if (!m_ClearCBs[i]) m_ClearCBs[i] = ConstantBuffer::Create(sizeof(ClearCB), true, 1, "[SCGI PatchClearCB]");
            if (!m_ClearActiveOnlyCBs[i]) m_ClearActiveOnlyCBs[i] = ConstantBuffer::Create(sizeof(ClearCB), true, 1, "[SCGI ResetActiveCB]");
            if (!m_AllocCBs[i]) m_AllocCBs[i] = ConstantBuffer::Create(sizeof(AllocCB), true, 1, "[SCGI PatchAllocCB]");
            if (!m_DefragCBs[i]) m_DefragCBs[i] = ConstantBuffer::Create(sizeof(DefragCB), true, 1, "[SCGI PatchDefragCB]");
        }

        if (!m_ClearShader) m_ClearShader = Shader::Create("resources/shaders/scgi_patch_clear.compute.hlsl", UMBRA_SHADER_TYPE_COMPUTE, false);
        if (!m_AllocShader) m_AllocShader = Shader::Create("resources/shaders/scgi_patch_alloc.compute.hlsl", UMBRA_SHADER_TYPE_COMPUTE, false);
        if (!m_DefragShader) m_DefragShader = Shader::Create("resources/shaders/scgi_patch_defrag.compute.hlsl", UMBRA_SHADER_TYPE_COMPUTE, false);

        if (!m_ClearPL)
        {
            m_ClearLayout = {};
            m_ClearLayout.SetRegisterSpace(0)
                .SetVisibility(nri::StageBits::COMPUTE_SHADER)
                .AddItem(BindingLayoutItem::VolatileConstantBuffer(0))
                .AddItem(BindingLayoutItem::StructuredBufferUAV(0)) // HashTable
                .AddItem(BindingLayoutItem::StructuredBufferUAV(1)) // PatchMeta
                .AddItem(BindingLayoutItem::StructuredBufferUAV(2)) // ActiveStamp
                .AddItem(BindingLayoutItem::StructuredBufferUAV(3)) // FreeStack
                .AddItem(BindingLayoutItem::StructuredBufferUAV(4)) // FreeCounter
                .AddItem(BindingLayoutItem::StructuredBufferUAV(5)) // ActiveCount
                .AddItem(BindingLayoutItem::StructuredBufferUAV(6)) // PatchSH0
                .AddItem(BindingLayoutItem::StructuredBufferUAV(7)) // PatchSH1
                .AddItem(BindingLayoutItem::StructuredBufferUAV(8)); // PatchSHRaw
            m_ClearPL = m_ClearLayout.CreatePipelineLayout(nri::StageBits::COMPUTE_SHADER, device);
        }
        if (!m_AllocPL)
        {
            m_AllocLayout = {};
            m_AllocLayout.SetRegisterSpace(0)
                .SetVisibility(nri::StageBits::COMPUTE_SHADER)
                .AddItem(BindingLayoutItem::VolatileConstantBuffer(0))
                .AddItem(BindingLayoutItem::TextureSRV(0)) // Depth
                .AddItem(BindingLayoutItem::TextureSRV(1)) // Normal
                .AddItem(BindingLayoutItem::StructuredBufferUAV(0)) // HashTable
                .AddItem(BindingLayoutItem::StructuredBufferUAV(1)) // PatchMeta
                .AddItem(BindingLayoutItem::StructuredBufferUAV(2)) // ActiveStamp
                .AddItem(BindingLayoutItem::StructuredBufferUAV(3)) // ActiveList
                .AddItem(BindingLayoutItem::StructuredBufferUAV(4)) // ActiveCount
                .AddItem(BindingLayoutItem::StructuredBufferUAV(5)) // PatchSH0
                .AddItem(BindingLayoutItem::StructuredBufferUAV(6)) // PatchSH1
                .AddItem(BindingLayoutItem::StructuredBufferUAV(7)); // FreeCounter (bounce queue reset)
            m_AllocPL = m_AllocLayout.CreatePipelineLayout(nri::StageBits::COMPUTE_SHADER, device);
        }
        if (!m_DefragPL)
        {
            m_DefragLayout = {};
            m_DefragLayout.SetRegisterSpace(0)
                .SetVisibility(nri::StageBits::COMPUTE_SHADER)
                .AddItem(BindingLayoutItem::VolatileConstantBuffer(0))
                .AddItem(BindingLayoutItem::StructuredBufferUAV(0)) // HashTable
                .AddItem(BindingLayoutItem::StructuredBufferUAV(1)) // PatchMeta
                .AddItem(BindingLayoutItem::StructuredBufferUAV(2)) // FreeStack
                .AddItem(BindingLayoutItem::StructuredBufferUAV(3)) // FreeCounter
                .AddItem(BindingLayoutItem::StructuredBufferUAV(4)) // PatchSH0
                .AddItem(BindingLayoutItem::StructuredBufferUAV(5)) // PatchSH1
                .AddItem(BindingLayoutItem::StructuredBufferUAV(6)) // ActiveStamp
                .AddItem(BindingLayoutItem::StructuredBufferUAV(7)) // ActiveList
                .AddItem(BindingLayoutItem::StructuredBufferUAV(8)); // ActiveCount
            m_DefragPL = m_DefragLayout.CreatePipelineLayout(nri::StageBits::COMPUTE_SHADER, device);
        }

        auto mk = [&](nri::PipelineLayout *pl, const Ref<Shader> &sh, nri::Pipeline *&p)
        {
            if (!p && pl && sh && sh->IsValid())
            {
                nri::ComputePipelineDesc d{};
                d.pipelineLayout = pl;
                d.shader = sh->GetShaderDesc();
                nri.CreateComputePipeline(*device, d, p);
            }
        };
        mk(m_ClearPL, m_ClearShader, m_ClearPipe);
        mk(m_AllocPL, m_AllocShader, m_AllocPipe);
        mk(m_DefragPL, m_DefragShader, m_DefragPipe);
    }

    void SCGIPatchCache::ClearIfNeeded(nri::CommandBuffer *cmd)
    {
        if (!cmd || !m_Initialized)
            return;
        EnsurePipelines();
        if (!m_ClearPipe || !m_ClearPL)
            return;

        const auto &nri = DeviceManager::GetInstance()->GetCoreInterface();
        m_CBSlot = (m_CBSlot + 1u) % kCBSlots;
        const uint32_t clearMode = m_NeedsClear ? 1u : (m_NeedsSHClear ? 2u : 0u);
        const bool isBulkClear = (clearMode != 0u);

        Ref<ConstantBuffer> &cbObj = isBulkClear ? m_ClearCBs[m_CBSlot] : m_ClearActiveOnlyCBs[m_CBSlot];
        ClearCB cb{};
        cb.counts = glm::uvec4(kSCGIHashCapacity, kSCGIMaxPatches, clearMode, 0u);
        cbObj->SetData(&cb, sizeof(cb));

        BindingSetDesc bsDesc;
        bsDesc.AddItem(BindingSetItem::ConstantBuffer(0, cbObj->GetDescriptor()));
        bsDesc.AddItem(BindingSetItem::StructuredBufferUAV(0, m_HashTable.uav));
        bsDesc.AddItem(BindingSetItem::StructuredBufferUAV(1, m_PatchMeta.uav));
        bsDesc.AddItem(BindingSetItem::StructuredBufferUAV(2, m_ActiveStamp.uav));
        bsDesc.AddItem(BindingSetItem::StructuredBufferUAV(3, m_FreeStack.uav));
        bsDesc.AddItem(BindingSetItem::StructuredBufferUAV(4, m_FreeCounter.uav));
        bsDesc.AddItem(BindingSetItem::StructuredBufferUAV(5, m_ActiveCount.uav));
        bsDesc.AddItem(BindingSetItem::StructuredBufferUAV(6, m_PatchSH[0].uav));
        bsDesc.AddItem(BindingSetItem::StructuredBufferUAV(7, m_PatchSH[1].uav));
        bsDesc.AddItem(BindingSetItem::StructuredBufferUAV(8, m_PatchSHRaw.uav));

        Ref<BindingSet> bs = BindingCache::GetOrCreateBindingSet(bsDesc, m_ClearPL, 0,
            clearMode == 1u ? "SCGI PatchFullClear" : (clearMode == 2u ? "SCGI PatchSHClear" : "SCGI PatchResetCount"));
        if (bs && bs->GetHandle())
        {
            // Explicit barrier so Frame N+1 clears don't WAR-hazard against Frame N SRV reads (e.g., ScreenResolve / DebugView)
            {
                nri::BufferBarrierDesc preBbs[10]{};
                nri::Buffer *preBufs[10] = { m_HashTable.buf, m_PatchMeta.buf, m_ActiveStamp.buf, m_FreeStack.buf, m_FreeCounter.buf, m_ActiveList.buf, m_ActiveCount.buf, m_PatchSH[0].buf, m_PatchSH[1].buf, m_PatchSHRaw.buf };
                for (int i = 0; i < 10; ++i)
                {
                    preBbs[i].buffer = preBufs[i];
                    preBbs[i].before = { nri::AccessBits::SHADER_RESOURCE | nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER };
                    preBbs[i].after = { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER };
                }
                nri::BarrierDesc preBd{};
                preBd.buffers = preBbs;
                preBd.bufferNum = 10u;
                nri.CmdBarrier(*cmd, preBd);
            }

            nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::COMPUTE, *m_ClearPL);
            nri.CmdSetPipeline(*cmd, *m_ClearPipe);
            nri::SetDescriptorSetDesc s0 = { 0, bs->GetHandle(), nri::BindPoint::COMPUTE };
            nri.CmdSetDescriptorSet(*cmd, s0);
            nri.CmdDispatch(*cmd, { isBulkClear ? ((kSCGIHashCapacity + 63u) / 64u) : 1u, 1u, 1u });

            // Explicit UAV->UAV barrier before DispatchDefrag / DispatchAlloc
            nri::BufferBarrierDesc bbs[9]{};
            nri::Buffer *bufs[9] = { m_HashTable.buf, m_PatchMeta.buf, m_ActiveStamp.buf, m_FreeStack.buf, m_FreeCounter.buf, m_ActiveCount.buf, m_PatchSH[0].buf, m_PatchSH[1].buf, m_PatchSHRaw.buf };
            for (int i = 0; i < 9; ++i)
            {
                bbs[i].buffer = bufs[i];
                bbs[i].before = { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER };
                bbs[i].after = { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER };
            }
            nri::BarrierDesc bd{};
            bd.buffers = bbs;
            bd.bufferNum = 9u;
            nri.CmdBarrier(*cmd, bd);
        }

        m_NeedsClear = false;
        m_NeedsSHClear = false;
    }

    void SCGIPatchCache::DispatchAlloc(
        nri::CommandBuffer *cmd,
        const Ref<Texture> &depthTex,
        const Ref<Texture> &normalTex,
        ICamera *camera,
        const glm::mat4 &projection,
        uint32_t fullWidth,
        uint32_t fullHeight,
        uint32_t frameIndex,
        float baseHalfExtent,
        float baseCellSize,
        uint32_t activeCascades)
    {
        IGN_PROFILE_FUNCTION();
        if (!cmd || !m_Initialized || !camera || !depthTex || !normalTex)
            return;
        EnsurePipelines();
        if (!m_AllocPipe || !m_AllocPL)
            return;

        const uint32_t qW = std::max(1u, (fullWidth + 1u) / 2u);
        const uint32_t qH = std::max(1u, (fullHeight + 1u) / 2u);

        const uint32_t clampedCasc = std::clamp(activeCascades, 2u, kSCGINumCascades);

        AllocCB cb{};
        cb.projInv = glm::inverse(projection);
        cb.viewInv = glm::inverse(camera->GetView());
        cb.camPosAndHalfExtent = glm::vec4(camera->position, std::max(baseHalfExtent, 1.0f));
        cb.cellParams = glm::vec4(std::max(baseCellSize, 0.05f), 0.0f, 0.0f, 0.0f);
        cb.resAndQuarter = glm::uvec4(fullWidth, fullHeight, qW, qH);
        cb.frameAndCascades = glm::uvec4(clampedCasc, frameIndex, 0u, 0u);
        Ref<ConstantBuffer> &allocCB = m_AllocCBs[m_CBSlot];
        allocCB->SetData(&cb, sizeof(cb));

        BindingSetDesc bsDesc;
        bsDesc.AddItem(BindingSetItem::ConstantBuffer(0, allocCB->GetDescriptor()));
        bsDesc.AddItem(BindingSetItem::TextureSRV(0, depthTex->GetShaderResourceView()));
        bsDesc.AddItem(BindingSetItem::TextureSRV(1, normalTex->GetShaderResourceView()));
        bsDesc.AddItem(BindingSetItem::StructuredBufferUAV(0, m_HashTable.uav));
        bsDesc.AddItem(BindingSetItem::StructuredBufferUAV(1, m_PatchMeta.uav));
        bsDesc.AddItem(BindingSetItem::StructuredBufferUAV(2, m_ActiveStamp.uav));
        bsDesc.AddItem(BindingSetItem::StructuredBufferUAV(3, m_ActiveList.uav));
        bsDesc.AddItem(BindingSetItem::StructuredBufferUAV(4, m_ActiveCount.uav));
        bsDesc.AddItem(BindingSetItem::StructuredBufferUAV(5, m_PatchSH[0].uav));
        bsDesc.AddItem(BindingSetItem::StructuredBufferUAV(6, m_PatchSH[1].uav));
        bsDesc.AddItem(BindingSetItem::StructuredBufferUAV(7, m_FreeCounter.uav));

        const auto &nri = DeviceManager::GetInstance()->GetCoreInterface();
        Ref<BindingSet> bs = BindingCache::GetOrCreateBindingSet(bsDesc, m_AllocPL, 0, "SCGI PatchAlloc");
        if (bs && bs->GetHandle())
        {
            nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::COMPUTE, *m_AllocPL);
            nri.CmdSetPipeline(*cmd, *m_AllocPipe);
            nri::SetDescriptorSetDesc s0 = { 0, bs->GetHandle(), nri::BindPoint::COMPUTE };
            nri.CmdSetDescriptorSet(*cmd, s0);
            nri.CmdDispatch(*cmd, { (qW + 7u) / 8u, (qH + 7u) / 8u, 1u });

            // Barrier so Trace sees all allocated patches, active list, and defragged table
            nri::BufferBarrierDesc bbs[8]{};
            nri::Buffer *bufs[8] = { m_HashTable.buf, m_PatchMeta.buf, m_ActiveList.buf, m_ActiveCount.buf, m_PatchSH[0].buf, m_PatchSH[1].buf, m_FreeStack.buf, m_FreeCounter.buf };
            for (int i = 0; i < 8; ++i)
            {
                bbs[i].buffer = bufs[i];
                bbs[i].before = { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER };
                bbs[i].after = { nri::AccessBits::SHADER_RESOURCE | nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER };
            }
            nri::BarrierDesc bd{};
            bd.buffers = bbs;
            bd.bufferNum = 8u;
            nri.CmdBarrier(*cmd, bd);
        }
    }

    void SCGIPatchCache::DispatchDefrag(
        nri::CommandBuffer *cmd,
        const glm::vec3 &cameraPos,
        uint32_t frameIndex,
        float baseHalfExtent,
        uint32_t activeCascades,
        uint32_t defragBudget,
        uint32_t evictionFrames)
    {
        IGN_PROFILE_FUNCTION();
        if (!cmd || !m_Initialized || defragBudget == 0u)
            return;
        EnsurePipelines();
        if (!m_DefragPipe || !m_DefragPL)
            return;

        const uint32_t count = std::min(defragBudget, kSCGIHashCapacity);
        DefragCB cb{};
        cb.camPosAndHalfExtent = glm::vec4(cameraPos, std::max(baseHalfExtent, 1.0f));
        cb.params = glm::uvec4(m_DefragCursor, count, frameIndex, evictionFrames);
        cb.extra = glm::uvec4(std::clamp(activeCascades, 2u, kSCGINumCascades), kSCGIHashCapacity, 0u, 0u);
        Ref<ConstantBuffer> &defragCB = m_DefragCBs[m_CBSlot];
        defragCB->SetData(&cb, sizeof(cb));
        m_DefragCursor = (m_DefragCursor + count) % kSCGIHashCapacity;

        BindingSetDesc bsDesc;
        bsDesc.AddItem(BindingSetItem::ConstantBuffer(0, defragCB->GetDescriptor()));
        bsDesc.AddItem(BindingSetItem::StructuredBufferUAV(0, m_HashTable.uav));
        bsDesc.AddItem(BindingSetItem::StructuredBufferUAV(1, m_PatchMeta.uav));
        bsDesc.AddItem(BindingSetItem::StructuredBufferUAV(2, m_FreeStack.uav));
        bsDesc.AddItem(BindingSetItem::StructuredBufferUAV(3, m_FreeCounter.uav));
        bsDesc.AddItem(BindingSetItem::StructuredBufferUAV(4, m_PatchSH[0].uav));
        bsDesc.AddItem(BindingSetItem::StructuredBufferUAV(5, m_PatchSH[1].uav));
        bsDesc.AddItem(BindingSetItem::StructuredBufferUAV(6, m_ActiveStamp.uav));
        bsDesc.AddItem(BindingSetItem::StructuredBufferUAV(7, m_ActiveList.uav));
        bsDesc.AddItem(BindingSetItem::StructuredBufferUAV(8, m_ActiveCount.uav));

        const auto &nri = DeviceManager::GetInstance()->GetCoreInterface();
        Ref<BindingSet> bs = BindingCache::GetOrCreateBindingSet(bsDesc, m_DefragPL, 0, "SCGI PatchDefrag");
        if (bs && bs->GetHandle())
        {
            nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::COMPUTE, *m_DefragPL);
            nri.CmdSetPipeline(*cmd, *m_DefragPipe);
            nri::SetDescriptorSetDesc s0 = { 0, bs->GetHandle(), nri::BindPoint::COMPUTE };
            nri.CmdSetDescriptorSet(*cmd, s0);
            nri.CmdDispatch(*cmd, { (count + 63u) / 64u, 1u, 1u });

            // UAV->UAV barrier so DispatchAlloc immediately sees reclaimed slots & drained bounce patches
            nri::BufferBarrierDesc bbs[8]{};
            nri::Buffer *bufs[8] = {
                m_HashTable.buf, m_PatchMeta.buf, m_PatchSH[0].buf, m_PatchSH[1].buf,
                m_ActiveStamp.buf, m_ActiveList.buf, m_ActiveCount.buf, m_FreeCounter.buf
            };
            for (int i = 0; i < 8; ++i)
            {
                bbs[i].buffer = bufs[i];
                bbs[i].before = { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER };
                bbs[i].after = { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER };
            }
            nri::BarrierDesc bd{};
            bd.buffers = bbs;
            bd.bufferNum = 8u;
            nri.CmdBarrier(*cmd, bd);
        }
    }
}
