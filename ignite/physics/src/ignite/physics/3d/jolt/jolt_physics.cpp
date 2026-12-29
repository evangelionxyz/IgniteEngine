// Copyright (c) 2026 Evangelion Manuhutu

#include "jolt_physics.hpp"

#include <Jolt/Core/Factory.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/ShapeCast.h>
#include <Jolt/Physics/Collision/CollideShape.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/CollisionCollectorImpl.h>
#include <Jolt/Physics/Body/BodyLock.h>

#include <algorithm>
#include <unordered_set>

#include "ignite/core/types.hpp"
#include "ignite/core/logger.hpp"

namespace ignite::physics
{
    static constexpr int cMaxPhysicsJobs = 2048;
    static constexpr unsigned int cNumBodies = 20480;
    static constexpr unsigned int cNumBodyMutexes = 0;
    static constexpr unsigned int cMaxBodyPairs = 64000;
    static constexpr unsigned int cMaxContactConstraints = 20480;
    static constexpr unsigned int cAllocatorSize = 32 * 1024 * 1024;

    using namespace JPH::literals;

    JoltPhysics::JoltPhysics()
    {
        JPH::RegisterDefaultAllocator();

        JPH::Factory::sInstance = new JPH::Factory();
        JPH::RegisterTypes();

        m_TempAllocator = CreateScope<JPH::TempAllocatorImpl>(cAllocatorSize);
        m_JobSystem = CreateScope<JPH::JobSystemThreadPool>(cMaxPhysicsJobs, 8, std::thread::hardware_concurrency() - 1);

        m_ContactListener = CreateScope<JoltContactListener>();
        m_BodyActivationListener = CreateScope<JoltBodyActivationListener>();
        m_GroupFilter = new JoltSameGroupIgnoreFilter();

        m_ObjectLayerPairFilter.settings = &m_Settings;
        m_PhysicsSystem.Init(cNumBodies, cNumBodyMutexes, cMaxBodyPairs, cMaxContactConstraints,
            m_BroadPhaseLayer, m_ObjectVsBroadPhaseLayerFilter, m_ObjectLayerPairFilter);

        m_PhysicsSystem.SetBodyActivationListener(m_BodyActivationListener.get());
        m_PhysicsSystem.SetContactListener(m_ContactListener.get());
        m_BodyInterface = &m_PhysicsSystem.GetBodyInterface();

        LOG_WARN("[Jolt Physics] Physics Initialized");
    }

    JoltPhysics::~JoltPhysics()
    {
        m_GroupFilter = nullptr;
        JPH::UnregisterTypes();
        delete JPH::Factory::sInstance;
        JPH::Factory::sInstance = nullptr;

        LOG_WARN("[Jolt Physics] Physics Shutdown");
    }

    void JoltPhysics::SimulationStart(const Physics3DSettings &settings)
    {
        m_Settings = settings;
        m_ObjectLayerPairFilter.settings = &m_Settings;
        m_PhysicsSystem.SetGravity({ settings.gravity.x, settings.gravity.y, settings.gravity.z });
        m_PhysicsSystem.OptimizeBroadPhase();


        LOG_TRACE("[Jolt Physics] Simulation Started");
        LOG_TRACE("    Gravity: {} {} {}", settings.gravity.x, settings.gravity.y, settings.gravity.z);

    }

    void JoltPhysics::SimulationStop()
    {
        for (auto &v : m_Vehicles)
            if (v) v->DestroyVehicle();
        m_Vehicles.clear();

        for (auto &j : m_Joints)
            if (j) j->DestroyJoint();
        m_Joints.clear();

        for (auto &b : m_DynamicBodies)
            if (b) b->DestroyBody();
        for (auto &b : m_StaticBodies)
            if (b) b->DestroyBody();

        m_DynamicBodies.clear();
        m_StaticBodies.clear();
        m_CharacterControllers.clear();

        LOG_TRACE("[Jolt Physics] Simulation Stopped");
    }

    void JoltPhysics::Simulate(float deltaTime)
    {
        constexpr int cCollisionSteps = 1;
        m_PhysicsSystem.Update(deltaTime, cCollisionSteps, m_TempAllocator.get(), m_JobSystem.get());

        for (auto &j : m_Joints)
        {
            if (j)
            {
                j->CheckBreakCondition(deltaTime);
            }
        }
    }

