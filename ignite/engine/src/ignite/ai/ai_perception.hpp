// Copyright (c) 2026 Evangelion Manuhutu
#pragma once
#ifndef IGN_AI_PERCEPTION_HPP
#define IGN_AI_PERCEPTION_HPP

#include "ignite/core/base.hpp"
#include "ignite/ai/behavior_tree.hpp"

#include <glm/glm.hpp>
#include <cstdint>
#include <functional>

namespace ignite
{
    class DebugRenderer;

    namespace physics
    {
        class Physics3D;
    }

    struct AIPerceptionConfig
    {
        float sightRange = 18.0f;
        float sightHalfAngleDeg = 55.0f;
        float eyeHeight = 1.6f;
        float targetHeightOffset = 1.2f;
        float hearingRange = 14.0f;
        float alertDecaySeconds = 5.0f;
        float soundDecaySeconds = 6.0f;
    };

    struct AIPerceptionState
    {
        bool canSeeTarget = false;
        bool hasAlert = false;
        bool hasHeardSound = false;
        float alertLevel = 0.0f;          // [0..1]
        float timeSinceLastSeen = 999.0f;
        float timeSinceLastHeard = 999.0f;
        glm::vec3 lastKnownTargetPos = glm::vec3(0.0f);
        glm::vec3 lastHeardPos = glm::vec3(0.0f);
        uint64_t perceivedTargetUUID = 0;
    };

    class IGN_API AIPerception
    {
    public:
        using LOSCheckFn = std::function<bool(const glm::vec3 &from, const glm::vec3 &to)>;

        AIPerception() = default;
        ~AIPerception() = default;

        AIPerceptionConfig config;
        AIPerceptionState state;

        // Evaluates vision cone + distance + physics raycast LOS, updates decay timers, and writes to Blackboard if provided.
        void UpdateSight(
            const glm::vec3 &observerPos,
            const glm::vec3 &observerForward,
            const glm::vec3 &targetPos,
            uint64_t targetUUID,
            float deltaTime,
            physics::Physics3D *physics,
            uint64_t ignoreObserverUUID = 0,
            Blackboard *blackboard = nullptr);

        // Deterministic overload using a custom line-of-sight predicate (returns true when sightline is clear).
        void UpdateSightWithLOS(
            const glm::vec3 &observerPos,
            const glm::vec3 &observerForward,
            const glm::vec3 &targetPos,
            uint64_t targetUUID,
            float deltaTime,
            const LOSCheckFn &losCheckFn,
            Blackboard *blackboard = nullptr);

        // Alerts this agent to a sound/gunshot event if within hearingRange + soundRadius.
        void NotifySound(
            const glm::vec3 &observerPos,
            const glm::vec3 &soundPos,
            float soundRadius,
            Blackboard *blackboard = nullptr);

        void WriteToBlackboard(Blackboard &blackboard) const;
        void Reset();

        void DrawDebug(DebugRenderer &dbg, const glm::vec3 &observerPos, const glm::vec3 &observerForward) const;
    };
}

#endif
