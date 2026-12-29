// Copyright (c) 2026 Evangelion Manuhutu

using Ignite.Core.Component;
using static Ignite.Mathf;

namespace Ignite;

public enum NavFacingMode
{
    FaceVelocity = 0,
    FaceTarget = 1,
}

public sealed class NavAgentComponent : IComponent
{
    public void SetTarget(Vector3 target) => ComponentInternalCalls.NavAgentComponent_SetTarget(Entity!.ID, target);
    public void ClearTarget() => ComponentInternalCalls.NavAgentComponent_ClearTarget(Entity!.ID);

    public float MaxSpeed
    {
        get => ComponentInternalCalls.NavAgentComponent_GetMaxSpeed(Entity!.ID);
        set => ComponentInternalCalls.NavAgentComponent_SetMaxSpeed(Entity!.ID, value);
    }

    public float RemainingDistance => ComponentInternalCalls.NavAgentComponent_GetRemainingDistance(Entity!.ID);
    public bool HasTarget => ComponentInternalCalls.NavAgentComponent_GetHasTarget(Entity!.ID);
    public Vector3 Velocity => ComponentInternalCalls.NavAgentComponent_GetVelocity(Entity!.ID);
    public Vector3 DesiredVelocity => ComponentInternalCalls.NavAgentComponent_GetDesiredVelocity(Entity!.ID);

    public NavFacingMode FacingMode
    {
        get => (NavFacingMode)ComponentInternalCalls.NavAgentComponent_GetFacingMode(Entity!.ID);
        set => ComponentInternalCalls.NavAgentComponent_SetFacingMode(Entity!.ID, (int)value);
    }

    public Vector3 FaceTarget
    {
        get => ComponentInternalCalls.NavAgentComponent_GetFaceTarget(Entity!.ID);
        set => ComponentInternalCalls.NavAgentComponent_SetFaceTarget(Entity!.ID, value);
    }

    public bool WasStuck => ComponentInternalCalls.NavAgentComponent_GetWasStuck(Entity!.ID);
}
