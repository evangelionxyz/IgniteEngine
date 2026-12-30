// Copyright (c) 2026 Evangelion Manuhutu

using System;

namespace Ignite;

public struct UISpring
{
    public float Value;
    public float Velocity;
    public float Stiffness;
    public float Damping;

    public UISpring(float initialValue = 0.0f, float stiffness = 180.0f, float damping = 22.0f)
    {
        Value = initialValue;
        Velocity = 0.0f;
        Stiffness = stiffness;
        Damping = damping;
    }

    public float Step(float target, float unscaledDt)
    {
        unscaledDt = Math.Clamp(unscaledDt, 0.0f, 0.05f);
        float force = -Stiffness * (Value - target) - Damping * Velocity;
        Velocity += force * unscaledDt;
        Value += Velocity * unscaledDt;
        return Value;
    }

    public void Snap(float value)
    {
        Value = value;
        Velocity = 0.0f;
    }

    public static Mathf.Vector2 ParallaxTilt2D(Mathf.Vector2 normalizedPointerOffset, float maxDegrees = 6.0f)
    {
        float x = Math.Clamp(normalizedPointerOffset.X, -1.0f, 1.0f);
        float y = Math.Clamp(normalizedPointerOffset.Y, -1.0f, 1.0f);
        return new Mathf.Vector2(-y * maxDegrees, x * maxDegrees);
    }
}
