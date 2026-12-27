// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"
#include "bindless_system.hpp"
#include "ignite/core/device/device_manager.hpp"
#include "ignite/core/logger.hpp"
#include "ignite/graphics/texture.hpp"
#include "ignite/graphics/renderer.hpp"

namespace ignite
{
    nri::Device* BindlessSystem::s_Device = nullptr;
    nri::DescriptorPool* BindlessSystem::s_DescriptorPool = nullptr;
    nri::DescriptorSet* BindlessSystem::s_DescriptorSet = nullptr;
    nri::PipelineLayout* BindlessSystem::s_PipelineLayout = nullptr;
    nri::DescriptorRangeDesc BindlessSystem::s_BindlessRange = {};
    nri::DescriptorSetDesc BindlessSystem::s_BindlessSetDesc = {};

    std::vector<uint32_t> BindlessSystem::s_FreeIndices;
    std::vector<BindlessSystem::PendingWrite> BindlessSystem::s_PendingWrites;
    std::vector<BindlessSystem::DeferredFree> BindlessSystem::s_DeferredFrees;
    uint32_t BindlessSystem::s_CurrentFrame = 0;
    uint32_t BindlessSystem::s_NextIndex = 1; // 0 is reserved for fallback/white texture
    uint32_t BindlessSystem::s_Capacity = 16384u;
    bool BindlessSystem::s_UseMutable = true;
    bool BindlessSystem::s_AllowUpdateAfterSet = true;
    bool BindlessSystem::s_PartiallyBound = true;
    std::mutex BindlessSystem::s_Mutex;
    bool BindlessSystem::s_Initialized = false;
    bool BindlessSystem::s_FallbackBound = false;

