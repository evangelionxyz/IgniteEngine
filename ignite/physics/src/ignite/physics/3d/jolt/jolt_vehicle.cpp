// Copyright (c) 2026 Evangelion Manuhutu

#include "jolt_vehicle.hpp"
#include "ignite/core/logger.hpp"

#include <Jolt/Physics/Vehicle/VehicleCollisionTester.h>
#include <glm/glm.hpp>
#include <algorithm>
#include <cmath>

namespace ignite::physics
{
    JoltVehicle::JoltVehicle(const VehicleDesc &desc, JPH::Body *chassisBody, JPH::PhysicsSystem *physicsSystem)
        : m_PhysicsSystem(physicsSystem)
    {
        if (!chassisBody || !physicsSystem)
            return;

        m_ChassisBodyID = chassisBody->GetID();

        JPH::VehicleConstraintSettings vehicleSettings;
        vehicleSettings.mUp = JPH::Vec3(desc.up.x, desc.up.y, desc.up.z).Normalized();
        vehicleSettings.mForward = JPH::Vec3(desc.forward.x, desc.forward.y, desc.forward.z).Normalized();
        vehicleSettings.mMaxPitchRollAngle = glm::radians(std::clamp(desc.maxPitchRollAngle, 1.0f, 89.0f));

        const auto &wheelList = desc.wheels.empty() ? VehicleDesc::DefaultFourWheel().wheels : desc.wheels;
        std::vector<int> drivenWheels;

        for (size_t i = 0; i < wheelList.size(); ++i)
        {
            const WheelDesc &w = wheelList[i];
            auto *ws = new JPH::WheelSettingsWV();
            ws->mPosition = JPH::Vec3(w.attachmentPoint.x, w.attachmentPoint.y, w.attachmentPoint.z);
            ws->mSuspensionDirection = JPH::Vec3(w.suspensionDirection.x, w.suspensionDirection.y, w.suspensionDirection.z).Normalized();
            ws->mSteeringAxis = JPH::Vec3(w.steeringAxis.x, w.steeringAxis.y, w.steeringAxis.z).Normalized();
            ws->mWheelUp = JPH::Vec3(w.wheelUp.x, w.wheelUp.y, w.wheelUp.z).Normalized();
            ws->mWheelForward = JPH::Vec3(w.wheelForward.x, w.wheelForward.y, w.wheelForward.z).Normalized();
            ws->mSuspensionMinLength = std::max(0.01f, w.suspensionMinLength);
            ws->mSuspensionMaxLength = std::max(ws->mSuspensionMinLength + 0.01f, w.suspensionMaxLength);
            ws->mSuspensionSpring.mFrequency = std::max(0.1f, w.suspensionFrequency);
            ws->mSuspensionSpring.mDamping = std::max(0.01f, w.suspensionDamping);
            ws->mRadius = std::max(0.05f, w.radius);
            ws->mWidth = std::max(0.05f, w.width);
            ws->mMaxSteerAngle = glm::radians(std::clamp(w.maxSteerAngle, 0.0f, 75.0f));
            ws->mMaxBrakeTorque = std::max(0.0f, w.maxBrakeTorque);
            ws->mMaxHandBrakeTorque = std::max(0.0f, w.maxHandBrakeTorque);

            vehicleSettings.mWheels.push_back(ws);
            if (w.driven)
            {
                drivenWheels.push_back(static_cast<int>(i));
            }
        }

        auto *controllerSettings = new JPH::WheeledVehicleControllerSettings();
        controllerSettings->mEngine.mMaxTorque = std::max(10.0f, desc.maxEngineTorque);
        controllerSettings->mEngine.mMinRPM = std::max(100.0f, desc.minRPM);
        controllerSettings->mEngine.mMaxRPM = std::max(controllerSettings->mEngine.mMinRPM + 1500.0f, desc.maxRPM);
        controllerSettings->mTransmission.mShiftDownRPM = std::clamp(controllerSettings->mTransmission.mShiftDownRPM, controllerSettings->mEngine.mMinRPM, controllerSettings->mEngine.mMaxRPM * 0.5f);
        controllerSettings->mTransmission.mShiftUpRPM = std::clamp(controllerSettings->mTransmission.mShiftUpRPM, controllerSettings->mTransmission.mShiftDownRPM + 200.0f, controllerSettings->mEngine.mMaxRPM - 200.0f);

        // Pair driven wheels into differentials (2 wheels per differential)
        for (size_t i = 0; i + 1 < drivenWheels.size(); i += 2)
        {
            JPH::VehicleDifferentialSettings diff;
            diff.mLeftWheel = drivenWheels[i];
            diff.mRightWheel = drivenWheels[i + 1];
            diff.mDifferentialRatio = std::max(0.5f, desc.differentialRatio);
            controllerSettings->mDifferentials.push_back(diff);
        }
        if (controllerSettings->mDifferentials.empty() && vehicleSettings.mWheels.size() >= 2)
        {
            JPH::VehicleDifferentialSettings diff;
            diff.mLeftWheel = 0;
            diff.mRightWheel = 1;
            diff.mDifferentialRatio = std::max(0.5f, desc.differentialRatio);
            controllerSettings->mDifferentials.push_back(diff);
        }
        if (!controllerSettings->mDifferentials.empty())
        {
            const float torqueShare = 1.0f / static_cast<float>(controllerSettings->mDifferentials.size());
            for (auto &diff : controllerSettings->mDifferentials)
            {
                diff.mEngineTorqueRatio = torqueShare;
            }
        }

        vehicleSettings.mController = controllerSettings;

        m_Constraint = new JPH::VehicleConstraint(*chassisBody, vehicleSettings);
        m_CollisionTester = new JPH::VehicleCollisionTesterRay(chassisBody->GetObjectLayer());
        m_Constraint->SetVehicleCollisionTester(m_CollisionTester);
        m_Controller = static_cast<JPH::WheeledVehicleController *>(m_Constraint->GetController());

        m_PhysicsSystem->AddConstraint(m_Constraint);
        m_PhysicsSystem->AddStepListener(m_Constraint);
    }

