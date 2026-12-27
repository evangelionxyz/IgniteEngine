// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"
#include "scene_renderer_internal.hpp"

namespace ignite
{
    void SceneRenderer::SetReflectionProbeSet(const Ref<ReflectionProbeSet> &probeSet)
    {
        m_ActiveReflectionProbeSet = probeSet;
        m_LoadedReflectionSignature.clear();
    }

    void SceneRenderer::ClearReflectionProbeSet()
    {
        m_ActiveReflectionProbeSet.reset();
        m_LoadedReflectionSignature.clear();
    }

    void SceneRenderer::SetIrradianceVolume(const Ref<IrradianceVolume> &volume, const std::string &sourcePath)
    {
        m_ActiveIrradianceVolume = volume;
        m_LoadedIrradiancePath = sourcePath;
        if (m_ActiveIrradianceVolume && m_ActiveIrradianceVolume->IsValid())
        {
            SetDebugProbes(m_ActiveIrradianceVolume->BuildDebugProbes());
        }
        else
        {
            ClearDebugProbes();
        }
    }

    void SceneRenderer::ClearIrradianceVolume()
    {
        m_ActiveIrradianceVolume.reset();
        m_LoadedIrradiancePath.clear();
        ClearDebugProbes();
    }

    void SceneRenderer::SetDebugProbes(std::vector<DebugProbeGPU> probes)
    {
        m_DebugProbes = std::move(probes);
    }

    void SceneRenderer::ClearDebugProbes()
    {
        m_DebugProbes.clear();
    }

    void SceneRenderer::EnsureSkySHBuffers()
    {
        if (m_SkySHGpuBuffer && m_SkySHGpuUAV && m_SkySHReadbacks[0].readbackBuffer)
        {
            return;
        }

        auto *dm = DeviceManager::GetInstance();
        if (!dm || !dm->GetDevice())
        {
            return;
        }

        const auto &nri = dm->GetCoreInterface();
        nri::Device *device = dm->GetDevice();

        if (!m_SkySHGpuBuffer)
        {
            nri::BufferDesc gpuDesc = {};
            gpuDesc.size = sizeof(ProbeSHOutputGPU);
            gpuDesc.structureStride = sizeof(ProbeSHOutputGPU);
            gpuDesc.usage = nri::BufferUsageBits::SHADER_RESOURCE_STORAGE;
            nri.CreateCommittedBuffer(*device, nri::MemoryLocation::DEVICE, 1.0f, gpuDesc, m_SkySHGpuBuffer);

            nri::BufferViewDesc viewDesc = {};
            viewDesc.buffer = m_SkySHGpuBuffer;
            viewDesc.type = nri::BufferView::STORAGE_STRUCTURED_BUFFER;
            viewDesc.offset = 0;
            viewDesc.size = sizeof(ProbeSHOutputGPU);
            viewDesc.structureStride = sizeof(ProbeSHOutputGPU);
            nri.CreateBufferView(viewDesc, m_SkySHGpuUAV);
        }

        for (auto &slot : m_SkySHReadbacks)
        {
            if (!slot.readbackBuffer)
            {
                nri::BufferDesc rbDesc = {};
                rbDesc.size = sizeof(ProbeSHOutputGPU);
                rbDesc.usage = nri::BufferUsageBits::NONE;
                nri.CreateCommittedBuffer(*device, nri::MemoryLocation::HOST_READBACK, 1.0f, rbDesc, slot.readbackBuffer);
                slot.pending = false;
            }
        }
    }

