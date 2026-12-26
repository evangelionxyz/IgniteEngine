// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"

#include "surface_cache_lighting.hpp"
#include "global_sdf_clipmap.hpp"
#include "gpu_scene_buffer.hpp"
#include "surface_cache_atlas.hpp"
#include "ignite/core/device/device_manager.hpp"
#include "ignite/core/profiler/profiler.hpp"
#include "ignite/graphics/binding_cache.hpp"
#include "ignite/graphics/bindless_system.hpp"
#include "ignite/graphics/frame_context.hpp"
#include "ignite/graphics/gpu_upload_sync.hpp"
#include "ignite/graphics/objects/shadow_map.hpp"
#include "ignite/graphics/renderer.hpp"
#include "ignite/graphics/shader.hpp"
#include "ignite/graphics/texture.hpp"

#include <algorithm>
#include <cstring>
#include <unordered_set>

namespace ignite
{
    namespace
    {
        void TransitionTextureCompute(
            const nri::CoreInterface &nri,
            nri::CommandBuffer *cmd,
            const Ref<Texture> &tex,
            nri::Layout dstLayout,
            nri::AccessBits dstAccess)
        {
            if (!cmd || !tex || !tex->GetHandle())
                return;

            const nri::Layout curLayout = tex->GetCurrentLayout();
            const nri::AccessBits curAccess = tex->GetCurrentAccess();
            const nri::StageBits curStages = tex->GetCurrentStages();
            const nri::StageBits dstStages = nri::StageBits::COMPUTE_SHADER;

            const bool isWrite = (dstAccess & nri::AccessBits::SHADER_RESOURCE_STORAGE) != 0;
            if (!isWrite && curLayout == dstLayout && curAccess == dstAccess && curStages == dstStages)
                return;

            nri::TextureBarrierDesc b{};
            b.texture = tex->GetHandle();
            b.before = (curLayout == nri::Layout::UNDEFINED)
                ? nri::AccessLayoutStage{ nri::AccessBits::NONE, nri::Layout::UNDEFINED, nri::StageBits::NONE }
                : nri::AccessLayoutStage{ curAccess, curLayout, curStages };
            b.after = { dstAccess, dstLayout, dstStages };
            b.mipOffset = 0;
            b.mipNum = 1;
            b.layerOffset = 0;
            b.layerNum = 1;
            b.planes = nri::PlaneBits::ALL;

            nri::BarrierDesc bd{};
            bd.textures = &b;
            bd.textureNum = 1;
            nri.CmdBarrier(*cmd, bd);
            tex->SetCurrentState(dstLayout, dstAccess, dstStages);
        }

        void ExpandCardBlocks(
            uint32_t cardIndex,
            const GPUCardDesc &card,
            bool newlyCaptured,
            std::vector<SurfaceCacheBlockItem> &outFullBlocks,
            std::vector<SurfaceCacheBlockItem> &outRadiosityBlocks)
        {
            uint32_t tier = 0u, tileX = 0u, tileY = 0u;
            if (!UnpackAtlasPage(card.atlasPagePacked, tier, tileX, tileY))
                return;

            const uint32_t tileSize = TierToTileSize(tier);
            const uint32_t flags = newlyCaptured ? 1u : 0u;

            // 8x8 pixel blocks for direct & combine
            for (uint32_t oy = 0u; oy < tileSize; oy += 8u)
            {
                for (uint32_t ox = 0u; ox < tileSize; ox += 8u)
                {
                    if (outFullBlocks.size() >= SurfaceCacheLighting::kMaxFullBlocks)
                        break;
                    SurfaceCacheBlockItem item{};
                    item.cardIndex = cardIndex;
                    item.tileX = tileX;
                    item.tileY = tileY;
                    item.tileSize = tileSize;
                    item.localOffsetX = ox;
                    item.localOffsetY = oy;
                    item.flags = flags;
                    outFullBlocks.push_back(item);
                }
            }

            // 8x8 quarter-res probe blocks (each covers 32x32 texels: 8*4 = 32)
            const uint32_t probesPerAxis = std::max(tileSize / 4u, 1u);
            for (uint32_t py = 0u; py < probesPerAxis; py += 8u)
            {
                for (uint32_t px = 0u; px < probesPerAxis; px += 8u)
                {
                    if (outRadiosityBlocks.size() >= SurfaceCacheLighting::kMaxRadiosityBlocks)
                        break;
                    SurfaceCacheBlockItem item{};
                    item.cardIndex = cardIndex;
                    item.tileX = tileX;
                    item.tileY = tileY;
                    item.tileSize = tileSize;
                    item.localOffsetX = px;
                    item.localOffsetY = py;
                    item.flags = flags;
                    outRadiosityBlocks.push_back(item);
                }
            }
        }
    }

