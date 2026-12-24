// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"
#include "ik_solver.hpp"
#include "ignite/animation/skeleton.hpp"

#define GLM_ENABLE_EXPERIMENTAL
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtx/quaternion.hpp>
#include <algorithm>
#include <cctype>
#include <cmath>

namespace ignite
{
    static glm::quat RotationBetweenVectors(const glm::vec3 &from, const glm::vec3 &to)
    {
        const float lenFrom = glm::length(from);
        const float lenTo = glm::length(to);
        if (lenFrom < 1e-6f || lenTo < 1e-6f)
            return glm::quat(1.0f, 0.0f, 0.0f, 0.0f);

        const glm::vec3 a = from / lenFrom;
        const glm::vec3 b = to / lenTo;
        const float d = glm::clamp(glm::dot(a, b), -1.0f, 1.0f);
        if (d > 0.99999f)
            return glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
        if (d < -0.99999f)
        {
            glm::vec3 ortho = glm::cross(glm::vec3(1.0f, 0.0f, 0.0f), a);
            if (glm::length2(ortho) < 1e-6f)
                ortho = glm::cross(glm::vec3(0.0f, 1.0f, 0.0f), a);
            return glm::angleAxis(glm::pi<float>(), glm::normalize(ortho));
        }

        const glm::vec3 axis = glm::cross(a, b);
        const float s = std::sqrt((1.0f + d) * 2.0f);
        const float invS = 1.0f / s;
        return glm::normalize(glm::quat(s * 0.5f, axis.x * invS, axis.y * invS, axis.z * invS));
    }

    TwoBoneIKResult IKSolver::SolveTwoBoneIK(
        const glm::vec3 &rootPos,
        const glm::vec3 &midPos,
        const glm::vec3 &endPos,
        const glm::vec3 &targetPos,
        const glm::vec3 &poleTarget,
        float weight,
        float maxReachRatio)
    {
        TwoBoneIKResult result;
        result.solvedMidPos = midPos;
        result.solvedEndPos = endPos;

        const float w = glm::clamp(weight, 0.0f, 1.0f);
        if (w <= 1e-5f)
            return result;

        const glm::vec3 upperVec = midPos - rootPos;
        const glm::vec3 lowerVec = endPos - midPos;
        const float upperLen = glm::length(upperVec);
        const float lowerLen = glm::length(lowerVec);
        if (upperLen < 1e-5f || lowerLen < 1e-5f)
            return result;

        const glm::vec3 blendedTarget = glm::mix(endPos, targetPos, w);
        glm::vec3 toTarget = blendedTarget - rootPos;
        float dist = glm::length(toTarget);
        const float maxReach = (upperLen + lowerLen) * glm::clamp(maxReachRatio, 0.5f, 0.9999f);
        const float minReach = std::abs(upperLen - lowerLen) + 1e-4f;
        result.reachable = (dist <= maxReach && dist >= minReach);

        if (dist < 1e-5f)
        {
            toTarget = glm::vec3(0.0f, -1.0f, 0.0f);
            dist = minReach;
        }
        const glm::vec3 dir = toTarget / dist;
        const float clampedDist = glm::clamp(dist, minReach, maxReach);

        // Law of cosines for root interior angle
        const float cosAngle = glm::clamp(
            (upperLen * upperLen + clampedDist * clampedDist - lowerLen * lowerLen) / (2.0f * upperLen * clampedDist),
            -1.0f, 1.0f);
        const float sinAngle = std::sqrt(std::max(0.0f, 1.0f - cosAngle * cosAngle));

        // Build orthonormal bend plane from target direction and pole vector
        glm::vec3 poleDir = poleTarget - rootPos;
        poleDir -= dir * glm::dot(poleDir, dir);
        if (glm::length2(poleDir) < 1e-6f)
        {
            // Fallback to existing bend plane
            poleDir = upperVec - dir * glm::dot(upperVec, dir);
            if (glm::length2(poleDir) < 1e-6f)
            {
                poleDir = glm::cross(dir, std::abs(dir.y) < 0.99f ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(1.0f, 0.0f, 0.0f));
            }
        }
        poleDir = glm::normalize(poleDir);

        result.solvedMidPos = rootPos + (dir * cosAngle + poleDir * sinAngle) * upperLen;
        result.solvedEndPos = rootPos + dir * clampedDist;

        result.rootDeltaRotation = RotationBetweenVectors(upperVec, result.solvedMidPos - rootPos);
        const glm::vec3 rotatedLower = result.rootDeltaRotation * lowerVec;
        result.midDeltaRotation = RotationBetweenVectors(rotatedLower, result.solvedEndPos - result.solvedMidPos);
        return result;
    }

