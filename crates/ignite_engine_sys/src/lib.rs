//! Low-level Rust bindings to Ignite Engine's C ABI.
//!
//! These declarations preserve the native ABI and do not provide safe wrappers. Callers must
//! uphold the C++ API's pointer validity, buffer-size, and callback requirements. Input C strings
//! must be NUL-terminated and readable for the call; output pointers must be writable as documented.
//! Returned C strings and native handles are engine-owned/borrowed, not Rust-owned: do not free
//! them, and copy strings promptly because later calls may replace their backing storage.
//! Callbacks can outlive the registration call, so their code must remain callable until cleared
//! or engine shutdown.
#![allow(non_camel_case_types, non_snake_case, dead_code)]

use std::ffi::{c_char, c_int, c_void};

#[repr(C)]
#[derive(Clone, Copy, Debug, Default)]
/// Initialization options for an embedded Ignite engine instance.
pub struct IgniteAppConfig {
    /// Optional host-native window handle; null selects no external window. Keep a supplied window
    /// valid while the embedded engine uses it.
    pub nativeWindowHandle: *mut c_void,
    /// Initial viewport width in pixels.
    pub width: u32,
    /// Initial viewport height in pixels.
    pub height: u32,
    /// Whether to render offscreen to a shared surface.
    pub offscreen: bool,
    /// Graphics backend selector: 0 for Vulkan, 1 for D3D12.
    pub graphicsApi: c_int,
    /// Debug flag provided in the initialization configuration.
    pub enableDebug: bool,
}

#[repr(C)]
#[derive(Clone, Copy, Debug, Default)]
/// Metadata for a shared rendered surface and its synchronization fence.
pub struct IgniteSharedSurfaceInfo {
    /// Opaque Win32 NT handle for the shared texture; consumed by APIs such as `OpenSharedResource1`.
    pub sharedTextureHandle: *mut c_void,
    /// Opaque Win32 NT handle for the shared fence; consumed by APIs such as `OpenSharedFence`.
    pub sharedFenceHandle: *mut c_void,
    /// Fence value associated with the reported surface.
    pub fenceValue: u64,
    /// Generation identifier for detecting surface recreation.
    pub surfaceGeneration: u64,
    /// Surface width in pixels.
    pub width: u32,
    /// Surface height in pixels.
    pub height: u32,
    /// DXGI pixel format value.
    pub dxgiFormat: u32,
    /// Index of the reported back buffer.
    pub bufferIndex: u32,
}

#[repr(C)]
#[derive(Clone, Copy, Debug, Default, PartialEq)]
/// Snapshot of the editor camera's position, orientation, projection, and focus.
pub struct IgniteCameraState {
    /// Camera translation in world space.
    pub translation: [f32; 3],
    /// Camera yaw angle.
    pub yaw: f32,
    /// Camera pitch angle.
    pub pitch: f32,
    /// Perspective field of view.
    pub fov: f32,
    /// Far clipping plane distance.
    pub farPlane: f32,
    /// Near clipping plane distance.
    pub nearPlane: f32,
    /// Orthographic projection size.
    pub orthoSize: f32,
    /// Distance from the camera to its focus target.
    pub distance: f32,
    /// Camera focus target in world space.
    pub focusTarget: [f32; 3],
    /// Native projection-type enum value.
    pub projectionType: i32,
}

/// Optional engine log callback, invoked with a native severity and a borrowed message C string.
///
/// The `message` pointer is valid only for the duration of the callback.
pub type IgniteLogCallback = Option<unsafe extern "C" fn(level: c_int, message: *const c_char)>;
/// Optional callback invoked when viewport entity selection changes; `uuid` identifies the entity
/// and `is_multi_select` reports whether the change is part of multi-selection.
pub type IgniteEntitySelectedCallback =
    Option<unsafe extern "C" fn(uuid: u64, is_multi_select: bool)>;
/// Optional callback invoked when the viewport gizmo operation changes; `op` is its native enum value.
pub type IgniteGizmoOperationChangedCallback = Option<unsafe extern "C" fn(op: c_int)>;

