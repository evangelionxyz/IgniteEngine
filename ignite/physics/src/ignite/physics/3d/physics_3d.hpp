// Copyright (c) 2026 Evangelion Manuhutu
#pragma once
#ifndef IGN_PHYSICS_3D_HPP
#define IGN_PHYSICS_3D_HPP

#include "ignite/physics/physics_types.hpp"
#include "physics_dynamic_actor.hpp"
#include "physics_static_actor.hpp"
#include "physics_collider.hpp"
#include "physics_character_controller.hpp"
#include "physics_joint.hpp"
#include "physics_vehicle.hpp"
#include <functional>

namespace ignite::physics
{
    struct PhysicsDebugDrawSettings
    {
        bool drawShapes = true;
        bool drawBoundingBoxes = false;
        bool drawConstraints = true;
        bool drawVelocity = false;
        bool wireframe = true;
    };

    class IGN_PHYSICS_API Physics3D
    {
    public:
        virtual ~Physics3D() = default;

        virtual void SimulationStart(const Physics3DSettings &settings) = 0;
        virtual void SimulationStop() = 0;
        virtual void Simulate(float deltaTime) = 0;

        virtual Ref<PhysicsDynamicActor> CreateDynamicBody(const RigidBodyDesc &desc, const PhysicsTransformData &transform, uint64_t userData, const Ref<PhysicsCollider> &collider = nullptr) = 0;
        virtual Ref<PhysicsStaticActor> CreateStaticBody(const RigidBodyDesc &desc, const PhysicsTransformData &transform, uint64_t userData, const Ref<PhysicsCollider> &collider = nullptr) = 0;

        virtual Ref<PhysicsBoxCollider> CreateBoxCollider(const BoxColliderDesc &desc) = 0;
        virtual Ref<PhysicsSphereCollider> CreateSphereCollider(const SphereColliderDesc &desc) = 0;
        virtual Ref<PhysicsCapsuleCollider> CreateCapsuleCollider(const CapsuleColliderDesc &desc) = 0;
        virtual Ref<PhysicsPlaneCollider> CreatePlaneCollider(const PlaneColliderDesc &desc) = 0;
        virtual Ref<PhysicsMeshCollider> CreateMeshCollider(const MeshColliderDesc &desc) = 0;
        virtual Ref<PhysicsHeightFieldCollider> CreateHeightFieldCollider(const HeightFieldColliderDesc &desc) = 0;

        virtual Ref<PhysicsCharacterController> CreateCharacterController(const CharacterControllerDesc &desc, uint64_t userData) = 0;

        virtual Ref<PhysicsVehicle> CreateVehicle(const VehicleDesc &desc, const Ref<PhysicsDynamicActor> &chassisBody) = 0;

        virtual Ref<PhysicsJoint> CreateJoint(
            const JointDesc &desc,
            uint64_t userData,
            const Ref<PhysicsDynamicActor> &dynamicBodyA,
            const Ref<PhysicsStaticActor> &staticBodyA,
            const TransformDesc &transformA,
            const Ref<PhysicsDynamicActor> &dynamicBodyB,
            const Ref<PhysicsStaticActor> &staticBodyB,
            const TransformDesc &transformB
        ) = 0;

        virtual void DestroyDynamicBody(Ref<PhysicsDynamicActor> body) = 0;
        virtual void DestroyStaticBody(Ref<PhysicsStaticActor> body) = 0;
        virtual void DestroyCollider(Ref<PhysicsCollider> collider) = 0;
        virtual void DestroyCharacterController(Ref<PhysicsCharacterController> character) = 0;
        virtual void DestroyJoint(Ref<PhysicsJoint> joint) = 0;
        virtual void DestroyVehicle(Ref<PhysicsVehicle> vehicle) = 0;

        virtual bool Raycast(const Ray &ray, RaycastHit &outHit, float maxDistance = 1000.0f, uint32_t layerMask = 0xFFFFFFFF) = 0;
        virtual bool RaycastAll(const Ray &ray, std::vector<RaycastHit> &outHits, float maxDistance = 1000.0f, uint32_t layerMask = 0xFFFFFFFF) = 0;
        virtual bool SphereCast(const glm::vec3 &origin, float radius, const glm::vec3 &direction, RaycastHit &outHit, float maxDistance = 1000.0f, uint32_t layerMask = 0xFFFFFFFF) = 0;
        virtual bool OverlapSphere(const glm::vec3 &center, float radius, std::vector<uint64_t> &outUserData, uint32_t layerMask = 0xFFFFFFFF) = 0;
        virtual bool OverlapBox(const glm::vec3 &center, const glm::vec3 &halfExtents, const glm::quat &rotation, std::vector<uint64_t> &outUserData, uint32_t layerMask = 0xFFFFFFFF) = 0;

        virtual std::vector<CollisionEvent> DrainCollisionEvents() = 0;
        virtual std::vector<BodyActivationEvent> DrainActivationEvents() = 0;

        virtual void DrawDebug(const std::function<void(const glm::vec3 &, const glm::vec3 &, const glm::vec4 &)> &drawLineFn,
            const PhysicsDebugDrawSettings &settings = {}) = 0;

        static Scope<Physics3D> Create(Physics3DType type);
    };
}

#endif
