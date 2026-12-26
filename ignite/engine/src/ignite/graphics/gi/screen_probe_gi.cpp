// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"

#include "screen_probe_gi.hpp"
#include "global_sdf_clipmap.hpp"
#include "gpu_scene_buffer.hpp"
#include "surface_cache_atlas.hpp"
#include "ignite/core/device/device_manager.hpp"
#include "ignite/core/profiler/profiler.hpp"
#include "ignite/graphics/binding_cache.hpp"
#include "ignite/graphics/bindless_system.hpp"
#include "ignite/graphics/gpu_timer.hpp"
#include "ignite/graphics/gpu_upload_sync.hpp"
#include "ignite/graphics/shader.hpp"
#include "ignite/graphics/texture.hpp"
#include "ignite/scene/icamera.hpp"

#include <glm/gtc/constants.hpp>
#include <algorithm>
#include <cmath>

namespace ignite
{
    namespace
    {
        void BuildBasisCPU(const glm::vec3 &N, glm::vec3 &T, glm::vec3 &B)
        {
            const float s = (N.z >= 0.0f) ? 1.0f : -1.0f;
            const float a = -1.0f / (s + N.z);
            const float b = N.x * N.y * a;
            T = glm::vec3(1.0f + s * N.x * N.x * a, s * b, -s * N.x);
            B = glm::vec3(b, s + N.y * N.y * a, -N.y);
        }

        glm::vec3 HemiOctDecodeCPU(const glm::vec2 &uv01, float &outJacobian)
        {
            const glm::vec2 p = uv01 * 2.0f - 1.0f;
            const float x = (p.x + p.y) * 0.5f;
            const float y = (p.x - p.y) * 0.5f;
            const float z = std::max(1.0f - std::abs(x) - std::abs(y), 0.0f);
            const glm::vec3 raw(x, y, z);
            const float invLen = 1.0f / std::sqrt(std::max(glm::dot(raw, raw), 1e-8f));
            outJacobian = invLen * invLen * invLen;
            return raw * invLen;
        }

        void SHBasisL2CPU(const glm::vec3 &n, float b[9])
        {
            b[0] = 0.28209479f;
            b[1] = 0.48860251f * n.y;
            b[2] = 0.48860251f * n.z;
            b[3] = 0.48860251f * n.x;
            b[4] = 1.09254843f * n.x * n.y;
            b[5] = 1.09254843f * n.y * n.z;
            b[6] = 0.31539157f * (3.0f * n.z * n.z - 1.0f);
            b[7] = 1.09254843f * n.x * n.z;
            b[8] = 0.54627422f * (n.x * n.x - n.y * n.y);
        }

        void BarrierTexture(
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
    }

    ScreenProbeGI::~ScreenProbeGI()
    {
        Shutdown();
    }

    void ScreenProbeGI::ProjectHemisphereToSHL2(
        const std::vector<glm::vec3> &radianceSamples,
        uint32_t octWidth,
        uint32_t octHeight,
        const glm::vec3 &probeNormal,
        glm::vec4 outCoeff[9])
    {
        for (int i = 0; i < 9; ++i)
            outCoeff[i] = glm::vec4(0.0f);

        if (octWidth == 0u || octHeight == 0u || radianceSamples.size() < static_cast<size_t>(octWidth) * octHeight)
            return;

        const glm::vec3 N = glm::normalize(probeNormal);
        glm::vec3 T, B;
        BuildBasisCPU(N, T, B);

        glm::vec3 accum[9]{};
        float weightSum = 0.0f;

        for (uint32_t oy = 0u; oy < octHeight; ++oy)
        {
            for (uint32_t ox = 0u; ox < octWidth; ++ox)
            {
                const glm::vec2 uv = (glm::vec2(ox, oy) + 0.5f) / glm::vec2(octWidth, octHeight);
                float jacobian = 1.0f;
                const glm::vec3 localDir = HemiOctDecodeCPU(uv, jacobian);
                const glm::vec3 worldDir = glm::normalize(T * localDir.x + B * localDir.y + N * localDir.z);

                const glm::vec3 rad = glm::max(radianceSamples[static_cast<size_t>(oy) * octWidth + ox], glm::vec3(0.0f));
                float basis[9];
                SHBasisL2CPU(worldDir, basis);
                for (int m = 0; m < 9; ++m)
                    accum[m] += rad * (basis[m] * jacobian);
                weightSum += jacobian;
            }
        }

        if (weightSum <= 1e-6f)
            return;

        constexpr float kTwoPi = 2.0f * glm::pi<float>();
        const float normScale = kTwoPi / weightSum;
        constexpr float a1 = 2.0f / 3.0f;
        constexpr float a2 = 0.25f;

        outCoeff[0] = glm::vec4(accum[0] * normScale, 0.0f);
        for (int m = 1; m <= 3; ++m)
            outCoeff[m] = glm::vec4(accum[m] * (normScale * a1), 0.0f);
        for (int m = 4; m < 9; ++m)
            outCoeff[m] = glm::vec4(accum[m] * (normScale * a2), 0.0f);
    }

    void ScreenProbeGI::ResetHistory()
    {
        m_HistoryValid = false;
    }

