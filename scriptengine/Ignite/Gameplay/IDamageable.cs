// Copyright (c) 2026 Evangelion Manuhutu

namespace Ignite;

public struct DamageInfo
{
    public float Amount;
    public Entity? Instigator;
    public Mathf.Vector3 HitPoint;
    public Mathf.Vector3 HitNormal;
    public Mathf.Vector3 Impulse;
    public GameplayTag DamageTag;

    public DamageInfo(float amount, Entity? instigator = null, GameplayTag damageTag = default)
    {
        Amount = amount;
        Instigator = instigator;
        HitPoint = Mathf.Vector3.Zero;
        HitNormal = new Mathf.Vector3(0.0f, 1.0f, 0.0f);
        Impulse = Mathf.Vector3.Zero;
        DamageTag = damageTag;
    }
}

public interface IDamageable
{
    float CurrentHealth { get; }
    float MaxHealth { get; }
    bool IsAlive { get; }
    bool ApplyDamage(DamageInfo info);
}
