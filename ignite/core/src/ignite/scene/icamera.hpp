// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_CORE_ICAMERA_HPP
#define IGN_CORE_ICAMERA_HPP

#include "ignite/core/base.hpp"

#include "ignite/core/types.hpp"
#include "ignite/math/math.hpp"

#include <string>

namespace ignite
{
    enum class ProjectionType
    {
        Orthographic = 0,
        Perspective = 1
    };

    enum class SampleMethod : uint8_t
    {
        NONE = 0,
        TAA = 1,
        MSAA = 2,
        FXAA = 3
    };

    enum class TonemapMode
    {
        Reinhard = 0,
        Uncharted2 = 1,
        Filmic = 2,
        AgX = 3,
        PBRNeutral = 4,
    };

    enum class UpscalingMode : int
    {
        Off = 0,
        TAAU = 1,
        FSR1 = 2,
        FSR3 = 3,
    };

    struct ColorGradingSettings
    {
        bool enabled = true;
        float exposure = 1.0f;
        float gamma = 2.2f;
        float temperature = 0.0f; // [-1, 1] cool .. warm
        float tint = 0.0f;        // [-1, 1] green .. magenta
        float contrast = 1.0f;    // [0, 2]
        float saturation = 1.0f;  // [0, 2]
        float vibrance = 0.0f;    // [-1, 1]
        glm::vec3 lift = glm::vec3(1.0f);       // Shadows multiplier
        glm::vec3 gammaColor = glm::vec3(1.0f); // Midtones power
        glm::vec3 gain = glm::vec3(1.0f);       // Highlights multiplier
        uint64_t lutTextureHandle = 0;
        float lutIntensity = 0.0f;
    };

    struct AutoExposureSettings
    {
        bool enabled = false;
        float minEV = -4.0f;
        float maxEV = 8.0f;
        float adaptSpeedUp = 3.0f;
        float adaptSpeedDown = 1.5f;
        float exposureCompensation = 0.0f; // EV bias
    };

    enum class AOMode : int
    {
        Off = 0,
        SSAO = 1,
        GTAO = 2,
    };

    struct CameraBufferData
    {
        glm::mat4 viewProjection;
        glm::mat4 view;
        glm::vec4 position;
    };

    struct CameraMouseState
    {
        glm::vec2 position{ 0.0f, 0.0f };
        glm::vec2 lastPosition{ 0.0f, 0.0f };
        glm::vec2 delta{ 0.0f, 0.0f };
        glm::ivec2 scroll{ 0, 0 };
        bool leftButtonDown = false;
        bool middleButtonDown = false;
        bool rightButtonDown = false;
    };

    // Sample method properties
    struct TAAProperties
    {
        float blendFactor = 0.10f; // Current-frame weight; lower is smoother, higher is more responsive
    };

    struct MSAAProperties
    {
        int sampleCount = 4; // Requested MSAA sample count for compatible render paths
    };

    struct FXAAProperties
    {
        float subpixQuality = 0.75f;      // 0.0 (sharp) .. 1.0 (soft subpixel AA)
        float edgeThreshold = 0.125f;     // 0.063 (high) .. 0.333 (low)
        float edgeThresholdMin = 0.0417f; // Minimum luma delta to process edges
    };

    struct PostProcessing
    {
        // Toggles
        bool enableVignette = false;
        bool enableChromAb = false;
        bool enableBloom = false;
        bool enableSSAO = true; // HBAO-compatible ambient occlusion toggle
        bool debugSSAO = false; // Visualize raw AO buffer

        // Bloom
        float bloomIntensity = 1.5f;
        float bloomThreshold = 0.85f;    // HDR threshold
        float bloomKnee = 0.5f;         // Soft knee for smooth transition
        float bloomRadius = 1.0f;       // Blur radius multiplier
        int bloomIterations = 6;        // More levels for higher quality