    void ScreenProbeGI::DestroyResources()
    {
        auto *dm = DeviceManager::GetInstance();
        if (dm && dm->GetDevice())
        {
            GPUUploadSync::DeviceWaitIdle(dm->GetDevice());
            BindingCache::Clear();
            const auto &nri = dm->GetCoreInterface();
            for (int i = 0; i < 2; ++i)
            {
                if (m_HeaderSRV[i]) { nri.DestroyDescriptor(m_HeaderSRV[i]); m_HeaderSRV[i] = nullptr; }
                if (m_HeaderUAV[i]) { nri.DestroyDescriptor(m_HeaderUAV[i]); m_HeaderUAV[i] = nullptr; }
                if (m_HeaderBuffers[i]) { nri.DestroyBuffer(m_HeaderBuffers[i]); m_HeaderBuffers[i] = nullptr; }
                if (m_SHSRV[i]) { nri.DestroyDescriptor(m_SHSRV[i]); m_SHSRV[i] = nullptr; }
                if (m_SHUAV[i]) { nri.DestroyDescriptor(m_SHUAV[i]); m_SHUAV[i] = nullptr; }
                if (m_SHBuffers[i]) { nri.DestroyBuffer(m_SHBuffers[i]); m_SHBuffers[i] = nullptr; }
            }
            if (m_RawSHSRV) { nri.DestroyDescriptor(m_RawSHSRV); m_RawSHSRV = nullptr; }
            if (m_RawSHUAV) { nri.DestroyDescriptor(m_RawSHUAV); m_RawSHUAV = nullptr; }
            if (m_RawSHBuffer) { nri.DestroyBuffer(m_RawSHBuffer); m_RawSHBuffer = nullptr; }
        }
        m_ProbeRadianceAtlas.reset();
        m_DiffuseOutput.reset();
        m_Initialized = false;
        m_HistoryValid = false;
    }

