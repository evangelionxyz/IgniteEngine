// Copyright (c) 2026 Evangelion Manuhutu

using Ignite.Core.Component;

namespace Ignite;

public enum BodyType
{
    Static = 0,
    Kinematic = 1,
    Dynamic = 2,
}

public enum MotionQuality
{
    Discrete = 0,
    LinearCast = 1,
}

/// <summary>Holds information about a collision event, similar to Unity's Collision class.</summary>
public class Collision
{
    /// <summary>The other entity involved in the collision.</summary>
    public Entity Other { get; }
    public Mathf.Vector3 ContactPoint { get; }
    public Mathf.Vector3 ContactNormal { get; }

    internal Collision(Entity other)
    {
        Other = other;
        ContactPoint = Mathf.Vector3.Zero;
        ContactNormal = new Mathf.Vector3(0.0f, 1.0f, 0.0f);
    }

    internal Collision(Entity other, Mathf.Vector3 contactPoint, Mathf.Vector3 contactNormal)
    {
        Other = other;
        ContactPoint = contactPoint;
        ContactNormal = contactNormal;
    }
}

public class Collider
{
    public Entity Entity { get; }
    public string name => Entity?.GetName() ?? string.Empty;

    internal Collider(Entity entity)
    {
        Entity = entity;
    }
}

/// <summary>Carries the result of a physics (Jolt narrow-phase) raycast.</summary>
public struct RaycastHit
{
    /// <summary>The entity that was hit (null if nothing was hit).</summary>
    public Entity? Entity;

    /// <summary>World-space position of the contact point.</summary>
    public Mathf.Vector3 Point;

    /// <summary>World-space surface normal at the contact point.</summary>
    public Mathf.Vector3 Normal;

    /// <summary>True when something was hit.</summary>
    public bool IsHit => Entity != null;

    public Collider? collider => Entity != null ? new Collider(Entity) : null;
}

public static class Physics
{
    public static Ray ScreenToWorldRay(Mathf.Vector2 screenPosition)
    {
        ComponentInternalCalls.Scene_GetScreenToWorldRay(screenPosition.X, screenPosition.Y, out Mathf.Vector3 origin, out Mathf.Vector3 direction);
        return new Ray(origin, direction);
    }

    public static bool Raycast(Ray ray, float maxDistance, out RaycastHit hit, uint layerMask = 0xFFFFFFFF)
    {
        ulong entityID = ComponentInternalCalls.Scene_Raycast(
            ray.Origin, ray.Direction, maxDistance, layerMask,
            out Mathf.Vector3 hitPoint, out Mathf.Vector3 hitNormal);

        if (entityID == 0)
        {
            hit = default;
            return false;
        }

        hit = new RaycastHit
        {
            Entity = new Entity(entityID),
            Point  = hitPoint,
            Normal = hitNormal,
        };
        return true;
    }

    public static bool Raycast(Ray ray, out RaycastHit hit, float maxDistance = 1000f, uint layerMask = 0xFFFFFFFF)
    {
        return Raycast(ray, maxDistance, out hit, layerMask);
    }

    public static Entity? Raycast(Ray ray, float maxDistance = 1000f, uint layerMask = 0xFFFFFFFF)
    {
        ulong entityID = ComponentInternalCalls.Scene_Raycast(
            ray.Origin, ray.Direction, maxDistance, layerMask,
            out _, out _);
        return entityID != 0 ? new Entity(entityID) : null;
    }

    public static RaycastHit[] RaycastAll(Ray ray, float maxDistance = 1000f, uint layerMask = 0xFFFFFFFF, int maxHits = 32)
    {
        return ComponentInternalCalls.Scene_RaycastAll(ray.Origin, ray.Direction, maxDistance, layerMask, maxHits);
    }

    public static bool SphereCast(Mathf.Vector3 origin, float radius, Mathf.Vector3 direction, float maxDistance, out RaycastHit hit, uint layerMask = 0xFFFFFFFF)
    {
        ulong entityID = ComponentInternalCalls.Scene_SphereCast(origin, radius, direction, maxDistance, layerMask, out var pt, out var normal, out _);
        if (entityID == 0)
        {
            hit = default;
            return false;
        }
        hit = new RaycastHit { Entity = new Entity(entityID), Point = pt, Normal = normal };
        return true;
    }

    public static Entity[] OverlapSphere(Mathf.Vector3 center, float radius, uint layerMask = 0xFFFFFFFF, int maxHits = 64)
    {
        ulong[] ids = ComponentInternalCalls.Scene_OverlapSphere(center, radius, layerMask, maxHits);
        var result = new Entity[ids.Length];
        for (int i = 0; i < ids.Length; i++) result[i] = new Entity(ids[i]);
        return result;
    }

    public static Entity[] OverlapBox(Mathf.Vector3 center, Mathf.Vector3 halfExtents, Mathf.Quaternion rotation, uint layerMask = 0xFFFFFFFF, int maxHits = 64)
    {
        ulong[] ids = ComponentInternalCalls.Scene_OverlapBox(center, halfExtents, rotation, layerMask, maxHits);
        var result = new Entity[ids.Length];
        for (int i = 0; i < ids.Length; i++) result[i] = new Entity(ids[i]);
        return result;
    }
}
