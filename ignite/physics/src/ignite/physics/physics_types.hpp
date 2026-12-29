// Copyright (c) 2026 Evangelion Manuhutu
#pragma once
#ifndef IGN_PHYSICS_TYPES_HPP
#define IGN_PHYSICS_TYPES_HPP

#include "ignite/core/base.hpp"
#include "ignite/core/types.hpp"

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <cstdint>
#include <string>
#include <array>
#include <vector>

namespace ignite::physics
{
    enum class Physics3DType : uint8_t
    {
        Jolt = 0,
        Box3D = 1,
        PhysX = 2,
    };

    enum class BodyType : uint8_t
    {
        Static = 0,
        Kinematic = 1,
        Dynamic = 2,
    };

    enum class MotionQuality : uint8_t
    {
        Discrete = 0,
        LinearCast = 1,
    };

    enum class ColliderType : uint8_t
    {
        Box = 0,
        Sphere = 1,
        Capsule = 2,
        Mesh = 3,
        Plane = 4,
        HeightField = 5,
    };

    enum class CollisionEventType : uint8_t
    {
        Enter = 0,
        Stay = 1,
        Exit = 2,
    };

    enum class ActivationEventType : uint8_t
    {
        Activated = 0,
        Deactivated = 1,
    };

    enum class GroundState : uint8_t
    {
        OnGround = 0,
        OnSteepGround = 1,
        NotSupported = 2,
        InAir = 3,
    };

    struct PhysicsTransformData
    {
        glm::vec3 position = { 0.0f, 0.0f, 0.0f };
        glm::quat rotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
    };

    struct TransformDesc
    {
        glm::vec3 position = { 0.0f, 0.0f, 0.0f };
        glm::quat rotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
        glm::vec3 scale = { 1.0f, 1.0f, 1.0f };
    };

    static constexpr uint32_t MAX_PHYSICS_LAYERS = 32;

    struct Physics3DSettings
    {
        glm::vec3 gravity = glm::vec3(0.0f, -9.81f, 0.0f);
        uint32_t layerCount = 16;
        std::array<std::string, MAX_PHYSICS_LAYERS> layerNames = {
            "Default", "Static", "Kinematic", "Player", "Enemy", "Trigger", "Vehicle", "Water",
            "Layer 8", "Layer 9", "Layer 10", "Layer 11", "Layer 12", "Layer 13", "Layer 14", "Layer 15",
            "Layer 16", "Layer 17", "Layer 18", "Layer 19", "Layer 20", "Layer 21", "Layer 22", "Layer 23",
            "Layer 24", "Layer 25", "Layer 26", "Layer 27", "Layer 28", "Layer 29", "Layer 30", "Layer 31"
        };
        std::array<uint32_t, MAX_PHYSICS_LAYERS> collisionMasks = []() {
            std::array<uint32_t, MAX_PHYSICS_LAYERS> masks{};
            for (size_t i = 0; i < MAX_PHYSICS_LAYERS; ++i)
                masks[i] = 0xFFFFFFFF;
            return masks;
        }();

        bool CanLayersCollide(uint32_t layerA, uint32_t layerB) const
        {
            if (layerA >= MAX_PHYSICS_LAYERS || layerB >= MAX_PHYSICS_LAYERS)
                return false;
            return (collisionMasks[layerA] & (1u << layerB)) != 0;
        }

        void SetLayerCollision(uint32_t layerA, uint32_t layerB, bool canCollide)
        {
            if (layerA >= MAX_PHYSICS_LAYERS || layerB >= MAX_PHYSICS_LAYERS)
                return;
            if (canCollide)
            {
                collisionMasks[layerA] |= (1u << layerB);
                collisionMasks[layerB] |= (1u << layerA);
            }
            else
            {
                collisionMasks[layerA] &= ~(1u << layerB);
                collisionMasks[layerB] &= ~(1u << layerA);
            }
        }

        uint32_t GetLayerMask(uint32_t layer) const
        {
            if (layer >= MAX_PHYSICS_LAYERS)
                return 0xFFFFFFFF;
            return collisionMasks[layer];
        }
    };

