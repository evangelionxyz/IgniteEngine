#![allow(dead_code)]

use std::cell::RefCell;
use std::collections::VecDeque;
use std::ffi::{CStr, CString, c_char, c_int};
use std::rc::Rc;
use std::sync::OnceLock;

use crossbeam_channel::{Receiver, Sender, unbounded};
use gpui::WindowsSharedSurface;
use ignite_engine_sys::*;
use serde::Deserialize;

#[derive(Clone, Debug)]
pub enum EngineCallbackEvent {
    Log { level: i32, message: String },
    EntitySelected { uuid: u64, multi_select: bool },
    GizmoOperationChanged(i32),
}

static CALLBACK_TX: OnceLock<Sender<EngineCallbackEvent>> = OnceLock::new();

// Holds the single-threaded EngineBridge so we can shut it down AFTER
// `gpui_platform::application().run(...)` returns, avoiding SDL_DestroyWindow
// re-entering GPUI while `App` is mutably borrowed during `on_window_should_close`.
thread_local! {
    static SHARED_ENGINE: RefCell<Option<Rc<RefCell<EngineBridge>>>> = const { RefCell::new(None) };
}

pub fn get_or_init_engine(width: u32, height: u32) -> Rc<RefCell<EngineBridge>> {
    SHARED_ENGINE.with(|slot| {
        let mut slot = slot.borrow_mut();
        if let Some(existing) = slot.as_ref() {
            return existing.clone();
        }
        let bridge = Rc::new(RefCell::new(EngineBridge::init(width, height)));
        *slot = Some(bridge.clone());
        bridge
    })
}

pub fn shutdown_global_engine() {
    SHARED_ENGINE.with(|slot| {
        if let Some(bridge) = slot.borrow_mut().take() {
            bridge.borrow_mut().shutdown();
        }
    });
}

unsafe extern "C" fn on_native_log(level: c_int, message: *const c_char) {
    if message.is_null() {
        return;
    }
    let msg = unsafe { CStr::from_ptr(message) }
        .to_string_lossy()
        .into_owned();
    if let Some(tx) = CALLBACK_TX.get() {
        let _ = tx.send(EngineCallbackEvent::Log {
            level,
            message: msg,
        });
    }
}

unsafe extern "C" fn on_native_entity_selected(uuid: u64, is_multi_select: bool) {
    if let Some(tx) = CALLBACK_TX.get() {
        let _ = tx.send(EngineCallbackEvent::EntitySelected {
            uuid,
            multi_select: is_multi_select,
        });
    }
}

unsafe extern "C" fn on_native_gizmo_changed(op: c_int) {
    if let Some(tx) = CALLBACK_TX.get() {
        let _ = tx.send(EngineCallbackEvent::GizmoOperationChanged(op));
    }
}

#[derive(Clone, Debug, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct HierarchyNodeJson {
    #[serde(default)]
    pub id: String,
    #[serde(default)]
    pub raw_id: u64,
    #[serde(default)]
    pub name: String,
    #[serde(default)]
    pub parent_id: Option<String>,
    #[serde(default = "default_true")]
    pub is_active: bool,
    #[serde(default)]
    pub components: Vec<serde_json::Value>,
    #[serde(default)]
    pub children: Vec<HierarchyNodeJson>,
}

fn default_true() -> bool {
    true
}

pub fn find_entity_in_tree(nodes: &[HierarchyNodeJson], uuid: u64) -> Option<&HierarchyNodeJson> {
    for node in nodes {
        if node.raw_id == uuid {
            return Some(node);
        }
        if let Some(found) = find_entity_in_tree(&node.children, uuid) {
            return Some(found);
        }
    }
    None
}

pub fn count_entities_in_tree(nodes: &[HierarchyNodeJson]) -> usize {
    nodes
        .iter()
        .map(|n| 1 + count_entities_in_tree(&n.children))
        .sum()
}