    static JPH::ShapeRefC GetJoltShapeFromCollider(const Ref<PhysicsCollider> &collider)
    {
        if (!collider) return nullptr;
        switch (collider->GetColliderType())
        {
        case ColliderType::Box:
            return std::static_pointer_cast<JoltBoxCollider>(collider)->GetJoltShape();
        case ColliderType::Sphere:
            return std::static_pointer_cast<JoltSphereCollider>(collider)->GetJoltShape();
        case ColliderType::Capsule:
            return std::static_pointer_cast<JoltCapsuleCollider>(collider)->GetJoltShape();
        case ColliderType::Plane:
            return std::static_pointer_cast<JoltPlaneCollider>(collider)->GetJoltShape();
        case ColliderType::Mesh:
            return std::static_pointer_cast<JoltMeshCollider>(collider)->GetJoltShape();
        case ColliderType::HeightField:
            return std::static_pointer_cast<JoltHeightFieldCollider>(collider)->GetJoltShape();
        }
        return nullptr;
    }

    Ref<PhysicsDynamicActor> JoltPhysics::CreateDynamicBody(const RigidBodyDesc &desc, const PhysicsTransformData &transform, uint64_t userData, const Ref<PhysicsCollider> &collider)
    {
        JPH::ShapeRefC shape = GetJoltShapeFromCollider(collider);
        if (!shape)
        {
            shape = new JPH::BoxShape(JPH::Vec3(0.5f, 0.5f, 0.5f));
        }

        JPH::BodyCreationSettings bodySettings(
            shape,
            JPH::RVec3(transform.position.x, transform.position.y, transform.position.z),
            JPH::Quat(transform.rotation.x, transform.rotation.y, transform.rotation.z, transform.rotation.w),
            desc.bodyType == BodyType::Kinematic ? JPH::EMotionType::Kinematic : JPH::EMotionType::Dynamic,
            static_cast<JPH::ObjectLayer>(desc.layer)
        );

        bodySettings.mUserData = userData;
        bodySettings.mMotionQuality = (desc.motionQuality == MotionQuality::LinearCast)
            ? JPH::EMotionQuality::LinearCast
            : JPH::EMotionQuality::Discrete;
        bodySettings.mFriction = desc.friction;
        bodySettings.mRestitution = desc.restitution;
        bodySettings.mLinearDamping = desc.linearDamping;
        bodySettings.mAngularDamping = desc.angularDamping;
        bodySettings.mGravityFactor = desc.useGravity ? desc.gravityFactor : 0.0f;
        bodySettings.mIsSensor = desc.isSensor;
        bodySettings.mAllowSleeping = desc.allowSleeping;

        bodySettings.mMassPropertiesOverride.mMass = desc.mass;
        bodySettings.mOverrideMassProperties = JPH::EOverrideMassProperties::CalculateInertia;
        if (desc.collisionGroupId != 0 && m_GroupFilter)
        {
            bodySettings.mCollisionGroup = JPH::CollisionGroup(m_GroupFilter.GetPtr(), desc.collisionGroupId, 0);
        }

        bodySettings.mAllowedDOFs = JPH::EAllowedDOFs::None;
        if (desc.rotateX) bodySettings.mAllowedDOFs |= JPH::EAllowedDOFs::RotationX;
        if (desc.rotateY) bodySettings.mAllowedDOFs |= JPH::EAllowedDOFs::RotationY;
        if (desc.rotateZ) bodySettings.mAllowedDOFs |= JPH::EAllowedDOFs::RotationZ;
        if (desc.moveX) bodySettings.mAllowedDOFs |= JPH::EAllowedDOFs::TranslationX;
        if (desc.moveY) bodySettings.mAllowedDOFs |= JPH::EAllowedDOFs::TranslationY;
        if (desc.moveZ) bodySettings.mAllowedDOFs |= JPH::EAllowedDOFs::TranslationZ;

        JPH::Body *body = m_BodyInterface->CreateBody(bodySettings);
        LOG_ASSERT(body, "[Jolt Physics] Failed to create Dynamic Body!");
        if (!body)
        {
            return nullptr;
        }

        m_BodyInterface->AddBody(body->GetID(), JPH::EActivation::Activate);
        auto bodyRef = CreateRef<JoltDynamicPhysicsBody>(body->GetID().GetIndexAndSequenceNumber(), m_BodyInterface);
        m_DynamicBodies.push_back(bodyRef);
        return bodyRef;
    }