    SurfaceCacheLighting::SurfaceCacheLighting()
    {
        m_DirectLayout.SetRegisterSpace(0)
            .SetVisibility(nri::StageBits::COMPUTE_SHADER)
            .AddItem(BindingLayoutItem::VolatileConstantBuffer(0))
            .AddItem(BindingLayoutItem::VolatileConstantBuffer(1))
            .AddItem(BindingLayoutItem::VolatileConstantBuffer(2))
            .AddItem(BindingLayoutItem::VolatileConstantBuffer(3))
            .AddItem(BindingLayoutItem::StructuredBufferSRV(0))
            .AddItem(BindingLayoutItem::StructuredBufferSRV(1))
            .AddItem(BindingLayoutItem::TextureSRV(2))
            .AddItem(BindingLayoutItem::TextureUAV(0))
            .AddItem(BindingLayoutItem::Sampler(0))
            .AddItem(BindingLayoutItem::Sampler(1))
            .AddItem(BindingLayoutItem::Sampler(2));

        m_RadiosityLayout.SetRegisterSpace(0)
            .SetVisibility(nri::StageBits::COMPUTE_SHADER)
            .AddItem(BindingLayoutItem::VolatileConstantBuffer(0))
            .AddItem(BindingLayoutItem::StructuredBufferSRV(0))
            .AddItem(BindingLayoutItem::StructuredBufferSRV(1))
            .AddItem(BindingLayoutItem::StructuredBufferSRV(2))
            .AddItem(BindingLayoutItem::StructuredBufferSRV(3))
            .AddItem(BindingLayoutItem::StructuredBufferSRV(4))
            .AddItem(BindingLayoutItem::TextureUAV(0))
            .AddItem(BindingLayoutItem::Sampler(0))
            .AddItem(BindingLayoutItem::Sampler(1));

        m_CombineLayout.SetRegisterSpace(0)
            .SetVisibility(nri::StageBits::COMPUTE_SHADER)
            .AddItem(BindingLayoutItem::VolatileConstantBuffer(0))
            .AddItem(BindingLayoutItem::StructuredBufferSRV(0))
            .AddItem(BindingLayoutItem::TextureUAV(0));

        for (uint32_t i = 0u; i < kFramesInFlight; ++i)
        {
            m_DirectCBs[i] = ConstantBuffer::Create(sizeof(DirectCBData), true, 1, "[SCGI DirectCB]");
            m_DirectClearCBs[i] = ConstantBuffer::Create(sizeof(DirectCBData), true, 1, "[SCGI DirectClearCB]");
            m_RadiosityCBs[i] = ConstantBuffer::Create(sizeof(RadiosityCBData), true, 1, "[SCGI RadiosityCB]");
            m_RadiosityClearCBs[i] = ConstantBuffer::Create(sizeof(RadiosityCBData), true, 1, "[SCGI RadiosityClearCB]");
            m_CombineCBs[i] = ConstantBuffer::Create(sizeof(CombineCBData), true, 1, "[SCGI CombineCB]");
            m_CombineClearCBs[i] = ConstantBuffer::Create(sizeof(CombineCBData), true, 1, "[SCGI CombineClearCB]");
        }

        m_DirectShader = Shader::Create("resources/shaders/gi_sc_direct.compute.hlsl", UMBRA_SHADER_TYPE_COMPUTE, false);
        m_RadiosityShader = Shader::Create("resources/shaders/gi_sc_radiosity.compute.hlsl", UMBRA_SHADER_TYPE_COMPUTE, false);
        m_CombineShader = Shader::Create("resources/shaders/gi_sc_combine.compute.hlsl", UMBRA_SHADER_TYPE_COMPUTE, false);

        auto *dm = DeviceManager::GetInstance();
        if (dm && dm->GetDevice())
        {
            const auto &nri = dm->GetCoreInterface();
            nri::SamplerDesc sd{};
            sd.filters = { nri::Filter::LINEAR, nri::Filter::LINEAR, nri::Filter::LINEAR };
            sd.addressModes = { nri::AddressMode::CLAMP_TO_EDGE, nri::AddressMode::CLAMP_TO_EDGE, nri::AddressMode::CLAMP_TO_EDGE };
            sd.mipMax = 1.0f;
            nri.CreateSampler(*dm->GetDevice(), sd, m_LinearClampSampler);

            sd.addressModes = { nri::AddressMode::REPEAT, nri::AddressMode::REPEAT, nri::AddressMode::REPEAT };
            nri.CreateSampler(*dm->GetDevice(), sd, m_LinearWrapSampler);

            sd.filters = { nri::Filter::LINEAR, nri::Filter::LINEAR, nri::Filter::NEAREST };
            sd.addressModes = { nri::AddressMode::CLAMP_TO_EDGE, nri::AddressMode::CLAMP_TO_EDGE, nri::AddressMode::CLAMP_TO_EDGE };
            nri.CreateSampler(*dm->GetDevice(), sd, m_ShadowSampler);
        }
    }