    void ScreenProbeGI::DestroyPipelines()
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
            dp(m_PlacePipeline);
            dp(m_TracePipeline);
            dp(m_ProjectPipeline);
            dp(m_FilterPipeline);
            dp(m_IntegratePipeline);
            dl(m_PlacePipelineLayout);
            dl(m_TracePipelineLayout);
            dl(m_ProjectPipelineLayout);
            dl(m_FilterPipelineLayout);
            dl(m_IntegratePipelineLayout);
            if (m_LinearClampSampler) { nri.DestroyDescriptor(m_LinearClampSampler); m_LinearClampSampler = nullptr; }
            if (m_LinearWrapSampler) { nri.DestroyDescriptor(m_LinearWrapSampler); m_LinearWrapSampler = nullptr; }
        }
        m_PlaceCB.reset();
        m_TraceCB.reset();
        m_ProjectCB.reset();
        m_FilterCB.reset();
        m_IntegrateCB.reset();
        m_PlaceShader.reset();
        m_TraceShader.reset();
        m_ProjectShader.reset();
        m_FilterShader.reset();
        m_IntegrateShader.reset();
    }

    void ScreenProbeGI::Shutdown()
    {
        DestroyResources();
        DestroyPipelines();
    }

    bool ScreenProbeGI::Resize(uint32_t renderWidth, uint32_t renderHeight, const ScreenProbeConfig &config)
    {
        const uint32_t safeW = std::max(renderWidth, 1u);
        const uint32_t safeH = std::max(renderHeight, 1u);
        ScreenProbeConfig safeCfg = config;
        safeCfg.tileSize = std::max(config.tileSize, 8u);
        safeCfg.octWidth = std::max(config.octWidth, 4u);
        safeCfg.octHeight = std::max(config.octHeight, 4u);
        safeCfg.integrateScale = std::clamp(config.integrateScale, 0.25f, 1.0f);

        if (m_Initialized && m_RenderWidth == safeW && m_RenderHeight == safeH && m_Config == safeCfg)
            return false;

        DestroyResources();
        m_RenderWidth = safeW;
        m_RenderHeight = safeH;
        m_Config = safeCfg;
        m_ProbeGridW = std::max(1u, (m_RenderWidth + m_Config.tileSize - 1u) / m_Config.tileSize);
        m_ProbeGridH = std::max(1u, (m_RenderHeight + m_Config.tileSize - 1u) / m_Config.tileSize);
        m_ProbeCount = m_ProbeGridW * m_ProbeGridH;

        CreateResources();
        return true;
    }

    void ScreenProbeGI::CreateResources()
    {
        auto *dm = DeviceManager::GetInstance();
        if (!dm || !dm->GetDevice() || m_ProbeCount == 0u)
            return;

        const auto &nri = dm->GetCoreInterface();
        nri::Device *device = dm->GetDevice();

        auto createStructuredPair = [&](uint32_t stride, const char *name,
            std::array<nri::Buffer *, 2> &bufs,
            std::array<nri::Descriptor *, 2> &srvs,
            std::array<nri::Descriptor *, 2> &uavs)
        {
            const uint64_t bytes = static_cast<uint64_t>(m_ProbeCount) * stride;
            for (int i = 0; i < 2; ++i)
            {
                nri::BufferDesc bd{};
                bd.size = bytes;
                bd.structureStride = stride;
                bd.usage = nri::BufferUsageBits::SHADER_RESOURCE | nri::BufferUsageBits::SHADER_RESOURCE_STORAGE;
                if (nri.CreateCommittedBuffer(*device, nri::MemoryLocation::DEVICE, 1.0f, bd, bufs[i]) != nri::Result::SUCCESS)
                    return;
                nri.SetDebugName(reinterpret_cast<nri::Object *>(bufs[i]), name);

                nri::BufferViewDesc srvDesc{};
                srvDesc.buffer = bufs[i];
                srvDesc.type = nri::BufferView::STRUCTURED_BUFFER;
                srvDesc.size = bytes;
                srvDesc.structureStride = stride;
                nri.CreateBufferView(srvDesc, srvs[i]);

                nri::BufferViewDesc uavDesc{};
                uavDesc.buffer = bufs[i];
                uavDesc.type = nri::BufferView::STORAGE_STRUCTURED_BUFFER;
                uavDesc.size = bytes;
                uavDesc.structureStride = stride;
                nri.CreateBufferView(uavDesc, uavs[i]);
            }
        };

        createStructuredPair(sizeof(ScreenProbeHeader), "[SCGI ProbeHeaders]", m_HeaderBuffers, m_HeaderSRV, m_HeaderUAV);
        createStructuredPair(sizeof(ScreenProbeSH), "[SCGI ProbeSH]", m_SHBuffers, m_SHSRV, m_SHUAV);

        {
            const uint64_t bytes = static_cast<uint64_t>(m_ProbeCount) * sizeof(ScreenProbeSH);
            nri::BufferDesc bd{};
            bd.size = bytes;
            bd.structureStride = sizeof(ScreenProbeSH);
            bd.usage = nri::BufferUsageBits::SHADER_RESOURCE | nri::BufferUsageBits::SHADER_RESOURCE_STORAGE;
            if (nri.CreateCommittedBuffer(*device, nri::MemoryLocation::DEVICE, 1.0f, bd, m_RawSHBuffer) == nri::Result::SUCCESS)
            {
                nri.SetDebugName(reinterpret_cast<nri::Object *>(m_RawSHBuffer), "[SCGI ProbeRawSH]");

                nri::BufferViewDesc srvDesc{};
                srvDesc.buffer = m_RawSHBuffer;
                srvDesc.type = nri::BufferView::STRUCTURED_BUFFER;
                srvDesc.size = bytes;
                srvDesc.structureStride = sizeof(ScreenProbeSH);
                nri.CreateBufferView(srvDesc, m_RawSHSRV);

                nri::BufferViewDesc uavDesc{};
                uavDesc.buffer = m_RawSHBuffer;
                uavDesc.type = nri::BufferView::STORAGE_STRUCTURED_BUFFER;
                uavDesc.size = bytes;
                uavDesc.structureStride = sizeof(ScreenProbeSH);
                nri.CreateBufferView(uavDesc, m_RawSHUAV);
            }
        }

        const nri::Format hdrFormat = dm->IsStorageImageExtendedFormatsSupported()
            ? nri::Format::R11_G11_B10_UFLOAT
            : nri::Format::RGBA16_SFLOAT;

        {
            TextureCreateInfo radInfo{};
            radInfo.width = m_ProbeGridW * m_Config.octWidth;
            radInfo.height = m_ProbeGridH * m_Config.octHeight;
            radInfo.depth = 1;
            radInfo.mipLevels = 1;
            radInfo.arraySize = 1;
            radInfo.sampleCount = 1;
            radInfo.dimension = nri::TextureType::TEXTURE_2D;
            radInfo.format = hdrFormat;
            radInfo.isRenderTarget = false;
            radInfo.isUAV = true;
            radInfo.bindless = true;
            radInfo.forceBindless = true;
            radInfo.samplerLinearFiltering = true;
            radInfo.initialLayout = nri::Layout::SHADER_RESOURCE;
            radInfo.initialAccess = nri::AccessBits::SHADER_RESOURCE;
            radInfo.initialStages = nri::StageBits::COMPUTE_SHADER;
            m_ProbeRadianceAtlas = Texture::Create(radInfo, "[SCGI ProbeRadiance]");
        }

        {
            TextureCreateInfo diffInfo{};
            diffInfo.width = std::max(1u, static_cast<uint32_t>(std::round(static_cast<float>(m_RenderWidth) * m_Config.integrateScale)));
            diffInfo.height = std::max(1u, static_cast<uint32_t>(std::round(static_cast<float>(m_RenderHeight) * m_Config.integrateScale)));
            diffInfo.depth = 1;
            diffInfo.mipLevels = 1;
            diffInfo.arraySize = 1;
            diffInfo.sampleCount = 1;
            diffInfo.dimension = nri::TextureType::TEXTURE_2D;
            diffInfo.format = hdrFormat;
            diffInfo.isRenderTarget = false;
            diffInfo.isUAV = true;
            diffInfo.bindless = true;
            diffInfo.forceBindless = true;
            diffInfo.samplerLinearFiltering = true;
            diffInfo.samplerAddressU = nri::AddressMode::CLAMP_TO_EDGE;
            diffInfo.samplerAddressV = nri::AddressMode::CLAMP_TO_EDGE;
            diffInfo.initialLayout = nri::Layout::SHADER_RESOURCE;
            diffInfo.initialAccess = nri::AccessBits::SHADER_RESOURCE;
            diffInfo.initialStages = nri::StageBits::FRAGMENT_SHADER | nri::StageBits::COMPUTE_SHADER;
            m_DiffuseOutput = Texture::Create(diffInfo, "[SCGI DiffuseOutput]");
        }

        if (BindlessSystem::HasPendingWrites())
            BindlessSystem::FlushPendingWrites();

        m_Initialized = (m_HeaderBuffers[0] != nullptr && m_SHBuffers[0] != nullptr && m_RawSHBuffer != nullptr && m_ProbeRadianceAtlas && m_DiffuseOutput);
        m_HistoryValid = false;
    }

    void ScreenProbeGI::EnsurePipelines()
    {
        if (m_PlacePipeline && m_TracePipeline && m_ProjectPipeline && m_FilterPipeline && m_IntegratePipeline)
            return;

        auto *dm = DeviceManager::GetInstance();
        if (!dm || !dm->GetDevice())
            return;
        const auto &nri = dm->GetCoreInterface();
        nri::Device *device = dm->GetDevice();

        if (!m_PlaceCB) m_PlaceCB = ConstantBuffer::Create(sizeof(PlaceCB), true, 1, "[SCGI ProbePlaceCB]");
        if (!m_TraceCB) m_TraceCB = ConstantBuffer::Create(sizeof(TraceCB), true, 1, "[SCGI ProbeTraceCB]");
        if (!m_ProjectCB) m_ProjectCB = ConstantBuffer::Create(sizeof(ProjectCB), true, 1, "[SCGI ProbeProjectCB]");
        if (!m_FilterCB) m_FilterCB = ConstantBuffer::Create(sizeof(FilterCB), true, 1, "[SCGI ProbeFilterCB]");
        if (!m_IntegrateCB) m_IntegrateCB = ConstantBuffer::Create(sizeof(IntegrateCB), true, 1, "[SCGI ProbeIntegrateCB]");

        if (!m_LinearClampSampler)
        {
            nri::SamplerDesc sd{};
            sd.filters = { nri::Filter::LINEAR, nri::Filter::LINEAR, nri::Filter::LINEAR };
            sd.addressModes = { nri::AddressMode::CLAMP_TO_EDGE, nri::AddressMode::CLAMP_TO_EDGE, nri::AddressMode::CLAMP_TO_EDGE };
            sd.mipMax = 1.0f;
            nri.CreateSampler(*device, sd, m_LinearClampSampler);
        }
        if (!m_LinearWrapSampler)
        {
            nri::SamplerDesc sd{};
            sd.filters = { nri::Filter::LINEAR, nri::Filter::LINEAR, nri::Filter::LINEAR };
            sd.addressModes = { nri::AddressMode::REPEAT, nri::AddressMode::REPEAT, nri::AddressMode::REPEAT };
            sd.mipMax = 1.0f;
            nri.CreateSampler(*device, sd, m_LinearWrapSampler);
        }

        if (!m_PlaceShader) m_PlaceShader = Shader::Create("resources/shaders/gi_sc_probe_place.compute.hlsl", UMBRA_SHADER_TYPE_COMPUTE, false);
        if (!m_TraceShader) m_TraceShader = Shader::Create("resources/shaders/gi_sc_probe_trace.compute.hlsl", UMBRA_SHADER_TYPE_COMPUTE, false);
        if (!m_ProjectShader) m_ProjectShader = Shader::Create("resources/shaders/gi_sc_probe_project.compute.hlsl", UMBRA_SHADER_TYPE_COMPUTE, false);
        if (!m_FilterShader) m_FilterShader = Shader::Create("resources/shaders/gi_sc_probe_filter.compute.hlsl", UMBRA_SHADER_TYPE_COMPUTE, false);
        if (!m_IntegrateShader) m_IntegrateShader = Shader::Create("resources/shaders/gi_sc_probe_integrate.compute.hlsl", UMBRA_SHADER_TYPE_COMPUTE, false);

        if (!m_PlacePipelineLayout)
        {
            m_PlaceLayout = {};
            m_PlaceLayout.SetRegisterSpace(0)
                .SetVisibility(nri::StageBits::COMPUTE_SHADER)
                .AddItem(BindingLayoutItem::VolatileConstantBuffer(0))
                .AddItem(BindingLayoutItem::TextureSRV(0))
                .AddItem(BindingLayoutItem::TextureSRV(1))
                .AddItem(BindingLayoutItem::StructuredBufferUAV(0));
            m_PlacePipelineLayout = m_PlaceLayout.CreatePipelineLayout(nri::StageBits::COMPUTE_SHADER, device);
        }
        if (!m_TracePipelineLayout)
        {
            m_TraceLayout = {};
            m_TraceLayout.SetRegisterSpace(0)
                .SetVisibility(nri::StageBits::COMPUTE_SHADER)
                .AddItem(BindingLayoutItem::VolatileConstantBuffer(0))
                .AddItem(BindingLayoutItem::StructuredBufferSRV(0))
                .AddItem(BindingLayoutItem::StructuredBufferSRV(1))
                .AddItem(BindingLayoutItem::StructuredBufferSRV(2))
                .AddItem(BindingLayoutItem::StructuredBufferSRV(3))
                .AddItem(BindingLayoutItem::StructuredBufferSRV(4))
                .AddItem(BindingLayoutItem::TextureSRV(5))
                .AddItem(BindingLayoutItem::TextureSRV(6))
                .AddItem(BindingLayoutItem::TextureUAV(0))
                .AddItem(BindingLayoutItem::Sampler(0))
                .AddItem(BindingLayoutItem::Sampler(1));
            const BindingLayoutDesc bindlessLayout = BindlessSystem::GetBindingLayout();
            m_TracePipelineLayout = BindingLayoutDesc::CreatePipelineLayout(
                { m_TraceLayout, bindlessLayout }, nri::StageBits::ALL, device);
        }
        if (!m_ProjectPipelineLayout)
        {
            m_ProjectLayout = {};
            m_ProjectLayout.SetRegisterSpace(0)
                .SetVisibility(nri::StageBits::COMPUTE_SHADER)
                .AddItem(BindingLayoutItem::VolatileConstantBuffer(0))
                .AddItem(BindingLayoutItem::StructuredBufferSRV(0))
                .AddItem(BindingLayoutItem::TextureSRV(1))
                .AddItem(BindingLayoutItem::StructuredBufferUAV(0));
            m_ProjectPipelineLayout = m_ProjectLayout.CreatePipelineLayout(nri::StageBits::COMPUTE_SHADER, device);
        }
        if (!m_FilterPipelineLayout)
        {
            m_FilterLayout = {};
            m_FilterLayout.SetRegisterSpace(0)
                .SetVisibility(nri::StageBits::COMPUTE_SHADER)
                .AddItem(BindingLayoutItem::VolatileConstantBuffer(0))
                .AddItem(BindingLayoutItem::StructuredBufferSRV(0))
                .AddItem(BindingLayoutItem::StructuredBufferSRV(1))
                .AddItem(BindingLayoutItem::StructuredBufferSRV(2))
                .AddItem(BindingLayoutItem::StructuredBufferSRV(3))
                .AddItem(BindingLayoutItem::StructuredBufferUAV(0));
            m_FilterPipelineLayout = m_FilterLayout.CreatePipelineLayout(nri::StageBits::COMPUTE_SHADER, device);
        }
        if (!m_IntegratePipelineLayout)
        {
            m_IntegrateLayout = {};
            m_IntegrateLayout.SetRegisterSpace(0)
                .SetVisibility(nri::StageBits::COMPUTE_SHADER)
                .AddItem(BindingLayoutItem::VolatileConstantBuffer(0))
                .AddItem(BindingLayoutItem::TextureSRV(0))
                .AddItem(BindingLayoutItem::TextureSRV(1))
                .AddItem(BindingLayoutItem::StructuredBufferSRV(2))
                .AddItem(BindingLayoutItem::StructuredBufferSRV(3))
                .AddItem(BindingLayoutItem::TextureUAV(0));
            m_IntegratePipelineLayout = m_IntegrateLayout.CreatePipelineLayout(nri::StageBits::COMPUTE_SHADER, device);
        }

        auto buildPipe = [&](nri::PipelineLayout *pl, const Ref<Shader> &sh, nri::Pipeline *&outPipe)
        {
            if (!outPipe && pl && sh && sh->IsValid())
            {
                nri::ComputePipelineDesc desc{};
                desc.pipelineLayout = pl;
                desc.shader = sh->GetShaderDesc();
                nri.CreateComputePipeline(*device, desc, outPipe);
            }
        };
        buildPipe(m_PlacePipelineLayout, m_PlaceShader, m_PlacePipeline);
        buildPipe(m_TracePipelineLayout, m_TraceShader, m_TracePipeline);
        buildPipe(m_ProjectPipelineLayout, m_ProjectShader, m_ProjectPipeline);
        buildPipe(m_FilterPipelineLayout, m_FilterShader, m_FilterPipeline);
        buildPipe(m_IntegratePipelineLayout, m_IntegrateShader, m_IntegratePipeline);
    }

    void ScreenProbeGI::Build(
        nri::CommandBuffer *cmd,
        const Ref<Texture> &depthTexture,
        const Ref<Texture> &normalTexture,
        const Ref<Texture> &minZHiZTexture,
        uint32_t minZHiZMipCount,
        const Ref<Texture> &prevSceneColor,
        bool prevSceneColorValid,
        ICamera *camera,
        const glm::mat4 &projection,
        const glm::mat4 &prevViewProj,
        bool prevViewProjValid,
        const GPUSceneBuffer &gpuScene,
        const SurfaceCacheAtlas &atlas,
        const GlobalSDFClipmap &globalSDF,
        const GI_GPUData &giData,
        int32_t enableIBL,
        uint64_t frameIndex,
        uint32_t frameSlot,
        GPUTimer *gpuTimer)
    {
        IGN_PROFILE_FUNCTION();

        if (!cmd || !m_Initialized || !camera || !depthTexture || !normalTexture
            || !minZHiZTexture || !gpuScene.HasGPUBuffers(frameSlot))
            return;

        EnsurePipelines();
        if (!m_PlacePipeline || !m_TracePipeline || !m_ProjectPipeline || !m_FilterPipeline || !m_IntegratePipeline)
            return;

        Ref<Texture> finalRadTex = atlas.GetFinalRadianceAtlas();
        Ref<Texture> depthAtlasTex = atlas.GetDepthAtlas();
        if (!finalRadTex || !depthAtlasTex)
            return;

        const auto &nri = DeviceManager::GetInstance()->GetCoreInterface();
        const uint32_t curr = m_CurrPingPong & 1u;
        const uint32_t prev = curr ^ 1u;
        const glm::mat4 projInv = glm::inverse(projection);
        const glm::mat4 viewInv = glm::inverse(camera->GetView());

        // 1. Place screen probes
        {
            const uint32_t zone = gpuTimer ? gpuTimer->BeginZone(cmd, "GI.SC.ProbePlace") : 0u;

            nri::BufferBarrierDesc bufB{};
            bufB.buffer = m_HeaderBuffers[curr];
            bufB.before = { nri::AccessBits::SHADER_RESOURCE, nri::StageBits::COMPUTE_SHADER };
            bufB.after = { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER };
            nri::BarrierDesc bd{};
            bd.buffers = &bufB;
            bd.bufferNum = 1;
            nri.CmdBarrier(*cmd, bd);

            PlaceCB cb{};
            cb.projInv = projInv;
            cb.viewInv = viewInv;
            cb.fullResAndGrid = glm::uvec4(m_RenderWidth, m_RenderHeight, m_ProbeGridW, m_ProbeGridH);
            cb.tileAndFrame = glm::uvec4(m_Config.tileSize, static_cast<uint32_t>(frameIndex), 0u, 0u);
            m_PlaceCB->SetData(&cb, sizeof(cb));

            BindingSetDesc bsDesc;
            bsDesc.AddItem(BindingSetItem::ConstantBuffer(0, m_PlaceCB->GetDescriptor()));
            bsDesc.AddItem(BindingSetItem::TextureSRV(0, depthTexture->GetShaderResourceView()));
            bsDesc.AddItem(BindingSetItem::TextureSRV(1, normalTexture->GetShaderResourceView()));
            bsDesc.AddItem(BindingSetItem::StructuredBufferUAV(0, m_HeaderUAV[curr]));
            Ref<BindingSet> bs = BindingCache::GetOrCreateBindingSet(bsDesc, m_PlacePipelineLayout, 0, "SCGI ProbePlace");
            if (bs && bs->GetHandle())
            {
                nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::COMPUTE, *m_PlacePipelineLayout);
                nri.CmdSetPipeline(*cmd, *m_PlacePipeline);
                nri::SetDescriptorSetDesc set0Desc = { 0, bs->GetHandle(), nri::BindPoint::COMPUTE };
                nri.CmdSetDescriptorSet(*cmd, set0Desc);
                nri.CmdDispatch(*cmd, { (m_ProbeGridW + 7u) / 8u, (m_ProbeGridH + 7u) / 8u, 1u });
            }

            if (gpuTimer) gpuTimer->EndZone(cmd, zone);
        }

        // 2. Hybrid Trace (Min-Z Hi-Z -> Global SDF + Surface Cache -> Sky)
        {
            const uint32_t zone = gpuTimer ? gpuTimer->BeginZone(cmd, "GI.SC.ProbeTrace") : 0u;

            nri::BufferBarrierDesc bufB{};
            bufB.buffer = m_HeaderBuffers[curr];
            bufB.before = { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER };
            bufB.after = { nri::AccessBits::SHADER_RESOURCE, nri::StageBits::COMPUTE_SHADER };
            nri::BarrierDesc bd{};
            bd.buffers = &bufB;
            bd.bufferNum = 1;
            nri.CmdBarrier(*cmd, bd);

            BarrierTexture(nri, cmd, m_ProbeRadianceAtlas, nri::Layout::SHADER_RESOURCE_STORAGE,
                nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER);

            const bool usePrevColor = (prevSceneColorValid && prevViewProjValid && prevSceneColor && prevSceneColor->GetHandle());
            nri::Descriptor *prevColorSRV = usePrevColor ? prevSceneColor->GetShaderResourceView() : depthTexture->GetShaderResourceView();

            TraceCB cb{};
            cb.projection = projection;
            cb.projectionInv = projInv;
            cb.viewInv = viewInv;
            cb.prevViewProj = prevViewProj;
            cb.sdf = globalSDF.GetParamsGPU();
            cb.terrain = gpuScene.GetTerrainDesc();
            for (int i = 0; i < 9; ++i)
                cb.skySH[i] = giData.skySH[i];
            cb.skyParams = glm::ivec4(
                giData.skyPrefilterCubeIndex,
                giData.skyPrefilterMipCount,
                (enableIBL != 0 && (giData.skyPrefilterCubeIndex >= 0 || giData.skySH[0].w > 0.5f)) ? 1 : 0,
                usePrevColor ? 1 : 0);
            cb.gridAndOct = glm::uvec4(m_ProbeGridW, m_ProbeGridH, m_Config.octWidth, m_Config.octHeight);
            cb.resAndSteps = glm::uvec4(m_RenderWidth, m_RenderHeight, m_Config.hizMaxSteps, m_Config.sdfMaxSteps);
            cb.hizAndFrame = glm::uvec4(
                static_cast<uint32_t>(std::max(minZHiZTexture->GetWidth(), 1)),
                static_cast<uint32_t>(std::max(minZHiZTexture->GetHeight(), 1)),
                minZHiZMipCount > 0u ? (minZHiZMipCount - 1u) : 0u,
                static_cast<uint32_t>(frameIndex));
            cb.atlasIndices = glm::uvec4(finalRadTex->GetBindlessIndex(), depthAtlasTex->GetBindlessIndex(), 0u, 0u);
            cb.cameraPlanes = glm::vec4(camera->nearPlane, camera->farPlane, 0.0f, 0.0f);
            m_TraceCB->SetData(&cb, sizeof(cb));

            BindingSetDesc bsDesc;
            bsDesc.AddItem(BindingSetItem::ConstantBuffer(0, m_TraceCB->GetDescriptor()));
            bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(0, m_HeaderSRV[curr]));
            bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(1, gpuScene.GetInstanceSRV(frameSlot)));
            bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(2, gpuScene.GetCardSRV(frameSlot)));
            bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(3, gpuScene.GetSpatialCellSRV(frameSlot)));
            bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(4, gpuScene.GetCellIndexSRV(frameSlot)));
            bsDesc.AddItem(BindingSetItem::TextureSRV(5, minZHiZTexture->GetShaderResourceView()));
            bsDesc.AddItem(BindingSetItem::TextureSRV(6, prevColorSRV));
            bsDesc.AddItem(BindingSetItem::TextureUAV(0, m_ProbeRadianceAtlas->GetStorageView(0)));
            bsDesc.AddItem(BindingSetItem::Sampler(0, m_LinearClampSampler));
            bsDesc.AddItem(BindingSetItem::Sampler(1, m_LinearWrapSampler));
            Ref<BindingSet> bs = BindingCache::GetOrCreateBindingSet(bsDesc, m_TracePipelineLayout, 0, "SCGI ProbeTrace");
            if (bs && bs->GetHandle())
            {
                nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::COMPUTE, *m_TracePipelineLayout);
                nri.CmdSetPipeline(*cmd, *m_TracePipeline);
                nri::SetDescriptorSetDesc set0Desc = { 0, bs->GetHandle(), nri::BindPoint::COMPUTE };
                nri.CmdSetDescriptorSet(*cmd, set0Desc);
                if (nri::DescriptorSet *bindlessSet = BindlessSystem::GetDescriptorSet())
                {
                    nri::SetDescriptorSetDesc set1Desc = { 1, bindlessSet, nri::BindPoint::COMPUTE };
                    nri.CmdSetDescriptorSet(*cmd, set1Desc);
                }
                const uint32_t atlasW = m_ProbeGridW * m_Config.octWidth;
                const uint32_t atlasH = m_ProbeGridH * m_Config.octHeight;
                nri.CmdDispatch(*cmd, { (atlasW + 7u) / 8u, (atlasH + 7u) / 8u, 1u });
            }

            if (gpuTimer) gpuTimer->EndZone(cmd, zone);
        }

        // 3a. Project each probe's upper-hemisphere octahedral radiance -> RawSH
        {
            const uint32_t zone = gpuTimer ? gpuTimer->BeginZone(cmd, "GI.SC.ProbeProject") : 0u;

            BarrierTexture(nri, cmd, m_ProbeRadianceAtlas, nri::Layout::SHADER_RESOURCE,
                nri::AccessBits::SHADER_RESOURCE, nri::StageBits::COMPUTE_SHADER);

            nri::BufferBarrierDesc bufB{};
            bufB.buffer = m_RawSHBuffer;
            bufB.before = { nri::AccessBits::SHADER_RESOURCE, nri::StageBits::COMPUTE_SHADER };
            bufB.after = { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER };
            nri::BarrierDesc bd{};
            bd.buffers = &bufB;
            bd.bufferNum = 1;
            nri.CmdBarrier(*cmd, bd);

            ProjectCB cb{};
            cb.gridAndOct = glm::uvec4(m_ProbeGridW, m_ProbeGridH, m_Config.octWidth, m_Config.octHeight);
            cb.frameInfo = glm::uvec4(static_cast<uint32_t>(frameIndex), 0u, 0u, 0u);
            m_ProjectCB->SetData(&cb, sizeof(cb));

            BindingSetDesc bsDesc;
            bsDesc.AddItem(BindingSetItem::ConstantBuffer(0, m_ProjectCB->GetDescriptor()));
            bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(0, m_HeaderSRV[curr]));
            bsDesc.AddItem(BindingSetItem::TextureSRV(1, m_ProbeRadianceAtlas->GetShaderResourceView()));
            bsDesc.AddItem(BindingSetItem::StructuredBufferUAV(0, m_RawSHUAV));
            Ref<BindingSet> bs = BindingCache::GetOrCreateBindingSet(bsDesc, m_ProjectPipelineLayout, 0, "SCGI ProbeProject");
            if (bs && bs->GetHandle())
            {
                nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::COMPUTE, *m_ProjectPipelineLayout);
                nri.CmdSetPipeline(*cmd, *m_ProjectPipeline);
                nri::SetDescriptorSetDesc set0Desc = { 0, bs->GetHandle(), nri::BindPoint::COMPUTE };
                nri.CmdSetDescriptorSet(*cmd, set0Desc);
                nri.CmdDispatch(*cmd, { (m_ProbeGridW + 7u) / 8u, (m_ProbeGridH + 7u) / 8u, 1u });
            }

            if (gpuTimer) gpuTimer->EndZone(cmd, zone);
        }

        // 3b. 3x3 bilateral spatial filter over RawSH + world-space temporal accumulation
        {
            const uint32_t zone = gpuTimer ? gpuTimer->BeginZone(cmd, "GI.SC.ProbeFilter") : 0u;

            nri::BufferBarrierDesc bufBs[2]{};
            bufBs[0].buffer = m_RawSHBuffer;
            bufBs[0].before = { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER };
            bufBs[0].after = { nri::AccessBits::SHADER_RESOURCE, nri::StageBits::COMPUTE_SHADER };
            bufBs[1].buffer = m_SHBuffers[curr];
            bufBs[1].before = { nri::AccessBits::SHADER_RESOURCE, nri::StageBits::COMPUTE_SHADER };
            bufBs[1].after = { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER };
            nri::BarrierDesc bd{};
            bd.buffers = bufBs;
            bd.bufferNum = 2;
            nri.CmdBarrier(*cmd, bd);

            FilterCB cb{};
            cb.prevViewProj = prevViewProj;
            cb.gridAndOct = glm::uvec4(m_ProbeGridW, m_ProbeGridH, m_Config.octWidth, m_Config.octHeight);
            cb.flagsAndFrame = glm::uvec4((m_HistoryValid && prevViewProjValid) ? 1u : 0u, static_cast<uint32_t>(frameIndex), 0u, 0u);
            cb.fullResAndTile = glm::uvec4(m_RenderWidth, m_RenderHeight, m_Config.tileSize, 0u);
            m_FilterCB->SetData(&cb, sizeof(cb));

            BindingSetDesc bsDesc;
            bsDesc.AddItem(BindingSetItem::ConstantBuffer(0, m_FilterCB->GetDescriptor()));
            bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(0, m_HeaderSRV[curr]));
            bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(1, m_RawSHSRV));
            bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(2, m_HeaderSRV[prev]));
            bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(3, m_SHSRV[prev]));
            bsDesc.AddItem(BindingSetItem::StructuredBufferUAV(0, m_SHUAV[curr]));
            Ref<BindingSet> bs = BindingCache::GetOrCreateBindingSet(bsDesc, m_FilterPipelineLayout, 0, "SCGI ProbeFilter");
            if (bs && bs->GetHandle())
            {
                nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::COMPUTE, *m_FilterPipelineLayout);
                nri.CmdSetPipeline(*cmd, *m_FilterPipeline);
                nri::SetDescriptorSetDesc set0Desc = { 0, bs->GetHandle(), nri::BindPoint::COMPUTE };
                nri.CmdSetDescriptorSet(*cmd, set0Desc);
                nri.CmdDispatch(*cmd, { (m_ProbeGridW + 7u) / 8u, (m_ProbeGridH + 7u) / 8u, 1u });
            }

            if (gpuTimer) gpuTimer->EndZone(cmd, zone);
        }

        // 4. Bilateral upsample -> bindless E / PI diffuse irradiance texture
        {
            const uint32_t zone = gpuTimer ? gpuTimer->BeginZone(cmd, "GI.SC.ProbeIntegrate") : 0u;

            nri::BufferBarrierDesc bufB{};
            bufB.buffer = m_SHBuffers[curr];
            bufB.before = { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER };
            bufB.after = { nri::AccessBits::SHADER_RESOURCE, nri::StageBits::COMPUTE_SHADER };
            nri::BarrierDesc bd{};
            bd.buffers = &bufB;
            bd.bufferNum = 1;
            nri.CmdBarrier(*cmd, bd);

            BarrierTexture(nri, cmd, m_DiffuseOutput, nri::Layout::SHADER_RESOURCE_STORAGE,
                nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER);

            const uint32_t outW = static_cast<uint32_t>(std::max(m_DiffuseOutput->GetWidth(), 1));
            const uint32_t outH = static_cast<uint32_t>(std::max(m_DiffuseOutput->GetHeight(), 1));

            IntegrateCB cb{};
            cb.projInv = projInv;
            cb.viewInv = viewInv;
            cb.outAndFullRes = glm::uvec4(outW, outH, m_RenderWidth, m_RenderHeight);
            cb.gridAndTile = glm::uvec4(m_ProbeGridW, m_ProbeGridH, m_Config.tileSize, 0u);
            cb.invOutRes = glm::vec4(1.0f / static_cast<float>(outW), 1.0f / static_cast<float>(outH), 0.0f, 0.0f);
            m_IntegrateCB->SetData(&cb, sizeof(cb));

            BindingSetDesc bsDesc;
            bsDesc.AddItem(BindingSetItem::ConstantBuffer(0, m_IntegrateCB->GetDescriptor()));
            bsDesc.AddItem(BindingSetItem::TextureSRV(0, depthTexture->GetShaderResourceView()));
            bsDesc.AddItem(BindingSetItem::TextureSRV(1, normalTexture->GetShaderResourceView()));
            bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(2, m_HeaderSRV[curr]));
            bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(3, m_SHSRV[curr]));
            bsDesc.AddItem(BindingSetItem::TextureUAV(0, m_DiffuseOutput->GetStorageView(0)));
            Ref<BindingSet> bs = BindingCache::GetOrCreateBindingSet(bsDesc, m_IntegratePipelineLayout, 0, "SCGI ProbeIntegrate");
            if (bs && bs->GetHandle())
            {
                nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::COMPUTE, *m_IntegratePipelineLayout);
                nri.CmdSetPipeline(*cmd, *m_IntegratePipeline);
                nri::SetDescriptorSetDesc set0Desc = { 0, bs->GetHandle(), nri::BindPoint::COMPUTE };
                nri.CmdSetDescriptorSet(*cmd, set0Desc);
                nri.CmdDispatch(*cmd, { (outW + 7u) / 8u, (outH + 7u) / 8u, 1u });
            }

            BarrierTexture(nri, cmd, m_DiffuseOutput, nri::Layout::SHADER_RESOURCE,
                nri::AccessBits::SHADER_RESOURCE, nri::StageBits::FRAGMENT_SHADER | nri::StageBits::COMPUTE_SHADER);

            if (gpuTimer) gpuTimer->EndZone(cmd, zone);
        }

        m_HistoryValid = true;
        m_CurrPingPong = prev;
    }
}
