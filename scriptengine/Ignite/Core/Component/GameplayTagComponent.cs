// Copyright (c) 2026 Evangelion Manuhutu

using System;
using Ignite.Core.Component;

namespace Ignite;

public class GameplayTagComponent : IComponent
{
    public void AddTag(string tag) => ComponentInternalCalls.GameplayTagComponent_AddTag(Entity!.ID, tag);
    public void AddTag(GameplayTag tag) => ComponentInternalCalls.GameplayTagComponent_AddTag(Entity!.ID, tag.Name);
    public void RemoveTag(string tag) => ComponentInternalCalls.GameplayTagComponent_RemoveTag(Entity!.ID, tag);
    public void RemoveTag(GameplayTag tag) => ComponentInternalCalls.GameplayTagComponent_RemoveTag(Entity!.ID, tag.Name);
    public void ClearTags() => ComponentInternalCalls.GameplayTagComponent_ClearTags(Entity!.ID);
    public bool HasTag(string tag) => ComponentInternalCalls.GameplayTagComponent_HasTag(Entity!.ID, tag);
    public bool HasTag(GameplayTag tag) => ComponentInternalCalls.GameplayTagComponent_HasTag(Entity!.ID, tag.Name);

    public string[] GetTags()
    {
        string csv = ComponentInternalCalls.GameplayTagComponent_GetTagsCsv(Entity!.ID);
        return string.IsNullOrEmpty(csv)
            ? Array.Empty<string>()
            : csv.Split(',', StringSplitOptions.RemoveEmptyEntries);
    }
}
