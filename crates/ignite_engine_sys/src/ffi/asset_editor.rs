// Copyright (c) 2026 Evangelion Manuhutu

use crate::types::IgniteSharedSurfaceInfo;
use std::ffi::{c_char, c_int};

unsafe extern "C" {
    /// Opens the asset editor for the specified asset handle.
    pub fn Ignite_AssetEditor_Open(handle: u64) -> bool;

    /// Closes the hosted asset editor, optionally saving its changes.
    pub fn Ignite_AssetEditor_Close(handle: u64, save: bool) -> bool;

    /// Saves changes in the hosted asset editor.
    pub fn Ignite_AssetEditor_Save(handle: u64) -> bool;

    /// Returns hosted asset-editor state as JSON.
    /// The returned string is borrowed engine-owned storage; do not free it, and copy it before a later call can replace its backing buffer.
    pub fn Ignite_AssetEditor_GetStateJson(handle: u64) -> *const c_char;

    /// Returns per-bone animation keyframe/curve tracks JSON on demand.
    pub fn Ignite_AssetEditor_GetAnimationTracksJson(handle: u64) -> *const c_char;

    /// Applies asset-editor state from JSON.
    /// Any non-null input string must be a readable NUL-terminated C string for the duration of the call.
    pub fn Ignite_AssetEditor_SetStateJson(handle: u64, json: *const c_char) -> bool;

    /// Runs an action in the hosted asset editor with a JSON payload.
    /// Any non-null input string must be a readable NUL-terminated C string for the duration of the call.
    pub fn Ignite_AssetEditor_Action(
        handle: u64,
        action: *const c_char,
        payload_json: *const c_char,
    ) -> bool;

    /// Undoes the latest change in the hosted asset editor.
    pub fn Ignite_AssetEditor_Undo(handle: u64) -> bool;

    /// Redoes the next change in the hosted asset editor.
    pub fn Ignite_AssetEditor_Redo(handle: u64) -> bool;

    /// Returns hosted asset-editor undo information as JSON.
    /// The returned string is borrowed engine-owned storage; do not free it, and copy it before a later call can replace its backing buffer.
    pub fn Ignite_AssetEditor_GetUndoInfoJson(handle: u64) -> *const c_char;

    /// Resizes the hosted asset editor preview.
    pub fn Ignite_AssetEditor_ResizePreview(handle: u64, width: u32, height: u32);

    /// Writes asset-editor preview shared-surface metadata to `out_info`.
    /// `out_info` must point to writable `IgniteSharedSurfaceInfo` storage.
    /// The reported native handles are opaque shared-surface handles; use the associated metadata as returned.
    pub fn Ignite_AssetEditor_GetPreviewSurfaceInfo(
        handle: u64,
        out_info: *mut IgniteSharedSurfaceInfo,
    ) -> bool;

    /// Forwards a preview input event to the hosted asset editor.
    pub fn Ignite_AssetEditor_PreviewInput(
        handle: u64,
        event_type: c_int,
        x: f32,
        y: f32,
        dx: f32,
        dy: f32,
        buttons: c_int,
    );

    /// Retrieves the asset-editor texture in RGBA format. Returns -1 on failure, 0 when unavailable, or 1 when ready.
    /// When supplied, `out_pixels` must be writable for up to `max_bytes` bytes; dimensions are written through the output pointers when supplied.
    pub fn Ignite_AssetEditor_GetTextureRGBA(
        handle: u64,
        out_pixels: *mut u8,
        max_bytes: c_int,
        out_width: *mut c_int,
        out_height: *mut c_int,
    ) -> c_int;

    /// Sets whether a hosted asset editor preview is currently visible and should render.
    pub fn Ignite_AssetEditor_SetActive(handle: u64, active: bool);

    /// Opens the isolated RmlUi Live Studio preview session.
    pub fn Ignite_UIStudio_Open() -> bool;

    /// Closes the isolated RmlUi Live Studio preview session.
    pub fn Ignite_UIStudio_Close();

    /// Sets whether the RmlUi Live Studio preview is visible and should render.
    pub fn Ignite_UIStudio_SetActive(active: bool);

    /// Updates in-memory HTML/RML and CSS/RCSS sources for the live studio preview.
    pub fn Ignite_UIStudio_SetSources(
        rml: *const c_char,
        rcss: *const c_char,
        base_dir: *const c_char,
        doc_path: *const c_char,
    );

    /// Applies resolution/DPI/scale/backdrop/debugger settings JSON to the studio preview.
    pub fn Ignite_UIStudio_SetSettingsJson(json_str: *const c_char);

    /// Retrieves the shared surface info for the studio preview (aux surface id = 2).
    pub fn Ignite_UIStudio_GetSharedSurfaceInfo(out_info: *mut IgniteSharedSurfaceInfo) -> bool;

    /// Forwards hover/move pointer coordinates into the studio preview.
    pub fn Ignite_UIStudio_InjectMouseMove(x: f32, y: f32, hovered: bool);

    /// Forwards a mouse button event into the studio preview.
    pub fn Ignite_UIStudio_InjectMouseButton(
        rml_btn: c_int,
        is_down: bool,
        x: f32,
        y: f32,
    ) -> bool;

    /// Forwards mouse wheel deltas into the studio preview.
    pub fn Ignite_UIStudio_InjectMouseWheel(dx: f32, dy: f32) -> bool;

    /// Picks the RmlUi element under `(x, y)` in preview pixels and returns JSON details.
    pub fn Ignite_UIStudio_PickElementJson(x: f32, y: f32) -> *const c_char;

    /// Returns the studio preview DOM tree as JSON.
    pub fn Ignite_UIStudio_GetDomTreeJson() -> *const c_char;

    /// Returns reload diagnostics from the studio preview as JSON.
    pub fn Ignite_UIStudio_GetDiagnosticsJson() -> *const c_char;

    /// Clears captured studio diagnostics.
    pub fn Ignite_UIStudio_ClearDiagnostics();

    /// Returns discovered `data-model` / `{{var}}` bindings as JSON.
    pub fn Ignite_UIStudio_GetMockBindingsJson() -> *const c_char;

    /// Pushes a mock value JSON payload (`{model,key,type,value}`) to the studio preview.
    pub fn Ignite_UIStudio_SetMockValueJson(json_str: *const c_char);
}
