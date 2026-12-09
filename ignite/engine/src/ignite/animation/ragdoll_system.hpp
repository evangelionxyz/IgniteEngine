// Copyright (c) 2026 Evangelion Manuhutu
#pragma once
#ifndef IGN_RAGDOLL_SYSTEM_HPP
#define IGN_RAGDOLL_SYSTEM_HPP

#include "ignite/core/base.hpp"
#include "ignite/core/types.hpp"
#include "ignite/animation/skeleton.hpp"
#include "ignite/physics/3d/physics_3d.hpp"

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <cstdint>
#include <string>
#include <vector>

namespace ignite
{
    struct RagdollBoneConfig
    {
        int32_t jointIndex = -1;
        std::string jointName;
        glm::vec3 halfExtents = glm::vec3(0.08f, 0.16f, 0.08f);
        float mass = 5.0f;
        float swingConeDeg = 45.0f;
        float twistMinDeg = -30.0f;
        float twistMaxDeg = 30.0f;
    };

    class IGN_API RagdollInstance
    {
    public:
        RagdollInstance() = default;
        ~RagdollInstance();

        // Build ragdoll bodies + SwingTwist joints for mapped joints using the active Physics3D world.
        bool Build(
            physics::Physics3D *physics,
            const Skeleton &skeleton,
            const std::vector<RagdollBoneConfig> &bones,
            const glm::mat4 &entityWorldMatrix,
            const std::vector<glm::mat4> &initialGlobalPoses,
            uint64_t ownerUserData,
            uint32_t physicsLayer = 0);

        void Destroy();

        // Read simulated body transforms and blend them into model-space globalPoses + skinning finalTransforms.
        void SyncToSkeleton(
            const Skeleton &skeleton,
            const glm::mat4 &entityWorldMatrix,
            std::vector<glm::mat4> &inOutGlobalPoses,
            std::vector<glm::mat4> &outFinalTransforms,
            float blendWeight = 1.0f) const;

        // Apply impulse to a ragdoll bone body (or root body if jointIndex < 0)
        void AddImpulse(const glm::vec3 &impulse, int32_t jointIndex = -1);

        bool IsActive() const { return !m_Bodies.empty(); }
        size_t GetBodyCount() const { return m_Bodies.size(); }

        // Helper to generate sensible default humanoid/generic bone configs from a Skeleton
        static std::vector<RagdollBoneConfig> AutoGenerateBoneConfigs(const Skeleton &skeleton, float totalMass = 70.0f);

    private:
        struct BoneBodyEntry
        {
            int32_t jointIndex = -1;
            Ref<physics::PhysicsDynamicActor> body;
        };

        physics::Physics3D *m_Physics = nullptr;
        std::vector<BoneBodyEntry> m_Bodies;
        std::vector<Ref<physics::PhysicsJoint>> m_Joints;
    };
}

#endif
