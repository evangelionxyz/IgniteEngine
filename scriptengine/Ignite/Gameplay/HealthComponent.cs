// Copyright (c) 2026 Evangelion Manuhutu

using System;

namespace Ignite;

public class HealthComponent : Entity, IDamageable
{
    public float MaxHealth { get; set; } = 100.0f;
    public float CurrentHealth { get; private set; } = 100.0f;
    public float InvulnerabilityDuration { get; set; } = 0.0f;

    public bool IsAlive => CurrentHealth > 0.0f;
    public bool IsInvulnerable => _invulnRemaining > 0.0f;

    public event Action<DamageInfo>? OnDamaged;
    public event Action<DamageInfo>? OnDied;
    public event Action<float>? OnHealed;

    private float _invulnRemaining;
    private bool _deathRaised;

    public void Initialize(float maxHealth)
    {
        MaxHealth = Math.Max(1.0f, maxHealth);
        CurrentHealth = MaxHealth;
        _invulnRemaining = 0.0f;
        _deathRaised = false;
    }

    public override void OnCreate()
    {
        CurrentHealth = MaxHealth;
        _deathRaised = false;
    }

    public override void OnUpdate(float deltaTime)
    {
        if (_invulnRemaining > 0.0f)
            _invulnRemaining = Math.Max(0.0f, _invulnRemaining - deltaTime);
    }

    public void SetInvulnerable(float seconds)
    {
        _invulnRemaining = Math.Max(_invulnRemaining, seconds);
    }

    public bool ApplyDamage(DamageInfo info)
    {
        if (!IsAlive || IsInvulnerable || info.Amount <= 0.0f)
            return false;

        CurrentHealth = Math.Max(0.0f, CurrentHealth - info.Amount);
        if (InvulnerabilityDuration > 0.0f)
            _invulnRemaining = InvulnerabilityDuration;

        OnDamaged?.Invoke(info);

        if (CurrentHealth <= 0.0f && !_deathRaised)
        {
            _deathRaised = true;
            OnDied?.Invoke(info);
        }

        return true;
    }

    public float Heal(float amount)
    {
        if (!IsAlive || amount <= 0.0f)
            return 0.0f;

        float prev = CurrentHealth;
        CurrentHealth = Math.Min(MaxHealth, CurrentHealth + amount);
        float healed = CurrentHealth - prev;
        if (healed > 0.0f)
            OnHealed?.Invoke(healed);
        return healed;
    }

    public void ResetHealth()
    {
        CurrentHealth = MaxHealth;
        _invulnRemaining = 0.0f;
        _deathRaised = false;
    }
}
