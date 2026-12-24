// Copyright (c) 2026 Evangelion Manuhutu

use crate::types::{IgniteAIDebugFlags, IgniteGIStatus, IgniteRenderSettings, IgniteRenderStats};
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

    /// Triggers a named Tactical Bot Gym action (`spawn_wave`, `radial_impulse`, `reset_scene`).
    pub fn Ignite_Gym_TriggerAction(action_name: *const c_char) -> bool;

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
