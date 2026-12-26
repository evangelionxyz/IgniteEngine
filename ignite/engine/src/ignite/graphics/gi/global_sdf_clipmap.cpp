// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"

#include "global_sdf_clipmap.hpp"
#include "gpu_scene_buffer.hpp"
#include "ignite/core/device/device_manager.hpp"
#include "ignite/core/profiler/profiler.hpp"
#include "ignite/graphics/binding_cache.hpp"
#include "ignite/graphics/bindless_system.hpp"
#include "ignite/graphics/gpu_upload_sync.hpp"
#include "ignite/graphics/shader.hpp"
#include "ignite/graphics/texture.hpp"

#include <algorithm>
#include <cmath>

namespace ignite
{
    void GlobalSDFClipmap::ComputeScrollDirtyRegions(
        const glm::ivec3 &prevOriginVoxel,
        const glm::ivec3 &currOriginVoxel,
        int32_t dim,
        std::vector<VoxelBox> &outBoxes)
    {
        outBoxes.clear();
        if (dim <= 0)
            return;

        const glm::ivec3 delta = currOriginVoxel - prevOriginVoxel;
        if (delta.x == 0 && delta.y == 0 && delta.z == 0)
            return;

        const int32_t halfDim = dim / 2;
        if (std::abs(delta.x) >= halfDim || std::abs(delta.y) >= halfDim || std::abs(delta.z) >= halfDim)
        {
            outBoxes.push_back(VoxelBox{ currOriginVoxel, glm::ivec3(dim) });
            return;
        }

        // Emit up to 3 non-overlapping axis slabs covering the newly exposed region
        // Remaining span shrunk along each processed axis so corners are never dispatched twice.
        glm::ivec3 remMin = currOriginVoxel;
        glm::ivec3 remMax = currOriginVoxel + glm::ivec3(dim);

        if (delta.x > 0)
        {
            const int32_t x0 = remMax.x - delta.x;
            outBoxes.push_back({ { x0, remMin.y, remMin.z }, { delta.x, remMax.y - remMin.y, remMax.z - remMin.z } });
            remMax.x = x0;
        }
        else if (delta.x < 0)
        {
            const int32_t w = -delta.x;
            outBoxes.push_back({ { remMin.x, remMin.y, remMin.z }, { w, remMax.y - remMin.y, remMax.z - remMin.z } });
            remMin.x += w;
        }

        if (delta.y > 0)
        {
            const int32_t y0 = remMax.y - delta.y;
            outBoxes.push_back({ { remMin.x, y0, remMin.z }, { remMax.x - remMin.x, delta.y, remMax.z - remMin.z } });
            remMax.y = y0;
        }
        else if (delta.y < 0)
        {
            const int32_t h = -delta.y;
            outBoxes.push_back({ { remMin.x, remMin.y, remMin.z }, { remMax.x - remMin.x, h, remMax.z - remMin.z } });
            remMin.y += h;
        }

        if (delta.z > 0)
        {
            const int32_t z0 = remMax.z - delta.z;
            outBoxes.push_back({ { remMin.x, remMin.y, z0 }, { remMax.x - remMin.x, remMax.y - remMin.y, delta.z } });
        }
        else if (delta.z < 0)
        {
            const int32_t d = -delta.z;
            outBoxes.push_back({ { remMin.x, remMin.y, remMin.z }, { remMax.x - remMin.x, remMax.y - remMin.y, d } });
        }
    }

