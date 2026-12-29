// Copyright (c) 2026 Evangelion Manuhutu

using System;
using System.Collections.Generic;
using Ignite.Core;

namespace Ignite;

public static class Timer
{
    private static readonly Dictionary<ulong, Action> s_Callbacks = new();
    private static readonly ulong[] s_IdsBuffer = new ulong[64];
    private static readonly byte[] s_FinishedBuffer = new byte[64];

    public static ulong After(float delaySeconds, Action callback, ulong ownerEntityId = 0)
    {
        if (callback == null) return 0;
        ulong id = CoreInternalCalls.Timer_ScheduleAfter(delaySeconds, ownerEntityId);
        if (id != 0) s_Callbacks[id] = callback;
        return id;
    }

    public static ulong Every(float intervalSeconds, Action callback, uint maxRepeats = 0, ulong ownerEntityId = 0)
    {
        if (callback == null) return 0;
        ulong id = CoreInternalCalls.Timer_ScheduleEvery(intervalSeconds, maxRepeats, ownerEntityId);
        if (id != 0) s_Callbacks[id] = callback;
        return id;
    }

    public static ulong NextFrame(Action callback, ulong ownerEntityId = 0)
    {
        if (callback == null) return 0;
        ulong id = CoreInternalCalls.Timer_ScheduleNextFrame(ownerEntityId);
        if (id != 0) s_Callbacks[id] = callback;
        return id;
    }

    public static bool Cancel(ulong id)
    {
        s_Callbacks.Remove(id);
        return CoreInternalCalls.Timer_Cancel(id);
    }

    public static bool Pause(ulong id) => CoreInternalCalls.Timer_Pause(id);
    public static bool Resume(ulong id) => CoreInternalCalls.Timer_Resume(id);

    public static void CancelAllForEntity(ulong ownerEntityId)
    {
        CoreInternalCalls.Timer_CancelAllForEntity(ownerEntityId);
    }

    public static void ClearAll() => s_Callbacks.Clear();

    internal static void Internal_Pump()
    {
        while (true)
        {
            uint count = CoreInternalCalls.Timer_DrainFired(s_IdsBuffer, s_FinishedBuffer);
            if (count == 0) break;

            for (uint i = 0; i < count; i++)
            {
                ulong id = s_IdsBuffer[i];
                bool finished = s_FinishedBuffer[i] != 0;
                if (s_Callbacks.TryGetValue(id, out var cb))
                {
                    if (finished) s_Callbacks.Remove(id);
                    try { cb(); }
                    catch (Exception ex) { Debug.Log($"[Timer] Callback failed for task {id}: {ex.Message}", Debug.LogLevel.Error); }
                }
            }

            if (count < s_IdsBuffer.Length) break;
        }
    }
}
