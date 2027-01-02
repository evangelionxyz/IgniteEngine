// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"

#include "material.hpp"
#include "ignite/asset/asset_manager.hpp"
#include "ignite/project/project.hpp"
#include "ignite/core/application.hpp"
#include "ignite/graphics/renderer.hpp"
#include "ignite/graphics/renderer/iscene_renderer.hpp"
#include "ignite/graphics/objects/shadow_map.hpp"
#include "ignite/graphics/texture.hpp"
#include "ignite/graphics/gpu_upload_sync.hpp"
#include "ignite/serializer/serializer.hpp"

#include <stb_image.h>

namespace ignite
{
    std::atomic<uint64_t> Material::s_GlobalBindingGeneration{ 0 };

    void Material::InvalidateAllBindingSets()
    {
        s_GlobalBindingGeneration.fetch_add(1, std::memory_order_relaxed);
    }

    Material::Material()
    {
    }

    void Material::CollectDependencies(std::vector<AssetHandle> &outDeps) const
    {
        auto addIfValid = [&outDeps](AssetHandle h)
        {
            if (h != AssetHandle(0))
                outDeps.push_back(h);
        };
        addIfValid(baseColorTextureHandle);
        addIfValid(emissiveTextureHandle);
        addIfValid(metallicTextureHandle);
        addIfValid(roughnessTextureHandle);
        addIfValid(normalTextureHandle);
        addIfValid(occlusionTextureHandle);
    }

    Material::~Material()
    {
        // Clear binding set first (references other resources)
        m_BindingSet = nullptr;
        m_BindingSets.clear();

        // Clear GPU data buffer
        m_GPUDataBuffer.reset();

        // Clear sampler
        if (sampler)
        {
            if (auto *dm = DeviceManager::GetInstance())
            {
                dm->GetNRI().DestroyDescriptor(sampler);
            }
            sampler = nullptr;
        }
    }

    bool Material::UpdateBindingSet(Ref<Texture> envMap, Ref<Texture> shadowMap)
    {
        const uint64_t globalGen = s_GlobalBindingGeneration.load(std::memory_order_relaxed);
        if (m_CachedGlobalGeneration != globalGen)
        {
            m_BindingSetDirty = true;
            m_BindingSets.clear();
            m_BindingSet = nullptr;
            m_CachedGlobalGeneration = globalGen;
        }

        Texture* envPtr = envMap ? envMap.get() : nullptr;
        Texture* shadowPtr = shadowMap ? shadowMap.get() : nullptr;
        auto key = std::make_pair(envPtr, shadowPtr);

        if (m_BindingSetDirty)
        {
            m_BindingSets.clear();
        }
        else
        {
            auto it = m_BindingSets.find(key);
            if (it != m_BindingSets.end())
            {
                m_BindingSet = it->second;
                return true;
            }
        }

        EnsureGpuResources();
        if (!m_GPUDataBuffer || !m_GPUDataBuffer->GetDescriptor())
        {
            LOG_ERROR("[Material] Cannot create binding set: material constant buffer is unavailable");
            return false;
        }

        BindingSetDesc desc = BindingSetDesc();
        desc.addItem(BindingSetItem::ConstantBuffer(0, m_GPUDataBuffer->GetDescriptor()));

        Ref<Texture> environmentTexture = envMap;
        if (!environmentTexture || !environmentTexture->GetShaderResourceView())
            environmentTexture = Renderer::GetWhiteTexture();

        Ref<Texture> shadowTexture = shadowMap;
        if (!shadowTexture || !shadowTexture->GetShaderResourceView())
            shadowTexture = Renderer::GetWhiteTexture();

        nri::Descriptor *environmentView = environmentTexture ? environmentTexture->GetShaderResourceView() : nullptr;
        nri::Descriptor *shadowView = shadowTexture ? shadowTexture->GetShaderResourceView() : nullptr;
        if (!environmentView || !shadowView)
        {
            LOG_ERROR("[Material] Cannot create binding set: fallback texture SRV is unavailable");
            return false;
        }

        desc.addItem(BindingSetItem::TextureSRV(0, environmentView));
        desc.addItem(BindingSetItem::TextureSRV(1, shadowView));

        // Sampler
        nri::Descriptor *shadowSampler = shadowTexture ? shadowTexture->GetSampler() : nullptr;
        if (!shadowSampler)
            shadowSampler = sampler;
        if (!sampler || !shadowSampler)
        {
            LOG_ERROR("[Material] Cannot create binding set: sampler is unavailable");
            return false;
        }

        desc.addItem(BindingSetItem::Sampler(0, sampler));
        desc.addItem(BindingSetItem::Sampler(1, shadowSampler));

        nri::PipelineLayout *materialPipelineLayout = Renderer::GetPipelineLayout(EBindingLayout::MATERIAL);
        Ref<BindingSet> newBindingSet = BindingSet::Create("Material", materialPipelineLayout, 0, desc);
        LOG_ASSERT(newBindingSet, "Failed to create material binding set");

        // All created
        if (newBindingSet)
        {
            m_BindingSet = newBindingSet;
            m_BindingSets[key] = newBindingSet;
            m_BindingSetDirty = false;

            return true;
        }

        return false;
    }