unsafe extern "C" {
    /// Configures whether the embedding host owns the operating-system message loop; call before initialization.
    pub fn Ignite_SetHostOwnsMessageLoop(host_owns: bool);
    /// Initializes the embedded engine from an optional host/window and rendering configuration.
    /// `config` may be null; otherwise it must point to a readable `IgniteAppConfig` for the duration of the call.
    pub fn Ignite_Init(config: *const IgniteAppConfig) -> bool;
    /// Advances one engine frame by the supplied delta time.
    pub fn Ignite_Tick(delta_time: f32);
    /// Resizes the embedded engine viewport.
    pub fn Ignite_Resize(width: u32, height: u32);
    /// Destroys the embedded engine instance.
    pub fn Ignite_Shutdown();
    /// Returns the embedded engine window handle, or null when no window is available.
    pub fn Ignite_GetNativeWindow() -> *mut c_void;
    /// Returns the current shared back-buffer texture handle, or null when unavailable.
    pub fn Ignite_GetSharedTextureHandle() -> *mut c_void;
    /// Writes current shared viewport surface metadata to `out_info`.
    /// `out_info` must point to writable `IgniteSharedSurfaceInfo` storage.
    /// The reported native handles are opaque shared-surface handles; use the associated metadata as returned.
    pub fn Ignite_Viewport_GetSharedSurfaceInfo(out_info: *mut IgniteSharedSurfaceInfo) -> bool;
    /// Reads viewport pixels into the caller-provided byte buffer.
    /// `out_buffer` must be writable for at least `buffer_size` bytes.
    pub fn Ignite_ReadbackViewportPixels(out_buffer: *mut c_void, buffer_size: u32) -> bool;
    /// Registers or clears the engine log callback.
    /// The callback may be invoked after this call; keep its code available until replaced or engine shutdown. Pass `None` to clear it.
    pub fn Ignite_SetLogCallback(callback: IgniteLogCallback);

    // Project API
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

    // Asset Manager API
    /// Returns the number of registered assets.
    pub fn Ignite_AssetManager_GetAssetCount() -> u32;
    /// Reconciles the active project asset registry with disk and refreshes native state.
    pub fn Ignite_AssetManager_Refresh();
    /// Synchronizes native asset data from Rust.
    pub fn Ignite_AssetManager_SyncFromRust();

    // Editor Camera API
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

    // Scene Renderer Debug & GameSettings API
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
    /// Loads game settings into the editor.
    pub fn Ignite_GameSettings_Load() -> bool;
    /// Saves the editor game settings.
    pub fn Ignite_GameSettings_Save() -> bool;

    // Viewport & Picking API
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

    // Gizmo & Snapping API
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

    // Scene API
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

    // Entity & Component API
    /// Creates an entity under the specified parent and returns its UUID.
    /// Any non-null input string must be a readable NUL-terminated C string for the duration of the call.
    pub fn Ignite_Entity_Create(name: *const c_char, parent_uuid: u64) -> u64;
    /// Deletes the specified entity with undo support.
    pub fn Ignite_Entity_Delete(uuid: u64) -> bool;
    /// Deletes selected entity roots in a single undoable operation.
    /// When `count` is nonzero, `uuids` must reference at least `count` values.
    pub fn Ignite_Entity_DeleteBatch(uuids: *const u64, count: u32) -> bool;
    /// Renames the specified entity.
    /// Any non-null input string must be a readable NUL-terminated C string for the duration of the call.
    pub fn Ignite_Entity_Rename(uuid: u64, new_name: *const c_char) -> bool;
    /// Moves an entity under a new parent entity.
    pub fn Ignite_Entity_Reparent(entity_uuid: u64, new_parent_uuid: u64) -> bool;
    /// Duplicates the specified entity and returns the new engine-generated UUID.
    pub fn Ignite_Entity_Duplicate(uuid: u64) -> u64;
    /// Duplicates selected hierarchy roots as one undoable operation.
    /// Non-null input/output pointers must be valid for the supplied counts.
    pub fn Ignite_Entity_DuplicateBatch(
        uuids: *const u64,
        count: u32,
        out_uuids: *mut u64,
        out_capacity: u32,
    ) -> u32;
    /// Sets whether an entity is active.
    pub fn Ignite_Entity_SetActive(uuid: u64, active: bool) -> bool;
    /// Sets an entity transform from position, rotation, and scale components.
    pub fn Ignite_Entity_SetTransform(
        uuid: u64,
        px: f32,
        py: f32,
        pz: f32,
        rx: f32,
        ry: f32,
        rz: f32,
        sx: f32,
        sy: f32,
        sz: f32,
    ) -> bool;
    /// Sets the color on an entity sprite or circle component.
    pub fn Ignite_Entity_SetSpriteColor(uuid: u64, r: f32, g: f32, b: f32, a: f32) -> bool;
    /// Adds the requested component type to an entity.
    pub fn Ignite_Entity_AddComponent(uuid: u64, component_type: c_int) -> bool;
    /// Removes the requested component type from an entity.
    pub fn Ignite_Entity_RemoveComponent(uuid: u64, component_type: c_int) -> bool;
    /// Sets an entity camera component and projection parameters.
    pub fn Ignite_Entity_SetCamera(
        uuid: u64,
        is_perspective: bool,
        fov: f32,
        near_plane: f32,
        far_plane: f32,
        ortho_size: f32,
    ) -> bool;
    /// Sets an entity directional-light component.
    pub fn Ignite_Entity_SetDirectionalLight(
        uuid: u64,
        r: f32,
        g: f32,
        b: f32,
        a: f32,
        intensity: f32,
        shadow_distance: f32,
        cast_shadows: bool,
    ) -> bool;
    /// Sets an entity point-light component.
    pub fn Ignite_Entity_SetPointLight(
        uuid: u64,
        r: f32,
        g: f32,
        b: f32,
        a: f32,
        intensity: f32,
        range: f32,
        enabled: bool,
    ) -> bool;
    /// Sets an entity spot-light component.
    pub fn Ignite_Entity_SetSpotLight(
        uuid: u64,
        r: f32,
        g: f32,
        b: f32,
        a: f32,
        intensity: f32,
        range: f32,
        inner_cone: f32,
        outer_cone: f32,
        enabled: bool,
    ) -> bool;
    /// Sets an entity 2D point-light component.
    pub fn Ignite_Entity_SetPointLight2D(
        uuid: u64,
        r: f32,
        g: f32,
        b: f32,
        a: f32,
        radius: f32,
        intensity: f32,
        enabled: bool,
    ) -> bool;
    /// Sets an entity 2D sprite component.
    pub fn Ignite_Entity_SetSprite2D(
        uuid: u64,
        r: f32,
        g: f32,
        b: f32,
        a: f32,
        tiling_x: f32,
        tiling_y: f32,
        flip_x: bool,
        flip_y: bool,
    ) -> bool;
    /// Sets an entity 2D circle component.
    pub fn Ignite_Entity_SetCircle2D(
        uuid: u64,
        r: f32,
        g: f32,
        b: f32,
        a: f32,
        thickness: f32,
        fade: f32,
    ) -> bool;
    /// Sets an entity rigidbody component.
    pub fn Ignite_Entity_SetRigidbody(
        uuid: u64,
        body_type: c_int,
        mass: f32,
        linear_damping: f32,
        angular_damping: f32,
        friction: f32,
        restitution: f32,
        use_gravity: bool,
    ) -> bool;
    /// Sets an entity 2D rigidbody component.
    pub fn Ignite_Entity_SetRigidbody2D(
        uuid: u64,
        body_type: c_int,
        gravity_scale: f32,
        linear_damping: f32,
        angular_damping: f32,
        fixed_rotation: bool,
        is_awake: bool,
        is_enabled: bool,
    ) -> bool;
    /// Sets an entity box collider.
    pub fn Ignite_Entity_SetBoxCollider(
        uuid: u64,
        cx: f32,
        cy: f32,
        cz: f32,
        sx: f32,
        sy: f32,
        sz: f32,
    ) -> bool;
    /// Sets an entity sphere collider.
    pub fn Ignite_Entity_SetSphereCollider(
        uuid: u64,
        cx: f32,
        cy: f32,
        cz: f32,
        radius: f32,
    ) -> bool;
    /// Sets an entity capsule collider.
    pub fn Ignite_Entity_SetCapsuleCollider(
        uuid: u64,
        cx: f32,
        cy: f32,
        cz: f32,
        radius: f32,
        height: f32,
    ) -> bool;
    /// Sets an entity 2D box collider.
    pub fn Ignite_Entity_SetBoxCollider2D(
        uuid: u64,
        ox: f32,
        oy: f32,
        sx: f32,
        sy: f32,
        density: f32,
        friction: f32,
        restitution: f32,
        is_sensor: bool,
    ) -> bool;
    /// Sets an entity 2D circle collider.
    pub fn Ignite_Entity_SetCircleCollider2D(
        uuid: u64,
        cx: f32,
        cy: f32,
        radius: f32,
        density: f32,
        friction: f32,
        restitution: f32,
        is_sensor: bool,
    ) -> bool;
    /// Sets an entity character controller component.
    pub fn Ignite_Entity_SetCharacterController(
        uuid: u64,
        radius: f32,
        height: f32,
        step_height: f32,
        slope_angle: f32,
        mass: f32,
        friction: f32,
    ) -> bool;
    /// Sets an entity audio-source component.
    pub fn Ignite_Entity_SetAudioSource(
        uuid: u64,
        volume: f32,
        pitch: f32,
        pan: f32,
        play_on_start: bool,
        loop_audio: bool,
    ) -> bool;
    /// Sets an entity text component and its display properties.
    /// Any non-null input string must be a readable NUL-terminated C string for the duration of the call.
    pub fn Ignite_Entity_SetText(
        uuid: u64,
        text: *const c_char,
        r: f32,
        g: f32,
        b: f32,
        a: f32,
        kerning: f32,
        line_spacing: f32,
        screen_space: bool,
    ) -> bool;
    /// Sets an entity world-environment component and its fog/exposure properties.
    pub fn Ignite_Entity_SetWorldEnvironment(
        uuid: u64,
        exposure: f32,
        gamma: f32,
        ambient: f32,
        fog_density: f32,
        fr: f32,
        fg: f32,
        fb: f32,
        fa: f32,
        fog_start: f32,
        fog_end: f32,
    ) -> bool;

    // Window & Input API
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
    /// Injects the mouse scroll for the input system.
    pub fn Ignite_Input_InjectMouseScroll(x_offset: f32, y_offset: f32);
    /// Resets the mouse tracking for the input system.
    pub fn Ignite_Input_ResetMouseTracking();

    // Editor Undo/Redo & Window Settings API
    /// Applies the previous editor undoable change.
    pub fn Ignite_Editor_Undo() -> bool;
    /// Reapplies the next editor change.
    pub fn Ignite_Editor_Redo() -> bool;
    /// Reports whether an editor undo is available.
    pub fn Ignite_Editor_CanUndo() -> bool;
    /// Reports whether an editor redo is available.
    pub fn Ignite_Editor_CanRedo() -> bool;
    /// Returns the name of the next editor undo operation.
    /// The returned string is borrowed engine-owned storage; do not free it, and copy it before a later call can replace its backing buffer.
    pub fn Ignite_Editor_GetUndoName() -> *const c_char;
    /// Returns the name of the next editor redo operation.
    /// The returned string is borrowed engine-owned storage; do not free it, and copy it before a later call can replace its backing buffer.
    pub fn Ignite_Editor_GetRedoName() -> *const c_char;
    /// Reports whether vertical synchronization is enabled.
    pub fn Ignite_Window_IsVsyncEnabled() -> bool;
    /// Sets the vsync enabled for the window.
    pub fn Ignite_Window_SetVsyncEnabled(enabled: bool);

    // M3 Hierarchy, Prefab, Camera & Game Viewport Extensions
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
    /// Instantiates a prefab asset under the specified parent.
    /// Any non-null input string must be a readable NUL-terminated C string for the duration of the call.
    pub fn Ignite_Prefab_Instantiate(asset_path: *const c_char, parent_uuid: u64) -> u64;
    /// Creates a prefab from an entity and returns the resulting path.
    /// Any non-null input string must be a readable NUL-terminated C string for the duration of the call.
    /// The returned string is borrowed engine-owned storage; do not free it, and copy it before a later call can replace its backing buffer.
    pub fn Ignite_Prefab_CreateFromEntity(
        entity_uuid: u64,
        dest_dir: *const c_char,
    ) -> *const c_char;
    /// Applies entity changes to its prefab asset.
    pub fn Ignite_Prefab_Apply(entity_uuid: u64) -> bool;
    /// Reverts an entity to its prefab asset state.
    pub fn Ignite_Prefab_Revert(entity_uuid: u64) -> bool;
    /// Unpacks the entity from its prefab instance.
    pub fn Ignite_Prefab_Unpack(entity_uuid: u64) -> bool;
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
    /// Resizes the game viewport.
    pub fn Ignite_GameViewport_Resize(width: u32, height: u32);
    /// Writes game viewport shared-surface metadata to `out_info`.
    /// `out_info` must point to writable `IgniteSharedSurfaceInfo` storage.
    /// The reported native handles are opaque shared-surface handles; use the associated metadata as returned.
    pub fn Ignite_GameViewport_GetSharedSurfaceInfo(out_info: *mut IgniteSharedSurfaceInfo)
    -> bool;

    // M4 Render Settings, Scalability, Shaders & GI Extensions
    /// Returns scene renderer settings as JSON.
    /// The returned string is borrowed engine-owned storage; do not free it, and copy it before a later call can replace its backing buffer.
    pub fn Ignite_SceneRenderer_GetSettingsJson() -> *const c_char;
    /// Applies scene renderer settings from JSON.
    /// Any non-null input string must be a readable NUL-terminated C string for the duration of the call.
    pub fn Ignite_SceneRenderer_SetSettingsJson(json: *const c_char) -> bool;
    /// Applies the selected graphics scalability preset.
    pub fn Ignite_SceneRenderer_ApplyScalabilityPreset(level: c_int) -> bool;
    /// Returns scene renderer statistics as JSON.
    /// The returned string is borrowed engine-owned storage; do not free it, and copy it before a later call can replace its backing buffer.
    pub fn Ignite_SceneRenderer_GetStatsJson() -> *const c_char;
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
    /// Returns the engine’s most recently reported frames per second.
    pub fn Ignite_Engine_GetLastFPS() -> f32;

    // M5 Project Settings, Asset Registry, Network & Undo History Extensions
    /// Returns project settings as JSON.
    /// The returned string is borrowed engine-owned storage; do not free it, and copy it before a later call can replace its backing buffer.
    pub fn Ignite_Project_GetSettingsJson() -> *const c_char;
    /// Applies project settings from JSON.
    /// Any non-null input string must be a readable NUL-terminated C string for the duration of the call.
    pub fn Ignite_Project_SetSettingsJson(json: *const c_char) -> bool;
    /// Sets the project default scene by handle.
    pub fn Ignite_Project_SetDefaultScene(handle: u64) -> bool;
    /// Returns asset registry entries as JSON.
    /// The returned string is borrowed engine-owned storage; do not free it, and copy it before a later call can replace its backing buffer.
    pub fn Ignite_AssetRegistry_ListJson() -> *const c_char;
    /// Returns network statistics as JSON.
    /// The returned string is borrowed engine-owned storage; do not free it, and copy it before a later call can replace its backing buffer.
    pub fn Ignite_Network_GetStatsJson() -> *const c_char;
    /// Returns network chat data as JSON.
    /// The returned string is borrowed engine-owned storage; do not free it, and copy it before a later call can replace its backing buffer.
    pub fn Ignite_Network_GetChatJson() -> *const c_char;
    /// Connects the network client to the supplied host and port.
    /// Any non-null input string must be a readable NUL-terminated C string for the duration of the call.
    pub fn Ignite_Network_Connect(host: *const c_char, port: u16) -> bool;
    /// Disconnects the network client.
    pub fn Ignite_Network_Disconnect();
    /// Starts a network server on the supplied port.
    pub fn Ignite_Network_StartServer(port: u16) -> bool;
    /// Stops the network server.
    pub fn Ignite_Network_StopServer();
    /// Sends a chat message through the network client.
    /// Any non-null input string must be a readable NUL-terminated C string for the duration of the call.
    pub fn Ignite_Network_SendChat(message: *const c_char) -> bool;
    /// Configures simulated network latency, packet loss, and jitter.
    pub fn Ignite_Network_SetSimulation(
        latency_ms: f32,
        packet_loss_pct: f32,
        jitter_ms: f32,
    ) -> bool;
    /// Returns editor undo history as JSON.
    /// The returned string is borrowed engine-owned storage; do not free it, and copy it before a later call can replace its backing buffer.
    pub fn Ignite_Editor_GetUndoHistoryJson() -> *const c_char;

    // M6 Thumbnails, Asset CRUD & Importer Extensions
    /// Retrieves an asset thumbnail in RGBA format. Returns -1 on failure, 0 while pending, or 1 when ready.
    /// When supplied, `out_pixels` must be writable for up to `max_bytes` bytes; dimensions are written through the output pointers when supplied.
    pub fn Ignite_Asset_GetThumbnailRGBA(
        handle: u64,
        out_pixels: *mut u8,
        max_bytes: c_int,
        out_width: *mut c_int,
        out_height: *mut c_int,
    ) -> c_int;
    /// Creates an asset of the supplied type in the destination directory.
    /// Any non-null input string must be a readable NUL-terminated C string for the duration of the call.
    pub fn Ignite_Asset_Create(
        asset_type: *const c_char,
        dest_dir: *const c_char,
        name: *const c_char,
    ) -> u64;
    /// Duplicates the specified asset.
    pub fn Ignite_Asset_Duplicate(handle: u64) -> u64;
    /// Deletes the specified asset.
    pub fn Ignite_Asset_Delete(handle: u64) -> bool;
    /// Renames the specified asset.
    /// Any non-null input string must be a readable NUL-terminated C string for the duration of the call.
    pub fn Ignite_Asset_Rename(handle: u64, new_name: *const c_char) -> bool;
    /// Moves the specified asset to a destination directory.
    /// Any non-null input string must be a readable NUL-terminated C string for the duration of the call.
    pub fn Ignite_Asset_Move(handle: u64, dest_dir: *const c_char) -> bool;
    /// Reimports an asset from its source.
    pub fn Ignite_Asset_Reimport(handle: u64) -> bool;
    /// Creates a folder under the specified asset directory.
    /// Any non-null input string must be a readable NUL-terminated C string for the duration of the call.
    pub fn Ignite_Asset_CreateFolder(parent_dir: *const c_char, name: *const c_char) -> bool;
    /// Deletes the specified asset folder.
    /// Any non-null input string must be a readable NUL-terminated C string for the duration of the call.
    pub fn Ignite_Asset_DeleteFolder(folder_path: *const c_char) -> bool;
    /// Inspects a file and returns importer metadata as JSON.
    /// Any non-null input string must be a readable NUL-terminated C string for the duration of the call.
    /// The returned string is borrowed engine-owned storage; do not free it, and copy it before a later call can replace its backing buffer.
    pub fn Ignite_Importer_InspectFile(filepath: *const c_char) -> *const c_char;
    /// Imports a mesh using the supplied options JSON.
    /// Any non-null input string must be a readable NUL-terminated C string for the duration of the call.
    pub fn Ignite_Importer_ImportMesh(
        source_path: *const c_char,
        dest_dir: *const c_char,
        options_json: *const c_char,
    ) -> bool;

    // M7 Generic Component JSON Inspector Extensions
    /// Reports whether the specified entity has the component type.
    pub fn Ignite_Entity_HasComponent(uuid: u64, component_type: c_int) -> bool;
    /// Returns component data as JSON.
    /// The returned string is borrowed engine-owned storage; do not free it, and copy it before a later call can replace its backing buffer.
    pub fn Ignite_Component_GetJson(uuid: u64, component_type: c_int) -> *const c_char;
    /// Applies component data from JSON.
    /// Any non-null input string must be a readable NUL-terminated C string for the duration of the call.
    pub fn Ignite_Component_SetJson(uuid: u64, component_type: c_int, json: *const c_char) -> bool;
    /// Runs a component-specific action with optional JSON arguments.
    /// Any non-null input string must be a readable NUL-terminated C string for the duration of the call.
    pub fn Ignite_Component_Action(
        uuid: u64,
        component_type: c_int,
        action: *const c_char,
        arg_json: *const c_char,
    ) -> bool;

    // M8/M9 Hosted Asset Editors API
    /// Opens the asset editor for the specified asset handle.
    pub fn Ignite_AssetEditor_Open(handle: u64) -> bool;
    /// Closes the hosted asset editor, optionally saving its changes.
    pub fn Ignite_AssetEditor_Close(handle: u64, save: bool) -> bool;
    /// Saves changes in the hosted asset editor.
    pub fn Ignite_AssetEditor_Save(handle: u64) -> bool;
    /// Returns hosted asset-editor state as JSON.
    /// The returned string is borrowed engine-owned storage; do not free it, and copy it before a later call can replace its backing buffer.
    pub fn Ignite_AssetEditor_GetStateJson(handle: u64) -> *const c_char;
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

    // Engine Status & Prefab Isolation API
    /// Returns engine status as JSON.
    /// The returned string is borrowed engine-owned storage; do not free it, and copy it before a later call can replace its backing buffer.
    pub fn Ignite_Editor_GetEngineStatusJson() -> *const c_char;
    /// Enters isolation mode for the specified prefab.
    pub fn Ignite_Prefab_EnterIsolation(prefab_handle: u64) -> bool;
    /// Exits prefab isolation, optionally saving changes.
    pub fn Ignite_Prefab_ExitIsolation(save: bool) -> bool;
    /// Returns prefab-isolation state as JSON.
    /// The returned string is borrowed engine-owned storage; do not free it, and copy it before a later call can replace its backing buffer.
    pub fn Ignite_Prefab_GetIsolationJson() -> *const c_char;
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::mem::{align_of, offset_of, size_of};

    #[test]
    fn camera_state_matches_cpp_layout() {
        assert_eq!(size_of::<IgniteCameraState>(), 56);
        assert_eq!(align_of::<IgniteCameraState>(), 4);
        assert_eq!(offset_of!(IgniteCameraState, translation), 0);
        assert_eq!(offset_of!(IgniteCameraState, yaw), 12);
        assert_eq!(offset_of!(IgniteCameraState, pitch), 16);
        assert_eq!(offset_of!(IgniteCameraState, fov), 20);
        assert_eq!(offset_of!(IgniteCameraState, farPlane), 24);
        assert_eq!(offset_of!(IgniteCameraState, nearPlane), 28);
        assert_eq!(offset_of!(IgniteCameraState, orthoSize), 32);
        assert_eq!(offset_of!(IgniteCameraState, distance), 36);
        assert_eq!(offset_of!(IgniteCameraState, focusTarget), 40);
        assert_eq!(offset_of!(IgniteCameraState, projectionType), 52);
    }

    #[test]
    fn app_config_matches_cpp_layout() {
        assert_eq!(size_of::<IgniteAppConfig>(), 32);
        assert_eq!(align_of::<IgniteAppConfig>(), 8);
        assert_eq!(offset_of!(IgniteAppConfig, nativeWindowHandle), 0);
        assert_eq!(offset_of!(IgniteAppConfig, width), 8);
        assert_eq!(offset_of!(IgniteAppConfig, height), 12);
        assert_eq!(offset_of!(IgniteAppConfig, offscreen), 16);
        assert_eq!(offset_of!(IgniteAppConfig, graphicsApi), 20);
        assert_eq!(offset_of!(IgniteAppConfig, enableDebug), 24);
    }

    #[test]
    fn shared_surface_info_matches_cpp_layout() {
        assert_eq!(size_of::<IgniteSharedSurfaceInfo>(), 48);
        assert_eq!(align_of::<IgniteSharedSurfaceInfo>(), 8);
        assert_eq!(offset_of!(IgniteSharedSurfaceInfo, sharedTextureHandle), 0);
        assert_eq!(offset_of!(IgniteSharedSurfaceInfo, sharedFenceHandle), 8);
        assert_eq!(offset_of!(IgniteSharedSurfaceInfo, fenceValue), 16);
        assert_eq!(offset_of!(IgniteSharedSurfaceInfo, surfaceGeneration), 24);
        assert_eq!(offset_of!(IgniteSharedSurfaceInfo, width), 32);
        assert_eq!(offset_of!(IgniteSharedSurfaceInfo, height), 36);
        assert_eq!(offset_of!(IgniteSharedSurfaceInfo, dxgiFormat), 40);
        assert_eq!(offset_of!(IgniteSharedSurfaceInfo, bufferIndex), 44);
    }
}
