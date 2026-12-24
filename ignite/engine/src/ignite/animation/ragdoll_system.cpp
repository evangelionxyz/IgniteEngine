// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"
#include "ragdoll_system.hpp"
#include "ignite/graphics/renderer/debug/debug_renderer.hpp"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtx/matrix_decompose.hpp>
#include <glm/gtx/quaternion.hpp>
#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <limits>
#include <unordered_map>

namespace ignite
{
    namespace
    {
        std::atomic<uint32_t> s_NextRagdollGroupId{ 1000u };

        std::string ToLowerCopy(const std::string &str)
        {
            std::string out = str;
            std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c)
            {
                return static_cast<char>(std::tolower(c));
            });
            return out;
        }

        bool ContainsAny(const std::string &lower, std::initializer_list<const char *> needles)
        {
            for (const char *n : needles)
            {
                if (lower.find(n) != std::string::npos)
                    return true;
            }
            return false;
        }

        std::vector<int32_t> ComputeTopologicalOrder(const Skeleton &skeleton)
        {
            const size_t n = skeleton.joints.size();
            std::vector<int32_t> order;
            order.reserve(n);
            std::vector<uint8_t> visited(n, 0);

            auto visit = [&](auto &self, int32_t idx) -> void
            {
                if (idx < 0 || idx >= static_cast<int32_t>(n) || visited[static_cast<size_t>(idx)])
                    return;
                visited[static_cast<size_t>(idx)] = 1;
                const int32_t parent = skeleton.joints[static_cast<size_t>(idx)].parentJointId;
                if (parent >= 0 && parent < static_cast<int32_t>(n) && parent != idx)
                    self(self, parent);
                order.push_back(idx);
            };

            for (size_t i = 0; i < n; ++i)
            {
                visit(visit, static_cast<int32_t>(i));
            }
            return order;
        }

        std::vector<glm::mat4> ComputeBindGlobals(const Skeleton &skeleton, const std::vector<int32_t> &topoOrder)
        {
            const size_t n = skeleton.joints.size();
            std::vector<glm::mat4> globals(n, glm::mat4(1.0f));
            for (int32_t idx : topoOrder)
            {
                const Joint &j = skeleton.joints[static_cast<size_t>(idx)];
                if (j.parentJointId >= 0 && j.parentJointId < static_cast<int32_t>(n))
                    globals[static_cast<size_t>(idx)] = globals[static_cast<size_t>(j.parentJointId)] * j.localTransform;
                else
                    globals[static_cast<size_t>(idx)] = j.localTransform;
            }
            return globals;
        }

        bool DecomposeMatrixSafe(const glm::mat4 &mat, glm::vec3 &outPos, glm::quat &outRot, glm::vec3 &outScale)
        {
            glm::vec3 skew;
            glm::vec4 perspective;
            if (glm::decompose(mat, outScale, outRot, outPos, skew, perspective))
            {
                if (glm::length2(outRot) > 1e-8f)
                    outRot = glm::normalize(outRot);
                else
                    outRot = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
                return true;
            }
            outPos = glm::vec3(mat[3]);
            outScale = glm::vec3(
                glm::length(glm::vec3(mat[0])),
                glm::length(glm::vec3(mat[1])),
                glm::length(glm::vec3(mat[2]))
            );
            glm::mat3 rotMat(1.0f);
            for (int c = 0; c < 3; ++c)
            {
                const float s = outScale[c] > 1e-6f ? outScale[c] : 1.0f;
                rotMat[c] = glm::vec3(mat[c]) / s;
            }
            outRot = glm::normalize(glm::quat_cast(rotMat));
            return false;
        }

        void BuildOrthonormalFrame(const glm::vec3 &axisDir, glm::vec3 &outAxis, glm::vec3 &outNormal)
        {
            outAxis = glm::length2(axisDir) > 1e-8f ? glm::normalize(axisDir) : glm::vec3(0.0f, 1.0f, 0.0f);
            const glm::vec3 ref = (std::abs(outAxis.y) < 0.9f) ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(1.0f, 0.0f, 0.0f);
            outNormal = glm::normalize(glm::cross(outAxis, ref));
        }

        struct HumanoidSlot
        {
            int32_t jointIndex = -1;
            float massWeight = 1.0f;
            float swingConeDeg = 40.0f;
            float twistMinDeg = -25.0f;
            float twistMaxDeg = 25.0f;
            float minRadius = 0.04f;
        };
    }

    RagdollInstance::~RagdollInstance()
    {
        Destroy();
    }

    std::vector<RagdollBoneConfig> RagdollInstance::AutoGenerateBoneConfigs(const Skeleton &skeleton, float totalMass)
    {
        std::vector<RagdollBoneConfig> configs;
        if (skeleton.joints.empty())
            return configs;

        const size_t jointCount = skeleton.joints.size();
        const std::vector<int32_t> topo = ComputeTopologicalOrder(skeleton);
        const std::vector<glm::mat4> bindGlobals = ComputeBindGlobals(skeleton, topo);

        // Build child lists for bone segment length / direction estimation
        std::vector<std::vector<int32_t>> children(jointCount);
        for (size_t i = 0; i < jointCount; ++i)
        {
            const int32_t p = skeleton.joints[i].parentJointId;
            if (p >= 0 && p < static_cast<int32_t>(jointCount))
                children[static_cast<size_t>(p)].push_back(static_cast<int32_t>(i));
        }

        auto isExcludedJoint = [](const std::string &lower) -> bool
        {
            return ContainsAny(lower, {
                "thumb", "index", "middle", "ring", "pinky", "finger",
                "toe", "eye", "jaw", "headtop", "_end", "nub", "twist", "armature", "ik_"
            });
        };

        auto isHumanoidMatch = [&](const std::string &lower, HumanoidSlot &outSlot) -> bool
        {
            // Order matters: check more specific names before general ones
            if (ContainsAny(lower, { "hips", "pelvis" }))
            {
                outSlot = { -1, 0.18f, 35.0f, -25.0f, 25.0f, 0.12f };
                return true;
            }
            if (ContainsAny(lower, { "spine2", "chest", "upperchest" }))
            {
                outSlot = { -1, 0.16f, 30.0f, -25.0f, 25.0f, 0.12f };
                return true;
            }
            if (lower.find("spine") != std::string::npos && lower.find("spine1") == std::string::npos && lower.find("spine2") == std::string::npos)
            {
                outSlot = { -1, 0.14f, 25.0f, -20.0f, 20.0f, 0.11f };
                return true;
            }
            if (lower.find("head") != std::string::npos)
            {
                outSlot = { -1, 0.08f, 35.0f, -35.0f, 35.0f, 0.09f };
                return true;
            }
            if (ContainsAny(lower, { "leftforearm", "leftlowerarm", "l_forearm" }))
            {
                outSlot = { -1, 0.04f, 65.0f, -25.0f, 25.0f, 0.045f };
                return true;
            }
            if (ContainsAny(lower, { "rightforearm", "rightlowerarm", "r_forearm" }))
            {
                outSlot = { -1, 0.04f, 65.0f, -25.0f, 25.0f, 0.045f };
                return true;
            }
            if (ContainsAny(lower, { "leftarm", "leftupperarm", "l_upperarm" }) && lower.find("fore") == std::string::npos)
            {
                outSlot = { -1, 0.06f, 75.0f, -45.0f, 45.0f, 0.05f };
                return true;
            }
            if (ContainsAny(lower, { "rightarm", "rightupperarm", "r_upperarm" }) && lower.find("fore") == std::string::npos)
            {
                outSlot = { -1, 0.06f, 75.0f, -45.0f, 45.0f, 0.05f };
                return true;
            }
            if (ContainsAny(lower, { "leftupleg", "leftthigh", "l_thigh" }))
            {
                outSlot = { -1, 0.10f, 65.0f, -30.0f, 30.0f, 0.065f };
                return true;
            }
            if (ContainsAny(lower, { "rightupleg", "rightthigh", "r_thigh" }))
            {
                outSlot = { -1, 0.10f, 65.0f, -30.0f, 30.0f, 0.065f };
                return true;
            }
            if (ContainsAny(lower, { "leftleg", "leftshin", "leftcalf", "l_calf" }) && lower.find("upleg") == std::string::npos)
            {
                outSlot = { -1, 0.06f, 60.0f, -15.0f, 15.0f, 0.055f };
                return true;
            }
            if (ContainsAny(lower, { "rightleg", "rightshin", "rightcalf", "r_calf" }) && lower.find("upleg") == std::string::npos)
            {
                outSlot = { -1, 0.06f, 60.0f, -15.0f, 15.0f, 0.055f };
                return true;
            }
            if (ContainsAny(lower, { "leftfoot", "l_foot" }))
            {
                outSlot = { -1, 0.02f, 35.0f, -15.0f, 15.0f, 0.045f };
                return true;
            }
            if (ContainsAny(lower, { "rightfoot", "r_foot" }))
            {
                outSlot = { -1, 0.02f, 35.0f, -15.0f, 15.0f, 0.045f };
                return true;
            }
            return false;
        };

        std::vector<HumanoidSlot> selectedSlots;
        for (int32_t jIdx : topo)
        {
            const Joint &j = skeleton.joints[static_cast<size_t>(jIdx)];
            const std::string lower = ToLowerCopy(j.name);
            if (isExcludedJoint(lower))
                continue;

            HumanoidSlot slot;
            if (isHumanoidMatch(lower, slot))
            {
                slot.jointIndex = jIdx;
                selectedSlots.push_back(slot);
            }
        }

        // Generic non-humanoid fallback: pick up to 16 structural bones (skip wrapper root with 0 offset / fingers)
        if (selectedSlots.size() < 3)
        {
            selectedSlots.clear();
            for (int32_t jIdx : topo)
            {
                const Joint &j = skeleton.joints[static_cast<size_t>(jIdx)];
                const std::string lower = ToLowerCopy(j.name);
                if (isExcludedJoint(lower))
                    continue;
                if (children[static_cast<size_t>(jIdx)].empty() && j.parentJointId < 0)
                    continue;

                HumanoidSlot slot;
                slot.jointIndex = jIdx;
                slot.massWeight = 1.0f;
                slot.swingConeDeg = 45.0f;
                slot.twistMinDeg = -30.0f;
                slot.twistMaxDeg = 30.0f;
                slot.minRadius = 0.05f;
                selectedSlots.push_back(slot);
                if (selectedSlots.size() >= 16)
                    break;
            }
        }

        if (selectedSlots.empty())
            return configs;

        float totalWeight = 0.0f;
        for (const auto &s : selectedSlots)
            totalWeight += s.massWeight;
        totalWeight = std::max(totalWeight, 0.001f);

        const float safeTotalMass = std::max(1.0f, totalMass);

        for (const auto &slot : selectedSlots)
        {
            const Joint &j = skeleton.joints[static_cast<size_t>(slot.jointIndex)];
            const glm::mat4 &jGlobal = bindGlobals[static_cast<size_t>(slot.jointIndex)];
            const glm::mat4 invJGlobal = glm::inverse(jGlobal);

            // Find representative child to size and orient the bone collider along the segment
            glm::vec3 childLocalPos(0.0f, 0.18f, 0.0f);
            float bestLen = 0.0f;
            for (int32_t cIdx : children[static_cast<size_t>(slot.jointIndex)])
            {
                const glm::vec3 cWorld = glm::vec3(bindGlobals[static_cast<size_t>(cIdx)][3]);
                const glm::vec3 cLocal = glm::vec3(invJGlobal * glm::vec4(cWorld, 1.0f));
                const float len = glm::length(cLocal);
                if (len > bestLen)
                {
                    bestLen = len;
                    childLocalPos = cLocal;
                }
            }

            if (bestLen < 0.04f)
            {
                bestLen = 0.16f;
                childLocalPos = glm::vec3(0.0f, 0.16f, 0.0f);
            }

            const float segHalfLen = glm::clamp(bestLen * 0.36f, 0.04f, 0.24f);
            const float radius = glm::clamp(std::max(slot.minRadius, bestLen * 0.22f), 0.035f, 0.16f);

            // Fit box half-extents tightly around the dominant bone axis so adjacent limbs don't overlap
            const glm::vec3 absDir = glm::abs(glm::normalize(childLocalPos));
            glm::vec3 halfExtents(radius);
            if (absDir.y >= absDir.x && absDir.y >= absDir.z)
                halfExtents = glm::vec3(radius, segHalfLen, radius);
            else if (absDir.x >= absDir.y && absDir.x >= absDir.z)
                halfExtents = glm::vec3(segHalfLen, radius, radius);
            else
                halfExtents = glm::vec3(radius, radius, segHalfLen);

            RagdollBoneConfig cfg;
            cfg.jointIndex = slot.jointIndex;
            cfg.jointName = j.name;
            cfg.halfExtents = halfExtents;
            cfg.colliderOffset = childLocalPos * 0.5f;
            cfg.useCapsule = false;
            cfg.capsuleRadius = radius;
            cfg.capsuleHalfHeight = segHalfLen;
            cfg.mass = std::max(0.5f, safeTotalMass * (slot.massWeight / totalWeight));
            cfg.swingConeDeg = slot.swingConeDeg;
            cfg.twistMinDeg = slot.twistMinDeg;
            cfg.twistMaxDeg = slot.twistMaxDeg;
            cfg.jointFriction = 2.5f;
            configs.push_back(std::move(cfg));
        }

        return configs;
    }

    bool RagdollInstance::Build(
        physics::Physics3D *physics,
        const Skeleton &skeleton,
        const std::vector<RagdollBoneConfig> &bones,
        const glm::mat4 &entityWorldMatrix,
        const std::vector<glm::mat4> &initialGlobalPoses,
        uint64_t ownerUserData,
        uint32_t physicsLayer,
        float totalMass)
    {
        Destroy();
        if (!physics || skeleton.joints.empty())
            return false;

        m_Physics = physics;
        m_TopoOrder = ComputeTopologicalOrder(skeleton);
        m_BindLocalTransforms.resize(skeleton.joints.size());
        for (size_t i = 0; i < skeleton.joints.size(); ++i)
        {
            m_BindLocalTransforms[i] = skeleton.joints[i].localTransform;
        }
        const std::vector<glm::mat4> bindGlobals = ComputeBindGlobals(skeleton, m_TopoOrder);

        const auto activeBones = bones.empty() ? AutoGenerateBoneConfigs(skeleton, totalMass) : bones;
        if (activeBones.empty())
            return false;

        glm::vec3 entityPos, entityScale;
        glm::quat entityRot;
        DecomposeMatrixSafe(entityWorldMatrix, entityPos, entityRot, entityScale);
        const glm::vec3 absEntityScale = glm::max(glm::abs(entityScale), glm::vec3(1e-4f));

        const uint32_t ragdollGroupId = s_NextRagdollGroupId.fetch_add(1u, std::memory_order_relaxed);

        // Resolve joint indices upfront so joint creation never misses name-mapped bones
        std::vector<RagdollBoneConfig> resolvedBones;
        resolvedBones.reserve(activeBones.size());
        for (const RagdollBoneConfig &srcCfg : activeBones)
        {
            RagdollBoneConfig cfg = srcCfg;
            if (cfg.jointIndex < 0 && !cfg.jointName.empty())
            {
                if (auto it = skeleton.nameToJointMap.find(cfg.jointName); it != skeleton.nameToJointMap.end())
                    cfg.jointIndex = it->second;
            }
            if (cfg.jointIndex < 0 || cfg.jointIndex >= static_cast<int32_t>(skeleton.joints.size()))
                continue;
            resolvedBones.push_back(std::move(cfg));
        }

        if (resolvedBones.empty())
            return false;

        std::unordered_map<int32_t, Ref<physics::PhysicsDynamicActor>> jointToBody;
        std::unordered_map<int32_t, physics::TransformDesc> jointToTransform;

        for (const RagdollBoneConfig &cfg : resolvedBones)
        {
            const int32_t jIdx = cfg.jointIndex;
            const glm::mat4 modelPose = (jIdx < static_cast<int32_t>(initialGlobalPoses.size()))
                ? initialGlobalPoses[static_cast<size_t>(jIdx)]
                : bindGlobals[static_cast<size_t>(jIdx)];

            glm::vec3 modelPos, modelScale;
            glm::quat modelRot;
            DecomposeMatrixSafe(modelPose, modelPos, modelRot, modelScale);

            const glm::mat4 worldPose = entityWorldMatrix * modelPose;
            glm::vec3 worldPos, worldScale;
            glm::quat worldRot;
            DecomposeMatrixSafe(worldPose, worldPos, worldRot, worldScale);

            const glm::vec3 combinedScale = absEntityScale * glm::max(glm::abs(modelScale), glm::vec3(1e-4f));
            const glm::vec3 scaledHalfExtents = glm::max(cfg.halfExtents * combinedScale, glm::vec3(0.02f));
            const glm::vec3 scaledOffset = cfg.colliderOffset * combinedScale;

            Ref<physics::PhysicsCollider> collider;
            if (cfg.useCapsule)
            {
                const float rScale = std::max({ combinedScale.x, combinedScale.z, 1e-4f });
                physics::CapsuleColliderDesc capDesc;
                capDesc.center = scaledOffset;
                capDesc.radius = std::max(0.02f, cfg.capsuleRadius * rScale);
                capDesc.halfHeight = std::max(0.02f, cfg.capsuleHalfHeight * combinedScale.y);
                collider = physics->CreateCapsuleCollider(capDesc);
            }
            else
            {
                physics::BoxColliderDesc boxDesc;
                boxDesc.center = scaledOffset;
                boxDesc.halfExtents = scaledHalfExtents;
                collider = physics->CreateBoxCollider(boxDesc);
            }

            physics::RigidBodyDesc rbDesc;
            rbDesc.bodyType = physics::BodyType::Dynamic;
            rbDesc.layer = physicsLayer;
            rbDesc.collisionGroupId = ragdollGroupId;
            rbDesc.mass = std::max(0.25f, cfg.mass);
            rbDesc.linearDamping = 0.25f;
            rbDesc.angularDamping = 0.6f;
            rbDesc.friction = 0.6f;
            rbDesc.restitution = 0.05f;

            physics::PhysicsTransformData xform;
            xform.position = worldPos;
            xform.rotation = worldRot;

            if (Ref<physics::PhysicsDynamicActor> body = physics->CreateDynamicBody(rbDesc, xform, ownerUserData, collider))
            {
                BoneBodyEntry entry;
                entry.jointIndex = jIdx;
                entry.modelScale = modelScale;
                entry.localColliderOffset = scaledOffset;
                entry.worldColliderHalfExtents = scaledHalfExtents;
                entry.body = body;
                const std::string lowerName = ToLowerCopy(skeleton.joints[static_cast<size_t>(jIdx)].name);
                if (m_HipsBodyIndex < 0 && ContainsAny(lowerName, { "hips", "pelvis" }))
                {
                    m_HipsBodyIndex = static_cast<int32_t>(m_Bodies.size());
                    const glm::vec3 entityForward = glm::normalize(entityRot * glm::vec3(0.0f, 0.0f, 1.0f));
                    m_HipsLocalForward = glm::normalize(glm::inverse(worldRot) * entityForward);
                }
                m_Bodies.push_back(std::move(entry));

                jointToBody[jIdx] = body;
                jointToTransform[jIdx] = { worldPos, worldRot, glm::vec3(1.0f) };
            }
        }

        if (m_HipsBodyIndex < 0 && !m_Bodies.empty())
        {
            m_HipsBodyIndex = 0;
            const glm::quat hipsRot = glm::normalize(m_Bodies[0].body->GetRotation());
            const glm::vec3 entityForward = glm::normalize(entityRot * glm::vec3(0.0f, 0.0f, 1.0f));
            m_HipsLocalForward = glm::normalize(glm::inverse(hipsRot) * entityForward);
        }
        m_SettledTimer = 0.0f;

        // Link child ragdoll bones to nearest simulated ancestor via SwingTwist joints aligned along the bone
        for (const RagdollBoneConfig &cfg : resolvedBones)
        {
            auto childIt = jointToBody.find(cfg.jointIndex);
            if (childIt == jointToBody.end())
                continue;

            int32_t ancestor = skeleton.joints[static_cast<size_t>(cfg.jointIndex)].parentJointId;
            while (ancestor >= 0 && ancestor < static_cast<int32_t>(skeleton.joints.size()))
            {
                if (auto parentIt = jointToBody.find(ancestor); parentIt != jointToBody.end())
                {
                    const glm::vec3 parentPos = jointToTransform[ancestor].position;
                    const glm::vec3 childPos = jointToTransform[cfg.jointIndex].position;
                    const glm::vec3 childAxisFallback = jointToTransform[cfg.jointIndex].rotation * glm::vec3(0.0f, 1.0f, 0.0f);
                    const glm::vec3 rawDir = (glm::length2(childPos - parentPos) > 1e-6f) ? (childPos - parentPos) : childAxisFallback;

                    glm::vec3 twistAxis, planeAxis;
                    BuildOrthonormalFrame(rawDir, twistAxis, planeAxis);

                    physics::JointDesc jDesc;
                    jDesc.type = physics::JointType::SwingTwist;
                    jDesc.space = physics::JointSpace::World;
                    jDesc.autoConfigureConnected = false;
                    jDesc.localAnchorA = childPos;
                    jDesc.localAnchorB = childPos;
                    jDesc.localAxisA = twistAxis;
                    jDesc.localAxisB = twistAxis;
                    jDesc.localNormalA = planeAxis;
                    jDesc.localNormalB = planeAxis;
                    jDesc.halfConeAngle = cfg.swingConeDeg;
                    jDesc.planeHalfConeAngle = cfg.swingConeDeg;
                    jDesc.twistMinAngle = cfg.twistMinDeg;
                    jDesc.twistMaxAngle = cfg.twistMaxDeg;
                    jDesc.maxFriction = cfg.jointFriction;

                    if (auto joint = physics->CreateJoint(
                        jDesc, ownerUserData,
                        parentIt->second, nullptr, jointToTransform[ancestor],
                        childIt->second, nullptr, jointToTransform[cfg.jointIndex]))
                    {
                        m_Joints.push_back(joint);
                    }
                    break;
                }
                ancestor = skeleton.joints[static_cast<size_t>(ancestor)].parentJointId;
            }
        }

        return !m_Bodies.empty();
    }

    void RagdollInstance::Destroy()
    {
        if (m_Physics)
        {
            for (auto &j : m_Joints)
                if (j) m_Physics->DestroyJoint(j);
            for (auto &b : m_Bodies)
                if (b.body) m_Physics->DestroyDynamicBody(b.body);
        }
        m_Joints.clear();
        m_Bodies.clear();
        m_BindLocalTransforms.clear();
        m_TopoOrder.clear();
        m_HipsBodyIndex = -1;
        m_HipsLocalForward = glm::vec3(0.0f, 0.0f, 1.0f);
        m_SettledTimer = 0.0f;
        m_Physics = nullptr;
    }

    void RagdollInstance::SyncToSkeleton(
        const Skeleton &skeleton,
        const glm::mat4 &entityWorldMatrix,
        std::vector<glm::mat4> &inOutGlobalPoses,
        std::vector<glm::mat4> &outFinalTransforms,
        float blendWeight) const
    {
        if (m_Bodies.empty() || skeleton.joints.empty())
            return;

        const size_t jointCount = skeleton.joints.size();
        const float w = glm::clamp(blendWeight, 0.0f, 1.0f);

        // At weight 0, return pure animated pose without touching simulated bones.
        if (w <= 0.0001f)
        {
            if (inOutGlobalPoses.size() == jointCount)
            {
                outFinalTransforms.resize(jointCount);
                for (size_t i = 0; i < jointCount; ++i)
                    outFinalTransforms[i] = inOutGlobalPoses[i] * skeleton.joints[i].inverseBindPose;
            }
            return;
        }

        const std::vector<int32_t> localTopo = m_TopoOrder.empty() ? ComputeTopologicalOrder(skeleton) : m_TopoOrder;

        // Preserve relative local poses for unmapped/child joints (e.g. fingers, toes, intermediate spine)
        const bool hadValidGlobals = (inOutGlobalPoses.size() == jointCount);
        std::vector<glm::mat4> localPoses(jointCount, glm::mat4(1.0f));
        for (size_t i = 0; i < jointCount; ++i)
        {
            const int32_t p = skeleton.joints[i].parentJointId;
            if (hadValidGlobals && p >= 0 && p < static_cast<int32_t>(jointCount))
                localPoses[i] = glm::inverse(inOutGlobalPoses[static_cast<size_t>(p)]) * inOutGlobalPoses[i];
            else if (i < m_BindLocalTransforms.size())
                localPoses[i] = m_BindLocalTransforms[i];
            else
                localPoses[i] = skeleton.joints[i].localTransform;
        }

        if (!hadValidGlobals)
        {
            inOutGlobalPoses.resize(jointCount, glm::mat4(1.0f));
            for (int32_t idx : localTopo)
            {
                const int32_t p = skeleton.joints[static_cast<size_t>(idx)].parentJointId;
                if (p >= 0 && p < static_cast<int32_t>(jointCount))
                    inOutGlobalPoses[static_cast<size_t>(idx)] = inOutGlobalPoses[static_cast<size_t>(p)] * localPoses[static_cast<size_t>(idx)];
                else
                    inOutGlobalPoses[static_cast<size_t>(idx)] = localPoses[static_cast<size_t>(idx)];
            }
        }

        glm::vec3 entityPos, entityScale;
        glm::quat entityRot;
        DecomposeMatrixSafe(entityWorldMatrix, entityPos, entityRot, entityScale);
        const glm::quat invEntityRot = glm::inverse(entityRot);
        const glm::mat4 invEntityWorld = glm::inverse(entityWorldMatrix);

        std::vector<uint8_t> isSimulated(jointCount, 0);
        for (const auto &entry : m_Bodies)
        {
            if (!entry.body || entry.jointIndex < 0 || entry.jointIndex >= static_cast<int32_t>(jointCount))
                continue;

            const size_t jIdx = static_cast<size_t>(entry.jointIndex);
            const glm::vec3 worldPos = entry.body->GetPosition();
            const glm::quat worldRot = glm::normalize(entry.body->GetRotation());

            const glm::vec3 modelPos = glm::vec3(invEntityWorld * glm::vec4(worldPos, 1.0f));
            glm::quat modelRot = glm::normalize(invEntityRot * worldRot);

            if (w >= 0.999f)
            {
                inOutGlobalPoses[jIdx] = glm::translate(glm::mat4(1.0f), modelPos)
                    * glm::toMat4(modelRot)
                    * glm::scale(glm::mat4(1.0f), entry.modelScale);
            }
            else
            {
                glm::vec3 pA, sA;
                glm::quat qA;
                DecomposeMatrixSafe(inOutGlobalPoses[jIdx], pA, qA, sA);
                if (glm::dot(qA, modelRot) < 0.0f)
                    modelRot = -modelRot;

                const glm::vec3 blendedP = glm::mix(pA, modelPos, w);
                const glm::quat blendedQ = glm::normalize(glm::slerp(qA, modelRot, w));
                const glm::vec3 blendedS = glm::mix(sA, entry.modelScale, w);
                inOutGlobalPoses[jIdx] = glm::translate(glm::mat4(1.0f), blendedP)
                    * glm::toMat4(blendedQ)
                    * glm::scale(glm::mat4(1.0f), blendedS);
            }
            isSimulated[jIdx] = 1;
        }

        // Propagate simulated parent transforms down to all unmapped child joints (fingers, toes, unmapped spine)
        for (int32_t idx : localTopo)
        {
            const size_t i = static_cast<size_t>(idx);
            if (isSimulated[i])
                continue;

            const int32_t p = skeleton.joints[i].parentJointId;
            if (p >= 0 && p < static_cast<int32_t>(jointCount))
            {
                inOutGlobalPoses[i] = inOutGlobalPoses[static_cast<size_t>(p)] * localPoses[i];
            }
        }

        outFinalTransforms.resize(jointCount);
        for (size_t i = 0; i < jointCount; ++i)
        {
            outFinalTransforms[i] = inOutGlobalPoses[i] * skeleton.joints[i].inverseBindPose;
        }
    }

    void RagdollInstance::AddImpulse(const glm::vec3 &impulse, int32_t jointIndex)
    {
        for (auto &entry : m_Bodies)
        {
            if (!entry.body)
                continue;
            if (jointIndex < 0 || entry.jointIndex == jointIndex)
            {
                entry.body->AddImpulse(impulse);
                if (jointIndex >= 0)
                    break;
            }
        }
    }

    int32_t RagdollInstance::FindNearestJointIndex(const glm::vec3 &worldPos) const
    {
        if (m_Bodies.empty())
            return -1;

        int32_t bestJoint = -1;
        float bestDistSq = std::numeric_limits<float>::infinity();
        for (const auto &entry : m_Bodies)
        {
            if (!entry.body)
                continue;
            const glm::quat rot = glm::normalize(entry.body->GetRotation());
            const glm::vec3 center = entry.body->GetPosition() + rot * entry.localColliderOffset;
            const glm::vec3 d = center - worldPos;
            const float distSq = glm::dot(d, d);
            if (distSq < bestDistSq)
            {
                bestDistSq = distSq;
                bestJoint = entry.jointIndex;
            }
        }
        return bestJoint;
    }

    bool RagdollInstance::AddImpulseAtPosition(const glm::vec3 &impulse, const glm::vec3 &worldPos)
    {
        const int32_t nearestJoint = FindNearestJointIndex(worldPos);
        if (nearestJoint < 0)
            return false;

        for (auto &entry : m_Bodies)
        {
            if (entry.body && entry.jointIndex == nearestJoint)
            {
                entry.body->AddImpulseAtPosition(impulse, worldPos);
                m_SettledTimer = 0.0f;
                return true;
            }
        }
        return false;
    }

    glm::mat4 RagdollInstance::GetHipsWorldTransform() const
    {
        if (m_Bodies.empty())
            return glm::mat4(1.0f);

        const int32_t idx = (m_HipsBodyIndex >= 0 && m_HipsBodyIndex < static_cast<int32_t>(m_Bodies.size())) ? m_HipsBodyIndex : 0;
        const auto &entry = m_Bodies[static_cast<size_t>(idx)];
        if (!entry.body)
            return glm::mat4(1.0f);

        const glm::vec3 pos = entry.body->GetPosition();
        const glm::quat rot = glm::normalize(entry.body->GetRotation());
        return glm::translate(glm::mat4(1.0f), pos) * glm::toMat4(rot);
    }

    glm::vec3 RagdollInstance::GetHipsWorldPosition() const
    {
        return glm::vec3(GetHipsWorldTransform()[3]);
    }

    float RagdollInstance::GetAverageSpeed() const
    {
        if (m_Bodies.empty())
            return 0.0f;

        float total = 0.0f;
        size_t count = 0;
        for (const auto &entry : m_Bodies)
        {
            if (!entry.body)
                continue;
            total += glm::length(entry.body->GetLinearVelocity());
            ++count;
        }
        return count > 0 ? (total / static_cast<float>(count)) : 0.0f;
    }

    void RagdollInstance::UpdateSettlement(float deltaTime, float speedThreshold)
    {
        if (m_Bodies.empty())
        {
            m_SettledTimer = 0.0f;
            return;
        }
        if (GetAverageSpeed() <= speedThreshold)
            m_SettledTimer += std::max(0.0f, deltaTime);
        else
            m_SettledTimer = 0.0f;
    }

    bool RagdollInstance::IsSettled(float speedThreshold, float settledTime) const
    {
        return IsActive() && GetAverageSpeed() <= speedThreshold && m_SettledTimer >= settledTime;
    }

    bool RagdollInstance::IsFaceUp() const
    {
        if (m_Bodies.empty())
            return true;

        const int32_t idx = (m_HipsBodyIndex >= 0 && m_HipsBodyIndex < static_cast<int32_t>(m_Bodies.size())) ? m_HipsBodyIndex : 0;
        const auto &entry = m_Bodies[static_cast<size_t>(idx)];
        if (!entry.body)
            return true;

        const glm::quat hipsWorldRot = glm::normalize(entry.body->GetRotation());
        const glm::vec3 worldForward = hipsWorldRot * m_HipsLocalForward;
        return glm::dot(worldForward, glm::vec3(0.0f, 1.0f, 0.0f)) > 0.0f;
    }

    AABB RagdollInstance::ComputeWorldAABB() const
    {
        if (m_Bodies.empty())
            return {};

        glm::vec3 bMin(std::numeric_limits<float>::max());
        glm::vec3 bMax(-std::numeric_limits<float>::max());
        for (const auto &entry : m_Bodies)
        {
            if (!entry.body)
                continue;
            const glm::vec3 pos = entry.body->GetPosition();
            const float pad = glm::length(entry.worldColliderHalfExtents) + 0.15f;
            bMin = glm::min(bMin, pos - glm::vec3(pad));
            bMax = glm::max(bMax, pos + glm::vec3(pad));
        }
        return AABB::FromMinMax(bMin, bMax);
    }

    void RagdollInstance::DrawDebug(DebugRenderer &dbg) const
    {
        const glm::vec4 color(0.95f, 0.45f, 0.15f, 0.9f);
        for (const auto &entry : m_Bodies)
        {
            if (!entry.body)
                continue;
            const glm::vec3 pos = entry.body->GetPosition();
            const glm::quat rot = glm::normalize(entry.body->GetRotation());
            dbg.DrawBox(pos + rot * entry.localColliderOffset, entry.worldColliderHalfExtents, rot, color);
        }
    }
}