    void Material::UploadToGpu(nri::CommandBuffer *)
    {
        EnsureGpuResources();
        if (!m_GPUDataBuffer)
            return;
        // Sync blend mode from material type so the shader always has the correct value
        gpuData.blendMode = static_cast<int>(m_Type);

        auto getBindlessIndex = [](AssetHandle handle, uint32_t fallbackIndex) -> uint32_t
        {
            if (handle == AssetHandle(0))
                return fallbackIndex;
            auto tex = AssetManager::GetInstance()->GetAsset<Texture>(handle);
            if (tex && tex->IsReady())
                return tex->GetBindlessIndex();
            return fallbackIndex;
        };

        constexpr uint32_t kUnsetTextureIndex = static_cast<uint32_t>(-1);

        gpuData.baseColorTextureIndex = static_cast<int>(getBindlessIndex(baseColorTextureHandle, kUnsetTextureIndex));
        gpuData.emissiveTextureIndex = static_cast<int>(getBindlessIndex(emissiveTextureHandle, kUnsetTextureIndex));
        gpuData.metallicTextureIndex = static_cast<int>(getBindlessIndex(metallicTextureHandle, kUnsetTextureIndex));
        gpuData.roughnessTextureIndex = static_cast<int>(getBindlessIndex(roughnessTextureHandle, kUnsetTextureIndex));
        // -1 tells the shader there is no normal map (a white fallback would decode to an invalid normal)
        gpuData.normalTextureIndex = static_cast<int>(getBindlessIndex(normalTextureHandle, kUnsetTextureIndex));
        gpuData.occlusionTextureIndex = static_cast<int>(getBindlessIndex(occlusionTextureHandle, kUnsetTextureIndex));

        if (!m_HasUploadedGpuData || std::memcmp(&gpuData, &m_LastUploadedGpuData, sizeof(Material_GPUData)) != 0)
        {
            m_GPUDataBuffer->SetData(&gpuData, sizeof(Material_GPUData));
            m_LastUploadedGpuData = gpuData;
            m_HasUploadedGpuData = true;
        }
    }

    void Material::SetSamplerDesc(const nri::SamplerDesc &desc)
    {
        m_SamplerDesc = desc;
        m_HasSamplerDesc = true;
    }

    bool Material::IsNeedToInvalidate() const
    {
        return m_BindingSetDirty;
    }