    float IKSolver::SolveFABRIK(
        std::vector<glm::vec3> &jointPositions,
        const glm::vec3 &targetPos,
        int maxIterations,
        float tolerance,
        bool lockRoot)
    {
        const size_t n = jointPositions.size();
        if (n < 2)
            return 0.0f;

        std::vector<float> lengths(n - 1, 0.0f);
        float totalLength = 0.0f;
        for (size_t i = 0; i + 1 < n; ++i)
        {
            lengths[i] = glm::length(jointPositions[i + 1] - jointPositions[i]);
            totalLength += lengths[i];
        }

        const glm::vec3 rootOrigin = jointPositions[0];
        const float rootToTargetDist = glm::length(targetPos - rootOrigin);

        // Unreachable target: stretch straight toward target
        if (lockRoot && rootToTargetDist >= totalLength)
        {
            const glm::vec3 dir = (rootToTargetDist > 1e-6f)
                ? (targetPos - rootOrigin) / rootToTargetDist
                : glm::vec3(0.0f, 1.0f, 0.0f);
            for (size_t i = 0; i + 1 < n; ++i)
            {
                jointPositions[i + 1] = jointPositions[i] + dir * lengths[i];
            }
            return glm::length(targetPos - jointPositions.back());
        }

        const int iters = std::max(1, maxIterations);
        for (int iter = 0; iter < iters; ++iter)
        {
            if (glm::length(jointPositions.back() - targetPos) <= tolerance)
                break;

            // Backward pass: end effector -> root
            jointPositions.back() = targetPos;
            for (int i = static_cast<int>(n) - 2; i >= 0; --i)
            {
                const glm::vec3 diff = jointPositions[i] - jointPositions[i + 1];
                const float d = glm::length(diff);
                const glm::vec3 dir = (d > 1e-6f) ? (diff / d) : glm::vec3(0.0f, 1.0f, 0.0f);
                jointPositions[i] = jointPositions[i + 1] + dir * lengths[i];
            }

            // Forward pass: root -> end effector
            if (lockRoot)
            {
                jointPositions[0] = rootOrigin;
                for (size_t i = 0; i + 1 < n; ++i)
                {
                    const glm::vec3 diff = jointPositions[i + 1] - jointPositions[i];
                    const float d = glm::length(diff);
                    const glm::vec3 dir = (d > 1e-6f) ? (diff / d) : glm::vec3(0.0f, 1.0f, 0.0f);
                    jointPositions[i + 1] = jointPositions[i] + dir * lengths[i];
                }
            }
        }

        return glm::length(targetPos - jointPositions.back());
    }

    glm::quat IKSolver::SolveLookAt(
        const glm::vec3 &boneWorldPos,
        const glm::vec3 &boneForward,
        const glm::vec3 &targetPos,
        float maxAngleRadians,
        float weight)
    {
        const float w = glm::clamp(weight, 0.0f, 1.0f);
        if (w <= 1e-5f)
            return glm::quat(1.0f, 0.0f, 0.0f, 0.0f);

        const glm::vec3 toTarget = targetPos - boneWorldPos;
        if (glm::length2(toTarget) < 1e-6f || glm::length2(boneForward) < 1e-6f)
            return glm::quat(1.0f, 0.0f, 0.0f, 0.0f);

        const glm::vec3 f = glm::normalize(boneForward);
        const glm::vec3 t = glm::normalize(toTarget);
        const float angle = std::acos(glm::clamp(glm::dot(f, t), -1.0f, 1.0f));
        if (angle < 1e-5f)
            return glm::quat(1.0f, 0.0f, 0.0f, 0.0f);

        const float clampedAngle = std::min(angle, std::max(0.0f, maxAngleRadians)) * w;
        glm::vec3 axis = glm::cross(f, t);
        if (glm::length2(axis) < 1e-6f)
            axis = glm::vec3(0.0f, 1.0f, 0.0f);
        else
            axis = glm::normalize(axis);

        return glm::angleAxis(clampedAngle, axis);
    }