pub fn comp_type_from_str(kind: &str) -> Option<i32> {
    Some(match kind {
        "Rendering" => 3,
        "Arrow" => 4,
        "Transform" => 5,
        "Camera" => 6,
        "Widget" => 7,
        "Sprite2D" => 8,
        "Circle2D" => 9,
        "PointLight2D" => 10,
        "Text" => 11,
        "SkeletalMesh" => 12,
        "StaticMesh" => 13,
        "DirectionalLight" => 14,
        "BoxCollider2D" => 15,
        "CircleCollider2D" => 16,
        "Rigidbody2D" => 17,
        "Rigidbody" => 18,
        "PlaneCollider" => 19,
        "BoxCollider" => 20,
        "SphereCollider" => 21,
        "CapsuleCollider" => 22,
        "MeshCollider" => 23,
        "AudioSource" => 24,
        "Script" => 25,
        "WorldEnvironment" => 26,
        "Animator2D" => 27,
        "PointLight" => 28,
        "SpotLight" => 29,
        "CharacterController" => 30,
        "Terrain" => 31,
        "HeightFieldCollider" => 32,
        "Prefab" => 33,
        "ParticleSystem" => 34,
        "PhysicsJoint" => 35,
        "NetworkIdentity" => 36,
        "LuaScript" => 37,
        _ => return None,
    })
}

pub const ADDABLE_COMPONENTS: &[(&str, i32)] = &[
    ("Camera", 6),
    ("Directional Light", 14),
    ("Point Light", 28),
    ("Spot Light", 29),
    ("Point Light 2D", 10),
    ("Static Mesh", 13),
    ("Skeletal Mesh", 12),
    ("Sprite 2D", 8),
    ("Circle 2D", 9),
    ("Text", 11),
    ("Rigid Body", 18),
    ("Box Collider", 20),
    ("Sphere Collider", 21),
    ("Capsule Collider", 22),
    ("Rigid Body 2D", 17),
    ("Box Collider 2D", 15),
    ("Circle Collider 2D", 16),
    ("Character Controller", 30),
    ("Audio Source", 24),
    ("World Environment", 26),
    ("Lua Script", 37),
    ("C# Script", 25),
];

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum SceneState {
    Edit = 0,
    Play = 1,
    Pause = 2,
    Simulate = 3,
}

impl From<i32> for SceneState {
    fn from(value: i32) -> Self {
        match value {
            2 => SceneState::Play,
            3 => SceneState::Simulate,
            4 => SceneState::Pause,
            _ => SceneState::Edit,
        }
    }
}

#[derive(Clone, Debug)]
pub struct LogEntry {
    pub level: i32,
    pub message: String,
}

pub struct EngineBridge {
    initialized: bool,
    rx: Receiver<EngineCallbackEvent>,
    pub logs: VecDeque<LogEntry>,
    pub selected_entity: Option<u64>,
    pub gizmo_op: i32,
    pub gizmo_mode: i32,
    pub snap_enabled: bool,
    pub nav_mode: i32,
    pub viewport_width: u32,
    pub viewport_height: u32,
    pub fps: f32,
    frame_count: u32,
    fps_accum: f32,
}

impl EngineBridge {
    pub fn init(width: u32, height: u32) -> Self {
        let (tx, rx) = unbounded();
        let _ = CALLBACK_TX.set(tx);

        unsafe {
            Ignite_SetHostOwnsMessageLoop(true);
            Ignite_SetLogCallback(Some(on_native_log));
        }

        let config = IgniteAppConfig {
            nativeWindowHandle: std::ptr::null_mut(),
            width: width.max(1),
            height: height.max(1),
            offscreen: true,
            graphicsApi: 0, // Vulkan (with D3D11 shared surface interop)
            enableDebug: false,
        };

        let initialized = unsafe { Ignite_Init(&config) };
        if initialized {
            unsafe {
                Ignite_Viewport_SetEntitySelectedCallback(Some(on_native_entity_selected));
                Ignite_Viewport_SetGizmoOperationChangedCallback(Some(on_native_gizmo_changed));
                Ignite_Camera_SetNavigationMode(0);
            }
        }

        Self {
            initialized,
            rx,
            logs: VecDeque::with_capacity(512),
            selected_entity: None,
            gizmo_op: unsafe {
                if initialized {
                    Ignite_Viewport_GetGizmoOperation()
                } else {
                    0
                }
            },
            gizmo_mode: unsafe {
                if initialized {
                    Ignite_Viewport_GetGizmoMode()
                } else {
                    0
                }
            },
            snap_enabled: unsafe {
                if initialized {
                    Ignite_Viewport_GetSnapEnabled()
                } else {
                    true
                }
            },
            nav_mode: unsafe {
                if initialized {
                    Ignite_Camera_GetNavigationMode()
                } else {
                    0
                }
            },
            viewport_width: width.max(1),
            viewport_height: height.max(1),
            fps: 0.0,
            frame_count: 0,
            fps_accum: 0.0,
        }
    }