    void SceneRenderer::EnsureDebugProbeBuffers(size_t requiredCount)
    {
        if (requiredCount == 0)
        {
            return;
        }
        if (m_DebugProbeBuffer && m_DebugProbeSRV && m_DebugProbeMapped && requiredCount <= m_DebugProbeCapacity)
        {
            return;
        }

        auto *dm = DeviceManager::GetInstance();
        if (!dm || !dm->GetDevice())
        {
            return;
        }

        const auto &nri = dm->GetCoreInterface();
        nri::Device *device = dm->GetDevice();

        if (m_DebugProbeBuffer)
        {
            GPUUploadSync::DeviceWaitIdle(device);
            if (m_DebugProbeMapped)
            {
                nri.UnmapBuffer(*m_DebugProbeBuffer);
                m_DebugProbeMapped = nullptr;
            }
            if (m_DebugProbeSRV)
            {
                nri.DestroyDescriptor(m_DebugProbeSRV);
                m_DebugProbeSRV = nullptr;
            }
            nri.DestroyBuffer(m_DebugProbeBuffer);
            m_DebugProbeBuffer = nullptr;
        }

        m_DebugProbeCapacity = std::max<size_t>(requiredCount, 64u);
        const uint64_t byteSize = static_cast<uint64_t>(m_DebugProbeCapacity) * sizeof(DebugProbeGPU);

        nri::BufferDesc bufDesc = {};
        bufDesc.size = byteSize;
        bufDesc.structureStride = sizeof(DebugProbeGPU);
        bufDesc.usage = nri::BufferUsageBits::SHADER_RESOURCE;
        nri.CreateCommittedBuffer(*device, nri::MemoryLocation::HOST_UPLOAD, 1.0f, bufDesc, m_DebugProbeBuffer);

        nri::BufferViewDesc viewDesc = {};
        viewDesc.buffer = m_DebugProbeBuffer;
        viewDesc.type = nri::BufferView::STRUCTURED_BUFFER;
        viewDesc.offset = 0;
        viewDesc.size = byteSize;
        viewDesc.structureStride = sizeof(DebugProbeGPU);
        nri.CreateBufferView(viewDesc, m_DebugProbeSRV);

        m_DebugProbeMapped = static_cast<uint8_t *>(nri.MapBuffer(*m_DebugProbeBuffer, 0, byteSize));
    }

    void SceneRenderer::ShutdownGIResources()
    {
        m_DebugProbePSOCache.clear();
        m_DebugProbes.clear();
        m_ActiveIrradianceVolume.reset();
        m_LoadedIrradiancePath.clear();
        m_ActiveReflectionProbeSet.reset();
        m_LoadedReflectionSignature.clear();

        auto *dm = DeviceManager::GetInstance();
        if (!dm)
        {
            return;
        }
        const auto &nri = dm->GetCoreInterface();

        if (m_SkySHGpuUAV) { nri.DestroyDescriptor(m_SkySHGpuUAV); m_SkySHGpuUAV = nullptr; }
        if (m_SkySHGpuBuffer) { nri.DestroyBuffer(m_SkySHGpuBuffer); m_SkySHGpuBuffer = nullptr; }
        for (auto &slot : m_SkySHReadbacks)
        {
            if (slot.readbackBuffer) { nri.DestroyBuffer(slot.readbackBuffer); slot.readbackBuffer = nullptr; }
            slot.pending = false;
        }
        m_SkySHGpuWritten = false;
        // Preserve m_HasValidSkySH and m_CachedSkySH as warm-start fallback across Play/Stop scene switches;
        // m_SkyIBLState.valid is cleared by ClearResources() so fresh SkySH is immediately re-projected.

        if (m_DebugProbeMapped && m_DebugProbeBuffer)
        {
            nri.UnmapBuffer(*m_DebugProbeBuffer);
            m_DebugProbeMapped = nullptr;
        }
        if (m_DebugProbeSRV) { nri.DestroyDescriptor(m_DebugProbeSRV); m_DebugProbeSRV = nullptr; }
        if (m_DebugProbeBuffer) { nri.DestroyBuffer(m_DebugProbeBuffer); m_DebugProbeBuffer = nullptr; }
        m_DebugProbeCapacity = 0;

        if (m_DebugProbePipelineLayout)
        {
            BindingSet::OnPipelineLayoutDestroyed(m_DebugProbePipelineLayout);
            nri.DestroyPipelineLayout(m_DebugProbePipelineLayout);
            m_DebugProbePipelineLayout = nullptr;
        }
    }

