// Copyright (c) 2026 Evangelion Manuhutu

using System;
using System.Collections.Generic;
using Ignite.Core;

namespace Ignite;

public enum InputDeviceType : byte
{
    KeyboardMouse = 0,
    Xbox = 1,
    PlayStation = 2,
    GenericGamepad = 3
}

public enum InputTriggerEvent : byte
{
    None = 0,
    Started = 1,
    Triggered = 2,
    Completed = 3,
    Canceled = 4
}

public readonly struct InputActionValue
{
    public readonly Mathf.Vector2 Value;
    public readonly float ElapsedSec;
    public readonly float HoldProgress;
    public readonly InputTriggerEvent EventType;

    public InputActionValue(Mathf.Vector2 value, float elapsedSec, float holdProgress, InputTriggerEvent eventType)
    {
        Value = value;
        ElapsedSec = elapsedSec;
        HoldProgress = holdProgress;
        EventType = eventType;
    }

    public bool AsBool => Value.Length() >= 0.5f || EventType == InputTriggerEvent.Triggered;
    public float AsAxis1D => Value.X;
    public Mathf.Vector2 AsAxis2D => Value;
}

public static class EnhancedInput
{
    private static readonly Dictionary<(string action, InputTriggerEvent ev), List<Action<InputActionValue>>> s_Bindings = new();

    public static void PushContext(ulong contextHandle, int priority = 0)
        => CoreInternalCalls.EnhancedInput_PushContext(contextHandle, priority);

    public static void PushContextByPath(string path, int priority = 0)
        => CoreInternalCalls.EnhancedInput_PushContextByPath(path, priority);

    public static void PopContext(ulong contextHandle)
        => CoreInternalCalls.EnhancedInput_PopContext(contextHandle);

    public static void PopContextByName(string contextName)
        => CoreInternalCalls.EnhancedInput_PopContextByName(contextName);

    public static void ClearContexts()
        => CoreInternalCalls.EnhancedInput_ClearContexts();

    public static bool GetBool(string actionName)
        => CoreInternalCalls.EnhancedInput_GetBool(actionName);

    public static float GetAxis1D(string actionName)
        => CoreInternalCalls.EnhancedInput_GetAxis1D(actionName);

    public static Mathf.Vector2 GetAxis2D(string actionName)
        => CoreInternalCalls.EnhancedInput_GetAxis2D(actionName);

    public static float GetHoldProgress(string actionName)
        => CoreInternalCalls.EnhancedInput_GetHoldProgress(actionName);

    public static InputDeviceType ActiveDevice
        => (InputDeviceType)CoreInternalCalls.Input_GetActiveDeviceType();

    public static bool Rumble(float lowFreq, float highFreq, uint durationMs)
        => CoreInternalCalls.Input_SetGamepadRumble(lowFreq, highFreq, durationMs);

    public static void BeginRebind(string actionName, uint bindingIndex = 0)
        => CoreInternalCalls.EnhancedInput_BeginRebind(actionName, bindingIndex);

    public static void CancelRebind()
        => CoreInternalCalls.EnhancedInput_CancelRebind();

    public static void BindAction(string actionName, InputTriggerEvent triggerEvent, Action<InputActionValue> callback)
    {
        if (string.IsNullOrEmpty(actionName) || callback == null) return;
        var key = (actionName, triggerEvent);
        if (!s_Bindings.TryGetValue(key, out var list))
        {
            list = new List<Action<InputActionValue>>();
            s_Bindings[key] = list;
        }
        list.Add(callback);
    }

    public static void UnbindAction(string actionName, InputTriggerEvent triggerEvent, Action<InputActionValue> callback)
    {
        if (string.IsNullOrEmpty(actionName) || callback == null) return;
        if (s_Bindings.TryGetValue((actionName, triggerEvent), out var list))
            list.Remove(callback);
    }

    public static void Internal_Pump()
    {
        var events = CoreInternalCalls.EnhancedInput_DrainEvents(64);
        if (events.Length == 0 || s_Bindings.Count == 0) return;
        foreach (var e in events)
        {
            if (s_Bindings.TryGetValue((e.Name, e.EventType), out var list))
            {
                var snapshot = list.ToArray();
                var val = new InputActionValue(e.Value, e.ElapsedSec, e.HoldProgress, e.EventType);
                foreach (var cb in snapshot)
                    cb(val);
            }
        }
    }
}
