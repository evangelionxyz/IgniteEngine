// Copyright (c) 2026 Evangelion Manuhutu

using System;

using Ignite.Core.Component;
using static Ignite.Mathf;

namespace Ignite;

public class Entity : IgniteObject
{
    internal Entity(ulong id): base(id) { }
    protected Entity(): base(0) { }

    public Vector3 Translation
    {
        get
        {
            ComponentInternalCalls.TransformComponent_GetTranslation(ID, out Vector3 translation);
            return translation;
        }
        set => ComponentInternalCalls.TransformComponent_SetTranslation(ID, value);
    }

    public Quaternion Rotation
    {
        get
        {
            ComponentInternalCalls.TransformComponent_GetRotation(ID, out Quaternion quat);
            return quat;
        }
        set => ComponentInternalCalls.TransformComponent_SetRotation(ID, value);
    }

    public Vector3 Scale
    {
        get
        {
            ComponentInternalCalls.TransformComponent_GetScale(ID, out Vector3 scale);
            return scale;
        }
        set => ComponentInternalCalls.TransformComponent_SetScale(ID, value);
    }

    public bool Visible
    {
        get
        {
            ComponentInternalCalls.Entity_GetVisibility(ID, out bool result);
            return result;
        }

        set => ComponentInternalCalls.Entity_SetVisibility(ID, value);
    }

    public void Destroy()
    {
        ComponentInternalCalls.Entity_Destroy(ID);
    }

    public T? As<T>() where T : Entity, new()
    {
        object? instance = ComponentInternalCalls.GetScriptInstance(ID);
        return instance as T;
    }

    public T AddComponent<T>() where T : IComponent, new()
    {
        if (HasComponent<T>())
            return GetComponent<T>()!;

        T component = new() { Entity = this };
        Type componentType = typeof(T);
        ComponentInternalCalls.Entity_AddComponent(ID, componentType);
        return component;
    }

    public bool HasComponent<T>() where T : IComponent, new()
    {
        Type componentType = typeof(T);
        return ComponentInternalCalls.Entity_HasComponent(ID, componentType);
    }

    public void RemoveComponent<T>() where T : IComponent, new()
    {
        Type componentType = typeof(T);
        ComponentInternalCalls.Entity_RemoveComponent(ID, componentType);
    }

    public T? GetComponent<T>() where T : IComponent, new()
    {
        if (!HasComponent<T>())
            return default;

        return new T { Entity = this };
    }

    public bool TryGetComponent<T>(out T? component) where T : IComponent, new()
    {
        if (!HasComponent<T>())
        {
            component = default;
            return false;
        }

        component = new T { Entity = this };
        return true;
    }

    public T GetOrAddComponent<T>() where T : IComponent, new()
    {
        if (HasComponent<T>())
            return new T { Entity = this };

        return AddComponent<T>();
    }

    public ulong Delay(float seconds, Action callback) => Timer.After(seconds, callback, ID);
    public ulong Every(float interval, Action callback, uint maxRepeats = 0) => Timer.Every(interval, callback, maxRepeats, ID);

    public string GetName()
    {
        return ComponentInternalCalls.Entity_GetName(ID);
    }

    // Instantiate function
    public static Entity Instantiate(string name, Vector3 translation)
    {
        ulong entityID = ComponentInternalCalls.Entity_Instantiate(name, translation);
        return new Entity(entityID);
    }

    public static Entity Instantiate(Entity entity)
    {
        ulong entityID = ComponentInternalCalls.Entity_Instantiate(entity.ID, entity.Translation);
        return new Entity(entityID);
    }

    public static Entity Instantiate(Entity entity, Vector3 translation)
    {
        ulong entityID = ComponentInternalCalls.Entity_Instantiate(entity.ID, translation);
        return new Entity(entityID);
    }

    public static void Destroy(Entity entity)
    {
        ComponentInternalCalls.Entity_Destroy(entity.ID);
    }

    public static Entity? FindEntity(string name)
    {
        ulong entityID = ComponentInternalCalls.Entity_FindEntity(name);
        if (entityID == 0)
            return null;

        return new Entity(entityID);
    }

    public Entity? FindChild(string childName)
    {
        ulong entityID = ComponentInternalCalls.Entity_FindChildEntity(ID, childName);
        if (entityID == 0)
            return null;
        return new Entity(entityID);
    }

    public bool IsParent(Entity entity)
    {
        return ComponentInternalCalls.Entity_IsParent(ID, entity.ID);
    }

    public Entity? GetParent()
    {
        ulong parentID = ComponentInternalCalls.Entity_GetParent(ID);
        if (parentID == 0)
            return null;
        return new Entity(parentID);
    }

    public virtual void OnCollisionEnter(Collision collision) { }
    public virtual void OnCollisionStay(Collision collision) { }
    public virtual void OnCollisionExit(Collision collision) { }

    public virtual void OnTriggerEnter(Entity other) { }
    public virtual void OnTriggerStay(Entity other) { }
    public virtual void OnTriggerExit(Entity other) { }

    public virtual void OnTargetSpotted(Entity target) { }
    public virtual void OnTargetLost(Entity target) { }
    public virtual void OnSoundHeard(Vector3 position, float radius, Entity? source) { }

