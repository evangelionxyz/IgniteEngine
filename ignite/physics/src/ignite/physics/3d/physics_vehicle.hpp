// Copyright (c) 2026 Evangelion Manuhutu
#pragma once
#ifndef IGN_PHYSICS_VEHICLE_HPP
#define IGN_PHYSICS_VEHICLE_HPP

#include "ignite/physics/physics_types.hpp"
#include <vector>

namespace ignite::physics
{
    class IGN_PHYSICS_API PhysicsVehicle
    {
    public:
        virtual ~PhysicsVehicle() = default;

        virtual void SetInput(const VehicleInput &input) = 0;
        virtual std::vector<VehicleWheelState> GetWheelStates() const = 0;
        virtual float GetSpeedKmh() const = 0;
        virtual float GetEngineRPM() const = 0;
        virtual int GetCurrentGear() const = 0;
        virtual void DestroyVehicle() = 0;
    };
}

#endif
