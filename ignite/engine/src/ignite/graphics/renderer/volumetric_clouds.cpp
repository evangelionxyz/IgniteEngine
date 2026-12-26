// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"
#include "volumetric_clouds.hpp"
#include "ignite/core/device/device_manager.hpp"
#include "ignite/core/profiler/profiler.hpp"
#include "ignite/graphics/shader.hpp"
#include "ignite/graphics/renderer.hpp"
#include "ignite/graphics/gpu_upload_sync.hpp"
#include "ignite/scene/icamera.hpp"

#include <algorithm>
#include <cmath>

namespace ignite
{
    namespace
    {
        struct VolumetricCloud_GPUData
        {
            glm::mat4 invViewProj = glm::mat4(1.0f);
            glm::mat4 prevViewProj = glm::mat4(1.0f);
            glm::vec4 cameraPosMaxDist = glm::vec4(0.0f, 0.0f, 0.0f, 12000.0f);
            glm::vec4 sunDirIntensity = glm::vec4(0.0f, -1.0f, 0.0f, 1.0f);
            glm::vec4 sunColorSilver = glm::vec4(1.0f, 0.98f, 0.95f, 1.4f);
            glm::vec4 cloudShapeParams = glm::vec4(0.52f, 0.045f, 180.0f, 520.0f);
            glm::vec4 cloudScaleWind = glm::vec4(0.0012f, 0.0065f, 8.0f, 2.0f);
            glm::vec4 cloudTimeAmbient = glm::vec4(0.0f, 0.80f, 0.35f, 0.0f);
            glm::vec4 cloudColorAndWidth = glm::vec4(1.0f, 0.98f, 0.95f, 1.0f);
            glm::vec4 outResAndDepth = glm::vec4(1.0f, 0.1f, 500.0f, 0.0f);
        };

        Ref<Texture> s_FallbackCloudTexture;
    }

    VolumetricClouds::VolumetricClouds()
    {
        m_CloudCB = ConstantBuffer::Create(sizeof(VolumetricCloud_GPUData), true, 16, "[VolumetricClouds] Params CB");
    }

    VolumetricClouds::~VolumetricClouds()
    {
        m_BindingCache.clear();
        m_LastOutputTex.reset();
        m_CloudRT[0].reset();
        m_CloudRT[1].reset();

        auto *dm = DeviceManager::GetInstance();
        if (dm && dm->GetDevice())
        {
            GPUUploadSync::DeviceWaitIdle(dm->GetDevice());
            auto &nri = dm->GetNRI();
            if (m_LinearSampler) { nri.DestroyDescriptor(m_LinearSampler); m_LinearSampler = nullptr; }
            if (m_Pipeline) { nri.DestroyPipeline(m_Pipeline); m_Pipeline = nullptr; }
            if (m_PipelineLayout)
            {
                BindingSet::OnPipelineLayoutDestroyed(m_PipelineLayout);
                nri.DestroyPipelineLayout(m_PipelineLayout);
                m_PipelineLayout = nullptr;
            }
        }
    }

    Ref<VolumetricClouds> VolumetricClouds::Create()
    {
        return CreateRef<VolumetricClouds>();
    }

    Ref<Texture> VolumetricClouds::GetFallbackTexture()
    {
        if (s_FallbackCloudTexture && s_FallbackCloudTexture->GetHandle())
            return s_FallbackCloudTexture;

        TextureCreateInfo info;
        info.dimension = nri::TextureType::TEXTURE_2D;
        info.width = 1;
        info.height = 1;
        info.format = nri::Format::RGBA16_SFLOAT;
        info.isUAV = false;
        info.bindless = false;
        info.initialLayout = nri::Layout::SHADER_RESOURCE;
        info.initialAccess = nri::AccessBits::SHADER_RESOURCE;
        info.initialStages = nri::StageBits::FRAGMENT_SHADER;
        info.keepInitialState = true;
        s_FallbackCloudTexture = Texture::Create(info, "[VolumetricClouds] Fallback");

        // RGBA16F (0, 0, 0, 1.0f): zero inscattering, full transmittance
        const uint16_t clearPixel[4] = { 0u, 0u, 0u, 0x3C00u };
        s_FallbackCloudTexture->UploadRawData(clearPixel, sizeof(clearPixel), sizeof(clearPixel));
        return s_FallbackCloudTexture;
    }