    bool Material::Serialize(const std::filesystem::path &filepath)
    {
        Serializer sr(filepath);

        sr.BeginMap();
        {
            sr.BeginMap("Material"); // MATERIAL START
            sr.AddKeyValue("Version", Application::GetVersion());
            sr.AddKeyValue("Name", name);
            sr.AddKeyValue("Type", static_cast<int>(GetType()));
            sr.AddKeyValue("CullMode", static_cast<int>(GetCullMode()));
            sr.AddKeyValue("BaseColorTextureHandle", static_cast<uint64_t>(baseColorTextureHandle));
            sr.AddKeyValue("EmissiveTextureHandle", static_cast<uint64_t>(emissiveTextureHandle));
            sr.AddKeyValue("MetallicTextureHandle", static_cast<uint64_t>(metallicTextureHandle));
            sr.AddKeyValue("RoughnessTextureHandle", static_cast<uint64_t>(roughnessTextureHandle));
            sr.AddKeyValue("NormalTextureHandle", static_cast<uint64_t>(normalTextureHandle));
            sr.AddKeyValue("OcclusionTextureHandle", static_cast<uint64_t>(occlusionTextureHandle));

            sr.BeginMap("GPUData");
            sr.AddKeyValue("BaseColorFactor", gpuData.baseColorFactor);
            sr.AddKeyValue("EmissiveFactor", gpuData.emissiveFactor);
            sr.AddKeyValue("MetallicFactor", gpuData.metallicFactor);
            sr.AddKeyValue("RoughnessFactor", gpuData.roughnessFactor);
            sr.AddKeyValue("OcclusionStrength", gpuData.occlusionStrength);
            sr.AddKeyValue("BaseWeight", gpuData.baseWeight);
            sr.AddKeyValue("SpecularWeight", gpuData.specularWeight);
            sr.AddKeyValue("SpecularIOR", gpuData.specularIOR);
            sr.AddKeyValue("SpecularColor", gpuData.specularColor);
            sr.AddKeyValue("CoatWeight", gpuData.coatWeight);
            sr.AddKeyValue("CoatColor", gpuData.coatColor);
            sr.AddKeyValue("CoatRoughness", gpuData.coatRoughness);
            sr.AddKeyValue("CoatIOR", gpuData.coatIOR);
            sr.AddKeyValue("CoatDarkening", gpuData.coatDarkening);
            sr.AddKeyValue("SpecularAnisotropy", gpuData.specularAnisotropy);
            sr.AddKeyValue("SubsurfaceWeight", gpuData.subsurfaceWeight);
            sr.AddKeyValue("SubsurfaceScale", gpuData.subsurfaceScale);
            sr.AddKeyValue("SubsurfaceColor", gpuData.subsurfaceColor);
            sr.AddKeyValue("SubsurfaceRadius", gpuData.subsurfaceRadius);
            sr.AddKeyValue("TransmissionWeight", gpuData.transmissionWeight);
            sr.AddKeyValue("TransmissionDepth", gpuData.transmissionDepth);
            sr.AddKeyValue("SpecularRotation", gpuData.specularRotation);
            sr.AddKeyValue("TransmissionScatter", gpuData.transmissionScatter);
            sr.AddKeyValue("TransmissionColor", gpuData.transmissionColor);
            sr.AddKeyValue("FuzzWeight", gpuData.fuzzWeight);
            sr.AddKeyValue("FuzzRoughness", gpuData.fuzzRoughness);
            sr.AddKeyValue("FuzzColor", gpuData.fuzzColor);
            sr.AddKeyValue("UseMultiScatter", gpuData.useMultiScatter);
            sr.AddKeyValue("EmissionLuminance", gpuData.emissionLuminance);
            sr.AddKeyValue("AlphaCutoff", gpuData.alphaCutoff);
            sr.AddKeyValue("NormalScale", gpuData.normalScale);
            sr.AddKeyValue("MetallicChannel", gpuData.metallicChannel);
            sr.AddKeyValue("RoughnessChannel", gpuData.roughnessChannel);
            sr.AddKeyValue("TilingFactorX", gpuData.tilingFactor.x);
            sr.AddKeyValue("TilingFactorY", gpuData.tilingFactor.y);
            sr.EndMap();

            sr.EndMap(); // MATERIAL END
        }
        sr.EndMap();

        const bool ok = sr.SerializeBinary(filepath, AssetType::Material, handle, 1, true);
        if (ok)
        {
            SetReadyFlag(true);
            SetDirtyFlag(false);
        }
        return ok;
    }

