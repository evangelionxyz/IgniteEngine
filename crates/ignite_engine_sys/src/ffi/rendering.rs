// Copyright (c) 2026 Evangelion Manuhutu

use crate::types::{
    IgniteAIDebugFlags, IgniteGIStatus, IgniteRenderSettings, IgniteRenderStats,
    IgniteSCGISettings, IgniteVGeomSettings,
};
use std::ffi::{c_char, c_int};

unsafe extern "C" {
    /// Copies renderer debug flags to the non-null output pointers.
    /// Each output pointer is optional; any non-null pointer must be writable.
    pub fn Ignite_SceneRenderer_GetDebugFlags(
        show_bounding_box: *mut bool,
        show_physics_collider: *mut bool,
        show_entity_names: *mut bool,
    ) -> bool;

    /// Sets the bounding-box, physics-collider, and entity-name debug flags.
    pub fn Ignite_SceneRenderer_SetDebugFlags(
        show_bounding_box: bool,
        show_physics_collider: bool,
        show_entity_names: bool,
    ) -> bool;

    /// Reads flat AI/Animation/Ragdoll debug overlay flags.
    pub fn Ignite_AIDebug_GetFlags(out_flags: *mut IgniteAIDebugFlags) -> bool;

    /// Writes flat AI/Animation/Ragdoll debug overlay flags.
    pub fn Ignite_AIDebug_SetFlags(flags: *const IgniteAIDebugFlags) -> bool;

    /// Loads game settings into the editor.
    pub fn Ignite_GameSettings_Load() -> bool;

    /// Saves the editor game settings.
    pub fn Ignite_GameSettings_Save() -> bool;

    /// Returns scene renderer settings as JSON.
    /// The returned string is borrowed engine-owned storage; do not free it, and copy it before a later call can replace its backing buffer.
    pub fn Ignite_SceneRenderer_GetSettingsJson() -> *const c_char;

    /// Applies scene renderer settings from JSON.
    /// Any non-null input string must be a readable NUL-terminated C string for the duration of the call.
    pub fn Ignite_SceneRenderer_SetSettingsJson(json: *const c_char) -> bool;

    /// Reads flat scene renderer settings without JSON overhead.
    pub fn Ignite_SceneRenderer_GetSettings(out_settings: *mut IgniteRenderSettings) -> bool;

    /// Writes flat scene renderer settings without JSON overhead.
    pub fn Ignite_SceneRenderer_SetSettings(settings: *const IgniteRenderSettings) -> bool;

    /// Reads flat 5D World-Space Patch SCGI controls without JSON overhead.
    pub fn Ignite_SceneRenderer_GetSCGISettings(out_settings: *mut IgniteSCGISettings) -> bool;

    /// Writes flat 5D World-Space Patch SCGI controls without JSON overhead.
    pub fn Ignite_SceneRenderer_SetSCGISettings(settings: *const IgniteSCGISettings) -> bool;

    /// Reads flat Virtualized Geometry controls and stats without JSON overhead.
    pub fn Ignite_SceneRenderer_GetVGeomSettings(out_settings: *mut IgniteVGeomSettings) -> bool;

    /// Writes flat Virtualized Geometry controls without JSON overhead.
    pub fn Ignite_SceneRenderer_SetVGeomSettings(settings: *const IgniteVGeomSettings) -> bool;

    /// Returns the active scene renderer visualization mode (`RENDER_MODE_*`, 0..23).
    pub fn Ignite_SceneRenderer_GetRenderMode() -> c_int;

    /// Sets the active scene renderer visualization mode (`RENDER_MODE_*`, 0..23).
    pub fn Ignite_SceneRenderer_SetRenderMode(render_mode: c_int) -> bool;

    /// Returns the active shadow debug visualization mode (0 = Off, 1 = Cascades, 2 = Mask).
    pub fn Ignite_SceneRenderer_GetDebugShadowMode() -> c_int;

    /// Sets the active shadow debug visualization mode (0 = Off, 1 = Cascades, 2 = Mask).
    pub fn Ignite_SceneRenderer_SetDebugShadowMode(debug_shadow: c_int) -> bool;

    /// Applies the selected graphics scalability preset.
    pub fn Ignite_SceneRenderer_ApplyScalabilityPreset(level: c_int) -> bool;

    /// Returns scene renderer statistics as JSON.
    /// The returned string is borrowed engine-owned storage; do not free it, and copy it before a later call can replace its backing buffer.
    pub fn Ignite_SceneRenderer_GetStatsJson() -> *const c_char;

    /// Reads flat renderer counters and GPU timings without JSON overhead.
    pub fn Ignite_SceneRenderer_GetStats(out_stats: *mut IgniteRenderStats) -> bool;

    /// Returns the available shader list as JSON.
    /// The returned string is borrowed engine-owned storage; do not free it, and copy it before a later call can replace its backing buffer.
    pub fn Ignite_Shader_ListJson() -> *const c_char;

    /// Recompiles the named shader or shader path.
    /// Any non-null input string must be a readable NUL-terminated C string for the duration of the call.
    pub fn Ignite_Shader_Recompile(name_or_path: *const c_char) -> bool;

    /// Recompiles all shaders and returns the number of results.
    pub fn Ignite_Shader_RecompileAll() -> c_int;

    /// Starts a global-illumination bake.
    pub fn Ignite_GI_StartBake() -> bool;

    /// Bakes scene reflection probes.
    pub fn Ignite_GI_BakeReflectionProbes() -> bool;

    /// Clears baked global-illumination data.
    pub fn Ignite_GI_ClearBakedData() -> bool;

    /// Cancels the active global-illumination bake.
    pub fn Ignite_GI_CancelBake();

    /// Returns global-illumination bake status as JSON.
    /// The returned string is borrowed engine-owned storage; do not free it, and copy it before a later call can replace its backing buffer.
    pub fn Ignite_GI_GetStatusJson() -> *const c_char;

    /// Reads flat GI bake status without JSON overhead.
    pub fn Ignite_GI_GetStatus(out_status: *mut IgniteGIStatus) -> bool;

    /// Returns the engine’s most recently reported frames per second.
    pub fn Ignite_Engine_GetLastFPS() -> f32;
}
