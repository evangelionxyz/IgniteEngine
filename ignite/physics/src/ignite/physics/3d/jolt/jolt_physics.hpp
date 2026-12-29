// Copyright (c) 2026 Evangelion Manuhutu
#pragma once
#ifndef IGN_JOLT_PHYSICS_HPP
#define IGN_JOLT_PHYSICS_HPP

#include "ignite/physics/3d/physics_3d.hpp"

#include "jolt_dynamic_physics_body.hpp"
#include "jolt_static_physics_body.hpp"
#include "jolt_box_collider.hpp"
#include "jolt_sphere_collider.hpp"
#include "jolt_capsule_collider.hpp"
#include "jolt_mesh_collider.hpp"
#include "jolt_plane_collider.hpp"
#include "jolt_height_field_collider.hpp"
#include "jolt_character_controller.hpp"
#include "jolt_joint.hpp"
#include "jolt_vehicle.hpp"
#include "jolt_debug_renderer.hpp"

#include <Jolt/Jolt.h>
#include <Jolt/Math/Real.h>
#include <Jolt/Physics/Body/BodyInterface.h>
#include <Jolt/Physics/Collision/ObjectLayer.h>
#include <Jolt/Physics/Collision/BroadPhase/BroadPhaseLayer.h>
#include <Jolt/RegisterTypes.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Core/JobSystemThreadPool.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Body/BodyActivationListener.h>
#include <Jolt/Physics/Collision/ContactListener.h>
#include <Jolt/Physics/Collision/GroupFilter.h>
#include <Jolt/Physics/Collision/CollisionGroup.h>

#include <mutex>
#include <array>
#include <unordered_map>
#include <utility>
#include <vector>

namespace ignite::physics
{
    namespace Layers
    {
        static constexpr JPH::ObjectLayer NON_MOVING = 0;
        static constexpr JPH::ObjectLayer MOVING = 1;
        static constexpr JPH::ObjectLayer NUM_LAYERS = MAX_PHYSICS_LAYERS;
    }

    namespace BroadPhaseLayers
    {
        static constexpr JPH::BroadPhaseLayer NON_MOVING(0);
        static constexpr JPH::BroadPhaseLayer MOVING(1);
        static constexpr uint32_t NUM_LAYERS(2);
    }

    class JoltObjectLayerPairFilterImpl : public JPH::ObjectLayerPairFilter
    {
    public:
        const Physics3DSettings *settings = nullptr;

        virtual bool ShouldCollide(JPH::ObjectLayer inObject1, JPH::ObjectLayer inObject2) const override
        {
            if (settings)
            {
                return settings->CanLayersCollide(static_cast<uint32_t>(inObject1), static_cast<uint32_t>(inObject2));
            }
            return true;
        }
    };

    class JoltSameGroupIgnoreFilter final : public JPH::GroupFilter
    {
    public:
        virtual bool CanCollide(const JPH::CollisionGroup &inGroup1, const JPH::CollisionGroup &inGroup2) const override
        {
            if (inGroup1.GetGroupID() != 0 && inGroup1.GetGroupID() == inGroup2.GetGroupID())
            {
                return false;
            }
            return true;
        }
    };

    class JoltBroadPhaseLayerInterfaceImpl final : public JPH::BroadPhaseLayerInterface
    {
    public:
        JoltBroadPhaseLayerInterfaceImpl()
        {
            for (uint32_t i = 0; i < MAX_PHYSICS_LAYERS; ++i)
            {
                m_ObjectToBP[i] = BroadPhaseLayers::MOVING;
            }
        }

        virtual uint32_t GetNumBroadPhaseLayers() const override
        {
            return BroadPhaseLayers::NUM_LAYERS;
        }

        virtual JPH::BroadPhaseLayer GetBroadPhaseLayer(JPH::ObjectLayer inLayer) const override
        {
            if (inLayer < MAX_PHYSICS_LAYERS)
                return m_ObjectToBP[inLayer];
            return BroadPhaseLayers::MOVING;
        }

#if defined(JPH_EXTERNAL_PROFILE) || defined(JPH_PROFILE_ENABLED)
        virtual const char *GetBroadPhaseLayerName(JPH::BroadPhaseLayer inLayer) const override
        {
            switch ((JPH::BroadPhaseLayer::Type)inLayer)
            {
            case (JPH::BroadPhaseLayer::Type)BroadPhaseLayers::NON_MOVING:	return "NON_MOVING";
            case (JPH::BroadPhaseLayer::Type)BroadPhaseLayers::MOVING:		return "MOVING";
            default:														return "INVALID";
            }
        }
#endif