    pub fn is_initialized(&self) -> bool {
        self.initialized
    }

    pub fn is_gizmo_being_used(&self) -> bool {
        self.initialized && unsafe { Ignite_Viewport_IsGizmoBeingUsed() }
    }

    pub fn scene_revision(&self) -> u64 {
        if !self.initialized {
            return 0;
        }
        unsafe { Ignite_Scene_GetRevision() }
    }

    pub fn undo_name(&self) -> Option<String> {
        if !self.initialized {
            return None;
        }
        cstr_to_string(unsafe { Ignite_Editor_GetUndoName() })
    }

    pub fn redo_name(&self) -> Option<String> {
        if !self.initialized {
            return None;
        }
        cstr_to_string(unsafe { Ignite_Editor_GetRedoName() })
    }

    pub fn camera_state(&self) -> Option<IgniteCameraState> {
        if !self.initialized {
            return None;
        }
        let mut state = IgniteCameraState::default();
        if unsafe { Ignite_Camera_GetState(&mut state) } {
            Some(state)
        } else {
            None
        }
    }

    pub fn set_camera_state(&self, state: &IgniteCameraState) -> bool {
        self.initialized && unsafe { Ignite_Camera_SetState(state) }
    }

    pub fn debug_flags(&self) -> Option<(bool, bool, bool)> {
        if !self.initialized {
            return None;
        }
        let mut bbox = false;
        let mut collider = false;
        let mut names = false;
        if unsafe { Ignite_SceneRenderer_GetDebugFlags(&mut bbox, &mut collider, &mut names) } {
            Some((bbox, collider, names))
        } else {
            None
        }
    }

    pub fn set_debug_flags(&self, bbox: bool, collider: bool, names: bool) -> bool {
        self.initialized && unsafe { Ignite_SceneRenderer_SetDebugFlags(bbox, collider, names) }
    }

    pub fn load_game_settings(&self) -> bool {
        self.initialized && unsafe { Ignite_GameSettings_Load() }
    }

    pub fn save_game_settings(&self) -> bool {
        self.initialized && unsafe { Ignite_GameSettings_Save() }
    }

    pub fn tick(&mut self, dt: f32) -> (Option<WindowsSharedSurface>, bool, Option<u64>) {
        if !self.initialized {
            return (None, false, None);
        }

        let clamped_dt = dt.clamp(0.0001, 0.1);
        unsafe { Ignite_Tick(clamped_dt) };

        self.frame_count += 1;
        self.fps_accum += clamped_dt;
        let mut ui_dirty = false;
        let mut picked_entity = None;
        if self.fps_accum >= 0.5 {
            self.fps = self.frame_count as f32 / self.fps_accum;
            self.frame_count = 0;
            self.fps_accum = 0.0;
            ui_dirty = true;
        }

        while let Ok(ev) = self.rx.try_recv() {
            ui_dirty = true;
            match ev {
                EngineCallbackEvent::Log { level, message } => {
                    if self.logs.len() >= 1000 {
                        self.logs.pop_front();
                    }
                    self.logs.push_back(LogEntry { level, message });
                }
                EngineCallbackEvent::EntitySelected { uuid, .. } => {
                    self.selected_entity = if uuid == 0 { None } else { Some(uuid) };
                    picked_entity = Some(uuid);
                }
                EngineCallbackEvent::GizmoOperationChanged(op) => {
                    self.gizmo_op = op;
                }
            }
        }

        let mut info = IgniteSharedSurfaceInfo::default();
        let surface = if unsafe { Ignite_Viewport_GetSharedSurfaceInfo(&mut info) }
            && !info.sharedTextureHandle.is_null()
        {
            Some(WindowsSharedSurface {
                texture_handle: info.sharedTextureHandle as usize,
                fence_handle: info.sharedFenceHandle as usize,
                fence_value: info.fenceValue,
                generation: info.surfaceGeneration,
                width: info.width,
                height: info.height,
            })
        } else {
            None
        };

        (surface, ui_dirty, picked_entity)
    }

