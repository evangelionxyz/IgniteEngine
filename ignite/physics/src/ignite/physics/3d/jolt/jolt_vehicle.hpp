// Copyright (c) 2026 Evangelion Manuhutu
#pragma once
#ifndef IGN_JOLT_VEHICLE_HPP
#define IGN_JOLT_VEHICLE_HPP

#include "ignite/physics/3d/physics_vehicle.hpp"

#include <Jolt/Jolt.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/Physics/Vehicle/VehicleConstraint.h>
#include <Jolt/Physics/Vehicle/WheeledVehicleController.h>

namespace ignite::physics
{
    class IGN_PHYSICS_API JoltVehicle final : public PhysicsVehicle
    {
    public:
        JoltVehicle(const VehicleDesc &desc, JPH::Body *chassisBody, JPH::PhysicsSystem *physicsSystem);
        ~JoltVehicle() override;

        void SetInput(const VehicleInput &input) override;
        std::vector<VehicleWheelState> GetWheelStates() const override;
        float GetSpeedKmh() const override;
        float GetEngineRPM() const override;
        int GetCurrentGear() const override;
        void DestroyVehicle() override;

        bool IsValid() const { return m_Constraint != nullptr; }

    private:
        JPH::PhysicsSystem *m_PhysicsSystem = nullptr;
        JPH::BodyID m_ChassisBodyID;
        JPH::Ref<JPH::VehicleConstraint> m_Constraint;
        JPH::Ref<JPH::VehicleCollisionTester> m_CollisionTester;
        JPH::WheeledVehicleController *m_Controller = nullptr;
    };
}

#endif