    enum class PhysicsMaterialCombineMode : uint8_t
    {
        Average = 0,
        Minimum = 1,
        Multiply = 2,
        Maximum = 3
    };

    struct PhysicsMaterialDesc
    {
        float friction = 0.2f;
        float restitution = 0.0f;
        PhysicsMaterialCombineMode frictionCombine = PhysicsMaterialCombineMode::Average;
        PhysicsMaterialCombineMode restitutionCombine = PhysicsMaterialCombineMode::Average;
        std::string surfaceTag = "Default";

        static float Combine(float a, float b, PhysicsMaterialCombineMode mode)
        {
            switch (mode)
            {
                case PhysicsMaterialCombineMode::Minimum:  return a < b ? a : b;
                case PhysicsMaterialCombineMode::Multiply: return a * b;
                case PhysicsMaterialCombineMode::Maximum:  return a > b ? a : b;
                case PhysicsMaterialCombineMode::Average:
                default:                                   return 0.5f * (a + b);
            }
        }
    };

    struct CollisionEvent
    {
        CollisionEventType type = CollisionEventType::Enter;
        uint64_t userDataA = 0;
        uint64_t userDataB = 0;
        glm::vec3 contactPoint = { 0.0f, 0.0f, 0.0f };
        glm::vec3 contactNormal = { 0.0f, 1.0f, 0.0f };
        bool isTrigger = false;
    };

    struct BodyActivationEvent
    {
        ActivationEventType type = ActivationEventType::Activated;
        uint64_t userData = 0;
    };

    // ---------------------------------------------------------
    // Descriptors for creation (No Scene or Component dependencies)
    // ---------------------------------------------------------

    struct RigidBodyDesc
    {
        BodyType bodyType = BodyType::Dynamic;
        MotionQuality motionQuality = MotionQuality::Discrete;
        uint32_t layer = 0;
        uint32_t collisionGroupId = 0;

        bool useGravity = true;
        bool rotateX = true, rotateY = true, rotateZ = true;
        bool moveX = true, moveY = true, moveZ = true;
        bool allowSleeping = true;
        bool isSensor = false;
        bool applyGyroscopicForce = false;

        float mass = 1.0f;
        float gravityFactor = 1.0f;
        float linearDamping = 0.0f;
        float angularDamping = 0.05f;
        float friction = 0.2f;
        float restitution = 0.0f;
        float maxLinearVelocity = 500.0f;
        float maxAngularVelocity = 47.1238898f; // ~15 * PI

        glm::vec3 linearVelocity = { 0.0f, 0.0f, 0.0f };
        glm::vec3 angularVelocity = { 0.0f, 0.0f, 0.0f };
        glm::vec3 centerMass = { 0.0f, 0.0f, 0.0f };
    };

    struct BoxColliderDesc
    {
        glm::vec3 center = { 0.0f, 0.0f, 0.0f };
        glm::vec3 halfExtents = { 0.5f, 0.5f, 0.5f };
    };

    struct SphereColliderDesc
    {
        glm::vec3 center = { 0.0f, 0.0f, 0.0f };
        float radius = 0.5f;
    };

    struct CapsuleColliderDesc
    {
        glm::vec3 center = { 0.0f, 0.0f, 0.0f };
        float radius = 0.5f;
        float halfHeight = 2.0f;
    };

    struct PlaneColliderDesc
    {
        glm::vec3 center = { 0.0f, 0.0f, 0.0f };
        glm::vec3 scale = { 1.0f, 1.0f, 1.0f };
    };

    struct MeshColliderDesc
    {
        glm::vec3 center = { 0.0f, 0.0f, 0.0f };
        std::vector<glm::vec3> vertices;
        std::vector<uint32_t> indices;
        bool isConvex = false;
    };

    struct HeightFieldColliderDesc
    {
        glm::vec3 center = { 0.0f, 0.0f, 0.0f };
        glm::vec3 scale = { 1.0f, 1.0f, 1.0f };
        uint32_t sampleCount = 0;
        std::vector<float> heights;
        std::vector<uint8_t> holeMask;
    };