    Ref<PhysicsStaticActor> JoltPhysics::CreateStaticBody(const RigidBodyDesc &desc, const PhysicsTransformData &transform, uint64_t userData, const Ref<PhysicsCollider> &collider)
    {
        JPH::ShapeRefC shape = GetJoltShapeFromCollider(collider);
        if (!shape)
        {
            shape = new JPH::BoxShape(JPH::Vec3(0.5f, 0.5f, 0.5f));
        }

        JPH::BodyCreationSettings bodySettings(
            shape,
            JPH::RVec3(transform.position.x, transform.position.y, transform.position.z),
            JPH::Quat(transform.rotation.x, transform.rotation.y, transform.rotation.z, transform.rotation.w),
            JPH::EMotionType::Static,
            static_cast<JPH::ObjectLayer>(desc.layer)
        );

        bodySettings.mUserData = userData;
        bodySettings.mFriction = desc.friction;
        bodySettings.mRestitution = desc.restitution;
        bodySettings.mIsSensor = desc.isSensor;

        bodySettings.mMassPropertiesOverride.mMass = desc.mass;
        bodySettings.mOverrideMassProperties = JPH::EOverrideMassProperties::CalculateInertia;
        if (desc.collisionGroupId != 0 && m_GroupFilter)
        {
            bodySettings.mCollisionGroup = JPH::CollisionGroup(m_GroupFilter.GetPtr(), desc.collisionGroupId, 0);
        }

        JPH::Body *body = m_BodyInterface->CreateBody(bodySettings);
        LOG_ASSERT(body, "[Jolt Physics] Failed to create Static Body!");
        if (!body)
        {
            return nullptr;
        }

        m_BodyInterface->AddBody(body->GetID(), JPH::EActivation::Activate);
        auto bodyRef = CreateRef<JoltStaticPhysicsBody>(body->GetID().GetIndexAndSequenceNumber(), m_BodyInterface);
        m_StaticBodies.push_back(bodyRef);
        return bodyRef;
    }

    Ref<PhysicsBoxCollider> JoltPhysics::CreateBoxCollider(const BoxColliderDesc &desc)
    {
        return CreateRef<JoltBoxCollider>(desc);
    }

    Ref<PhysicsSphereCollider> JoltPhysics::CreateSphereCollider(const SphereColliderDesc &desc)
    {
        return CreateRef<JoltSphereCollider>(desc);
    }

    Ref<PhysicsCapsuleCollider> JoltPhysics::CreateCapsuleCollider(const CapsuleColliderDesc &desc)
    {
        return CreateRef<JoltCapsuleCollider>(desc);
    }

    Ref<PhysicsPlaneCollider> JoltPhysics::CreatePlaneCollider(const PlaneColliderDesc &desc)
    {
        return CreateRef<JoltPlaneCollider>(desc);
    }

    Ref<PhysicsMeshCollider> JoltPhysics::CreateMeshCollider(const MeshColliderDesc &desc)
    {
        return CreateRef<JoltMeshCollider>(desc);
    }

    Ref<PhysicsHeightFieldCollider> JoltPhysics::CreateHeightFieldCollider(const HeightFieldColliderDesc &desc)
    {
        return CreateRef<JoltHeightFieldCollider>(desc);
    }

    Ref<PhysicsCharacterController> JoltPhysics::CreateCharacterController(const CharacterControllerDesc &desc, uint64_t userData)
    {
        auto ccRef = CreateRef<JoltCharacterController>(desc, userData, &m_PhysicsSystem, m_TempAllocator.get());
        m_CharacterControllers.push_back(ccRef);
        return ccRef;
    }

