// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"
#include "ai_perception.hpp"
#include "ignite/graphics/renderer/debug/debug_renderer.hpp"
#include "ignite/physics/3d/physics_3d.hpp"

#include <algorithm>
#include <cmath>

namespace ignite
{
    void AIPerception::UpdateSight(
        const glm::vec3 &observerPos,
        const glm::vec3 &observerForward,
        const glm::vec3 &targetPos,
        uint64_t targetUUID,
        float deltaTime,
        physics::Physics3D *physics,
        uint64_t ignoreObserverUUID,
        Blackboard *blackboard)
    {
        LOSCheckFn losFn = [physics, targetUUID, ignoreObserverUUID](const glm::vec3 &from, const glm::vec3 &to) -> bool
        {
            if (!physics)
                return true;

            const glm::vec3 delta = to - from;
            const float dist = glm::length(delta);
            if (dist < 1e-4f)
                return true;

            const glm::vec3 dir = delta / dist;
            // Push origin slightly past observer capsule to prevent self-occlusion.
            const glm::vec3 rayOrigin = from + dir * 0.45f;
            const float rayDist = std::max(0.0f, dist - 0.45f);
            if (rayDist < 0.05f)
                return true;

            Ray ray(rayOrigin, dir);
            RaycastHit hit;
            if (!physics->Raycast(ray, hit, rayDist))
                return true;

            if (ignoreObserverUUID != 0 && hit.userData == ignoreObserverUUID)
                return true;
            if (targetUUID != 0 && hit.userData == targetUUID)
                return true;

            const float hitDist = hit.fraction * rayDist;
            return hitDist >= (rayDist - 0.55f);
        };

        UpdateSightWithLOS(observerPos, observerForward, targetPos, targetUUID, deltaTime, losFn, blackboard);
    }

    void AIPerception::UpdateSightWithLOS(
        const glm::vec3 &observerPos,
        const glm::vec3 &observerForward,
        const glm::vec3 &targetPos,
        uint64_t targetUUID,
        float deltaTime,
        const LOSCheckFn &losCheckFn,
        Blackboard *blackboard)
    {
        const float dt = std::max(0.0f, deltaTime);
        const glm::vec3 eyePos = observerPos + glm::vec3(0.0f, config.eyeHeight, 0.0f);
        const glm::vec3 targetEyePos = targetPos + glm::vec3(0.0f, config.targetHeightOffset, 0.0f);
        const glm::vec3 toTarget = targetEyePos - eyePos;
        const float dist = glm::length(toTarget);

        bool seesNow = false;
        if (dist <= std::max(0.0f, config.sightRange))
        {
            glm::vec3 fwdFlat(observerForward.x, 0.0f, observerForward.z);
            glm::vec3 toFlat(toTarget.x, 0.0f, toTarget.z);
            const float fwdLen = glm::length(fwdFlat);
            const float toLen = glm::length(toFlat);
            const float cosHalfAngle = std::cos(glm::radians(std::clamp(config.sightHalfAngleDeg, 1.0f, 180.0f)));

            bool inCone = true;
            if (fwdLen > 1e-4f && toLen > 1e-4f)
            {
                const float dotVal = glm::dot(fwdFlat / fwdLen, toFlat / toLen);
                inCone = (dotVal >= cosHalfAngle);
            }

            if (inCone)
            {
                seesNow = losCheckFn ? losCheckFn(eyePos, targetEyePos) : true;
            }
        }

        state.canSeeTarget = seesNow;
        if (seesNow)
        {
            state.hasAlert = true;
            state.alertLevel = 1.0f;
            state.timeSinceLastSeen = 0.0f;
            state.lastKnownTargetPos = targetPos;
            state.perceivedTargetUUID = targetUUID;
        }
        else
        {
            state.timeSinceLastSeen = std::min(999.0f, state.timeSinceLastSeen + dt);
            if (config.alertDecaySeconds > 0.001f)
            {
                state.alertLevel = std::max(0.0f, state.alertLevel - (dt / config.alertDecaySeconds));
            }
            else
            {
                state.alertLevel = 0.0f;
            }
            if (state.timeSinceLastSeen >= config.alertDecaySeconds && state.alertLevel <= 0.001f)
            {
                state.hasAlert = false;
            }
        }

        state.timeSinceLastHeard = std::min(999.0f, state.timeSinceLastHeard + dt);
        if (state.hasHeardSound && state.timeSinceLastHeard >= config.soundDecaySeconds)
        {
            state.hasHeardSound = false;
        }

        if (blackboard)
        {
            WriteToBlackboard(*blackboard);
        }
    }