    void VolumetricClouds::ShutdownFallbackResources()
    {
        s_FallbackCloudTexture.reset();
    }

    void VolumetricClouds::OnResize(uint32_t viewportWidth, uint32_t viewportHeight)
    {
        // Caller (SceneRenderer::ResizeFramebuffer) has already waited for GPU idle.
        m_BindingCache.clear();
        m_FrameIndex = 0;
        m_CurrentIndex = 0;
        m_HasLastProjection = false;

        const uint32_t halfW = std::max(1u, viewportWidth / 2u);
        const uint32_t halfH = std::max(1u, viewportHeight / 2u);
        if (!m_CloudRT[0] || !m_CloudRT[1] || m_Width != halfW || m_Height != halfH)
        {
            m_Width = halfW;
            m_Height = halfH;

            auto makeRT = [&](const char *name) -> Ref<Texture>
            {
                TextureCreateInfo info;
                info.dimension = nri::TextureType::TEXTURE_2D;
                info.width = halfW;
                info.height = halfH;
                info.format = nri::Format::RGBA16_SFLOAT;
                info.isUAV = true;
                info.bindless = false;
                info.initialLayout = nri::Layout::SHADER_RESOURCE;
                info.initialAccess = nri::AccessBits::SHADER_RESOURCE;
                info.initialStages = nri::StageBits::FRAGMENT_SHADER | nri::StageBits::COMPUTE_SHADER;
                info.keepInitialState = true;
                return Texture::Create(info, name);
            };

            m_CloudRT[0] = makeRT("[VolumetricClouds] RT 0");
            m_CloudRT[1] = makeRT("[VolumetricClouds] RT 1");
            m_LastOutputTex = m_CloudRT[0];
        }
    }

    bool VolumetricClouds::EnsureResources(uint32_t viewportWidth, uint32_t viewportHeight)
    {
        const uint32_t halfW = std::max(1u, viewportWidth / 2u);
        const uint32_t halfH = std::max(1u, viewportHeight / 2u);
        bool recreated = false;

        if (!m_CloudRT[0] || !m_CloudRT[1] || m_Width != halfW || m_Height != halfH)
        {
            if (m_CloudRT[0] || m_CloudRT[1])
            {
                if (auto *dm = DeviceManager::GetInstance(); dm && dm->GetDevice())
                    GPUUploadSync::DeviceWaitIdle(dm->GetDevice());
            }

            m_BindingCache.clear();
            m_Width = halfW;
            m_Height = halfH;
            m_FrameIndex = 0;
            m_CurrentIndex = 0;
            m_HasLastProjection = false;

            auto makeRT = [&](const char *name) -> Ref<Texture>
            {
                TextureCreateInfo info;
                info.dimension = nri::TextureType::TEXTURE_2D;
                info.width = halfW;
                info.height = halfH;
                info.format = nri::Format::RGBA16_SFLOAT;
                info.isUAV = true;
                info.bindless = false;
                info.initialLayout = nri::Layout::SHADER_RESOURCE;
                info.initialAccess = nri::AccessBits::SHADER_RESOURCE;
                info.initialStages = nri::StageBits::FRAGMENT_SHADER | nri::StageBits::COMPUTE_SHADER;
                info.keepInitialState = true;
                return Texture::Create(info, name);
            };

            m_CloudRT[0] = makeRT("[VolumetricClouds] RT 0");
            m_CloudRT[1] = makeRT("[VolumetricClouds] RT 1");
            m_LastOutputTex = m_CloudRT[0];
            recreated = true;
        }

        EnsurePipeline();
        return recreated;
    }

