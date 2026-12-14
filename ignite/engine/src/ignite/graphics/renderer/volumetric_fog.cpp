// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"
#include "volumetric_fog.hpp"
#include "ignite/core/device/device_manager.hpp"
#include "ignite/core/profiler/profiler.hpp"
#include "ignite/graphics/shader.hpp"
#include "ignite/graphics/renderer.hpp"
#include "ignite/graphics/gpu_upload_sync.hpp"
#include "ignite/scene/icamera.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace ignite
{
    namespace
    {
        struct VolumetricShadowCascadeParams
        {
            glm::mat4 lightViewProj[4] = { glm::mat4(1.0f), glm::mat4(1.0f), glm::mat4(1.0f), glm::mat4(1.0f) };
            glm::vec4 cascadeSplits = glm::vec4(0.0f);
        };

        struct VolumetricScatterParams
        {
            glm::uvec4 gridDimensions = glm::uvec4(160u, 90u, 64u, 0u);
            float nearZ = 0.1f;
            float maxDist = 120.0f;
            glm::vec2 _pad = glm::vec2(0.0f);
        };

        Ref<Texture> s_FallbackVolumeTexture;
        Ref<Texture> s_FallbackShadowArrayTexture;

        Ref<Texture> GetFallbackShadowArrayTexture()
        {
            if (s_FallbackShadowArrayTexture && s_FallbackShadowArrayTexture->GetHandle())
                return s_FallbackShadowArrayTexture;

            TextureCreateInfo info;
            info.dimension = nri::TextureType::TEXTURE_2D;
            info.width = 1;
            info.height = 1;
            info.arraySize = 4;
            info.format = nri::Format::R32_SFLOAT;
            info.isUAV = false;
            info.bindless = false;
            info.initialLayout = nri::Layout::SHADER_RESOURCE;
            info.initialAccess = nri::AccessBits::SHADER_RESOURCE;
            info.initialStages = nri::StageBits::COMPUTE_SHADER;
            info.keepInitialState = true;
            s_FallbackShadowArrayTexture = Texture::Create(info, "[VolumetricFog] Fallback ShadowArray");

            const float clearSlices[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
            s_FallbackShadowArrayTexture->UploadRawData(clearSlices, sizeof(float), sizeof(clearSlices));
            return s_FallbackShadowArrayTexture;
        }
    }

    VolumetricFogSystem::VolumetricFogSystem()
    {
        m_FogCB = ConstantBuffer::Create(sizeof(VolumetricFog_GPUData), true, 16, "[VolumetricFog] Params CB");
        m_ShadowCB = ConstantBuffer::Create(sizeof(VolumetricShadowCascadeParams), true, 16, "[VolumetricFog] Shadow CB");
        m_ScatterCB = ConstantBuffer::Create(sizeof(VolumetricScatterParams), true, 16, "[VolumetricFog] Scatter CB");
    }

    VolumetricFogSystem::~VolumetricFogSystem()
    {
        m_InjectBindingCache.clear();
        m_ScatterBindingSet[0].reset();
        m_ScatterBindingSet[1].reset();
        m_MediaVolume[0].reset();
        m_MediaVolume[1].reset();
        m_AccumulatedVolume.reset();

        auto *dm = DeviceManager::GetInstance();
        if (dm && dm->GetDevice())
        {
            GPUUploadSync::DeviceWaitIdle(dm->GetDevice());
            auto &nri = dm->GetNRI();
            if (m_LinearSampler) { nri.DestroyDescriptor(m_LinearSampler); m_LinearSampler = nullptr; }
            if (m_InjectPipeline) { nri.DestroyPipeline(m_InjectPipeline); m_InjectPipeline = nullptr; }
            if (m_ScatterPipeline) { nri.DestroyPipeline(m_ScatterPipeline); m_ScatterPipeline = nullptr; }
            if (m_InjectPipelineLayout)
            {
                BindingSet::OnPipelineLayoutDestroyed(m_InjectPipelineLayout);
                nri.DestroyPipelineLayout(m_InjectPipelineLayout);
                m_InjectPipelineLayout = nullptr;
            }
            if (m_ScatterPipelineLayout)
            {
                BindingSet::OnPipelineLayoutDestroyed(m_ScatterPipelineLayout);
                nri.DestroyPipelineLayout(m_ScatterPipelineLayout);
                m_ScatterPipelineLayout = nullptr;
            }
        }
    }

    Ref<VolumetricFogSystem> VolumetricFogSystem::Create()
    {
        return CreateRef<VolumetricFogSystem>();
    }

    Ref<Texture> VolumetricFogSystem::GetFallbackVolumeTexture()
    {
        if (s_FallbackVolumeTexture && s_FallbackVolumeTexture->GetHandle())
            return s_FallbackVolumeTexture;

        TextureCreateInfo info;
        info.dimension = nri::TextureType::TEXTURE_3D;
        info.width = 1;
        info.height = 1;
        info.depth = 1;
        info.format = nri::Format::RGBA16_SFLOAT;
        info.isUAV = false;
        info.bindless = false;
        info.initialLayout = nri::Layout::SHADER_RESOURCE;
        info.initialAccess = nri::AccessBits::SHADER_RESOURCE;
        info.initialStages = nri::StageBits::FRAGMENT_SHADER;
        info.keepInitialState = true;
        s_FallbackVolumeTexture = Texture::Create(info, "[VolumetricFog] Fallback Volume");

        // RGBA16F (0, 0, 0, 1.0f): zero inscattering, transmittance = 1.0
        const uint16_t clearPixel[4] = { 0u, 0u, 0u, 0x3C00u };
        s_FallbackVolumeTexture->UploadRawData(clearPixel, sizeof(clearPixel), sizeof(clearPixel));
        return s_FallbackVolumeTexture;
    }

    void VolumetricFogSystem::ShutdownFallbackResources()
    {
        s_FallbackVolumeTexture.reset();
        s_FallbackShadowArrayTexture.reset();
    }

    void VolumetricFogSystem::EnsureResources()
    {
        auto createVol = [](const char *name) -> Ref<Texture>
        {
            TextureCreateInfo info;
            info.dimension = nri::TextureType::TEXTURE_3D;
            info.width = kFroxelWidth;
            info.height = kFroxelHeight;
            info.depth = kFroxelDepth;
            info.format = nri::Format::RGBA16_SFLOAT;
            info.isUAV = true;
            info.bindless = false;
            info.initialLayout = nri::Layout::SHADER_RESOURCE;
            info.initialAccess = nri::AccessBits::SHADER_RESOURCE;
            info.initialStages = nri::StageBits::COMPUTE_SHADER;
            info.keepInitialState = true;
            return Texture::Create(info, name);
        };

        if (!m_MediaVolume[0]) m_MediaVolume[0] = createVol("[VolumetricFog] Media 0");
        if (!m_MediaVolume[1]) m_MediaVolume[1] = createVol("[VolumetricFog] Media 1");
        if (!m_AccumulatedVolume)
        {
            TextureCreateInfo info;
            info.dimension = nri::TextureType::TEXTURE_3D;
            info.width = kFroxelWidth;
            info.height = kFroxelHeight;
            info.depth = kFroxelDepth;
            info.format = nri::Format::RGBA16_SFLOAT;
            info.isUAV = true;
            info.bindless = false;
            info.initialLayout = nri::Layout::SHADER_RESOURCE;
            info.initialAccess = nri::AccessBits::SHADER_RESOURCE;
            info.initialStages = nri::StageBits::FRAGMENT_SHADER | nri::StageBits::COMPUTE_SHADER;
            info.keepInitialState = true;
            m_AccumulatedVolume = Texture::Create(info, "[VolumetricFog] Accumulated");
        }

        EnsurePipelines();
    }

    void VolumetricFogSystem::EnsurePipelines()
    {
        auto *dm = DeviceManager::GetInstance();
        if (!dm || !dm->GetDevice() || m_InjectPipeline)
            return;

        auto &nri = dm->GetNRI();
        nri::Device *device = dm->GetDevice();

        if (!m_LinearSampler)
        {
            nri::SamplerDesc samplerDesc = {};
            samplerDesc.filters = { nri::Filter::LINEAR, nri::Filter::LINEAR, nri::Filter::LINEAR };
            samplerDesc.addressModes = { nri::AddressMode::CLAMP_TO_EDGE, nri::AddressMode::CLAMP_TO_EDGE, nri::AddressMode::CLAMP_TO_EDGE };
            samplerDesc.mipMax = 1.0f;
            nri.CreateSampler(*device, samplerDesc, m_LinearSampler);
        }

        m_InjectLayout = BindingLayoutDesc{};
        m_InjectLayout.SetVisibility(nri::StageBits::COMPUTE_SHADER);
        m_InjectLayout.bindings =
        {
            BindingLayoutItem::VolatileConstantBuffer(0),
            BindingLayoutItem::VolatileConstantBuffer(1),
            BindingLayoutItem::TextureSRV(0),
            BindingLayoutItem::TextureSRV(1),
            BindingLayoutItem::TextureUAV(0),
            BindingLayoutItem::Sampler(0),
        };
        m_InjectPipelineLayout = m_InjectLayout.CreatePipelineLayout(nri::StageBits::COMPUTE_SHADER);
        m_InjectShader = Shader::Create("resources/shaders/volumetric_fog_inject.compute.hlsl", UMBRA_SHADER_TYPE_COMPUTE, false);
        {
            nri::ComputePipelineDesc desc = {};
            desc.pipelineLayout = m_InjectPipelineLayout;
            desc.shader = m_InjectShader->GetShaderDesc();
            nri.CreateComputePipeline(*device, desc, m_InjectPipeline);
        }

        m_ScatterLayout = BindingLayoutDesc{};
        m_ScatterLayout.SetVisibility(nri::StageBits::COMPUTE_SHADER);
        m_ScatterLayout.bindings =
        {
            BindingLayoutItem::VolatileConstantBuffer(0),
            BindingLayoutItem::TextureSRV(0),
            BindingLayoutItem::TextureUAV(0),
        };
        m_ScatterPipelineLayout = m_ScatterLayout.CreatePipelineLayout(nri::StageBits::COMPUTE_SHADER);
        m_ScatterShader = Shader::Create("resources/shaders/volumetric_fog_scatter.compute.hlsl", UMBRA_SHADER_TYPE_COMPUTE, false);
        {
            nri::ComputePipelineDesc desc = {};
            desc.pipelineLayout = m_ScatterPipelineLayout;
            desc.shader = m_ScatterShader->GetShaderDesc();
            nri.CreateComputePipeline(*device, desc, m_ScatterPipeline);
        }

        for (uint32_t i = 0; i < 2; ++i)
        {
            if (m_MediaVolume[i] && m_AccumulatedVolume && m_ScatterPipelineLayout)
            {
                BindingSetDesc desc;
                desc.bindings =
                {
                    BindingSetItem::ConstantBuffer(0, m_ScatterCB->GetDescriptor()),
                    BindingSetItem::TextureSRV(0, m_MediaVolume[i]->GetShaderResourceView()),
                    BindingSetItem::TextureUAV(0, m_AccumulatedVolume->GetStorageView(0)),
                };
                m_ScatterBindingSet[i] = BindingSet::Create("[VolumetricFog] Scatter", m_ScatterPipelineLayout, 0, desc);
            }
        }
    }

    Ref<BindingSet> VolumetricFogSystem::GetOrCreateInjectBindingSet(uint32_t writeIndex, nri::Descriptor *csmSRV)
    {
        if (!m_InjectPipelineLayout || !m_MediaVolume[0] || !m_MediaVolume[1] || !m_LinearSampler || !csmSRV)
            return nullptr;

        InjectKey key{ writeIndex, csmSRV };
        if (auto it = m_InjectBindingCache.find(key); it != m_InjectBindingCache.end())
            return it->second;

        const uint32_t prevIndex = 1u - (writeIndex & 1u);
        BindingSetDesc desc;
        desc.bindings =
        {
            BindingSetItem::ConstantBuffer(0, m_FogCB->GetDescriptor()),
            BindingSetItem::ConstantBuffer(1, m_ShadowCB->GetDescriptor()),
            BindingSetItem::TextureSRV(0, m_MediaVolume[prevIndex]->GetShaderResourceView()),
            BindingSetItem::TextureSRV(1, csmSRV),
            BindingSetItem::TextureUAV(0, m_MediaVolume[writeIndex]->GetStorageView(0)),
            BindingSetItem::Sampler(0, m_LinearSampler),
        };
        Ref<BindingSet> set = BindingSet::Create("[VolumetricFog] Inject", m_InjectPipelineLayout, 0, desc);
        m_InjectBindingCache.emplace(key, set);
        return set;
    }

    void VolumetricFogSystem::TransitionTexture(nri::CommandBuffer *cmd, const Ref<Texture> &tex, nri::Layout layout, nri::AccessBits access, nri::StageBits stages)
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

    bool VolumetricFogSystem::Build(
        nri::CommandBuffer *cmd,
        const WorldEnvironment::VolumetricFogSettings &settings,
        ICamera *camera,
        const glm::mat4 &prevViewProj,
        bool prevViewProjValid,
        const glm::vec3 &sunDir,
        const glm::vec3 &sunColor,
        float sunIntensity,
        const Ref<Texture> &csmShadowTex,
        const glm::mat4 lightViewProj[4],
        const float cascadeSplits[4])
    {
        IGN_PROFILE_FUNCTION();

        if (!cmd || !camera || !m_InjectPipeline || !m_ScatterPipeline || !m_AccumulatedVolume)
            return false;

        nri::Descriptor *csmSRV = (csmShadowTex && csmShadowTex->GetShaderResourceView())
            ? csmShadowTex->GetShaderResourceView()
            : GetFallbackShadowArrayTexture()->GetShaderResourceView();

        const uint32_t writeIndex = m_CurrentIndex & 1u;
        const uint32_t prevIndex = 1u - writeIndex;

        Ref<BindingSet> injectSet = GetOrCreateInjectBindingSet(writeIndex, csmSRV);
        Ref<BindingSet> scatterSet = m_ScatterBindingSet[writeIndex];
        if (!injectSet || !injectSet->GetHandle() || !scatterSet || !scatterSet->GetHandle())
            return false;

        WorldEnvironment::VolumetricFogSettings effectiveSettings = settings;
        if (m_FrameIndex == 0 || !prevViewProjValid)
            effectiveSettings.temporalBlend = 0.0f;

        const glm::mat4 viewProj = camera->GetProjection() * camera->GetView();
        const glm::mat4 invViewProj = glm::inverse(viewProj);
        VolumetricFog_GPUData fogData = BuildGPUData(
            effectiveSettings,
            invViewProj,
            prevViewProj,
            camera->position,
            sunDir,
            sunColor,
            sunIntensity,
            camera->nearPlane,
            m_FrameIndex);
        m_FogCB->SetData(Buffer(&fogData, sizeof(fogData)));

        VolumetricShadowCascadeParams shadowParams{};
        if (lightViewProj && cascadeSplits && csmShadowTex && csmShadowTex->GetShaderResourceView())
        {
            for (int i = 0; i < 4; ++i)
                shadowParams.lightViewProj[i] = lightViewProj[i];
            shadowParams.cascadeSplits = glm::vec4(cascadeSplits[0], cascadeSplits[1], cascadeSplits[2], cascadeSplits[3]);
        }
        m_ShadowCB->SetData(Buffer(&shadowParams, sizeof(shadowParams)));

        VolumetricScatterParams scatterParams{};
        scatterParams.gridDimensions = glm::uvec4(kFroxelWidth, kFroxelHeight, kFroxelDepth, 0u);
        scatterParams.nearZ = std::max(camera->nearPlane, 0.05f);
        scatterParams.maxDist = std::max(10.0f, settings.maxDistance);
        m_ScatterCB->SetData(Buffer(&scatterParams, sizeof(scatterParams)));

        auto &nri = DeviceManager::GetInstance()->GetNRI();

        // 1. Inject media & CSM sun shafts into froxel grid
        TransitionTexture(cmd, m_MediaVolume[prevIndex], nri::Layout::SHADER_RESOURCE, nri::AccessBits::SHADER_RESOURCE, nri::StageBits::COMPUTE_SHADER);
        TransitionTexture(cmd, m_MediaVolume[writeIndex], nri::Layout::SHADER_RESOURCE_STORAGE, nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER);

        nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::COMPUTE, *m_InjectPipelineLayout);
        nri.CmdSetPipeline(*cmd, *m_InjectPipeline);
        {
            nri::SetDescriptorSetDesc setDesc = { 0, injectSet->GetHandle(), nri::BindPoint::COMPUTE };
            nri.CmdSetDescriptorSet(*cmd, setDesc);
        }
        nri.CmdDispatch(*cmd, { (kFroxelWidth + 7u) / 8u, (kFroxelHeight + 7u) / 8u, kFroxelDepth });

        // 2. Raymarch/accumulate scattering & transmittance front-to-back
        TransitionTexture(cmd, m_MediaVolume[writeIndex], nri::Layout::SHADER_RESOURCE, nri::AccessBits::SHADER_RESOURCE, nri::StageBits::COMPUTE_SHADER);
        TransitionTexture(cmd, m_AccumulatedVolume, nri::Layout::SHADER_RESOURCE_STORAGE, nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER);

        nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::COMPUTE, *m_ScatterPipelineLayout);
        nri.CmdSetPipeline(*cmd, *m_ScatterPipeline);
        {
            nri::SetDescriptorSetDesc setDesc = { 0, scatterSet->GetHandle(), nri::BindPoint::COMPUTE };
            nri.CmdSetDescriptorSet(*cmd, setDesc);
        }
        nri.CmdDispatch(*cmd, { (kFroxelWidth + 7u) / 8u, (kFroxelHeight + 7u) / 8u, 1u });

        TransitionTexture(cmd, m_AccumulatedVolume, nri::Layout::SHADER_RESOURCE, nri::AccessBits::SHADER_RESOURCE, nri::StageBits::FRAGMENT_SHADER | nri::StageBits::COMPUTE_SHADER);

        m_CurrentIndex = prevIndex;
        ++m_FrameIndex;
        return true;
    }

    float VolumetricFogSystem::HenyeyGreenstein(float cosTheta, float g)
    {
        const float gc = std::clamp(g, -0.95f, 0.95f);
        const float g2 = gc * gc;
        const float denom = std::max(1e-4f, 1.0f + g2 - 2.0f * gc * cosTheta);
        return (1.0f - g2) / (4.0f * 3.14159265f * std::pow(denom, 1.5f));
    }

    float VolumetricFogSystem::SliceToLinearDepth(uint32_t slice, float nearZ, float maxDist)
    {
        const float safeNear = std::max(nearZ, 0.05f);
        const float safeFar = std::max(maxDist, safeNear + 1.0f);
        const float t = static_cast<float>(std::min(slice, kFroxelDepth)) / static_cast<float>(kFroxelDepth);
        return safeNear * std::pow(safeFar / safeNear, t);
    }

    float VolumetricFogSystem::LinearDepthToSliceUV(float linearDepth, float nearZ, float maxDist)
    {
        const float safeNear = std::max(nearZ, 0.05f);
        const float safeFar = std::max(maxDist, safeNear + 1.0f);
        const float d = std::clamp(linearDepth, safeNear, safeFar);
        return std::log(d / safeNear) / std::log(safeFar / safeNear);
    }

    VolumetricFog_GPUData VolumetricFogSystem::BuildGPUData(
        const WorldEnvironment::VolumetricFogSettings &settings,
        const glm::mat4 &invViewProj,
        const glm::mat4 &prevViewProj,
        const glm::vec3 &cameraPos,
        const glm::vec3 &sunDir,
        const glm::vec3 &sunColor,
        float sunIntensity,
        float nearZ,
        uint32_t frameIndex)
    {
        VolumetricFog_GPUData gpu;
        gpu.invViewProj = invViewProj;
        gpu.prevViewProj = prevViewProj;
        gpu.cameraPosMaxDist = glm::vec4(cameraPos, std::max(10.0f, settings.maxDistance));
        const glm::vec3 normSun = glm::length(sunDir) > 1e-4f ? glm::normalize(sunDir) : glm::vec3(0.0f, -1.0f, 0.0f);
        gpu.sunDirIntensity = glm::vec4(normSun, std::max(0.0f, sunIntensity));
        gpu.sunColorShafts = glm::vec4(sunColor, std::max(0.0f, settings.lightShaftIntensity));
        gpu.fogAlbedoDensity = glm::vec4(settings.albedo, std::max(0.0f, settings.density));
        gpu.mediaParams = glm::vec4(
            std::max(0.0f, settings.scattering),
            std::max(0.0f, settings.absorption),
            std::clamp(settings.anisotropy, -0.9f, 0.9f),
            std::max(0.0f, settings.heightFalloff));
        gpu.gridAndTemporal = glm::vec4(
            static_cast<float>(kFroxelWidth),
            static_cast<float>(kFroxelHeight),
            static_cast<float>(kFroxelDepth),
            std::clamp(settings.temporalBlend, 0.0f, 0.98f));
        gpu.depthParams = glm::vec4(std::max(0.05f, nearZ), std::max(10.0f, settings.maxDistance), settings.heightOffset, static_cast<float>(frameIndex % 64u));
        return gpu;
    }
}
