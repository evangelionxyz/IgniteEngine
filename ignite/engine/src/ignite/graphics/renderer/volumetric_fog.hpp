// Copyright (c) 2026 Evangelion Manuhutu
#pragma once
#ifndef IGN_VOLUMETRIC_FOG_HPP
#define IGN_VOLUMETRIC_FOG_HPP

#include "ignite/core/base.hpp"
#include "ignite/scene/component.hpp"
#include "ignite/graphics/texture.hpp"
#include "ignite/graphics/buffers/constant_buffer.hpp"
#include "ignite/graphics/binding_set.hpp"

#include <NRI.h>
#include <glm/glm.hpp>
#include <cstdint>
#include <unordered_map>

namespace ignite
{
    class Shader;
    class ICamera;

    struct VolumetricFog_GPUData
    {
        glm::mat4 invViewProj = glm::mat4(1.0f);
        glm::mat4 prevViewProj = glm::mat4(1.0f);
        glm::vec4 cameraPosMaxDist = glm::vec4(0.0f, 0.0f, 0.0f, 120.0f);
        glm::vec4 sunDirIntensity = glm::vec4(0.0f, -1.0f, 0.0f, 1.0f);
        glm::vec4 sunColorShafts = glm::vec4(1.0f, 0.96f, 0.90f, 1.0f);
        glm::vec4 fogAlbedoDensity = glm::vec4(0.85f, 0.90f, 1.0f, 0.02f);
        glm::vec4 mediaParams = glm::vec4(0.75f, 0.15f, 0.55f, 0.15f); // x=scattering, y=absorption, z=anisotropy, w=heightFalloff
        glm::vec4 gridAndTemporal = glm::vec4(160.0f, 90.0f, 64.0f, 0.85f); // xyz=dims, w=temporalBlend
        glm::vec4 depthParams = glm::vec4(0.1f, 120.0f, 0.0f, 0.0f); // x=nearZ, y=maxDist, z=heightOffset, w=frameIndex
    };

    class IGN_API VolumetricFogSystem
    {
    public:
        static constexpr uint32_t kFroxelWidth = 160;
        static constexpr uint32_t kFroxelHeight = 90;
        static constexpr uint32_t kFroxelDepth = 64;

        VolumetricFogSystem();
        ~VolumetricFogSystem();

        static Ref<VolumetricFogSystem> Create();

        void EnsureResources();
        void ResetHistory() { m_FrameIndex = 0; }

        bool Build(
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
            const float cascadeSplits[4]);

        const Ref<Texture> &GetAccumulatedTexture() const { return m_AccumulatedVolume; }

        static Ref<Texture> GetFallbackVolumeTexture();
        static void ShutdownFallbackResources();

        // Henyey-Greenstein phase function (analytical check / CPU reference)
        static float HenyeyGreenstein(float cosTheta, float g);

        // Exponential depth slice mapping [0, kFroxelDepth] -> world distance [nearZ, maxDist]
        static float SliceToLinearDepth(uint32_t slice, float nearZ, float maxDist);
        static float LinearDepthToSliceUV(float linearDepth, float nearZ, float maxDist);

        // Pack WorldEnvironment::VolumetricFogSettings into GPU uniform payload
        static VolumetricFog_GPUData BuildGPUData(
            const WorldEnvironment::VolumetricFogSettings &settings,
            const glm::mat4 &invViewProj,
            const glm::mat4 &prevViewProj,
            const glm::vec3 &cameraPos,
            const glm::vec3 &sunDir,
            const glm::vec3 &sunColor,
            float sunIntensity,
            float nearZ,
            uint32_t frameIndex);

    private:
        void EnsurePipelines();
        Ref<BindingSet> GetOrCreateInjectBindingSet(uint32_t writeIndex, nri::Descriptor *csmSRV);
        void TransitionTexture(nri::CommandBuffer *cmd, const Ref<Texture> &tex, nri::Layout layout, nri::AccessBits access, nri::StageBits stages);

    private:
        Ref<Texture> m_MediaVolume[2];
        Ref<Texture> m_AccumulatedVolume;

        Ref<ConstantBuffer> m_FogCB;
        Ref<ConstantBuffer> m_ShadowCB;
        Ref<ConstantBuffer> m_ScatterCB;

        BindingLayoutDesc m_InjectLayout;
        BindingLayoutDesc m_ScatterLayout;
        nri::PipelineLayout *m_InjectPipelineLayout = nullptr;
        nri::PipelineLayout *m_ScatterPipelineLayout = nullptr;
        nri::Pipeline *m_InjectPipeline = nullptr;
        nri::Pipeline *m_ScatterPipeline = nullptr;

        Ref<Shader> m_InjectShader;
        Ref<Shader> m_ScatterShader;
        nri::Descriptor *m_LinearSampler = nullptr;

        struct InjectKey
        {
            uint32_t writeIndex = 0;
            nri::Descriptor *csmSRV = nullptr;
            bool operator==(const InjectKey &o) const { return writeIndex == o.writeIndex && csmSRV == o.csmSRV; }
        };
        struct InjectKeyHash
        {
            size_t operator()(const InjectKey &k) const noexcept
            {
                return std::hash<uint32_t>{}(k.writeIndex) ^ (std::hash<const void *>{}(k.csmSRV) << 1);
            }
        };
        std::unordered_map<InjectKey, Ref<BindingSet>, InjectKeyHash> m_InjectBindingCache;
        Ref<BindingSet> m_ScatterBindingSet[2];

        uint32_t m_CurrentIndex = 0;
        uint32_t m_FrameIndex = 0;
    };
}

#endif
