// Copyright (c) 2026 Evangelion Manuhutu

using Ignite.Core.Component;

namespace Ignite;

public class TrailRendererComponent : IComponent
{
    public bool Emitting
    {
        get => ComponentInternalCalls.TrailRendererComponent_GetEmitting(Entity!.ID);
        set => ComponentInternalCalls.TrailRendererComponent_SetEmitting(Entity!.ID, value);
    }

    public float Lifetime
    {
        get => ComponentInternalCalls.TrailRendererComponent_GetLifetime(Entity!.ID);
        set => ComponentInternalCalls.TrailRendererComponent_SetLifetime(Entity!.ID, value);
    }

    public float StartWidth
    {
        get => ComponentInternalCalls.TrailRendererComponent_GetStartWidth(Entity!.ID);
        set => ComponentInternalCalls.TrailRendererComponent_SetStartWidth(Entity!.ID, value);
    }

    public float EndWidth
    {
        get => ComponentInternalCalls.TrailRendererComponent_GetEndWidth(Entity!.ID);
        set => ComponentInternalCalls.TrailRendererComponent_SetEndWidth(Entity!.ID, value);
    }

    public void Clear() => ComponentInternalCalls.TrailRendererComponent_Clear(Entity!.ID);
}
