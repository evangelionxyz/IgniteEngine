// Copyright (c) 2026 Evangelion Manuhutu

using Ignite.Core;

namespace Ignite;

public static class UI
{
    public static bool SetText(string elementId, string text) => CoreInternalCalls.UI_SetElementText(elementId, text);
    public static bool SetStyle(string elementId, string property, string value) => CoreInternalCalls.UI_SetElementStyle(elementId, property, value);
    public static bool SetClass(string elementId, string className, bool active) => CoreInternalCalls.UI_SetElementClass(elementId, className, active);
    public static bool SetAttribute(string elementId, string attribute, string value) => CoreInternalCalls.UI_SetElementAttribute(elementId, attribute, value);
    public static bool IsTextInputFocused => CoreInternalCalls.UI_IsTextInputFocused();
    public static void ToggleDebugger() => CoreInternalCalls.UI_ToggleDebugger();
    public static void SetDebuggerVisible(bool visible) => CoreInternalCalls.UI_SetDebuggerVisible(visible);
    public static bool ProcessGamepadNav(int navAction) => CoreInternalCalls.UI_ProcessGamepadNav(navAction);

    public static UIWorldMarkerProjection WorldToScreenEx(Mathf.Vector3 worldPos, float minScale = 0.6f, float maxScale = 1.25f, float maxDist = 40.0f)
    {
        bool valid = CoreInternalCalls.Camera_WorldToScreenEx(
            worldPos, out var dp, out float depth, out bool behind, out bool onScreen, out var clamped, out float angle, out float dist);
        float t = maxDist > 0.01f ? System.Math.Clamp(dist / maxDist, 0.0f, 1.0f) : 0.0f;
        float scale = maxScale + (minScale - maxScale) * t;
        return new UIWorldMarkerProjection(valid, dp, clamped, depth, behind, onScreen, angle, dist, scale);
    }
}
