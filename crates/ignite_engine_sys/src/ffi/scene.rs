// Copyright (c) 2026 Evangelion Manuhutu

use std::ffi::{c_char, c_int};

unsafe extern "C" {
    /// Returns the current scene revision.
    pub fn Ignite_Scene_GetRevision() -> u64;

    /// Deserializes the hierarchy at `filepath` and returns its JSON representation.
    /// Any non-null input string must be a readable NUL-terminated C string for the duration of the call.
    /// The returned string is borrowed engine-owned storage; do not free it, and copy it before a later call can replace its backing buffer.
    pub fn Ignite_Scene_DeserializeHierarchyJson(filepath: *const c_char) -> *const c_char;

    /// Returns the active scene hierarchy as JSON.
    /// The returned string is borrowed engine-owned storage; do not free it, and copy it before a later call can replace its backing buffer.
    pub fn Ignite_Scene_GetActiveHierarchyJson() -> *const c_char;

    /// Opens the scene at the supplied filepath.
    /// Any non-null input string must be a readable NUL-terminated C string for the duration of the call.
    pub fn Ignite_Scene_Open(filepath: *const c_char) -> bool;

    /// Saves the active scene.
    pub fn Ignite_Scene_Save() -> bool;

    /// Saves the active scene to the supplied filepath.
    /// Any non-null input string must be a readable NUL-terminated C string for the duration of the call.
    pub fn Ignite_Scene_SaveAs(filepath: *const c_char) -> bool;

    /// Creates a new scene.
    pub fn Ignite_Scene_New() -> bool;

    /// Returns the current scene handle.
    pub fn Ignite_Scene_GetCurrentHandle() -> u64;

    /// Returns the active scene handle.
    pub fn Ignite_Scene_GetActiveHandle() -> u64;

    /// Returns the active scene filepath.
    /// The returned string is borrowed engine-owned storage; do not free it, and copy it before a later call can replace its backing buffer.
    pub fn Ignite_Scene_GetFilePath() -> *const c_char;

    /// Reports whether the current scene has been saved.
    pub fn Ignite_Scene_IsSaved() -> bool;

    /// Reports whether the active scene has unsaved modifications.
    pub fn Ignite_Scene_IsDirty() -> bool;

    /// Starts scene playback.
    pub fn Ignite_Scene_Play();

    /// Stops scene playback or simulation.
    pub fn Ignite_Scene_Stop();

    /// Starts scene simulation.
    pub fn Ignite_Scene_Simulate();

    /// Pauses scene playback or simulation.
    pub fn Ignite_Scene_Pause();

    /// Advances scene simulation by the requested number of frames.
    pub fn Ignite_Scene_StepFrame(frames: c_int);

    /// Returns the state for the scene.
    pub fn Ignite_Scene_GetState() -> c_int;

    /// Enables or disables PIE ejected editor camera inspection during Play/Pause.
    pub fn Ignite_Scene_SetPieEjected(ejected: bool);

    /// Reports whether PIE camera inspection is currently ejected.
    pub fn Ignite_Scene_IsPieEjected() -> bool;

    /// Sets the in-game pause state while keeping scripts running for pause menus.
    pub fn Ignite_Scene_SetGameplayPaused(paused: bool);

    /// Reports whether the active scene is currently in the gameplay-paused state.
    pub fn Ignite_Scene_IsGameplayPaused() -> bool;

    /// Returns the active scene time scale.
    pub fn Ignite_Scene_GetTimeScale() -> f32;

    /// Sets the active scene time scale (clamped in engine to `[0.05, 4.0]`).
    pub fn Ignite_Scene_SetTimeScale(scale: f32) -> bool;

    /// Creates a hierarchy folder under the specified parent and returns its UUID.
    /// Any non-null input string must be a readable NUL-terminated C string for the duration of the call.
    pub fn Ignite_Scene_CreateFolder(parent_uuid: u64, name: *const c_char) -> u64;

    /// Creates an entity from the named preset under the specified parent.
    /// Any non-null input string must be a readable NUL-terminated C string for the duration of the call.
    pub fn Ignite_Scene_CreateEntityPreset(preset_type: *const c_char, parent_uuid: u64) -> u64;

    /// Reorders an entity relative to a target entity.
    pub fn Ignite_Scene_ReorderRelativeTo(
        entity_uuid: u64,
        target_uuid: u64,
        drop_pos: c_int,
    ) -> bool;

    /// Reorders the UUID array as a batch relative to a target entity.
    /// Non-null input pointers must reference readable memory for the duration of the call.
    /// When `count` is nonzero, the UUID pointer must reference at least `count` readable values.
    pub fn Ignite_Scene_ReorderBatchRelativeTo(
        uuids: *const u64,
        count: u32,
        target_uuid: u64,
        drop_pos: c_int,
    ) -> bool;

    /// Moves the supplied UUID array to the scene root.
    /// Non-null input pointers must reference readable memory for the duration of the call.
    /// When `count` is nonzero, the UUID pointer must reference at least `count` readable values.
    pub fn Ignite_Scene_MoveToRoot(uuids: *const u64, count: u32) -> bool;

    /// Groups the supplied UUID array in a folder and returns the folder UUID.
    /// Non-null input pointers must reference readable memory for the duration of the call.
    /// When `count` is nonzero, the UUID pointer must reference at least `count` readable values.
    pub fn Ignite_Scene_GroupInFolder(uuids: *const u64, count: u32) -> u64;

    /// Ungroups the specified hierarchy folder.
    pub fn Ignite_Scene_UngroupFolder(folder_uuid: u64) -> bool;

    /// Extracts mesh parts from the specified entity.
    pub fn Ignite_Scene_ExtractMeshParts(entity_uuid: u64) -> bool;
}
