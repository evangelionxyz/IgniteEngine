// Copyright (c) 2026 Evangelion Manuhutu

use std::ffi::c_int;

unsafe extern "C" {
    /// Registers the external window id for the window.
    pub fn Ignite_Window_RegisterExternalWindowID(sdl_window_id: u32);

    /// Unregisters the external window id for the window.
    pub fn Ignite_Window_UnregisterExternalWindowID(sdl_window_id: u32);

    /// Injects the key event for the input system.
    pub fn Ignite_Input_InjectKeyEvent(
        sdl_keycode: c_int,
        is_down: bool,
        mod_mask: u16,
        repeat: bool,
    );

    /// Injects the mouse button for the input system.
    pub fn Ignite_Input_InjectMouseButton(button: c_int, is_down: bool, x: f32, y: f32);

    /// Injects the mouse move for the input system.
    pub fn Ignite_Input_InjectMouseMove(x: f32, y: f32);

    /// Injects pure sub-pixel relative mouse delta without integer position truncation.
    pub fn Ignite_Input_InjectMouseDelta(dx: f32, dy: f32);

    /// Enables or disables strict relative-delta mouse drag mode (prevents stale position fallback).
    pub fn Ignite_Input_SetRelativeDragActive(active: bool);

    /// Injects the mouse scroll for the input system.
    pub fn Ignite_Input_InjectMouseScroll(x_offset: f32, y_offset: f32);

    /// Resets the mouse tracking for the input system.
    pub fn Ignite_Input_ResetMouseTracking();

    /// Enables or disables gameplay input reads in Lua/C# and in-game UI.
    pub fn Ignite_Input_SetGameplayInputEnabled(enabled: bool);

    /// Reports whether gameplay input is currently enabled.
    pub fn Ignite_Input_IsGameplayInputEnabled() -> bool;

    /// Returns the effective cursor mode (0=Normal, 1=Hidden, 2=Disabled, 3=Captured).
    pub fn Ignite_Input_GetCursorMode() -> c_int;

    /// Returns the script-requested cursor mode ignoring editor force-unlock.
    pub fn Ignite_Input_GetRequestedCursorMode() -> c_int;

    /// Forces the cursor unlocked (e.g. when ESC / Shift+F1 releases game focus).
    pub fn Ignite_Input_SetCursorForceUnlocked(unlocked: bool);

    /// Triggers an immediate RmlUI hot-reload across active documents.
    pub fn Ignite_UI_TriggerHotReload();

    /// Reports whether vertical synchronization is enabled.
    pub fn Ignite_Window_IsVsyncEnabled() -> bool;

    /// Sets the vsync enabled for the window.
    pub fn Ignite_Window_SetVsyncEnabled(enabled: bool);
}