    Ref<PhysicsVehicle> JoltPhysics::CreateVehicle(const VehicleDesc &desc, const Ref<PhysicsDynamicActor> &chassisBody)
    {
        if (!chassisBody)
            return nullptr;
        const JPH::BodyID chassisID(std::static_pointer_cast<JoltDynamicPhysicsBody>(chassisBody)->GetJoltBodyID());
        JPH::BodyLockWrite lock(m_PhysicsSystem.GetBodyLockInterface(), chassisID);
        if (!lock.Succeeded())
            return nullptr;
        JPH::Body *bodyPtr = &lock.GetBody();
        lock.ReleaseLock();

        auto vehicleRef = CreateRef<JoltVehicle>(desc, bodyPtr, &m_PhysicsSystem);
        if (!vehicleRef->IsValid())
            return nullptr;
        m_Vehicles.push_back(vehicleRef);
        return vehicleRef;
    }

    static JPH::BodyID ResolveJoltBodyID(const Ref<PhysicsDynamicActor> &dynamicBody, const Ref<PhysicsStaticActor> &staticBody)
    {
        if (dynamicBody)
        {
            return JPH::BodyID(std::static_pointer_cast<JoltDynamicPhysicsBody>(dynamicBody)->GetJoltBodyID());
        }
        if (staticBody)
        {
            return JPH::BodyID(std::static_pointer_cast<JoltStaticPhysicsBody>(staticBody)->GetJoltBodyID());
        }
        return JPH::BodyID();
    }

    Ref<PhysicsJoint> JoltPhysics::CreateJoint(
        const JointDesc &desc,
        uint64_t userData,
        const Ref<PhysicsDynamicActor> &dynamicBodyA,
        const Ref<PhysicsStaticActor> &staticBodyA,
        const TransformDesc &transformA,
        const Ref<PhysicsDynamicActor> &dynamicBodyB,
        const Ref<PhysicsStaticActor> &staticBodyB,
        const TransformDesc &transformB
    )
    {
        const JPH::BodyID bodyID1 = ResolveJoltBodyID(dynamicBodyA, staticBodyA);
        const JPH::BodyID bodyID2 = ResolveJoltBodyID(dynamicBodyB, staticBodyB);
        if (bodyID1.IsInvalid())
        {
            return nullptr;
        }

        auto jointRef = CreateRef<JoltJoint>(desc, userData, &m_PhysicsSystem, m_BodyInterface, bodyID1, bodyID2, transformA, transformB);
        if (!jointRef->GetJoltConstraint())
        {
            return nullptr;
        }

        m_Joints.push_back(jointRef);
        return jointRef;
    }

    void JoltPhysics::DestroyDynamicBody(Ref<PhysicsDynamicActor> body)
    {
        if (body)
        {
            const JPH::BodyID bodyID(std::static_pointer_cast<JoltDynamicPhysicsBody>(body)->GetJoltBodyID());
            for (auto &j : m_Joints)
            {
                if (j)
                {
                    auto joltJoint = std::static_pointer_cast<JoltJoint>(j);
                    if (JPH::TwoBodyConstraint *c = joltJoint->GetJoltConstraint())
                    {
                        if (c->GetBody1()->GetID() == bodyID || c->GetBody2()->GetID() == bodyID)
                        {
                            joltJoint->DestroyJoint();
                        }
                    }
                }
            }

            body->DestroyBody();
            std::erase(m_DynamicBodies, body);
        }
    }

    void JoltPhysics::DestroyStaticBody(Ref<PhysicsStaticActor> body)
    {
        if (body)
        {
            const JPH::BodyID bodyID(std::static_pointer_cast<JoltStaticPhysicsBody>(body)->GetJoltBodyID());
            for (auto &j : m_Joints)
            {
                if (j)
                {
                    auto joltJoint = std::static_pointer_cast<JoltJoint>(j);
                    if (JPH::TwoBodyConstraint *c = joltJoint->GetJoltConstraint())
                    {
                        if (c->GetBody1()->GetID() == bodyID || c->GetBody2()->GetID() == bodyID)
                        {
                            joltJoint->DestroyJoint();
                        }
                    }
                }
            }

            body->DestroyBody();
            std::erase(m_StaticBodies, body);
        }
    }

    void JoltPhysics::DestroyCollider(Ref<PhysicsCollider> collider)
    {
    }

    void JoltPhysics::DestroyCharacterController(Ref<PhysicsCharacterController> character)
    {
        if (character)
        {
            std::erase(m_CharacterControllers, character);
        }
    }

