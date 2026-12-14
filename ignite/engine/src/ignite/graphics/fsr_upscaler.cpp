// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"

#include "fsr_upscaler.hpp"
#include "bindless_system.hpp"
#include "gpu_upload_sync.hpp"
#include "shader.hpp"
#include "renderer/scene_renderer.hpp"
#include "ignite/core/device/device_manager.hpp"
#include "ignite/core/profiler/profiler.hpp"
#include "ignite/core/logger.hpp"

#include <glm/gtc/matrix_inverse.hpp>
#include <algorithm>
#include <cmath>

namespace ignite
{
    struct MotionVectorParams
    {
        glm::mat4 currClipToPrevClip = glm::mat4(1.0f);
        uint32_t resolution[2] = { 0, 0 };
        uint32_t historyValid = 0;
        uint32_t _pad = 0;
    };

    FSRUpscaler::FSRUpscaler()
    {
        m_MVCB = ConstantBuffer::Create(sizeof(MotionVectorParams), true, 16, "[FSR MotionVectors CB]");
    }

    FSRUpscaler::~FSRUpscaler()
    {
        m_MVBindingCache.clear();
        m_MotionVectorsTex.reset();
        m_OutputTex.reset();
        DestroyUpscalerContext();

        auto *dm = DeviceManager::GetInstance();
        if (dm && dm->GetDevice())
        {
            auto &nri = dm->GetNRI();
            if (m_MVPipeline) { nri.DestroyPipeline(m_MVPipeline); m_MVPipeline = nullptr; }
            if (m_MVPipelineLayout)
            {
                BindingSet::OnPipelineLayoutDestroyed(m_MVPipelineLayout);
                nri.DestroyPipelineLayout(m_MVPipelineLayout);
                m_MVPipelineLayout = nullptr;
            }
        }
    }

    Ref<FSRUpscaler> FSRUpscaler::Create()
    {
        return CreateRef<FSRUpscaler>();
    }

    void FSRUpscaler::DestroyUpscalerContext()
    {
        if (!m_Upscaler)
            return;

        auto *dm = DeviceManager::GetInstance();
        if (dm && dm->GetDevice() && dm->HasUpscalerInterface())
        {
            GPUUploadSync::DeviceWaitIdle(dm->GetDevice());
            dm->GetUpscalerInterface().DestroyUpscaler(m_Upscaler);
        }
        m_Upscaler = nullptr;
    }

    nri::UpscalerMode FSRUpscaler::SelectUpscalerMode(float renderScale)
    {
        if (renderScale >= 0.99f) return nri::UpscalerMode::NATIVE;
        if (renderScale >= 0.72f) return nri::UpscalerMode::ULTRA_QUALITY;
        if (renderScale >= 0.62f) return nri::UpscalerMode::QUALITY;
        if (renderScale >= 0.54f) return nri::UpscalerMode::BALANCED;
        if (renderScale >= 0.45f) return nri::UpscalerMode::PERFORMANCE;
        return nri::UpscalerMode::ULTRA_PERFORMANCE;
    }

    void FSRUpscaler::EnsureMotionVectorPipeline()
    {
        auto *dm = DeviceManager::GetInstance();
        if (!dm || !dm->GetDevice() || m_MVPipeline)
            return;

        auto &nri = dm->GetNRI();
        nri::Device *device = dm->GetDevice();

        m_MVLayoutDesc = BindingLayoutDesc{};
        m_MVLayoutDesc.SetVisibility(nri::StageBits::COMPUTE_SHADER);
        m_MVLayoutDesc.bindings =
        {
            BindingLayoutItem::VolatileConstantBuffer(0),
            BindingLayoutItem::TextureSRV(0),
            BindingLayoutItem::TextureUAV(0),
        };
        m_MVPipelineLayout = m_MVLayoutDesc.CreatePipelineLayout(nri::StageBits::COMPUTE_SHADER);

        m_MVShader = Shader::Create("resources/shaders/motion_vectors.compute.hlsl", UMBRA_SHADER_TYPE_COMPUTE, false);
        nri::ComputePipelineDesc desc = {};
        desc.pipelineLayout = m_MVPipelineLayout;
        desc.shader = m_MVShader->GetShaderDesc();
        nri.CreateComputePipeline(*device, desc, m_MVPipeline);
    }

    Ref<BindingSet> FSRUpscaler::GetOrCreateMVBindingSet(nri::Descriptor *depthSRV)
    {
        if (!depthSRV || !m_MVPipelineLayout || !m_MotionVectorsTex || !m_MotionVectorsTex->GetStorageView(0))
            return nullptr;

        auto it = m_MVBindingCache.find(depthSRV);
        if (it != m_MVBindingCache.end())
            return it->second;

        BindingSetDesc desc;
        desc.bindings =
        {
            BindingSetItem::ConstantBuffer(0, m_MVCB->GetDescriptor()),
            BindingSetItem::TextureSRV(0, depthSRV),
            BindingSetItem::TextureUAV(0, m_MotionVectorsTex->GetStorageView(0)),
        };
        Ref<BindingSet> set = BindingSet::Create("[FSR MotionVectors]", m_MVPipelineLayout, 0, desc);
        m_MVBindingCache.emplace(depthSRV, set);
        return set;
    }

