// Copyright (c) 2026 Evangelion Manuhutu

#include "ignite_pch.hpp"
#include "ragdoll_system.hpp"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtx/matrix_decompose.hpp>
#include <glm/gtx/quaternion.hpp>
#include <algorithm>
#include <unordered_map>

namespace ignite
{
    RagdollInstance::~RagdollInstance()
    {
        Destroy();
    }

    std::vector<RagdollBoneConfig> RagdollInstance::AutoGenerateBoneConfigs(const Skeleton &skeleton, float totalMass)
    {
        std::vector<RagdollBoneConfig> configs;
        if (skeleton.joints.empty())
            return configs;

        const float perBoneMass = std::max(0.5f, totalMass / static_cast<float>(std::min<size_t>(skeleton.joints.size(), 16)));
        for (const Joint &j : skeleton.joints)
        {
            if (configs.size() >= 16)
                break;

            RagdollBoneConfig cfg;
            cfg.jointIndex = j.id;
            cfg.jointName = j.name;
            cfg.mass = perBoneMass;
            cfg.halfExtents = glm::vec3(0.08f, 0.14f, 0.08f);
            cfg.swingConeDeg = 45.0f;
            cfg.twistMinDeg = -30.0f;
            cfg.twistMaxDeg = 30.0f;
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
        uint32_t physicsLayer)
    {
        Destroy();
        if (!physics || skeleton.joints.empty())
            return false;

        m_Physics = physics;
        const auto activeBones = bones.empty() ? AutoGenerateBoneConfigs(skeleton) : bones;
        if (activeBones.empty())
            return false;

        std::unordered_map<int32_t, Ref<physics::PhysicsDynamicActor>> jointToBody;
        std::unordered_map<int32_t, physics::TransformDesc> jointToTransform;

        for (const RagdollBoneConfig &cfg : activeBones)
        {
            int32_t jIdx = cfg.jointIndex;
            if (jIdx < 0 && !cfg.jointName.empty())
            {
                if (auto it = skeleton.nameToJointMap.find(cfg.jointName); it != skeleton.nameToJointMap.end())
                    jIdx = it->second;
            }
            if (jIdx < 0 || jIdx >= static_cast<int32_t>(skeleton.joints.size()))
                continue;

            const glm::mat4 modelPose = (jIdx < static_cast<int32_t>(initialGlobalPoses.size()))
                ? initialGlobalPoses[static_cast<size_t>(jIdx)]
                : skeleton.joints[static_cast<size_t>(jIdx)].globalTransform;
            const glm::mat4 worldPose = entityWorldMatrix * modelPose;

            glm::vec3 scale, translation, skew;
            glm::vec4 perspective;
            glm::quat rotation;
            if (!glm::decompose(worldPose, scale, rotation, translation, skew, perspective))
            {
                translation = glm::vec3(worldPose[3]);
                rotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
            }
            rotation = glm::normalize(rotation);

            physics::BoxColliderDesc boxDesc;
            boxDesc.halfExtents = glm::max(cfg.halfExtents, glm::vec3(0.02f));
            Ref<physics::PhysicsCollider> collider = physics->CreateBoxCollider(boxDesc);

            physics::RigidBodyDesc rbDesc;
            rbDesc.bodyType = physics::BodyType::Dynamic;
            rbDesc.layer = physicsLayer;
            rbDesc.mass = std::max(0.25f, cfg.mass);
            rbDesc.linearDamping = 0.2f;
            rbDesc.angularDamping = 0.4f;
            rbDesc.friction = 0.5f;

            physics::PhysicsTransformData xform;
            xform.position = translation;
            xform.rotation = rotation;

            if (Ref<physics::PhysicsDynamicActor> body = physics->CreateDynamicBody(rbDesc, xform, ownerUserData, collider))
            {
                m_Bodies.push_back({ jIdx, body });
                jointToBody[jIdx] = body;
                jointToTransform[jIdx] = { translation, rotation, glm::vec3(1.0f) };
            }
        }

        // Link child ragdoll bones to nearest simulated ancestor via SwingTwist joints
        for (const RagdollBoneConfig &cfg : activeBones)
        {
            auto childIt = jointToBody.find(cfg.jointIndex);
            if (childIt == jointToBody.end())
                continue;

            int32_t ancestor = skeleton.joints[static_cast<size_t>(cfg.jointIndex)].parentJointId;
            while (ancestor >= 0 && ancestor < static_cast<int32_t>(skeleton.joints.size()))
            {
                if (auto parentIt = jointToBody.find(ancestor); parentIt != jointToBody.end())
                {
                    physics::JointDesc jDesc;
                    jDesc.type = physics::JointType::SwingTwist;
                    jDesc.space = physics::JointSpace::World;
                    jDesc.autoConfigureConnected = false;
                    jDesc.localAnchorA = jointToTransform[cfg.jointIndex].position;
                    jDesc.localAnchorB = jointToTransform[cfg.jointIndex].position;
                    jDesc.halfConeAngle = cfg.swingConeDeg;
                    jDesc.planeHalfConeAngle = cfg.swingConeDeg;
                    jDesc.twistMinAngle = cfg.twistMinDeg;
                    jDesc.twistMaxAngle = cfg.twistMaxDeg;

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

        const float w = glm::clamp(blendWeight, 0.0f, 1.0f);
        if (inOutGlobalPoses.size() != skeleton.joints.size())
        {
            inOutGlobalPoses.resize(skeleton.joints.size(), glm::mat4(1.0f));
        }

        const glm::mat4 invEntityWorld = glm::inverse(entityWorldMatrix);
        for (const auto &entry : m_Bodies)
        {
            if (!entry.body || entry.jointIndex < 0 || entry.jointIndex >= static_cast<int32_t>(inOutGlobalPoses.size()))
                continue;

            const glm::vec3 worldPos = entry.body->GetPosition();
            const glm::quat worldRot = glm::normalize(entry.body->GetRotation());
            const glm::mat4 bodyWorld = glm::translate(glm::mat4(1.0f), worldPos) * glm::toMat4(worldRot);
            const glm::mat4 bodyModel = invEntityWorld * bodyWorld;

            if (w >= 0.999f)
            {
                inOutGlobalPoses[static_cast<size_t>(entry.jointIndex)] = bodyModel;
            }
            else
            {
                const glm::mat4 &animMat = inOutGlobalPoses[static_cast<size_t>(entry.jointIndex)];
                const glm::vec3 pA = glm::vec3(animMat[3]);
                const glm::vec3 pB = glm::vec3(bodyModel[3]);
                const glm::quat qA = glm::quat_cast(animMat);
                const glm::quat qB = glm::quat_cast(bodyModel);
                inOutGlobalPoses[static_cast<size_t>(entry.jointIndex)] =
                    glm::translate(glm::mat4(1.0f), glm::mix(pA, pB, w)) * glm::toMat4(glm::slerp(qA, qB, w));
            }
        }

        outFinalTransforms.resize(skeleton.joints.size());
        for (size_t i = 0; i < skeleton.joints.size(); ++i)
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
}
