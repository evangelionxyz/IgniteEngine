// Copyright (c) 2026 Evangelion Manuhutu

using Ignite.Core;

namespace Ignite;

public static class PersistentStore
{
    public static void SetString(string key, string value) => CoreInternalCalls.GameStore_SetString(key, value);
    public static string GetString(string key, string defaultValue = "") => CoreInternalCalls.GameStore_GetString(key, defaultValue);
    public static void SetInt(string key, long value) => CoreInternalCalls.GameStore_SetInt(key, value);
    public static long GetInt(string key, long defaultValue = 0) => CoreInternalCalls.GameStore_GetInt(key, defaultValue);
    public static void SetFloat(string key, double value) => CoreInternalCalls.GameStore_SetFloat(key, value);
    public static double GetFloat(string key, double defaultValue = 0.0) => CoreInternalCalls.GameStore_GetFloat(key, defaultValue);
    public static void SetBool(string key, bool value) => CoreInternalCalls.GameStore_SetBool(key, value);
    public static bool GetBool(string key, bool defaultValue = false) => CoreInternalCalls.GameStore_GetBool(key, defaultValue);
    public static void Clear() => CoreInternalCalls.GameStore_Clear();
}

public abstract class GameInstance
{
    public static GameInstance? Current { get; set; }

    public virtual void OnInit() { }
    public virtual void OnBeforeSceneUnload(ulong nextSceneHandle) { }
    public virtual void OnAfterSceneLoad(ulong activeSceneHandle) { }
    public virtual void OnShutdown() { }
}
