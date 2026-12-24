// Copyright (c) 2026 Evangelion Manuhutu
#pragma once
#ifndef IGN_RAGDOLL_SYSTEM_HPP
#define IGN_RAGDOLL_SYSTEM_HPP

#include "ignite/core/base.hpp"
#include "ignite/core/types.hpp"
#include "ignite/animation/skeleton.hpp"
#include "ignite/math/aabb.hpp"
#include "ignite/physics/3d/physics_3d.hpp"

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <cstdint>
#include <string>
#include <vector>

namespace ignite
{
    class DebugRenderer;

    struct RagdollBoneConfig
    {
        int32_t jointIndex = -1;
        std::string jointName;
        glm::vec3 halfExtents = glm::vec3(0.08f, 0.16f, 0.08f);
        glm::vec3 colliderOffset = glm::vec3(0.0f);
        bool useCapsule = false;
        float capsuleRadius = 0.06f;
        float capsuleHalfHeight = 0.10f;
        float mass = 5.0f;
        float swingConeDeg = 45.0f;
        float twistMinDeg = -30.0f;
        float twistMaxDeg = 30.0f;
        float jointFriction = 2.0f;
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
            uint32_t physicsLayer = 0,
            float totalMass = 70.0f);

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

        // Localized weapon-hit impulse helpers
        int32_t FindNearestJointIndex(const glm::vec3 &worldPos) const;
        bool AddImpulseAtPosition(const glm::vec3 &impulse, const glm::vec3 &worldPos);

        // Recovery & settlement helpers
        glm::mat4 GetHipsWorldTransform() const;
        glm::vec3 GetHipsWorldPosition() const;
        float GetAverageSpeed() const;
        void UpdateSettlement(float deltaTime, float speedThreshold = 0.15f);
        bool IsSettled(float speedThreshold = 0.15f, float settledTime = 0.5f) const;
        bool IsFaceUp() const;

        AABB ComputeWorldAABB() const;
        void DrawDebug(DebugRenderer &dbg) const;

        bool IsActive() const { return !m_Bodies.empty(); }
        size_t GetBodyCount() const { return m_Bodies.size(); }

        // Helper to generate sensible default humanoid/generic bone configs from a Skeleton
        static std::vector<RagdollBoneConfig> AutoGenerateBoneConfigs(const Skeleton &skeleton, float totalMass = 70.0f);

    private:
        struct BoneBodyEntry
        {
            int32_t jointIndex = -1;
            glm::vec3 modelScale = glm::vec3(1.0f);
            glm::vec3 localColliderOffset = glm::vec3(0.0f);
            glm::vec3 worldColliderHalfExtents = glm::vec3(0.08f);
            Ref<physics::PhysicsDynamicActor> body;
        };

        physics::Physics3D *m_Physics = nullptr;
        std::vector<BoneBodyEntry> m_Bodies;
        std::vector<Ref<physics::PhysicsJoint>> m_Joints;
        std::vector<glm::mat4> m_BindLocalTransforms;
        std::vector<int32_t> m_TopoOrder;
        int32_t m_HipsBodyIndex = -1;
        glm::vec3 m_HipsLocalForward = glm::vec3(0.0f, 0.0f, 1.0f);
        float m_SettledTimer = 0.0f;
    };
}

#endif
