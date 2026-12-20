// Copyright (c) 2026 Evangelion Manuhutu

use crate::types::{IgniteCameraSettings, IgniteCameraState};
use std::ffi::{c_char, c_int};

unsafe extern "C" {
    /// Sets the editor camera navigation mode (0 = orbit, 1 = fly, 2 = 2D).
    pub fn Ignite_Camera_SetNavigationMode(mode: c_int);

    /// Returns the editor camera navigation mode.
    pub fn Ignite_Camera_GetNavigationMode() -> c_int;

    /// Copies the current editor camera state to `out_state`.
    /// `out_state` must point to writable `IgniteCameraState` storage.
    pub fn Ignite_Camera_GetState(out_state: *mut IgniteCameraState) -> bool;

    /// Applies the supplied editor camera state.
    /// Non-null input pointers must reference readable memory for the duration of the call.
    pub fn Ignite_Camera_SetState(state: *const IgniteCameraState) -> bool;

    /// Focuses the editor camera on the selected entity.
    pub fn Ignite_Camera_FocusSelected() -> bool;

    /// Sets the editor camera view preset.
    pub fn Ignite_Camera_SetViewPreset(preset: c_int);

    /// Returns editor camera settings as JSON.
    /// The returned string is borrowed engine-owned storage; do not free it, and copy it before a later call can replace its backing buffer.
    pub fn Ignite_Camera_GetSettingsJson() -> *const c_char;

    /// Applies editor camera settings from JSON.
    /// Any non-null input string must be a readable NUL-terminated C string for the duration of the call.
    pub fn Ignite_Camera_SetSettingsJson(json: *const c_char) -> bool;

    /// Reads flat editor camera settings without JSON serialization overhead.
    pub fn Ignite_Camera_GetSettings(out_settings: *mut IgniteCameraSettings) -> bool;

    /// Writes flat editor camera settings without JSON parsing overhead.
    pub fn Ignite_Camera_SetSettings(settings: *const IgniteCameraSettings) -> bool;

    /// Resets editor camera control settings to defaults.
    pub fn Ignite_Camera_ResetSettings() -> bool;
}
