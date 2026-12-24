// Copyright (c) 2026 Evangelion Manuhutu
#pragma once
#ifndef IGN_IK_SOLVER_HPP
#define IGN_IK_SOLVER_HPP

#include "ignite/core/base.hpp"

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <cstdint>
#include <functional>
#include <vector>

namespace ignite
{
    class Skeleton;
    struct TwoBoneIKResult
    {
        glm::vec3 solvedMidPos = glm::vec3(0.0f);
        glm::vec3 solvedEndPos = glm::vec3(0.0f);
        glm::quat rootDeltaRotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
        glm::quat midDeltaRotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
        bool reachable = false;
    };

    struct FootIKConfig
    {
        bool enabled = false;
        int32_t pelvisJoint = -1;
        int32_t leftHipJoint = -1;
        int32_t leftKneeJoint = -1;
        int32_t leftFootJoint = -1;
        int32_t rightHipJoint = -1;
        int32_t rightKneeJoint = -1;
        int32_t rightFootJoint = -1;
        float footHeightOffset = 0.05f;
        float raycastUpOffset = 0.5f;
        float raycastDistance = 1.5f;
        float maxPelvisOffset = 0.45f;
        float pelvisDamping = 12.0f;
        glm::vec3 kneePoleLocalOffset = glm::vec3(0.0f, 0.0f, 0.5f);
        float weight = 1.0f;
    };

    struct LookAtIKConfig
    {
        bool enabled = false;
        int32_t headJoint = -1;
        int32_t neckJoint = -1;
        int32_t spineJoint = -1;
        glm::vec3 targetWorldPos = glm::vec3(0.0f);
        glm::vec3 localForwardAxis = glm::vec3(0.0f, 0.0f, 1.0f);
        float maxAngleDegrees = 65.0f;
        float weight = 0.0f;
        float headWeight = 0.65f;
        float spineWeight = 0.35f;
    };

    struct RuntimeIKState
    {
        float smoothedPelvisOffsetY = 0.0f;
        glm::vec3 leftFootRayStartWorld = glm::vec3(0.0f);
        glm::vec3 leftFootTargetWorld = glm::vec3(0.0f);
        bool leftFootHit = false;
        glm::vec3 rightFootRayStartWorld = glm::vec3(0.0f);
        glm::vec3 rightFootTargetWorld = glm::vec3(0.0f);
        bool rightFootHit = false;
        glm::vec3 lookAtHeadWorld = glm::vec3(0.0f);
        glm::vec3 lookAtTargetWorld = glm::vec3(0.0f);
        bool lookAtActive = false;
    };

    using IKRaycastFn = std::function<bool(const glm::vec3 &origin, const glm::vec3 &dir, float maxDist, glm::vec3 &outHitPoint, glm::vec3 &outHitNormal)>;

    class IGN_API IKSolver
    {
    public:
        // Analytic Two-Bone IK solver with pole vector hint
        static TwoBoneIKResult SolveTwoBoneIK(
            const glm::vec3 &rootPos,
            const glm::vec3 &midPos,
            const glm::vec3 &endPos,
            const glm::vec3 &targetPos,
            const glm::vec3 &poleTarget,
            float weight = 1.0f,
            float maxReachRatio = 0.999f);

        // Multi-bone FABRIK (Forward And Backward Reaching Inverse Kinematics)
        // Modifies jointPositions in-place while preserving exact inter-joint bone lengths.
        // Returns final end-effector distance to targetPos.
        static float SolveFABRIK(
            std::vector<glm::vec3> &jointPositions,
            const glm::vec3 &targetPos,
            int maxIterations = 12,
            float tolerance = 0.001f,
            bool lockRoot = true);

        // Constrained Look-At rotation delta from boneForward toward targetPos
        static glm::quat SolveLookAt(
            const glm::vec3 &boneWorldPos,
            const glm::vec3 &boneForward,
            const glm::vec3 &targetPos,
            float maxAngleRadians = 1.22173f, // ~70 deg
            float weight = 1.0f);

        // Apply solved Two-Bone IK directly onto a skeleton's global pose array (model space)
        static void ApplyTwoBoneIKToPose(
            std::vector<glm::mat4> &globalPoses,
            int32_t rootJoint,
            int32_t midJoint,
            int32_t endJoint,
            const glm::vec3 &targetModelPos,
            const glm::vec3 &poleModelPos,
            float weight = 1.0f);

        // Runtime Foot IK pass with damped pelvis height adjustment on stairs/ramps
        static void ApplyFootAndPelvisIK(
            const Skeleton &skeleton,
            const FootIKConfig &config,
            RuntimeIKState &state,
            const glm::mat4 &entityWorldMatrix,
            std::vector<glm::mat4> &inOutGlobalPoses,
            float deltaTime,
            const IKRaycastFn &raycastFn);

        // Runtime Look-At IK pass distributing rotation across spine/head and propagating to descendants
        static void ApplyLookAtIK(
            const Skeleton &skeleton,
            const LookAtIKConfig &config,
            RuntimeIKState &state,
            const glm::mat4 &entityWorldMatrix,
            std::vector<glm::mat4> &inOutGlobalPoses);
    };
}

#endif
