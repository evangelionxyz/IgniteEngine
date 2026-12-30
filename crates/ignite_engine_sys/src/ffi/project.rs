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

#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct IgniteExportConfig {
    pub target_platform: i32,
    pub configuration: i32,
    pub pack_assets: u8,
    pub include_dedicated_server: u8,
    pub include_pdbs: u8,
    pub build_script_assembly: u8,
    pub overwrite_existing: u8,
    pub _pad: [u8; 3],
    pub output_dir: [c_char; 512],
    pub executable_name: [c_char; 128],
}

impl Default for IgniteExportConfig {
    fn default() -> Self {
        Self {
            target_platform: 0,
            configuration: 1,
            pack_assets: 1,
            include_dedicated_server: 0,
            include_pdbs: 0,
            build_script_assembly: 1,
            overwrite_existing: 1,
            _pad: [0; 3],
            output_dir: [0; 512],
            executable_name: [0; 128],
        }
    }
}

#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct IgniteExportProgress {
    pub state: i32,
    pub progress: f32,
    pub revision: u64,
    pub files_copied: u64,
    pub total_bytes_copied: u64,
    pub broken_reference_count: u32,
    pub _pad: u32,
    pub status: [c_char; 256],
    pub error: [c_char; 256],
    pub output_executable: [c_char; 512],
    pub output_pack_path: [c_char; 512],
}

impl Default for IgniteExportProgress {
    fn default() -> Self {
        Self {
            state: 0,
            progress: 0.0,
            revision: 0,
            files_copied: 0,
            total_bytes_copied: 0,
            broken_reference_count: 0,
            _pad: 0,
            status: [0; 256],
            error: [0; 256],
            output_executable: [0; 512],
            output_pack_path: [0; 512],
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

    /// Starts an asynchronous standalone game export using `GamePackager::PackageProject`.
    pub fn Ignite_Export_Start(config: *const IgniteExportConfig) -> bool;

    /// Polls progress of the active or most recent standalone export job.
    pub fn Ignite_Export_PollProgress(out_progress: *mut IgniteExportProgress) -> bool;

    /// Returns the accumulated log text from the active or most recent export job.
    pub fn Ignite_Export_GetLog() -> *const c_char;

    /// Requests cooperative cancellation of the active export job.
    pub fn Ignite_Export_Cancel();
}