    pub fn resize(&mut self, width: u32, height: u32) {
        let w = width.max(1);
        let h = height.max(1);
        if !self.initialized || (self.viewport_width == w && self.viewport_height == h) {
            return;
        }
        self.viewport_width = w;
        self.viewport_height = h;
        unsafe { Ignite_Resize(w, h) };
    }

    pub fn shutdown(&mut self) {
        if self.initialized {
            unsafe {
                Ignite_Viewport_SetEntitySelectedCallback(None);
                Ignite_Viewport_SetGizmoOperationChangedCallback(None);
                Ignite_SetLogCallback(None);
                Ignite_Shutdown();
            }
            self.initialized = false;
        }
    }

    // ---- Project ----
    pub fn project_is_open(&self) -> bool {
        self.initialized && unsafe { Ignite_Project_IsOpen() }
    }

    pub fn project_name(&self) -> Option<String> {
        if !self.project_is_open() {
            return None;
        }
        cstr_to_string(unsafe { Ignite_Project_GetName() })
    }

    pub fn project_directory(&self) -> Option<String> {
        if !self.project_is_open() {
            return None;
        }
        cstr_to_string(unsafe { Ignite_Project_GetDirectory() })
    }

    pub fn project_asset_directory(&self) -> Option<String> {
        if !self.project_is_open() {
            return None;
        }
        cstr_to_string(unsafe { Ignite_Project_GetAssetDirectory() })
    }

    pub fn project_new(&mut self, name: &str, parent_dir: &str) -> bool {
        let Ok(c_name) = CString::new(name) else {
            return false;
        };
        let Ok(c_dir) = CString::new(parent_dir) else {
            return false;
        };
        self.selected_entity = None;
        self.initialized && unsafe { Ignite_Project_New(c_name.as_ptr(), c_dir.as_ptr()) }
    }

    pub fn project_open(&mut self, filepath: &str) -> bool {
        let Ok(c_path) = CString::new(filepath) else {
            return false;
        };
        self.selected_entity = None;
        self.initialized && unsafe { Ignite_Project_Open(c_path.as_ptr()) }
    }

    pub fn project_save(&self) -> bool {
        self.initialized && unsafe { Ignite_Project_Save() }
    }

    pub fn project_close(&mut self) {
        if self.initialized {
            self.selected_entity = None;
            unsafe { Ignite_Project_Close() };
        }
    }

    pub fn asset_manager_refresh(&self) {
        if self.initialized {
            unsafe { Ignite_AssetManager_Refresh() };
        }
    }

    // ---- Scene ----
    pub fn scene_new(&mut self) -> bool {
        self.selected_entity = None;
        self.initialized && unsafe { Ignite_Scene_New() }
    }

    pub fn scene_open(&mut self, filepath: &str) -> bool {
        let Ok(c_path) = CString::new(filepath) else {
            return false;
        };
        self.selected_entity = None;
        self.initialized && unsafe { Ignite_Scene_Open(c_path.as_ptr()) }
    }

    pub fn scene_save(&self) -> bool {
        self.initialized && unsafe { Ignite_Scene_Save() }
    }

    pub fn scene_save_as(&self, filepath: &str) -> bool {
        let Ok(c_path) = CString::new(filepath) else {
            return false;
        };
        self.initialized && unsafe { Ignite_Scene_SaveAs(c_path.as_ptr()) }
    }

    pub fn scene_filepath(&self) -> Option<String> {
        if !self.initialized {
            return None;
        }
        cstr_to_string(unsafe { Ignite_Scene_GetFilePath() })
    }

    pub fn scene_is_saved(&self) -> bool {
        !self.initialized || unsafe { Ignite_Scene_IsSaved() }
    }

    pub fn scene_state(&self) -> SceneState {
        if !self.initialized {
            return SceneState::Edit;
        }
        SceneState::from(unsafe { Ignite_Scene_GetState() })
    }

    pub fn scene_play(&self) {
        if self.initialized {
            unsafe { Ignite_Scene_Play() };
        }
    }

    pub fn scene_simulate(&self) {
        if self.initialized {
            unsafe { Ignite_Scene_Simulate() };
        }
    }

    pub fn scene_pause(&self) {
        if self.initialized {
            unsafe { Ignite_Scene_Pause() };
        }
    }