    Ref<Material> Material::Deserialize(const std::filesystem::path &filepath)
    {
        JsonNode fileNode = Serializer::Deserialize(filepath);
        JsonNode materialNode = fileNode["Material"];
        if (!materialNode)
        {
            return nullptr;
        }

        Ref<Material> material = CreateRef<Material>();
        if (materialNode["Name"]) material->name = materialNode["Name"].as<std::string>();
        if (materialNode["Type"]) material->SetType(static_cast<MaterialType>(materialNode["Type"].as<int>()));
        if (materialNode["CullMode"]) material->SetCullMode(static_cast<nri::CullMode>(materialNode["CullMode"].as<int>()));
        if (materialNode["BaseColorTextureHandle"]) material->baseColorTextureHandle = AssetHandle(materialNode["BaseColorTextureHandle"].as<uint64_t>());
        if (materialNode["EmissiveTextureHandle"]) material->emissiveTextureHandle = AssetHandle(materialNode["EmissiveTextureHandle"].as<uint64_t>());
        if (materialNode["MetallicTextureHandle"]) material->metallicTextureHandle = AssetHandle(materialNode["MetallicTextureHandle"].as<uint64_t>());
        if (materialNode["RoughnessTextureHandle"]) material->roughnessTextureHandle = AssetHandle(materialNode["RoughnessTextureHandle"].as<uint64_t>());
        if (materialNode["MetallicRoughnessTextureHandle"])
        {
            const AssetHandle legacyHandle = AssetHandle(materialNode["MetallicRoughnessTextureHandle"].as<uint64_t>());
            if (material->metallicTextureHandle == AssetHandle(0)) material->metallicTextureHandle = legacyHandle;
            if (material->roughnessTextureHandle == AssetHandle(0)) material->roughnessTextureHandle = legacyHandle;
        }
        if (materialNode["NormalTextureHandle"]) material->normalTextureHandle = AssetHandle(materialNode["NormalTextureHandle"].as<uint64_t>());
        if (materialNode["OcclusionTextureHandle"]) material->occlusionTextureHandle = AssetHandle(materialNode["OcclusionTextureHandle"].as<uint64_t>());

        if (JsonNode gpuDataNode = materialNode["GPUData"])
        {
            if (gpuDataNode["BaseColorFactor"]) material->gpuData.baseColorFactor = gpuDataNode["BaseColorFactor"].as<glm::vec4>();
            if (gpuDataNode["EmissiveFactor"]) material->gpuData.emissiveFactor = gpuDataNode["EmissiveFactor"].as<glm::vec4>();
            if (gpuDataNode["MetallicFactor"]) material->gpuData.metallicFactor = gpuDataNode["MetallicFactor"].as<float>();
            if (gpuDataNode["RoughnessFactor"]) material->gpuData.roughnessFactor = gpuDataNode["RoughnessFactor"].as<float>();
            if (gpuDataNode["OcclusionStrength"]) material->gpuData.occlusionStrength = gpuDataNode["OcclusionStrength"].as<float>();
            if (gpuDataNode["BaseWeight"]) material->gpuData.baseWeight = gpuDataNode["BaseWeight"].as<float>();
            if (gpuDataNode["SpecularWeight"]) material->gpuData.specularWeight = gpuDataNode["SpecularWeight"].as<float>();
            if (gpuDataNode["SpecularIOR"]) material->gpuData.specularIOR = gpuDataNode["SpecularIOR"].as<float>();
            if (gpuDataNode["SpecularColor"]) material->gpuData.specularColor = gpuDataNode["SpecularColor"].as<glm::vec4>();
            if (gpuDataNode["CoatWeight"]) material->gpuData.coatWeight = gpuDataNode["CoatWeight"].as<float>();
            if (gpuDataNode["CoatColor"]) material->gpuData.coatColor = gpuDataNode["CoatColor"].as<glm::vec4>();
            if (gpuDataNode["CoatRoughness"]) material->gpuData.coatRoughness = gpuDataNode["CoatRoughness"].as<float>();
            if (gpuDataNode["CoatIOR"]) material->gpuData.coatIOR = gpuDataNode["CoatIOR"].as<float>();
            if (gpuDataNode["CoatDarkening"]) material->gpuData.coatDarkening = gpuDataNode["CoatDarkening"].as<float>();
            if (gpuDataNode["SpecularAnisotropy"]) material->gpuData.specularAnisotropy = gpuDataNode["SpecularAnisotropy"].as<float>();
            if (gpuDataNode["SubsurfaceWeight"]) material->gpuData.subsurfaceWeight = gpuDataNode["SubsurfaceWeight"].as<float>();
            if (gpuDataNode["SubsurfaceScale"]) material->gpuData.subsurfaceScale = gpuDataNode["SubsurfaceScale"].as<float>();
            if (gpuDataNode["SubsurfaceColor"]) material->gpuData.subsurfaceColor = gpuDataNode["SubsurfaceColor"].as<glm::vec4>();
            if (gpuDataNode["SubsurfaceRadius"]) material->gpuData.subsurfaceRadius = gpuDataNode["SubsurfaceRadius"].as<glm::vec4>();
            if (gpuDataNode["TransmissionWeight"]) material->gpuData.transmissionWeight = gpuDataNode["TransmissionWeight"].as<float>();
            if (gpuDataNode["TransmissionDepth"]) material->gpuData.transmissionDepth = gpuDataNode["TransmissionDepth"].as<float>();
            if (gpuDataNode["SpecularRotation"]) material->gpuData.specularRotation = gpuDataNode["SpecularRotation"].as<float>();
            if (gpuDataNode["TransmissionScatter"]) material->gpuData.transmissionScatter = gpuDataNode["TransmissionScatter"].as<float>();
            if (gpuDataNode["TransmissionColor"]) material->gpuData.transmissionColor = gpuDataNode["TransmissionColor"].as<glm::vec4>();
            if (gpuDataNode["FuzzWeight"]) material->gpuData.fuzzWeight = gpuDataNode["FuzzWeight"].as<float>();
            if (gpuDataNode["FuzzRoughness"]) material->gpuData.fuzzRoughness = gpuDataNode["FuzzRoughness"].as<float>();
            if (gpuDataNode["FuzzColor"]) material->gpuData.fuzzColor = gpuDataNode["FuzzColor"].as<glm::vec4>();
            if (gpuDataNode["UseMultiScatter"]) material->gpuData.useMultiScatter = gpuDataNode["UseMultiScatter"].as<float>();
            if (gpuDataNode["EmissionLuminance"]) material->gpuData.emissionLuminance = gpuDataNode["EmissionLuminance"].as<float>();
            if (gpuDataNode["AlphaCutoff"]) material->gpuData.alphaCutoff = gpuDataNode["AlphaCutoff"].as<float>();
            if (gpuDataNode["NormalScale"]) material->gpuData.normalScale = gpuDataNode["NormalScale"].as<float>();
            if (gpuDataNode["MetallicChannel"]) material->gpuData.metallicChannel = gpuDataNode["MetallicChannel"].as<int>();
            if (gpuDataNode["RoughnessChannel"]) material->gpuData.roughnessChannel = gpuDataNode["RoughnessChannel"].as<int>();
            if (gpuDataNode["TilingFactorX"]) material->gpuData.tilingFactor.x = gpuDataNode["TilingFactorX"].as<float>();
            if (gpuDataNode["TilingFactorY"]) material->gpuData.tilingFactor.y = gpuDataNode["TilingFactorY"].as<float>();
        }

        material->SetReadyFlag(true);
        material->SetDirtyFlag(false);

        return material;
    }

