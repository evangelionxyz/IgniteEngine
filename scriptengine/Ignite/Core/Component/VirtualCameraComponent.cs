// Copyright (c) 2026 Evangelion Manuhutu

using Ignite.Core.Component;

namespace Ignite;

public enum VirtualCameraMode
{
    ThirdPersonOrbit = 0,
    FirstPerson = 1,
    LockOn = 2,
    FixedCutscene = 3,
    RailDolly = 4
}

public enum CameraBlendCurve
{
    Linear = 0,
    EaseInOut = 1,
    CubicOut = 2,
    SmoothStep = 3
}

public class VirtualCameraComponent : IComponent
{
    public int Priority
    {
        get => ComponentInternalCalls.VirtualCameraComponent_GetPriority(Entity!.ID);
        set => ComponentInternalCalls.VirtualCameraComponent_SetPriority(Entity!.ID, value);
    }

    public bool Active
    {
        get => ComponentInternalCalls.VirtualCameraComponent_GetActive(Entity!.ID);
        set => ComponentInternalCalls.VirtualCameraComponent_SetActive(Entity!.ID, value);
    }

    public VirtualCameraMode Mode
    {
        get => (VirtualCameraMode)ComponentInternalCalls.VirtualCameraComponent_GetMode(Entity!.ID);
        set => ComponentInternalCalls.VirtualCameraComponent_SetMode(Entity!.ID, (int)value);
    }

    public float Fov
    {
        get => ComponentInternalCalls.VirtualCameraComponent_GetFov(Entity!.ID);
        set => ComponentInternalCalls.VirtualCameraComponent_SetFov(Entity!.ID, value);
    }

    public float DynamicFovOffset
    {
        get => ComponentInternalCalls.VirtualCameraComponent_GetDynamicFovOffset(Entity!.ID);
        set => ComponentInternalCalls.VirtualCameraComponent_SetDynamicFovOffset(Entity!.ID, value);
    }

    public float BlendDuration
    {
        get => ComponentInternalCalls.VirtualCameraComponent_GetBlendDuration(Entity!.ID);
        set => ComponentInternalCalls.VirtualCameraComponent_SetBlendDuration(Entity!.ID, value);
    }

    public CameraBlendCurve BlendCurve
    {
        get => (CameraBlendCurve)ComponentInternalCalls.VirtualCameraComponent_GetBlendCurve(Entity!.ID);
        set => ComponentInternalCalls.VirtualCameraComponent_SetBlendCurve(Entity!.ID, (int)value);
    }

    public ulong FollowTargetId
    {
        get => ComponentInternalCalls.VirtualCameraComponent_GetFollowTargetUUID(Entity!.ID);
        set => ComponentInternalCalls.VirtualCameraComponent_SetFollowTargetUUID(Entity!.ID, value);
    }

    public ulong LookAtTargetId
    {
        get => ComponentInternalCalls.VirtualCameraComponent_GetLookAtTargetUUID(Entity!.ID);
        set => ComponentInternalCalls.VirtualCameraComponent_SetLookAtTargetUUID(Entity!.ID, value);
    }

    public Mathf.Vector3 FollowOffset
    {
        get => ComponentInternalCalls.VirtualCameraComponent_GetFollowOffset(Entity!.ID);
        set => ComponentInternalCalls.VirtualCameraComponent_SetFollowOffset(Entity!.ID, value);
    }

    public float Yaw
    {
        get => ComponentInternalCalls.VirtualCameraComponent_GetYaw(Entity!.ID);
        set => ComponentInternalCalls.VirtualCameraComponent_SetYaw(Entity!.ID, value);
    }

    public float Pitch
    {
        get => ComponentInternalCalls.VirtualCameraComponent_GetPitch(Entity!.ID);
        set => ComponentInternalCalls.VirtualCameraComponent_SetPitch(Entity!.ID, value);
    }

    public float Damping
    {
        get => ComponentInternalCalls.VirtualCameraComponent_GetDamping(Entity!.ID);
        set => ComponentInternalCalls.VirtualCameraComponent_SetDamping(Entity!.ID, value);
    }
}