    pub fn scene_stop(&self) {
        if self.initialized {
            unsafe { Ignite_Scene_Stop() };
        }
    }

    pub fn scene_step(&self) {
        if self.initialized {
            unsafe { Ignite_Scene_StepFrame(1) };
        }
    }

    pub fn scene_hierarchy(&self) -> Vec<HierarchyNodeJson> {
        if !self.initialized {
            return Vec::new();
        }
        let Some(json) = cstr_to_string(unsafe { Ignite_Scene_GetActiveHierarchyJson() }) else {
            return Vec::new();
        };
        serde_json::from_str(&json).unwrap_or_default()
    }

    // ---- Undo/Redo & Window ----
    pub fn undo(&self) -> bool {
        self.initialized && unsafe { Ignite_Editor_Undo() }
    }

    pub fn redo(&self) -> bool {
        self.initialized && unsafe { Ignite_Editor_Redo() }
    }

    pub fn can_undo(&self) -> bool {
        self.initialized && unsafe { Ignite_Editor_CanUndo() }
    }

    pub fn can_redo(&self) -> bool {
        self.initialized && unsafe { Ignite_Editor_CanRedo() }
    }

    pub fn is_vsync(&self) -> bool {
        self.initialized && unsafe { Ignite_Window_IsVsyncEnabled() }
    }

    pub fn set_vsync(&self, enabled: bool) {
        if self.initialized {
            unsafe { Ignite_Window_SetVsyncEnabled(enabled) };
        }
    }

    // ---- Camera & Gizmo ----
    pub fn set_navigation_mode(&mut self, mode: i32) {
        self.nav_mode = mode;
        if self.initialized {
            unsafe { Ignite_Camera_SetNavigationMode(mode) };
        }
    }

    pub fn set_gizmo_operation(&mut self, op: i32) {
        self.gizmo_op = op;
        if self.initialized {
            unsafe { Ignite_Viewport_SetGizmoOperation(op) };
        }
    }

    pub fn set_gizmo_mode(&mut self, mode: i32) {
        self.gizmo_mode = mode;
        if self.initialized {
            unsafe { Ignite_Viewport_SetGizmoMode(mode) };
        }
    }

    pub fn set_snap_enabled(&mut self, enabled: bool) {
        self.snap_enabled = enabled;
        if self.initialized {
            unsafe { Ignite_Viewport_SetSnapEnabled(enabled) };
        }
    }

    // ---- Selection & Entities ----
    pub fn pick_entity(&mut self, x: f32, y: f32, double_click: bool, shift: bool) -> u64 {
        if !self.initialized {
            return 0;
        }
        let uuid = unsafe {
            Ignite_Viewport_PickEntity(
                x,
                y,
                self.viewport_width,
                self.viewport_height,
                double_click,
                shift,
            )
        };
        if shift {
            if uuid != 0 {
                if unsafe { Ignite_Viewport_IsEntitySelected(uuid) } {
                    unsafe { Ignite_Viewport_DeselectEntityFromViewport(uuid) };
                } else {
                    unsafe { Ignite_Viewport_AddEntityToSelectionFromViewport(uuid) };
                }
            }
        } else if uuid == 0 {
            unsafe { Ignite_Viewport_ClearSelectionFromViewport() };
        } else {
            unsafe { Ignite_Viewport_SelectSingleEntityFromViewport(uuid) };
        }
        let active = unsafe { Ignite_Viewport_GetSelectedEntity() };
        self.selected_entity = if active == 0 { None } else { Some(active) };
        active
    }

    pub fn select_entity(&mut self, uuid: Option<u64>) {
        self.selected_entity = uuid;
        if !self.initialized {
            return;
        }
        match uuid {
            Some(id) if id != 0 => unsafe { Ignite_Viewport_SyncSingleSelection(id) },
            _ => unsafe { Ignite_Viewport_SyncClearSelection() },
        }
    }

    pub fn create_entity(&mut self, name: &str, parent: u64) -> Option<u64> {
        let c_name = CString::new(name).ok()?;
        let id = unsafe { Ignite_Entity_Create(c_name.as_ptr(), parent) };
        if id != 0 {
            self.select_entity(Some(id));
            Some(id)
        } else {
            None
        }
    }