    GlobalSDFClipmap::GlobalSDFClipmap(uint32_t activeCascadeCount)
        : m_ActiveCascadeCount(std::clamp(activeCascadeCount, 2u, kSCGIMaxCascades))
    {
        m_UpdateLayout.SetRegisterSpace(0)
            .SetVisibility(nri::StageBits::COMPUTE_SHADER)
            .AddItem(BindingLayoutItem::VolatileConstantBuffer(0))
            .AddItem(BindingLayoutItem::StructuredBufferSRV(0))
            .AddItem(BindingLayoutItem::StructuredBufferSRV(1))
            .AddItem(BindingLayoutItem::StructuredBufferSRV(2))
            .AddItem(BindingLayoutItem::TextureUAV(0))
            .AddItem(BindingLayoutItem::Sampler(0));

        for (size_t i = 0; i < m_UpdateCBs.size(); ++i)
        {
            m_UpdateCBs[i] = ConstantBuffer::Create(sizeof(UpdateCB), true, 1, "[SCGI GlobalSDF UpdateCB]");
        }

        m_UpdateShader = Shader::Create("resources/shaders/gi_sc_global_sdf_update.compute.hlsl", UMBRA_SHADER_TYPE_COMPUTE, false);
        CreateTextures();
    }

    float GlobalSDFClipmap::GetCascadeExtent(uint32_t idx) const
    {
        if (m_ActiveCascadeCount == 2u && idx == 1u)
            return 64.0f;
        return (idx < kSCGIMaxCascades) ? kCascadeExtents[idx] : kCascadeExtents.back();
    }

    void GlobalSDFClipmap::SetActiveCascadeCount(uint32_t count)
    {
        const uint32_t clamped = std::clamp(count, 2u, kSCGIMaxCascades);
        if (clamped == m_ActiveCascadeCount)
            return;

        m_ActiveCascadeCount = clamped;
        m_CascadeValid.fill(false);
        for (uint32_t c = 0; c < m_ActiveCascadeCount; ++c)
        {
            EnsureCascadeTexture(c);
        }
        if (BindlessSystem::HasPendingWrites())
        {
            BindlessSystem::FlushPendingWrites();
        }
    }

    GlobalSDFClipmap::~GlobalSDFClipmap()
    {
        Shutdown();
    }

    void GlobalSDFClipmap::EnsureCascadeTexture(uint32_t c)
    {
        if (c >= kSCGIMaxCascades || m_Cascades[c])
            return;

        auto *dm = DeviceManager::GetInstance();
        if (!dm || !dm->GetDevice())
            return;

        const nri::Format sdfFormat = dm->IsStorageImageExtendedFormatsSupported()
            ? nri::Format::R8_SNORM
            : nri::Format::R16_SFLOAT;

        TextureCreateInfo info{};
        info.width = kSCGICascadeDim;
        info.height = kSCGICascadeDim;
        info.depth = kSCGICascadeDim;
        info.mipLevels = 1;
        info.arraySize = 1;
        info.sampleCount = 1;
        info.dimension = nri::TextureType::TEXTURE_3D;
        info.format = sdfFormat;
        info.isRenderTarget = false;
        info.isUAV = true;
        info.bindless = true;
        info.forceBindless = true;
        info.samplerLinearFiltering = true;
        info.samplerAddressU = nri::AddressMode::REPEAT;
        info.samplerAddressV = nri::AddressMode::REPEAT;
        info.samplerAddressW = nri::AddressMode::REPEAT;
        info.initialLayout = nri::Layout::SHADER_RESOURCE;
        info.initialAccess = nri::AccessBits::SHADER_RESOURCE;
        info.initialStages = nri::StageBits::COMPUTE_SHADER;
        m_Cascades[c] = Texture::Create(info, "[SCGI GlobalSDF Cascade " + std::to_string(c) + "]");
        m_CascadeValid[c] = false;
    }

    void GlobalSDFClipmap::CreateTextures()
    {
        auto *dm = DeviceManager::GetInstance();
        if (!dm || !dm->GetDevice())
            return;

        for (uint32_t c = 0; c < m_ActiveCascadeCount; ++c)
        {
            EnsureCascadeTexture(c);
        }

        if (!m_LinearClampSampler)
        {
            nri::SamplerDesc sd{};
            sd.filters = { nri::Filter::LINEAR, nri::Filter::LINEAR, nri::Filter::LINEAR };
            sd.addressModes = { nri::AddressMode::CLAMP_TO_EDGE, nri::AddressMode::CLAMP_TO_EDGE, nri::AddressMode::CLAMP_TO_EDGE };
            sd.mipMax = 1.0f;
            dm->GetCoreInterface().CreateSampler(*dm->GetDevice(), sd, m_LinearClampSampler);
        }

        if (BindlessSystem::HasPendingWrites())
        {
            BindlessSystem::FlushPendingWrites();
        }

        m_Initialized = (m_Cascades[0] != nullptr);
    }

