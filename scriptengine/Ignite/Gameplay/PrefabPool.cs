// Copyright (c) 2026 Evangelion Manuhutu

using System;
using System.Collections.Generic;

namespace Ignite;

public sealed class PrefabPool<T> where T : class
{
    private readonly Func<T> _factory;
    private readonly Action<T>? _onRent;
    private readonly Action<T>? _onReturn;
    private readonly Stack<T> _available = new();
    private readonly HashSet<T> _inUse = new();

    public int AvailableCount => _available.Count;
    public int ActiveCount => _inUse.Count;
    public int TotalCount => _available.Count + _inUse.Count;

    public PrefabPool(Func<T> factory, int prewarmCount = 0, Action<T>? onRent = null, Action<T>? onReturn = null)
    {
        _factory = factory ?? throw new ArgumentNullException(nameof(factory));
        _onRent = onRent;
        _onReturn = onReturn;

        for (int i = 0; i < Math.Max(0, prewarmCount); i++)
        {
            T item = _factory();
            _onReturn?.Invoke(item);
            _available.Push(item);
        }
    }

    public T Rent()
    {
        T item = _available.Count > 0 ? _available.Pop() : _factory();
        _inUse.Add(item);
        _onRent?.Invoke(item);
        return item;
    }

    public bool Return(T item)
    {
        if (item == null || !_inUse.Remove(item))
            return false;
        _onReturn?.Invoke(item);
        _available.Push(item);
        return true;
    }

    public void ReturnAll()
    {
        if (_inUse.Count == 0)
            return;
        var items = new List<T>(_inUse);
        _inUse.Clear();
        for (int i = 0; i < items.Count; i++)
        {
            _onReturn?.Invoke(items[i]);
            _available.Push(items[i]);
        }
    }

    public static PrefabPool<Entity> CreateForPrefab(string prefabPath, int prewarmCount = 0)
    {
        return new PrefabPool<Entity>(
            () => Prefab.Instantiate(prefabPath, Mathf.Vector3.Zero) ?? new Entity(0),
            prewarmCount,
            onRent: e => { if (e.ID != 0) e.Visible = true; },
            onReturn: e => { if (e.ID != 0) e.Visible = false; });
    }
}