    pub fn delete_entity(&mut self, uuid: u64) -> bool {
        if !self.initialized {
            return false;
        }
        let ok = unsafe { Ignite_Entity_Delete(uuid) };
        if ok && self.selected_entity == Some(uuid) {
            self.selected_entity = None;
        }
        ok
    }

    pub fn duplicate_entity(&mut self, uuid: u64) -> Option<u64> {
        if !self.initialized {
            return None;
        }
        let new_id = unsafe { Ignite_Entity_Duplicate(uuid) };
        if new_id != 0 {
            self.select_entity(Some(new_id));
            Some(new_id)
        } else {
            None
        }
    }

    pub fn rename_entity(&self, uuid: u64, name: &str) -> bool {
        let Ok(c_name) = CString::new(name) else {
            return false;
        };
        self.initialized && unsafe { Ignite_Entity_Rename(uuid, c_name.as_ptr()) }
    }

    pub fn set_entity_active(&self, uuid: u64, active: bool) -> bool {
        self.initialized && unsafe { Ignite_Entity_SetActive(uuid, active) }
    }

    pub fn add_component(&self, uuid: u64, comp_type: i32) -> bool {
        self.initialized && unsafe { Ignite_Entity_AddComponent(uuid, comp_type) }
    }

    pub fn remove_component(&self, uuid: u64, comp_type: i32) -> bool {
        self.initialized && unsafe { Ignite_Entity_RemoveComponent(uuid, comp_type) }
    }

    pub fn set_entity_transform(
        &self,
        uuid: u64,
        pos: [f32; 3],
        rot: [f32; 3],
        scale: [f32; 3],
    ) -> bool {
        self.initialized
            && unsafe {
                Ignite_Entity_SetTransform(
                    uuid, pos[0], pos[1], pos[2], rot[0], rot[1], rot[2], scale[0], scale[1],
                    scale[2],
                )
            }
    }

    pub fn set_camera(
        &self,
        uuid: u64,
        is_perspective: bool,
        fov: f32,
        near: f32,
        far: f32,
        ortho_size: f32,
    ) -> bool {
        self.initialized
            && unsafe {
                Ignite_Entity_SetCamera(uuid, is_perspective, fov, near, far, ortho_size)
            }
    }

    pub fn set_directional_light(
        &self,
        uuid: u64,
        color: [f32; 4],
        intensity: f32,
        shadow_distance: f32,
        cast_shadows: bool,
    ) -> bool {
        self.initialized
            && unsafe {
                Ignite_Entity_SetDirectionalLight(
                    uuid,
                    color[0],
                    color[1],
                    color[2],
                    color[3],
                    intensity,
                    shadow_distance,
                    cast_shadows,
                )
            }
    }

    pub fn set_point_light(
        &self,
        uuid: u64,
        color: [f32; 4],
        intensity: f32,
        range: f32,
        enabled: bool,
    ) -> bool {
        self.initialized
            && unsafe {
                Ignite_Entity_SetPointLight(
                    uuid, color[0], color[1], color[2], color[3], intensity, range, enabled,
                )
            }
    }

    pub fn set_spot_light(
        &self,
        uuid: u64,
        color: [f32; 4],
        intensity: f32,
        range: f32,
        inner_cone: f32,
        outer_cone: f32,
        enabled: bool,
    ) -> bool {
        self.initialized
            && unsafe {
                Ignite_Entity_SetSpotLight(
                    uuid,
                    color[0],
                    color[1],
                    color[2],
                    color[3],
                    intensity,
                    range,
                    inner_cone,
                    outer_cone,
                    enabled,
                )
            }
    }

    pub fn set_point_light_2d(
        &self,
        uuid: u64,
        color: [f32; 4],
        radius: f32,
        intensity: f32,
        enabled: bool,
    ) -> bool {
        self.initialized
            && unsafe {
                Ignite_Entity_SetPointLight2D(
                    uuid, color[0], color[1], color[2], color[3], radius, intensity, enabled,
                )
            }
    }

    pub fn set_sprite_2d(
        &self,
        uuid: u64,
        color: [f32; 4],
        tiling: [f32; 2],
        flip_x: bool,
        flip_y: bool,
    ) -> bool {
        self.initialized
            && unsafe {
                Ignite_Entity_SetSprite2D(
                    uuid, color[0], color[1], color[2], color[3], tiling[0], tiling[1], flip_x,
                    flip_y,
                )
            }
    }