        // Vignette params
        float vignetteRadius = 1.1f;
        float vignetteSoftness = 0.7f;
        float vignetteIntensity = 0.8f;
        glm::vec3 vignetteColor = glm::vec3(0.0f);

        // Chromatic aberration params
        float chromAbAmount = 0.001f;
        float chromAbRadial = 0.1f;

        // HBAO / XeGTAO params
        AOMode aoMode = AOMode::GTAO;
        float aoRadius = 0.65f;     // view-space horizon radius in world units
        float aoBias = 0.025f;      // tangent bias to reduce self-occlusion
        float aoIntensity = 1.35f;  // blend strength when applied in post
        float aoPower = 1.0f;       // curve/power for contrast

		// Anti-aliasing
        SampleMethod sampleMethod = SampleMethod::FXAA;
		TAAProperties taaProperties;   // Current-frame weight; lower is smoother, higher is more responsive
		MSAAProperties msaaProperties; // Requested MSAA sample count for compatible render paths
        FXAAProperties fxaaProperties;

        // Upscaling
        float renderScale = 1.0f;      // Internal scene resolution scale, composite remains native size
		UpscalingMode upscalingMode = UpscalingMode::Off;
		float upscaleSharpness = 0.25f;

		// Tonemapping, Color Grading & Auto-Exposure
		TonemapMode tonemapMode = TonemapMode::Filmic;
		ColorGradingSettings colorGrading;
		AutoExposureSettings autoExposure;
    };

    struct CameraLens
    {
        float focalLength = 120.0f;
        float focalDistance = 5.5f;
        float fStop = 1.4f;
        float focusRange = 5.0f;
        float blurAmount = 1.0f;
        float exposure = 1.0f;
        float gamma = 2.2f;
        bool enabledDOF = false;
    };

    class IGN_CORE_API ICamera
    {
    public:
        ICamera();
        virtual ~ICamera() = default;

        virtual void UpdateView();
        virtual void UpdateProjection(uint32_t width, uint32_t height);

        // Directly set the view matrix (used for mirror/proxy cameras that copy another camera's view)
        virtual void SetView(const glm::mat4 &view) { m_View = view; }

        // Directly set the projection matrix (used when an external controller pushes pre-built matrices)
        virtual void SetProjection(const glm::mat4 &proj) { m_Projection = proj; }


        virtual glm::vec3 GetUpDirection() const;
        virtual glm::vec3 GetRightDirection() const;
        virtual glm::vec3 GetForwardDirection() const;

        virtual glm::mat4 &GetProjection();
        virtual glm::mat4 GetView();

        bool IsPerspective() const { return projectionType == ProjectionType::Perspective; }
        const glm::uvec2 &GetViewportSize() const { return m_ViewportSize; }

        float pitch = 0.0f; // rotation around X axis
        float yaw = 0.0f; // rotation around Y axis

        float fov = 45.0f; // for perspective
        float nearPlane = 0.1f;
        float farPlane = 500.0f;
        float orthoSize = 10.0f;

        glm::vec3 position;

        // Control settings
        struct Controls
        {
            float mouseSensitivity = 0.003f;
            float zoomSensitivity = 2.0f;
            float panSensitivity = 0.001f;
            float minDistance = 0.5f;
            float maxDistance = 1500.0f;
            float minOrthoSize = 0.0001f;
            float maxOrthoSize = 1000.0f;
            float minPitch = -glm::radians(89.0f);
            float maxPitch = glm::radians(89.0f);
            float inertiaDamping = 0.9f;
            float zoomDamping = 0.65f;
            bool enableInertia = true;
        } controls;

        CameraLens lens;
        CameraMouseState mouse;
        PostProcessing postProcessing;
        ProjectionType projectionType = ProjectionType::Perspective;

    protected:
        glm::mat4 m_View = glm::mat4(1.0f);
        glm::mat4 m_Projection = glm::mat4(1.0f);
        glm::uvec2 m_ViewportSize;
    };
}

#endif