    void SceneRenderer::UpdateSkyIBL(nri::CommandBuffer *cmd, ICamera *camera, FrameContext *frameContext)
    {
        IGN_PROFILE_FUNCTION();

        if (!cmd || !frameContext)
        {
            return;
        }

        if (m_SceneGPUData.enableIBL == 0 || !m_WorldEnvironment || !m_WorldEnvironment->environment || m_WorldEnvironment->dirtyEnvironment)
        {
            m_GIGPUData.skyPrefilterCubeIndex = -1;
            m_GIGPUData.skyPrefilterMipCount = 1;
            m_GIGPUData.skySH[0].w = 0.0f;
            frameContext->giBuffer.SetData(&m_GIGPUData, sizeof(m_GIGPUData));
            return;
        }

        const uint32_t slotIdx = std::min<uint32_t>(frameContext->frameIndexInFlight, static_cast<uint32_t>(m_SkySHReadbacks.size() - 1u));
        if (m_SkySHReadbacks[slotIdx].pending && m_SkySHReadbacks[slotIdx].readbackBuffer)
        {
            const auto &nri = DeviceManager::GetInstance()->GetCoreInterface();
            if (const void *mapped = nri.MapBuffer(*m_SkySHReadbacks[slotIdx].readbackBuffer, 0, sizeof(ProbeSHOutputGPU)))
            {
                ProbeSHOutputGPU gpuOut{};
                std::memcpy(&gpuOut, mapped, sizeof(ProbeSHOutputGPU));
                nri.UnmapBuffer(*m_SkySHReadbacks[slotIdx].readbackBuffer);
                for (int i = 0; i < 9; ++i)
                {
                    m_CachedSkySH.c[i] = glm::vec3(gpuOut.coeff[i]);
                }
                const bool wasValid = m_HasValidSkySH;
                m_HasValidSkySH = true;
                if (!wasValid)
                {
                    ResetTemporalHistory();
                }
            }
            m_SkySHReadbacks[slotIdx].pending = false;
        }

        Ref<Texture> srcEnvTex = GetEnvironmentMapColorTexture();
        if (!srcEnvTex || !srcEnvTex->IsReady() || !srcEnvTex->GetHandle())
        {
            m_GIGPUData.skyPrefilterCubeIndex = -1;
            m_GIGPUData.skyPrefilterMipCount = 1;
            m_GIGPUData.skySH[0].w = 0.0f;
            frameContext->giBuffer.SetData(&m_GIGPUData, sizeof(m_GIGPUData));
            return;
        }

        const int32_t skyType = static_cast<int32_t>(m_WorldEnvironment->skyType);
        const glm::vec4 sunColor = m_SceneGPUData.sunColor;
        const glm::vec3 sunDir = glm::vec3(m_SceneGPUData.sunDirection);
        const float altitudeBucketKm = camera ? (std::round(camera->position.y * 0.02f) * 0.05f) : 0.0f;

        uint64_t atmoHash = 0;
        if (m_WorldEnvironment->skyType == SkyType::ProceduralSky)
        {
            const auto *bytes = reinterpret_cast<const uint8_t *>(&m_WorldEnvironment->atmosphereParams);
            atmoHash = 14695981039346656037ull;
            for (size_t i = 0; i < sizeof(AtmosphereParams); ++i)
            {
                atmoHash ^= bytes[i];
                atmoHash *= 1099511628211ull;
            }
        }

        const bool changed = !m_SkyIBLState.valid
            || !m_SkyRawCube
            || !m_SkyPrefilterCube
            || m_SkyIBLState.skyType != skyType
            || m_SkyIBLState.srcTexture != srcEnvTex->GetHandle()
            || m_SkyIBLState.sunColor != sunColor
            || m_SkyIBLState.sunDir != sunDir
            || m_SkyIBLState.atmoHash != atmoHash
            || m_SkyIBLState.altitudeKm != altitudeBucketKm;

        if (changed)
        {
            if (!m_IBLPrefilter)
            {
                m_IBLPrefilter = CreateRef<IBLPrefilter>();
            }

            constexpr uint32_t kSkyCubeSize = 128;
            constexpr uint32_t kSkyRawMips = 8;
            constexpr uint32_t kSkyPrefilterMips = 6;

            if (!m_SkyRawCube)
            {
                TextureCreateInfo rawInfo;
                rawInfo.width = kSkyCubeSize;
                rawInfo.height = kSkyCubeSize;
                rawInfo.depth = 1;
                rawInfo.mipLevels = kSkyRawMips;
                rawInfo.arraySize = 6;
                rawInfo.sampleCount = 1;
                rawInfo.dimension = nri::TextureType::TEXTURE_2D;
                rawInfo.format = nri::Format::RGBA16_SFLOAT;
                rawInfo.isCubeMap = true;
                rawInfo.isRenderTarget = false;
                rawInfo.isUAV = true;
                rawInfo.bindless = false;
                m_SkyRawCube = Texture::Create(rawInfo, "[SceneRenderer SkyRawCube]");
            }

            if (!m_SkyPrefilterCube)
            {
                TextureCreateInfo preInfo;
                preInfo.width = kSkyCubeSize;
                preInfo.height = kSkyCubeSize;
                preInfo.depth = 1;
                preInfo.mipLevels = kSkyPrefilterMips;
                preInfo.arraySize = 6;
                preInfo.sampleCount = 1;
                preInfo.dimension = nri::TextureType::TEXTURE_2D;
                preInfo.format = nri::Format::RGBA16_SFLOAT;
                preInfo.isCubeMap = true;
                preInfo.isRenderTarget = false;
                preInfo.isUAV = true;
                preInfo.bindless = true;
                preInfo.forceBindless = true;
                preInfo.samplerLinearFiltering = true;
                m_SkyPrefilterCube = Texture::Create(preInfo, "[SceneRenderer SkyPrefilterCube]");
            }

            const float cameraAltitudeKm = camera ? (camera->position.y * 0.001f) : 0.0f;
            m_IBLPrefilter->ConvertEnv2DToCube(cmd, srcEnvTex, m_SkyRawCube, skyType, cameraAltitudeKm);
            m_IBLPrefilter->GenerateCubeMips(cmd, m_SkyRawCube);
            m_IBLPrefilter->PrefilterGGX(cmd, m_SkyRawCube, m_SkyPrefilterCube, 64);

            EnsureSkySHBuffers();
            if (m_SkySHGpuBuffer && m_SkySHGpuUAV && m_SkySHReadbacks[slotIdx].readbackBuffer)
            {
                const auto &nri = DeviceManager::GetInstance()->GetCoreInterface();
                if (m_SkySHGpuWritten)
                {
                    nri::BufferBarrierDesc preB = {};
                    preB.buffer = m_SkySHGpuBuffer;
                    preB.before = { nri::AccessBits::COPY_SOURCE, nri::StageBits::COPY };
                    preB.after = { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER };
                    nri::BarrierDesc bDesc = {};
                    bDesc.buffers = &preB;
                    bDesc.bufferNum = 1;
                    nri.CmdBarrier(*cmd, bDesc);
                }

                m_IBLPrefilter->ProjectCubeToSH(cmd, m_SkyRawCube, m_SkySHGpuUAV, 0u, true, 6.0f);

                nri::BufferBarrierDesc postB = {};
                postB.buffer = m_SkySHGpuBuffer;
                postB.before = { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER };
                postB.after = { nri::AccessBits::COPY_SOURCE, nri::StageBits::COPY };
                nri::BarrierDesc bDesc = {};
                bDesc.buffers = &postB;
                bDesc.bufferNum = 1;
                nri.CmdBarrier(*cmd, bDesc);

                nri.CmdCopyBuffer(*cmd, *m_SkySHReadbacks[slotIdx].readbackBuffer, 0, *m_SkySHGpuBuffer, 0, sizeof(ProbeSHOutputGPU));
                m_SkySHGpuWritten = true;
                m_SkySHReadbacks[slotIdx].pending = true;
            }

            BindlessSystem::FlushPendingWrites();

            m_SkyIBLState.valid = true;
            m_SkyIBLState.skyType = skyType;
            m_SkyIBLState.srcTexture = srcEnvTex->GetHandle();
            m_SkyIBLState.sunColor = sunColor;
            m_SkyIBLState.sunDir = sunDir;
            m_SkyIBLState.atmoHash = atmoHash;
            m_SkyIBLState.altitudeKm = altitudeBucketKm;
        }

        if (m_SkyPrefilterCube && m_SkyPrefilterCube->GetBindlessIndex() != UINT32_MAX)
        {
            m_GIGPUData.skyPrefilterCubeIndex = static_cast<int32_t>(m_SkyPrefilterCube->GetBindlessIndex());
            m_GIGPUData.skyPrefilterMipCount = static_cast<int32_t>(m_SkyPrefilterCube->GetCreateInfo().mipLevels);
        }
        else
        {
            m_GIGPUData.skyPrefilterCubeIndex = -1;
            m_GIGPUData.skyPrefilterMipCount = 1;
        }

        if (m_HasValidSkySH)
        {
            for (int i = 0; i < 9; ++i)
            {
                m_GIGPUData.skySH[i] = glm::vec4(m_CachedSkySH.c[i], i == 0 ? 1.0f : 0.0f);
            }
        }
        else
        {
            m_GIGPUData.skySH[0].w = 0.0f;
        }

        frameContext->giBuffer.SetData(&m_GIGPUData, sizeof(m_GIGPUData));
    }