    pub fn set_circle_2d(
        &self,
        uuid: u64,
        color: [f32; 4],
        thickness: f32,
        fade: f32,
    ) -> bool {
        self.initialized
            && unsafe {
                Ignite_Entity_SetCircle2D(
                    uuid, color[0], color[1], color[2], color[3], thickness, fade,
                )
            }
    }

    pub fn set_rigidbody(
        &self,
        uuid: u64,
        body_type: i32,
        mass: f32,
        linear_damping: f32,
        angular_damping: f32,
        friction: f32,
        restitution: f32,
        use_gravity: bool,
    ) -> bool {
        self.initialized
            && unsafe {
                Ignite_Entity_SetRigidbody(
                    uuid,
                    body_type,
                    mass,
                    linear_damping,
                    angular_damping,
                    friction,
                    restitution,
                    use_gravity,
                )
            }
    }

    pub fn set_rigidbody_2d(
        &self,
        uuid: u64,
        body_type: i32,
        gravity_scale: f32,
        linear_damping: f32,
        angular_damping: f32,
        fixed_rotation: bool,
        is_awake: bool,
        is_enabled: bool,
    ) -> bool {
        self.initialized
            && unsafe {
                Ignite_Entity_SetRigidbody2D(
                    uuid,
                    body_type,
                    gravity_scale,
                    linear_damping,
                    angular_damping,
                    fixed_rotation,
                    is_awake,
                    is_enabled,
                )
            }
    }

    pub fn set_box_collider(&self, uuid: u64, center: [f32; 3], size: [f32; 3]) -> bool {
        self.initialized
            && unsafe {
                Ignite_Entity_SetBoxCollider(
                    uuid, center[0], center[1], center[2], size[0], size[1], size[2],
                )
            }
    }

    pub fn set_sphere_collider(&self, uuid: u64, center: [f32; 3], radius: f32) -> bool {
        self.initialized
            && unsafe {
                Ignite_Entity_SetSphereCollider(uuid, center[0], center[1], center[2], radius)
            }
    }

    pub fn set_capsule_collider(
        &self,
        uuid: u64,
        center: [f32; 3],
        radius: f32,
        height: f32,
    ) -> bool {
        self.initialized
            && unsafe {
                Ignite_Entity_SetCapsuleCollider(
                    uuid, center[0], center[1], center[2], radius, height,
                )
            }
    }

    pub fn set_box_collider_2d(
        &self,
        uuid: u64,
        offset: [f32; 2],
        size: [f32; 2],
        density: f32,
        friction: f32,
        restitution: f32,
        is_sensor: bool,
    ) -> bool {
        self.initialized
            && unsafe {
                Ignite_Entity_SetBoxCollider2D(
                    uuid,
                    offset[0],
                    offset[1],
                    size[0],
                    size[1],
                    density,
                    friction,
                    restitution,
                    is_sensor,
                )
            }
    }

    pub fn set_circle_collider_2d(
        &self,
        uuid: u64,
        center: [f32; 2],
        radius: f32,
        density: f32,
        friction: f32,
        restitution: f32,
        is_sensor: bool,
    ) -> bool {
        self.initialized
            && unsafe {
                Ignite_Entity_SetCircleCollider2D(
                    uuid,
                    center[0],
                    center[1],
                    radius,
                    density,
                    friction,
                    restitution,
                    is_sensor,
                )
            }
    }

    pub fn set_character_controller(
        &self,
        uuid: u64,
        radius: f32,
        height: f32,
        step_height: f32,
        slope_angle: f32,
        mass: f32,
        friction: f32,
    ) -> bool {
        self.initialized
            && unsafe {
                Ignite_Entity_SetCharacterController(
                    uuid,
                    radius,
                    height,
                    step_height,
                    slope_angle,
                    mass,
                    friction,
                )
            }
    }

    pub fn set_audio_source(
        &self,
        uuid: u64,
        volume: f32,
        pitch: f32,
        pan: f32,
        play_on_start: bool,
        loop_audio: bool,
    ) -> bool {
        self.initialized
            && unsafe {
                Ignite_Entity_SetAudioSource(uuid, volume, pitch, pan, play_on_start, loop_audio)
            }
    }

