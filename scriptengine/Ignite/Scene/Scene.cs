// Copyright (c) 2026 Evangelion Manuhutu

using System;
using Ignite.Core;

namespace Ignite;

public static class Scene
{
    /// <summary>
    /// Transitions from the current active scene to the new scene specified by the asset handle.
    /// Note: The transition is deferred and will be executed at the end of the current frame.
    /// </summary>
    /// <param name="handle">The asset handle of the next scene to transition to.</param>
    public static void Load(AssetHandle handle)
    {
        CoreInternalCalls.Scene_Load(handle.Value);
    }

    /// <summary>
    /// Transitions from the current active scene to the new scene specified by its project-relative filepath.
    /// </summary>
    public static void Load(string scenePath)
    {
        CoreInternalCalls.Scene_LoadByPath(scenePath);
    }

    /// <summary>
    /// Stops the active scene (exits Play/Simulate mode in the editor, or closes the standalone runtime).
    /// Note: Deferred to the end of the current frame.
    /// </summary>
    public static void Stop()
    {
        CoreInternalCalls.Scene_Stop();
    }

    /// <summary>
    /// Pauses or resumes in-game simulation while keeping scripts running for menus or UI logic.
    /// Cursor mode is controlled independently via Input.SetCursorMode so games decide how to handle menus.
    /// </summary>
    public static void SetGameplayPaused(bool paused)
    {
        CoreInternalCalls.Scene_SetGameplayPaused(paused);
    }

    /// <summary>
    /// Returns true if the active scene is currently in gameplay-paused state.
    /// </summary>
    public static bool IsGameplayPaused()
    {
        return CoreInternalCalls.Scene_IsGameplayPaused();
    }

    /// <summary>
    /// Toggles the in-game simulation pause state without forcing cursor mode changes.
    /// </summary>
    public static void ToggleGameplayPause()
    {
        CoreInternalCalls.Scene_ToggleGameplayPause();
    }

    public static float Time => CoreInternalCalls.Scene_GetTime();

    public static float TimeScale
    {
        get => CoreInternalCalls.Scene_GetTimeScale();
        set => CoreInternalCalls.Scene_SetTimeScale(value);
    }

    public static bool IsPlaying => CoreInternalCalls.Scene_IsPlaying();
    public static bool IsSimulating => CoreInternalCalls.Scene_IsSimulating();
    public static bool IsPaused => CoreInternalCalls.Scene_IsPaused();
}