    Ref<GraphicsPipeline> SceneRenderer::GetDebugProbePSO(RenderTarget *framebuffer, nri::FillMode fillMode)
    {
        auto key = MakeFramebufferKey(framebuffer, fillMode);
        if (auto it = m_DebugProbePSOCache.find(key); it != m_DebugProbePSOCache.end())
        {
            return it->second;
        }

        if (!m_DebugProbePipelineLayout)
        {
            m_DebugProbeLayout.SetVisibility(nri::StageBits::ALL);
            m_DebugProbeLayout.bindings = {
                BindingLayoutItem::VolatileConstantBuffer(0),
                BindingLayoutItem::StructuredBufferSRV(1)
            };
            m_DebugProbePipelineLayout = m_DebugProbeLayout.CreatePipelineLayout(nri::StageBits::ALL);
        }

        GraphicsPipelineParams params;
        params.enableBlend = false;
        params.enableDepthTest = true;
        params.enableDepthWrite = true;
        params.enableDepthStencil = false;
        params.fillMode = fillMode;
        params.cullMode = nri::CullMode::FRONT;
        params.depthFunc = nri::CompareOp::LESS_EQUAL;

        Ref<Shader> vertexShader = Shader::Create("resources/shaders/gi_debug_probe.vertex.hlsl", UMBRA_SHADER_TYPE_VERTEX, false);
        Ref<Shader> pixelShader = Shader::Create("resources/shaders/gi_debug_probe.pixel.hlsl", UMBRA_SHADER_TYPE_PIXEL, false);

        Ref<GraphicsPipeline> gp = GraphicsPipeline::Create("GI Debug Probe Pipeline");
        gp->SetShaders({ vertexShader, pixelShader })
            .AddBindingLayout(m_DebugProbeLayout)
            .Build(framebuffer, params);

        m_DebugProbePSOCache.emplace(key, gp);
        return gp;
    }