    void IKSolver::ApplyTwoBoneIKToPose(
        std::vector<glm::mat4> &globalPoses,
        int32_t rootJoint,
        int32_t midJoint,
        int32_t endJoint,
        const glm::vec3 &targetModelPos,
        const glm::vec3 &poleModelPos,
        float weight)
    {
        const int32_t n = static_cast<int32_t>(globalPoses.size());
        if (rootJoint < 0 || rootJoint >= n || midJoint < 0 || midJoint >= n || endJoint < 0 || endJoint >= n)
            return;

        const glm::vec3 rootPos = glm::vec3(globalPoses[rootJoint][3]);
        const glm::vec3 midPos = glm::vec3(globalPoses[midJoint][3]);
        const glm::vec3 endPos = glm::vec3(globalPoses[endJoint][3]);

        const TwoBoneIKResult res = SolveTwoBoneIK(rootPos, midPos, endPos, targetModelPos, poleModelPos, weight);

        // Apply delta rotation around rootPos to rootJoint
        const glm::mat4 rootRotMat = glm::toMat4(res.rootDeltaRotation);
        const glm::mat4 rootPivot = glm::translate(glm::mat4(1.0f), rootPos) * rootRotMat * glm::translate(glm::mat4(1.0f), -rootPos);
        globalPoses[rootJoint] = rootPivot * globalPoses[rootJoint];

        // Update midJoint position + orientation
        glm::mat4 midRotated = rootPivot * globalPoses[midJoint];
        const glm::mat4 midRotMat = glm::toMat4(res.midDeltaRotation);
        const glm::mat4 midPivot = glm::translate(glm::mat4(1.0f), res.solvedMidPos) * midRotMat * glm::translate(glm::mat4(1.0f), -res.solvedMidPos);
        midRotated[3] = glm::vec4(res.solvedMidPos, 1.0f);
        globalPoses[midJoint] = midPivot * midRotated;
        globalPoses[midJoint][3] = glm::vec4(res.solvedMidPos, 1.0f);

        // Update endJoint position while preserving its orientation relative to lower bone
        globalPoses[endJoint] = midPivot * (rootPivot * globalPoses[endJoint]);
        globalPoses[endJoint][3] = glm::vec4(res.solvedEndPos, 1.0f);
    }

