// Copyright (c) 2026 Evangelion Manuhutu

using Ignite.Core.Component;
using static Ignite.Mathf;

namespace Ignite;

public sealed class RagdollComponent : IComponent
{
    public bool Active
    {
        get => ComponentInternalCalls.RagdollComponent_GetActive(Entity!.ID);
        set => ComponentInternalCalls.RagdollComponent_SetActive(Entity!.ID, value);
    }

    public float BlendWeight
    {
        get => ComponentInternalCalls.RagdollComponent_GetBlendWeight(Entity!.ID);
        set => ComponentInternalCalls.RagdollComponent_SetBlendWeight(Entity!.ID, value);
    }

    public float TotalMass => ComponentInternalCalls.RagdollComponent_GetTotalMass(Entity!.ID);
    public Vector3 HipsPosition => ComponentInternalCalls.RagdollComponent_GetHipsPosition(Entity!.ID);
    public float AverageSpeed => ComponentInternalCalls.RagdollComponent_GetAverageSpeed(Entity!.ID);

    public void AddImpulse(Vector3 impulse, int jointIndex = -1)
        => ComponentInternalCalls.RagdollComponent_AddImpulse(Entity!.ID, impulse, jointIndex);

    public bool AddImpulseAtPosition(Vector3 impulse, Vector3 worldPos)
        => ComponentInternalCalls.RagdollComponent_AddImpulseAtPosition(Entity!.ID, impulse, worldPos);

    public bool IsSettled(float speedThreshold = 0.2f, float settledTime = 0.5f)
        => ComponentInternalCalls.RagdollComponent_IsSettled(Entity!.ID, speedThreshold, settledTime);

    public bool IsFaceUp()
        => ComponentInternalCalls.RagdollComponent_IsFaceUp(Entity!.ID);
}
