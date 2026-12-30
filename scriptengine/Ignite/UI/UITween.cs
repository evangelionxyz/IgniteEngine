// Copyright (c) 2026 Evangelion Manuhutu

using System;
using System.Collections.Generic;

namespace Ignite;

public enum UIEase
{
    Linear = 0,
    EaseOutCubic = 1,
    EaseInOutQuad = 2,
    EaseOutBack = 3
}

public static class UITween
{
    private struct TweenEntry
    {
        public int Id;
        public float From;
        public float To;
        public float Duration;
        public float Elapsed;
        public UIEase Ease;
        public Action<float>? OnUpdate;
        public Action? OnComplete;
    }

    private static readonly List<TweenEntry> s_Tweens = new();
    private static int s_NextId = 1;

    public static int ActiveCount => s_Tweens.Count;

    public static int To(float from, float to, float duration, UIEase ease, Action<float> onUpdate, Action? onComplete = null)
    {
        int id = s_NextId++;
        if (duration <= 1e-5f)
        {
            onUpdate?.Invoke(to);
            onComplete?.Invoke();
            return id;
        }
        s_Tweens.Add(new TweenEntry
        {
            Id = id,
            From = from,
            To = to,
            Duration = duration,
            Elapsed = 0.0f,
            Ease = ease,
            OnUpdate = onUpdate,
            OnComplete = onComplete
        });
        return id;
    }

    public static bool Cancel(int id)
    {
        for (int i = s_Tweens.Count - 1; i >= 0; i--)
        {
            if (s_Tweens[i].Id == id)
            {
                s_Tweens.RemoveAt(i);
                return true;
            }
        }
        return false;
    }

    public static void Clear() => s_Tweens.Clear();

    public static void Update(float unscaledDt)
    {
        if (unscaledDt <= 0.0f || s_Tweens.Count == 0)
            return;
        for (int i = s_Tweens.Count - 1; i >= 0; i--)
        {
            var e = s_Tweens[i];
            e.Elapsed += unscaledDt;
            float t = Math.Clamp(e.Elapsed / e.Duration, 0.0f, 1.0f);
            float eased = Evaluate(e.Ease, t);
            float val = e.From + (e.To - e.From) * eased;
            e.OnUpdate?.Invoke(val);
            if (t >= 1.0f)
            {
                var done = e.OnComplete;
                s_Tweens.RemoveAt(i);
                done?.Invoke();
            }
            else
            {
                s_Tweens[i] = e;
            }
        }
    }

    public static float Evaluate(UIEase ease, float t)
    {
        t = Math.Clamp(t, 0.0f, 1.0f);
        switch (ease)
        {
            case UIEase.EaseOutCubic:
            {
                float inv = 1.0f - t;
                return 1.0f - inv * inv * inv;
            }
            case UIEase.EaseInOutQuad:
                return t < 0.5f ? 2.0f * t * t : 1.0f - MathF.Pow(-2.0f * t + 2.0f, 2.0f) * 0.5f;
            case UIEase.EaseOutBack:
            {
                const float c1 = 1.70158f;
                const float c3 = c1 + 1.0f;
                return 1.0f + c3 * MathF.Pow(t - 1.0f, 3.0f) + c1 * MathF.Pow(t - 1.0f, 2.0f);
            }
            case UIEase.Linear:
            default:
                return t;
        }
    }
}
