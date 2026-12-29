// Copyright (c) 2026 Evangelion Manuhutu

using System;

namespace Ignite;

public readonly struct GameplayTag : IEquatable<GameplayTag>
{
    public string Name { get; }

    public GameplayTag(string name)
    {
        Name = name ?? string.Empty;
    }

    public bool IsEmpty => string.IsNullOrEmpty(Name);

    public bool Matches(GameplayTag query) => Matches(Name, query.Name);

    public bool Matches(string query) => Matches(Name, query);

    public static bool Matches(string candidate, string query)
    {
        if (string.IsNullOrEmpty(candidate) || string.IsNullOrEmpty(query))
            return false;
        if (string.Equals(candidate, query, StringComparison.Ordinal))
            return true;
        return candidate.Length > query.Length
            && candidate.StartsWith(query, StringComparison.Ordinal)
            && candidate[query.Length] == '.';
    }

    public bool Equals(GameplayTag other) => string.Equals(Name, other.Name, StringComparison.Ordinal);
    public override bool Equals(object? obj) => obj is GameplayTag other && Equals(other);
    public override int GetHashCode() => StringComparer.Ordinal.GetHashCode(Name ?? string.Empty);
    public override string ToString() => Name ?? string.Empty;

    public static implicit operator GameplayTag(string name) => new(name);
    public static bool operator ==(GameplayTag a, GameplayTag b) => a.Equals(b);
    public static bool operator !=(GameplayTag a, GameplayTag b) => !a.Equals(b);
}
