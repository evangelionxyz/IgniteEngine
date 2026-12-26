// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_MIN_Z_HIZ_HPP
#define IGN_MIN_Z_HIZ_HPP

#include "ignite/core/base.hpp"
#include "ignite/core/types.hpp"
#include "ignite/graphics/binding_set.hpp"
#include "ignite/graphics/buffers/constant_buffer.hpp"

#include <NRI.h>
#include <glm/glm.hpp>
#include <array>
#include <cstdint>

namespace ignite
{
    class Shader;
    class Texture;

    // Shared per-camera half-resolution Min-Z Hi-Z pyramid (standard Z [0, 1]: 0 = near, 1 = far).
    // Reused by both SSR and Surface Cache GI screen-space ray tracing.
    class IGN_API MinZHiZPyramid
    {
    public:
        static constexpr uint32_t kMaxDepthMips = 6;

        MinZHiZPyramid(uint32_t fullWidth, uint32_t fullHeight, float resolutionScale = 0.5f);
        ~MinZHiZPyramid();

        MinZHiZPyramid(const MinZHiZPyramid &) = delete;
        MinZHiZPyramid &operator=(const MinZHiZPyramid &) = delete;

        void Resize(uint32_t fullWidth, uint32_t fullHeight, float resolutionScale = 0.5f);
        void Build(nri::CommandBuffer *cmd, const Ref<Texture> &depthTexture);

        Ref<Texture> GetTexture() const { return m_HiZDepth; }
        uint32_t GetFullWidth() const { return m_FullWidth; }
        uint32_t GetFullHeight() const { return m_FullHeight; }
        uint32_t GetWidth() const { return m_HalfWidth; }
        uint32_t GetHeight() const { return m_HalfHeight; }
        uint32_t GetMipCount() const { return m_DepthMipCount; }
        float GetResolutionScale() const { return m_ResolutionScale; }

    private:
        struct HiZCB
        {
            glm::uvec2 srcSize = glm::uvec2(1u);
            glm::uvec2 dstSize = glm::uvec2(1u);
            uint32_t passMode = 0;
            glm::uvec3 _pad = glm::uvec3(0u);
        };

        void CreateTextures(uint32_t fullWidth, uint32_t fullHeight, float resolutionScale);
        void EnsurePipeline();
        void InvalidatePipeline();

        uint32_t m_FullWidth = 0;
        uint32_t m_FullHeight = 0;
        uint32_t m_HalfWidth = 0;
        uint32_t m_HalfHeight = 0;
        uint32_t m_DepthMipCount = 1;
        float m_ResolutionScale = 0.5f;

        Ref<Texture> m_HiZDepth;

        BindingLayoutDesc m_HiZLayout;
        nri::PipelineLayout *m_HiZPipelineLayout = nullptr;
        nri::Pipeline *m_HiZPipeline = nullptr;

        std::array<Ref<ConstantBuffer>, kMaxDepthMips> m_HiZCBs;
        Ref<Shader> m_HiZShader;
    };
}

#endif
