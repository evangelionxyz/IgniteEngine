// Copyright (c) 2026 Evangelion Manuhutu

use crate::types::{
    IgniteEntitySelectedCallback, IgniteGizmoOperationChangedCallback, IgniteGizmoOverlayInfo,
    IgniteSharedSurfaceInfo,
};
use std::ffi::{c_char, c_int};

unsafe extern "C" {
    /// Writes current shared viewport surface metadata to `out_info`.
    /// `out_info` must point to writable `IgniteSharedSurfaceInfo` storage.
    /// The reported native handles are opaque shared-surface handles; use the associated metadata as returned.
    pub fn Ignite_Viewport_GetSharedSurfaceInfo(out_info: *mut IgniteSharedSurfaceInfo) -> bool;

    /// Picks an entity at viewport coordinates using the supplied click modifiers; returns zero when none is picked.
    pub fn Ignite_Viewport_PickEntity(
        mouse_x: f32,
        mouse_y: f32,
        viewport_width: u32,
        viewport_height: u32,
        is_double_click: bool,
        is_shift_down: bool,
    ) -> u64;

    /// Selects one entity from the viewport and updates native selection.
    pub fn Ignite_Viewport_SelectSingleEntityFromViewport(uuid: u64);

    /// Synchronizes native selection to the specified entity.
    pub fn Ignite_Viewport_SyncSingleSelection(uuid: u64);

    /// Adds an entity to viewport selection.
    pub fn Ignite_Viewport_AddEntityToSelectionFromViewport(uuid: u64);

    /// Removes an entity from viewport selection.
    pub fn Ignite_Viewport_DeselectEntityFromViewport(uuid: u64);

    /// Reports whether the specified entity is selected.
    pub fn Ignite_Viewport_IsEntitySelected(uuid: u64) -> bool;

    /// Replaces native selection from the supplied UUID array.
    /// Non-null input pointers must reference readable memory for the duration of the call.
    /// When `count` is nonzero, the UUID pointer must reference at least `count` readable values.
    pub fn Ignite_Viewport_SyncSelectedEntities(uuids: *const u64, count: u32);

    /// Copies selected UUIDs to the caller buffer and returns the number copied.
    /// If `max_count` is nonzero, `out_uuids` must hold at least that many UUIDs.
    pub fn Ignite_Viewport_GetSelectedEntities(out_uuids: *mut u64, max_count: u32) -> u32;

    /// Returns the selected entity count for the viewport.
    pub fn Ignite_Viewport_GetSelectedEntityCount() -> u32;

    /// Clears entity selection initiated through the viewport.
    pub fn Ignite_Viewport_ClearSelectionFromViewport();

    /// Clears native entity selection.
    pub fn Ignite_Viewport_SyncClearSelection();

    /// Returns the selected entity UUID, or zero when none is selected.
    pub fn Ignite_Viewport_GetSelectedEntity() -> u64;

    /// Enables host-managed selection while keeping native camera/gizmo input active.
    pub fn Ignite_Viewport_SetExternalSelectionManaged(enabled: bool);

    /// Registers or clears the viewport entity-selection callback.
    /// The callback may be invoked after this call; keep its code available until replaced or engine shutdown. Pass `None` to clear it.
    pub fn Ignite_Viewport_SetEntitySelectedCallback(callback: IgniteEntitySelectedCallback);

    /// Sets the gizmo operation for the viewport.
    pub fn Ignite_Viewport_SetGizmoOperation(op: c_int);

    /// Returns the gizmo operation for the viewport.
    pub fn Ignite_Viewport_GetGizmoOperation() -> c_int;

    /// Cycles the gizmo operation for the viewport.
    pub fn Ignite_Viewport_CycleGizmoOperation();

    /// Sets the gizmo mode for the viewport.
    pub fn Ignite_Viewport_SetGizmoMode(mode: c_int);

    /// Returns the gizmo mode for the viewport.
    pub fn Ignite_Viewport_GetGizmoMode() -> c_int;

    /// Sets the snap enabled for the viewport.
    pub fn Ignite_Viewport_SetSnapEnabled(enabled: bool);

    /// Returns the snap enabled for the viewport.
    pub fn Ignite_Viewport_GetSnapEnabled() -> bool;

    /// Sets the snap value for the viewport.
    pub fn Ignite_Viewport_SetSnapValue(op: c_int, value: f32);

    /// Returns the snap value for the viewport.
    pub fn Ignite_Viewport_GetSnapValue(op: c_int) -> f32;

    /// Registers or clears the gizmo-operation callback.
    /// The callback may be invoked after this call; keep its code available until replaced or engine shutdown. Pass `None` to clear it.
    pub fn Ignite_Viewport_SetGizmoOperationChangedCallback(
        callback: IgniteGizmoOperationChangedCallback,
    );

    /// Reports whether the editor gizmo is currently in use.
    pub fn Ignite_Viewport_IsGizmoBeingUsed() -> bool;

    /// Copies the active gizmo delta overlay readout into `out_info`.
    pub fn Ignite_Viewport_GetGizmoOverlayInfo(out_info: *mut IgniteGizmoOverlayInfo) -> bool;

    /// Toggles precision mesh vertex/edge snap mode.
    pub fn Ignite_Viewport_SetVertexSnapEnabled(enabled: bool);

    /// Reports whether precision mesh vertex/edge snap mode is enabled.
    pub fn Ignite_Viewport_GetVertexSnapEnabled() -> bool;

    /// Reports whether a dynamic physics body is currently grabbed in Simulate mode.
    pub fn Ignite_Viewport_IsPhysicsGrabActive() -> bool;

    /// Shows or hides clickable camera/light/volume icons in the editor viewport.
    pub fn Ignite_Viewport_SetShowWorldIcons(enabled: bool);

    /// Reports whether clickable camera/light/volume icons are shown in the editor viewport.
    pub fn Ignite_Viewport_GetShowWorldIcons() -> bool;

    /// Sets the physical DPI scale factor (window.scale_factor()) for the editor viewport.
    pub fn Ignite_Viewport_SetDpiScale(dpi_scale: f32);

    /// Sets whether the editor viewport is visible and should render this frame.
    pub fn Ignite_EditorViewport_SetActive(active: bool);

    /// Drops an asset into the viewport at screen coordinates and returns the created entity UUID.
    /// Any non-null input string must be a readable NUL-terminated C string for the duration of the call.
    pub fn Ignite_Viewport_DropAsset(
        asset_path: *const c_char,
        screen_x: f32,
        screen_y: f32,
    ) -> u64;

    /// Reports whether the game viewport has a primary camera.
    pub fn Ignite_GameViewport_HasPrimaryCamera() -> bool;

    /// Selects whether the game viewport uses its primary camera.
    pub fn Ignite_GameViewport_SetUsePrimaryCamera(enabled: bool);

    /// Returns whether the game viewport uses its primary camera.
    pub fn Ignite_GameViewport_GetUsePrimaryCamera() -> bool;

    /// Returns game viewport primary-camera information as JSON.
    /// The returned string is borrowed engine-owned storage; do not free it, and copy it before a later call can replace its backing buffer.
    pub fn Ignite_GameViewport_GetPrimaryCameraInfoJson() -> *const c_char;

    /// Sets whether the game viewport is active.
    pub fn Ignite_GameViewport_SetActive(active: bool);

    /// Resizes the game viewport (GPU textures + camera projection).
    pub fn Ignite_GameViewport_Resize(width: u32, height: u32);

    /// Updates only the game viewport camera projection aspect ratio without reallocating GPU textures.
    pub fn Ignite_GameViewport_ResizeCamera(width: u32, height: u32);

    /// Sets the physical DPI scale factor (window.scale_factor()) for the game viewport.
    pub fn Ignite_GameViewport_SetDpiScale(dpi_scale: f32);

    /// Writes game viewport shared-surface metadata to `out_info`.
    /// `out_info` must point to writable `IgniteSharedSurfaceInfo` storage.
    /// The reported native handles are opaque shared-surface handles; use the associated metadata as returned.
    pub fn Ignite_GameViewport_GetSharedSurfaceInfo(out_info: *mut IgniteSharedSurfaceInfo)
    -> bool;

    /// Injects game-viewport-local mouse coordinates for gameplay and RmlUI hover/click.
    pub fn Ignite_GameViewport_InjectMouseMove(x: f32, y: f32, hovered: bool);

    /// Injects a game-viewport mouse button event; returns true if RmlUI consumed it.
    pub fn Ignite_GameViewport_InjectMouseButton(
        button: c_int,
        is_down: bool,
        x: f32,
        y: f32,
    ) -> bool;

    /// Injects a game-viewport mouse wheel event; returns true if RmlUI consumed it.
    pub fn Ignite_GameViewport_InjectMouseWheel(dx: f32, dy: f32) -> bool;

    /// Injects relative cursor delta into gameplay input (and virtual unclamped mouse position).
    pub fn Ignite_GameViewport_InjectMouseDelta(dx: f32, dy: f32);

    /// Reports whether the game viewport pointer is over an interactive RmlUi element.
    pub fn Ignite_GameViewport_IsMouseOverUI(x: f32, y: f32) -> bool;
}