    void BindlessSystem::Initialize(nri::Device* device)
    {
        std::lock_guard<std::mutex> lock(s_Mutex);
        if (s_Initialized) return;

        s_Device = device;
        s_FallbackBound = false;

        if (!s_Device)
        {
            auto *dm = DeviceManager::GetInstance();
            if (dm) s_Device = dm->GetDevice();
        }

        if (s_Device)
        {
            auto *dm = DeviceManager::GetInstance();
            const auto &nri = dm->GetCoreInterface();
            const nri::DeviceDesc &devDesc = nri.GetDeviceDesc(*s_Device);

            s_UseMutable = devDesc.features.mutableDescriptorType;
            s_AllowUpdateAfterSet = (dm ? dm->IsUpdateAfterBindSupported() : true)
                && (devDesc.tiers.bindless >= 1
                    || (devDesc.descriptorSet.updateAfterSet.textureMaxNum > 0 && devDesc.shaderStage.updateAfterSet.descriptorTextureMaxNum > 0));
            s_PartiallyBound = (dm && dm->GetGraphicsAPI() == nri::GraphicsAPI::D3D12) || (devDesc.tiers.resourceBinding >= 2);

            uint32_t maxTextures = 16384u;
            auto clampLimit = [&maxTextures](uint32_t limit)
            {
                if (limit > 0)
                    maxTextures = std::min(maxTextures, limit);
            };
            if (s_AllowUpdateAfterSet)
            {
                clampLimit(devDesc.descriptorSet.updateAfterSet.textureMaxNum);
                clampLimit(devDesc.shaderStage.updateAfterSet.descriptorTextureMaxNum);
                clampLimit(devDesc.shaderStage.updateAfterSet.resourceMaxNum);
            }
            else
            {
                clampLimit(devDesc.descriptorSet.textureMaxNum);
                clampLimit(devDesc.shaderStage.descriptorTextureMaxNum);
                clampLimit(devDesc.shaderStage.resourceMaxNum);
            }
            if (maxTextures > 64u && maxTextures < 16384u)
            {
                maxTextures -= 32u;
            }
            s_Capacity = std::clamp(maxTextures, 1u, 16384u);

            // 1. Create global descriptor pool (bindless set is allocated first at heap offset 0)
            // Keep samplerMaxNum <= 2048 for D3D12 shader-visible sampler heap compatibility.
            nri::DescriptorPoolDesc poolDesc = {};
            poolDesc.descriptorSetMaxNum = 8192;
            poolDesc.mutableMaxNum = s_UseMutable ? s_Capacity : 0u;
            poolDesc.samplerMaxNum = 2048;
            poolDesc.constantBufferMaxNum = 16384;
            poolDesc.textureMaxNum = s_UseMutable ? 16384u : (16384u + s_Capacity);
            poolDesc.storageTextureMaxNum = 2048;
            poolDesc.bufferMaxNum = 2048;
            poolDesc.storageBufferMaxNum = 2048;
            poolDesc.structuredBufferMaxNum = 4096;
            poolDesc.storageStructuredBufferMaxNum = 2048;
            poolDesc.accelerationStructureMaxNum = (devDesc.tiers.rayTracing >= 1) ? 64u : 0u;
            poolDesc.flags = s_AllowUpdateAfterSet ? nri::DescriptorPoolBits::ALLOW_UPDATE_AFTER_SET : nri::DescriptorPoolBits::NONE;

            nri::Result res = nri.CreateDescriptorPool(*s_Device, poolDesc, s_DescriptorPool);
            LOG_ASSERT(res == nri::Result::SUCCESS && s_DescriptorPool, "[BindlessSystem] Failed to create descriptor pool");

            // 2. Create pipeline layout describing the bindless array at space 2 (matches -fvk-bind-resource-heap 0 2)
            nri::StageBits effectiveShaderStages = nri::StageBits::VERTEX_SHADER
                                                  | nri::StageBits::TESSELLATION_SHADERS
                                                  | nri::StageBits::GEOMETRY_SHADER
                                                  | nri::StageBits::FRAGMENT_SHADER
                                                  | nri::StageBits::COMPUTE_SHADER;
            if (dm && dm->IsRayTracingPipelineSupported())
            {
                effectiveShaderStages |= nri::StageBits::RAY_TRACING_SHADERS;
            }

            s_BindlessRange = {};
            s_BindlessRange.baseRegisterIndex = 0;
            s_BindlessRange.descriptorNum = s_Capacity;
            s_BindlessRange.descriptorType = s_UseMutable ? nri::DescriptorType::MUTABLE : nri::DescriptorType::TEXTURE;
            s_BindlessRange.shaderStages = effectiveShaderStages;
            s_BindlessRange.flags = nri::DescriptorRangeBits::ARRAY;
            if (s_PartiallyBound)
                s_BindlessRange.flags |= nri::DescriptorRangeBits::PARTIALLY_BOUND;
            if (s_AllowUpdateAfterSet)
                s_BindlessRange.flags |= nri::DescriptorRangeBits::ALLOW_UPDATE_AFTER_SET;

            s_BindlessSetDesc = {};
            s_BindlessSetDesc.registerSpace = 2;
            s_BindlessSetDesc.ranges = &s_BindlessRange;
            s_BindlessSetDesc.rangeNum = 1;

            nri::PipelineLayoutDesc layoutDesc = {};
            layoutDesc.descriptorSets = &s_BindlessSetDesc;
            layoutDesc.descriptorSetNum = 1;
            layoutDesc.shaderStages = effectiveShaderStages;
            layoutDesc.flags = nri::PipelineLayoutBits::RESOURCE_HEAP_DIRECTLY_INDEXED;

            res = nri.CreatePipelineLayout(*s_Device, layoutDesc, s_PipelineLayout);
            LOG_ASSERT(res == nri::Result::SUCCESS && s_PipelineLayout, "[BindlessSystem] Failed to create pipeline layout");

            // 3. Allocate descriptor set from the pool (at heap offset 0 for D3D12 ResourceDescriptorHeap)
            if (s_DescriptorPool && s_PipelineLayout)
            {
                res = nri.AllocateDescriptorSets(*s_DescriptorPool, *s_PipelineLayout, 0, &s_DescriptorSet, 1, 0);
                LOG_ASSERT(res == nri::Result::SUCCESS && s_DescriptorSet, "[BindlessSystem] Failed to allocate descriptor set");
            }
        }

        s_Initialized = true;
        LOG_INFO("[BindlessSystem] Initialized bindless descriptor heap (capacity={}, mutable={}, updateAfterSet={}, partiallyBound={})",
            s_Capacity, s_UseMutable, s_AllowUpdateAfterSet, s_PartiallyBound);
    }

    void BindlessSystem::Shutdown()
    {
        std::lock_guard<std::mutex> lock(s_Mutex);
        if (!s_Initialized) return;

        if (s_Device)
        {
            auto *dm = DeviceManager::GetInstance();
            if (dm)
            {
                const auto &nri = dm->GetCoreInterface();
                if (s_PipelineLayout)
                {
                    nri.DestroyPipelineLayout(s_PipelineLayout);
                    s_PipelineLayout = nullptr;
                }
                if (s_DescriptorPool)
                {
                    nri.DestroyDescriptorPool(s_DescriptorPool);
                    s_DescriptorPool = nullptr;
                }
            }
        }

        s_DescriptorSet = nullptr;
        s_FreeIndices.clear();
        s_PendingWrites.clear();
        s_DeferredFrees.clear();
        s_CurrentFrame = 0;
        s_NextIndex = 1;
        s_Capacity = 16384u;
        s_UseMutable = true;
        s_AllowUpdateAfterSet = true;
        s_PartiallyBound = true;
        s_Device = nullptr;
        s_FallbackBound = false;
        s_Initialized = false;
        LOG_INFO("[BindlessSystem] Shutdown completed");
    }