    private:
        JPH::BroadPhaseLayer m_ObjectToBP[MAX_PHYSICS_LAYERS];
    };

    class JoltObjectVsBroadPhaseLayerFilterImpl : public JPH::ObjectVsBroadPhaseLayerFilter
    {
    public:
        virtual bool ShouldCollide(JPH::ObjectLayer inLayer1, JPH::BroadPhaseLayer inLayer2) const override
        {
            return true;
        }
    };

    class JoltContactListener : public JPH::ContactListener
    {
    public:
        virtual JPH::ValidateResult OnContactValidate(const JPH::Body &bodyA, const JPH::Body &bodyB, JPH::RVec3Arg inBaseOffset, const JPH::CollideShapeResult &inCollisionResult) override
        {
            return JPH::ValidateResult::AcceptAllContactsForThisBodyPair;
        }

        virtual void OnContactAdded(const JPH::Body &bodyA, const JPH::Body &bodyB, const JPH::ContactManifold &manifold, JPH::ContactSettings &ioSettings) override
        {
            CollisionEvent ev;
            ev.type = CollisionEventType::Enter;
            ev.userDataA = bodyA.GetUserData();
            ev.userDataB = bodyB.GetUserData();
            ev.isTrigger = bodyA.IsSensor() || bodyB.IsSensor();
            JPH::Vec3 pt = manifold.GetWorldSpaceContactPointOn1(0);
            ev.contactPoint = { pt.GetX(), pt.GetY(), pt.GetZ() };
            ev.contactNormal = { manifold.mWorldSpaceNormal.GetX(), manifold.mWorldSpaceNormal.GetY(), manifold.mWorldSpaceNormal.GetZ() };

            const SubShapePairKey key = MakeCanonicalPairKey(
                bodyA.GetID().GetIndexAndSequenceNumber(), manifold.mSubShapeID1.GetValue(),
                bodyB.GetID().GetIndexAndSequenceNumber(), manifold.mSubShapeID2.GetValue()
            );

            std::lock_guard<std::mutex> lock(m_EventMutex);
            m_ActiveContactUserData[key] = ActiveContactInfo{ ev.userDataA, ev.userDataB, ev.isTrigger };
            m_PendingEvents.push_back(ev);
        }

        virtual void OnContactPersisted(const JPH::Body &bodyA, const JPH::Body &bodyB, const JPH::ContactManifold &manifold, JPH::ContactSettings &ioSettings) override
        {
            CollisionEvent ev;
            ev.type = CollisionEventType::Stay;
            ev.userDataA = bodyA.GetUserData();
            ev.userDataB = bodyB.GetUserData();
            ev.isTrigger = bodyA.IsSensor() || bodyB.IsSensor();
            JPH::Vec3 pt = manifold.GetWorldSpaceContactPointOn1(0);
            ev.contactPoint = { pt.GetX(), pt.GetY(), pt.GetZ() };
            ev.contactNormal = { manifold.mWorldSpaceNormal.GetX(), manifold.mWorldSpaceNormal.GetY(), manifold.mWorldSpaceNormal.GetZ() };
            std::lock_guard<std::mutex> lock(m_EventMutex);
            m_PendingEvents.push_back(ev);
        }

        virtual void OnContactRemoved(const JPH::SubShapeIDPair &inSubShapePair) override
        {
            CollisionEvent ev;
            ev.type = CollisionEventType::Exit;

            const SubShapePairKey key = MakeCanonicalPairKey(
                inSubShapePair.GetBody1ID().GetIndexAndSequenceNumber(), inSubShapePair.GetSubShapeID1().GetValue(),
                inSubShapePair.GetBody2ID().GetIndexAndSequenceNumber(), inSubShapePair.GetSubShapeID2().GetValue()
            );

            std::lock_guard<std::mutex> lock(m_EventMutex);
            if (auto it = m_ActiveContactUserData.find(key); it != m_ActiveContactUserData.end())
            {
                ev.userDataA = it->second.userDataA;
                ev.userDataB = it->second.userDataB;
                ev.isTrigger = it->second.isTrigger;
                m_ActiveContactUserData.erase(it);
            }
            m_PendingEvents.push_back(ev);
        }