    static int32_t ResolveSkeletonJoint(const Skeleton &skeleton, int32_t currentIdx, std::initializer_list<const char *> needles)
    {
        if (currentIdx >= 0 && currentIdx < static_cast<int32_t>(skeleton.joints.size()))
            return currentIdx;

        for (size_t i = 0; i < skeleton.joints.size(); ++i)
        {
            std::string lower = skeleton.joints[i].name;
            std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char ch)
            {
                return static_cast<char>(std::tolower(ch));
            });
            for (const char *needle : needles)
            {
                if (lower.find(needle) != std::string::npos)
                    return static_cast<int32_t>(i);
            }
        }
        return -1;
    }

    static bool IsJointDescendantOf(const Skeleton &skeleton, int32_t candidate, int32_t ancestor)
    {
        int32_t cur = skeleton.joints[static_cast<size_t>(candidate)].parentJointId;
        int guard = 0;
        while (cur >= 0 && cur < static_cast<int32_t>(skeleton.joints.size()) && guard++ < 256)
        {
            if (cur == ancestor)
                return true;
            cur = skeleton.joints[static_cast<size_t>(cur)].parentJointId;
        }
        return false;
    }

    void IKSolver::ApplyFootAndPelvisIK(
        const Skeleton &skeleton,
        const FootIKConfig &config,
        RuntimeIKState &state,
        const glm::mat4 &entityWorldMatrix,
        std::vector<glm::mat4> &inOutGlobalPoses,
        float deltaTime,
        const IKRaycastFn &raycastFn)
    {
        state.leftFootHit = false;
        state.rightFootHit = false;
        if (!config.enabled || !raycastFn || config.weight <= 0.001f || inOutGlobalPoses.size() != skeleton.joints.size() || skeleton.joints.empty())
            return;

        const int32_t pelvis = ResolveSkeletonJoint(skeleton, config.pelvisJoint, { "hips", "pelvis" });
        const int32_t lHip = ResolveSkeletonJoint(skeleton, config.leftHipJoint, { "leftupleg", "leftthigh", "l_thigh" });
        const int32_t lKnee = ResolveSkeletonJoint(skeleton, config.leftKneeJoint, { "leftleg", "leftshin", "leftcalf", "l_calf" });
        const int32_t lFoot = ResolveSkeletonJoint(skeleton, config.leftFootJoint, { "leftfoot", "l_foot" });
        const int32_t rHip = ResolveSkeletonJoint(skeleton, config.rightHipJoint, { "rightupleg", "rightthigh", "r_thigh" });
        const int32_t rKnee = ResolveSkeletonJoint(skeleton, config.rightKneeJoint, { "rightleg", "rightshin", "rightcalf", "r_calf" });
        const int32_t rFoot = ResolveSkeletonJoint(skeleton, config.rightFootJoint, { "rightfoot", "r_foot" });

        const glm::mat4 invWorld = glm::inverse(entityWorldMatrix);
        const float entityBaseY = entityWorldMatrix[3].y;

        auto probeFoot = [&](int32_t footIdx, glm::vec3 &outRayStart, glm::vec3 &outTargetWorld, float &outDeltaY) -> bool
        {
            if (footIdx < 0 || footIdx >= static_cast<int32_t>(inOutGlobalPoses.size()))
                return false;
            const glm::vec3 footModelPos = glm::vec3(inOutGlobalPoses[static_cast<size_t>(footIdx)][3]);
            const glm::vec3 footWorldPos = glm::vec3(entityWorldMatrix * glm::vec4(footModelPos, 1.0f));
            outRayStart = footWorldPos + glm::vec3(0.0f, config.raycastUpOffset, 0.0f);
            glm::vec3 hitPt(0.0f), hitN(0.0f, 1.0f, 0.0f);
            if (!raycastFn(outRayStart, glm::vec3(0.0f, -1.0f, 0.0f), config.raycastDistance, hitPt, hitN))
                return false;
            outTargetWorld = hitPt + glm::vec3(0.0f, config.footHeightOffset, 0.0f);
            outDeltaY = hitPt.y - entityBaseY;
            return true;
        };

        float leftDelta = 0.0f, rightDelta = 0.0f;
        state.leftFootHit = probeFoot(lFoot, state.leftFootRayStartWorld, state.leftFootTargetWorld, leftDelta);
        state.rightFootHit = probeFoot(rFoot, state.rightFootRayStartWorld, state.rightFootTargetWorld, rightDelta);

        float targetPelvisOffsetY = 0.0f;
        if (state.leftFootHit && state.rightFootHit)
            targetPelvisOffsetY = std::min(leftDelta, rightDelta);
        else if (state.leftFootHit)
            targetPelvisOffsetY = leftDelta;
        else if (state.rightFootHit)
            targetPelvisOffsetY = rightDelta;

        targetPelvisOffsetY = glm::clamp(targetPelvisOffsetY, -config.maxPelvisOffset, config.maxPelvisOffset) * glm::clamp(config.weight, 0.0f, 1.0f);
        const float dampFactor = 1.0f - std::exp(-std::max(1.0f, config.pelvisDamping) * std::max(0.0f, deltaTime));
        state.smoothedPelvisOffsetY = glm::mix(state.smoothedPelvisOffsetY, targetPelvisOffsetY, (deltaTime > 0.0f) ? dampFactor : 1.0f);

        // Apply smoothed vertical pelvis offset in model space across the hierarchy
        if (pelvis >= 0 && std::abs(state.smoothedPelvisOffsetY) > 1e-4f)
        {
            const glm::vec3 worldShift(0.0f, state.smoothedPelvisOffsetY, 0.0f);
            const glm::vec3 modelShift = glm::vec3(invWorld * glm::vec4(worldShift, 0.0f));
            const glm::mat4 shiftMat = glm::translate(glm::mat4(1.0f), modelShift);
            for (size_t i = 0; i < inOutGlobalPoses.size(); ++i)
            {
                if (static_cast<int32_t>(i) == pelvis || IsJointDescendantOf(skeleton, static_cast<int32_t>(i), pelvis))
                {
                    inOutGlobalPoses[i] = shiftMat * inOutGlobalPoses[i];
                }
            }
        }

        auto solveLeg = [&](int32_t hipIdx, int32_t kneeIdx, int32_t footIdx, bool hit, const glm::vec3 &targetWorld)
        {
            if (!hit || hipIdx < 0 || kneeIdx < 0 || footIdx < 0)
                return;

            const glm::mat4 prevFootPose = inOutGlobalPoses[static_cast<size_t>(footIdx)];
            const glm::vec3 targetModel = glm::vec3(invWorld * glm::vec4(targetWorld, 1.0f));
            const glm::vec3 kneeModel = glm::vec3(inOutGlobalPoses[static_cast<size_t>(kneeIdx)][3]);
            const glm::vec3 poleModel = kneeModel + config.kneePoleLocalOffset;

            ApplyTwoBoneIKToPose(inOutGlobalPoses, hipIdx, kneeIdx, footIdx, targetModel, poleModel, config.weight);

            // Propagate foot transform delta to toes/children so toes never detach
            const glm::mat4 footDelta = inOutGlobalPoses[static_cast<size_t>(footIdx)] * glm::inverse(prevFootPose);
            for (size_t i = 0; i < skeleton.joints.size(); ++i)
            {
                if (IsJointDescendantOf(skeleton, static_cast<int32_t>(i), footIdx))
                {
                    inOutGlobalPoses[i] = footDelta * inOutGlobalPoses[i];
                }
            }
        };

        solveLeg(lHip, lKnee, lFoot, state.leftFootHit, state.leftFootTargetWorld);
        solveLeg(rHip, rKnee, rFoot, state.rightFootHit, state.rightFootTargetWorld);
    }

    void IKSolver::ApplyLookAtIK(
        const Skeleton &skeleton,
        const LookAtIKConfig &config,
        RuntimeIKState &state,
        const glm::mat4 &entityWorldMatrix,
        std::vector<glm::mat4> &inOutGlobalPoses)
    {
        state.lookAtActive = false;
        if (!config.enabled || config.weight <= 0.001f || inOutGlobalPoses.size() != skeleton.joints.size() || skeleton.joints.empty())
            return;

        const int32_t spine = ResolveSkeletonJoint(skeleton, config.spineJoint, { "spine2", "chest", "spine1", "spine" });
        const int32_t head = ResolveSkeletonJoint(skeleton, config.headJoint, { "head" });
        if (head < 0)
            return;

        const glm::mat4 invWorld = glm::inverse(entityWorldMatrix);
        const glm::vec3 targetModelPos = glm::vec3(invWorld * glm::vec4(config.targetWorldPos, 1.0f));
        const float maxAngleRad = glm::radians(std::clamp(config.maxAngleDegrees, 1.0f, 120.0f));

        auto applyBoneLookAt = [&](int32_t boneIdx, float boneWeight)
        {
            if (boneIdx < 0 || boneWeight <= 0.001f)
                return;

            const glm::vec3 bonePos = glm::vec3(inOutGlobalPoses[static_cast<size_t>(boneIdx)][3]);
            const glm::quat deltaQ = SolveLookAt(bonePos, config.localForwardAxis, targetModelPos, maxAngleRad, glm::clamp(boneWeight, 0.0f, 1.0f));
            const glm::mat4 pivot = glm::translate(glm::mat4(1.0f), bonePos)
                * glm::toMat4(deltaQ)
                * glm::translate(glm::mat4(1.0f), -bonePos);

            inOutGlobalPoses[static_cast<size_t>(boneIdx)] = pivot * inOutGlobalPoses[static_cast<size_t>(boneIdx)];
            for (size_t i = 0; i < skeleton.joints.size(); ++i)
            {
                if (IsJointDescendantOf(skeleton, static_cast<int32_t>(i), boneIdx))
                {
                    inOutGlobalPoses[i] = pivot * inOutGlobalPoses[i];
                }
            }
        };

        const float w = glm::clamp(config.weight, 0.0f, 1.0f);
        if (spine >= 0 && spine != head)
            applyBoneLookAt(spine, config.spineWeight * w);
        applyBoneLookAt(head, config.headWeight * w);

        state.lookAtHeadWorld = glm::vec3(entityWorldMatrix * glm::vec4(glm::vec3(inOutGlobalPoses[static_cast<size_t>(head)][3]), 1.0f));
        state.lookAtTargetWorld = config.targetWorldPos;
        state.lookAtActive = true;
    }
}