    void JoltPhysics::DestroyJoint(Ref<PhysicsJoint> joint)
    {
        if (joint)
        {
            joint->DestroyJoint();
            std::erase(m_Joints, joint);
        }
    }

    void JoltPhysics::DestroyVehicle(Ref<PhysicsVehicle> vehicle)
    {
        if (vehicle)
        {
            vehicle->DestroyVehicle();
            std::erase(m_Vehicles, vehicle);
        }
    }

    class JoltRaycastLayerFilter : public JPH::ObjectLayerFilter
    {
    public:
        uint32_t mask = 0xFFFFFFFF;
        virtual bool ShouldCollide(JPH::ObjectLayer inLayer) const override
        {
            const uint32_t layerIdx = static_cast<uint32_t>(inLayer);
            if (layerIdx >= 32)
            {
                return mask == 0xFFFFFFFFu;
            }
            return (mask & (1u << layerIdx)) != 0;
        }
    };

    bool JoltPhysics::Raycast(const Ray &ray, RaycastHit &outHit, float maxDistance, uint32_t layerMask)
    {
        JPH::RRayCast rayCast(
            JPH::RVec3(ray.origin.x, ray.origin.y, ray.origin.z),
            JPH::Vec3(ray.direction.x * maxDistance, ray.direction.y * maxDistance, ray.direction.z * maxDistance)
        );

        JPH::RayCastResult hit;
        JoltRaycastLayerFilter layerFilter;
        layerFilter.mask = layerMask;

        if (m_PhysicsSystem.GetNarrowPhaseQuery().CastRay(rayCast, hit, JPH::BroadPhaseLayerFilter{}, layerFilter))
        {
            outHit.fraction = hit.mFraction;
            const JPH::RVec3 hitPos = rayCast.GetPointOnRay(hit.mFraction);
            outHit.hitPoint = { static_cast<float>(hitPos.GetX()), static_cast<float>(hitPos.GetY()), static_cast<float>(hitPos.GetZ()) };
            outHit.hitNormal = { 0.0f, 1.0f, 0.0f };

            JPH::BodyLockRead lock(m_PhysicsSystem.GetBodyLockInterface(), hit.mBodyID);
            if (lock.Succeeded())
            {
                const JPH::Body &body = lock.GetBody();
                outHit.userData = body.GetUserData();
                const JPH::Vec3 normal = body.GetWorldSpaceSurfaceNormal(hit.mSubShapeID2, hitPos);
                outHit.hitNormal = { normal.GetX(), normal.GetY(), normal.GetZ() };
            }
            else
            {
                outHit.userData = m_BodyInterface->GetUserData(hit.mBodyID);
            }
            return true;
        }

        return false;
    }

    bool JoltPhysics::RaycastAll(const Ray &ray, std::vector<RaycastHit> &outHits, float maxDistance, uint32_t layerMask)
    {
        outHits.clear();
        JPH::RRayCast rayCast(
            JPH::RVec3(ray.origin.x, ray.origin.y, ray.origin.z),
            JPH::Vec3(ray.direction.x * maxDistance, ray.direction.y * maxDistance, ray.direction.z * maxDistance)
        );

        JPH::RayCastSettings rcSettings;
        JPH::AllHitCollisionCollector<JPH::CastRayCollector> collector;
        JoltRaycastLayerFilter layerFilter;
        layerFilter.mask = layerMask;

        m_PhysicsSystem.GetNarrowPhaseQuery().CastRay(rayCast, rcSettings, collector, JPH::BroadPhaseLayerFilter{}, layerFilter);
        collector.Sort();

        outHits.reserve(collector.mHits.size());
        for (const JPH::RayCastResult &hit : collector.mHits)
        {
            RaycastHit rh;
            rh.fraction = hit.mFraction;
            const JPH::RVec3 hitPos = rayCast.GetPointOnRay(hit.mFraction);
            rh.hitPoint = { static_cast<float>(hitPos.GetX()), static_cast<float>(hitPos.GetY()), static_cast<float>(hitPos.GetZ()) };
            rh.hitNormal = { 0.0f, 1.0f, 0.0f };

            JPH::BodyLockRead lock(m_PhysicsSystem.GetBodyLockInterface(), hit.mBodyID);
            if (lock.Succeeded())
            {
                const JPH::Body &body = lock.GetBody();
                rh.userData = body.GetUserData();
                const JPH::Vec3 normal = body.GetWorldSpaceSurfaceNormal(hit.mSubShapeID2, hitPos);
                rh.hitNormal = { normal.GetX(), normal.GetY(), normal.GetZ() };
            }
            else
            {
                rh.userData = m_BodyInterface->GetUserData(hit.mBodyID);
            }
            outHits.push_back(rh);
        }
        return !outHits.empty();
    }

