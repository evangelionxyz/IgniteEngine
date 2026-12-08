// Copyright (c) 2026 Evangelion Manuhutu

using Ignite.Core.Component;

namespace Ignite;

public class AudioListenerComponent : IComponent
{
    public bool Enabled
    {
        get
        {
            ComponentInternalCalls.AudioListenerComponent_GetEnabled(Entity!.ID, out bool result);
            return result;
        }
        set => ComponentInternalCalls.AudioListenerComponent_SetEnabled(Entity!.ID, value);
    }

    public bool Primary
    {
        get
        {
            ComponentInternalCalls.AudioListenerComponent_GetPrimary(Entity!.ID, out bool result);
            return result;
        }
        set => ComponentInternalCalls.AudioListenerComponent_SetPrimary(Entity!.ID, value);
    }

    public float DopplerScale
    {
        get
        {
            ComponentInternalCalls.AudioListenerComponent_GetDopplerScale(Entity!.ID, out float result);
            return result;
        }
        set => ComponentInternalCalls.AudioListenerComponent_SetDopplerScale(Entity!.ID, value);
    }

    public float DistanceFactor
    {
        get
        {
            ComponentInternalCalls.AudioListenerComponent_GetDistanceFactor(Entity!.ID, out float result);
            return result;
        }
        set => ComponentInternalCalls.AudioListenerComponent_SetDistanceFactor(Entity!.ID, value);
    }

    public float RolloffScale
    {
        get
        {
            ComponentInternalCalls.AudioListenerComponent_GetRolloffScale(Entity!.ID, out float result);
            return result;
        }
        set => ComponentInternalCalls.AudioListenerComponent_SetRolloffScale(Entity!.ID, value);
    }
}
