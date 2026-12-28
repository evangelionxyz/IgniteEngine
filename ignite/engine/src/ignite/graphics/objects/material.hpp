// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_MATERIAL_HPP
#define IGN_MATERIAL_HPP

#include "ignite/core/base.hpp"
#include "ignite/asset/asset.hpp"
#include "ignite/graphics/buffers/constant_buffer.hpp"
#include "ignite/graphics/binding_set.hpp"
#include "ignite/graphics/gpu_data.hpp"

#include <glm/glm.hpp>
#include <atomic>
#include <map>

namespace ignite
{
    class Texture;

    enum class MaterialType
    {
        Opaque = 0,
        Transparent,
        Masked
    };

    class IGN_API Material : public Asset
    {
    public:
        Material();
        virtual ~Material() override;

        std::string name;

        AssetHandle baseColorTextureHandle = AssetHandle(0);
        AssetHandle emissiveTextureHandle = AssetHandle(0);
        AssetHandle metallicTextureHandle = AssetHandle(0);
        AssetHandle roughnessTextureHandle = AssetHandle(0);
        AssetHandle normalTextureHandle = AssetHandle(0);
        AssetHandle occlusionTextureHandle = AssetHandle(0);

        nri::Descriptor *sampler = nullptr;
        void SetSamplerDesc(const nri::SamplerDesc &desc);

        bool UpdateBindingSet(Ref<Texture> envMap = nullptr, Ref<Texture> shadowMap = nullptr);
        void UploadToGpu(nri::CommandBuffer *cmd = nullptr);
        void SetType(MaterialType type) { m_Type = type; }
        void SetCullMode(nri::CullMode mode) { m_CullMode = mode; }
        nri::CullMode GetCullMode() const { return m_CullMode; }

        bool IsNeedToInvalidate() const;
        void InvalidateBindingSet() { m_BindingSetDirty = true; m_HasUploadedGpuData = false; m_BindingSet = nullptr; m_BindingSets.clear(); }
        static void InvalidateAllBindingSets();
        bool IsBindingSetDirty() const { return m_BindingSetDirty; }
        void SetBindingSetClean() { m_BindingSetDirty = false; }

        Ref<BindingSet> GetBindingSet() { return m_BindingSet; }
        Ref<ConstantBuffer> GetGPUDataBuffer() { return m_GPUDataBuffer; }
        MaterialType GetType() const { return m_Type; }
        Material_GPUData gpuData;

        static BindingLayoutDesc GetBindingLayoutDesc();

        static AssetType GetStaticType() { return AssetType::Material; }
        virtual AssetType GetAssetType() override { return GetStaticType(); }
        virtual void CollectDependencies(std::vector<AssetHandle> &outDeps) const override;

        virtual bool Serialize(const std::filesystem::path &filepath) override;
        static Ref<Material> Deserialize(const std::filesystem::path &filepath);

    private:
        void EnsureGpuResources();

        MaterialType m_Type = MaterialType::Opaque;
        nri::CullMode m_CullMode = nri::CullMode::FRONT;
        Ref<ConstantBuffer> m_GPUDataBuffer;
        Ref<BindingSet> m_BindingSet;
        std::map<std::pair<Texture*, Texture*>, Ref<BindingSet>> m_BindingSets;
        nri::SamplerDesc m_SamplerDesc{};
        Material_GPUData m_LastUploadedGpuData{};
        bool m_HasUploadedGpuData = false;
        bool m_BindingSetDirty = true;
        bool m_HasSamplerDesc = false;
        uint64_t m_CachedGlobalGeneration = 0;

        static std::atomic<uint64_t> s_GlobalBindingGeneration;
    };
}

#endif
