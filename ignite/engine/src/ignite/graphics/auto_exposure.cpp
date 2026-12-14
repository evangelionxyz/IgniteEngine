// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"

#include "auto_exposure.hpp"
#include "shader.hpp"
#include "renderer.hpp"
#include "ignite/core/device/device_manager.hpp"
#include "ignite/core/profiler/profiler.hpp"
#include "ignite/core/logger.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace ignite
{
    struct AutoExposureHistogramParams
    {
        uint32_t imageSize[2] = { 0, 0 };
        float minLogLum = -8.0f;
        float invLogLumRange = 1.0f / 16.0f;
    };

    struct AutoExposureAdaptParams
    {
        float minLogLum = -8.0f;
        float logLumRange = 16.0f;
        float deltaTime = 0.016f;
        float pixelCount = 1.0f;
        float adaptSpeedUp = 3.0f;
        float adaptSpeedDown = 1.5f;
        float exposureCompensation = 0.0f;
        float minExposure = 0.00390625f;
        float maxExposure = 16.0f;
        uint32_t resetAdaptation = 0u;
        float _pad[2] = { 0.0f, 0.0f };
    };

    AutoExposure::AutoExposure()
    {
        m_HistogramCB = ConstantBuffer::Create(sizeof(AutoExposureHistogramParams), true, 16, "[AutoExposure Histogram CB]");
        m_AdaptCB = ConstantBuffer::Create(sizeof(AutoExposureAdaptParams), true, 16, "[AutoExposure Adapt CB]");
    }

    AutoExposure::~AutoExposure()
    {
        m_HistogramBindingCache.clear();
        m_AdaptBindingSet.reset();
        m_AdaptedExposureTex.reset();

        auto *dm = DeviceManager::GetInstance();
        if (dm && dm->GetDevice())
        {
            auto &nri = dm->GetNRI();
            if (m_HistogramPipeline) { nri.DestroyPipeline(m_HistogramPipeline); m_HistogramPipeline = nullptr; }
            if (m_AdaptPipeline) { nri.DestroyPipeline(m_AdaptPipeline); m_AdaptPipeline = nullptr; }
            if (m_HistogramPipelineLayout)
            {
                BindingSet::OnPipelineLayoutDestroyed(m_HistogramPipelineLayout);
                nri.DestroyPipelineLayout(m_HistogramPipelineLayout);
                m_HistogramPipelineLayout = nullptr;
            }
            if (m_AdaptPipelineLayout)
            {
                BindingSet::OnPipelineLayoutDestroyed(m_AdaptPipelineLayout);
                nri.DestroyPipelineLayout(m_AdaptPipelineLayout);
                m_AdaptPipelineLayout = nullptr;
            }
            if (m_HistogramUAV) { nri.DestroyDescriptor(m_HistogramUAV); m_HistogramUAV = nullptr; }
            if (m_HistogramBuffer) { nri.DestroyBuffer(m_HistogramBuffer); m_HistogramBuffer = nullptr; }
            if (m_ZeroStagingBuffer) { nri.DestroyBuffer(m_ZeroStagingBuffer); m_ZeroStagingBuffer = nullptr; }
        }
    }

    Ref<AutoExposure> AutoExposure::Create()
    {
        return CreateRef<AutoExposure>();
    }

    void AutoExposure::EnsureResources()
    {
        auto *dm = DeviceManager::GetInstance();
        if (!dm || !dm->GetDevice())
            return;

        auto &nri = dm->GetNRI();
        nri::Device *device = dm->GetDevice();

        if (!m_AdaptedExposureTex)
        {
            TextureCreateInfo texInfo;
            texInfo.width = 1;
            texInfo.height = 1;
            texInfo.format = nri::Format::R32_SFLOAT;
            texInfo.isUAV = true;
            texInfo.bindless = false;
            texInfo.initialLayout = nri::Layout::SHADER_RESOURCE;
            texInfo.initialAccess = nri::AccessBits::SHADER_RESOURCE;
            texInfo.initialStages = nri::StageBits::FRAGMENT_SHADER | nri::StageBits::COMPUTE_SHADER;
            texInfo.keepInitialState = true;
            m_AdaptedExposureTex = Texture::Create(texInfo, "[AutoExposure] Adapted Exposure");
        }

        if (!m_HistogramBuffer)
        {
            nri::BufferDesc bufDesc = {};
            bufDesc.size = kHistogramByteSize;
            bufDesc.structureStride = sizeof(uint32_t);
            bufDesc.usage = nri::BufferUsageBits::SHADER_RESOURCE_STORAGE;
            nri.CreateCommittedBuffer(*device, nri::MemoryLocation::DEVICE, 1.0f, bufDesc, m_HistogramBuffer);
            nri.SetDebugName((nri::Object *)m_HistogramBuffer, "[AutoExposure] Histogram Buffer");

            nri::BufferViewDesc uavDesc = {};
            uavDesc.buffer = m_HistogramBuffer;
            uavDesc.type = nri::BufferView::STORAGE_STRUCTURED_BUFFER;
            uavDesc.offset = 0;
            uavDesc.size = kHistogramByteSize;
            uavDesc.structureStride = sizeof(uint32_t);
            nri.CreateBufferView(uavDesc, m_HistogramUAV);

            nri::BufferDesc stagingDesc = {};
            stagingDesc.size = kHistogramByteSize;
            stagingDesc.usage = nri::BufferUsageBits::NONE;
            nri.CreateCommittedBuffer(*device, nri::MemoryLocation::HOST_UPLOAD, 1.0f, stagingDesc, m_ZeroStagingBuffer);
            nri.SetDebugName((nri::Object *)m_ZeroStagingBuffer, "[AutoExposure] Histogram Zero Staging");

            if (void *mapped = nri.MapBuffer(*m_ZeroStagingBuffer, 0, kHistogramByteSize))
            {
                std::memset(mapped, 0, kHistogramByteSize);
                nri.UnmapBuffer(*m_ZeroStagingBuffer);
            }
            m_HistogramInitialized = false;
        }

        EnsurePipelines();
    }

    void AutoExposure::EnsurePipelines()
    {
        auto *dm = DeviceManager::GetInstance();
        if (!dm || !dm->GetDevice())
            return;

        if (m_HistogramPipeline && m_AdaptPipeline)
            return;

        auto &nri = dm->GetNRI();
        nri::Device *device = dm->GetDevice();

        if (!m_HistogramPipeline)
        {
            m_HistogramLayoutDesc = BindingLayoutDesc{};
            m_HistogramLayoutDesc.SetVisibility(nri::StageBits::COMPUTE_SHADER);
            m_HistogramLayoutDesc.bindings =
            {
                BindingLayoutItem::VolatileConstantBuffer(0),
                BindingLayoutItem::TextureSRV(0),
                BindingLayoutItem::StructuredBufferUAV(0),
            };
            m_HistogramPipelineLayout = m_HistogramLayoutDesc.CreatePipelineLayout(nri::StageBits::COMPUTE_SHADER);

            m_HistogramShader = Shader::Create("resources/shaders/auto_exposure_histogram.compute.hlsl", UMBRA_SHADER_TYPE_COMPUTE, false);
            nri::ComputePipelineDesc desc = {};
            desc.pipelineLayout = m_HistogramPipelineLayout;
            desc.shader = m_HistogramShader->GetShaderDesc();
            nri.CreateComputePipeline(*device, desc, m_HistogramPipeline);
        }

        if (!m_AdaptPipeline)
        {
            m_AdaptLayoutDesc = BindingLayoutDesc{};
            m_AdaptLayoutDesc.SetVisibility(nri::StageBits::COMPUTE_SHADER);
            m_AdaptLayoutDesc.bindings =
            {
                BindingLayoutItem::VolatileConstantBuffer(0),
                BindingLayoutItem::StructuredBufferUAV(0),
                BindingLayoutItem::TextureUAV(1),
            };
            m_AdaptPipelineLayout = m_AdaptLayoutDesc.CreatePipelineLayout(nri::StageBits::COMPUTE_SHADER);

            m_AdaptShader = Shader::Create("resources/shaders/auto_exposure_adapt.compute.hlsl", UMBRA_SHADER_TYPE_COMPUTE, false);
            nri::ComputePipelineDesc desc = {};
            desc.pipelineLayout = m_AdaptPipelineLayout;
            desc.shader = m_AdaptShader->GetShaderDesc();
            nri.CreateComputePipeline(*device, desc, m_AdaptPipeline);
        }

        if (!m_AdaptBindingSet && m_AdaptPipelineLayout && m_HistogramUAV && m_AdaptedExposureTex && m_AdaptedExposureTex->GetStorageView(0))
        {
            BindingSetDesc desc;
            desc.bindings =
            {
                BindingSetItem::ConstantBuffer(0, m_AdaptCB->GetDescriptor()),
                BindingSetItem::StructuredBufferUAV(0, m_HistogramUAV),
                BindingSetItem::TextureUAV(1, m_AdaptedExposureTex->GetStorageView(0)),
            };
            m_AdaptBindingSet = BindingSet::Create("[AutoExposure Adapt]", m_AdaptPipelineLayout, 0, desc);
        }
    }

    Ref<BindingSet> AutoExposure::GetOrCreateHistogramBindingSet(nri::Descriptor *hdrSceneSRV)
    {
        if (!hdrSceneSRV || !m_HistogramPipelineLayout || !m_HistogramUAV)
            return nullptr;

        auto it = m_HistogramBindingCache.find(hdrSceneSRV);
        if (it != m_HistogramBindingCache.end())
            return it->second;

        BindingSetDesc desc;
        desc.bindings =
        {
            BindingSetItem::ConstantBuffer(0, m_HistogramCB->GetDescriptor()),
            BindingSetItem::TextureSRV(0, hdrSceneSRV),
            BindingSetItem::StructuredBufferUAV(0, m_HistogramUAV),
        };
        Ref<BindingSet> set = BindingSet::Create("[AutoExposure Histogram]", m_HistogramPipelineLayout, 0, desc);
        m_HistogramBindingCache.emplace(hdrSceneSRV, set);
        return set;
    }

    void AutoExposure::TransitionTexture(nri::CommandBuffer *cmd, const Ref<Texture> &tex, nri::Layout layout, nri::AccessBits access, nri::StageBits stages)
    {
        if (!cmd || !tex || !tex->GetHandle())
            return;

        if (tex->GetCurrentLayout() == layout && tex->GetCurrentAccess() == access && tex->GetCurrentStages() == stages)
            return;

        auto &nri = DeviceManager::GetInstance()->GetNRI();
        nri::TextureBarrierDesc texBarrier = {};
        texBarrier.texture = tex->GetHandle();
        texBarrier.before = { tex->GetCurrentAccess(), tex->GetCurrentLayout(), tex->GetCurrentStages() };
        texBarrier.after = { access, layout, stages };
        texBarrier.layerNum = 1;
        texBarrier.mipNum = 1;

        nri::BarrierDesc barrierDesc = {};
        barrierDesc.textures = &texBarrier;
        barrierDesc.textureNum = 1;
        nri.CmdBarrier(*cmd, barrierDesc);
        tex->SetCurrentState(layout, access, stages);
    }

    void AutoExposure::Build(nri::CommandBuffer *cmd, const Ref<Texture> &hdrSceneTex, const AutoExposureSettings &settings)
    {
        IGN_PROFILE_FUNCTION();

        if (!cmd || !hdrSceneTex || !hdrSceneTex->GetHandle() || !hdrSceneTex->GetShaderResourceView())
            return;

        EnsureResources();
        if (!m_HistogramPipeline || !m_AdaptPipeline || !m_AdaptBindingSet || !m_AdaptedExposureTex)
            return;

        Ref<BindingSet> histogramBindingSet = GetOrCreateHistogramBindingSet(hdrSceneTex->GetShaderResourceView());
        if (!histogramBindingSet || !histogramBindingSet->GetHandle())
            return;

        const auto now = std::chrono::steady_clock::now();
        float deltaTime = 1.0f / 60.0f;
        if (m_HasLastTimestamp)
        {
            deltaTime = std::chrono::duration<float>(now - m_LastTimestamp).count();
            deltaTime = std::clamp(deltaTime, 0.0001f, 0.25f);
        }
        m_LastTimestamp = now;
        m_HasLastTimestamp = true;

        const uint32_t width = static_cast<uint32_t>(std::max(1, static_cast<int>(hdrSceneTex->GetWidth())));
        const uint32_t height = static_cast<uint32_t>(std::max(1, static_cast<int>(hdrSceneTex->GetHeight())));

        const float loEV = std::min(settings.minEV, settings.maxEV);
        const float hiEV = std::max(settings.minEV, settings.maxEV);
        // Span a wide enough log2 luminance range around [minEV, maxEV] referenced at middle gray (0.18).
        const float minLogLum = std::log2(0.18f) + loEV - 2.0f;
        const float maxLogLum = std::log2(0.18f) + hiEV + 2.0f;
        const float logLumRange = std::max(maxLogLum - minLogLum, 0.1f);
        const float minExposure = std::pow(2.0f, -hiEV);
        const float maxExposure = std::pow(2.0f, -loEV);

        AutoExposureHistogramParams histParams{};
        histParams.imageSize[0] = width;
        histParams.imageSize[1] = height;
        histParams.minLogLum = minLogLum;
        histParams.invLogLumRange = 1.0f / logLumRange;
        m_HistogramCB->SetData(Buffer(&histParams, sizeof(histParams)));

        AutoExposureAdaptParams adaptParams{};
        adaptParams.minLogLum = minLogLum;
        adaptParams.logLumRange = logLumRange;
        adaptParams.deltaTime = deltaTime;
        adaptParams.pixelCount = static_cast<float>(width) * static_cast<float>(height);
        adaptParams.adaptSpeedUp = settings.adaptSpeedUp;
        adaptParams.adaptSpeedDown = settings.adaptSpeedDown;
        adaptParams.exposureCompensation = settings.exposureCompensation;
        adaptParams.minExposure = minExposure;
        adaptParams.maxExposure = maxExposure;
        adaptParams.resetAdaptation = m_NeedsReset ? 1u : 0u;
        m_AdaptCB->SetData(Buffer(&adaptParams, sizeof(adaptParams)));

        auto &nri = DeviceManager::GetInstance()->GetNRI();

        if (!m_HistogramInitialized)
        {
            nri.CmdCopyBuffer(*cmd, *m_HistogramBuffer, 0, *m_ZeroStagingBuffer, 0, kHistogramByteSize);

            nri::BufferBarrierDesc bufBarrier = {};
            bufBarrier.buffer = m_HistogramBuffer;
            bufBarrier.before = { nri::AccessBits::COPY_DESTINATION, nri::StageBits::COPY };
            bufBarrier.after = { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER };

            nri::BarrierDesc barrier = {};
            barrier.buffers = &bufBarrier;
            barrier.bufferNum = 1;
            nri.CmdBarrier(*cmd, barrier);
            m_HistogramInitialized = true;
        }

        // 1. Histogram Pass
        nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::COMPUTE, *m_HistogramPipelineLayout);
        nri.CmdSetPipeline(*cmd, *m_HistogramPipeline);
        {
            nri::SetDescriptorSetDesc setDesc = {};
            setDesc.setIndex = 0;
            setDesc.descriptorSet = histogramBindingSet->GetHandle();
            setDesc.bindPoint = nri::BindPoint::COMPUTE;
            nri.CmdSetDescriptorSet(*cmd, setDesc);
        }
        const uint32_t groupsX = (width + 15u) / 16u;
        const uint32_t groupsY = (height + 15u) / 16u;
        nri.CmdDispatch(*cmd, { groupsX, groupsY, 1u });

        // Synchronize histogram writes before adaptation reduction and reset
        {
            nri::BufferBarrierDesc bufBarrier = {};
            bufBarrier.buffer = m_HistogramBuffer;
            bufBarrier.before = { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER };
            bufBarrier.after = { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER };

            nri::BarrierDesc barrier = {};
            barrier.buffers = &bufBarrier;
            barrier.bufferNum = 1;
            nri.CmdBarrier(*cmd, barrier);
        }

        // 2. Adaptation Pass (updates 1x1 R32F adapted exposure & clears histogram for next frame)
        TransitionTexture(cmd, m_AdaptedExposureTex, nri::Layout::SHADER_RESOURCE_STORAGE, nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER);

        nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::COMPUTE, *m_AdaptPipelineLayout);
        nri.CmdSetPipeline(*cmd, *m_AdaptPipeline);
        {
            nri::SetDescriptorSetDesc setDesc = {};
            setDesc.setIndex = 0;
            setDesc.descriptorSet = m_AdaptBindingSet->GetHandle();
            setDesc.bindPoint = nri::BindPoint::COMPUTE;
            nri.CmdSetDescriptorSet(*cmd, setDesc);
        }
        nri.CmdDispatch(*cmd, { 1u, 1u, 1u });

        // Transition adapted exposure to SRV for CompositePass
        TransitionTexture(cmd, m_AdaptedExposureTex, nri::Layout::SHADER_RESOURCE, nri::AccessBits::SHADER_RESOURCE, nri::StageBits::FRAGMENT_SHADER | nri::StageBits::COMPUTE_SHADER);
        m_NeedsReset = false;
    }
}