    struct CharacterControllerDesc
    {
        glm::vec3 center = { 0.0f, 0.0f, 0.0f };
        float radius = 0.5f;
        float halfHeight = 2.0f;
        float maxStepHeight = 0.4f;
        float stickToFloorStepDown = 0.4f;
        float maxSlopeAngle = 45.0f; // in degrees
        float mass = 80.0f;
        float friction = 0.2f;
        float gravityFactor = 1.0f;
        uint32_t layer = 3; // Default to Player layer
        glm::vec3 up = { 0.0f, 1.0f, 0.0f };
        glm::vec3 linearVelocity = { 0.0f, 0.0f, 0.0f };
    };

    enum class JointType : uint8_t
    {
        Fixed = 0,
        Distance,
        Point,
        Hinge,
        Slider,
        Cone,
        SwingTwist,
        SixDOF
    };

    enum class JointSpace : uint8_t
    {
        Local = 0,
        World = 1
    };

    enum class JointMotorState : uint8_t
    {
        Off = 0,
        Velocity = 1,
        Position = 2
    };

    static const char *JointTypeToString(const JointType type)
    {
        switch (type)
        {
            case JointType::Fixed:    return "Fixed";
            case JointType::Distance: return "Distance";
            case JointType::Point:    return "Point";
            case JointType::Hinge:    return "Hinge";
            case JointType::Slider:     return "Slider";
            case JointType::Cone:       return "Cone";
            case JointType::SwingTwist: return "SwingTwist";
            case JointType::SixDOF:     return "SixDOF";
        }
        return "Fixed";
    }

    static JointType JointTypeFromString(const std::string &str)
    {
        if (str == "Fixed")      return JointType::Fixed;
        if (str == "Distance")   return JointType::Distance;
        if (str == "Point")      return JointType::Point;
        if (str == "Hinge")      return JointType::Hinge;
        if (str == "Slider")     return JointType::Slider;
        if (str == "Cone")       return JointType::Cone;
        if (str == "SwingTwist") return JointType::SwingTwist;
        if (str == "SixDOF")     return JointType::SixDOF;
        return JointType::Fixed;
    }

    static const char *JointMotorStateToString(const JointMotorState state)
    {
        switch (state)
        {
            case JointMotorState::Off:      return "Off";
            case JointMotorState::Velocity: return "Velocity";
            case JointMotorState::Position: return "Position";
        }
        return "Off";
    }

    static JointMotorState JointMotorStateFromString(const std::string &str)
    {
        if (str == "Off")      return JointMotorState::Off;
        if (str == "Velocity") return JointMotorState::Velocity;
        if (str == "Position") return JointMotorState::Position;
        return JointMotorState::Off;
    }

    struct JointDesc
    {
        JointType type = JointType::Fixed;
        JointSpace space = JointSpace::Local;

        bool enabled = true;
        bool autoConfigureConnected = true;

        // Anchor & axes in entity A local space (or world space when JointSpace::World)
        glm::vec3 localAnchorA = { 0.0f, 0.0f, 0.0f };
        glm::vec3 localAxisA = { 1.0f, 0.0f, 0.0f };
        glm::vec3 localNormalA = { 0.0f, 1.0f, 0.0f };

        // Anchor & axes in entity B local space (used when autoConfigureConnected == false)
        glm::vec3 localAnchorB = { 0.0f, 0.0f, 0.0f };
        glm::vec3 localAxisB = { 1.0f, 0.0f, 0.0f };
        glm::vec3 localNormalB = { 0.0f, 1.0f, 0.0f };

        // Break thresholds (<= 0 means unbreakable)
        float breakForce = 0.0f;
        float breakTorque = 0.0f;

        // Distance joint settings
        float minDistance = 0.0f;
        float maxDistance = -1.0f; // < 0 means auto-calculate from initial distance

        // Limits (Hinge: degrees in [-180, 180], Slider: meters)
        bool enableLimits = false;
        float limitsMin = -45.0f;
        float limitsMax = 45.0f;

