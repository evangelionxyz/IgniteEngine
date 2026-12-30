// Copyright (c) 2026 Evangelion Manuhutu

namespace Ignite;

public readonly struct UIWorldMarkerProjection
{
    public readonly bool Valid;
    public readonly Mathf.Vector2 ScreenDp;
    public readonly Mathf.Vector2 ClampedDp;
    public readonly float Depth;
    public readonly bool IsBehind;
    public readonly bool IsOnScreen;
    public readonly float EdgeAngleRad;
    public readonly float Distance;
    public readonly float Scale;

    public UIWorldMarkerProjection(
        bool valid,
        Mathf.Vector2 screenDp,
        Mathf.Vector2 clampedDp,
        float depth,
        bool isBehind,
        bool isOnScreen,
        float edgeAngleRad,
        float distance,
        float scale)
    {
        Valid = valid;
        ScreenDp = screenDp;
        ClampedDp = clampedDp;
        Depth = depth;
        IsBehind = isBehind;
        IsOnScreen = isOnScreen;
        EdgeAngleRad = edgeAngleRad;
        Distance = distance;
        Scale = scale;
    }
}