    SurfaceCacheLighting::~SurfaceCacheLighting()
    {
        Shutdown();
    }

    void SurfaceCacheLighting::Shutdown()
    {
        auto *dm = DeviceManager::GetInstance();
        if (dm && dm->GetDevice())
        {
            GPUUploadSync::DeviceWaitIdle(dm->GetDevice());
            const auto &nri = dm->GetCoreInterface();
            auto destroyPipe = [&](nri::Pipeline *&p)
            {
                if (p) { nri.DestroyPipeline(p); p = nullptr; }
            };
            auto destroyLayout = [&](nri::PipelineLayout *&pl)
            {
                if (pl) { BindingSet::OnPipelineLayoutDestroyed(pl); nri.DestroyPipelineLayout(pl); pl = nullptr; }
            };

            destroyPipe(m_DirectPipeline);
            destroyPipe(m_RadiosityPipeline);
            destroyPipe(m_CombinePipeline);
            destroyLayout(m_DirectPipelineLayout);
            destroyLayout(m_RadiosityPipelineLayout);
            destroyLayout(m_CombinePipelineLayout);

            if (m_LinearClampSampler) { nri.DestroyDescriptor(m_LinearClampSampler); m_LinearClampSampler = nullptr; }
            if (m_LinearWrapSampler) { nri.DestroyDescriptor(m_LinearWrapSampler); m_LinearWrapSampler = nullptr; }
            if (m_ShadowSampler) { nri.DestroyDescriptor(m_ShadowSampler); m_ShadowSampler = nullptr; }
        }

        for (auto &fw : m_FrameWork)
        {
            DestroyUploadBuffer(fw.fullBlocks);
            DestroyUploadBuffer(fw.radiosityBlocks);
            fw.fullBlockCount = 0u;
            fw.radiosityBlockCount = 0u;
        }

        for (uint32_t i = 0u; i < kFramesInFlight; ++i)
        {
            m_DirectCBs[i].reset();
            m_DirectClearCBs[i].reset();
            m_RadiosityCBs[i].reset();
            m_RadiosityClearCBs[i].reset();
            m_CombineCBs[i].reset();
            m_CombineClearCBs[i].reset();
        }
        m_DirectShader.reset();
        m_RadiosityShader.reset();
        m_CombineShader.reset();
    }

    void SurfaceCacheLighting::Reset()
    {
        m_RoundRobinCursor = 0u;
        for (auto &fw : m_FrameWork)
        {
            fw.fullBlockCount = 0u;
            fw.radiosityBlockCount = 0u;
        }
    }

    void SurfaceCacheLighting::DestroyUploadBuffer(UploadBlockBuffer &buf)
    {
        auto *dm = DeviceManager::GetInstance();
        if (dm && dm->GetDevice())
        {
            const auto &nri = dm->GetCoreInterface();
            if (buf.mapped && buf.buffer) nri.UnmapBuffer(*buf.buffer);
            if (buf.srv) nri.DestroyDescriptor(buf.srv);
            if (buf.buffer) nri.DestroyBuffer(buf.buffer);
        }
        buf = {};
    }

    bool SurfaceCacheLighting::EnsureUploadBuffer(UploadBlockBuffer &buf, uint32_t count, const char *debugName)
    {
        const uint32_t needed = std::max(count, 64u);
        if (buf.buffer && buf.srv && buf.mapped && buf.capacity >= needed)
            return true;

        auto *dm = DeviceManager::GetInstance();
        if (!dm || !dm->GetDevice())
            return false;

        if (buf.buffer)
        {
            GPUUploadSync::DeviceWaitIdle(dm->GetDevice());
            BindingCache::Clear();
            DestroyUploadBuffer(buf);
        }

        const uint32_t cap = std::max(needed, buf.capacity * 2u);
        const uint64_t bytes = static_cast<uint64_t>(cap) * sizeof(SurfaceCacheBlockItem);
        const auto &nri = dm->GetCoreInterface();

        nri::BufferDesc bd{};
        bd.size = bytes;
        bd.structureStride = sizeof(SurfaceCacheBlockItem);
        bd.usage = nri::BufferUsageBits::SHADER_RESOURCE;
        if (nri.CreateCommittedBuffer(*dm->GetDevice(), nri::MemoryLocation::HOST_UPLOAD, 1.0f, bd, buf.buffer) != nri::Result::SUCCESS)
            return false;
        nri.SetDebugName(reinterpret_cast<nri::Object *>(buf.buffer), debugName);

        nri::BufferViewDesc vd{};
        vd.buffer = buf.buffer;
        vd.type = nri::BufferView::STRUCTURED_BUFFER;
        vd.size = bytes;
        vd.structureStride = sizeof(SurfaceCacheBlockItem);
        if (nri.CreateBufferView(vd, buf.srv) != nri::Result::SUCCESS)
            return false;

        buf.mapped = static_cast<uint8_t *>(nri.MapBuffer(*buf.buffer, 0, bytes));
        buf.capacity = cap;
        return buf.mapped != nullptr;
    }

