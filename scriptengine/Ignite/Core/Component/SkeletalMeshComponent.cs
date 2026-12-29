// Copyright (c) 2026 Evangelion Manuhutu

using Ignite.Core.Component;
using static Ignite.Mathf;

namespace Ignite;

public sealed class SkeletalMeshComponent : IComponent
{
    public bool PlayMontage(string montagePathOrHandle, float blendIn = 0.12f, float blendOut = 0.15f, float playRate = 1.0f, bool loop = false)
        => ComponentInternalCalls.SkeletalMeshComponent_PlayMontage(Entity!.ID, montagePathOrHandle, blendIn, blendOut, playRate, loop);

    public void StopMontage(float blendOut = 0.15f)
        => ComponentInternalCalls.SkeletalMeshComponent_StopMontage(Entity!.ID, blendOut);

    public bool FootIKEnabled
    {
        get => ComponentInternalCalls.SkeletalMeshComponent_GetFootIKEnabled(Entity!.ID);
        set => ComponentInternalCalls.SkeletalMeshComponent_SetFootIKEnabled(Entity!.ID, value);
    }

    public float FootIKWeight
    {
        get => ComponentInternalCalls.SkeletalMeshComponent_GetFootIKWeight(Entity!.ID);
        set => ComponentInternalCalls.SkeletalMeshComponent_SetFootIKWeight(Entity!.ID, value);
    }

    public bool LookAtEnabled
    {
        get => ComponentInternalCalls.SkeletalMeshComponent_GetLookAtEnabled(Entity!.ID);
        set => ComponentInternalCalls.SkeletalMeshComponent_SetLookAtEnabled(Entity!.ID, value);
    }

    public float LookAtWeight
    {
        get => ComponentInternalCalls.SkeletalMeshComponent_GetLookAtWeight(Entity!.ID);
        set => ComponentInternalCalls.SkeletalMeshComponent_SetLookAtWeight(Entity!.ID, value);
    }

    public Vector3 LookAtTarget
    {
        get => ComponentInternalCalls.SkeletalMeshComponent_GetLookAtTarget(Entity!.ID);
        set => ComponentInternalCalls.SkeletalMeshComponent_SetLookAtTarget(Entity!.ID, value);
    }

    public bool HasRootMotion => ComponentInternalCalls.SkeletalMeshComponent_GetHasRootMotion(Entity!.ID);
    public Vector3 RootMotionDelta => ComponentInternalCalls.SkeletalMeshComponent_GetRootMotionDelta(Entity!.ID);

    public bool GetSocketWorldTransform(string socketName, out Vector3 position, out Quaternion rotation)
        => ComponentInternalCalls.SkeletalMeshComponent_GetSocketWorldTransform(Entity!.ID, socketName, out position, out rotation);
}
