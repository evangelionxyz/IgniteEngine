// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_FSR_UPSCALER_HPP
#define IGN_FSR_UPSCALER_HPP

#include "ignite/core/types.hpp"
#include "ignite/scene/icamera.hpp"
#include "texture.hpp"
#include "buffers/constant_buffer.hpp"
#include "binding_set.hpp"

#include <Extensions/NRIUpscaler.h>
#include <chrono>
#include <unordered_map>

namespace ignite
{
    class Shader;
    struct CameraRenderTarget;

    class IGN_API FSRUpscaler
    {
    public:
        FSRUpscaler();
        ~FSRUpscaler();

        static Ref<FSRUpscaler> Create();

        // Ensures the NRI FSR upscaler context, motion-vector texture, and output texture match the current dimensions.
        // Returns true if FSR3 (FidelityFX SDK) is ready to dispatch.
        bool EnsureResources(uint32_t renderWidth, uint32_t renderHeight, uint32_t outputWidth, uint32_t outputHeight, float renderScale);

        // Generates camera-reprojection motion vectors and dispatches NRI UpscalerType::FSR.
        // Transitions GetOutputTexture() to Layout::SHADER_RESOURCE (FRAGMENT | COMPUTE) on exit.
        bool Build(nri::CommandBuffer *cmd, const Ref<Texture> &inputColorTex, const Ref<Texture> &depthTex,
            ICamera *camera, const CameraRenderTarget &target, const PostProcessing &postProcessing);

        const Ref<Texture> &GetOutputTexture() const { return m_OutputTex; }
        void ResetHistory() { m_ResetHistory = true; }
        bool IsFailed() const { return m_Failed; }

    private:
        void DestroyUpscalerContext();
        void EnsureMotionVectorPipeline();
        Ref<BindingSet> GetOrCreateMVBindingSet(nri::Descriptor *depthSRV);
        void TransitionTexture(nri::CommandBuffer *cmd, const Ref<Texture> &tex, nri::Layout layout, nri::AccessBits access, nri::StageBits stages);
        static nri::UpscalerMode SelectUpscalerMode(float renderScale);

    private:
        nri::Upscaler *m_Upscaler = nullptr;
        nri::UpscalerMode m_Mode = nri::UpscalerMode::NATIVE;
        uint32_t m_InputWidth = 0;
        uint32_t m_InputHeight = 0;
        uint32_t m_OutputWidth = 0;
        uint32_t m_OutputHeight = 0;
        bool m_ResetHistory = true;
        bool m_Failed = false;

        Ref<Shader> m_MVShader;
        BindingLayoutDesc m_MVLayoutDesc;
        nri::PipelineLayout *m_MVPipelineLayout = nullptr;
        nri::Pipeline *m_MVPipeline = nullptr;
        Ref<ConstantBuffer> m_MVCB;
        std::unordered_map<nri::Descriptor *, Ref<BindingSet>> m_MVBindingCache;

        Ref<Texture> m_MotionVectorsTex;
        Ref<Texture> m_OutputTex;

        std::chrono::steady_clock::time_point m_LastTimestamp{};
        bool m_HasLastTimestamp = false;
    };
}

#endif