    void SurfaceCacheLighting::EnsurePipelines()
    {
        auto *dm = DeviceManager::GetInstance();
        if (!dm || !dm->GetDevice())
            return;
        const auto &nri = dm->GetCoreInterface();
        nri::Device *device = dm->GetDevice();
        const BindingLayoutDesc bindlessLayout = BindlessSystem::GetBindingLayout();

        auto ensure = [&](const BindingLayoutDesc &set0, const Ref<Shader> &shader,
            nri::PipelineLayout *&pl, nri::Pipeline *&pipe)
        {
            if (!pl)
            {
                pl = BindingLayoutDesc::CreatePipelineLayout({ set0, bindlessLayout }, nri::StageBits::ALL, device);
            }
            if (!pipe && pl && shader && shader->IsValid())
            {
                nri::ComputePipelineDesc desc{};
                desc.pipelineLayout = pl;
                desc.shader = shader->GetShaderDesc();
                nri.CreateComputePipeline(*device, desc, pipe);
            }
        };

        ensure(m_DirectLayout, m_DirectShader, m_DirectPipelineLayout, m_DirectPipeline);
        ensure(m_RadiosityLayout, m_RadiosityShader, m_RadiosityPipelineLayout, m_RadiosityPipeline);
        ensure(m_CombineLayout, m_CombineShader, m_CombinePipelineLayout, m_CombinePipeline);
    }

    void SurfaceCacheLighting::BuildTileBlockLists(
        const std::vector<GPUCardDesc> &cards,
        const std::vector<uint32_t> &newlyCapturedCards,
        uint32_t maxTilesPerFrame,
        uint32_t &inOutRoundRobinCursor,
        std::vector<SurfaceCacheBlockItem> &outFullBlocks,
        std::vector<SurfaceCacheBlockItem> &outRadiosityBlocks)
    {
        outFullBlocks.clear();
        outRadiosityBlocks.clear();

        if (cards.empty() || maxTilesPerFrame == 0u)
            return;

        std::unordered_set<uint32_t> added;
        uint32_t tilesAdded = 0u;

        // Priority 1: newly captured resident cards (flagged to reset radiosity temporal history)
        for (uint32_t cardIdx : newlyCapturedCards)
        {
            if (tilesAdded >= maxTilesPerFrame)
                break;
            if (cardIdx >= cards.size() || !added.insert(cardIdx).second)
                continue;
            const GPUCardDesc &card = cards[cardIdx];
            if ((card.atlasPagePacked & (1u << 31)) == 0u)
                continue;
            ExpandCardBlocks(cardIdx, card, true, outFullBlocks, outRadiosityBlocks);
            ++tilesAdded;
        }

        // Priority 2: round-robin sweep across resident cards
        const uint32_t cardCount = static_cast<uint32_t>(cards.size());
        uint32_t cursor = inOutRoundRobinCursor % cardCount;
        uint32_t checked = 0u;
        while (tilesAdded < maxTilesPerFrame && checked < cardCount)
        {
            const uint32_t cardIdx = cursor;
            cursor = (cursor + 1u) % cardCount;
            ++checked;

            if (added.contains(cardIdx))
                continue;
            const GPUCardDesc &card = cards[cardIdx];
            if ((card.atlasPagePacked & (1u << 31)) == 0u)
                continue;

            ExpandCardBlocks(cardIdx, card, false, outFullBlocks, outRadiosityBlocks);
            added.insert(cardIdx);
            ++tilesAdded;
        }

        inOutRoundRobinCursor = cursor;
    }

