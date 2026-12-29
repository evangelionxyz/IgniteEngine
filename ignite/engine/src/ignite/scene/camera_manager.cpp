// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"
#include "camera_manager.hpp"
#include "scene.hpp"
#include "scene_manager.hpp"
#include "component.hpp"
#include "ignite/physics/3d/physics_3d.hpp"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtx/quaternion.hpp>
#include <algorithm>
#include <cmath>

namespace ignite
{
    namespace
    {
        float Hash1D(int n)
        {
            n = (n << 13) ^ n;
            return 1.0f - static_cast<float>((n * (n * n * 15731 + 789221) + 1376312589) & 0x7fffffff) / 1073741824.0f;
        }
    }

    float CameraManager::SmoothNoise1D(float x)
    {
        const int i = static_cast<int>(std::floor(x));
        const float f = x - static_cast<float>(i);
        const float u = f * f * (3.0f - 2.0f * f);
        return glm::mix(Hash1D(i), Hash1D(i + 1), u);
    }

    float CameraManager::EvaluateBlendCurve(int curveType, float t)
    {
        t = std::clamp(t, 0.0f, 1.0f);
        switch (static_cast<CameraBlendCurve>(curveType))
        {
        case CameraBlendCurve::Linear:
            return t;
        case CameraBlendCurve::CubicOut:
        {
            const float inv = 1.0f - t;
            return 1.0f - inv * inv * inv;
        }
        case CameraBlendCurve::SmoothStep:
            return t * t * (3.0f - 2.0f * t);
        case CameraBlendCurve::EaseInOut:
        default:
            return t < 0.5f ? 2.0f * t * t : 1.0f - std::pow(-2.0f * t + 2.0f, 2.0f) * 0.5f;
        }
    }

    void CameraManager::AddTrauma(float amount, float decay)
    {
        m_Trauma = std::clamp(m_Trauma + std::max(0.0f, amount), 0.0f, 1.0f);
        m_TraumaDecay = std::max(0.1f, decay);
    }

    void CameraManager::AddImpulse(const glm::vec3 &direction, float strength)
    {
        const float len = glm::length(direction);
        if (len > 1e-5f)
            m_ImpulseVelocity += (direction / len) * strength;
    }

    void CameraManager::Reset()
    {
        m_ActiveVcamUUID = UUID(0);
        m_PrevFollowTargetUUID = UUID(0);
        m_HasPose = false;
        m_IsBlending = false;
        m_BlendElapsed = 0.0f;
        m_Trauma = 0.0f;
        m_ImpulseOffset = glm::vec3(0.0f);
        m_ImpulseVelocity = glm::vec3(0.0f);
    }

