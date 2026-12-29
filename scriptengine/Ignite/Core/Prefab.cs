// Copyright (c) 2026 Evangelion Manuhutu

using Ignite.Core.Component;
using static Ignite.Mathf;

namespace Ignite;

public static class Prefab
{
    public static Entity? Instantiate(AssetHandle prefabHandle, Vector3 position, Quaternion? rotation = null)
    {
        ulong id = ComponentInternalCalls.Entity_InstantiatePrefabByHandle(prefabHandle.Value, position, rotation ?? Quaternion.Identity);
        return id != 0 ? new Entity(id) : null;
    }

    public static Entity? Instantiate(string prefabPath, Vector3 position, Quaternion? rotation = null)
    {
        ulong id = ComponentInternalCalls.Entity_InstantiatePrefabByPath(prefabPath, position, rotation ?? Quaternion.Identity);
        return id != 0 ? new Entity(id) : null;
    }
}
