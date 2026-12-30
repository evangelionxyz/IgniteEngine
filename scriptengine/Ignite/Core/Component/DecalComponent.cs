// Copyright (c) 2026 Evangelion Manuhutu

using Ignite.Core.Component;

namespace Ignite;

public class DecalComponent : IComponent
{
    public float Opacity
    {
        get => ComponentInternalCalls.DecalComponent_GetOpacity(Entity!.ID);
        set => ComponentInternalCalls.DecalComponent_SetOpacity(Entity!.ID, value);
    }

    public float Lifetime
    {
        get => ComponentInternalCalls.DecalComponent_GetLifetime(Entity!.ID);
        set => ComponentInternalCalls.DecalComponent_SetLifetime(Entity!.ID, value);
    }

    public float FadeOutDuration
    {
        get => ComponentInternalCalls.DecalComponent_GetFadeOutDuration(Entity!.ID);
        set => ComponentInternalCalls.DecalComponent_SetFadeOutDuration(Entity!.ID, value);
    }
}