    void SurfaceCacheLighting::PrepareWorkItems(
        const GPUSceneBuffer &gpuScene,
        const SurfaceCacheAtlas &atlas,
        uint32_t maxTilesPerFrame,
        uint32_t frameSlot)
    {
        FrameWorkBuffers &fw = m_FrameWork[frameSlot % kFramesInFlight];
        BuildTileBlockLists(
            gpuScene.GetCards(),
            atlas.GetLastCapturedCardIndices(),
            maxTilesPerFrame,
            m_RoundRobinCursor,
            m_ScratchFullBlocks,
            m_ScratchRadiosityBlocks);

        fw.fullBlockCount = static_cast<uint32_t>(m_ScratchFullBlocks.size());
        fw.radiosityBlockCount = static_cast<uint32_t>(m_ScratchRadiosityBlocks.size());

        if (EnsureUploadBuffer(fw.fullBlocks, std::max(fw.fullBlockCount, 1u), "[SCGI FullBlocks]"))
        {
            if (fw.fullBlockCount > 0u)
                std::memcpy(fw.fullBlocks.mapped, m_ScratchFullBlocks.data(), fw.fullBlockCount * sizeof(SurfaceCacheBlockItem));
        }
        if (EnsureUploadBuffer(fw.radiosityBlocks, std::max(fw.radiosityBlockCount, 1u), "[SCGI RadiosityBlocks]"))
        {
            if (fw.radiosityBlockCount > 0u)
                std::memcpy(fw.radiosityBlocks.mapped, m_ScratchRadiosityBlocks.data(), fw.radiosityBlockCount * sizeof(SurfaceCacheBlockItem));
        }
    }

    void SurfaceCacheLighting::DispatchDirect(
        nri::CommandBuffer *cmd,
        SurfaceCacheAtlas &atlas,
        const GPUSceneBuffer &gpuScene,
        const GlobalSDFClipmap &globalSDF,
        const Scene_GPUData &sceneData,
        const GI_GPUData &giData,
        FrameContext *frameContext,
        CascadedShadowMap *csm,
        uint32_t localShadowRes,
        uint32_t shadowQualityLevel,
        uint64_t frameIndex,
        uint32_t frameSlot,
        bool clearAll)
    {
        IGN_PROFILE_FUNCTION();
        if (!cmd || !frameContext || !gpuScene.HasGPUBuffers(frameSlot))
            return;

        Ref<Texture> directTex = atlas.GetDirectLightAtlas();
        Ref<Texture> normalTex = atlas.GetNormalAtlas();
        Ref<Texture> depthTex = atlas.GetDepthAtlas();
        if (!directTex || !directTex->GetHandle() || !normalTex || !depthTex)
            return;

        EnsurePipelines();
        const uint32_t slotIdx = frameSlot % kFramesInFlight;
        FrameWorkBuffers &fw = m_FrameWork[slotIdx];
        if (!m_DirectPipeline || !m_DirectPipelineLayout || !fw.fullBlocks.srv)
            return;
        if (!clearAll && fw.fullBlockCount == 0u)
            return;

        Ref<Texture> csmTex = csm ? csm->GetDepthTexture(frameContext->frameIndexInFlight) : nullptr;
        nri::Descriptor *csmSRV = (csmTex && csmTex->GetHandle()) ? csmTex->GetArrayShaderResourceView() : nullptr;
        const bool hasCSM = (csmSRV != nullptr && csm && csm->GetGPUData().shadowStrength > 0.001f);
        if (!csmSRV)
        {
            if (Ref<Texture> fallback = Renderer::GetWhiteTexture())
                csmSRV = fallback->GetArrayShaderResourceView();
        }
        if (!csmSRV)
            return;

        const auto &nri = DeviceManager::GetInstance()->GetCoreInterface();
        const uint32_t atlasSize = atlas.GetAtlasSize();

        TransitionTextureCompute(nri, cmd, directTex, nri::Layout::SHADER_RESOURCE_STORAGE, nri::AccessBits::SHADER_RESOURCE_STORAGE);

        nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::COMPUTE, *m_DirectPipelineLayout);
        nri.CmdSetPipeline(*cmd, *m_DirectPipeline);
        if (nri::DescriptorSet *bindlessSet = BindlessSystem::GetDescriptorSet())
        {
            nri::SetDescriptorSetDesc set1Desc = { 1, bindlessSet, nri::BindPoint::COMPUTE };
            nri.CmdSetDescriptorSet(*cmd, set1Desc);
        }

