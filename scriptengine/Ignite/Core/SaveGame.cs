// Copyright (c) 2026 Evangelion Manuhutu

using System.Collections.Generic;
using Ignite.Core;

namespace Ignite;

public sealed class SaveData
{
    public Dictionary<string, object?> Values { get; } = new();
}

public interface ISaveable
{
    string SaveKey { get; }
    SaveData CaptureState();
    void RestoreState(SaveData data);
}

public static class SaveGame
{
    public static bool SaveSlot(string slotId, string label, string customJson = "{}", bool compress = true)
        => CoreInternalCalls.SaveGame_SaveSlot(slotId, label, customJson, compress);

    public static bool LoadSlot(string slotId, out string customJson)
        => CoreInternalCalls.SaveGame_LoadSlot(slotId, out customJson);

    public static bool DeleteSlot(string slotId)
        => CoreInternalCalls.SaveGame_DeleteSlot(slotId);

    public static bool SlotExists(string slotId)
        => CoreInternalCalls.SaveGame_SlotExists(slotId);

    public static string ListSlotsJson()
        => CoreInternalCalls.SaveGame_ListSlotsJson();

    public static string GetSlotMetaJson(string slotId)
        => CoreInternalCalls.SaveGame_GetSlotMetaJson(slotId);
}
