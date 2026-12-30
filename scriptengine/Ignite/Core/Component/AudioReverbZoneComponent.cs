// Copyright (c) 2026 Evangelion Manuhutu

using Ignite.Core.Component;

namespace Ignite;

public class AudioReverbZoneComponent : IComponent
{
    public bool Enabled
    {
        get => ComponentInternalCalls.AudioReverbZoneComponent_GetEnabled(Entity!.ID);
        set => ComponentInternalCalls.AudioReverbZoneComponent_SetEnabled(Entity!.ID, value);
    }

    public float MinDistance
    {
        get => ComponentInternalCalls.AudioReverbZoneComponent_GetMinDistance(Entity!.ID);
        set => ComponentInternalCalls.AudioReverbZoneComponent_SetMinDistance(Entity!.ID, value);
    }

    public float MaxDistance
    {
        get => ComponentInternalCalls.AudioReverbZoneComponent_GetMaxDistance(Entity!.ID);
        set => ComponentInternalCalls.AudioReverbZoneComponent_SetMaxDistance(Entity!.ID, value);
    }

    public float DecayTime
    {
        get => ComponentInternalCalls.AudioReverbZoneComponent_GetDecayTime(Entity!.ID);
        set => ComponentInternalCalls.AudioReverbZoneComponent_SetDecayTime(Entity!.ID, value);
    }

    public float WetLevel
    {
        get => ComponentInternalCalls.AudioReverbZoneComponent_GetWetLevel(Entity!.ID);
        set => ComponentInternalCalls.AudioReverbZoneComponent_SetWetLevel(Entity!.ID, value);
    }
}
