// Copyright (c) 2026 Evangelion Manuhutu

#pragma once
#ifndef IGN_CAMERA_MANAGER_HPP
#define IGN_CAMERA_MANAGER_HPP

#include "ignite/core/base.hpp"
#include "ignite/core/uuid.hpp"

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <cstdint>

namespace ignite
{
    class Scene;

    class IGN_API CameraManager
    {
    public:
        void Update(Scene &scene, float rawDt);
        void Reset();

        void AddTrauma(float amount, float decay = 1.6f);
        void AddImpulse(const glm::vec3 &direction, float strength);

        UUID GetActiveVirtualCameraUUID() const { return m_ActiveVcamUUID; }
        UUID GetActiveVirtualCamera() const { return m_ActiveVcamUUID; }
        float GetTrauma() const { return m_Trauma; }
        glm::vec3 GetCurrentCameraPosition() const { return m_FinalPosition; }
        float GetCurrentFov() const { return m_FinalFov; }

        static float EvaluateBlendCurve(int curveType, float t);
        static float SmoothNoise1D(float x);

    private:
        UUID m_ActiveVcamUUID = UUID(0);
        UUID m_PrevFollowTargetUUID = UUID(0);

        // Transition blend state
        bool m_HasPose = false;
        bool m_IsBlending = false;
        float m_BlendElapsed = 0.0f;
        float m_BlendDuration = 0.3f;
        int m_BlendCurve = 1;
        glm::vec3 m_BlendFromPos{ 0.0f };
        glm::quat m_BlendFromRot{ 1.0f, 0.0f, 0.0f, 0.0f };
        float m_BlendFromFov = 60.0f;

        // Current evaluated pose
        glm::vec3 m_FinalPosition{ 0.0f };
        glm::quat m_FinalRotation{ 1.0f, 0.0f, 0.0f, 0.0f };
        float m_FinalFov = 60.0f;

        // Procedural trauma shake & damped impulse
        float m_Trauma = 0.0f;
        float m_TraumaDecay = 1.6f;
        float m_NoiseTime = 0.0f;
        glm::vec3 m_ImpulseOffset{ 0.0f };
        glm::vec3 m_ImpulseVelocity{ 0.0f };
    };
}

#endif
