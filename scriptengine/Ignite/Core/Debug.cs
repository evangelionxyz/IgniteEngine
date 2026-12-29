using Ignite.Core;

namespace Ignite;

public static class Debug
{
    public enum LogLevel : byte
    {
        Trace = 0,
        Debug,
        Info,
        Warn,
        Error,
    }

    public static void Log(string message, LogLevel level = LogLevel.Trace)
    {
        CoreInternalCalls.Debug_Log(message, level);
    }

    public static void DrawLine(Mathf.Vector3 p0, Mathf.Vector3 p1, Mathf.Vector4? color = null)
        => CoreInternalCalls.Debug_DrawLine(p0, p1, color ?? new Mathf.Vector4(0.2f, 0.9f, 0.4f, 1.0f));

    public static void DrawWireSphere(Mathf.Vector3 center, float radius, Mathf.Vector4? color = null, int segments = 16)
        => CoreInternalCalls.Debug_DrawWireSphere(center, radius, color ?? new Mathf.Vector4(0.2f, 0.9f, 0.4f, 1.0f), segments);

    public static void DrawWireBox(Mathf.Vector3 center, Mathf.Vector3 halfExtents, Mathf.Quaternion? rotation = null, Mathf.Vector4? color = null)
        => CoreInternalCalls.Debug_DrawWireBox(center, halfExtents, rotation ?? Mathf.Quaternion.Identity, color ?? new Mathf.Vector4(0.2f, 0.9f, 0.4f, 1.0f));

    public static void DrawCapsule(Mathf.Vector3 center, float radius, float halfHeight, Mathf.Vector4? color = null, int segments = 16)
        => CoreInternalCalls.Debug_DrawCapsule(center, radius, halfHeight, color ?? new Mathf.Vector4(0.2f, 0.9f, 0.4f, 1.0f), segments);

    public static void DrawTextWorld(Mathf.Vector3 position, string text, Mathf.Vector4? color = null, float fontSize = 18.0f)
        => CoreInternalCalls.Debug_DrawTextWorld(position, text, color ?? new Mathf.Vector4(1.0f, 1.0f, 1.0f, 1.0f), fontSize);
}
