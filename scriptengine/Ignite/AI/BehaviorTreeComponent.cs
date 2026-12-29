// Copyright (c) 2026 Evangelion Manuhutu

using System;
using System.Collections.Generic;
using Ignite.Core.Component;
using static Ignite.Mathf;

namespace Ignite;

public enum BTStatus : int
{
    Success = 0,
    Failure = 1,
    Running = 2,
}

public readonly struct BTNode
{
    public readonly ulong Handle;
    internal BTNode(ulong handle) { Handle = handle; }
}

public static class BT
{
    private static bool s_CallbackRegistered;
    private static ulong s_NextCallbackKey = 1;
    private static readonly Dictionary<ulong, Func<float, ulong, int>> s_Callbacks = new();
    private static readonly ComponentNativeAPI.Funcs.ManagedBTCallbackFn s_PinnedCallback = DispatchLeaf;

    private static int DispatchLeaf(ulong callbackKey, float deltaTime, ulong entityId)
    {
        if (s_Callbacks.TryGetValue(callbackKey, out var fn))
        {
            try { return fn(deltaTime, entityId); }
            catch (Exception ex)
            {
                Debug.Log($"[BT] Managed node callback failed (key={callbackKey}): {ex.Message}", Debug.LogLevel.Error);
            }
        }
        return (int)BTStatus.Failure;
    }

    private static void EnsureCallbackRegistered()
    {
        if (!s_CallbackRegistered)
        {
            ComponentInternalCalls.BT_SetManagedNodeCallback(s_PinnedCallback);
            s_CallbackRegistered = true;
        }
    }

    private static ulong[] ToHandles(BTNode[] children)
    {
        var arr = new ulong[children.Length];
        for (int i = 0; i < children.Length; i++) arr[i] = children[i].Handle;
        return arr;
    }

    public static BTNode Selector(string name, params BTNode[] children) => new(ComponentInternalCalls.BT_CreateCompositeNode(0, name, ToHandles(children)));
    public static BTNode ReactiveSelector(string name, params BTNode[] children) => new(ComponentInternalCalls.BT_CreateCompositeNode(1, name, ToHandles(children)));
    public static BTNode Sequence(string name, params BTNode[] children) => new(ComponentInternalCalls.BT_CreateCompositeNode(2, name, ToHandles(children)));
    public static BTNode Parallel(string name, params BTNode[] children) => new(ComponentInternalCalls.BT_CreateCompositeNode(3, name, ToHandles(children)));

    public static BTNode Inverter(string name, BTNode child) => new(ComponentInternalCalls.BT_CreateDecoratorNode(0, name, child.Handle, 0f));
    public static BTNode Repeater(string name, BTNode child, uint maxCount = 0) => new(ComponentInternalCalls.BT_CreateDecoratorNode(1, name, child.Handle, maxCount));
    public static BTNode Cooldown(string name, BTNode child, float seconds) => new(ComponentInternalCalls.BT_CreateDecoratorNode(2, name, child.Handle, seconds));
    public static BTNode Wait(string name, float duration) => new(ComponentInternalCalls.BT_CreateWaitNode(name, duration));

    public static BTNode Condition(string name, Func<float, ulong, bool> predicate)
    {
        EnsureCallbackRegistered();
        ulong key = s_NextCallbackKey++;
        s_Callbacks[key] = (dt, eid) => predicate(dt, eid) ? 1 : 0;
        return new BTNode(ComponentInternalCalls.BT_CreateLeafNode(0, name, key));
    }

    public static BTNode Action(string name, Func<float, ulong, BTStatus> action)
    {
        EnsureCallbackRegistered();
        ulong key = s_NextCallbackKey++;
        s_Callbacks[key] = (dt, eid) => (int)action(dt, eid);
        return new BTNode(ComponentInternalCalls.BT_CreateLeafNode(1, name, key));
    }
}

public sealed class BehaviorTreeComponent : IComponent
{
    public string TreeName
    {
        get => ComponentInternalCalls.BehaviorTreeComponent_GetTreeName(Entity!.ID);
        set => ComponentInternalCalls.BehaviorTreeComponent_SetTreeName(Entity!.ID, value);
    }

    public bool Enabled
    {
        get => ComponentInternalCalls.BehaviorTreeComponent_GetEnabled(Entity!.ID);
        set => ComponentInternalCalls.BehaviorTreeComponent_SetEnabled(Entity!.ID, value);
    }