    void CameraManager::Update(Scene &scene, float rawDt)
    {
        if (!scene.registry)
            return;

        rawDt = std::clamp(rawDt, 0.0f, 0.1f);
        m_NoiseTime += rawDt;

        // Pick highest-priority active VirtualCameraComponent
        entt::entity bestEnt = entt::null;
        int32_t bestPriority = INT32_MIN;
        auto vcamView = scene.registry->view<IDComponent, TransformComponent, VirtualCameraComponent>();
        for (entt::entity e : vcamView)
        {
            const auto &vc = vcamView.get<VirtualCameraComponent>(e);
            if (!vc.active) continue;
            if (vc.priority > bestPriority || bestEnt == entt::null)
            {
                bestPriority = vc.priority;
                bestEnt = e;
            }
        }

        if (bestEnt == entt::null)
            return;

        const auto &idComp = vcamView.get<IDComponent>(bestEnt);
        const auto &vcamTr = vcamView.get<TransformComponent>(bestEnt);
        const auto &vc = vcamView.get<VirtualCameraComponent>(bestEnt);

        if (idComp.uuid != m_ActiveVcamUUID)
        {
            if (m_HasPose && vc.blendDuration > 1e-4f)
            {
                m_IsBlending = true;
                m_BlendElapsed = 0.0f;
                m_BlendDuration = vc.blendDuration;
                m_BlendCurve = static_cast<int>(vc.blendCurve);
                m_BlendFromPos = m_FinalPosition;
                m_BlendFromRot = m_FinalRotation;
                m_BlendFromFov = m_FinalFov;
            }
            m_ActiveVcamUUID = idComp.uuid;
        }

        // Restore previous follow target dither opacity if switched
        if (m_PrevFollowTargetUUID != UUID(0) && m_PrevFollowTargetUUID != vc.followTargetUUID)
        {
            Entity prev = SceneManager::GetEntity(&scene, m_PrevFollowTargetUUID);
            if (prev.IsValid() && prev.HasComponent<RenderingComponent>())
                prev.GetComponent<RenderingComponent>().cameraDitherOpacity = 1.0f;
        }
        m_PrevFollowTargetUUID = vc.followTargetUUID;

        // Compute desired position/rotation
        glm::vec3 desiredPos = vcamTr.world.translation;
        glm::quat desiredRot = vcamTr.world.rotation;
        glm::vec3 pivotPos = vcamTr.world.translation;

        Entity followEnt = (vc.followTargetUUID != UUID(0)) ? SceneManager::GetEntity(&scene, vc.followTargetUUID) : Entity{};
        Entity lookEnt = (vc.lookAtTargetUUID != UUID(0)) ? SceneManager::GetEntity(&scene, vc.lookAtTargetUUID) : Entity{};

        if (followEnt.IsValid() && followEnt.HasComponent<TransformComponent>())
        {
            pivotPos = followEnt.GetTransform().world.translation + vc.followOffset;
        }

        switch (vc.mode)
        {
        case VirtualCameraMode::ThirdPersonOrbit:
        {
            const glm::quat qYaw = glm::angleAxis(glm::radians(vc.yaw), glm::vec3(0.0f, 1.0f, 0.0f));
            const glm::quat qPitch = glm::angleAxis(glm::radians(vc.pitch), glm::vec3(1.0f, 0.0f, 0.0f));
            desiredRot = glm::normalize(qYaw * qPitch);
            const glm::vec3 back = desiredRot * glm::vec3(0.0f, 0.0f, 1.0f);
            desiredPos = pivotPos + back * 4.0f;
            break;
        }
        case VirtualCameraMode::FirstPerson:
        {
            const glm::quat qYaw = glm::angleAxis(glm::radians(vc.yaw), glm::vec3(0.0f, 1.0f, 0.0f));
            const glm::quat qPitch = glm::angleAxis(glm::radians(vc.pitch), glm::vec3(1.0f, 0.0f, 0.0f));
            desiredRot = glm::normalize(qYaw * qPitch);
            desiredPos = pivotPos;
            break;
        }
        case VirtualCameraMode::LockOn:
        {
            if (lookEnt.IsValid() && lookEnt.HasComponent<TransformComponent>())
            {
                const glm::vec3 targetPos = lookEnt.GetTransform().world.translation + glm::vec3(0.0f, 1.2f, 0.0f);
                const glm::vec3 toTarget = targetPos - pivotPos;
                if (glm::length(toTarget) > 1e-4f)
                {
                    const glm::vec3 fwd = glm::normalize(toTarget);
                    const glm::mat4 look = glm::lookAt(pivotPos, targetPos, glm::vec3(0.0f, 1.0f, 0.0f));
                    desiredRot = glm::conjugate(glm::quat_cast(look));
                    desiredPos = pivotPos - fwd * 4.2f + glm::vec3(0.0f, 0.6f, 0.0f);
                }
            }
            break;
        }
        case VirtualCameraMode::FixedCutscene:
        case VirtualCameraMode::RailDolly:
        default:
            break;
        }

        // Apply SpringArm collision avoidance & proximity dithering if attached
        if (scene.registry->any_of<SpringArmComponent>(bestEnt) && vc.mode != VirtualCameraMode::FirstPerson)
        {
            auto &arm = scene.registry->get<SpringArmComponent>(bestEnt);
            const glm::vec3 armPivot = pivotPos + desiredRot * arm.socketOffset;
            const glm::vec3 rayDir = desiredRot * glm::vec3(0.0f, 0.0f, 1.0f);
            float desiredLen = std::max(0.1f, arm.targetArmLength);

            if (auto *phys = scene.GetPhysics3D())
            {
                RaycastHit hit;
                if (phys->SphereCast(armPivot, std::max(0.02f, arm.probeRadius), rayDir, hit, desiredLen, arm.collisionLayerMask))
                {
                    if (hit.userData != static_cast<uint64_t>(vc.followTargetUUID) && hit.userData != static_cast<uint64_t>(idComp.uuid))
                    {
                        desiredLen = std::clamp(hit.fraction * desiredLen - 0.1f, 0.2f, arm.targetArmLength);
                    }
                }
            }

            const float speed = (desiredLen < arm.currentArmLength) ? arm.pullInSpeed : arm.easeOutSpeed;
            const float alpha = std::clamp(speed * rawDt, 0.0f, 1.0f);
            arm.currentArmLength = (speed >= 25.0f && desiredLen < arm.currentArmLength)
                ? desiredLen
                : glm::mix(arm.currentArmLength, desiredLen, alpha);

            desiredPos = armPivot + rayDir * arm.currentArmLength;

            if (followEnt.IsValid() && followEnt.HasComponent<RenderingComponent>())
            {
                float opacity = 1.0f;
                if (arm.currentArmLength < arm.minDitherDistance)
                {
                    opacity = glm::clamp((arm.currentArmLength - 0.35f) / std::max(0.05f, arm.minDitherDistance - 0.35f), 0.15f, 1.0f);
                }
                followEnt.GetComponent<RenderingComponent>().cameraDitherOpacity = opacity;
            }
        }

        float desiredFov = vc.fov + vc.dynamicFovOffset;

        if (m_IsBlending)
        {
            m_BlendElapsed += rawDt;
            const float rawT = std::clamp(m_BlendElapsed / std::max(1e-4f, m_BlendDuration), 0.0f, 1.0f);
            const float eased = EvaluateBlendCurve(m_BlendCurve, rawT);
            m_FinalPosition = glm::mix(m_BlendFromPos, desiredPos, eased);
            m_FinalRotation = glm::normalize(glm::slerp(m_BlendFromRot, desiredRot, eased));
            m_FinalFov = glm::mix(m_BlendFromFov, desiredFov, eased);
            if (rawT >= 1.0f)
                m_IsBlending = false;
        }
        else
        {
            m_FinalPosition = desiredPos;
            m_FinalRotation = desiredRot;
            m_FinalFov = desiredFov;
        }
        m_HasPose = true;

        // Critically-damped spring impulse
        const float kStiff = 120.0f;
        const float kDamp = 2.0f * std::sqrt(kStiff);
        const glm::vec3 accel = -kStiff * m_ImpulseOffset - kDamp * m_ImpulseVelocity;
        m_ImpulseVelocity += accel * rawDt;
        m_ImpulseOffset += m_ImpulseVelocity * rawDt;

        // Layered smooth noise trauma shake
        glm::vec3 shakePos(0.0f);
        glm::quat shakeRot(1.0f, 0.0f, 0.0f, 0.0f);
        if (m_Trauma > 1e-4f)
        {
            const float shake = m_Trauma * m_Trauma;
            const float freq = 26.0f;
            const float nt = m_NoiseTime * freq;
            const float pitchRad = glm::radians(3.5f * shake * SmoothNoise1D(nt + 11.3f));
            const float yawRad = glm::radians(3.5f * shake * SmoothNoise1D(nt + 27.7f));
            const float rollRad = glm::radians(2.5f * shake * SmoothNoise1D(nt + 43.1f));
            shakeRot = glm::quat(glm::vec3(pitchRad, yawRad, rollRad));
            shakePos = glm::vec3(
                0.08f * shake * SmoothNoise1D(nt + 5.1f),
                0.08f * shake * SmoothNoise1D(nt + 19.9f),
                0.0f);
            m_Trauma = std::max(0.0f, m_Trauma - m_TraumaDecay * rawDt);
        }

        const glm::vec3 outPos = m_FinalPosition + m_ImpulseOffset + m_FinalRotation * shakePos;
        const glm::quat outRot = glm::normalize(m_FinalRotation * shakeRot);

        // Apply to primary CameraComponent entity
        if (Entity primaryCam = scene.GetPrimaryCamera(); primaryCam.IsValid())
        {
            auto &camTr = primaryCam.GetTransform();
            camTr.local.translation = outPos;
            camTr.local.rotation = outRot;
            camTr.world.translation = outPos;
            camTr.world.rotation = outRot;
            camTr.dirty = true;

            if (primaryCam.HasComponent<CameraComponent>())
            {
                auto &cc = primaryCam.GetComponent<CameraComponent>();
                cc.camera.fov = m_FinalFov;
                cc.camera.nearPlane = vc.nearClip;
                cc.camera.farPlane = vc.farClip;
                cc.camera.position = outPos;
                cc.camera.SetTransform(camTr.world.GetMatrix());
            }
        }
    }
}