    void VolumetricClouds::EnsurePipeline()
    {
        auto *dm = DeviceManager::GetInstance();
        if (!dm || !dm->GetDevice() || m_Pipeline)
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

        m_LayoutDesc = BindingLayoutDesc{};
        m_LayoutDesc.SetVisibility(nri::StageBits::COMPUTE_SHADER);
        m_LayoutDesc.bindings =
        {
            BindingLayoutItem::VolatileConstantBuffer(0),
            BindingLayoutItem::TextureSRV(0),
            BindingLayoutItem::TextureSRV(1),
            BindingLayoutItem::TextureUAV(0),
            BindingLayoutItem::Sampler(0),
        };
        m_PipelineLayout = m_LayoutDesc.CreatePipelineLayout(nri::StageBits::COMPUTE_SHADER);
        m_Shader = Shader::Create("resources/shaders/volumetric_clouds.compute.hlsl", UMBRA_SHADER_TYPE_COMPUTE, false);

        nri::ComputePipelineDesc desc = {};
        desc.pipelineLayout = m_PipelineLayout;
        desc.shader = m_Shader->GetShaderDesc();
        nri.CreateComputePipeline(*device, desc, m_Pipeline);
    }

    Ref<BindingSet> VolumetricClouds::GetOrCreateBindingSet(uint32_t writeIndex, nri::Descriptor *depthSRV)
    {
        if (!m_PipelineLayout || !m_CloudRT[0] || !m_CloudRT[1] || !m_LinearSampler || !depthSRV)
            return nullptr;

        BindingKey key{ writeIndex, depthSRV };
        if (auto it = m_BindingCache.find(key); it != m_BindingCache.end())
            return it->second;

        const uint32_t prevIndex = 1u - (writeIndex & 1u);
        BindingSetDesc desc;
        desc.bindings =
        {
            BindingSetItem::ConstantBuffer(0, m_CloudCB->GetDescriptor()),
            BindingSetItem::TextureSRV(0, depthSRV),
            BindingSetItem::TextureSRV(1, m_CloudRT[prevIndex]->GetShaderResourceView()),
            BindingSetItem::TextureUAV(0, m_CloudRT[writeIndex]->GetStorageView(0)),
            BindingSetItem::Sampler(0, m_LinearSampler),
        };
        Ref<BindingSet> set = BindingSet::Create("[VolumetricClouds]", m_PipelineLayout, 0, desc);
        m_BindingCache.emplace(key, set);
        return set;
    }

    void VolumetricClouds::TransitionTexture(nri::CommandBuffer *cmd, const Ref<Texture> &tex, nri::Layout layout, nri::AccessBits access, nri::StageBits stages)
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