    void GlobalSDFClipmap::Shutdown()
    {
        auto *dm = DeviceManager::GetInstance();
        if (dm && dm->GetDevice())
        {
            GPUUploadSync::DeviceWaitIdle(dm->GetDevice());
            const auto &nri = dm->GetCoreInterface();
            if (m_UpdatePipeline)
            {
                nri.DestroyPipeline(m_UpdatePipeline);
                m_UpdatePipeline = nullptr;
            }
            if (m_UpdatePipelineLayout)
            {
                BindingSet::OnPipelineLayoutDestroyed(m_UpdatePipelineLayout);
                nri.DestroyPipelineLayout(m_UpdatePipelineLayout);
                m_UpdatePipelineLayout = nullptr;
            }
            if (m_LinearClampSampler)
            {
                nri.DestroyDescriptor(m_LinearClampSampler);
                m_LinearClampSampler = nullptr;
            }
        }

        for (auto &c : m_Cascades)
            c.reset();
        m_CascadeValid.fill(false);
        m_Initialized = false;
    }

    void GlobalSDFClipmap::Reset()
    {
        m_CascadeValid.fill(false);
    }

    void GlobalSDFClipmap::EnsurePipeline()
    {
        if (m_UpdatePipeline)
            return;

        auto *dm = DeviceManager::GetInstance();
        if (!dm || !dm->GetDevice())
            return;

        const auto &nri = dm->GetCoreInterface();
        nri::Device *device = dm->GetDevice();

        if (!m_UpdatePipelineLayout)
        {
            const BindingLayoutDesc bindlessLayout = BindlessSystem::GetBindingLayout();
            m_UpdatePipelineLayout = BindingLayoutDesc::CreatePipelineLayout(
                { m_UpdateLayout, bindlessLayout }, nri::StageBits::ALL, device);
        }

        if (!m_UpdatePipeline && m_UpdateShader && m_UpdateShader->IsValid())
        {
            nri::ComputePipelineDesc desc{};
            desc.pipelineLayout = m_UpdatePipelineLayout;
            desc.shader = m_UpdateShader->GetShaderDesc();
            nri.CreateComputePipeline(*device, desc, m_UpdatePipeline);
        }
    }

    void GlobalSDFClipmap::UpdateParams(const GPUSceneBuffer &gpuScene)
    {
        m_ParamsGPU.cascadeTexIndices = glm::ivec4(-1, -1, -1, -1);
        for (uint32_t c = 0; c < m_ActiveCascadeCount; ++c)
        {
            const float extent = GetCascadeExtent(c);
            const float voxelSize = extent / static_cast<float>(kSCGICascadeDim);
            const float maxDist = 8.0f * voxelSize;
            const glm::vec3 originWorld = glm::vec3(m_OriginVoxels[c]) * voxelSize;
            m_ParamsGPU.cascadeOriginAndVoxelSize[c] = glm::vec4(originWorld, voxelSize);
            m_ParamsGPU.cascadeExtentAndMaxDist[c] = glm::vec4(extent, maxDist, 1.0f / extent, static_cast<float>(kSCGICascadeDim));
            if (m_Cascades[c])
                m_ParamsGPU.cascadeTexIndices[static_cast<int>(c)] = static_cast<int32_t>(m_Cascades[c]->GetBindlessIndex());
        }
        for (uint32_t c = m_ActiveCascadeCount; c < kSCGIMaxCascades; ++c)
        {
            m_ParamsGPU.cascadeOriginAndVoxelSize[c] = glm::vec4(0.0f);
            m_ParamsGPU.cascadeExtentAndMaxDist[c] = glm::vec4(0.0f);
        }
        m_ParamsGPU.spatialGridOriginAndExtent = glm::vec4(gpuScene.GetGridOrigin(), kSCGISpatialWorldExtent);
        m_ParamsGPU.spatialCellSizeAndActiveCascades = glm::vec4(gpuScene.GetGridCellSize(), static_cast<float>(m_ActiveCascadeCount));
    }

