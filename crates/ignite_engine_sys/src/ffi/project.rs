// Copyright (c) 2026 Evangelion Manuhutu

use std::ffi::c_char;

#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct IgniteScriptBuildStatus {
    pub state: i32,
    pub _pad: u32,
    pub revision: u64,
    pub summary: [c_char; 256],
}

impl Default for IgniteScriptBuildStatus {
    fn default() -> Self {
        Self {
            state: 0,
            _pad: 0,
            revision: 0,
            summary: [0; 256],
        }
    }
}

#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct IgniteAsyncProjectOpStatus {
    pub state: i32,
    pub op_kind: i32,
    pub revision: u64,
    pub project_path: [c_char; 512],
    pub status: [c_char; 256],
    pub error: [c_char; 256],
}

impl Default for IgniteAsyncProjectOpStatus {
    fn default() -> Self {
        Self {
            state: 0,
            op_kind: 0,
            revision: 0,
            project_path: [0; 512],
            status: [0; 256],
            error: [0; 256],
        }
    }
}

unsafe extern "C" {
    /// Creates a project with the supplied name under the supplied parent directory.
    /// Any non-null input string must be a readable NUL-terminated C string for the duration of the call.
    pub fn Ignite_Project_New(name: *const c_char, parent_directory: *const c_char) -> bool;

    /// Asynchronously creates a project on `AssetWorker` and commits it on the main thread.
    pub fn Ignite_Project_NewAsync(name: *const c_char, parent_directory: *const c_char) -> bool;

    /// Opens the project at the supplied filepath.
    /// Any non-null input string must be a readable NUL-terminated C string for the duration of the call.
    pub fn Ignite_Project_Open(filepath: *const c_char) -> bool;

    /// Asynchronously opens a `.ixproj` project on `AssetWorker` and commits it on the main thread.
    pub fn Ignite_Project_OpenAsync(filepath: *const c_char) -> bool;

    /// Queries the status of the current or most recent async project open/create operation.
    pub fn Ignite_Project_GetAsyncOpStatus(out_status: *mut IgniteAsyncProjectOpStatus) -> bool;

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

    /// Returns the active project's scripts directory (`{project_dir}/Scripts`).
    pub fn Ignite_Project_GetScriptsDirectory() -> *const c_char;

    /// Returns the active project's Visual Studio solution filepath (`{project_dir}/{name}.slnx`).
    pub fn Ignite_Project_GetSolutionPath() -> *const c_char;

    /// Builds the active project's C# solution, writing compiler diagnostics to `out_log_buf`.
    pub fn Ignite_Script_BuildSolution(
        force_rebuild: bool,
        out_log_buf: *mut c_char,
        out_log_buf_size: u32,
    ) -> bool;

    /// Starts an asynchronous C# solution build on `AssetWorker`.
    pub fn Ignite_Script_BuildSolutionAsync(force_rebuild: bool) -> bool;

    /// Queries the status of the current or most recent async C# build.
    pub fn Ignite_Script_GetBuildStatus(out_status: *mut IgniteScriptBuildStatus) -> bool;

    /// Returns the full compiler output of the most recent async C# build.
    pub fn Ignite_Script_GetLastBuildLog() -> *const c_char;

    /// Opens the active project's `.slnx` solution in Visual Studio (jumping to `file_path:line` when provided).
    pub fn Ignite_Script_OpenInVisualStudio(file_path: *const c_char, line: i32) -> bool;

    /// Returns exposed serialized fields and default values for a `.cs` or `.lua` script as JSON.
    pub fn Ignite_Script_GetExposedFieldsJson(file_path: *const c_char) -> *const c_char;

    /// Invalidates the Lua field cache and reloads the matching `lua::Script` asset in place.
    pub fn Ignite_Script_ReloadLuaFile(file_path: *const c_char) -> bool;
}