        std::vector<CollisionEvent> DrainEvents()
        {
            std::lock_guard<std::mutex> lock(m_EventMutex);
            std::vector<CollisionEvent> result;
            result.swap(m_PendingEvents);
            return result;
        }

        void Clear()
        {
            std::lock_guard<std::mutex> lock(m_EventMutex);
            m_PendingEvents.clear();
            m_ActiveContactUserData.clear();
        }

    private:
        struct SubShapePairKey
        {
            uint32_t body1 = 0;
            uint32_t subShape1 = 0;
            uint32_t body2 = 0;
            uint32_t subShape2 = 0;

            bool operator==(const SubShapePairKey &other) const = default;
        };

        struct SubShapePairKeyHash
        {
            size_t operator()(const SubShapePairKey &k) const noexcept
            {
                uint64_t h = (static_cast<uint64_t>(k.body1) << 32) | k.subShape1;
                uint64_t h2 = (static_cast<uint64_t>(k.body2) << 32) | k.subShape2;
                h ^= h2 + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2);
                return static_cast<size_t>(h);
            }
        };

        static SubShapePairKey MakeCanonicalPairKey(uint32_t b1, uint32_t s1, uint32_t b2, uint32_t s2)
        {
            if (b1 > b2 || (b1 == b2 && s1 > s2))
            {
                return SubShapePairKey{ b2, s2, b1, s1 };
            }
            return SubShapePairKey{ b1, s1, b2, s2 };
        }

        struct ActiveContactInfo
        {
            uint64_t userDataA = 0;
            uint64_t userDataB = 0;
            bool isTrigger = false;
        };