    bool FSRUpscaler::EnsureResources(uint32_t renderWidth, uint32_t renderHeight, uint32_t outputWidth, uint32_t outputHeight, float renderScale)
    {
        if (m_Failed)
            return false;

        auto *dm = DeviceManager::GetInstance();
        if (!dm || !dm->GetDevice() || !dm->IsUpscalerSupported(nri::UpscalerType::FSR))
            return false;

        renderWidth = std::max(1u, renderWidth);
        renderHeight = std::max(1u, renderHeight);
        outputWidth = std::max(renderWidth, outputWidth);
        outputHeight = std::max(renderHeight, outputHeight);

        // Use NATIVE so NRI configures maxRenderSize == outputResolution; with
        // FFX_UPSCALE_ENABLE_DYNAMIC_RESOLUTION enabled, any renderScale <= 1.0 fits.
        const nri::UpscalerMode desiredMode = nri::UpscalerMode::NATIVE;

        if (!m_Upscaler || m_OutputWidth != outputWidth || m_OutputHeight != outputHeight || m_Mode != desiredMode)
        {
            DestroyUpscalerContext();

            nri::UpscalerDesc desc = {};
            desc.upscaleResolution = { static_cast<nri::Dim_t>(outputWidth), static_cast<nri::Dim_t>(outputHeight) };
            desc.type = nri::UpscalerType::FSR;
            desc.mode = desiredMode;
            desc.flags = nri::UpscalerBits::HDR;

            const nri::Result res = dm->GetUpscalerInterface().CreateUpscaler(*dm->GetDevice(), desc, m_Upscaler);
            if (res != nri::Result::SUCCESS || !m_Upscaler)
            {
                LOG_WARN("[FSR3] Failed to create NRI FSR upscaler context (result={}), falling back.", static_cast<int>(res));
                m_Failed = true;
                m_Upscaler = nullptr;
                return false;
            }

            m_Mode = desiredMode;
            m_OutputWidth = outputWidth;
            m_OutputHeight = outputHeight;
            m_ResetHistory = true;

            TextureCreateInfo outInfo;
            outInfo.width = outputWidth;
            outInfo.height = outputHeight;
            outInfo.format = nri::Format::RGBA16_SFLOAT;
            outInfo.isUAV = true;
            outInfo.bindless = false;
            outInfo.initialLayout = nri::Layout::SHADER_RESOURCE;
            outInfo.initialAccess = nri::AccessBits::SHADER_RESOURCE;
            outInfo.initialStages = nri::StageBits::FRAGMENT_SHADER | nri::StageBits::COMPUTE_SHADER;
            outInfo.keepInitialState = true;
            m_OutputTex = Texture::Create(outInfo, "[FSR3] Upscaled Output");
        }

        if (!m_MotionVectorsTex || m_InputWidth != renderWidth || m_InputHeight != renderHeight)
        {
            m_InputWidth = renderWidth;
            m_InputHeight = renderHeight;
            m_MVBindingCache.clear();
            m_ResetHistory = true;

            TextureCreateInfo mvInfo;
            mvInfo.width = renderWidth;
            mvInfo.height = renderHeight;
            mvInfo.format = nri::Format::RG16_SFLOAT;
            mvInfo.isUAV = true;
            mvInfo.bindless = false;
            mvInfo.initialLayout = nri::Layout::SHADER_RESOURCE;
            mvInfo.initialAccess = nri::AccessBits::SHADER_RESOURCE;
            mvInfo.initialStages = nri::StageBits::COMPUTE_SHADER;
            mvInfo.keepInitialState = true;
            m_MotionVectorsTex = Texture::Create(mvInfo, "[FSR3] Motion Vectors");
        }

        EnsureMotionVectorPipeline();
        return m_Upscaler != nullptr && m_MVPipeline != nullptr && m_OutputTex != nullptr && m_MotionVectorsTex != nullptr;
    }

    void FSRUpscaler::TransitionTexture(nri::CommandBuffer *cmd, const Ref<Texture> &tex, nri::Layout layout, nri::AccessBits access, nri::StageBits stages)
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