    bool JoltPhysics::SphereCast(const glm::vec3 &origin, float radius, const glm::vec3 &direction, RaycastHit &outHit, float maxDistance, uint32_t layerMask)
    {
        JPH::ShapeRefC sphere = new JPH::SphereShape(std::max(0.01f, radius));
        const JPH::RMat44 startTransform = JPH::RMat44::sTranslation(JPH::RVec3(origin.x, origin.y, origin.z));
        const JPH::Vec3 dir(direction.x * maxDistance, direction.y * maxDistance, direction.z * maxDistance);
        JPH::RShapeCast shapeCast(sphere, JPH::Vec3::sReplicate(1.0f), startTransform, dir);

        JPH::ShapeCastSettings scSettings;
        JPH::ClosestHitCollisionCollector<JPH::CastShapeCollector> collector;
        JoltRaycastLayerFilter layerFilter;
        layerFilter.mask = layerMask;

        m_PhysicsSystem.GetNarrowPhaseQuery().CastShape(shapeCast, scSettings, JPH::RVec3::sZero(), collector, JPH::BroadPhaseLayerFilter{}, layerFilter);
        if (!collector.HadHit())
            return false;

        const JPH::ShapeCastResult &hit = collector.mHit;
        outHit.fraction = hit.mFraction;
        outHit.hitPoint = { static_cast<float>(hit.mContactPointOn2.GetX()), static_cast<float>(hit.mContactPointOn2.GetY()), static_cast<float>(hit.mContactPointOn2.GetZ()) };
        const JPH::Vec3 n = -hit.mPenetrationAxis.NormalizedOr(JPH::Vec3::sAxisY());
        outHit.hitNormal = { n.GetX(), n.GetY(), n.GetZ() };
        outHit.userData = m_BodyInterface->GetUserData(hit.mBodyID2);
        return true;
    }

    bool JoltPhysics::OverlapSphere(const glm::vec3 &center, float radius, std::vector<uint64_t> &outUserData, uint32_t layerMask)
    {
        outUserData.clear();
        JPH::ShapeRefC sphere = new JPH::SphereShape(std::max(0.01f, radius));
        const JPH::RMat44 transform = JPH::RMat44::sTranslation(JPH::RVec3(center.x, center.y, center.z));

        JPH::CollideShapeSettings settings;
        JPH::AllHitCollisionCollector<JPH::CollideShapeCollector> collector;
        JoltRaycastLayerFilter layerFilter;
        layerFilter.mask = layerMask;

        m_PhysicsSystem.GetNarrowPhaseQuery().CollideShape(sphere, JPH::Vec3::sReplicate(1.0f), transform, settings, JPH::RVec3::sZero(), collector, JPH::BroadPhaseLayerFilter{}, layerFilter);

        std::unordered_set<uint64_t> seen;
        for (const JPH::CollideShapeResult &hit : collector.mHits)
        {
            const uint64_t ud = m_BodyInterface->GetUserData(hit.mBodyID2);
            if (seen.insert(ud).second)
                outUserData.push_back(ud);
        }
        return !outUserData.empty();
    }