    void SceneRenderer::RenderDebugProbes(nri::CommandBuffer *cmd, RenderTarget *framebuffer, FrameContext *frameContext)
    {
        if (!cmd || !framebuffer || !frameContext)
        {
            return;
        }

        std::vector<DebugProbeGPU> fallbackProbes;
        const std::vector<DebugProbeGPU> *probes = &m_DebugProbes;
        if (probes->empty())
        {
            if (!m_HasValidSkySH)
            {
                return;
            }
            DebugProbeGPU skyProbe{};
            skyProbe.posAndRadius = glm::vec4(0.0f, 1.5f, 0.0f, 0.35f);
            for (int i = 0; i < 9; ++i)
            {
                skyProbe.sh[i] = glm::vec4(m_CachedSkySH.c[i], 0.0f);
            }
            skyProbe.stateAndFlags = glm::vec4(1.0f, 0.0f, 0.0f, 0.0f);
            fallbackProbes.push_back(skyProbe);
            probes = &fallbackProbes;
        }

        Ref<StaticMesh> sphereMesh = Renderer::GetDefaultMesh(EMeshType::SPHERE);
        if (!sphereMesh || sphereMesh->GetMeshInstances().empty())
        {
            return;
        }
        auto &primitive = sphereMesh->GetMeshInstances()[0]->GetPrimitive();
        if (!primitive)
        {
            return;
        }
        if (!primitive->vertexBuffer || !primitive->indexBuffer)
        {
            primitive->WriteBuffer(cmd);
        }
        if (!primitive->vertexBuffer || !primitive->indexBuffer)
        {
            return;
        }

        EnsureDebugProbeBuffers(probes->size());
        if (!m_DebugProbeMapped || !m_DebugProbeSRV)
        {
            return;
        }
        std::memcpy(m_DebugProbeMapped, probes->data(), probes->size() * sizeof(DebugProbeGPU));

        Ref<GraphicsPipeline> pso = GetDebugProbePSO(framebuffer, sceneRenderSettings.fillMode);
        if (!pso || !pso->GetHandle())
        {
            return;
        }

        BindingSetDesc bsDesc;
        bsDesc.bindings = {
            BindingSetItem::ConstantBuffer(0, frameContext->cameraBuffer.GetDescriptor()),
            BindingSetItem::StructuredBufferSRV(1, m_DebugProbeSRV)
        };
        Ref<BindingSet> bindingSet = BindingCache::GetOrCreateBindingSet(bsDesc, pso->GetPipelineLayout(), 0, "[GI Debug Probe Set0]");
        if (!bindingSet)
        {
            return;
        }

        const auto &nri = DeviceManager::GetInstance()->GetCoreInterface();
        const bool startedRendering = !framebuffer->IsRendering();
        if (startedRendering)
        {
            framebuffer->BeginRendering(cmd, false, false);
        }

        nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::GRAPHICS, *pso->GetPipelineLayout());
        nri.CmdSetPipeline(*cmd, *pso->GetHandle());

