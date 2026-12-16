// Copyright (c) 2026 Evangelion Manuhutu

use std::ffi::c_char;

unsafe extern "C" {
    /// Creates a project with the supplied name under the supplied parent directory.
    /// Any non-null input string must be a readable NUL-terminated C string for the duration of the call.
    pub fn Ignite_Project_New(name: *const c_char, parent_directory: *const c_char) -> bool;

    /// Opens the project at the supplied filepath.
    /// Any non-null input string must be a readable NUL-terminated C string for the duration of the call.
    pub fn Ignite_Project_Open(filepath: *const c_char) -> bool;

    /// Saves the active project.
    pub fn Ignite_Project_Save() -> bool;

    /// Closes the active project.
    pub fn Ignite_Project_Close();

    /// Reports whether a project is active.
    pub fn Ignite_Project_IsOpen() -> bool;

    /// Returns the name for the project.
    /// The returned string is borrowed engine-owned storage; do not free it, and copy it before a later call can replace its backing buffer.
    pub fn Ignite_Project_GetName() -> *const c_char;

    /// Returns the directory for the project.
    /// The returned string is borrowed engine-owned storage; do not free it, and copy it before a later call can replace its backing buffer.
    pub fn Ignite_Project_GetDirectory() -> *const c_char;

    /// Returns the file path for the project.
    /// The returned string is borrowed engine-owned storage; do not free it, and copy it before a later call can replace its backing buffer.
    pub fn Ignite_Project_GetFilePath() -> *const c_char;

    /// Returns the asset directory for the project.
    /// The returned string is borrowed engine-owned storage; do not free it, and copy it before a later call can replace its backing buffer.
    pub fn Ignite_Project_GetAssetDirectory() -> *const c_char;

    /// Returns project settings as JSON.
    /// The returned string is borrowed engine-owned storage; do not free it, and copy it before a later call can replace its backing buffer.
    pub fn Ignite_Project_GetSettingsJson() -> *const c_char;

    /// Applies project settings from JSON.
    /// Any non-null input string must be a readable NUL-terminated C string for the duration of the call.
    pub fn Ignite_Project_SetSettingsJson(json: *const c_char) -> bool;

    /// Sets the project default scene by handle.
    pub fn Ignite_Project_SetDefaultScene(handle: u64) -> bool;
}