    bool VolumetricClouds::Build(
        nri::CommandBuffer *cmd,
        const WorldEnvironment::VolumetricCloudSettings &settings,
        ICamera *camera,
        const glm::mat4 &prevViewProj,
        bool prevViewProjValid,
        const glm::vec3 &sunDir,
        const glm::vec3 &sunColor,
        float sunIntensity,
        const Ref<Texture> &depthTex)
    {
        IGN_PROFILE_FUNCTION();

        if (!cmd || !camera || !m_Pipeline || !m_CloudRT[0] || !m_CloudRT[1])
            return false;

        const glm::mat4 currProj = camera->GetProjection();
        if (m_HasLastProjection)
        {
            bool projChanged = false;
            for (int col = 0; col < 4 && !projChanged; ++col)
            {
                for (int row = 0; row < 4; ++row)
                {
                    if (std::abs(currProj[col][row] - m_LastProjection[col][row]) > 1e-4f)
                    {
                        projChanged = true;
                        break;
                    }
                }
            }
            if (projChanged)
            {
                m_FrameIndex = 0;
                m_CurrentIndex = 0;
            }
        }
        m_LastProjection = currProj;
        m_HasLastProjection = true;

        const bool hasDepth = (depthTex && depthTex->GetShaderResourceView() && depthTex->GetCurrentLayout() != nri::Layout::UNDEFINED);
        nri::Descriptor *depthSRV = hasDepth
            ? depthTex->GetShaderResourceView()
            : Renderer::GetWhiteTexture()->GetShaderResourceView();

        const uint32_t writeIndex = (m_FrameIndex == 0) ? 0u : (m_CurrentIndex & 1u);
        const uint32_t prevIndex = 1u - writeIndex;

        Ref<BindingSet> set = GetOrCreateBindingSet(writeIndex, depthSRV);
        if (!set || !set->GetHandle())
            return false;

        const float elapsedSeconds = std::chrono::duration<float>(std::chrono::steady_clock::now() - m_StartTime).count();
        const float bottomAlt = std::max(10.0f, settings.cloudBottomAltitude);
        const float topAlt = std::max(bottomAlt + 40.0f, settings.cloudTopAltitude);
        const glm::vec2 windDir = glm::length(settings.windDirection) > 1e-4f
            ? glm::normalize(settings.windDirection)
            : glm::vec2(1.0f, 0.0f);
        const glm::vec3 normSun = glm::length(sunDir) > 1e-4f ? glm::normalize(sunDir) : glm::vec3(0.0f, -1.0f, 0.0f);

        VolumetricCloud_GPUData cb{};
        cb.invViewProj = glm::inverse(currProj * camera->GetView());
        cb.prevViewProj = prevViewProj;
        cb.cameraPosMaxDist = glm::vec4(camera->position, std::max(500.0f, settings.maxDistance));
        cb.sunDirIntensity = glm::vec4(normSun, std::max(0.0f, sunIntensity));
        cb.sunColorSilver = glm::vec4(sunColor, std::max(0.0f, settings.silverLiningIntensity));
        cb.cloudShapeParams = glm::vec4(
            std::clamp(settings.coverage, 0.0f, 1.0f),
            std::max(0.0f, settings.density),
            bottomAlt,
            topAlt);
        cb.cloudScaleWind = glm::vec4(
            std::max(0.0001f, settings.scale),
            std::max(0.0005f, settings.detailScale),
            windDir.x * settings.windSpeed,
            windDir.y * settings.windSpeed);
        cb.cloudTimeAmbient = glm::vec4(
            elapsedSeconds,
            (m_FrameIndex == 0 || !prevViewProjValid) ? 0.0f : std::clamp(settings.temporalBlend, 0.0f, 0.95f),
            std::max(0.0f, settings.ambientIntensity),
            static_cast<float>(m_FrameIndex % 64u));
        cb.cloudColorAndWidth = glm::vec4(settings.cloudColor, static_cast<float>(m_Width));
        cb.outResAndDepth = glm::vec4(static_cast<float>(m_Height), std::max(0.05f, camera->nearPlane), std::max(1.0f, camera->farPlane), hasDepth ? 1.0f : 0.0f);
        m_CloudCB->SetData(Buffer(&cb, sizeof(cb)));

        auto &nri = DeviceManager::GetInstance()->GetNRI();

        TransitionTexture(cmd, m_CloudRT[prevIndex], nri::Layout::SHADER_RESOURCE, nri::AccessBits::SHADER_RESOURCE, nri::StageBits::COMPUTE_SHADER);
        TransitionTexture(cmd, m_CloudRT[writeIndex], nri::Layout::SHADER_RESOURCE_STORAGE, nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER);

        nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::COMPUTE, *m_PipelineLayout);
        nri.CmdSetPipeline(*cmd, *m_Pipeline);
        {
            nri::SetDescriptorSetDesc setDesc = { 0, set->GetHandle(), nri::BindPoint::COMPUTE };
            nri.CmdSetDescriptorSet(*cmd, setDesc);
        }
        nri.CmdDispatch(*cmd, { (m_Width + 7u) / 8u, (m_Height + 7u) / 8u, 1u });

        TransitionTexture(cmd, m_CloudRT[writeIndex], nri::Layout::SHADER_RESOURCE, nri::AccessBits::SHADER_RESOURCE, nri::StageBits::FRAGMENT_SHADER | nri::StageBits::COMPUTE_SHADER);

        m_LastOutputTex = m_CloudRT[writeIndex];
        m_CurrentIndex = prevIndex;
        ++m_FrameIndex;
        return true;
    }
}
