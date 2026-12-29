// Copyright (c) 2026 Evangelion Manuhutu

using Ignite.Core.Component;

namespace Ignite;

public class SpringArmComponent : IComponent
{
    public float TargetArmLength
    {
        get => ComponentInternalCalls.SpringArmComponent_GetTargetArmLength(Entity!.ID);
        set => ComponentInternalCalls.SpringArmComponent_SetTargetArmLength(Entity!.ID, value);
    }

    public float CurrentArmLength => ComponentInternalCalls.SpringArmComponent_GetCurrentArmLength(Entity!.ID);

    public float ProbeRadius
    {
        get => ComponentInternalCalls.SpringArmComponent_GetProbeRadius(Entity!.ID);
        set => ComponentInternalCalls.SpringArmComponent_SetProbeRadius(Entity!.ID, value);
    }

    public float PullInSpeed
    {
        get => ComponentInternalCalls.SpringArmComponent_GetPullInSpeed(Entity!.ID);
        set => ComponentInternalCalls.SpringArmComponent_SetPullInSpeed(Entity!.ID, value);
    }

    public float EaseOutSpeed
    {
        get => ComponentInternalCalls.SpringArmComponent_GetEaseOutSpeed(Entity!.ID);
        set => ComponentInternalCalls.SpringArmComponent_SetEaseOutSpeed(Entity!.ID, value);
    }

    public float MinDitherDistance
    {
        get => ComponentInternalCalls.SpringArmComponent_GetMinDitherDistance(Entity!.ID);
        set => ComponentInternalCalls.SpringArmComponent_SetMinDitherDistance(Entity!.ID, value);
    }

    public Mathf.Vector3 SocketOffset
    {
        get => ComponentInternalCalls.SpringArmComponent_GetSocketOffset(Entity!.ID);
        set => ComponentInternalCalls.SpringArmComponent_SetSocketOffset(Entity!.ID, value);
    }
}