    public virtual void OnAnimNotify(string notifyName) { }
    public virtual void OnAnimNotifyBegin(string notifyName) { }
    public virtual void OnAnimNotifyTick(string notifyName, float deltaTime, float normalizedProgress) { }
    public virtual void OnAnimNotifyEnd(string notifyName) { }

    public virtual void OnBodyActivated() { }
    public virtual void OnBodyDeactivated() { }

    public virtual void OnNetworkClientJoined(uint clientId, string clientName) { }
    public virtual void OnNetworkClientLeft(uint clientId, string clientName) { }
    public virtual void OnNetworkConnected(uint clientId) { }
    public virtual void OnNetworkDisconnected(uint clientId) { }
    public virtual void OnNetworkInput(uint clientId, float moveX, float moveY, ushort buttons, float yaw, float deltaTime) { }

    // Internal entry-points called by ScriptInstance::InvokeOnCollision* / Trigger* / Perception*
    internal void Internal_OnCollisionEnterNative(ulong otherID, float px, float py, float pz, float nx, float ny, float nz)
        => OnCollisionEnter(new Collision(new Entity(otherID), new Vector3(px, py, pz), new Vector3(nx, ny, nz)));
    internal void Internal_OnCollisionStayNative(ulong otherID, float px, float py, float pz, float nx, float ny, float nz)
        => OnCollisionStay(new Collision(new Entity(otherID), new Vector3(px, py, pz), new Vector3(nx, ny, nz)));
    internal void Internal_OnCollisionExitNative(ulong otherID, float px, float py, float pz, float nx, float ny, float nz)
        => OnCollisionExit(new Collision(new Entity(otherID), new Vector3(px, py, pz), new Vector3(nx, ny, nz)));

    internal void Internal_OnTriggerEnterNative(ulong otherID) => OnTriggerEnter(new Entity(otherID));
    internal void Internal_OnTriggerStayNative(ulong otherID) => OnTriggerStay(new Entity(otherID));
    internal void Internal_OnTriggerExitNative(ulong otherID) => OnTriggerExit(new Entity(otherID));

    internal void Internal_OnTargetSpottedNative(ulong targetID) => OnTargetSpotted(new Entity(targetID));
    internal void Internal_OnTargetLostNative(ulong targetID) => OnTargetLost(new Entity(targetID));
    internal void Internal_OnSoundHeardNative(float sx, float sy, float sz, float radius, ulong sourceID)
        => OnSoundHeard(new Vector3(sx, sy, sz), radius, sourceID != 0 ? new Entity(sourceID) : null);

    internal void Internal_OnAnimNotifyNative(ulong nameUtf8Ptr)
        => OnAnimNotify(Ignite.Core.NativeObject.Utf8ToString((IntPtr)(long)nameUtf8Ptr) ?? string.Empty);
    internal void Internal_OnAnimNotifyBeginNative(ulong nameUtf8Ptr)
        => OnAnimNotifyBegin(Ignite.Core.NativeObject.Utf8ToString((IntPtr)(long)nameUtf8Ptr) ?? string.Empty);
    internal void Internal_OnAnimNotifyTickNative(ulong nameUtf8Ptr, float deltaTime, float normalizedProgress)
        => OnAnimNotifyTick(Ignite.Core.NativeObject.Utf8ToString((IntPtr)(long)nameUtf8Ptr) ?? string.Empty, deltaTime, normalizedProgress);
    internal void Internal_OnAnimNotifyEndNative(ulong nameUtf8Ptr)
        => OnAnimNotifyEnd(Ignite.Core.NativeObject.Utf8ToString((IntPtr)(long)nameUtf8Ptr) ?? string.Empty);

    // Internal entry-points called by ScriptInstance::InvokeOnBodyActivated/Deactivated
    // Named distinctly to avoid overload ambiguity with the public virtual methods.
    internal void Internal_OnBodyActivatedNative() => OnBodyActivated();
    internal void Internal_OnBodyDeactivatedNative() => OnBodyDeactivated();

    // Internal entry-points called by ScriptInstance::InvokeOnNetwork*
    internal void Internal_OnNetworkClientJoinedNative(uint clientId, ulong clientNameUtf8Ptr)
        => OnNetworkClientJoined(clientId, Ignite.Core.NativeObject.Utf8ToString((IntPtr)(long)clientNameUtf8Ptr) ?? string.Empty);

    internal void Internal_OnNetworkClientLeftNative(uint clientId, ulong clientNameUtf8Ptr)
        => OnNetworkClientLeft(clientId, Ignite.Core.NativeObject.Utf8ToString((IntPtr)(long)clientNameUtf8Ptr) ?? string.Empty);

    internal void Internal_OnNetworkConnectedNative(uint clientId) => OnNetworkConnected(clientId);
    internal void Internal_OnNetworkDisconnectedNative(uint clientId) => OnNetworkDisconnected(clientId);
    internal void Internal_OnNetworkInputNative(uint clientId, float moveX, float moveY, ushort buttons, float yaw, float deltaTime)
        => OnNetworkInput(clientId, moveX, moveY, buttons, yaw, deltaTime);
}