    void AIPerception::NotifySound(
        const glm::vec3 &observerPos,
        const glm::vec3 &soundPos,
        float soundRadius,
        Blackboard *blackboard)
    {
        const float effectiveRange = std::max(config.hearingRange, soundRadius);
        const float dist = glm::distance(observerPos, soundPos);
        if (dist <= effectiveRange)
        {
            state.hasHeardSound = true;
            state.hasAlert = true;
            state.alertLevel = std::max(state.alertLevel, 0.75f);
            state.timeSinceLastHeard = 0.0f;
            state.lastHeardPos = soundPos;
            if (!state.canSeeTarget)
            {
                state.lastKnownTargetPos = soundPos;
            }
            if (blackboard)
            {
                WriteToBlackboard(*blackboard);
            }
        }
    }

    void AIPerception::WriteToBlackboard(Blackboard &blackboard) const
    {
        blackboard.Set<bool>("canSeeTarget", state.canSeeTarget);
        blackboard.Set<bool>("hasAlert", state.hasAlert);
        blackboard.Set<bool>("hasHeardSound", state.hasHeardSound);
        blackboard.Set<float>("alertLevel", state.alertLevel);
        blackboard.Set<float>("timeSinceLastSeen", state.timeSinceLastSeen);
        blackboard.Set<float>("timeSinceLastHeard", state.timeSinceLastHeard);
        blackboard.Set<glm::vec3>("lastKnownTargetPos", state.lastKnownTargetPos);
        blackboard.Set<glm::vec3>("lastHeardPos", state.lastHeardPos);
        blackboard.Set<uint64_t>("perceivedTargetUUID", state.perceivedTargetUUID);
    }

    void AIPerception::Reset()
    {
        state = AIPerceptionState{};
    }

    void AIPerception::DrawDebug(DebugRenderer &dbg, const glm::vec3 &observerPos, const glm::vec3 &observerForward) const
    {
        const glm::vec3 eyePos = observerPos + glm::vec3(0.0f, config.eyeHeight, 0.0f);
        glm::vec3 fwdFlat(observerForward.x, 0.0f, observerForward.z);
        if (glm::length2(fwdFlat) < 1e-6f)
            fwdFlat = glm::vec3(0.0f, 0.0f, 1.0f);
        else
            fwdFlat = glm::normalize(fwdFlat);

        const glm::vec4 coneColor = state.canSeeTarget
            ? glm::vec4(1.0f, 0.2f, 0.2f, 0.9f)
            : (state.hasAlert ? glm::vec4(1.0f, 0.85f, 0.15f, 0.85f) : glm::vec4(0.2f, 0.9f, 1.0f, 0.65f));

        const float halfRad = glm::radians(std::clamp(config.sightHalfAngleDeg, 1.0f, 179.0f));
        const float range = std::max(0.1f, config.sightRange);
        const float baseYaw = std::atan2(fwdFlat.x, fwdFlat.z);
        constexpr int kArcSegments = 12;

        const glm::vec3 leftEdge = eyePos + glm::vec3(std::sin(baseYaw - halfRad), 0.0f, std::cos(baseYaw - halfRad)) * range;
        const glm::vec3 rightEdge = eyePos + glm::vec3(std::sin(baseYaw + halfRad), 0.0f, std::cos(baseYaw + halfRad)) * range;
        dbg.DrawLine(eyePos, leftEdge, coneColor);
        dbg.DrawLine(eyePos, rightEdge, coneColor);

        const glm::vec4 midArcColor(coneColor.r, coneColor.g, coneColor.b, coneColor.a * 0.45f);
        for (int i = 0; i < kArcSegments; ++i)
        {
            const float t0 = static_cast<float>(i) / static_cast<float>(kArcSegments);
            const float t1 = static_cast<float>(i + 1) / static_cast<float>(kArcSegments);
            const float a0 = baseYaw + (-halfRad + 2.0f * halfRad * t0);
            const float a1 = baseYaw + (-halfRad + 2.0f * halfRad * t1);
            const glm::vec3 d0(std::sin(a0), 0.0f, std::cos(a0));
            const glm::vec3 d1(std::sin(a1), 0.0f, std::cos(a1));
            dbg.DrawLine(eyePos + d0 * range, eyePos + d1 * range, coneColor);
            dbg.DrawLine(eyePos + d0 * (range * 0.5f), eyePos + d1 * (range * 0.5f), midArcColor);
        }
        dbg.DrawCircle(observerPos + glm::vec3(0.0f, 0.12f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f), config.hearingRange, glm::vec4(0.95f, 0.7f, 0.2f, 0.35f), 24);
        if (state.canSeeTarget || state.hasAlert)
        {
            dbg.DrawLine(eyePos, state.lastKnownTargetPos + glm::vec3(0.0f, config.targetHeightOffset, 0.0f), coneColor);
        }
    }
}