    uint32_t BindlessSystem::RegisterTexture(nri::Descriptor* textureDescriptor)
    {
        if (!textureDescriptor) return 0;

        std::lock_guard<std::mutex> lock(s_Mutex);
        if (!s_Initialized) return 0;

        uint32_t index = 0;
        if (!s_FreeIndices.empty())
        {
            index = s_FreeIndices.back();
            s_FreeIndices.pop_back();
        }
        else
        {
            if (s_NextIndex >= s_Capacity)
            {
                LOG_ERROR("[BindlessSystem] Bindless descriptor heap exhausted (capacity {})", s_Capacity);
                return 0;
            }
            index = s_NextIndex++;
        }

        s_PendingWrites.push_back({ index, textureDescriptor });
        return index;
    }

    void BindlessSystem::UpdateTexture(uint32_t index, nri::Descriptor* textureDescriptor)
    {
        if (index == 0 || index == 0xFFFFFFFF || !textureDescriptor) return;

        std::lock_guard<std::mutex> lock(s_Mutex);
        if (!s_Initialized) return;

        std::erase_if(s_PendingWrites, [index](const PendingWrite &write)
        {
            return write.index == index;
        });
        s_PendingWrites.push_back({ index, textureDescriptor });
    }

    void BindlessSystem::UnregisterTexture(uint32_t index)
    {
        if (index == 0 || index == 0xFFFFFFFF) return;

        std::lock_guard<std::mutex> lock(s_Mutex);
        if (!s_Initialized) return;

        // Drop any un-flushed write for this slot before the caller destroys the Texture/Descriptor
        std::erase_if(s_PendingWrites, [index](const PendingWrite &write)
        {
            return write.index == index;
        });

        s_PendingWrites.push_back({ index, nullptr });
        s_DeferredFrees.push_back({ index, s_CurrentFrame });
    }

    bool BindlessSystem::HasPendingWrites()
    {
        std::lock_guard<std::mutex> lock(s_Mutex);
        if (!s_Initialized) return false;

        if (!s_FallbackBound && Renderer::GetWhiteTexture() && Renderer::GetWhiteTexture()->GetShaderResourceView())
        {
            return true;
        }

        return !s_PendingWrites.empty() || !s_DeferredFrees.empty();
    }

    void BindlessSystem::FlushPendingWrites()
    {
        std::lock_guard<std::mutex> lock(s_Mutex);
        if (!s_Initialized) return;

        s_CurrentFrame++;

        auto *dm = DeviceManager::GetInstance();
        if (s_Device && s_DescriptorSet && dm)
        {
            const auto &nri = dm->GetCoreInterface();
            nri::Descriptor* fallbackDesc = (Renderer::GetWhiteTexture() && Renderer::GetWhiteTexture()->GetShaderResourceView())
                ? Renderer::GetWhiteTexture()->GetShaderResourceView()
                : nullptr;

            if (!s_FallbackBound && fallbackDesc)
            {
                nri::UpdateDescriptorRangeDesc updateDesc = {};
                updateDesc.descriptorSet = s_DescriptorSet;
                updateDesc.rangeIndex = 0;
                updateDesc.baseDescriptor = 0;
                updateDesc.descriptorNum = 1;
                updateDesc.descriptors = &fallbackDesc;
                nri.UpdateDescriptorRanges(&updateDesc, 1);
                s_FallbackBound = true;
            }

            for (const auto &write : s_PendingWrites)
            {
                nri::Descriptor* desc = write.descriptor ? write.descriptor : fallbackDesc;
                if (desc)
                {
                    nri::UpdateDescriptorRangeDesc updateDesc = {};
                    updateDesc.descriptorSet = s_DescriptorSet;
                    updateDesc.rangeIndex = 0;
                    updateDesc.baseDescriptor = write.index;
                    updateDesc.descriptorNum = 1;
                    updateDesc.descriptors = &desc;
                    nri.UpdateDescriptorRanges(&updateDesc, 1);
                }
            }
        }

        s_PendingWrites.clear();

        auto it = s_DeferredFrees.begin();
        while (it != s_DeferredFrees.end())
        {
            if (it->frame + 4 < s_CurrentFrame)
            {
                s_FreeIndices.push_back(it->index);
                it = s_DeferredFrees.erase(it);
            }
            else
            {
                ++it;
            }
        }
    }

    nri::DescriptorPool* BindlessSystem::GetDescriptorPool()
    {
        return s_DescriptorPool;
    }

    nri::DescriptorSet* BindlessSystem::GetDescriptorSet()
    {
        return s_DescriptorSet;
    }

    nri::PipelineLayout* BindlessSystem::GetPipelineLayout()
    {
        return s_PipelineLayout;
    }

    const nri::DescriptorSetDesc& BindlessSystem::GetDescriptorSetDesc()
    {
        return s_BindlessSetDesc;
    }

    BindingLayoutDesc BindlessSystem::GetBindingLayout()
    {
        BindingLayoutDesc layout;
        layout.SetRegisterSpace(2)
            .SetVisibility(nri::StageBits::ALL)
            .AddItem({
                0,
                s_Capacity,
                s_UseMutable ? nri::DescriptorType::MUTABLE : nri::DescriptorType::TEXTURE,
                false,
                s_BindlessRange.flags
            });
        layout.isBindless = true;
        return layout;
    }
}
