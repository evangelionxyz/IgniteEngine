// Copyright (c) 2026 Evangelion Manuhutu

using Ignite.Core.Component;

namespace Ignite;

public class VfxEffectComponent : IComponent
{
    public ulong EffectHandle
    {
        get => ComponentInternalCalls.VfxEffectComponent_GetEffectHandle(Entity!.ID);
        set => ComponentInternalCalls.VfxEffectComponent_SetEffectHandle(Entity!.ID, value);
    }

    public bool IsPlaying => ComponentInternalCalls.VfxEffectComponent_IsPlaying(Entity!.ID);

    public bool Loop
    {
        get => ComponentInternalCalls.VfxEffectComponent_GetLoop(Entity!.ID);
        set => ComponentInternalCalls.VfxEffectComponent_SetLoop(Entity!.ID, value);
    }

    public float Speed
    {
        get => ComponentInternalCalls.VfxEffectComponent_GetSpeed(Entity!.ID);
        set => ComponentInternalCalls.VfxEffectComponent_SetSpeed(Entity!.ID, value);
    }

    public float Scale
    {
        get => ComponentInternalCalls.VfxEffectComponent_GetScale(Entity!.ID);
        set => ComponentInternalCalls.VfxEffectComponent_SetScale(Entity!.ID, value);
    }

    public void Play() => ComponentInternalCalls.VfxEffectComponent_Play(Entity!.ID);
    public void Stop() => ComponentInternalCalls.VfxEffectComponent_Stop(Entity!.ID);
    public void SetDynamicInput(int index, float value) => ComponentInternalCalls.VfxEffectComponent_SetDynamicInput(Entity!.ID, index, value);
}
