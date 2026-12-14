// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_AUTO_EXPOSURE_HPP
#define IGN_AUTO_EXPOSURE_HPP

#include "ignite/core/types.hpp"
#include "ignite/scene/icamera.hpp"
#include "texture.hpp"
#include "buffers/constant_buffer.hpp"
#include "binding_set.hpp"

#include <NRI.h>
#include <chrono>
#include <unordered_map>

namespace ignite
{
    class Shader;

    class IGN_API AutoExposure
    {
    public:
        AutoExposure();
        ~AutoExposure();

        static Ref<AutoExposure> Create();

        // Ensures the persistent 1x1 R32_SFLOAT adapted exposure texture and compute pipelines exist
        // prior to RenderGraph resource import.
        void EnsureResources();
        void Reset() { m_NeedsReset = true; m_HasLastTimestamp = false; }

        // Dispatches the luminance histogram and temporal adaptation compute shaders.
        // Transitions GetExposureTexture() to Layout::SHADER_RESOURCE (FRAGMENT | COMPUTE) on exit.
        void Build(nri::CommandBuffer *cmd, const Ref<Texture> &hdrSceneTex, const AutoExposureSettings &settings);

        const Ref<Texture> &GetExposureTexture() const { return m_AdaptedExposureTex; }

    private:
        void EnsurePipelines();
        Ref<BindingSet> GetOrCreateHistogramBindingSet(nri::Descriptor *hdrSceneSRV);
        void TransitionTexture(nri::CommandBuffer *cmd, const Ref<Texture> &tex, nri::Layout layout, nri::AccessBits access, nri::StageBits stages);

    private:
        static constexpr uint32_t kHistogramBins = 256;
        static constexpr uint64_t kHistogramByteSize = sizeof(uint32_t) * kHistogramBins;

        Ref<Shader> m_HistogramShader;
        Ref<Shader> m_AdaptShader;

        BindingLayoutDesc m_HistogramLayoutDesc;
        nri::PipelineLayout *m_HistogramPipelineLayout = nullptr;
        nri::Pipeline *m_HistogramPipeline = nullptr;

        BindingLayoutDesc m_AdaptLayoutDesc;
        nri::PipelineLayout *m_AdaptPipelineLayout = nullptr;
        nri::Pipeline *m_AdaptPipeline = nullptr;

        nri::Buffer *m_HistogramBuffer = nullptr;
        nri::Descriptor *m_HistogramUAV = nullptr;
        nri::Buffer *m_ZeroStagingBuffer = nullptr;
        bool m_HistogramInitialized = false;

        Ref<Texture> m_AdaptedExposureTex;
        Ref<ConstantBuffer> m_HistogramCB;
        Ref<ConstantBuffer> m_AdaptCB;

        std::unordered_map<nri::Descriptor *, Ref<BindingSet>> m_HistogramBindingCache;
        Ref<BindingSet> m_AdaptBindingSet;

        std::chrono::steady_clock::time_point m_LastTimestamp{};
        bool m_HasLastTimestamp = false;
        bool m_NeedsReset = true;
    };
}

#endif