        nri::SetDescriptorSetDesc set0 = { 0, bindingSet->GetHandle(), nri::BindPoint::GRAPHICS };
        nri.CmdSetDescriptorSet(*cmd, set0);

        nri::VertexBufferDesc vbDesc = {};
        vbDesc.buffer = primitive->vertexBuffer->GetHandle();
        vbDesc.offset = 0;
        vbDesc.stride = sizeof(VertexMeshStatic);
        nri.CmdSetVertexBuffers(*cmd, 0, &vbDesc, 1);
        nri.CmdSetIndexBuffer(*cmd, *primitive->indexBuffer->GetHandle(), 0, nri::IndexType::UINT32);

        nri::DrawIndexedDesc drawDesc = {};
        drawDesc.indexNum = primitive->indexBuffer->GetCount();
        drawDesc.instanceNum = static_cast<uint32_t>(probes->size());
        nri.CmdDrawIndexed(*cmd, drawDesc);

        if (startedRendering)
        {
            framebuffer->EndRendering(cmd);
        }
    }


    Ref<GraphicsPipeline> SceneRenderer::GetEnvironmentPSO(RenderTarget *framebuffer, nri::FillMode fillMode)
    {
        auto key = MakeFramebufferKey(framebuffer, fillMode);
        auto it = m_EnvironmentPSOCache.find(key);
        if (it != m_EnvironmentPSOCache.end())
        {
            return it->second;
        }

        const bool hasDepthAttachment = framebuffer->HasDepthAttachment();

        GraphicsPipelineParams params;
        params.enableBlend = true;
        params.enableDepthWrite = false;
        params.enableDepthTest = hasDepthAttachment;
        params.enableDepthStencil = false;
        params.fillMode = fillMode;
        params.cullMode = nri::CullMode::FRONT;
        params.depthFunc = nri::CompareOp::LESS_EQUAL;

        Ref<Shader> vertexShader = Shader::Create("resources/shaders/skybox.vertex.hlsl", UMBRA_SHADER_TYPE_VERTEX, false);
        Ref<Shader> pixelShader = Shader::Create("resources/shaders/skybox.pixel.hlsl", UMBRA_SHADER_TYPE_PIXEL, false);

        auto gp = GraphicsPipeline::Create("Skybox Pipeline");
        gp->SetShaders({ vertexShader, pixelShader })
            .AddBindingLayout(Renderer::GetBindingLayout(EBindingLayout::ENVIRONMENT))
            .Build(framebuffer, params);

        m_EnvironmentPSOCache.emplace(key, gp);
        return gp;
    }

    SCGIRuntimeParams SceneRenderer::BuildSCGIRuntimeParams() const
    {
        SCGIRuntimeParams p{};
        p.intensity = std::clamp(sceneRenderSettings.scgiIntensity, 0.0f, 4.0f);
        p.temporalStability = std::clamp(sceneRenderSettings.scgiTemporalStability, 0.50f, 0.98f);
        p.baseCellSize = std::clamp(sceneRenderSettings.scgiBaseCellSize, 0.08f, 2.0f);
        p.baseHalfExtent = std::clamp(sceneRenderSettings.scgiBaseHalfExtent, 2.0f, 64.0f);
        p.integrateScale = std::clamp(sceneRenderSettings.scgiIntegrateScale, 0.25f, 1.0f);
        p.bounceCount = std::clamp(sceneRenderSettings.scgiBounceCount, 0, 4);
        p.activeCascades = std::clamp(sceneRenderSettings.scgiActiveCascades, 2u, kSCGINumCascades);
        p.raysPerPatch = std::clamp(sceneRenderSettings.scgiRaysPerPatch, 1u, 16u);
        p.warmUpMultiplier = std::clamp(sceneRenderSettings.scgiWarmUpMultiplier, 1u, 4u);
        p.defragBudget = 4096u;
        p.evictionFrames = 180u;
        p.traceBackend = std::clamp(sceneRenderSettings.scgiTraceBackend, 0, 2);
        p.enableRIS = sceneRenderSettings.scgiEnableRIS;
        p.enableEmissiveMIS = sceneRenderSettings.scgiEnableEmissiveMIS;
        p.bouncePatchAlloc = sceneRenderSettings.scgiBouncePatchAlloc;
        p.spatialFilter = sceneRenderSettings.scgiSpatialFilter;
        p.patchWarping = sceneRenderSettings.scgiPatchWarping;
        p.resolveHalfRes = sceneRenderSettings.scgiResolveHalfRes;
        return p;
    }

    void SceneRenderer::EnsureSCGIResources()
    {
        if (!m_SCGISystem)
        {
            m_SCGISystem = CreateRef<SCGISystem>();
            m_SCGISystem->Initialize();
        }
    }

    void SceneRenderer::ShutdownSCGIResources()
    {
        m_SCGISystem.reset();
    }

    void SceneRenderer::RunSCGIDebugView(
        nri::CommandBuffer *cmd,
        ICamera *camera,
        const glm::mat4 &projection,
        CameraRenderTarget *target,
        const Ref<Texture> &outTexture,
        uint32_t frameSlot)
    {
        if (!cmd || !camera || !outTexture || !outTexture->GetHandle()
            || !m_SCGISystem || !target || !target->depthPrepassRT)
        {
            return;
        }
        const Ref<Texture> depthTex = target->depthPrepassRT->GetDepthAttachment();
        const Ref<Texture> normalTex = target->depthPrepassRT->GetColorAttachment(0);
        if (!depthTex || !normalTex)
            return;
        m_SCGISystem->DispatchDebugView(
            cmd,
            target->scgiViewState.get(),
            depthTex,
            normalTex,
            outTexture,
            camera,
            projection,
            m_SceneGPUData.renderMode,
            frameSlot,
            BuildSCGIRuntimeParams());
    }
}
