#![allow(non_camel_case_types, non_snake_case, dead_code)]

use std::ffi::{c_char, c_int, c_void};

#[repr(C)]
#[derive(Clone, Copy, Debug, Default)]
pub struct IgniteAppConfig {
    pub nativeWindowHandle: *mut c_void,
    pub width: u32,
    pub height: u32,
    pub offscreen: bool,
    pub graphicsApi: c_int,
    pub enableDebug: bool,
}

#[repr(C)]
#[derive(Clone, Copy, Debug, Default)]
pub struct IgniteSharedSurfaceInfo {
    pub sharedTextureHandle: *mut c_void,
    pub sharedFenceHandle: *mut c_void,
    pub fenceValue: u64,
    pub surfaceGeneration: u64,
    pub width: u32,
    pub height: u32,
    pub dxgiFormat: u32,
    pub bufferIndex: u32,
}

#[repr(C)]
#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub struct IgniteCameraState {
    pub translation: [f32; 3],
    pub yaw: f32,
    pub pitch: f32,
    pub fov: f32,
    pub farPlane: f32,
    pub nearPlane: f32,
    pub orthoSize: f32,
    pub distance: f32,
    pub focusTarget: [f32; 3],
    pub projectionType: i32,
}

pub type IgniteLogCallback = Option<unsafe extern "C" fn(level: c_int, message: *const c_char)>;
pub type IgniteEntitySelectedCallback = Option<unsafe extern "C" fn(uuid: u64, is_multi_select: bool)>;
pub type IgniteGizmoOperationChangedCallback = Option<unsafe extern "C" fn(op: c_int)>;

