// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_EFFEKSEER_SYSTEM_HPP
#define IGN_EFFEKSEER_SYSTEM_HPP

#include "ignite/core/base.hpp"
#include "ignite/core/types.hpp"

#include <NRI.h>
#include <glm/glm.hpp>
#include <filesystem>
#include <cstdint>
#include <string>

namespace ignite
{
    class RenderTarget;
    class ICamera;

    class IGN_API EffekseerSystem
    {
    public:
        static EffekseerSystem &Get();

        // CPU-only simulation mode (auto-invoked lazily for headless tests)
        bool InitCpuOnly(int32_t maxSprites = 8000);

        // Full Vulkan GPU renderer attached to DeviceManager_VK
        bool InitGpu(nri::Format colorFormat, nri::Format depthFormat, int32_t maxSprites = 8000);

        void Shutdown();

        bool IsInitialized() const;
        bool IsGpuReady() const;

        bool PreloadEffect(const std::filesystem::path &path, float magnification = 1.0f);
        void UnloadAllEffects();

        int32_t Play(
            const std::filesystem::path &path,
            const glm::vec3 &pos,
            const glm::vec3 &rotEulerRad = glm::vec3(0.0f),
            float scale = 1.0f,
            float speed = 1.0f);

        void Stop(int32_t handle);
        void StopRoot(int32_t handle);
        void StopAll();
        void SetPaused(int32_t handle, bool paused);
        bool Exists(int32_t handle) const;

        void SetTransform(int32_t handle, const glm::mat4 &worldMatrix);
        void SetPosition(int32_t handle, const glm::vec3 &pos);
        void SetSpeed(int32_t handle, float speed);
        void SetAllColor(int32_t handle, const glm::vec4 &rgba);
        void SetDynamicInput(int32_t handle, int32_t index, float value);

        void Update(float deltaTime);

        int32_t GetActiveInstanceCount() const;

        // Render active effects directly onto an existing single-sampled Vulkan RenderTarget
        void RenderVulkan(nri::CommandBuffer *cmd, RenderTarget *sceneFB, ICamera *camera, uint32_t width, uint32_t height);

    private:
        EffekseerSystem() = default;
        ~EffekseerSystem();
        EffekseerSystem(const EffekseerSystem &) = delete;
        EffekseerSystem &operator=(const EffekseerSystem &) = delete;

        struct Impl;
        Impl *m_Impl = nullptr;
    };
}

#endif