    bool JoltPhysics::OverlapBox(const glm::vec3 &center, const glm::vec3 &halfExtents, const glm::quat &rotation, std::vector<uint64_t> &outUserData, uint32_t layerMask)
    {
        outUserData.clear();
        JPH::ShapeRefC box = new JPH::BoxShape(JPH::Vec3(std::max(0.01f, halfExtents.x), std::max(0.01f, halfExtents.y), std::max(0.01f, halfExtents.z)));
        const JPH::RMat44 transform = JPH::RMat44::sRotationTranslation(
            JPH::Quat(rotation.x, rotation.y, rotation.z, rotation.w).Normalized(),
            JPH::RVec3(center.x, center.y, center.z));

        JPH::CollideShapeSettings settings;
        JPH::AllHitCollisionCollector<JPH::CollideShapeCollector> collector;
        JoltRaycastLayerFilter layerFilter;
        layerFilter.mask = layerMask;

        m_PhysicsSystem.GetNarrowPhaseQuery().CollideShape(box, JPH::Vec3::sReplicate(1.0f), transform, settings, JPH::RVec3::sZero(), collector, JPH::BroadPhaseLayerFilter{}, layerFilter);

        std::unordered_set<uint64_t> seen;
        for (const JPH::CollideShapeResult &hit : collector.mHits)
        {
            const uint64_t ud = m_BodyInterface->GetUserData(hit.mBodyID2);
            if (seen.insert(ud).second)
                outUserData.push_back(ud);
        }
        return !outUserData.empty();
    }

    std::vector<CollisionEvent> JoltPhysics::DrainCollisionEvents()
    {
        return m_ContactListener ? m_ContactListener->DrainEvents() : std::vector<CollisionEvent>{};
    }

    std::vector<BodyActivationEvent> JoltPhysics::DrainActivationEvents()
    {
        return m_BodyActivationListener ? m_BodyActivationListener->DrainEvents() : std::vector<BodyActivationEvent>{};
    }

    JPH::BodyInterface *JoltPhysics::GetBodyInterface() const
    {
        return m_BodyInterface;
    }

    void JoltPhysics::DrawDebug(const std::function<void(const glm::vec3 &, const glm::vec3 &, const glm::vec4 &)> &drawLineFn,
        const PhysicsDebugDrawSettings &settings)
    {
        if (!drawLineFn)
            return;

#ifdef JPH_DEBUG_RENDERER
        if (!m_DebugRenderer)
            m_DebugRenderer = CreateScope<JoltDebugRenderer>();

        m_DebugRenderer->SetDrawLineCallback(drawLineFn);

        JPH::BodyManager::DrawSettings drawSettings;
        drawSettings.mDrawShape = settings.drawShapes;
        drawSettings.mDrawShapeWireframe = settings.wireframe;
        drawSettings.mDrawBoundingBox = settings.drawBoundingBoxes;
        drawSettings.mDrawVelocity = settings.drawVelocity;
        m_PhysicsSystem.DrawBodies(drawSettings, m_DebugRenderer.get());

        if (settings.drawConstraints)
            m_PhysicsSystem.DrawConstraints(m_DebugRenderer.get());
#else
        (void)settings;
        JPH::BodyIDVector bodyIDs;
        m_PhysicsSystem.GetBodies(bodyIDs);
        const glm::vec4 color(0.2f, 0.9f, 0.35f, 1.0f);
        for (const JPH::BodyID &id : bodyIDs)
        {
            JPH::BodyLockRead lock(m_PhysicsSystem.GetBodyLockInterface(), id);
            if (!lock.Succeeded())
                continue;
            const JPH::AABox box = lock.GetBody().GetWorldSpaceBounds();
            const glm::vec3 bmin(box.mMin.GetX(), box.mMin.GetY(), box.mMin.GetZ());
            const glm::vec3 bmax(box.mMax.GetX(), box.mMax.GetY(), box.mMax.GetZ());
            const glm::vec3 p[8] = {
                { bmin.x, bmin.y, bmin.z }, { bmax.x, bmin.y, bmin.z },
                { bmax.x, bmax.y, bmin.z }, { bmin.x, bmax.y, bmin.z },
                { bmin.x, bmin.y, bmax.z }, { bmax.x, bmin.y, bmax.z },
                { bmax.x, bmax.y, bmax.z }, { bmin.x, bmax.y, bmax.z }
            };
            constexpr int e[12][2] = { {0,1},{1,2},{2,3},{3,0},{4,5},{5,6},{6,7},{7,4},{0,4},{1,5},{2,6},{3,7} };
            for (const auto &edge : e)
                drawLineFn(p[edge[0]], p[edge[1]], color);
        }
#endif
    }
}
