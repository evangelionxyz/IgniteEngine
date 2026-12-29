// Copyright (c) 2026 Evangelion Manuhutu

using System;
using Ignite.Core;

namespace Ignite;

[Flags]
public enum TimeGroupMask : uint
{
    None = 0,
    Default = 1u << 0,
    Player = 1u << 1,
    Enemy = 1u << 2,
    VFX = 1u << 3,
    UI = 1u << 4,
    Camera = 1u << 5,
    AllCombat = Default | Player | Enemy,
    All = 0xFFFFFFFFu
}

public enum TimeGroup
{
    Default = 0,
    Player = 1,
    Enemy = 2,
    VFX = 3,
    UI = 4,
    Camera = 5
}

public static class Time
{
    public static float Elapsed => CoreInternalCalls.Scene_GetTime();
    public static float UnscaledDeltaTime => CoreInternalCalls.Scene_GetRawDeltaTime();
    public static float DeltaTime => CoreInternalCalls.Scene_GetEffectiveDeltaTime();

    public static float TimeScale
    {
        get => CoreInternalCalls.Scene_GetTimeScale();
        set => CoreInternalCalls.Scene_SetTimeScale(value);
    }

    public static bool IsHitStopActive => CoreInternalCalls.Scene_IsHitStopActive();

    public static void TriggerHitStop(
        float durationSeconds,
        float scale = 0.0f,
        TimeGroupMask mask = TimeGroupMask.AllCombat,
        ulong[]? entityIds = null)
    {
        CoreInternalCalls.Scene_TriggerHitStop(durationSeconds, scale, (uint)mask, entityIds);
    }
}