    JoltVehicle::~JoltVehicle()
    {
        DestroyVehicle();
    }

    void JoltVehicle::SetInput(const VehicleInput &input)
    {
        if (!m_Controller || !m_PhysicsSystem)
            return;

        if (std::abs(input.forward) > 0.001f || std::abs(input.right) > 0.001f || input.brake > 0.001f || input.handbrake > 0.001f)
        {
            m_PhysicsSystem->GetBodyInterface().ActivateBody(m_ChassisBodyID);
        }

        m_Controller->SetDriverInput(
            std::clamp(input.forward, -1.0f, 1.0f),
            std::clamp(input.right, -1.0f, 1.0f),
            std::clamp(input.brake, 0.0f, 1.0f),
            std::clamp(input.handbrake, 0.0f, 1.0f)
        );
    }

    std::vector<VehicleWheelState> JoltVehicle::GetWheelStates() const
    {
        std::vector<VehicleWheelState> states;
        if (!m_Constraint)
            return states;

        const auto &wheels = m_Constraint->GetWheels();
        states.reserve(wheels.size());
        for (uint32_t i = 0; i < static_cast<uint32_t>(wheels.size()); ++i)
        {
            const JPH::Wheel *w = wheels[i];
            VehicleWheelState s;
            if (w)
            {
                const JPH::RMat44 wheelTransform = m_Constraint->GetWheelWorldTransform(i, JPH::Vec3::sAxisY(), JPH::Vec3::sAxisX());
                const JPH::RVec3 p = wheelTransform.GetTranslation();
                const JPH::Quat q = wheelTransform.GetQuaternion();
                s.worldPosition = { static_cast<float>(p.GetX()), static_cast<float>(p.GetY()), static_cast<float>(p.GetZ()) };
                s.worldRotation = glm::quat(q.GetW(), q.GetX(), q.GetY(), q.GetZ());
                s.suspensionLength = w->GetSuspensionLength();
                s.steerAngle = w->GetSteerAngle();
                s.rotationAngle = w->GetRotationAngle();
                s.isGrounded = w->HasContact();
            }
            states.push_back(s);
        }
        return states;
    }

    float JoltVehicle::GetSpeedKmh() const
    {
        if (!m_PhysicsSystem || m_ChassisBodyID.IsInvalid())
            return 0.0f;
        const JPH::Vec3 vel = m_PhysicsSystem->GetBodyInterface().GetLinearVelocity(m_ChassisBodyID);
        return vel.Length() * 3.6f;
    }

    float JoltVehicle::GetEngineRPM() const
    {
        return m_Controller ? m_Controller->GetEngine().GetCurrentRPM() : 0.0f;
    }

    int JoltVehicle::GetCurrentGear() const
    {
        return m_Controller ? m_Controller->GetTransmission().GetCurrentGear() : 0;
    }

    void JoltVehicle::DestroyVehicle()
    {
        if (m_Constraint && m_PhysicsSystem)
        {
            m_PhysicsSystem->RemoveStepListener(m_Constraint);
            m_PhysicsSystem->RemoveConstraint(m_Constraint);
        }
        m_Controller = nullptr;
        m_Constraint = nullptr;
        m_CollisionTester = nullptr;
        m_PhysicsSystem = nullptr;
    }
}