        auto runDispatch = [&](bool isClear, const Ref<ConstantBuffer> &cbObj, const char *label)
        {
            DirectCBData cb{};
            cb.sdf = globalSDF.GetParamsGPU();
            cb.sunColor = sceneData.sunColor;
            cb.sunDirection = sceneData.sunDirection;
            cb.lightCounts = glm::ivec4(
                sceneData.numPointLights,
                sceneData.numSpotLights,
                giData.bakePointShadowCubeArrayIndex,
                giData.dynamicPointShadowCubeArrayIndex);
            cb.atlasIndices = glm::uvec4(
                normalTex->GetBindlessIndex(),
                depthTex->GetBindlessIndex(),
                atlasSize,
                isClear ? 1u : 0u);
            cb.shadowParams = glm::uvec4(
                localShadowRes,
                shadowQualityLevel,
                hasCSM ? 1u : 0u,
                static_cast<uint32_t>(frameIndex));
            cbObj->SetData(&cb, sizeof(cb));

            BindingSetDesc bsDesc;
            bsDesc.AddItem(BindingSetItem::ConstantBuffer(0, cbObj->GetDescriptor()));
            bsDesc.AddItem(BindingSetItem::ConstantBuffer(1, frameContext->csmBuffer.GetDescriptor()));
            bsDesc.AddItem(BindingSetItem::ConstantBuffer(2, frameContext->pointLightBuffer.GetDescriptor()));
            bsDesc.AddItem(BindingSetItem::ConstantBuffer(3, frameContext->spotLightBuffer.GetDescriptor()));
            bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(0, gpuScene.GetCardSRV(frameSlot)));
            bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(1, fw.fullBlocks.srv));
            bsDesc.AddItem(BindingSetItem::TextureSRV(2, csmSRV));
            bsDesc.AddItem(BindingSetItem::TextureUAV(0, directTex->GetStorageView(0)));
            bsDesc.AddItem(BindingSetItem::Sampler(0, m_LinearClampSampler));
            bsDesc.AddItem(BindingSetItem::Sampler(1, m_LinearWrapSampler));
            bsDesc.AddItem(BindingSetItem::Sampler(2, m_ShadowSampler));

            Ref<BindingSet> bs = BindingCache::GetOrCreateBindingSet(bsDesc, m_DirectPipelineLayout, 0, label);
            if (bs && bs->GetHandle())
            {
                nri::SetDescriptorSetDesc set0Desc = { 0, bs->GetHandle(), nri::BindPoint::COMPUTE };
                nri.CmdSetDescriptorSet(*cmd, set0Desc);
                if (isClear)
                {
                    const uint32_t groups = (atlasSize + 7u) / 8u;
                    nri.CmdDispatch(*cmd, { groups, groups, 1u });
                }
                else
                {
                    nri.CmdDispatch(*cmd, { fw.fullBlockCount, 1u, 1u });
                }
            }
        };

        if (clearAll)
        {
            runDispatch(true, m_DirectClearCBs[slotIdx], "SCGI Direct Clear");
            if (fw.fullBlockCount > 0u)
            {
                nri::TextureBarrierDesc uavBarrier{};
                uavBarrier.texture = directTex->GetHandle();
                uavBarrier.before = { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::Layout::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER };
                uavBarrier.after = uavBarrier.before;
                uavBarrier.mipNum = 1;
                uavBarrier.layerNum = 1;
                uavBarrier.planes = nri::PlaneBits::ALL;
                nri::BarrierDesc bd{};
                bd.textures = &uavBarrier;
                bd.textureNum = 1;
                nri.CmdBarrier(*cmd, bd);
            }
        }
        if (fw.fullBlockCount > 0u)
        {
            runDispatch(false, m_DirectCBs[slotIdx], "SCGI Direct Light");
        }

        TransitionTextureCompute(nri, cmd, directTex, nri::Layout::SHADER_RESOURCE, nri::AccessBits::SHADER_RESOURCE);
    }

    void SurfaceCacheLighting::DispatchRadiosity(
        nri::CommandBuffer *cmd,
        SurfaceCacheAtlas &atlas,
        const GPUSceneBuffer &gpuScene,
        const GlobalSDFClipmap &globalSDF,
        const GI_GPUData &giData,
        int32_t enableIBL,
        uint32_t raysPerProbe,
        uint64_t frameIndex,
        uint32_t frameSlot,
        bool clearAll)
    {
        IGN_PROFILE_FUNCTION();
        if (!cmd || !gpuScene.HasGPUBuffers(frameSlot))
            return;

        Ref<Texture> indirectTex = atlas.GetIndirectLightAtlas();
        Ref<Texture> finalRadTex = atlas.GetFinalRadianceAtlas();
        Ref<Texture> normalTex = atlas.GetNormalAtlas();
        Ref<Texture> depthTex = atlas.GetDepthAtlas();
        if (!indirectTex || !indirectTex->GetHandle() || !finalRadTex || !normalTex || !depthTex)
            return;

        EnsurePipelines();
        const uint32_t slotIdx = frameSlot % kFramesInFlight;
        FrameWorkBuffers &fw = m_FrameWork[slotIdx];
        if (!m_RadiosityPipeline || !m_RadiosityPipelineLayout || !fw.radiosityBlocks.srv)
            return;
        if (!clearAll && fw.radiosityBlockCount == 0u)
            return;

        const auto &nri = DeviceManager::GetInstance()->GetCoreInterface();
        const uint32_t atlasSize = atlas.GetAtlasSize();

        TransitionTextureCompute(nri, cmd, indirectTex, nri::Layout::SHADER_RESOURCE_STORAGE, nri::AccessBits::SHADER_RESOURCE_STORAGE);

        nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::COMPUTE, *m_RadiosityPipelineLayout);
        nri.CmdSetPipeline(*cmd, *m_RadiosityPipeline);
        if (nri::DescriptorSet *bindlessSet = BindlessSystem::GetDescriptorSet())
        {
            nri::SetDescriptorSetDesc set1Desc = { 1, bindlessSet, nri::BindPoint::COMPUTE };
            nri.CmdSetDescriptorSet(*cmd, set1Desc);
        }

        auto runDispatch = [&](bool isClear, const Ref<ConstantBuffer> &cbObj, const char *label)
        {
            RadiosityCBData cb{};
            cb.sdf = globalSDF.GetParamsGPU();
            cb.terrain = gpuScene.GetTerrainDesc();
            for (int i = 0; i < 9; ++i)
                cb.skySH[i] = giData.skySH[i];
            cb.skyParams = glm::ivec4(
                giData.skyPrefilterCubeIndex,
                giData.skyPrefilterMipCount,
                (enableIBL != 0 && (giData.skyPrefilterCubeIndex >= 0 || giData.skySH[0].w > 0.5f)) ? 1 : 0,
                static_cast<int32_t>(std::clamp(raysPerProbe, 1u, 8u)));
            cb.atlasIndices = glm::uvec4(
                normalTex->GetBindlessIndex(),
                depthTex->GetBindlessIndex(),
                finalRadTex->GetBindlessIndex(),
                atlasSize);
            cb.miscParams = glm::uvec4(isClear ? 1u : 0u, static_cast<uint32_t>(frameIndex), 0u, 0u);
            cbObj->SetData(&cb, sizeof(cb));

            BindingSetDesc bsDesc;
            bsDesc.AddItem(BindingSetItem::ConstantBuffer(0, cbObj->GetDescriptor()));
            bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(0, gpuScene.GetInstanceSRV(frameSlot)));
            bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(1, gpuScene.GetCardSRV(frameSlot)));
            bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(2, gpuScene.GetSpatialCellSRV(frameSlot)));
            bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(3, gpuScene.GetCellIndexSRV(frameSlot)));
            bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(4, fw.radiosityBlocks.srv));
            bsDesc.AddItem(BindingSetItem::TextureUAV(0, indirectTex->GetStorageView(0)));
            bsDesc.AddItem(BindingSetItem::Sampler(0, m_LinearClampSampler));
            bsDesc.AddItem(BindingSetItem::Sampler(1, m_LinearWrapSampler));

            Ref<BindingSet> bs = BindingCache::GetOrCreateBindingSet(bsDesc, m_RadiosityPipelineLayout, 0, label);
            if (bs && bs->GetHandle())
            {
                nri::SetDescriptorSetDesc set0Desc = { 0, bs->GetHandle(), nri::BindPoint::COMPUTE };
                nri.CmdSetDescriptorSet(*cmd, set0Desc);
                if (isClear)
                {
                    const uint32_t groups = (atlasSize + 7u) / 8u;
                    nri.CmdDispatch(*cmd, { groups, groups, 1u });
                }
                else
                {
                    nri.CmdDispatch(*cmd, { fw.radiosityBlockCount, 1u, 1u });
                }
            }
        };

        if (clearAll)
        {
            runDispatch(true, m_RadiosityClearCBs[slotIdx], "SCGI Radiosity Clear");
            if (fw.radiosityBlockCount > 0u)
            {
                nri::TextureBarrierDesc uavBarrier{};
                uavBarrier.texture = indirectTex->GetHandle();
                uavBarrier.before = { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::Layout::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER };
                uavBarrier.after = uavBarrier.before;
                uavBarrier.mipNum = 1;
                uavBarrier.layerNum = 1;
                uavBarrier.planes = nri::PlaneBits::ALL;
                nri::BarrierDesc bd{};
                bd.textures = &uavBarrier;
                bd.textureNum = 1;
                nri.CmdBarrier(*cmd, bd);
            }
        }
        if (fw.radiosityBlockCount > 0u)
        {
            runDispatch(false, m_RadiosityCBs[slotIdx], "SCGI Radiosity");
        }

        TransitionTextureCompute(nri, cmd, indirectTex, nri::Layout::SHADER_RESOURCE, nri::AccessBits::SHADER_RESOURCE);
    }

    void SurfaceCacheLighting::DispatchCombine(
        nri::CommandBuffer *cmd,
        SurfaceCacheAtlas &atlas,
        uint32_t frameSlot,
        bool clearAll)
    {
        IGN_PROFILE_FUNCTION();
        if (!cmd)
            return;

        Ref<Texture> finalRadTex = atlas.GetFinalRadianceAtlas();
        Ref<Texture> albedoTex = atlas.GetAlbedoAtlas();
        Ref<Texture> emissiveTex = atlas.GetEmissiveAtlas();
        Ref<Texture> depthTex = atlas.GetDepthAtlas();
        Ref<Texture> directTex = atlas.GetDirectLightAtlas();
        Ref<Texture> indirectTex = atlas.GetIndirectLightAtlas();
        if (!finalRadTex || !finalRadTex->GetHandle() || !albedoTex || !emissiveTex || !depthTex || !directTex || !indirectTex)
            return;

        EnsurePipelines();
        const uint32_t slotIdx = frameSlot % kFramesInFlight;
        FrameWorkBuffers &fw = m_FrameWork[slotIdx];
        if (!m_CombinePipeline || !m_CombinePipelineLayout || !fw.fullBlocks.srv)
            return;
        if (!clearAll && fw.fullBlockCount == 0u)
            return;

        const auto &nri = DeviceManager::GetInstance()->GetCoreInterface();
        const uint32_t atlasSize = atlas.GetAtlasSize();

        TransitionTextureCompute(nri, cmd, finalRadTex, nri::Layout::SHADER_RESOURCE_STORAGE, nri::AccessBits::SHADER_RESOURCE_STORAGE);

        nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::COMPUTE, *m_CombinePipelineLayout);
        nri.CmdSetPipeline(*cmd, *m_CombinePipeline);
        if (nri::DescriptorSet *bindlessSet = BindlessSystem::GetDescriptorSet())
        {
            nri::SetDescriptorSetDesc set1Desc = { 1, bindlessSet, nri::BindPoint::COMPUTE };
            nri.CmdSetDescriptorSet(*cmd, set1Desc);
        }

        auto runDispatch = [&](bool isClear, const Ref<ConstantBuffer> &cbObj, const char *label)
        {
            CombineCBData cb{};
            cb.atlasIndices0 = glm::uvec4(
                albedoTex->GetBindlessIndex(),
                emissiveTex->GetBindlessIndex(),
                depthTex->GetBindlessIndex(),
                directTex->GetBindlessIndex());
            cb.atlasIndices1 = glm::uvec4(
                indirectTex->GetBindlessIndex(),
                atlasSize,
                isClear ? 1u : 0u,
                0u);
            cbObj->SetData(&cb, sizeof(cb));

            BindingSetDesc bsDesc;
            bsDesc.AddItem(BindingSetItem::ConstantBuffer(0, cbObj->GetDescriptor()));
            bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(0, fw.fullBlocks.srv));
            bsDesc.AddItem(BindingSetItem::TextureUAV(0, finalRadTex->GetStorageView(0)));

            Ref<BindingSet> bs = BindingCache::GetOrCreateBindingSet(bsDesc, m_CombinePipelineLayout, 0, label);
            if (bs && bs->GetHandle())
            {
                nri::SetDescriptorSetDesc set0Desc = { 0, bs->GetHandle(), nri::BindPoint::COMPUTE };
                nri.CmdSetDescriptorSet(*cmd, set0Desc);
                if (isClear)
                {
                    const uint32_t groups = (atlasSize + 7u) / 8u;
                    nri.CmdDispatch(*cmd, { groups, groups, 1u });
                }
                else
                {
                    nri.CmdDispatch(*cmd, { fw.fullBlockCount, 1u, 1u });
                }
            }
        };

        if (clearAll)
        {
            runDispatch(true, m_CombineClearCBs[slotIdx], "SCGI Combine Clear");
            if (fw.fullBlockCount > 0u)
            {
                nri::TextureBarrierDesc uavBarrier{};
                uavBarrier.texture = finalRadTex->GetHandle();
                uavBarrier.before = { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::Layout::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER };
                uavBarrier.after = uavBarrier.before;
                uavBarrier.mipNum = 1;
                uavBarrier.layerNum = 1;
                uavBarrier.planes = nri::PlaneBits::ALL;
                nri::BarrierDesc bd{};
                bd.textures = &uavBarrier;
                bd.textureNum = 1;
                nri.CmdBarrier(*cmd, bd);
            }
        }
        if (fw.fullBlockCount > 0u)
        {
            runDispatch(false, m_CombineCBs[slotIdx], "SCGI Combine");
        }

        TransitionTextureCompute(nri, cmd, finalRadTex, nri::Layout::SHADER_RESOURCE, nri::AccessBits::SHADER_RESOURCE);
    }
}
