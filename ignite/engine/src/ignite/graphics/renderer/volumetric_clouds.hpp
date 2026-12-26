// Copyright (c) 2026 Evangelion Manuhutu
#pragma once
#ifndef IGN_VOLUMETRIC_CLOUDS_HPP
#define IGN_VOLUMETRIC_CLOUDS_HPP

#include "ignite/core/base.hpp"
#include "ignite/scene/component.hpp"
#include "ignite/graphics/texture.hpp"
#include "ignite/graphics/buffers/constant_buffer.hpp"
#include "ignite/graphics/binding_set.hpp"

#include <NRI.h>
#include <glm/glm.hpp>
#include <chrono>
#include <cstdint>
#include <unordered_map>

namespace ignite
{
    class Shader;
    class ICamera;

    class IGN_API VolumetricClouds
    {
    public:
        VolumetricClouds();
        ~VolumetricClouds();

        static Ref<VolumetricClouds> Create();

        bool EnsureResources(uint32_t viewportWidth, uint32_t viewportHeight);
        void OnResize(uint32_t viewportWidth, uint32_t viewportHeight);
        void ResetHistory()
        {
            m_FrameIndex = 0;
            m_CurrentIndex = 0;
            m_HasLastProjection = false;
        }

        bool Build(
            nri::CommandBuffer *cmd,
            const WorldEnvironment::VolumetricCloudSettings &settings,
            ICamera *camera,
            const glm::mat4 &prevViewProj,
            bool prevViewProjValid,
            const glm::vec3 &sunDir,
            const glm::vec3 &sunColor,
            float sunIntensity,
            const Ref<Texture> &depthTex);

        const Ref<Texture> &GetOutputTexture() const { return m_LastOutputTex; }
        const Ref<Texture> &GetNextOutputTexture() const { return m_CloudRT[m_CurrentIndex & 1u]; }

        static Ref<Texture> GetFallbackTexture();
        static void ShutdownFallbackResources();

    private:
        void EnsurePipeline();
        Ref<BindingSet> GetOrCreateBindingSet(uint32_t writeIndex, nri::Descriptor *depthSRV);
        void TransitionTexture(nri::CommandBuffer *cmd, const Ref<Texture> &tex, nri::Layout layout, nri::AccessBits access, nri::StageBits stages);

    private:
        Ref<Texture> m_CloudRT[2];
        Ref<Texture> m_LastOutputTex;
        uint32_t m_Width = 0;
        uint32_t m_Height = 0;

        Ref<ConstantBuffer> m_CloudCB;
        BindingLayoutDesc m_LayoutDesc;
        nri::PipelineLayout *m_PipelineLayout = nullptr;
        nri::Pipeline *m_Pipeline = nullptr;
        Ref<Shader> m_Shader;
        nri::Descriptor *m_LinearSampler = nullptr;

        struct BindingKey
        {
            uint32_t writeIndex = 0;
            nri::Descriptor *depthSRV = nullptr;
            bool operator==(const BindingKey &o) const { return writeIndex == o.writeIndex && depthSRV == o.depthSRV; }
        };
        struct BindingKeyHash
        {
            size_t operator()(const BindingKey &k) const noexcept
            {
                return std::hash<uint32_t>{}(k.writeIndex) ^ (std::hash<const void *>{}(k.depthSRV) << 1);
            }
        };
        std::unordered_map<BindingKey, Ref<BindingSet>, BindingKeyHash> m_BindingCache;

        uint32_t m_CurrentIndex = 0;
        uint32_t m_FrameIndex = 0;
        glm::mat4 m_LastProjection = glm::mat4(1.0f);
        bool m_HasLastProjection = false;
        std::chrono::steady_clock::time_point m_StartTime = std::chrono::steady_clock::now();
    };
}

#endif