    BindingLayoutDesc Material::GetBindingLayoutDesc()
    {
        auto bindingLayoutDesc = BindingLayoutDesc()
            .SetRegisterSpace(1) // set 1
            .SetRegisterSpaceIsDescriptorSet(true)
            .SetVisibility(nri::StageBits::ALL)
            .AddItem(BindingLayoutItem::ConstantBuffer(0)) // material
            .AddItem(BindingLayoutItem::TextureSRV(0))    // environmentMapTexture
            .AddItem(BindingLayoutItem::TextureSRV(1))    // csm shadowMap
            .AddItem(BindingLayoutItem::Sampler(0))        // sampler
            .AddItem(BindingLayoutItem::Sampler(1));       // csm sampler
        return bindingLayoutDesc;
    }

    void Material::EnsureGpuResources()
    {
        auto *dm = DeviceManager::GetInstance();
        nri::Device *device = dm ? dm->GetDevice() : nullptr;
        if (!device)
            return;

        if (!sampler)
        {
            auto &nri = dm->GetNRI();
            nri::SamplerDesc desc = m_HasSamplerDesc ? m_SamplerDesc : nri::SamplerDesc{};
            if (!m_HasSamplerDesc)
            {
                desc.filters = { nri::Filter::LINEAR, nri::Filter::LINEAR, nri::Filter::LINEAR };
                desc.addressModes = { nri::AddressMode::REPEAT, nri::AddressMode::REPEAT, nri::AddressMode::REPEAT };
                desc.mipMax = 16.0f;
            }

            nri.CreateSampler(*device, desc, sampler);
            LOG_ASSERT(sampler, "Failed to create sampler");
        }

        if (!m_GPUDataBuffer)
        {
            m_GPUDataBuffer = ConstantBuffer::Create(sizeof(Material_GPUData), false, 1, "Material Constant Buffer");
        }
    }
}