unsafe extern "C" {
    pub fn Ignite_SetHostOwnsMessageLoop(host_owns: bool);
    pub fn Ignite_Init(config: *const IgniteAppConfig) -> bool;
    pub fn Ignite_Tick(delta_time: f32);
    pub fn Ignite_Resize(width: u32, height: u32);
    pub fn Ignite_Shutdown();
    pub fn Ignite_GetNativeWindow() -> *mut c_void;
    pub fn Ignite_GetSharedTextureHandle() -> *mut c_void;
    pub fn Ignite_Viewport_GetSharedSurfaceInfo(out_info: *mut IgniteSharedSurfaceInfo) -> bool;
    pub fn Ignite_ReadbackViewportPixels(out_buffer: *mut c_void, buffer_size: u32) -> bool;
    pub fn Ignite_SetLogCallback(callback: IgniteLogCallback);

    // Project API
    pub fn Ignite_Project_New(name: *const c_char, parent_directory: *const c_char) -> bool;
    pub fn Ignite_Project_Open(filepath: *const c_char) -> bool;
    pub fn Ignite_Project_Save() -> bool;
    pub fn Ignite_Project_Close();
    pub fn Ignite_Project_IsOpen() -> bool;
    pub fn Ignite_Project_GetName() -> *const c_char;
    pub fn Ignite_Project_GetDirectory() -> *const c_char;
    pub fn Ignite_Project_GetFilePath() -> *const c_char;
    pub fn Ignite_Project_GetAssetDirectory() -> *const c_char;

    // Asset Manager API
    pub fn Ignite_AssetManager_GetAssetCount() -> u32;
    pub fn Ignite_AssetManager_Refresh();
    pub fn Ignite_AssetManager_SyncFromRust();

    // Editor Camera API
    pub fn Ignite_Camera_SetNavigationMode(mode: c_int);
    pub fn Ignite_Camera_GetNavigationMode() -> c_int;
    pub fn Ignite_Camera_GetState(out_state: *mut IgniteCameraState) -> bool;
    pub fn Ignite_Camera_SetState(state: *const IgniteCameraState) -> bool;

    // Scene Renderer Debug & GameSettings API
    pub fn Ignite_SceneRenderer_GetDebugFlags(
        show_bounding_box: *mut bool,
        show_physics_collider: *mut bool,
        show_entity_names: *mut bool,
    ) -> bool;
    pub fn Ignite_SceneRenderer_SetDebugFlags(
        show_bounding_box: bool,
        show_physics_collider: bool,
        show_entity_names: bool,
    ) -> bool;
    pub fn Ignite_GameSettings_Load() -> bool;
    pub fn Ignite_GameSettings_Save() -> bool;

    // Viewport & Picking API
    pub fn Ignite_Viewport_PickEntity(
        mouse_x: f32,
        mouse_y: f32,
        viewport_width: u32,
        viewport_height: u32,
        is_double_click: bool,
        is_shift_down: bool,
    ) -> u64;
    pub fn Ignite_Viewport_SelectSingleEntityFromViewport(uuid: u64);
    pub fn Ignite_Viewport_SyncSingleSelection(uuid: u64);
    pub fn Ignite_Viewport_AddEntityToSelectionFromViewport(uuid: u64);
    pub fn Ignite_Viewport_DeselectEntityFromViewport(uuid: u64);
    pub fn Ignite_Viewport_IsEntitySelected(uuid: u64) -> bool;
    pub fn Ignite_Viewport_SyncSelectedEntities(uuids: *const u64, count: u32);
    pub fn Ignite_Viewport_GetSelectedEntities(out_uuids: *mut u64, max_count: u32) -> u32;
    pub fn Ignite_Viewport_GetSelectedEntityCount() -> u32;
    pub fn Ignite_Viewport_ClearSelectionFromViewport();
    pub fn Ignite_Viewport_SyncClearSelection();
    pub fn Ignite_Viewport_GetSelectedEntity() -> u64;
    pub fn Ignite_Viewport_SetEntitySelectedCallback(callback: IgniteEntitySelectedCallback);

    // Gizmo & Snapping API
    pub fn Ignite_Viewport_SetGizmoOperation(op: c_int);
    pub fn Ignite_Viewport_GetGizmoOperation() -> c_int;
    pub fn Ignite_Viewport_CycleGizmoOperation();
    pub fn Ignite_Viewport_SetGizmoMode(mode: c_int);
    pub fn Ignite_Viewport_GetGizmoMode() -> c_int;
    pub fn Ignite_Viewport_SetSnapEnabled(enabled: bool);
    pub fn Ignite_Viewport_GetSnapEnabled() -> bool;
    pub fn Ignite_Viewport_SetSnapValue(op: c_int, value: f32);
    pub fn Ignite_Viewport_GetSnapValue(op: c_int) -> f32;
    pub fn Ignite_Viewport_SetGizmoOperationChangedCallback(callback: IgniteGizmoOperationChangedCallback);
    pub fn Ignite_Viewport_IsGizmoBeingUsed() -> bool;

    // Scene API
    pub fn Ignite_Scene_GetRevision() -> u64;
    pub fn Ignite_Scene_DeserializeHierarchyJson(filepath: *const c_char) -> *const c_char;
    pub fn Ignite_Scene_GetActiveHierarchyJson() -> *const c_char;
    pub fn Ignite_Scene_Open(filepath: *const c_char) -> bool;
    pub fn Ignite_Scene_Save() -> bool;
    pub fn Ignite_Scene_SaveAs(filepath: *const c_char) -> bool;
    pub fn Ignite_Scene_New() -> bool;
    pub fn Ignite_Scene_GetCurrentHandle() -> u64;
    pub fn Ignite_Scene_GetActiveHandle() -> u64;
    pub fn Ignite_Scene_GetFilePath() -> *const c_char;
    pub fn Ignite_Scene_IsSaved() -> bool;
    pub fn Ignite_Scene_Play();
    pub fn Ignite_Scene_Stop();
    pub fn Ignite_Scene_Simulate();
    pub fn Ignite_Scene_Pause();
    pub fn Ignite_Scene_StepFrame(frames: c_int);
    pub fn Ignite_Scene_GetState() -> c_int;

    // Entity & Component API
    pub fn Ignite_Entity_Create(name: *const c_char, parent_uuid: u64) -> u64;
    pub fn Ignite_Entity_Delete(uuid: u64) -> bool;
    pub fn Ignite_Entity_Rename(uuid: u64, new_name: *const c_char) -> bool;
    pub fn Ignite_Entity_Reparent(entity_uuid: u64, new_parent_uuid: u64) -> bool;
    pub fn Ignite_Entity_Duplicate(uuid: u64) -> u64;
    pub fn Ignite_Entity_SetActive(uuid: u64, active: bool) -> bool;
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
    pub fn Ignite_Entity_SetSpriteColor(uuid: u64, r: f32, g: f32, b: f32, a: f32) -> bool;
    pub fn Ignite_Entity_AddComponent(uuid: u64, component_type: c_int) -> bool;
    pub fn Ignite_Entity_RemoveComponent(uuid: u64, component_type: c_int) -> bool;

    pub fn Ignite_Entity_SetCamera(
        uuid: u64,
        is_perspective: bool,
        fov: f32,
        near_plane: f32,
        far_plane: f32,
        ortho_size: f32,
    ) -> bool;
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
    pub fn Ignite_Entity_SetCircle2D(
        uuid: u64,
        r: f32,
        g: f32,
        b: f32,
        a: f32,
        thickness: f32,
        fade: f32,
    ) -> bool;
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
    pub fn Ignite_Entity_SetBoxCollider(
        uuid: u64,
        cx: f32,
        cy: f32,
        cz: f32,
        sx: f32,
        sy: f32,
        sz: f32,
    ) -> bool;
    pub fn Ignite_Entity_SetSphereCollider(
        uuid: u64,
        cx: f32,
        cy: f32,
        cz: f32,
        radius: f32,
    ) -> bool;
    pub fn Ignite_Entity_SetCapsuleCollider(
        uuid: u64,
        cx: f32,
        cy: f32,
        cz: f32,
        radius: f32,
        height: f32,
    ) -> bool;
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
    pub fn Ignite_Entity_SetCharacterController(
        uuid: u64,
        radius: f32,
        height: f32,
        step_height: f32,
        slope_angle: f32,
        mass: f32,
        friction: f32,
    ) -> bool;
    pub fn Ignite_Entity_SetAudioSource(
        uuid: u64,
        volume: f32,
        pitch: f32,
        pan: f32,
        play_on_start: bool,
        loop_audio: bool,
    ) -> bool;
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
    pub fn Ignite_Window_RegisterExternalWindowID(sdl_window_id: u32);
    pub fn Ignite_Window_UnregisterExternalWindowID(sdl_window_id: u32);
    pub fn Ignite_Input_InjectKeyEvent(sdl_keycode: c_int, is_down: bool, mod_mask: u16, repeat: bool);
    pub fn Ignite_Input_InjectMouseButton(button: c_int, is_down: bool, x: f32, y: f32);
    pub fn Ignite_Input_InjectMouseMove(x: f32, y: f32);
    pub fn Ignite_Input_InjectMouseScroll(x_offset: f32, y_offset: f32);
    pub fn Ignite_Input_ResetMouseTracking();

    // Editor Undo/Redo & Window Settings API
    pub fn Ignite_Editor_Undo() -> bool;
    pub fn Ignite_Editor_Redo() -> bool;
    pub fn Ignite_Editor_CanUndo() -> bool;
    pub fn Ignite_Editor_CanRedo() -> bool;
    pub fn Ignite_Editor_GetUndoName() -> *const c_char;
    pub fn Ignite_Editor_GetRedoName() -> *const c_char;
    pub fn Ignite_Window_IsVsyncEnabled() -> bool;
    pub fn Ignite_Window_SetVsyncEnabled(enabled: bool);

    // M3 Hierarchy, Prefab, Camera & Game Viewport Extensions
    pub fn Ignite_Scene_CreateFolder(parent_uuid: u64, name: *const c_char) -> u64;
    pub fn Ignite_Scene_CreateEntityPreset(preset_type: *const c_char, parent_uuid: u64) -> u64;
    pub fn Ignite_Scene_ReorderRelativeTo(entity_uuid: u64, target_uuid: u64, drop_pos: c_int) -> bool;
    pub fn Ignite_Scene_ReorderBatchRelativeTo(
        uuids: *const u64,
        count: u32,
        target_uuid: u64,
        drop_pos: c_int,
    ) -> bool;
    pub fn Ignite_Scene_MoveToRoot(uuids: *const u64, count: u32) -> bool;
    pub fn Ignite_Scene_GroupInFolder(uuids: *const u64, count: u32) -> u64;
    pub fn Ignite_Scene_UngroupFolder(folder_uuid: u64) -> bool;
    pub fn Ignite_Scene_ExtractMeshParts(entity_uuid: u64) -> bool;

    pub fn Ignite_Prefab_Instantiate(asset_path: *const c_char, parent_uuid: u64) -> u64;
    pub fn Ignite_Prefab_CreateFromEntity(entity_uuid: u64, dest_dir: *const c_char) -> *const c_char;
    pub fn Ignite_Prefab_Apply(entity_uuid: u64) -> bool;
    pub fn Ignite_Prefab_Revert(entity_uuid: u64) -> bool;
    pub fn Ignite_Prefab_Unpack(entity_uuid: u64) -> bool;

    pub fn Ignite_Camera_FocusSelected() -> bool;
    pub fn Ignite_Camera_SetViewPreset(preset: c_int);
    pub fn Ignite_Camera_GetSettingsJson() -> *const c_char;
    pub fn Ignite_Camera_SetSettingsJson(json: *const c_char) -> bool;
    pub fn Ignite_Viewport_DropAsset(asset_path: *const c_char, screen_x: f32, screen_y: f32) -> u64;

    pub fn Ignite_GameViewport_HasPrimaryCamera() -> bool;
    pub fn Ignite_GameViewport_SetUsePrimaryCamera(enabled: bool);
    pub fn Ignite_GameViewport_GetUsePrimaryCamera() -> bool;
    pub fn Ignite_GameViewport_GetPrimaryCameraInfoJson() -> *const c_char;
    pub fn Ignite_GameViewport_SetActive(active: bool);
    pub fn Ignite_GameViewport_Resize(width: u32, height: u32);
    pub fn Ignite_GameViewport_GetSharedSurfaceInfo(out_info: *mut IgniteSharedSurfaceInfo) -> bool;

    // M4 Render Settings, Scalability, Shaders & GI Extensions
    pub fn Ignite_SceneRenderer_GetSettingsJson() -> *const c_char;
    pub fn Ignite_SceneRenderer_SetSettingsJson(json: *const c_char) -> bool;
    pub fn Ignite_SceneRenderer_ApplyScalabilityPreset(level: c_int) -> bool;
    pub fn Ignite_SceneRenderer_GetStatsJson() -> *const c_char;
    pub fn Ignite_Shader_ListJson() -> *const c_char;
    pub fn Ignite_Shader_Recompile(name_or_path: *const c_char) -> bool;
    pub fn Ignite_Shader_RecompileAll() -> c_int;
    pub fn Ignite_GI_StartBake() -> bool;
    pub fn Ignite_GI_BakeReflectionProbes() -> bool;
    pub fn Ignite_GI_ClearBakedData() -> bool;
    pub fn Ignite_GI_CancelBake();
    pub fn Ignite_GI_GetStatusJson() -> *const c_char;
    pub fn Ignite_Engine_GetLastFPS() -> f32;

    // M5 Project Settings, Asset Registry, Network & Undo History Extensions
    pub fn Ignite_Project_GetSettingsJson() -> *const c_char;
    pub fn Ignite_Project_SetSettingsJson(json: *const c_char) -> bool;
    pub fn Ignite_Project_SetDefaultScene(handle: u64) -> bool;
    pub fn Ignite_AssetRegistry_ListJson() -> *const c_char;
    pub fn Ignite_Network_GetStatsJson() -> *const c_char;
    pub fn Ignite_Network_GetChatJson() -> *const c_char;
    pub fn Ignite_Network_Connect(host: *const c_char, port: u16) -> bool;
    pub fn Ignite_Network_Disconnect();
    pub fn Ignite_Network_StartServer(port: u16) -> bool;
    pub fn Ignite_Network_StopServer();
    pub fn Ignite_Network_SendChat(message: *const c_char) -> bool;
    pub fn Ignite_Network_SetSimulation(latency_ms: f32, packet_loss_pct: f32, jitter_ms: f32) -> bool;
    pub fn Ignite_Editor_GetUndoHistoryJson() -> *const c_char;

    // M6 Thumbnails, Asset CRUD & Importer Extensions
    pub fn Ignite_Asset_GetThumbnailRGBA(
        handle: u64,
        out_pixels: *mut u8,
        max_bytes: c_int,
        out_width: *mut c_int,
        out_height: *mut c_int,
    ) -> c_int;
    pub fn Ignite_Asset_Create(asset_type: *const c_char, dest_dir: *const c_char, name: *const c_char) -> u64;
    pub fn Ignite_Asset_Duplicate(handle: u64) -> u64;
    pub fn Ignite_Asset_Delete(handle: u64) -> bool;
    pub fn Ignite_Asset_Rename(handle: u64, new_name: *const c_char) -> bool;
    pub fn Ignite_Asset_Move(handle: u64, dest_dir: *const c_char) -> bool;
    pub fn Ignite_Asset_Reimport(handle: u64) -> bool;
    pub fn Ignite_Asset_CreateFolder(parent_dir: *const c_char, name: *const c_char) -> bool;
    pub fn Ignite_Asset_DeleteFolder(folder_path: *const c_char) -> bool;
    pub fn Ignite_Importer_InspectFile(filepath: *const c_char) -> *const c_char;
    pub fn Ignite_Importer_ImportMesh(source_path: *const c_char, dest_dir: *const c_char, options_json: *const c_char) -> bool;

    // M7 Generic Component JSON Inspector Extensions
    pub fn Ignite_Entity_HasComponent(uuid: u64, component_type: c_int) -> bool;
    pub fn Ignite_Component_GetJson(uuid: u64, component_type: c_int) -> *const c_char;
    pub fn Ignite_Component_SetJson(uuid: u64, component_type: c_int, json: *const c_char) -> bool;
    pub fn Ignite_Component_Action(uuid: u64, component_type: c_int, action: *const c_char, arg_json: *const c_char) -> bool;

    // M8/M9 Hosted Asset Editors API
    pub fn Ignite_AssetEditor_Open(handle: u64) -> bool;
    pub fn Ignite_AssetEditor_Close(handle: u64, save: bool) -> bool;
    pub fn Ignite_AssetEditor_Save(handle: u64) -> bool;
    pub fn Ignite_AssetEditor_GetStateJson(handle: u64) -> *const c_char;
    pub fn Ignite_AssetEditor_SetStateJson(handle: u64, json: *const c_char) -> bool;
    pub fn Ignite_AssetEditor_Action(handle: u64, action: *const c_char, payload_json: *const c_char) -> bool;
    pub fn Ignite_AssetEditor_Undo(handle: u64) -> bool;
    pub fn Ignite_AssetEditor_Redo(handle: u64) -> bool;
    pub fn Ignite_AssetEditor_GetUndoInfoJson(handle: u64) -> *const c_char;
    pub fn Ignite_AssetEditor_ResizePreview(handle: u64, width: u32, height: u32);
    pub fn Ignite_AssetEditor_GetPreviewSurfaceInfo(handle: u64, out_info: *mut IgniteSharedSurfaceInfo) -> bool;
    pub fn Ignite_AssetEditor_PreviewInput(
        handle: u64,
        event_type: c_int,
        x: f32,
        y: f32,
        dx: f32,
        dy: f32,
        buttons: c_int,
    );
    pub fn Ignite_AssetEditor_GetTextureRGBA(
        handle: u64,
        out_pixels: *mut u8,
        max_bytes: c_int,
        out_width: *mut c_int,
        out_height: *mut c_int,
    ) -> c_int;

    // Engine Status & Prefab Isolation API
    pub fn Ignite_Editor_GetEngineStatusJson() -> *const c_char;
    pub fn Ignite_Prefab_EnterIsolation(prefab_handle: u64) -> bool;
    pub fn Ignite_Prefab_ExitIsolation(save: bool) -> bool;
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
