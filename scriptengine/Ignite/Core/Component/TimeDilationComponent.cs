// Copyright (c) 2026 Evangelion Manuhutu

using Ignite.Core.Component;

namespace Ignite;

public class TimeDilationComponent : IComponent
{
    public float LocalTimeScale
    {
        get => ComponentInternalCalls.TimeDilationComponent_GetLocalTimeScale(Entity!.ID);
        set => ComponentInternalCalls.TimeDilationComponent_SetLocalTimeScale(Entity!.ID, value);
    }

    public TimeGroup Group
    {
        get => (TimeGroup)ComponentInternalCalls.TimeDilationComponent_GetGroup(Entity!.ID);
        set => ComponentInternalCalls.TimeDilationComponent_SetGroup(Entity!.ID, (int)value);
    }
}