        std::mutex m_EventMutex;
        std::vector<CollisionEvent> m_PendingEvents;
        std::unordered_map<SubShapePairKey, ActiveContactInfo, SubShapePairKeyHash> m_ActiveContactUserData;
    };

    class JoltBodyActivationListener : public JPH::BodyActivationListener
    {
    public:
        virtual void OnBodyActivated(const JPH::BodyID &inBodyID, JPH::uint64 inBodyUserData) override
        {
            BodyActivationEvent ev;
            ev.type = ActivationEventType::Activated;
            ev.userData = inBodyUserData;
            std::lock_guard<std::mutex> lock(m_EventMutex);
            m_PendingEvents.push_back(ev);
        }

        virtual void OnBodyDeactivated(const JPH::BodyID &inBodyID, JPH::uint64 inBodyUserData) override
        {
            BodyActivationEvent ev;
            ev.type = ActivationEventType::Deactivated;
            ev.userData = inBodyUserData;
            std::lock_guard<std::mutex> lock(m_EventMutex);
            m_PendingEvents.push_back(ev);
        }

        std::vector<BodyActivationEvent> DrainEvents()
        {
            std::lock_guard<std::mutex> lock(m_EventMutex);
            std::vector<BodyActivationEvent> result;
            result.swap(m_PendingEvents);
            return result;
        }

    private:
        std::mutex m_EventMutex;
        std::vector<BodyActivationEvent> m_PendingEvents;
    };

    class IGN_PHYSICS_API JoltPhysics : public Physics3D
    {
    public:
        JoltPhysics();
        ~JoltPhysics();

        virtual void SimulationStart(const Physics3DSettings &settings) override;
        virtual void SimulationStop() override;
        virtual void Simulate(float deltaTime) override;

        virtual Ref<PhysicsDynamicActor> CreateDynamicBody(const RigidBodyDesc &desc, const PhysicsTransformData &transform, uint64_t userData, const Ref<PhysicsCollider> &collider = nullptr) override;
        virtual Ref<PhysicsStaticActor> CreateStaticBody(const RigidBodyDesc &desc, const PhysicsTransformData &transform, uint64_t userData, const Ref<PhysicsCollider> &collider = nullptr) override;

        virtual Ref<PhysicsBoxCollider> CreateBoxCollider(const BoxColliderDesc &desc) override;
        virtual Ref<PhysicsSphereCollider> CreateSphereCollider(const SphereColliderDesc &desc) override;
        virtual Ref<PhysicsCapsuleCollider> CreateCapsuleCollider(const CapsuleColliderDesc &desc) override;
        virtual Ref<PhysicsPlaneCollider> CreatePlaneCollider(const PlaneColliderDesc &desc) override;
        virtual Ref<PhysicsMeshCollider> CreateMeshCollider(const MeshColliderDesc &desc) override;
        virtual Ref<PhysicsHeightFieldCollider> CreateHeightFieldCollider(const HeightFieldColliderDesc &desc) override;

        virtual Ref<PhysicsCharacterController> CreateCharacterController(const CharacterControllerDesc &desc, uint64_t userData) override;
        virtual Ref<PhysicsVehicle> CreateVehicle(const VehicleDesc &desc, const Ref<PhysicsDynamicActor> &chassisBody) override;

        virtual Ref<PhysicsJoint> CreateJoint(
            const JointDesc &desc,
            uint64_t userData,
            const Ref<PhysicsDynamicActor> &dynamicBodyA,
            const Ref<PhysicsStaticActor> &staticBodyA,
            const TransformDesc &transformA,
            const Ref<PhysicsDynamicActor> &dynamicBodyB,
            const Ref<PhysicsStaticActor> &staticBodyB,
            const TransformDesc &transformB
        ) override;

        virtual void DestroyDynamicBody(Ref<PhysicsDynamicActor> body) override;
        virtual void DestroyStaticBody(Ref<PhysicsStaticActor> body) override;
        virtual void DestroyCollider(Ref<PhysicsCollider> collider) override;
        virtual void DestroyCharacterController(Ref<PhysicsCharacterController> character) override;
        virtual void DestroyJoint(Ref<PhysicsJoint> joint) override;
        virtual void DestroyVehicle(Ref<PhysicsVehicle> vehicle) override;

        virtual bool Raycast(const Ray &ray, RaycastHit &outHit, float maxDistance = 1000.0f, uint32_t layerMask = 0xFFFFFFFF) override;
        virtual bool RaycastAll(const Ray &ray, std::vector<RaycastHit> &outHits, float maxDistance = 1000.0f, uint32_t layerMask = 0xFFFFFFFF) override;
        virtual bool SphereCast(const glm::vec3 &origin, float radius, const glm::vec3 &direction, RaycastHit &outHit, float maxDistance = 1000.0f, uint32_t layerMask = 0xFFFFFFFF) override;
        virtual bool OverlapSphere(const glm::vec3 &center, float radius, std::vector<uint64_t> &outUserData, uint32_t layerMask = 0xFFFFFFFF) override;
        virtual bool OverlapBox(const glm::vec3 &center, const glm::vec3 &halfExtents, const glm::quat &rotation, std::vector<uint64_t> &outUserData, uint32_t layerMask = 0xFFFFFFFF) override;

        virtual std::vector<CollisionEvent> DrainCollisionEvents() override;
        virtual std::vector<BodyActivationEvent> DrainActivationEvents() override;

        virtual void DrawDebug(const std::function<void(const glm::vec3 &, const glm::vec3 &, const glm::vec4 &)> &drawLineFn,
            const PhysicsDebugDrawSettings &settings = {}) override;

        JPH::PhysicsSystem *GetPhysicsSystem() { return &m_PhysicsSystem; }
        JPH::BodyInterface *GetBodyInterface() const;

    private:
        Physics3DSettings m_Settings;

        JPH::BodyInterface *m_BodyInterface = nullptr;
        JPH::PhysicsSystem m_PhysicsSystem;

        Scope<JPH::TempAllocator> m_TempAllocator;
        Scope<JPH::JobSystem> m_JobSystem;
        Scope<JoltBodyActivationListener> m_BodyActivationListener;
        Scope<JoltContactListener> m_ContactListener;

        JoltBroadPhaseLayerInterfaceImpl m_BroadPhaseLayer;
        JoltObjectVsBroadPhaseLayerFilterImpl m_ObjectVsBroadPhaseLayerFilter;
        JoltObjectLayerPairFilterImpl m_ObjectLayerPairFilter;
        JPH::Ref<JoltSameGroupIgnoreFilter> m_GroupFilter;

        std::vector<Ref<PhysicsDynamicActor>> m_DynamicBodies;
        std::vector<Ref<PhysicsStaticActor>> m_StaticBodies;
        std::vector<Ref<PhysicsCharacterController>> m_CharacterControllers;
        std::vector<Ref<PhysicsJoint>> m_Joints;
        std::vector<Ref<PhysicsVehicle>> m_Vehicles;
#ifdef JPH_DEBUG_RENDERER
        Scope<JoltDebugRenderer> m_DebugRenderer;
#endif
    };
}

#endif
