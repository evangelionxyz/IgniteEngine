// Copyright (c) 2026 Evangelion Manuhutu

using System;
using System.Collections.Generic;

namespace Ignite;

public sealed class GameplayTagContainer
{
    private readonly List<GameplayTag> _tags = new();

    public IReadOnlyList<GameplayTag> Tags => _tags;
    public int Count => _tags.Count;

    public void AddTag(GameplayTag tag)
    {
        if (tag.IsEmpty) return;
        for (int i = 0; i < _tags.Count; i++)
        {
            if (_tags[i] == tag) return;
        }
        _tags.Add(tag);
    }

    public void AddTags(params GameplayTag[] tags)
    {
        foreach (var t in tags) AddTag(t);
    }

    public bool RemoveTag(GameplayTag tag)
    {
        for (int i = 0; i < _tags.Count; i++)
        {
            if (_tags[i] == tag)
            {
                _tags.RemoveAt(i);
                return true;
            }
        }
        return false;
    }

    public void Clear() => _tags.Clear();

    public bool HasTag(GameplayTag query)
    {
        if (query.IsEmpty) return false;
        for (int i = 0; i < _tags.Count; i++)
        {
            if (_tags[i].Matches(query)) return true;
        }
        return false;
    }

    public bool HasAny(params GameplayTag[] queries)
    {
        foreach (var q in queries)
            if (HasTag(q)) return true;
        return false;
    }

    public bool HasAll(params GameplayTag[] queries)
    {
        foreach (var q in queries)
            if (!HasTag(q)) return false;
        return true;
    }

    public string ToCsv()
    {
        if (_tags.Count == 0) return string.Empty;
        var names = new string[_tags.Count];
        for (int i = 0; i < _tags.Count; i++) names[i] = _tags[i].Name;
        return string.Join(',', names);
    }
}