    void GlobalSDFClipmap::Update(
        nri::CommandBuffer *cmd,
        const GPUSceneBuffer &gpuScene,
        const glm::vec3 &cameraPos,
        uint32_t frameSlot)
    {
        IGN_PROFILE_FUNCTION();

        if (!cmd || !m_Initialized || !gpuScene.HasGPUBuffers(frameSlot))
            return;

        EnsurePipeline();
        if (!m_UpdatePipeline || !m_UpdatePipelineLayout)
            return;

        const auto &nri = DeviceManager::GetInstance()->GetCoreInterface();
        nri.CmdSetPipelineLayout(*cmd, nri::BindPoint::COMPUTE, *m_UpdatePipelineLayout);
        nri.CmdSetPipeline(*cmd, *m_UpdatePipeline);

        if (nri::DescriptorSet *bindlessSet = BindlessSystem::GetDescriptorSet())
        {
            nri::SetDescriptorSetDesc set1Desc = { 1, bindlessSet, nri::BindPoint::COMPUTE };
            nri.CmdSetDescriptorSet(*cmd, set1Desc);
        }

        const auto &dirtyAABBs = gpuScene.GetDirtyWorldAABBs();
        uint32_t cbCursor = 0u;

        // First compute snapped origins for all cascades so params are coherent across cascades
        std::array<std::vector<VoxelBox>, kSCGIMaxCascades> cascadeBoxes;
        for (uint32_t c = 0; c < m_ActiveCascadeCount; ++c)
        {
            EnsureCascadeTexture(c);
            const float extent = GetCascadeExtent(c);
            const float voxelSize = extent / static_cast<float>(kSCGICascadeDim);
            const glm::ivec3 newOrigin = glm::ivec3(glm::floor((cameraPos - glm::vec3(extent * 0.5f)) / voxelSize));

            if (!m_CascadeValid[c])
            {
                m_OriginVoxels[c] = newOrigin;
                m_CascadeValid[c] = true;
                cascadeBoxes[c].push_back(VoxelBox{ newOrigin, glm::ivec3(static_cast<int32_t>(kSCGICascadeDim)) });
            }
            else
            {
                ComputeScrollDirtyRegions(m_OriginVoxels[c], newOrigin, static_cast<int32_t>(kSCGICascadeDim), cascadeBoxes[c]);
                m_OriginVoxels[c] = newOrigin;

                // Append movable dirty world AABBs snapped into this cascade's bounds
                const glm::ivec3 casMin = m_OriginVoxels[c];
                const glm::ivec3 casMax = m_OriginVoxels[c] + glm::ivec3(static_cast<int32_t>(kSCGICascadeDim));
                const float maxDist = 8.0f * voxelSize;
                for (const AABB &aabb : dirtyAABBs)
                {
                    if (cascadeBoxes[c].size() >= kMaxDirtyBoxesPerCascadePerFrame)
                        break;
                    const glm::ivec3 bMin = glm::max(casMin, glm::ivec3(glm::floor((aabb.min - maxDist) / voxelSize)));
                    const glm::ivec3 bMax = glm::min(casMax, glm::ivec3(glm::ceil((aabb.max + maxDist) / voxelSize)));
                    const glm::ivec3 size = bMax - bMin;
                    if (size.x > 0 && size.y > 0 && size.z > 0)
                    {
                        cascadeBoxes[c].push_back(VoxelBox{ bMin, size });
                    }
                }
            }
        }

        UpdateParams(gpuScene);

        for (uint32_t c = 0; c < m_ActiveCascadeCount; ++c)
        {
            const Ref<Texture> &tex = m_Cascades[c];
            if (!tex || !tex->GetHandle() || cascadeBoxes[c].empty())
                continue;

            // Transition cascade into UAV
            {
                nri::TextureBarrierDesc b{};
                b.texture = tex->GetHandle();
                b.before = (tex->GetCurrentLayout() == nri::Layout::UNDEFINED)
                    ? nri::AccessLayoutStage{ nri::AccessBits::NONE, nri::Layout::UNDEFINED, nri::StageBits::NONE }
                    : nri::AccessLayoutStage{ tex->GetCurrentAccess(), tex->GetCurrentLayout(), tex->GetCurrentStages() };
                b.after = { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::Layout::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER };
                b.mipNum = 1;
                b.layerNum = nri::REMAINING;
                b.planes = nri::PlaneBits::ALL;
                nri::BarrierDesc bd{};
                bd.textures = &b;
                bd.textureNum = 1;
                nri.CmdBarrier(*cmd, bd);
            }

            for (const VoxelBox &vb : cascadeBoxes[c])
            {
                if (cbCursor >= m_UpdateCBs.size())
                    break;
                UpdateCB cb{};
                cb.sdf = m_ParamsGPU;
                cb.terrain = gpuScene.GetTerrainDesc();
                cb.boxMinVoxel = vb.minVoxel;
                cb.cascadeIndex = c;
                cb.boxSizeVoxel = glm::uvec3(vb.sizeVoxel);
                m_UpdateCBs[cbCursor]->SetData(&cb, sizeof(cb));

                BindingSetDesc bsDesc;
                bsDesc.AddItem(BindingSetItem::ConstantBuffer(0, m_UpdateCBs[cbCursor]->GetDescriptor()));
                bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(0, gpuScene.GetInstanceSRV(frameSlot)));
                bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(1, gpuScene.GetSpatialCellSRV(frameSlot)));
                bsDesc.AddItem(BindingSetItem::StructuredBufferSRV(2, gpuScene.GetCellIndexSRV(frameSlot)));
                bsDesc.AddItem(BindingSetItem::TextureUAV(0, tex->GetStorageView(0)));
                bsDesc.AddItem(BindingSetItem::Sampler(0, m_LinearClampSampler));
                Ref<BindingSet> bs = BindingCache::GetOrCreateBindingSet(bsDesc, m_UpdatePipelineLayout, 0, "SCGI GlobalSDF Update");
                if (bs && bs->GetHandle())
                {
                    nri::SetDescriptorSetDesc set0Desc = { 0, bs->GetHandle(), nri::BindPoint::COMPUTE };
                    nri.CmdSetDescriptorSet(*cmd, set0Desc);
                    nri.CmdDispatch(*cmd, {
                        (cb.boxSizeVoxel.x + 3u) / 4u,
                        (cb.boxSizeVoxel.y + 3u) / 4u,
                        (cb.boxSizeVoxel.z + 3u) / 4u
                    });
                }
                ++cbCursor;
            }

            // Transition cascade back to SHADER_RESOURCE (COMPUTE_SHADER only so async compute queue barriers remain valid)
            {
                nri::TextureBarrierDesc b{};
                b.texture = tex->GetHandle();
                b.before = { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::Layout::SHADER_RESOURCE_STORAGE, nri::StageBits::COMPUTE_SHADER };
                b.after = { nri::AccessBits::SHADER_RESOURCE, nri::Layout::SHADER_RESOURCE, nri::StageBits::COMPUTE_SHADER };
                b.mipNum = 1;
                b.layerNum = nri::REMAINING;
                b.planes = nri::PlaneBits::ALL;
                nri::BarrierDesc bd{};
                bd.textures = &b;
                bd.textureNum = 1;
                nri.CmdBarrier(*cmd, bd);
                tex->SetCurrentState(b.after.layout, b.after.access, b.after.stages);
            }
        }
    }
}