    pub fn set_world_environment(
        &self,
        uuid: u64,
        exposure: f32,
        gamma: f32,
        ambient: f32,
        fog_density: f32,
        fog_color: [f32; 4],
        fog_start: f32,
        fog_end: f32,
    ) -> bool {
        self.initialized
            && unsafe {
                Ignite_Entity_SetWorldEnvironment(
                    uuid,
                    exposure,
                    gamma,
                    ambient,
                    fog_density,
                    fog_color[0],
                    fog_color[1],
                    fog_color[2],
                    fog_color[3],
                    fog_start,
                    fog_end,
                )
            }
    }

    // ---- Input Injection ----
    pub fn inject_key(&self, sdl_key: i32, down: bool, mod_mask: u16, repeat: bool) {
        if self.initialized {
            unsafe { Ignite_Input_InjectKeyEvent(sdl_key, down, mod_mask, repeat) };
        }
    }

    pub fn inject_mouse_button(&self, sdl_button: i32, down: bool, x: f32, y: f32) {
        if self.initialized {
            unsafe { Ignite_Input_InjectMouseButton(sdl_button, down, x, y) };
        }
    }

    pub fn inject_mouse_move(&self, x: f32, y: f32) {
        if self.initialized {
            unsafe { Ignite_Input_InjectMouseMove(x, y) };
        }
    }

    pub fn inject_mouse_scroll(&self, dx: f32, dy: f32) {
        if self.initialized {
            unsafe { Ignite_Input_InjectMouseScroll(dx, dy) };
        }
    }

    pub fn reparent_entity(&self, uuid: u64, new_parent_uuid: u64) -> bool {
        if !self.initialized || uuid == 0 || uuid == new_parent_uuid {
            return false;
        }
        unsafe { Ignite_Entity_Reparent(uuid, new_parent_uuid) }
    }

    pub fn selected_entities(&self) -> Vec<u64> {
        if !self.initialized {
            return self.selected_entity.into_iter().collect();
        }
        let mut buf = [0u64; 128];
        let count = unsafe { Ignite_Viewport_GetSelectedEntities(buf.as_mut_ptr(), 128) } as usize;
        if count == 0 {
            self.selected_entity.into_iter().collect()
        } else {
            buf[..count.min(128)].to_vec()
        }
    }

    pub fn select_entities(&mut self, uuids: &[u64]) {
        self.selected_entity = uuids.last().copied();
        if !self.initialized {
            return;
        }
        if uuids.is_empty() {
            unsafe { Ignite_Viewport_SyncClearSelection() };
        } else {
            unsafe { Ignite_Viewport_SyncSelectedEntities(uuids.as_ptr(), uuids.len() as u32) };
        }
    }

    pub fn focus_on_position(&self, target: [f32; 3]) -> bool {
        if let Some(mut st) = self.camera_state() {
            let dist = st.distance.max(4.0);
            st.focusTarget = target;
            st.distance = dist;
            // Recompute orbit offset from yaw/pitch radians (or leave engine to orbit on focusTarget)
            let yaw = st.yaw.to_radians();
            let pitch = st.pitch.to_radians();
            let dir_x = pitch.cos() * yaw.sin();
            let dir_y = pitch.sin();
            let dir_z = pitch.cos() * yaw.cos();
            st.translation = [
                target[0] + dir_x * dist,
                target[1] + dir_y * dist,
                target[2] + dir_z * dist,
            ];
            return self.set_camera_state(&st);
        }
        false
    }

    pub fn reset_camera(&self) -> bool {
        if let Some(mut st) = self.camera_state() {
            st.translation = [0.0, 4.0, 10.0];
            st.focusTarget = [0.0, 0.0, 0.0];
            st.distance = 10.77;
            st.yaw = 0.0;
            st.pitch = -20.0;
            return self.set_camera_state(&st);
        }
        false
    }

    pub fn reset_mouse_tracking(&self) {
        if self.initialized {
            unsafe { Ignite_Input_ResetMouseTracking() };
        }
    }
}

impl Drop for EngineBridge {
    fn drop(&mut self) {
        self.shutdown();
    }
}

fn cstr_to_string(ptr: *const c_char) -> Option<String> {
    if ptr.is_null() {
        return None;
    }
    let s = unsafe { CStr::from_ptr(ptr) }.to_string_lossy().into_owned();
    if s.is_empty() { None } else { Some(s) }
}
