// Copyright (c) 2026 Evangelion Manuhutu

using System;
using System.Collections.Generic;

namespace Ignite;

public class TriggerVolume : Entity
{
    public bool OneShot { get; set; } = false;
    public GameplayTag RequiredTag { get; set; } = default;

    public event Action<Entity>? OnEntityEntered;
    public event Action<Entity>? OnEntityExited;

    private bool _triggered;
    private readonly HashSet<ulong> _occupants = new();

    public IReadOnlyCollection<ulong> Occupants => _occupants;
    public bool HasTriggered => _triggered;

    private bool PassesFilter(Entity other)
    {
        if (OneShot && _triggered)
            return false;
        if (RequiredTag.IsEmpty)
            return true;
        return other.TryGetComponent<GameplayTagComponent>(out var tags) && tags != null && tags.HasTag(RequiredTag);
    }

    public override void OnTriggerEnter(Entity other)
    {
        if (other == null || !PassesFilter(other))
            return;
        _occupants.Add(other.ID);
        _triggered = true;
        OnEntityEntered?.Invoke(other);
    }

    public override void OnTriggerExit(Entity other)
    {
        if (other == null)
            return;
        if (_occupants.Remove(other.ID))
            OnEntityExited?.Invoke(other);
    }

    public void ResetTrigger()
    {
        _triggered = false;
        _occupants.Clear();
    }
}
