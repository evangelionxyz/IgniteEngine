// Copyright (c) 2026 Evangelion Manuhutu

using Ignite.Core;

namespace Ignite;

public static class CameraManager
{
    public static void AddTrauma(float amount, float decay = 1.6f) =>
        CoreInternalCalls.Camera_AddTrauma(amount, decay);

    public static void AddImpulse(Mathf.Vector3 direction, float strength = 1.0f) =>
        CoreInternalCalls.Camera_AddImpulse(direction, strength);

    public static ulong ActiveVirtualCameraId =>
        CoreInternalCalls.Camera_GetActiveVirtualCamera();

    public static Entity? GetActiveVirtualCamera()
    {
        ulong id = CoreInternalCalls.Camera_GetActiveVirtualCamera();
        return id == 0 ? null : new Entity(id);
    }

    public static void SetActiveVirtualCamera(Entity virtualCamera, int priority = 10)
    {
        if (virtualCamera != null && virtualCamera.ID != 0)
            CoreInternalCalls.Camera_SetActiveVirtualCamera(virtualCamera.ID, priority);
    }
}
