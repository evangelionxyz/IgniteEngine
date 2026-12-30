// Copyright (c) 2026 Evangelion Manuhutu

using Ignite.Core;

namespace Ignite;

public static class Vfx
{
    public static int Play(string effectPath, Mathf.Vector3 position, Mathf.Vector3 rotationEulerRad = default, float scale = 1.0f, float speed = 1.0f)
        => CoreInternalCalls.Vfx_PlayAtPosition(effectPath, position, rotationEulerRad, scale, speed);

    public static void Stop(int handle) => CoreInternalCalls.Vfx_StopHandle(handle);
}

public static class Decal
{
    public static ulong Spawn(
        Mathf.Vector3 position,
        Mathf.Vector3 normal,
        Mathf.Vector3 extents,
        ulong albedoTextureHandle = 0UL,
        Mathf.Vector4 tint = default,
        float lifetime = 15.0f,
        float fadeOutDuration = 1.0f)
    {
        if (tint.W == 0f && tint.X == 0f && tint.Y == 0f && tint.Z == 0f)
            tint = new Mathf.Vector4(1f, 1f, 1f, 1f);
        return CoreInternalCalls.Decal_Spawn(position, normal, extents, albedoTextureHandle, tint, lifetime, fadeOutDuration);
    }
}