    bool FSRUpscaler::Build(nri::CommandBuffer *cmd, const Ref<Texture> &inputColorTex, const Ref<Texture> &depthTex,
        ICamera *camera, const CameraRenderTarget &target, const PostProcessing &postProcessing)
    {
        IGN_PROFILE_FUNCTION();

        if (!cmd || !inputColorTex || !depthTex || !camera || !inputColorTex->GetShaderResourceView() || !depthTex->GetShaderResourceView())
            return false;

        if (!m_Upscaler || !m_MVPipeline || !m_OutputTex || !m_MotionVectorsTex)
            return false;

        Ref<BindingSet> mvSet = GetOrCreateMVBindingSet(depthTex->GetShaderResourceView());
        if (!mvSet || !mvSet->GetHandle())
            return false;

        const auto now = std::chrono::steady_clock::now();
        float deltaTimeMs = 16.6667f;
        if (m_HasLastTimestamp)
        {
            deltaTimeMs = std::chrono::duration<float, std::milli>(now - m_LastTimestamp).count();
            deltaTimeMs = std::clamp(deltaTimeMs, 0.1f, 250.0f);
        }
        m_LastTimestamp = now;
        m_HasLastTimestamp = true;

        const uint32_t renderW = std::min(m_OutputWidth, static_cast<uint32_t>(std::max(1, static_cast<int>(inputColorTex->GetWidth()))));
        const uint32_t renderH = std::min(m_OutputHeight, static_cast<uint32_t>(std::max(1, static_cast<int>(inputColorTex->GetHeight()))));
        const bool historyValid = target.taaHistoryValid && !m_ResetHistory;

        MotionVectorParams mvParams{};
        mvParams.currClipToPrevClip = historyValid
            ? (target.taaPrevUnjitteredViewProj * glm::inverse(target.currUnjitteredViewProj))
            : glm::mat4(1.0f);
        mvParams.resolution[0] = renderW;
        mvParams.resolution[1] = renderH;
        mvParams.historyValid = historyValid ? 1u : 0u;
        m_MVCB->SetData(Buffer(&mvParams, sizeof(mvParams)));

        auto &nri = DeviceManager::GetInstance()->GetNRI();

        // 1. Generate screen-space motion vectors (UV delta)
        TransitionTexture(cmd, m_MotionVectorsTex, nri::Layout::SHADER_RESOURCE_STORAGE, nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER);
        nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::COMPUTE, *m_MVPipelineLayout);
        nri.CmdSetPipeline(*cmd, *m_MVPipeline);
        {
            nri::SetDescriptorSetDesc setDesc = {};
            setDesc.setIndex = 0;
            setDesc.descriptorSet = mvSet->GetHandle();
            setDesc.bindPoint = nri::BindPoint::COMPUTE;
            nri.CmdSetDescriptorSet(*cmd, setDesc);
        }
        nri.CmdDispatch(*cmd, { (renderW + 7u) / 8u, (renderH + 7u) / 8u, 1u });

        TransitionTexture(cmd, m_MotionVectorsTex, nri::Layout::SHADER_RESOURCE, nri::AccessBits::SHADER_RESOURCE, nri::StageBits::COMPUTE_SHADER);
        TransitionTexture(cmd, m_OutputTex, nri::Layout::SHADER_RESOURCE_STORAGE, nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER);

        // 2. Dispatch NRI FSR 3 upscaler
        nri::DispatchUpscaleDesc dispatchDesc = {};
        dispatchDesc.output = { m_OutputTex->GetHandle(), m_OutputTex->GetStorageView(0) };
        dispatchDesc.input = { inputColorTex->GetHandle(), inputColorTex->GetShaderResourceView() };
        dispatchDesc.guides.upscaler.mv = { m_MotionVectorsTex->GetHandle(), m_MotionVectorsTex->GetShaderResourceView() };
        dispatchDesc.guides.upscaler.depth = { depthTex->GetHandle(), depthTex->GetShaderResourceView() };
        dispatchDesc.currentResolution = { static_cast<nri::Dim_t>(renderW), static_cast<nri::Dim_t>(renderH) };
        dispatchDesc.cameraJitter = {
            target.taaCurrJitterUV.x * static_cast<float>(renderW),
            target.taaCurrJitterUV.y * static_cast<float>(renderH)
        };
        dispatchDesc.mvScale = { static_cast<float>(renderW), static_cast<float>(renderH) };
        dispatchDesc.preExposure = 1.0f;
        const bool resetHistory = m_ResetHistory || !target.taaHistoryValid;
        dispatchDesc.flags = resetHistory ? nri::DispatchUpscaleBits::RESET_HISTORY : nri::DispatchUpscaleBits::NONE;
        dispatchDesc.settings.fsr.zNear = std::max(camera->nearPlane, 0.001f);
        dispatchDesc.settings.fsr.zFar = std::max(camera->farPlane, dispatchDesc.settings.fsr.zNear + 0.1f);
        dispatchDesc.settings.fsr.verticalFov = glm::radians(std::clamp(camera->fov, 1.0f, 179.0f));
        dispatchDesc.settings.fsr.frameTime = deltaTimeMs;
        dispatchDesc.settings.fsr.viewSpaceToMetersFactor = 1.0f;
        dispatchDesc.settings.fsr.sharpness = std::clamp(postProcessing.upscaleSharpness, 0.0f, 1.0f);

        DeviceManager::GetInstance()->GetUpscalerInterface().CmdDispatchUpscale(*cmd, *m_Upscaler, dispatchDesc);

        // Restore active descriptor pool altered by external FFX SDK dispatch
        if (BindlessSystem::GetDescriptorPool())
        {
            nri.CmdSetDescriptorPool(*cmd, *BindlessSystem::GetDescriptorPool());
        }

        m_ResetHistory = false;
        TransitionTexture(cmd, m_OutputTex, nri::Layout::SHADER_RESOURCE, nri::AccessBits::SHADER_RESOURCE, nri::StageBits::FRAGMENT_SHADER | nri::StageBits::COMPUTE_SHADER);
        return true;
    }
}