    public float TickInterval
    {
        get => ComponentInternalCalls.BehaviorTreeComponent_GetTickInterval(Entity!.ID);
        set => ComponentInternalCalls.BehaviorTreeComponent_SetTickInterval(Entity!.ID, value);
    }

    public float SightRange
    {
        get => ComponentInternalCalls.BehaviorTreeComponent_GetSightRange(Entity!.ID);
        set => ComponentInternalCalls.BehaviorTreeComponent_SetSightRange(Entity!.ID, value);
    }

    public float SightHalfAngle
    {
        get => ComponentInternalCalls.BehaviorTreeComponent_GetSightHalfAngle(Entity!.ID);
        set => ComponentInternalCalls.BehaviorTreeComponent_SetSightHalfAngle(Entity!.ID, value);
    }

    public float HearingRange
    {
        get => ComponentInternalCalls.BehaviorTreeComponent_GetHearingRange(Entity!.ID);
        set => ComponentInternalCalls.BehaviorTreeComponent_SetHearingRange(Entity!.ID, value);
    }

    public bool CanSeeTarget => ComponentInternalCalls.BehaviorTreeComponent_GetCanSeeTarget(Entity!.ID);
    public bool HasAlert => ComponentInternalCalls.BehaviorTreeComponent_GetHasAlert(Entity!.ID);
    public bool HasHeardSound => ComponentInternalCalls.BehaviorTreeComponent_GetHasHeardSound(Entity!.ID);
    public Vector3 LastKnownTargetPos => ComponentInternalCalls.BehaviorTreeComponent_GetLastKnownTargetPos(Entity!.ID);
    public Vector3 LastHeardPos => ComponentInternalCalls.BehaviorTreeComponent_GetLastHeardPos(Entity!.ID);
    public ulong PerceivedTargetUUID => ComponentInternalCalls.BehaviorTreeComponent_GetPerceivedTargetUUID(Entity!.ID);

    public void NotifySound(Vector3 pos, float radius) => ComponentInternalCalls.BehaviorTreeComponent_NotifySound(Entity!.ID, pos, radius);
    public void Reset() => ComponentInternalCalls.BehaviorTreeComponent_Reset(Entity!.ID);
    public void SetRoot(BTNode root) => ComponentInternalCalls.BehaviorTreeComponent_SetRootNode(Entity!.ID, root.Handle);

    public void SetBool(string key, bool value) => ComponentInternalCalls.BehaviorTreeComponent_SetBBBool(Entity!.ID, key, value);
    public bool GetBool(string key, bool defaultValue = false) => ComponentInternalCalls.BehaviorTreeComponent_GetBBBool(Entity!.ID, key, defaultValue);
    public void SetInt(string key, int value) => ComponentInternalCalls.BehaviorTreeComponent_SetBBInt(Entity!.ID, key, value);
    public int GetInt(string key, int defaultValue = 0) => ComponentInternalCalls.BehaviorTreeComponent_GetBBInt(Entity!.ID, key, defaultValue);
    public void SetFloat(string key, float value) => ComponentInternalCalls.BehaviorTreeComponent_SetBBFloat(Entity!.ID, key, value);
    public float GetFloat(string key, float defaultValue = 0f) => ComponentInternalCalls.BehaviorTreeComponent_GetBBFloat(Entity!.ID, key, defaultValue);
    public void SetVec3(string key, Vector3 value) => ComponentInternalCalls.BehaviorTreeComponent_SetBBVec3(Entity!.ID, key, value);
    public Vector3 GetVec3(string key, Vector3? defaultValue = null) => ComponentInternalCalls.BehaviorTreeComponent_GetBBVec3(Entity!.ID, key, defaultValue ?? Vector3.Zero);
    public void SetString(string key, string value) => ComponentInternalCalls.BehaviorTreeComponent_SetBBString(Entity!.ID, key, value);
    public string GetString(string key) => ComponentInternalCalls.BehaviorTreeComponent_GetBBString(Entity!.ID, key);
    public void SetUInt64(string key, ulong value) => ComponentInternalCalls.BehaviorTreeComponent_SetBBUInt64(Entity!.ID, key, value);
    public ulong GetUInt64(string key, ulong defaultValue = 0) => ComponentInternalCalls.BehaviorTreeComponent_GetBBUInt64(Entity!.ID, key, defaultValue);
}
