// Copyright (c) 2026 Evangelion Manuhutu

using Ignite.Core.Component;
using static Ignite.Mathf;

namespace Ignite;

public enum GroundState : byte
{
    OnGround = 0,
    OnSteepGround = 1,
    NotSupported = 2,
    InAir = 3
}

public enum CharacterRootMotionMode : byte
{
    VelocityOnly = 0,
    RootMotionFull = 1,
    RootMotionXYGravity = 2
}

public sealed class CharacterControllerComponent : IComponent
{
    public Vector3 Center
    {
        get
        {
            ComponentInternalCalls.CharacterControllerComponent_GetCenter(Entity!.ID, out Vector3 result);
            return result;
        }
        set => ComponentInternalCalls.CharacterControllerComponent_SetCenter(Entity!.ID, value);
    }

    public float Radius
    {
        get
        {
            ComponentInternalCalls.CharacterControllerComponent_GetRadius(Entity!.ID, out float result);
            return result;
        }
        set => ComponentInternalCalls.CharacterControllerComponent_SetRadius(Entity!.ID, value);
    }

    public float Height
    {
        get
        {
            ComponentInternalCalls.CharacterControllerComponent_GetHeight(Entity!.ID, out float result);
            return result;
        }
        set => ComponentInternalCalls.CharacterControllerComponent_SetHeight(Entity!.ID, value);
    }

    public float MaxStepHeight
    {
        get
        {
            ComponentInternalCalls.CharacterControllerComponent_GetMaxStepHeight(Entity!.ID, out float result);
            return result;
        }
        set => ComponentInternalCalls.CharacterControllerComponent_SetMaxStepHeight(Entity!.ID, value);
    }

    public float MaxSlopeAngle
    {
        get
        {
            ComponentInternalCalls.CharacterControllerComponent_GetMaxSlopeAngle(Entity!.ID, out float result);
            return result;
        }
        set => ComponentInternalCalls.CharacterControllerComponent_SetMaxSlopeAngle(Entity!.ID, value);
    }

    public float Mass
    {
        get
        {
            ComponentInternalCalls.CharacterControllerComponent_GetMass(Entity!.ID, out float result);
            return result;
        }
        set => ComponentInternalCalls.CharacterControllerComponent_SetMass(Entity!.ID, value);
    }

    public float Friction
    {
        get
        {
            ComponentInternalCalls.CharacterControllerComponent_GetFriction(Entity!.ID, out float result);
            return result;
        }
        set => ComponentInternalCalls.CharacterControllerComponent_SetFriction(Entity!.ID, value);
    }

    public float GravityFactor
    {
        get
        {
            ComponentInternalCalls.CharacterControllerComponent_GetGravityFactor(Entity!.ID, out float result);
            return result;
        }
        set => ComponentInternalCalls.CharacterControllerComponent_SetGravityFactor(Entity!.ID, value);
    }

    public Vector3 Up
    {
        get
        {
            ComponentInternalCalls.CharacterControllerComponent_GetUp(Entity!.ID, out Vector3 result);
            return result;
        }
        set => ComponentInternalCalls.CharacterControllerComponent_SetUp(Entity!.ID, value);
    }

    public Vector3 LinearVelocity
    {
        get
        {
            ComponentInternalCalls.CharacterControllerComponent_GetLinearVelocity(Entity!.ID, out Vector3 result);
            return result;
        }
        set => ComponentInternalCalls.CharacterControllerComponent_SetLinearVelocity(Entity!.ID, value);
    }

    public bool IsOnGround
    {
        get
        {
            ComponentInternalCalls.CharacterControllerComponent_IsOnGround(Entity!.ID, out bool result);
            return result;
        }
    }

    public bool IsSupported
    {
        get
        {
            ComponentInternalCalls.CharacterControllerComponent_IsSupported(Entity!.ID, out bool result);
            return result;
        }
    }

    public Vector3 GroundNormal
    {
        get
        {
            ComponentInternalCalls.CharacterControllerComponent_GetGroundNormal(Entity!.ID, out Vector3 result);
            return result;
        }
    }

    public Vector3 GroundVelocity
    {
        get
        {
            ComponentInternalCalls.CharacterControllerComponent_GetGroundVelocity(Entity!.ID, out Vector3 result);
            return result;
        }
    }

    public uint Layer
    {
        get
        {
            ComponentInternalCalls.CharacterControllerComponent_GetLayer(Entity!.ID, out uint result);
            return result;
        }
        set => ComponentInternalCalls.CharacterControllerComponent_SetLayer(Entity!.ID, value);
    }

    public float StickToFloorStepDown
    {
        get
        {
            ComponentInternalCalls.CharacterControllerComponent_GetStickToFloorStepDown(Entity!.ID, out float result);
            return result;
        }
        set => ComponentInternalCalls.CharacterControllerComponent_SetStickToFloorStepDown(Entity!.ID, value);
    }

    public Vector3 Position
    {
        get
        {
            ComponentInternalCalls.CharacterControllerComponent_GetPosition(Entity!.ID, out Vector3 result);
            return result;
        }
        set => ComponentInternalCalls.CharacterControllerComponent_SetPosition(Entity!.ID, value);
    }

    public Quaternion Rotation
    {
        get
        {
            ComponentInternalCalls.CharacterControllerComponent_GetRotation(Entity!.ID, out Quaternion result);
            return result;
        }
        set => ComponentInternalCalls.CharacterControllerComponent_SetRotation(Entity!.ID, value);
    }

    public void Move(Vector3 displacement, float deltaTime = 1.0f / 60.0f)
    {
        ComponentInternalCalls.CharacterControllerComponent_Move(Entity!.ID, displacement, deltaTime);
    }

    public GroundState GroundState => (GroundState)ComponentInternalCalls.CharacterControllerComponent_GetGroundState(Entity!.ID);
    public bool CanJump => ComponentInternalCalls.CharacterControllerComponent_CanJump(Entity!.ID);
    public void RequestJump(float jumpSpeed) => ComponentInternalCalls.CharacterControllerComponent_RequestJump(Entity!.ID, jumpSpeed);

    public float CoyoteTime
    {
        get => ComponentInternalCalls.CharacterControllerComponent_GetCoyoteTime(Entity!.ID);
        set => ComponentInternalCalls.CharacterControllerComponent_SetCoyoteTime(Entity!.ID, value);
    }

    public float JumpBufferTime
    {
        get => ComponentInternalCalls.CharacterControllerComponent_GetJumpBufferTime(Entity!.ID);
        set => ComponentInternalCalls.CharacterControllerComponent_SetJumpBufferTime(Entity!.ID, value);
    }

    public float AirControlFactor
    {
        get => ComponentInternalCalls.CharacterControllerComponent_GetAirControlFactor(Entity!.ID);
        set => ComponentInternalCalls.CharacterControllerComponent_SetAirControlFactor(Entity!.ID, value);
    }

    public float SlopeSlideSpeed
    {
        get => ComponentInternalCalls.CharacterControllerComponent_GetSlopeSlideSpeed(Entity!.ID);
        set => ComponentInternalCalls.CharacterControllerComponent_SetSlopeSlideSpeed(Entity!.ID, value);
    }

    public CharacterRootMotionMode RootMotionMode
    {
        get => (CharacterRootMotionMode)ComponentInternalCalls.CharacterControllerComponent_GetRootMotionMode(Entity!.ID);
        set => ComponentInternalCalls.CharacterControllerComponent_SetRootMotionMode(Entity!.ID, (int)value);
    }
}