        // Spring settings (Distance, Hinge limits, Slider limits)
        bool enableSpring = false;
        float springFrequency = 2.0f;
        float springDamping = 0.5f;

        // Friction (Hinge: max friction torque, Slider: max friction force)
        float maxFriction = 0.0f;

        // Motor settings (Hinge & Slider)
        JointMotorState motorState = JointMotorState::Off;
        float motorTargetVelocity = 0.0f; // Hinge: deg/s, Slider: m/s
        float motorTargetPosition = 0.0f; // Hinge: deg, Slider: m
        float maxMotorForce = 1000.0f;    // Hinge: max torque (N*m), Slider: max force (N)
        float motorFrequency = 2.0f;
        float motorDamping = 1.0f;

        // Cone / SwingTwist / SixDOF settings
        float halfConeAngle = 45.0f;       // degrees in [0, 180]
        float planeHalfConeAngle = 45.0f;  // SwingTwist plane cone (deg)
        float twistMinAngle = -45.0f;      // SwingTwist / SixDOF twist min (deg)
        float twistMaxAngle = 45.0f;       // SwingTwist / SixDOF twist max (deg)
    };

    // ---------------------------------------------------------
    // Wheeled Vehicle Descriptors (Jolt VehicleConstraint)
    // ---------------------------------------------------------
    struct WheelDesc
    {
        glm::vec3 attachmentPoint = { 0.0f, -0.3f, 0.0f };
        glm::vec3 suspensionDirection = { 0.0f, -1.0f, 0.0f };
        glm::vec3 steeringAxis = { 0.0f, 1.0f, 0.0f };
        glm::vec3 wheelUp = { 0.0f, 1.0f, 0.0f };
        glm::vec3 wheelForward = { 0.0f, 0.0f, 1.0f };
        float suspensionMinLength = 0.25f;
        float suspensionMaxLength = 0.55f;
        float suspensionFrequency = 1.5f;
        float suspensionDamping = 0.5f;
        float radius = 0.35f;
        float width = 0.22f;
        float maxSteerAngle = 30.0f; // degrees (0 for rear wheels)
        float maxBrakeTorque = 1500.0f;
        float maxHandBrakeTorque = 4000.0f;
        bool driven = true;
    };

    struct VehicleDesc
    {
        glm::vec3 up = { 0.0f, 1.0f, 0.0f };
        glm::vec3 forward = { 0.0f, 0.0f, 1.0f };
        float maxPitchRollAngle = 60.0f; // degrees
        float maxEngineTorque = 500.0f;
        float minRPM = 1000.0f;
        float maxRPM = 6000.0f;
        float differentialRatio = 3.42f;
        std::vector<WheelDesc> wheels;

        static VehicleDesc DefaultFourWheel()
        {
            VehicleDesc d;
            auto makeWheel = [](glm::vec3 pos, bool steer, bool handbrake)
            {
                WheelDesc w;
                w.attachmentPoint = pos;
                w.maxSteerAngle = steer ? 32.0f : 0.0f;
                w.maxHandBrakeTorque = handbrake ? 4000.0f : 0.0f;
                w.driven = true;
                return w;
            };
            d.wheels = {
                makeWheel({ -0.85f, -0.25f,  1.35f }, true,  false), // FL
                makeWheel({  0.85f, -0.25f,  1.35f }, true,  false), // FR
                makeWheel({ -0.85f, -0.25f, -1.35f }, false, true),  // RL
                makeWheel({  0.85f, -0.25f, -1.35f }, false, true),  // RR
            };
            return d;
        }
    };

    struct VehicleInput
    {
        float forward = 0.0f;    // [-1, 1] throttle / reverse
        float right = 0.0f;      // [-1, 1] steer left / right
        float brake = 0.0f;      // [0, 1]
        float handbrake = 0.0f;  // [0, 1]
    };

    struct VehicleWheelState
    {
        glm::vec3 worldPosition = { 0.0f, 0.0f, 0.0f };
        glm::quat worldRotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
        float suspensionLength = 0.0f;
        float steerAngle = 0.0f;
        float rotationAngle = 0.0f;
        bool isGrounded = false;
    };
}

#endif

