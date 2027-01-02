// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"

#include "scgi_system.hpp"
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
#include "ignite/scene/icamera.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace ignite
{
    namespace
    {
        void BarrierTex(
            const nri::CoreInterface &nri,
            nri::CommandBuffer *cmd,
            const Ref<Texture> &tex,
            nri::Layout dstLayout,
            nri::AccessBits dstAccess,
            nri::StageBits dstStages)
        {
            if (!cmd || !tex || !tex->GetHandle())
                return;
            const nri::Layout curLayout = tex->GetCurrentLayout();
            nri::TextureBarrierDesc b{};
            b.texture = tex->GetHandle();
            b.before = (curLayout == nri::Layout::UNDEFINED)
                ? nri::AccessLayoutStage{ nri::AccessBits::NONE, nri::Layout::UNDEFINED, nri::StageBits::NONE }
                : nri::AccessLayoutStage{ tex->GetCurrentAccess(), curLayout, tex->GetCurrentStages() };
            b.after = { dstAccess, dstLayout, dstStages };
            b.mipNum = 1;
            b.layerNum = 1;
            b.planes = nri::PlaneBits::ALL;
            nri::BarrierDesc bd{};
            bd.textures = &b;
            bd.textureNum = 1;
            nri.CmdBarrier(*cmd, bd);
            tex->SetCurrentState(dstLayout, dstAccess, dstStages);
        }

        void BarrierBuf(
            const nri::CoreInterface &nri,
            nri::CommandBuffer *cmd,
            nri::Buffer *buf,
            nri::AccessBits before,
            nri::AccessBits after)
        {
            if (!cmd || !buf)
                return;
            nri::BufferBarrierDesc b{};
            b.buffer = buf;
            b.before = { before, nri::StageBits::COMPUTE_SHADER };
            b.after = { after, nri::StageBits::COMPUTE_SHADER };
            nri::BarrierDesc bd{};
            bd.buffers = &b;
            bd.bufferNum = 1;
            nri.CmdBarrier(*cmd, bd);
        }

        Ref<Texture> Make2DUAVTex(uint32_t w, uint32_t h, nri::Format fmt, bool bindless, const char *name)
        {
            TextureCreateInfo info{};
            info.width = std::max(1u, w);
            info.height = std::max(1u, h);
            info.depth = 1;
            info.mipLevels = 1;
            info.arraySize = 1;
            info.sampleCount = 1;
            info.dimension = nri::TextureType::TEXTURE_2D;
            info.format = fmt;
            info.isRenderTarget = false;
            info.isUAV = true;
            info.bindless = bindless;
            info.forceBindless = bindless;
            info.samplerLinearFiltering = true;
            info.samplerAddressU = nri::AddressMode::CLAMP_TO_EDGE;
            info.samplerAddressV = nri::AddressMode::CLAMP_TO_EDGE;
            info.initialLayout = nri::Layout::UNDEFINED;
            info.initialAccess = nri::AccessBits::NONE;
            info.initialStages = nri::StageBits::NONE;
            return Texture::Create(info, name);
        }
    }

    // =========================================================================
    // SCGIViewState
    // =========================================================================
    SCGIViewState::~SCGIViewState()
    {
        Shutdown();
    }

    void SCGIViewState::Shutdown()
    {
        quarterIrradiance = {};
        quarterHistory = {};
        quarterDepthNormal = {};
        diffuseOutput.reset();
        historyValid = false;
        initialized = false;
    }

    bool SCGIViewState::Resize(uint32_t w, uint32_t h, float integrateScale, bool resolveHalfRes)
    {
        const uint32_t safeW = std::max(w, 1u);
        const uint32_t safeH = std::max(h, 1u);
        const float safeScale = std::clamp(integrateScale, 0.25f, 1.0f);

        if (initialized && renderWidth == safeW && renderHeight == safeH
            && std::abs(lastIntegrateScale - safeScale) < 0.001f
            && lastHalfRes == resolveHalfRes)
        {
            return false;
        }

        auto *dm = DeviceManager::GetInstance();
        if (!dm || !dm->GetDevice())
            return false;

        GPUUploadSync::DeviceWaitIdle(dm->GetDevice());
        BindingCache::Clear();
        Shutdown();

        renderWidth = safeW;
        renderHeight = safeH;
        lastIntegrateScale = safeScale;
        lastHalfRes = resolveHalfRes;

        const uint32_t div = resolveHalfRes ? 2u : 4u;
        resolveWidth = std::max(1u, (safeW + div - 1u) / div);
        resolveHeight = std::max(1u, (safeH + div - 1u) / div);
        outWidth = std::max(1u, static_cast<uint32_t>(std::round(static_cast<float>(safeW) * safeScale)));
        outHeight = std::max(1u, static_cast<uint32_t>(std::round(static_cast<float>(safeH) * safeScale)));

        const nri::Format hdrFmt = dm->IsStorageImageExtendedFormatsSupported()
            ? nri::Format::R11_G11_B10_UFLOAT
            : nri::Format::RGBA16_SFLOAT;

        quarterIrradiance[0] = Make2DUAVTex(resolveWidth, resolveHeight, hdrFmt, false, "[SCGI QuarterIrr0]");
        quarterIrradiance[1] = Make2DUAVTex(resolveWidth, resolveHeight, hdrFmt, false, "[SCGI QuarterIrr1]");
        quarterHistory[0] = Make2DUAVTex(resolveWidth, resolveHeight, nri::Format::RGBA16_SFLOAT, false, "[SCGI QuarterHist0]");
        quarterHistory[1] = Make2DUAVTex(resolveWidth, resolveHeight, nri::Format::RGBA16_SFLOAT, false, "[SCGI QuarterHist1]");
        quarterDepthNormal[0] = Make2DUAVTex(resolveWidth, resolveHeight, nri::Format::RGBA16_SFLOAT, false, "[SCGI QuarterDN0]");
        quarterDepthNormal[1] = Make2DUAVTex(resolveWidth, resolveHeight, nri::Format::RGBA16_SFLOAT, false, "[SCGI QuarterDN1]");
        diffuseOutput = Make2DUAVTex(outWidth, outHeight, hdrFmt, true, "[SCGI DiffuseOutput]");

        if (BindlessSystem::HasPendingWrites())
            BindlessSystem::FlushPendingWrites();

        historyPingPong = 0u;
        finalResolveSlot = 0u;
        historyValid = false;
        layoutsInitialized = false;
        initialized = (diffuseOutput != nullptr && quarterIrradiance[0] != nullptr);
        return true;
    }

    // =========================================================================
    // SCGISystem
    // =========================================================================
    SCGISystem::~SCGISystem()
    {
        Shutdown();
    }

    void SCGISystem::Initialize()
    {
        if (m_Initialized)
            return;

        m_SceneAccel.Initialize();
        m_PatchCache.Initialize();
        EnsurePoolBuffers();
        m_Initialized = true;
    }

    void SCGISystem::ResetWorldCache()
    {
        m_PatchCache.RequestClear();
        m_SceneAccel.ClearMeshCache();
        m_LastLightingHash = 0u;
        m_LastTotalDirectPower = -1.0f;
        m_LastTotalLightingPower = -1.0f;
        m_ZeroBounceFrames = 0u;
        m_LightingAdaptFrames = 0u;
    }

    void SCGISystem::UpdateLightingChangeState(const SCGIRuntimeParams &params)
    {
        const float emissivePower = m_SceneAccel.GetEmissiveTotalPower();
        const float totalPower = params.totalDirectPower + emissivePower;
        const uint64_t sig = params.lightingHash
            ^ (static_cast<uint64_t>(std::round(emissivePower * 100.0f)) * 0x9E3779B97F4A7C15ull);
        if (m_LastTotalLightingPower >= 0.0f)
        {
            const bool directTurnedOff = (params.totalDirectPower <= 1e-4f && m_LastTotalDirectPower > 1e-4f);
            const bool majorDrop = (totalPower < m_LastTotalLightingPower * 0.50f);
            if (directTurnedOff || majorDrop)
            {
                m_PatchCache.RequestClearSH();
                m_ZeroBounceFrames = 2u;
                m_LightingAdaptFrames = 6u;
            }
            else if (sig != m_LastLightingHash)
            {
                m_LightingAdaptFrames = 12u;
            }
        }
        m_LastLightingHash = sig;
        m_LastTotalDirectPower = params.totalDirectPower;
        m_LastTotalLightingPower = totalPower;
    }

    bool SCGISystem::UseRayQuery(int32_t traceBackendPref) const
    {
        if (traceBackendPref == 2)
            return false; // Forced Compute HLBVH
        return m_SceneAccel.IsRayQueryCapable() && (m_LightPoolRTPipe != nullptr || m_PatchTraceRTPipe != nullptr || !m_Initialized);
    }

    void SCGISystem::EnsurePoolBuffers()
    {
        if (m_LightHitPoolBuf && m_LightHitCountBuf)
            return;
        auto *dm = DeviceManager::GetInstance();
        if (!dm || !dm->GetDevice())
            return;
        const auto &nri = dm->GetCoreInterface();
        nri::Device *device = dm->GetDevice();

        auto createRW = [&](uint64_t bytes, uint32_t stride, const char *name,
            nri::Buffer *&buf, nri::Descriptor *&srv, nri::Descriptor *&uav)
        {
            nri::BufferDesc bd{};
            bd.size = bytes;
            bd.structureStride = stride;
            bd.usage = nri::BufferUsageBits::SHADER_RESOURCE | nri::BufferUsageBits::SHADER_RESOURCE_STORAGE;
            if (nri.CreateCommittedBuffer(*device, nri::MemoryLocation::DEVICE, 1.0f, bd, buf) != nri::Result::SUCCESS)
                return;
            nri.SetDebugName(reinterpret_cast<nri::Object *>(buf), name);
            nri::BufferViewDesc sd{};
            sd.buffer = buf; sd.type = nri::BufferView::STRUCTURED_BUFFER; sd.size = bytes; sd.structureStride = stride;
            nri.CreateBufferView(sd, srv);
            nri::BufferViewDesc ud{};
            ud.buffer = buf; ud.type = nri::BufferView::STORAGE_STRUCTURED_BUFFER; ud.size = bytes; ud.structureStride = stride;
            nri.CreateBufferView(ud, uav);
        };

        createRW(uint64_t(kSCGIMaxLightPool) * sizeof(SCGILightHitPoint), sizeof(SCGILightHitPoint),
            "[SCGI LightHitPool]", m_LightHitPoolBuf, m_LightHitPoolSRV, m_LightHitPoolUAV);
        createRW(16u, sizeof(uint32_t),
            "[SCGI LightHitCount]", m_LightHitCountBuf, m_LightHitCountSRV, m_LightHitCountUAV);
    }

    void SCGISystem::DestroyPipelines()
    {
        auto *dm = DeviceManager::GetInstance();
        if (dm && dm->GetDevice())
        {
            const auto &nri = dm->GetCoreInterface();
            auto dp = [&](nri::Pipeline *&p) { if (p) { nri.DestroyPipeline(p); p = nullptr; } };
            auto dl = [&](nri::PipelineLayout *&pl)
            {
                if (pl) { BindingSet::OnPipelineLayoutDestroyed(pl); nri.DestroyPipelineLayout(pl); pl = nullptr; }
            };
            dp(m_LightPoolRTPipe); dp(m_LightPoolBVHPipe);
            dp(m_PatchTraceRTPipe); dp(m_PatchTraceBVHPipe);
            dp(m_PatchFilterPipe);
            dp(m_ScreenResolvePipe);
            dp(m_ScreenDenoisePipe);
            dp(m_ScreenUpsamplePipe);
            dp(m_DebugViewRTPipe); dp(m_DebugViewBVHPipe);

            dl(m_LightPoolRTPL); dl(m_LightPoolBVHPL);
            dl(m_PatchTraceRTPL); dl(m_PatchTraceBVHPL);
            dl(m_PatchFilterPL);
            dl(m_ScreenResolvePL);
            dl(m_ScreenDenoisePL);
            dl(m_ScreenUpsamplePL);
            dl(m_DebugViewRTPL); dl(m_DebugViewBVHPL);

            if (m_LinearClampSampler) { nri.DestroyDescriptor(m_LinearClampSampler); m_LinearClampSampler = nullptr; }
            if (m_ShadowSampler) { nri.DestroyDescriptor(m_ShadowSampler); m_ShadowSampler = nullptr; }
        }
        m_LightPoolRTShader.reset(); m_LightPoolBVHShader.reset();
        m_PatchTraceRTShader.reset(); m_PatchTraceBVHShader.reset();
        m_PatchFilterShader.reset();
        m_ScreenResolveShader.reset();
        m_ScreenDenoiseShader.reset();
        m_ScreenUpsampleShader.reset();
        m_DebugViewRTShader.reset(); m_DebugViewBVHShader.reset();

        for (uint32_t s = 0; s < kCBSlots; ++s)
        {
            m_LightPoolCBs[s].reset();
            for (auto &cb : m_PatchTraceCBs[s]) cb.reset();
            for (auto &cb : m_PatchFilterCBs[s]) cb.reset();
            m_ScreenResolveCBs[s].reset();
            for (auto &cb : m_ScreenDenoiseCBs[s]) cb.reset();
            m_ScreenUpsampleCBs[s].reset();
            m_DebugViewCBs[s].reset();
        }
    }

    void SCGISystem::Shutdown()
    {
        auto *dm = DeviceManager::GetInstance();
        if (dm && dm->GetDevice())
        {
            GPUUploadSync::DeviceWaitIdle(dm->GetDevice());
            BindingCache::Clear();
            DestroyPipelines();
            const auto &nri = dm->GetCoreInterface();
            auto dd = [&](nri::Descriptor *&d) { if (d) { nri.DestroyDescriptor(d); d = nullptr; } };
            auto db = [&](nri::Buffer *&b) { if (b) { nri.DestroyBuffer(b); b = nullptr; } };
            dd(m_LightHitPoolSRV); dd(m_LightHitPoolUAV); db(m_LightHitPoolBuf);
            dd(m_LightHitCountSRV); dd(m_LightHitCountUAV); db(m_LightHitCountBuf);
        }
        m_PatchCache.Shutdown();
        m_SceneAccel.Shutdown();
        Texture::ClearRetiredStagingBuffers(0, true);
        m_Initialized = false;
    }

    void SCGISystem::EnsurePipelines()
    {
        auto *dm = DeviceManager::GetInstance();
        if (!dm || !dm->GetDevice())
            return;
        const auto &nri = dm->GetCoreInterface();
        nri::Device *device = dm->GetDevice();
        const bool rtCapable = m_SceneAccel.IsRayQueryCapable();

        if (!m_LinearClampSampler)
        {
            nri::SamplerDesc sd{};
            sd.filters = { nri::Filter::LINEAR, nri::Filter::LINEAR, nri::Filter::LINEAR };
            sd.addressModes = { nri::AddressMode::CLAMP_TO_EDGE, nri::AddressMode::CLAMP_TO_EDGE, nri::AddressMode::CLAMP_TO_EDGE };
            sd.mipMax = 16.0f;
            nri.CreateSampler(*device, sd, m_LinearClampSampler);
        }
        if (!m_ShadowSampler)
        {
            nri::SamplerDesc sd{};
            sd.filters = { nri::Filter::LINEAR, nri::Filter::LINEAR, nri::Filter::NEAREST };
            sd.addressModes = { nri::AddressMode::CLAMP_TO_EDGE, nri::AddressMode::CLAMP_TO_EDGE, nri::AddressMode::CLAMP_TO_EDGE };
            sd.mipMax = 1.0f;
            nri.CreateSampler(*device, sd, m_ShadowSampler);
        }

        for (uint32_t s = 0; s < kCBSlots; ++s)
        {
            if (!m_LightPoolCBs[s]) m_LightPoolCBs[s] = ConstantBuffer::Create(sizeof(LightPoolCB), true, 1, "[SCGI LightPoolCB]");
            for (uint32_t i = 0; i < kMaxBounceIters; ++i)
            {
                if (!m_PatchTraceCBs[s][i]) m_PatchTraceCBs[s][i] = ConstantBuffer::Create(sizeof(PatchTraceCB), true, 1, "[SCGI PatchTraceCB]");
            }
            for (uint32_t i = 0; i < kMaxBounceIters * 3u; ++i)
            {
                if (!m_PatchFilterCBs[s][i]) m_PatchFilterCBs[s][i] = ConstantBuffer::Create(sizeof(PatchFilterCB), true, 1, "[SCGI PatchFilterCB]");
            }
            if (!m_ScreenResolveCBs[s]) m_ScreenResolveCBs[s] = ConstantBuffer::Create(sizeof(ScreenResolveCB), true, 1, "[SCGI ScreenResolveCB]");
            for (uint32_t i = 0; i < 5; ++i)
            {
                if (!m_ScreenDenoiseCBs[s][i]) m_ScreenDenoiseCBs[s][i] = ConstantBuffer::Create(sizeof(ScreenDenoiseCB), true, 1, "[SCGI ScreenDenoiseCB]");
            }
            if (!m_ScreenUpsampleCBs[s]) m_ScreenUpsampleCBs[s] = ConstantBuffer::Create(sizeof(ScreenUpsampleCB), true, 1, "[SCGI ScreenUpsampleCB]");
            if (!m_DebugViewCBs[s]) m_DebugViewCBs[s] = ConstantBuffer::Create(sizeof(DebugViewCB), true, 1, "[SCGI DebugViewCB]");
        }

        const BindingLayoutDesc bindlessLayout = BindlessSystem::GetBindingLayout();

        auto buildPipe = [&](nri::PipelineLayout *pl, const Ref<Shader> &sh, nri::Pipeline *&p)
        {
            if (!p && pl && sh && sh->IsValid())
            {
                nri::ComputePipelineDesc d{};
                d.pipelineLayout = pl;
                d.shader = sh->GetShaderDesc();
                nri.CreateComputePipeline(*device, d, p);
            }
        };

        auto makeLightPoolLayout = [&](BindingLayoutDesc &ld, bool isRT)
        {
            ld = {};
            ld.SetRegisterSpace(0)
                .SetVisibility(nri::StageBits::COMPUTE_SHADER)
                .AddItem(BindingLayoutItem::VolatileConstantBuffer(0))
                .AddItem(BindingLayoutItem::VolatileConstantBuffer(1))
                .AddItem(BindingLayoutItem::VolatileConstantBuffer(2))
                .AddItem(BindingLayoutItem::StructuredBufferSRV(0))
                .AddItem(BindingLayoutItem::StructuredBufferSRV(1))
                .AddItem(BindingLayoutItem::StructuredBufferSRV(2))
                .AddItem(BindingLayoutItem::StructuredBufferSRV(3))
                .AddItem(BindingLayoutItem::StructuredBufferSRV(4))
                .AddItem(isRT ? BindingLayoutItem::AccelerationStructure(5) : BindingLayoutItem::StructuredBufferSRV(5))
                .AddItem(BindingLayoutItem::StructuredBufferUAV(0))
                .AddItem(BindingLayoutItem::StructuredBufferUAV(1))
                .AddItem(BindingLayoutItem::Sampler(0));
            return BindingLayoutDesc::CreatePipelineLayout({ ld, bindlessLayout }, nri::StageBits::ALL, device);
        };

        auto makeTraceLayout = [&](BindingLayoutDesc &ld, bool isRT)
        {
            ld = {};
            ld.SetRegisterSpace(0)
                .SetVisibility(nri::StageBits::COMPUTE_SHADER)
                .AddItem(BindingLayoutItem::VolatileConstantBuffer(0))
                .AddItem(BindingLayoutItem::VolatileConstantBuffer(1))
                .AddItem(BindingLayoutItem::VolatileConstantBuffer(2))
                .AddItem(BindingLayoutItem::VolatileConstantBuffer(3))
                .AddItem(BindingLayoutItem::StructuredBufferSRV(0))
                .AddItem(BindingLayoutItem::StructuredBufferSRV(1))
                .AddItem(BindingLayoutItem::StructuredBufferSRV(2))
                .AddItem(BindingLayoutItem::StructuredBufferSRV(3))
                .AddItem(BindingLayoutItem::StructuredBufferSRV(4))
                .AddItem(isRT ? BindingLayoutItem::AccelerationStructure(5) : BindingLayoutItem::StructuredBufferSRV(5))
                .AddItem(BindingLayoutItem::TextureSRV(6))
                .AddItem(BindingLayoutItem::StructuredBufferSRV(7))
                .AddItem(BindingLayoutItem::StructuredBufferSRV(8))
                .AddItem(BindingLayoutItem::StructuredBufferSRV(9))
                .AddItem(BindingLayoutItem::StructuredBufferSRV(10))
                .AddItem(BindingLayoutItem::StructuredBufferSRV(11))
                .AddItem(BindingLayoutItem::StructuredBufferSRV(12))
                .AddItem(BindingLayoutItem::StructuredBufferUAV(0))
                .AddItem(BindingLayoutItem::StructuredBufferUAV(1))
                .AddItem(BindingLayoutItem::StructuredBufferUAV(2))
                .AddItem(BindingLayoutItem::StructuredBufferUAV(3))
                .AddItem(BindingLayoutItem::StructuredBufferUAV(4))
                .AddItem(BindingLayoutItem::Sampler(0))
                .AddItem(BindingLayoutItem::Sampler(1));
            return BindingLayoutDesc::CreatePipelineLayout({ ld, bindlessLayout }, nri::StageBits::ALL, device);
        };

        auto makeDebugLayout = [&](BindingLayoutDesc &ld, bool isRT)
        {
            ld = {};
            ld.SetRegisterSpace(0)
                .SetVisibility(nri::StageBits::COMPUTE_SHADER)
                .AddItem(BindingLayoutItem::VolatileConstantBuffer(0))
                .AddItem(BindingLayoutItem::TextureSRV(0))
                .AddItem(BindingLayoutItem::TextureSRV(1))
                .AddItem(BindingLayoutItem::StructuredBufferSRV(2))
                .AddItem(BindingLayoutItem::StructuredBufferSRV(3))
                .AddItem(BindingLayoutItem::StructuredBufferSRV(4))
                .AddItem(BindingLayoutItem::StructuredBufferSRV(5))
                .AddItem(BindingLayoutItem::StructuredBufferSRV(6))
                .AddItem(isRT ? BindingLayoutItem::AccelerationStructure(7) : BindingLayoutItem::StructuredBufferSRV(7))
                .AddItem(BindingLayoutItem::StructuredBufferSRV(8))
                .AddItem(BindingLayoutItem::StructuredBufferSRV(9))
                .AddItem(BindingLayoutItem::StructuredBufferSRV(10))
                .AddItem(BindingLayoutItem::TextureSRV(11))
                .AddItem(BindingLayoutItem::TextureUAV(0))
                .AddItem(BindingLayoutItem::Sampler(0));
            return BindingLayoutDesc::CreatePipelineLayout({ ld, bindlessLayout }, nri::StageBits::ALL, device);
        };

        // Always ensure BVH fallback shaders/pipelines exist
        if (!m_LightPoolBVHPL) m_LightPoolBVHPL = makeLightPoolLayout(m_LightPoolBVHLayout, false);
        if (!m_PatchTraceBVHPL) m_PatchTraceBVHPL = makeTraceLayout(m_PatchTraceBVHLayout, false);
        if (!m_DebugViewBVHPL) m_DebugViewBVHPL = makeDebugLayout(m_DebugViewBVHLayout, false);
        if (!m_LightPoolBVHShader) m_LightPoolBVHShader = Shader::Create("resources/shaders/scgi_light_pool_bvh.compute.hlsl", UMBRA_SHADER_TYPE_COMPUTE, false);
        if (!m_PatchTraceBVHShader) m_PatchTraceBVHShader = Shader::Create("resources/shaders/scgi_patch_trace_bvh.compute.hlsl", UMBRA_SHADER_TYPE_COMPUTE, false);
        if (!m_DebugViewBVHShader) m_DebugViewBVHShader = Shader::Create("resources/shaders/scgi_debug_view_bvh.compute.hlsl", UMBRA_SHADER_TYPE_COMPUTE, false);
        buildPipe(m_LightPoolBVHPL, m_LightPoolBVHShader, m_LightPoolBVHPipe);
        buildPipe(m_PatchTraceBVHPL, m_PatchTraceBVHShader, m_PatchTraceBVHPipe);
        buildPipe(m_DebugViewBVHPL, m_DebugViewBVHShader, m_DebugViewBVHPipe);

        // Hardware RayQuery pipelines (only when device supports VK_KHR_ray_query / DXR 1.1)
        if (rtCapable)
        {
            if (!m_LightPoolRTPL) m_LightPoolRTPL = makeLightPoolLayout(m_LightPoolRTLayout, true);
            if (!m_PatchTraceRTPL) m_PatchTraceRTPL = makeTraceLayout(m_PatchTraceRTLayout, true);
            if (!m_DebugViewRTPL) m_DebugViewRTPL = makeDebugLayout(m_DebugViewRTLayout, true);
            if (!m_LightPoolRTShader) m_LightPoolRTShader = Shader::Create("resources/shaders/scgi_light_pool_rt.compute.hlsl", UMBRA_SHADER_TYPE_COMPUTE, false);
            if (!m_PatchTraceRTShader) m_PatchTraceRTShader = Shader::Create("resources/shaders/scgi_patch_trace_rt.compute.hlsl", UMBRA_SHADER_TYPE_COMPUTE, false);
            if (!m_DebugViewRTShader) m_DebugViewRTShader = Shader::Create("resources/shaders/scgi_debug_view_rt.compute.hlsl", UMBRA_SHADER_TYPE_COMPUTE, false);
            buildPipe(m_LightPoolRTPL, m_LightPoolRTShader, m_LightPoolRTPipe);
            buildPipe(m_PatchTraceRTPL, m_PatchTraceRTShader, m_PatchTraceRTPipe);
            buildPipe(m_DebugViewRTPL, m_DebugViewRTShader, m_DebugViewRTPipe);
        }

        if (!m_PatchFilterPL)
        {
            m_PatchFilterLayout = {};
            m_PatchFilterLayout.SetRegisterSpace(0)
                .SetVisibility(nri::StageBits::COMPUTE_SHADER)
                .AddItem(BindingLayoutItem::VolatileConstantBuffer(0))
                .AddItem(BindingLayoutItem::StructuredBufferSRV(0))
                .AddItem(BindingLayoutItem::StructuredBufferSRV(1))
                .AddItem(BindingLayoutItem::StructuredBufferSRV(2))
                .AddItem(BindingLayoutItem::StructuredBufferSRV(3))
                .AddItem(BindingLayoutItem::StructuredBufferSRV(4))
                .AddItem(BindingLayoutItem::StructuredBufferSRV(5))
                .AddItem(BindingLayoutItem::StructuredBufferUAV(0));
            m_PatchFilterPL = m_PatchFilterLayout.CreatePipelineLayout(nri::StageBits::COMPUTE_SHADER, device);
        }
        if (!m_PatchFilterShader) m_PatchFilterShader = Shader::Create("resources/shaders/scgi_patch_filter.compute.hlsl", UMBRA_SHADER_TYPE_COMPUTE, false);
        buildPipe(m_PatchFilterPL, m_PatchFilterShader, m_PatchFilterPipe);

        if (!m_ScreenResolvePL)
        {
            m_ScreenResolveLayout = {};
            m_ScreenResolveLayout.SetRegisterSpace(0)
                .SetVisibility(nri::StageBits::COMPUTE_SHADER)
                .AddItem(BindingLayoutItem::VolatileConstantBuffer(0))
                .AddItem(BindingLayoutItem::TextureSRV(0))
                .AddItem(BindingLayoutItem::TextureSRV(1))
                .AddItem(BindingLayoutItem::StructuredBufferSRV(2))
                .AddItem(BindingLayoutItem::StructuredBufferSRV(3))
                .AddItem(BindingLayoutItem::StructuredBufferSRV(4))
                .AddItem(BindingLayoutItem::TextureUAV(0))
                .AddItem(BindingLayoutItem::TextureUAV(1))
                .AddItem(BindingLayoutItem::Sampler(0));
            m_ScreenResolvePL = BindingLayoutDesc::CreatePipelineLayout({ m_ScreenResolveLayout, bindlessLayout }, nri::StageBits::ALL, device);
        }
        if (!m_ScreenResolveShader) m_ScreenResolveShader = Shader::Create("resources/shaders/scgi_screen_resolve.compute.hlsl", UMBRA_SHADER_TYPE_COMPUTE, false);
        buildPipe(m_ScreenResolvePL, m_ScreenResolveShader, m_ScreenResolvePipe);

        if (!m_ScreenDenoisePL)
        {
            m_ScreenDenoiseLayout = {};
            m_ScreenDenoiseLayout.SetRegisterSpace(0)
                .SetVisibility(nri::StageBits::COMPUTE_SHADER)
                .AddItem(BindingLayoutItem::VolatileConstantBuffer(0))
                .AddItem(BindingLayoutItem::TextureSRV(0))
                .AddItem(BindingLayoutItem::TextureSRV(1))
                .AddItem(BindingLayoutItem::TextureSRV(2))
                .AddItem(BindingLayoutItem::TextureSRV(3))
                .AddItem(BindingLayoutItem::TextureUAV(0))
                .AddItem(BindingLayoutItem::TextureUAV(1))
                .AddItem(BindingLayoutItem::Sampler(0));
            m_ScreenDenoisePL = m_ScreenDenoiseLayout.CreatePipelineLayout(nri::StageBits::COMPUTE_SHADER, device);
        }
        if (!m_ScreenDenoiseShader) m_ScreenDenoiseShader = Shader::Create("resources/shaders/scgi_screen_denoise.compute.hlsl", UMBRA_SHADER_TYPE_COMPUTE, false);
        buildPipe(m_ScreenDenoisePL, m_ScreenDenoiseShader, m_ScreenDenoisePipe);

        if (!m_ScreenUpsamplePL)
        {
            m_ScreenUpsampleLayout = {};
            m_ScreenUpsampleLayout.SetRegisterSpace(0)
                .SetVisibility(nri::StageBits::COMPUTE_SHADER)
                .AddItem(BindingLayoutItem::VolatileConstantBuffer(0))
                .AddItem(BindingLayoutItem::TextureSRV(0))
                .AddItem(BindingLayoutItem::TextureSRV(1))
                .AddItem(BindingLayoutItem::TextureSRV(2))
                .AddItem(BindingLayoutItem::TextureSRV(3))
                .AddItem(BindingLayoutItem::TextureUAV(0));
            m_ScreenUpsamplePL = m_ScreenUpsampleLayout.CreatePipelineLayout(nri::StageBits::COMPUTE_SHADER, device);
        }
        if (!m_ScreenUpsampleShader) m_ScreenUpsampleShader = Shader::Create("resources/shaders/scgi_screen_upsample.compute.hlsl", UMBRA_SHADER_TYPE_COMPUTE, false);
        buildPipe(m_ScreenUpsamplePL, m_ScreenUpsampleShader, m_ScreenUpsamplePipe);
    }

    void SCGISystem::DispatchAccelUpdate(
        nri::CommandBuffer *cmd,
        Scene *scene,
        AssetManager *assetManager,
        const glm::vec3 &cameraPos,
        const SCGIRuntimeParams &params,
        uint32_t frameSlot)
    {
        IGN_PROFILE_FUNCTION();
        if (!m_Initialized)
            Initialize();
        EnsurePipelines();
        m_CBSlot = (m_CBSlot + 1u) % kCBSlots;

        const bool wantRT = (params.traceBackend != 2) && m_SceneAccel.IsRayQueryCapable() && (m_PatchTraceRTPipe != nullptr);
        const bool wantBVH = (params.traceBackend == 2) || !wantRT;
        m_SceneAccel.Update(cmd, scene, assetManager, cameraPos, wantRT, wantBVH, frameSlot);
        m_LastUsedRayQuery = wantRT && m_SceneAccel.IsRayQueryReady();
    }

    void SCGISystem::DispatchPatchAllocAndDefrag(
        nri::CommandBuffer *cmd,
        const Ref<Texture> &depthTex,
        const Ref<Texture> &normalTex,
        ICamera *camera,
        const glm::mat4 &projection,
        uint32_t fullWidth,
        uint32_t fullHeight,
        uint64_t frameIndex,
        const SCGIRuntimeParams &params)
    {
        IGN_PROFILE_FUNCTION();
        if (!cmd || !m_Initialized || !camera)
            return;
        UpdateLightingChangeState(params);
        m_PatchCache.ClearIfNeeded(cmd);
        m_PatchCache.DispatchDefrag(cmd, camera->position, static_cast<uint32_t>(frameIndex),
            params.baseHalfExtent, params.activeCascades, params.defragBudget, params.evictionFrames);
        m_PatchCache.DispatchAlloc(cmd, depthTex, normalTex, camera, projection, fullWidth, fullHeight,
            static_cast<uint32_t>(frameIndex), params.baseHalfExtent, params.baseCellSize, params.activeCascades);
    }

    void SCGISystem::DispatchLightHitPool(
        nri::CommandBuffer *cmd,
        const Scene_GPUData &sceneData,
        FrameContext *frameContext,
        uint64_t frameIndex,
        uint32_t frameSlot,
        const SCGIRuntimeParams &params)
    {
        IGN_PROFILE_FUNCTION();
        if (!cmd || !frameContext || !m_LightHitPoolUAV || !m_LightHitCountUAV)
            return;
        const uint32_t totalLights = static_cast<uint32_t>(std::max(sceneData.numPointLights, 0) + std::max(sceneData.numSpotLights, 0));
        // For 1..4 local lights (e.g. Cornell Box), direct evaluation at hemisphere hits in PatchTrace is cleaner and avoids 1/d^2 RIS fireflies.
        if (!params.enableRIS || totalLights <= 4u)
            return;

        const bool useRT = m_LastUsedRayQuery && m_SceneAccel.IsRayQueryReady() && m_LightPoolRTPipe && m_LightPoolRTPL;
        nri::Pipeline *pipe = useRT ? m_LightPoolRTPipe : m_LightPoolBVHPipe;
        nri::PipelineLayout *pl = useRT ? m_LightPoolRTPL : m_LightPoolBVHPL;
        nri::Descriptor *accelDesc = useRT ? m_SceneAccel.GetTLASDescriptor() : m_SceneAccel.GetTLASNodeSRV();
        if (!pipe || !pl || !accelDesc || !m_SceneAccel.GetInstanceSRV(frameSlot))
            return;

        const auto &nri = DeviceManager::GetInstance()->GetCoreInterface();
        BarrierBuf(nri, cmd, m_LightHitPoolBuf, nri::AccessBits::SHADER_RESOURCE, nri::AccessBits::SHADER_RESOURCE_STORAGE);
        BarrierBuf(nri, cmd, m_LightHitCountBuf, nri::AccessBits::SHADER_RESOURCE, nri::AccessBits::SHADER_RESOURCE_STORAGE);

        constexpr uint32_t kRaysPerLight = 1024u;
        LightPoolCB cb{};
        cb.terrain = m_SceneAccel.GetTerrainDesc();
        cb.counts = glm::uvec4(
            static_cast<uint32_t>(std::max(sceneData.numPointLights, 0)),
            static_cast<uint32_t>(std::max(sceneData.numSpotLights, 0)),
            kRaysPerLight,
            static_cast<uint32_t>(frameIndex));
        cb.sceneInfo = glm::uvec4(m_SceneAccel.GetInstanceCount(), m_SceneAccel.GetTLASRootNode(), kSCGIMaxLightPool, 0u);
        Ref<ConstantBuffer> &lightPoolCB = m_LightPoolCBs[m_CBSlot];
        lightPoolCB->SetData(&cb, sizeof(cb));

        BindingSetDesc bsDesc;
        bsDesc.AddItem(BindingSetItem::ConstantBuffer(0, lightPoolCB->GetDescriptor()));
        bsDesc.AddItem(BindingSetItem::ConstantBuffer(1, frameContext->pointLightBuffer.GetDescriptor()));
        bsDesc.AddItem(BindingSetItem::ConstantBuffer(2, frameContext->spotLightBuffer.GetDescriptor()));
        bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(0, m_SceneAccel.GetInstanceSRV(frameSlot)));
        bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(1, m_SceneAccel.GetVertexSRV()));
        bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(2, m_SceneAccel.GetIndexSRV()));
        bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(3, m_SceneAccel.GetBLASNodeSRV()));
        bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(4, m_SceneAccel.GetBLASTriIndexSRV()));
        bsDesc.AddItem(useRT ? BindingSetItem::AccelerationStructure(5, accelDesc) : BindingSetItem::StructuredBufferSRV(5, accelDesc));
        bsDesc.AddItem(BindingSetItem::StructuredBufferUAV(0, m_LightHitPoolUAV));
        bsDesc.AddItem(BindingSetItem::StructuredBufferUAV(1, m_LightHitCountUAV));
        bsDesc.AddItem(BindingSetItem::Sampler(0, m_LinearClampSampler));

        Ref<BindingSet> bs = BindingCache::GetOrCreateBindingSet(bsDesc, pl, 0, useRT ? "SCGI LightPool RT" : "SCGI LightPool BVH");
        if (bs && bs->GetHandle())
        {
            nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::COMPUTE, *pl);
            nri.CmdSetPipeline(*cmd, *pipe);
            nri::SetDescriptorSetDesc s0 = { 0, bs->GetHandle(), nri::BindPoint::COMPUTE };
            nri.CmdSetDescriptorSet(*cmd, s0);
            if (nri::DescriptorSet *bindlessSet = BindlessSystem::GetDescriptorSet())
            {
                nri::SetDescriptorSetDesc s1 = { 1, bindlessSet, nri::BindPoint::COMPUTE };
                nri.CmdSetDescriptorSet(*cmd, s1);
            }
            const uint32_t totalRays = std::min(totalLights * kRaysPerLight, kSCGIMaxLightPool);
            nri.CmdDispatch(*cmd, { std::max(1u, (totalRays + 63u) / 64u), 1u, 1u });
        }

        BarrierBuf(nri, cmd, m_LightHitPoolBuf, nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::AccessBits::SHADER_RESOURCE);
        BarrierBuf(nri, cmd, m_LightHitCountBuf, nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::AccessBits::SHADER_RESOURCE);
    }

    void SCGISystem::DispatchTraceAndFilter(
        nri::CommandBuffer *cmd,
        const Scene_GPUData &sceneData,
        const GI_GPUData &giData,
        FrameContext *frameContext,
        CascadedShadowMap *csm,
        const glm::vec3 &cameraPos,
        uint64_t frameIndex,
        uint32_t frameSlot,
        const SCGIRuntimeParams &params)
    {
        IGN_PROFILE_FUNCTION();
        if (!cmd || !frameContext || !m_PatchCache.IsInitialized())
            return;

        const bool useRT = m_LastUsedRayQuery && m_SceneAccel.IsRayQueryReady() && m_PatchTraceRTPipe && m_PatchTraceRTPL;
        nri::Pipeline *tracePipe = useRT ? m_PatchTraceRTPipe : m_PatchTraceBVHPipe;
        nri::PipelineLayout *tracePL = useRT ? m_PatchTraceRTPL : m_PatchTraceBVHPL;
        nri::Descriptor *accelDesc = useRT ? m_SceneAccel.GetTLASDescriptor() : m_SceneAccel.GetTLASNodeSRV();
        if (!tracePipe || !tracePL || !m_PatchFilterPipe || !m_PatchFilterPL || !accelDesc || !m_SceneAccel.GetInstanceSRV(frameSlot))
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
        const uint32_t numIters = (params.bounceCount >= 4) ? 3u : ((params.bounceCount == 3) ? 2u : 1u);
        const uint32_t activeCascades = std::clamp(params.activeCascades, 2u, kSCGINumCascades);
        const float maxTraceDist = std::max(params.baseHalfExtent, 1.0f) * static_cast<float>(1u << (activeCascades - 1u)) * 1.5f;

        for (uint32_t iter = 0u; iter < numIters; ++iter)
        {
            // Canonical non-ping-pong slots:
            //   PatchSH[0] = persistent temporal EMA SH
            //   PatchSH[1] = persistent filtered SH (read by PatchTrace prev-bounce, ScreenResolve, DebugView)
            constexpr uint32_t kTemporalSHIdx = 0u;
            constexpr uint32_t kFilteredSHIdx = 1u;
            const uint32_t raysThisIter = (iter == 0u) ? std::clamp(params.raysPerPatch, 1u, 16u) : std::max(2u, params.raysPerPatch / 2u);
            const uint32_t warmUpThisIter = (iter == 0u) ? std::clamp(params.warmUpMultiplier, 1u, 4u) : 1u;

            uint32_t gatherFlags = 0u;
            const uint32_t totalLocalLights = static_cast<uint32_t>(std::max(sceneData.numPointLights, 0) + std::max(sceneData.numSpotLights, 0));
            if (params.enableRIS && m_LightHitPoolSRV && totalLocalLights > 4u)
                gatherFlags |= 1u;
            if (params.enableEmissiveMIS && m_SceneAccel.GetEmissiveTriCount() > 0u)
                gatherFlags |= 2u;
            if (params.bouncePatchAlloc && params.bounceCount >= 2 && iter == 0u)
                gatherFlags |= 4u;

            // 4. Patch Trace -> PatchSHRaw
            {
                nri::BufferBarrierDesc preBbs[5]{};
                nri::Buffer *preBufs[5] = {
                    m_PatchCache.GetPatchSHRawBuffer(),
                    m_PatchCache.GetHashTableBuffer(),
                    m_PatchCache.GetPatchMetaBuffer(),
                    m_PatchCache.GetFreeStackBuffer(),
                    m_PatchCache.GetFreeCounterBuffer()
                };
                for (int bi = 0; bi < 5; ++bi)
                {
                    preBbs[bi].buffer = preBufs[bi];
                    preBbs[bi].before = { nri::AccessBits::SHADER_RESOURCE | nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER };
                    preBbs[bi].after = { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER };
                }
                nri::BarrierDesc preBd{};
                preBd.buffers = preBbs;
                preBd.bufferNum = 5u;
                nri.CmdBarrier(*cmd, preBd);

                const uint32_t numPt = static_cast<uint32_t>(std::max(sceneData.numPointLights, 0));
                const uint32_t numSp = static_cast<uint32_t>(std::max(sceneData.numSpotLights, 0));

                PatchTraceCB cb{};
                cb.terrain = m_SceneAccel.GetTerrainDesc();
                cb.sunColor = sceneData.sunColor;
                cb.sunDirection = sceneData.sunDirection;
                for (int i = 0; i < 9; ++i)
                    cb.skySH[i] = giData.skySH[i];
                cb.skyParams = glm::ivec4(
                    giData.skyPrefilterCubeIndex,
                    giData.skyPrefilterMipCount,
                    (sceneData.enableIBL != 0 && (giData.skyPrefilterCubeIndex >= 0 || giData.skySH[0].w > 0.5f)) ? 1 : 0,
                    hasCSM ? 1 : 0);
                cb.camPosAndHalfExtent = glm::vec4(cameraPos, std::max(params.baseHalfExtent, 1.0f));
                const float bounceScale = (m_ZeroBounceFrames > 0u) ? 0.0f : ((iter == 0u) ? 1.0f : 0.85f);
                cb.cellAndPower = glm::vec4(
                    std::max(params.baseCellSize, 0.05f),
                    maxTraceDist,
                    m_SceneAccel.GetEmissiveTotalPower(),
                    bounceScale);
                cb.rayCounts = glm::uvec4(raysThisIter, warmUpThisIter, 8u, static_cast<uint32_t>(frameIndex) + iter * 997u);
                cb.sceneCounts = glm::uvec4(
                    m_SceneAccel.GetInstanceCount(),
                    m_SceneAccel.GetTLASRootNode(),
                    m_SceneAccel.GetEmissiveTriCount(),
                    static_cast<uint32_t>(std::clamp(params.bounceCount, 0, 4)));
                cb.flagsAndLights = glm::uvec4(activeCascades, gatherFlags, numPt, numSp);
                Ref<ConstantBuffer> &traceCB = m_PatchTraceCBs[m_CBSlot][iter];
                traceCB->SetData(&cb, sizeof(cb));

                BindingSetDesc bsDesc;
                bsDesc.AddItem(BindingSetItem::ConstantBuffer(0, traceCB->GetDescriptor()));
                bsDesc.AddItem(BindingSetItem::ConstantBuffer(1, frameContext->csmBuffer.GetDescriptor()));
                bsDesc.AddItem(BindingSetItem::ConstantBuffer(2, frameContext->pointLightBuffer.GetDescriptor()));
                bsDesc.AddItem(BindingSetItem::ConstantBuffer(3, frameContext->spotLightBuffer.GetDescriptor()));
                bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(0, m_SceneAccel.GetInstanceSRV(frameSlot)));
                bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(1, m_SceneAccel.GetVertexSRV()));
                bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(2, m_SceneAccel.GetIndexSRV()));
                bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(3, m_SceneAccel.GetBLASNodeSRV()));
                bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(4, m_SceneAccel.GetBLASTriIndexSRV()));
                bsDesc.AddItem(useRT ? BindingSetItem::AccelerationStructure(5, accelDesc) : BindingSetItem::StructuredBufferSRV(5, accelDesc));
                bsDesc.AddItem(BindingSetItem::TextureSRV(6, csmSRV));
                bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(7, m_PatchCache.GetActiveListSRV()));
                bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(8, m_PatchCache.GetActiveCountSRV()));
                bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(9, m_PatchCache.GetPatchSHSRV(kFilteredSHIdx)));
                bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(10, m_LightHitPoolSRV));
                bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(11, m_LightHitCountSRV));
                bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(12, m_SceneAccel.GetEmissiveTriSRV(frameSlot)));
                bsDesc.AddItem(BindingSetItem::StructuredBufferUAV(0, m_PatchCache.GetHashTableUAV()));
                bsDesc.AddItem(BindingSetItem::StructuredBufferUAV(1, m_PatchCache.GetPatchMetaUAV()));
                bsDesc.AddItem(BindingSetItem::StructuredBufferUAV(2, m_PatchCache.GetFreeStackUAV()));
                bsDesc.AddItem(BindingSetItem::StructuredBufferUAV(3, m_PatchCache.GetFreeCounterUAV()));
                bsDesc.AddItem(BindingSetItem::StructuredBufferUAV(4, m_PatchCache.GetPatchSHRawUAV()));
                bsDesc.AddItem(BindingSetItem::Sampler(0, m_LinearClampSampler));
                bsDesc.AddItem(BindingSetItem::Sampler(1, m_ShadowSampler));

                Ref<BindingSet> bs = BindingCache::GetOrCreateBindingSet(bsDesc, tracePL, 0, useRT ? "SCGI PatchTrace RT" : "SCGI PatchTrace BVH");
                if (bs && bs->GetHandle())
                {
                    nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::COMPUTE, *tracePL);
                    nri.CmdSetPipeline(*cmd, *tracePipe);
                    nri::SetDescriptorSetDesc s0 = { 0, bs->GetHandle(), nri::BindPoint::COMPUTE };
                    nri.CmdSetDescriptorSet(*cmd, s0);
                    if (nri::DescriptorSet *bindlessSet = BindlessSystem::GetDescriptorSet())
                    {
                        nri::SetDescriptorSetDesc s1 = { 1, bindlessSet, nri::BindPoint::COMPUTE };
                        nri.CmdSetDescriptorSet(*cmd, s1);
                    }
                    // Dispatch full max patch capacity; shader exits immediately if index >= ActivePatchCount[0]
                    nri.CmdDispatch(*cmd, { (kSCGIMaxPatches + 63u) / 64u, 1u, 1u });
                }

                // Barriers before Filter reads RawSH & HashTable/PatchMeta
                nri::BufferBarrierDesc bbs[3]{};
                bbs[0].buffer = m_PatchCache.GetPatchSHRawBuffer();
                bbs[0].before = { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER };
                bbs[0].after = { nri::AccessBits::SHADER_RESOURCE, nri::StageBits::COMPUTE_SHADER };
                bbs[1].buffer = m_PatchCache.GetHashTableBuffer();
                bbs[1].before = { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER };
                bbs[1].after = { nri::AccessBits::SHADER_RESOURCE, nri::StageBits::COMPUTE_SHADER };
                bbs[2].buffer = m_PatchCache.GetPatchMetaBuffer();
                bbs[2].before = { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER };
                bbs[2].after = { nri::AccessBits::SHADER_RESOURCE, nri::StageBits::COMPUTE_SHADER };
                nri::BarrierDesc bd{};
                bd.buffers = bbs;
                bd.bufferNum = 3u;
                nri.CmdBarrier(*cmd, bd);
            }

            // 5. Canonical 3-stage Patch Filter (no ping-pong history loss):
            //    5a (mode 0): Temporal EMA in-place on PatchSH[0] (reads PatchSHRaw)
            //    5b (mode 1): 3x3x3 spatial step 1 (PatchSH[0] -> PatchSHRaw)
            //    5c (mode 2): 3x3x3 adaptive spatial step 2 stride 2 (PatchSHRaw + PatchSH[0] -> PatchSH[1])
            //    (or mode 3 copy PatchSH[0] -> PatchSH[1] when spatialFilter is off)
            {
                const float stability = std::clamp(params.temporalStability, 0.50f, 0.98f);
                float alphaMin = (iter == 0u) ? (1.0f - stability) : std::max(0.25f, 1.0f - stability);
                if (m_ZeroBounceFrames > 0u)
                    alphaMin = 1.0f;
                else if (m_LightingAdaptFrames > 0u)
                    alphaMin = std::max(alphaMin, 0.40f);

                auto runFilterStage = [&](uint32_t cbOffset, uint32_t filterMode,
                    nri::Descriptor *t4SRV, nri::Descriptor *t5SRV, nri::Descriptor *u0UAV, const char *label)
                {
                    PatchFilterCB fcb{};
                    fcb.camPosAndHalfExtent = glm::vec4(cameraPos, std::max(params.baseHalfExtent, 1.0f));
                    fcb.cellAndStability = glm::vec4(std::max(params.baseCellSize, 0.05f), stability, alphaMin, 16.0f);
                    fcb.flags = glm::uvec4(activeCascades, params.spatialFilter ? 1u : 0u, filterMode, static_cast<uint32_t>(frameIndex));
                    Ref<ConstantBuffer> &filterCB = m_PatchFilterCBs[m_CBSlot][iter * 3u + cbOffset];
                    filterCB->SetData(&fcb, sizeof(fcb));

                    BindingSetDesc bsDesc;
                    bsDesc.AddItem(BindingSetItem::ConstantBuffer(0, filterCB->GetDescriptor()));
                    bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(0, m_PatchCache.GetHashTableSRV()));
                    bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(1, m_PatchCache.GetPatchMetaSRV()));
                    bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(2, m_PatchCache.GetActiveListSRV()));
                    bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(3, m_PatchCache.GetActiveCountSRV()));
                    bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(4, t4SRV));
                    bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(5, t5SRV));
                    bsDesc.AddItem(BindingSetItem::StructuredBufferUAV(0, u0UAV));

                    Ref<BindingSet> bs = BindingCache::GetOrCreateBindingSet(bsDesc, m_PatchFilterPL, 0, label);
                    if (bs && bs->GetHandle())
                    {
                        nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::COMPUTE, *m_PatchFilterPL);
                        nri.CmdSetPipeline(*cmd, *m_PatchFilterPipe);
                        nri::SetDescriptorSetDesc s0 = { 0, bs->GetHandle(), nri::BindPoint::COMPUTE };
                        nri.CmdSetDescriptorSet(*cmd, s0);
                        nri.CmdDispatch(*cmd, { (kSCGIMaxPatches + 63u) / 64u, 1u, 1u });
                    }
                };

                // Pass 5a: Temporal EMA in-place on PatchSH[0]
                BarrierBuf(nri, cmd, m_PatchCache.GetPatchSHBuffer(kTemporalSHIdx),
                    nri::AccessBits::SHADER_RESOURCE | nri::AccessBits::SHADER_RESOURCE_STORAGE,
                    nri::AccessBits::SHADER_RESOURCE_STORAGE);
                runFilterStage(0u, 0u,
                    m_PatchCache.GetPatchSHRawSRV(),
                    m_PatchCache.GetPatchSHSRV(kFilteredSHIdx),
                    m_PatchCache.GetPatchSHUAV(kTemporalSHIdx),
                    "SCGI PatchFilterTemporal");
                BarrierBuf(nri, cmd, m_PatchCache.GetPatchSHBuffer(kTemporalSHIdx),
                    nri::AccessBits::SHADER_RESOURCE_STORAGE,
                    nri::AccessBits::SHADER_RESOURCE);

                if (params.spatialFilter)
                {
                    // Pass 5b: Spatial step 1 (PatchSH[0] -> PatchSHRaw)
                    BarrierBuf(nri, cmd, m_PatchCache.GetPatchSHRawBuffer(),
                        nri::AccessBits::SHADER_RESOURCE,
                        nri::AccessBits::SHADER_RESOURCE_STORAGE);
                    runFilterStage(1u, 1u,
                        m_PatchCache.GetPatchSHSRV(kTemporalSHIdx),
                        m_PatchCache.GetPatchSHSRV(kFilteredSHIdx),
                        m_PatchCache.GetPatchSHRawUAV(),
                        "SCGI PatchFilterSpatial1");
                    BarrierBuf(nri, cmd, m_PatchCache.GetPatchSHRawBuffer(),
                        nri::AccessBits::SHADER_RESOURCE_STORAGE,
                        nri::AccessBits::SHADER_RESOURCE);

                    // Pass 5c: Spatial step 2 stride 2 (PatchSHRaw + PatchSH[0] -> PatchSH[1])
                    BarrierBuf(nri, cmd, m_PatchCache.GetPatchSHBuffer(kFilteredSHIdx),
                        nri::AccessBits::SHADER_RESOURCE | nri::AccessBits::SHADER_RESOURCE_STORAGE,
                        nri::AccessBits::SHADER_RESOURCE_STORAGE);
                    runFilterStage(2u, 2u,
                        m_PatchCache.GetPatchSHRawSRV(),
                        m_PatchCache.GetPatchSHSRV(kTemporalSHIdx),
                        m_PatchCache.GetPatchSHUAV(kFilteredSHIdx),
                        "SCGI PatchFilterSpatial2");
                    BarrierBuf(nri, cmd, m_PatchCache.GetPatchSHBuffer(kFilteredSHIdx),
                        nri::AccessBits::SHADER_RESOURCE_STORAGE,
                        nri::AccessBits::SHADER_RESOURCE);
                }
                else
                {
                    // Direct copy PatchSH[0] -> PatchSH[1]
                    BarrierBuf(nri, cmd, m_PatchCache.GetPatchSHBuffer(kFilteredSHIdx),
                        nri::AccessBits::SHADER_RESOURCE | nri::AccessBits::SHADER_RESOURCE_STORAGE,
                        nri::AccessBits::SHADER_RESOURCE_STORAGE);
                    runFilterStage(2u, 3u,
                        m_PatchCache.GetPatchSHRawSRV(),
                        m_PatchCache.GetPatchSHSRV(kTemporalSHIdx),
                        m_PatchCache.GetPatchSHUAV(kFilteredSHIdx),
                        "SCGI PatchFilterCopy");
                    BarrierBuf(nri, cmd, m_PatchCache.GetPatchSHBuffer(kFilteredSHIdx),
                        nri::AccessBits::SHADER_RESOURCE_STORAGE,
                        nri::AccessBits::SHADER_RESOURCE);
                }
            }
        }
    }

    void SCGISystem::DispatchScreenResolve(
        nri::CommandBuffer *cmd,
        SCGIViewState &view,
        const Ref<Texture> &depthTex,
        const Ref<Texture> &normalTex,
        ICamera *camera,
        const glm::mat4 &projection,
        const Scene_GPUData &sceneData,
        const GI_GPUData &giData,
        uint64_t frameIndex,
        const SCGIRuntimeParams &params)
    {
        IGN_PROFILE_FUNCTION();
        if (!cmd || !view.IsInitialized() || !camera || !depthTex || !normalTex || !m_ScreenResolvePipe || !m_ScreenResolvePL)
            return;

        const auto &nri = DeviceManager::GetInstance()->GetCoreInterface();
        const uint32_t curr = view.historyPingPong & 1u;
        constexpr uint32_t shIdx = 1u; // Canonical filtered SH (PatchSH[1])

        // Transition freshly created textures from UNDEFINED -> SHADER_RESOURCE once
        if (!view.layoutsInitialized)
        {
            const Ref<Texture> initList[] = {
                view.quarterIrradiance[0], view.quarterIrradiance[1],
                view.quarterHistory[0], view.quarterHistory[1],
                view.quarterDepthNormal[0], view.quarterDepthNormal[1],
                view.diffuseOutput
            };
            for (const Ref<Texture> &t : initList)
            {
                if (t && t->GetCurrentLayout() == nri::Layout::UNDEFINED)
                {
                    BarrierTex(nri, cmd, t, nri::Layout::SHADER_RESOURCE,
                        nri::AccessBits::SHADER_RESOURCE,
                        nri::StageBits::FRAGMENT_SHADER | nri::StageBits::COMPUTE_SHADER);
                }
            }
            view.layoutsInitialized = true;
        }

        BarrierTex(nri, cmd, view.quarterIrradiance[0], nri::Layout::SHADER_RESOURCE_STORAGE,
            nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER);
        BarrierTex(nri, cmd, view.quarterDepthNormal[curr], nri::Layout::SHADER_RESOURCE_STORAGE,
            nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER);

        const uint32_t activeCascades = std::clamp(params.activeCascades, 2u, kSCGINumCascades);
        const uint32_t frame32 = static_cast<uint32_t>(frameIndex);

        ScreenResolveCB cb{};
        cb.projInv = glm::inverse(projection);
        cb.viewInv = glm::inverse(camera->GetView());
        cb.camPosAndHalfExtent = glm::vec4(camera->position, std::max(params.baseHalfExtent, 1.0f));
        for (int i = 0; i < 9; ++i)
            cb.skySH[i] = giData.skySH[i];
        cb.skyParams = glm::ivec4(
            giData.skyPrefilterCubeIndex,
            giData.skyPrefilterMipCount,
            (sceneData.enableIBL != 0 && (giData.skyPrefilterCubeIndex >= 0 || giData.skySH[0].w > 0.5f)) ? 1 : 0,
            params.patchWarping ? 1 : 0);
        cb.resInfo = glm::uvec4(view.resolveWidth, view.resolveHeight, view.renderWidth, view.renderHeight);
        cb.cellAndIntensity = glm::vec4(std::max(params.baseCellSize, 0.05f), std::max(params.intensity, 0.0f), 0.0f, 0.0f);
        cb.frameAndCascades = glm::uvec4(activeCascades, frame32, 0u, 0u);
        Ref<ConstantBuffer> &resolveCB = m_ScreenResolveCBs[m_CBSlot];
        resolveCB->SetData(&cb, sizeof(cb));

        BindingSetDesc bsDesc;
        bsDesc.AddItem(BindingSetItem::ConstantBuffer(0, resolveCB->GetDescriptor()));
        bsDesc.AddItem(BindingSetItem::TextureSRV(0, depthTex->GetShaderResourceView()));
        bsDesc.AddItem(BindingSetItem::TextureSRV(1, normalTex->GetShaderResourceView()));
        bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(2, m_PatchCache.GetHashTableSRV()));
        bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(3, m_PatchCache.GetPatchMetaSRV()));
        bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(4, m_PatchCache.GetPatchSHSRV(shIdx)));
        bsDesc.AddItem(BindingSetItem::TextureUAV(0, view.quarterIrradiance[0]->GetStorageView(0)));
        bsDesc.AddItem(BindingSetItem::TextureUAV(1, view.quarterDepthNormal[curr]->GetStorageView(0)));
        bsDesc.AddItem(BindingSetItem::Sampler(0, m_LinearClampSampler));

        Ref<BindingSet> bs = BindingCache::GetOrCreateBindingSet(bsDesc, m_ScreenResolvePL, 0, "SCGI ScreenResolve");
        if (bs && bs->GetHandle())
        {
            nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::COMPUTE, *m_ScreenResolvePL);
            nri.CmdSetPipeline(*cmd, *m_ScreenResolvePipe);
            nri::SetDescriptorSetDesc s0 = { 0, bs->GetHandle(), nri::BindPoint::COMPUTE };
            nri.CmdSetDescriptorSet(*cmd, s0);
            if (nri::DescriptorSet *bindlessSet = BindlessSystem::GetDescriptorSet())
            {
                nri::SetDescriptorSetDesc s1 = { 1, bindlessSet, nri::BindPoint::COMPUTE };
                nri.CmdSetDescriptorSet(*cmd, s1);
            }
            nri.CmdDispatch(*cmd, { (view.resolveWidth + 7u) / 8u, (view.resolveHeight + 7u) / 8u, 1u });
        }

        BarrierTex(nri, cmd, view.quarterIrradiance[0], nri::Layout::SHADER_RESOURCE,
            nri::AccessBits::SHADER_RESOURCE, nri::StageBits::COMPUTE_SHADER);
        BarrierTex(nri, cmd, view.quarterDepthNormal[curr], nri::Layout::SHADER_RESOURCE,
            nri::AccessBits::SHADER_RESOURCE, nri::StageBits::COMPUTE_SHADER);
    }

    void SCGISystem::DispatchScreenDenoise(
        nri::CommandBuffer *cmd,
        SCGIViewState &view,
        ICamera *camera,
        const glm::mat4 &projection,
        const glm::mat4 &prevViewProj,
        bool prevViewProjValid,
        const SCGIRuntimeParams &params)
    {
        IGN_PROFILE_FUNCTION();
        if (!cmd || !view.IsInitialized() || !camera || !m_ScreenDenoisePipe || !m_ScreenDenoisePL)
            return;

        const auto &nri = DeviceManager::GetInstance()->GetCoreInterface();
        const uint32_t curr = view.historyPingPong & 1u;
        const uint32_t prev = curr ^ 1u;
        const glm::mat4 viewInv = glm::inverse(camera->GetView());
        const glm::mat4 projInv = glm::inverse(projection);
        const float stability = std::clamp(params.temporalStability, 0.50f, 0.98f);
        float alpha = std::clamp(1.0f - stability, 0.04f, 0.50f);
        bool histValid = view.historyValid && prevViewProjValid;
        if (m_ZeroBounceFrames > 0u)
        {
            alpha = 1.0f;
            histValid = false;
        }
        else if (m_LightingAdaptFrames > 0u)
        {
            alpha = std::max(alpha, 0.40f);
        }

        auto runDenoisePass = [&](uint32_t cbIdx, uint32_t mode, uint32_t stepSize,
            const Ref<Texture> &inIrr, const Ref<Texture> &outIrr,
            const Ref<Texture> &inHist, const Ref<Texture> &outHist, const char *label)
        {
            BarrierTex(nri, cmd, outIrr, nri::Layout::SHADER_RESOURCE_STORAGE,
                nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER);
            BarrierTex(nri, cmd, outHist, nri::Layout::SHADER_RESOURCE_STORAGE,
                nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER);

            ScreenDenoiseCB cb{};
            cb.prevViewProj = prevViewProj;
            cb.viewInv = viewInv;
            cb.projInv = projInv;
            cb.prevCamPos = glm::vec4(view.historyValid ? view.prevCameraPos : camera->position, 1.0f);
            cb.resAndMode = glm::uvec4(view.resolveWidth, view.resolveHeight, mode, stepSize);
            cb.temporalParams = glm::vec4(alpha, histValid ? 1.0f : 0.0f,
                1.0f / static_cast<float>(view.resolveWidth), 1.0f / static_cast<float>(view.resolveHeight));
            Ref<ConstantBuffer> &denoiseCB = m_ScreenDenoiseCBs[m_CBSlot][cbIdx];
            denoiseCB->SetData(&cb, sizeof(cb));

            BindingSetDesc bsDesc;
            bsDesc.AddItem(BindingSetItem::ConstantBuffer(0, denoiseCB->GetDescriptor()));
            bsDesc.AddItem(BindingSetItem::TextureSRV(0, inIrr->GetShaderResourceView()));
            bsDesc.AddItem(BindingSetItem::TextureSRV(1, view.quarterDepthNormal[curr]->GetShaderResourceView()));
            bsDesc.AddItem(BindingSetItem::TextureSRV(2, view.quarterDepthNormal[prev]->GetShaderResourceView()));
            bsDesc.AddItem(BindingSetItem::TextureSRV(3, inHist->GetShaderResourceView()));
            bsDesc.AddItem(BindingSetItem::TextureUAV(0, outIrr->GetStorageView(0)));
            bsDesc.AddItem(BindingSetItem::TextureUAV(1, outHist->GetStorageView(0)));
            bsDesc.AddItem(BindingSetItem::Sampler(0, m_LinearClampSampler));

            Ref<BindingSet> bs = BindingCache::GetOrCreateBindingSet(bsDesc, m_ScreenDenoisePL, 0, label);
            if (bs && bs->GetHandle())
            {
                nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::COMPUTE, *m_ScreenDenoisePL);
                nri.CmdSetPipeline(*cmd, *m_ScreenDenoisePipe);
                nri::SetDescriptorSetDesc s0 = { 0, bs->GetHandle(), nri::BindPoint::COMPUTE };
                nri.CmdSetDescriptorSet(*cmd, s0);
                nri.CmdDispatch(*cmd, { (view.resolveWidth + 7u) / 8u, (view.resolveHeight + 7u) / 8u, 1u });
            }

            BarrierTex(nri, cmd, outIrr, nri::Layout::SHADER_RESOURCE,
                nri::AccessBits::SHADER_RESOURCE, nri::StageBits::COMPUTE_SHADER);
            BarrierTex(nri, cmd, outHist, nri::Layout::SHADER_RESOURCE,
                nri::AccessBits::SHADER_RESOURCE, nri::StageBits::COMPUTE_SHADER);
        };

        // Pass 1: Temporal reprojection -> quarterIrradiance[1] & quarterHistory[curr]
        runDenoisePass(0u, 0u, 1u, view.quarterIrradiance[0], view.quarterIrradiance[1],
            view.quarterHistory[prev], view.quarterHistory[curr], "SCGI TemporalDenoise");
        // Pass 2: À-Trous step 1 -> quarterIrradiance[0]
        runDenoisePass(1u, 1u, 1u, view.quarterIrradiance[1], view.quarterIrradiance[0],
            view.quarterHistory[curr], view.quarterHistory[prev], "SCGI ATrous1");
        // Pass 3: À-Trous step 2 -> quarterIrradiance[1]
        runDenoisePass(2u, 1u, 2u, view.quarterIrradiance[0], view.quarterIrradiance[1],
            view.quarterHistory[curr], view.quarterHistory[prev], "SCGI ATrous2");
        // Pass 4: À-Trous step 4 -> quarterIrradiance[0]
        runDenoisePass(3u, 1u, 4u, view.quarterIrradiance[1], view.quarterIrradiance[0],
            view.quarterHistory[curr], view.quarterHistory[prev], "SCGI ATrous4");
        if (params.resolveHalfRes)
        {
            // Pass 5 (half-res only): À-Trous step 8 -> quarterIrradiance[1] (±15 half-res = ±30 full-res px radius)
            runDenoisePass(4u, 1u, 8u, view.quarterIrradiance[0], view.quarterIrradiance[1],
                view.quarterHistory[curr], view.quarterHistory[prev], "SCGI ATrous8");
            view.finalResolveSlot = 1u;
        }
        else
        {
            view.finalResolveSlot = 0u;
        }
    }

    void SCGISystem::DispatchScreenUpsample(
        nri::CommandBuffer *cmd,
        SCGIViewState &view,
        const Ref<Texture> &depthTex,
        const Ref<Texture> &normalTex,
        ICamera *camera,
        const glm::mat4 &projection)
    {
        IGN_PROFILE_FUNCTION();
        if (!cmd || !view.IsInitialized() || !camera || !depthTex || !normalTex || !m_ScreenUpsamplePipe || !m_ScreenUpsamplePL)
            return;

        const auto &nri = DeviceManager::GetInstance()->GetCoreInterface();
        const uint32_t curr = view.historyPingPong & 1u;

        BarrierTex(nri, cmd, view.diffuseOutput, nri::Layout::SHADER_RESOURCE_STORAGE,
            nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER);

        ScreenUpsampleCB cb{};
        cb.projInv = glm::inverse(projection);
        cb.viewInv = glm::inverse(camera->GetView());
        cb.outAndFullRes = glm::uvec4(view.outWidth, view.outHeight, view.renderWidth, view.renderHeight);
        cb.resolveRes = glm::uvec4(view.resolveWidth, view.resolveHeight, 0u, 0u);
        Ref<ConstantBuffer> &upsampleCB = m_ScreenUpsampleCBs[m_CBSlot];
        upsampleCB->SetData(&cb, sizeof(cb));

        BindingSetDesc bsDesc;
        bsDesc.AddItem(BindingSetItem::ConstantBuffer(0, upsampleCB->GetDescriptor()));
        bsDesc.AddItem(BindingSetItem::TextureSRV(0, depthTex->GetShaderResourceView()));
        bsDesc.AddItem(BindingSetItem::TextureSRV(1, normalTex->GetShaderResourceView()));
        bsDesc.AddItem(BindingSetItem::TextureSRV(2, view.quarterIrradiance[view.finalResolveSlot & 1u]->GetShaderResourceView()));
        bsDesc.AddItem(BindingSetItem::TextureSRV(3, view.quarterDepthNormal[curr]->GetShaderResourceView()));
        bsDesc.AddItem(BindingSetItem::TextureUAV(0, view.diffuseOutput->GetStorageView(0)));

        Ref<BindingSet> bs = BindingCache::GetOrCreateBindingSet(bsDesc, m_ScreenUpsamplePL, 0, "SCGI ScreenUpsample");
        if (bs && bs->GetHandle())
        {
            nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::COMPUTE, *m_ScreenUpsamplePL);
            nri.CmdSetPipeline(*cmd, *m_ScreenUpsamplePipe);
            nri::SetDescriptorSetDesc s0 = { 0, bs->GetHandle(), nri::BindPoint::COMPUTE };
            nri.CmdSetDescriptorSet(*cmd, s0);
            nri.CmdDispatch(*cmd, { (view.outWidth + 7u) / 8u, (view.outHeight + 7u) / 8u, 1u });
        }

        BarrierTex(nri, cmd, view.diffuseOutput, nri::Layout::SHADER_RESOURCE,
            nri::AccessBits::SHADER_RESOURCE, nri::StageBits::FRAGMENT_SHADER | nri::StageBits::COMPUTE_SHADER);

        // Advance per-view history for next frame (PatchSH uses canonical non-ping-pong slots 0=temporal, 1=filtered)
        if (m_ZeroBounceFrames > 0u) --m_ZeroBounceFrames;
        if (m_LightingAdaptFrames > 0u) --m_LightingAdaptFrames;
        view.prevCameraPos = camera->position;
        view.historyValid = true;
        view.historyPingPong ^= 1u;
    }

    void SCGISystem::DispatchDebugView(
        nri::CommandBuffer *cmd,
        const SCGIViewState *view,
        const Ref<Texture> &depthTex,
        const Ref<Texture> &normalTex,
        const Ref<Texture> &outTexture,
        ICamera *camera,
        const glm::mat4 &projection,
        int32_t renderMode,
        uint32_t frameSlot,
        const SCGIRuntimeParams &params)
    {
        IGN_PROFILE_FUNCTION();
        if (!cmd || !camera || !depthTex || !normalTex || !outTexture || !outTexture->GetHandle())
            return;

        const bool useRT = m_LastUsedRayQuery && m_SceneAccel.IsRayQueryReady() && m_DebugViewRTPipe && m_DebugViewRTPL;
        nri::Pipeline *pipe = useRT ? m_DebugViewRTPipe : m_DebugViewBVHPipe;
        nri::PipelineLayout *pl = useRT ? m_DebugViewRTPL : m_DebugViewBVHPL;
        nri::Descriptor *accelDesc = useRT ? m_SceneAccel.GetTLASDescriptor() : m_SceneAccel.GetTLASNodeSRV();
        if (!pipe || !pl || !accelDesc || !m_SceneAccel.GetInstanceSRV(frameSlot))
            return;

        const uint32_t outW = static_cast<uint32_t>(std::max(outTexture->GetWidth(), 1));
        const uint32_t outH = static_cast<uint32_t>(std::max(outTexture->GetHeight(), 1));

        const uint32_t activeCascades = std::clamp(params.activeCascades, 2u, kSCGINumCascades);

        DebugViewCB cb{};
        cb.projInv = glm::inverse(projection);
        cb.viewInv = glm::inverse(camera->GetView());
        cb.camPosAndMode = glm::vec4(camera->position, static_cast<float>(renderMode));
        cb.outResAndFlags = glm::uvec4(outW, outH, m_SceneAccel.GetInstanceCount(), m_SceneAccel.GetTLASRootNode());
        cb.cellAndHalfExtent = glm::vec4(std::max(params.baseCellSize, 0.05f), std::max(params.baseHalfExtent, 1.0f), std::max(params.intensity, 0.0f), 0.0f);
        cb.cascadeInfo = glm::uvec4(activeCascades, 0u, 0u, 0u);
        cb.terrain = m_SceneAccel.GetTerrainDesc();
        Ref<ConstantBuffer> &dbgCB = m_DebugViewCBs[m_CBSlot];
        dbgCB->SetData(&cb, sizeof(cb));

        constexpr uint32_t shSlot = 1u; // Canonical filtered SH (PatchSH[1])
        nri::Descriptor *diffSRV = (view && view->diffuseOutput) ? view->diffuseOutput->GetShaderResourceView() : Renderer::GetBlackTexture()->GetShaderResourceView();

        BindingSetDesc bsDesc;
        bsDesc.AddItem(BindingSetItem::ConstantBuffer(0, dbgCB->GetDescriptor()));
        bsDesc.AddItem(BindingSetItem::TextureSRV(0, depthTex->GetShaderResourceView()));
        bsDesc.AddItem(BindingSetItem::TextureSRV(1, normalTex->GetShaderResourceView()));
        bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(2, m_SceneAccel.GetInstanceSRV(frameSlot)));
        bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(3, m_SceneAccel.GetVertexSRV()));
        bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(4, m_SceneAccel.GetIndexSRV()));
        bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(5, m_SceneAccel.GetBLASNodeSRV()));
        bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(6, m_SceneAccel.GetBLASTriIndexSRV()));
        bsDesc.AddItem(useRT ? BindingSetItem::AccelerationStructure(7, accelDesc) : BindingSetItem::StructuredBufferSRV(7, accelDesc));
        bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(8, m_PatchCache.GetHashTableSRV()));
        bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(9, m_PatchCache.GetPatchMetaSRV()));
        bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(10, m_PatchCache.GetPatchSHSRV(shSlot)));
        bsDesc.AddItem(BindingSetItem::TextureSRV(11, diffSRV));
        bsDesc.AddItem(BindingSetItem::TextureUAV(0, outTexture->GetStorageView(0)));
        bsDesc.AddItem(BindingSetItem::Sampler(0, m_LinearClampSampler));

        const auto &nri = DeviceManager::GetInstance()->GetCoreInterface();
        Ref<BindingSet> bs = BindingCache::GetOrCreateBindingSet(bsDesc, pl, 0, useRT ? "SCGI DebugView RT" : "SCGI DebugView BVH");
        if (bs && bs->GetHandle())
        {
            nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::COMPUTE, *pl);
            nri.CmdSetPipeline(*cmd, *pipe);
            nri::SetDescriptorSetDesc s0 = { 0, bs->GetHandle(), nri::BindPoint::COMPUTE };
            nri.CmdSetDescriptorSet(*cmd, s0);
            if (nri::DescriptorSet *bindlessSet = BindlessSystem::GetDescriptorSet())
            {
                nri::SetDescriptorSetDesc s1 = { 1, bindlessSet, nri::BindPoint::COMPUTE };
                nri.CmdSetDescriptorSet(*cmd, s1);
            }
            nri.CmdDispatch(*cmd, { (outW + 7u) / 8u, (outH + 7u) / 8u, 1u });
        }
    }
}
