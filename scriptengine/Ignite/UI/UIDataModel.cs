// Copyright (c) 2026 Evangelion Manuhutu

using System;
using System.Collections.Generic;
using Ignite.Core;

namespace Ignite;

public static class UIDataModel
{
    private static readonly Dictionary<(string model, string ev), Action<string[]>> s_EventHandlers = new();

    public static bool Create(string modelName) => CoreInternalCalls.UI_CreateDataModel(modelName);
    public static void Destroy(string modelName) => CoreInternalCalls.UI_RemoveDataModel(modelName);

    public static void SetString(string modelName, string key, string value) => CoreInternalCalls.UI_SetDataModelString(modelName, key, value);
    public static void SetInt(string modelName, string key, long value) => CoreInternalCalls.UI_SetDataModelInt(modelName, key, value);
    public static void SetFloat(string modelName, string key, double value) => CoreInternalCalls.UI_SetDataModelFloat(modelName, key, value);
    public static void SetBool(string modelName, string key, bool value) => CoreInternalCalls.UI_SetDataModelBool(modelName, key, value);
    public static void SetStringList(string modelName, string key, string[] items) => CoreInternalCalls.UI_SetDataModelStringList(modelName, key, items);

    public static void OnEvent(string modelName, string eventName, Action<string[]> callback)
    {
        s_EventHandlers[(modelName, eventName)] = callback;
        CoreInternalCalls.UI_BindDataModelEvent(modelName, eventName);
    }

    internal static void Internal_Pump()
    {
        var events = CoreInternalCalls.UI_DrainDataModelEvents(32);
        for (int i = 0; i < events.Length; i++)
        {
            if (s_EventHandlers.TryGetValue((events[i].Model, events[i].Event), out var handler))
                handler.Invoke(events[i].Args);
        }
    }

    public static void ClearHandlers() => s_EventHandlers.Clear();
}
