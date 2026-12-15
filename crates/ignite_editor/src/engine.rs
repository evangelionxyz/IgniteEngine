#![allow(dead_code)]

use std::cell::{Cell, RefCell};
use std::collections::{HashMap, VecDeque};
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
        "ID" => 1,
        "Rendering" => 2,
        "Arrow" => 3,
        "Transform" => 4,
        "Camera" => 5,
        "Widget" => 6,
        "Sprite2D" => 7,
        "Circle2D" => 8,
        "PointLight2D" => 9,
        "Text" => 10,
        "SkeletalMesh" => 11,
        "StaticMesh" => 12,
        "DirectionalLight" => 13,
        "BoxCollider2D" => 14,
        "CircleCollider2D" => 15,
        "Rigidbody2D" => 16,
        "Rigidbody" => 17,
        "PlaneCollider" => 18,
        "BoxCollider" => 19,
        "SphereCollider" => 20,
        "CapsuleCollider" => 21,
        "MeshCollider" => 22,
        "AudioSource" => 23,
        "Script" | "C# Script" => 24,
        "WorldEnvironment" => 25,
        "Animator2D" => 26,
        "PointLight" => 27,
        "SpotLight" => 28,
        "CharacterController" => 29,
        "Terrain" => 30,
        "HeightFieldCollider" => 31,
        "Prefab" => 32,
        "ParticleSystem" => 33,
        "PhysicsJoint" => 34,
        "NetworkIdentity" => 35,
        "LuaScript" => 36,
        "IrradianceVolume" => 37,
        "ReflectionProbe" => 38,
        "AudioListener" => 39,
        "Vehicle" => 40,
        "Ragdoll" => 41,
        "NavMesh" => 42,
        "NavAgent" => 43,
        "BehaviorTree" => 44,
        "Decal" => 45,
        _ => return None,
    })
}

pub const ADDABLE_COMPONENTS: &[(&str, &str, i32)] = &[
    // Core & Rendering
    ("Rendering", "Core", 2),
    ("Camera", "Camera", 5),
    ("Widget", "UI", 6),
    // Lighting & Environment
    ("Directional Light", "Lighting", 13),
    ("Point Light", "Lighting", 27),
    ("Spot Light", "Lighting", 28),
    ("World Environment", "Lighting", 25),
    ("Irradiance Volume", "Lighting", 37),
    ("Reflection Probe", "Lighting", 38),
    ("Decal", "Lighting", 45),
    // Mesh & VFX
    ("Static Mesh", "Mesh", 12),
    ("Skeletal Mesh", "Mesh", 11),
    ("Terrain", "World", 30),
    ("Particle System", "VFX", 33),
    // 2D
    ("Sprite 2D", "2D", 7),
    ("Circle 2D", "2D", 8),
    ("Point Light 2D", "2D", 9),
    ("Text", "2D", 10),
    ("Animator 2D", "2D", 26),
    ("Rigid Body 2D", "2D", 16),
    ("Box Collider 2D", "2D", 14),
    ("Circle Collider 2D", "2D", 15),
    // Physics 3D
    ("Rigid Body", "Physics", 17),
    ("Box Collider", "Physics", 19),
    ("Sphere Collider", "Physics", 20),
    ("Capsule Collider", "Physics", 21),
    ("Plane Collider", "Physics", 18),
    ("Mesh Collider", "Physics", 22),
    ("HeightField Collider", "Physics", 31),
    ("Character Controller", "Physics", 29),
    ("Physics Joint", "Physics", 34),
    ("Vehicle", "Physics", 40),
    ("Ragdoll", "Physics", 41),
    // Audio & AI & Networking & Scripting
    ("Audio Source", "Audio", 23),
    ("Audio Listener", "Audio", 39),
    ("NavMesh", "AI", 42),
    ("NavAgent", "AI", 43),
    ("Behavior Tree", "AI", 44),
    ("Network Identity", "Network", 35),
    ("Lua Script", "Scripting", 36),
    ("C# Script", "Scripting", 24),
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
    pub time: String,
    pub level: i32,
    pub message: String,
}

fn format_local_hhmmss() -> String {
    #[repr(C)]
    struct SystemTime {
        year: u16,
        month: u16,
        day_of_week: u16,
        day: u16,
        hour: u16,
        minute: u16,
        second: u16,
        milliseconds: u16,
    }
    unsafe extern "system" {
        fn GetLocalTime(lp_system_time: *mut SystemTime);
    }
    let mut st = SystemTime {
        year: 0,
        month: 0,
        day_of_week: 0,
        day: 0,
        hour: 0,
        minute: 0,
        second: 0,
        milliseconds: 0,
    };
    unsafe { GetLocalTime(&mut st) };
    format!("{:02}:{:02}:{:02}.{:03}", st.hour, st.minute, st.second, st.milliseconds)
}

#[derive(Clone, Debug)]
pub struct EngineTickResult {
    pub surface: Option<WindowsSharedSurface>,
    pub ui_dirty: bool,
    pub fps_updated: bool,
    pub selected_entity: Option<u64>,
    pub logs_changed: bool,
    pub gizmo_changed: bool,
}

#[derive(Clone, Debug)]
pub struct AssetRegistryEntry {
    pub handle: u64,
    pub path: String,
    pub norm_path: String,
    pub asset_type: String,
    pub loaded: bool,
}

#[derive(Default)]
struct AssetRegistryCache {
    valid: bool,
    last_asset_count: u32,
    entries: Vec<AssetRegistryEntry>,
    by_handle: HashMap<u64, usize>,
    by_norm_path: HashMap<String, usize>,
    raw_json_items: Vec<serde_json::Value>,
}

impl AssetRegistryCache {
    fn populate_from_json_items(&mut self, items: Vec<serde_json::Value>, asset_count: u32) {
        self.entries.clear();
        self.by_handle.clear();
        self.by_norm_path.clear();
        self.entries.reserve(items.len());
        self.by_handle.reserve(items.len());
        self.by_norm_path.reserve(items.len());

        for item in &items {
            let Some(handle) = item.get("handle").and_then(|v| v.as_u64()) else {
                continue;
            };
            let path = item
                .get("path")
                .and_then(|v| v.as_str())
                .unwrap_or("")
                .to_string();
            let norm_path = path.replace('\\', "/").to_ascii_lowercase();
            let asset_type = item
                .get("type")
                .and_then(|v| v.as_str())
                .unwrap_or("")
                .to_string();
            let loaded = item.get("loaded").and_then(|v| v.as_bool()).unwrap_or(false);

            let idx = self.entries.len();
            self.by_handle.insert(handle, idx);
            if !norm_path.is_empty() {
                self.by_norm_path.insert(norm_path.clone(), idx);
            }
            self.entries.push(AssetRegistryEntry {
                handle,
                path,
                norm_path,
                asset_type,
                loaded,
            });
        }

        self.raw_json_items = items;
        self.last_asset_count = asset_count;
        self.valid = true;
    }

    fn info_by_handle(&self, handle: u64) -> Option<(String, String)> {
        let &idx = self.by_handle.get(&handle)?;
        let entry = self.entries.get(idx)?;
        Some((entry.path.clone(), entry.asset_type.clone()))
    }

    fn handle_by_norm_paths(
        &self,
        norm_input: &str,
        rel_from_asset: Option<&str>,
        rel_from_proj: Option<&str>,
    ) -> Option<(u64, String)> {
        for cand in [Some(norm_input), rel_from_asset, rel_from_proj]
            .into_iter()
            .flatten()
        {
            if !cand.is_empty() {
                if let Some(&idx) = self.by_norm_path.get(cand) {
                    let entry = &self.entries[idx];
                    return Some((entry.handle, entry.asset_type.clone()));
                }
            }
        }
        for entry in &self.entries {
            if !entry.norm_path.is_empty() && norm_input.ends_with(&format!("/{}", entry.norm_path))
            {
                return Some((entry.handle, entry.asset_type.clone()));
            }
        }
        None
    }
}

pub struct EngineBridge {
    initialized: bool,
    rx: Receiver<EngineCallbackEvent>,
    pub logs: VecDeque<LogEntry>,
    pub logs_revision: u64,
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
    asset_registry_cache: RefCell<AssetRegistryCache>,
    thumb_scratch: RefCell<Vec<u8>>,
    component_cache_epoch: Cell<u64>,
    hierarchy_dirty: Cell<bool>,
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
                Ignite_Camera_SetNavigationMode(1); // Fly is the default (Alt + drag orbits selection)
            }
        }

        Self {
            initialized,
            rx,
            logs: VecDeque::with_capacity(512),
            logs_revision: 0,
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
            asset_registry_cache: RefCell::new(AssetRegistryCache::default()),
            thumb_scratch: RefCell::new(Vec::new()),
            component_cache_epoch: Cell::new(0),
            hierarchy_dirty: Cell::new(false),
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

    pub fn tick(&mut self, dt: f32) -> EngineTickResult {
        if !self.initialized {
            return EngineTickResult {
                surface: None,
                ui_dirty: false,
                fps_updated: false,
                selected_entity: None,
                logs_changed: false,
                gizmo_changed: false,
            };
        }

        let clamped_dt = dt.clamp(0.0001, 0.1);
        unsafe { Ignite_Tick(clamped_dt) };

        self.frame_count += 1;
        self.fps_accum += clamped_dt;
        let mut ui_dirty = false;
        let mut fps_updated = false;
        let mut picked_entity = None;
        let mut logs_changed = false;
        let mut gizmo_changed = false;
        if self.fps_accum >= 0.5 {
            self.fps = self.frame_count as f32 / self.fps_accum;
            self.frame_count = 0;
            self.fps_accum = 0.0;
            fps_updated = true;
        }

        while let Ok(ev) = self.rx.try_recv() {
            match ev {
                EngineCallbackEvent::Log { level, message } => {
                    if self.logs.len() >= 1000 {
                        self.logs.pop_front();
                    }
                    self.logs.push_back(LogEntry {
                        time: format_local_hhmmss(),
                        level,
                        message,
                    });
                    self.logs_revision = self.logs_revision.wrapping_add(1);
                    logs_changed = true;
                }
                EngineCallbackEvent::EntitySelected { uuid, .. } => {
                    self.selected_entity = if uuid == 0 { None } else { Some(uuid) };
                    picked_entity = Some(uuid);
                    ui_dirty = true;
                }
                EngineCallbackEvent::GizmoOperationChanged(op) => {
                    self.gizmo_op = op;
                    gizmo_changed = true;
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

        EngineTickResult {
            surface,
            ui_dirty,
            fps_updated,
            selected_entity: picked_entity,
            logs_changed,
            gizmo_changed,
        }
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
        self.invalidate_asset_registry_cache();
        self.initialized && unsafe { Ignite_Project_New(c_name.as_ptr(), c_dir.as_ptr()) }
    }

    pub fn project_open(&mut self, filepath: &str) -> bool {
        let Ok(c_path) = CString::new(filepath) else {
            return false;
        };
        self.selected_entity = None;
        self.invalidate_asset_registry_cache();
        self.initialized && unsafe { Ignite_Project_Open(c_path.as_ptr()) }
    }

    pub fn project_save(&self) -> bool {
        self.initialized && unsafe { Ignite_Project_Save() }
    }

    pub fn project_close(&mut self) {
        if self.initialized {
            self.selected_entity = None;
            self.invalidate_asset_registry_cache();
            unsafe { Ignite_Project_Close() };
        }
    }

    pub fn asset_manager_refresh(&self) {
        if self.initialized {
            unsafe { Ignite_AssetManager_Refresh() };
            self.invalidate_asset_registry_cache();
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
        let ok = self.initialized && unsafe { Ignite_Scene_SaveAs(c_path.as_ptr()) };
        if ok {
            self.invalidate_asset_registry_cache();
        }
        ok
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

    pub fn get_snap_value(&self, op: i32) -> f32 {
        if self.initialized {
            unsafe { Ignite_Viewport_GetSnapValue(op) }
        } else {
            match op {
                1 => 15.0,
                2 => 0.25,
                _ => 0.5,
            }
        }
    }

    pub fn set_snap_value(&self, op: i32, value: f32) {
        if self.initialized {
            unsafe { Ignite_Viewport_SetSnapValue(op, value) };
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
        let ok = self.initialized && unsafe { Ignite_Entity_Rename(uuid, c_name.as_ptr()) };
        if ok {
            self.mark_hierarchy_dirty();
        }
        ok
    }

    pub fn set_entity_active(&self, uuid: u64, active: bool) -> bool {
        let ok = self.initialized && unsafe { Ignite_Entity_SetActive(uuid, active) };
        if ok {
            self.mark_hierarchy_dirty();
        }
        ok
    }

    pub fn add_component(&self, uuid: u64, comp_type: i32) -> bool {
        let ok = self.initialized && unsafe { Ignite_Entity_AddComponent(uuid, comp_type) };
        if ok {
            self.bump_component_cache_epoch();
            self.mark_hierarchy_dirty();
        }
        ok
    }

    pub fn remove_component(&self, uuid: u64, comp_type: i32) -> bool {
        let ok = self.initialized && unsafe { Ignite_Entity_RemoveComponent(uuid, comp_type) };
        if ok {
            self.bump_component_cache_epoch();
            self.mark_hierarchy_dirty();
        }
        ok
    }

    pub fn set_entity_transform(
        &self,
        uuid: u64,
        pos: [f32; 3],
        rot: [f32; 3],
        scale: [f32; 3],
    ) -> bool {
        let ok = self.initialized
            && unsafe {
                Ignite_Entity_SetTransform(
                    uuid, pos[0], pos[1], pos[2], rot[0], rot[1], rot[2], scale[0], scale[1],
                    scale[2],
                )
            };
        if ok {
            self.mark_hierarchy_dirty();
        }
        ok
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
        let ok = self.initialized
            && unsafe {
                Ignite_Entity_SetCamera(uuid, is_perspective, fov, near, far, ortho_size)
            };
        if ok {
            self.mark_hierarchy_dirty();
        }
        ok
    }

    pub fn set_directional_light(
        &self,
        uuid: u64,
        color: [f32; 4],
        intensity: f32,
        shadow_distance: f32,
        cast_shadows: bool,
    ) -> bool {
        let ok = self.initialized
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
            };
        if ok {
            self.mark_hierarchy_dirty();
        }
        ok
    }

    pub fn set_point_light(
        &self,
        uuid: u64,
        color: [f32; 4],
        intensity: f32,
        range: f32,
        enabled: bool,
    ) -> bool {
        let ok = self.initialized
            && unsafe {
                Ignite_Entity_SetPointLight(
                    uuid, color[0], color[1], color[2], color[3], intensity, range, enabled,
                )
            };
        if ok {
            self.mark_hierarchy_dirty();
        }
        ok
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
        let ok = self.initialized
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
            };
        if ok {
            self.mark_hierarchy_dirty();
        }
        ok
    }

    pub fn set_point_light_2d(
        &self,
        uuid: u64,
        color: [f32; 4],
        radius: f32,
        intensity: f32,
        enabled: bool,
    ) -> bool {
        let ok = self.initialized
            && unsafe {
                Ignite_Entity_SetPointLight2D(
                    uuid, color[0], color[1], color[2], color[3], radius, intensity, enabled,
                )
            };
        if ok {
            self.mark_hierarchy_dirty();
        }
        ok
    }

    pub fn set_sprite_2d(
        &self,
        uuid: u64,
        color: [f32; 4],
        tiling: [f32; 2],
        flip_x: bool,
        flip_y: bool,
    ) -> bool {
        let ok = self.initialized
            && unsafe {
                Ignite_Entity_SetSprite2D(
                    uuid, color[0], color[1], color[2], color[3], tiling[0], tiling[1], flip_x,
                    flip_y,
                )
            };
        if ok {
            self.mark_hierarchy_dirty();
        }
        ok
    }

    pub fn set_circle_2d(
        &self,
        uuid: u64,
        color: [f32; 4],
        thickness: f32,
        fade: f32,
    ) -> bool {
        let ok = self.initialized
            && unsafe {
                Ignite_Entity_SetCircle2D(
                    uuid, color[0], color[1], color[2], color[3], thickness, fade,
                )
            };
        if ok {
            self.mark_hierarchy_dirty();
        }
        ok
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
        let ok = self.initialized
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
            };
        if ok {
            self.mark_hierarchy_dirty();
        }
        ok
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
        let ok = self.initialized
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
            };
        if ok {
            self.mark_hierarchy_dirty();
        }
        ok
    }

    pub fn set_box_collider(&self, uuid: u64, center: [f32; 3], size: [f32; 3]) -> bool {
        let ok = self.initialized
            && unsafe {
                Ignite_Entity_SetBoxCollider(
                    uuid, center[0], center[1], center[2], size[0], size[1], size[2],
                )
            };
        if ok {
            self.mark_hierarchy_dirty();
        }
        ok
    }

    pub fn set_sphere_collider(&self, uuid: u64, center: [f32; 3], radius: f32) -> bool {
        let ok = self.initialized
            && unsafe {
                Ignite_Entity_SetSphereCollider(uuid, center[0], center[1], center[2], radius)
            };
        if ok {
            self.mark_hierarchy_dirty();
        }
        ok
    }

    pub fn set_capsule_collider(
        &self,
        uuid: u64,
        center: [f32; 3],
        radius: f32,
        height: f32,
    ) -> bool {
        let ok = self.initialized
            && unsafe {
                Ignite_Entity_SetCapsuleCollider(
                    uuid, center[0], center[1], center[2], radius, height,
                )
            };
        if ok {
            self.mark_hierarchy_dirty();
        }
        ok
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
        let ok = self.initialized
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
            };
        if ok {
            self.mark_hierarchy_dirty();
        }
        ok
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
        let ok = self.initialized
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
            };
        if ok {
            self.mark_hierarchy_dirty();
        }
        ok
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
        let ok = self.initialized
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
            };
        if ok {
            self.mark_hierarchy_dirty();
        }
        ok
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
        let ok = self.initialized
            && unsafe {
                Ignite_Entity_SetAudioSource(uuid, volume, pitch, pan, play_on_start, loop_audio)
            };
        if ok {
            self.mark_hierarchy_dirty();
        }
        ok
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
        let ok = self.initialized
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
            };
        if ok {
            self.mark_hierarchy_dirty();
        }
        ok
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
        let ok = unsafe { Ignite_Entity_Reparent(uuid, new_parent_uuid) };
        if ok {
            self.mark_hierarchy_dirty();
        }
        ok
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
        if !self.set_camera_settings_json(&serde_json::json!({ "reset": true })) {
            return false;
        }

        let Some(mut st) = self.camera_state() else {
            return false;
        };
        st.focusTarget = [0.0, 0.0, 0.0];
        st.distance = 8.0;
        st.farPlane = 1000.0;

        self.set_camera_state(&st)
    }

    pub fn reset_mouse_tracking(&self) {
        if self.initialized {
            unsafe { Ignite_Input_ResetMouseTracking() };
        }
    }

    // ======================================
    // Hierarchy, Prefab, Camera & Game Viewport
    // ======================================
    pub fn create_folder(&mut self, parent_uuid: u64, name: &str) -> Option<u64> {
        let c_name = CString::new(name).ok()?;
        let id = unsafe { Ignite_Scene_CreateFolder(parent_uuid, c_name.as_ptr()) };
        if id != 0 {
            self.select_entity(Some(id));
            Some(id)
        } else {
            None
        }
    }

    pub fn create_entity_preset(&mut self, preset: &str, parent_uuid: u64) -> Option<u64> {
        let c_preset = CString::new(preset).ok()?;
        let id = unsafe { Ignite_Scene_CreateEntityPreset(c_preset.as_ptr(), parent_uuid) };
        if id != 0 {
            self.select_entity(Some(id));
            Some(id)
        } else {
            None
        }
    }

    pub fn reorder_relative_to(&self, entity_uuid: u64, target_uuid: u64, drop_pos: i32) -> bool {
        self.initialized && unsafe { Ignite_Scene_ReorderRelativeTo(entity_uuid, target_uuid, drop_pos) }
    }

    pub fn reorder_batch_relative_to(
        &self,
        uuids: &[u64],
        target_uuid: u64,
        drop_pos: i32,
    ) -> bool {
        self.initialized
            && !uuids.is_empty()
            && unsafe {
                Ignite_Scene_ReorderBatchRelativeTo(
                    uuids.as_ptr(),
                    uuids.len() as u32,
                    target_uuid,
                    drop_pos,
                )
            }
    }

    pub fn move_entities_to_root(&self, uuids: &[u64]) -> bool {
        self.initialized
            && !uuids.is_empty()
            && unsafe { Ignite_Scene_MoveToRoot(uuids.as_ptr(), uuids.len() as u32) }
    }

    pub fn group_in_folder(&mut self, uuids: &[u64]) -> Option<u64> {
        if !self.initialized || uuids.is_empty() {
            return None;
        }
        let id = unsafe { Ignite_Scene_GroupInFolder(uuids.as_ptr(), uuids.len() as u32) };
        if id != 0 {
            self.select_entity(Some(id));
            Some(id)
        } else {
            None
        }
    }

    pub fn ungroup_folder(&mut self, folder_uuid: u64) -> bool {
        let ok = self.initialized && unsafe { Ignite_Scene_UngroupFolder(folder_uuid) };
        if ok && self.selected_entity == Some(folder_uuid) {
            self.selected_entity = None;
        }
        ok
    }

    pub fn extract_mesh_parts(&self, entity_uuid: u64) -> bool {
        self.initialized && unsafe { Ignite_Scene_ExtractMeshParts(entity_uuid) }
    }

    pub fn instantiate_prefab(&mut self, asset_path: &str, parent_uuid: u64) -> Option<u64> {
        let c_path = CString::new(asset_path).ok()?;
        let id = unsafe { Ignite_Prefab_Instantiate(c_path.as_ptr(), parent_uuid) };
        if id != 0 {
            self.select_entity(Some(id));
            Some(id)
        } else {
            None
        }
    }

    pub fn create_prefab_from_entity(&self, entity_uuid: u64, dest_dir: &str) -> Option<String> {
        let c_dir = CString::new(dest_dir).ok()?;
        let res = cstr_to_string(unsafe { Ignite_Prefab_CreateFromEntity(entity_uuid, c_dir.as_ptr()) });
        if res.is_some() {
            self.invalidate_asset_registry_cache();
        }
        res
    }

    pub fn apply_prefab(&self, entity_uuid: u64) -> bool {
        self.initialized && unsafe { Ignite_Prefab_Apply(entity_uuid) }
    }

    pub fn revert_prefab(&self, entity_uuid: u64) -> bool {
        self.initialized && unsafe { Ignite_Prefab_Revert(entity_uuid) }
    }

    pub fn unpack_prefab(&self, entity_uuid: u64) -> bool {
        self.initialized && unsafe { Ignite_Prefab_Unpack(entity_uuid) }
    }

    pub fn focus_selected_entity(&self) -> bool {
        self.initialized && unsafe { Ignite_Camera_FocusSelected() }
    }

    pub fn set_camera_view_preset(&self, preset: i32) {
        if self.initialized {
            unsafe { Ignite_Camera_SetViewPreset(preset) };
        }
    }

    pub fn camera_settings_json(&self) -> serde_json::Value {
        cstr_to_string(unsafe { Ignite_Camera_GetSettingsJson() })
            .and_then(|s| serde_json::from_str(&s).ok())
            .unwrap_or_else(|| serde_json::json!({}))
    }

    pub fn set_camera_settings_json(&self, v: &serde_json::Value) -> bool {
        let Ok(c_str) = CString::new(v.to_string()) else { return false };
        self.initialized && unsafe { Ignite_Camera_SetSettingsJson(c_str.as_ptr()) }
    }

    pub fn drop_asset_in_viewport(&mut self, asset_path: &str, x: f32, y: f32) -> Option<u64> {
        let c_path = CString::new(asset_path).ok()?;
        let id = unsafe { Ignite_Viewport_DropAsset(c_path.as_ptr(), x, y) };
        if id != 0 {
            self.select_entity(Some(id));
            Some(id)
        } else {
            None
        }
    }

    pub fn has_primary_camera(&self) -> bool {
        self.initialized && unsafe { Ignite_GameViewport_HasPrimaryCamera() }
    }

    pub fn set_use_primary_camera(&self, enabled: bool) {
        if self.initialized {
            unsafe { Ignite_GameViewport_SetUsePrimaryCamera(enabled) };
        }
    }

    pub fn get_use_primary_camera(&self) -> bool {
        self.initialized && unsafe { Ignite_GameViewport_GetUsePrimaryCamera() }
    }

    pub fn primary_camera_info_json(&self) -> serde_json::Value {
        cstr_to_string(unsafe { Ignite_GameViewport_GetPrimaryCameraInfoJson() })
            .and_then(|s| serde_json::from_str(&s).ok())
            .unwrap_or_else(|| serde_json::json!({}))
    }

    pub fn game_viewport_set_active(&self, active: bool) {
        if self.initialized {
            unsafe { Ignite_GameViewport_SetActive(active) };
        }
    }

    pub fn game_viewport_resize(&self, width: u32, height: u32) {
        if self.initialized {
            unsafe { Ignite_GameViewport_Resize(width.max(32), height.max(32)) };
        }
    }

    pub fn game_viewport_shared_surface(&self) -> Option<WindowsSharedSurface> {
        if !self.initialized {
            return None;
        }
        let mut info = IgniteSharedSurfaceInfo::default();
        if unsafe { Ignite_GameViewport_GetSharedSurfaceInfo(&mut info) }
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
        }
    }

    // ======================================
    // M4 Render Settings, Scalability, Shaders & GI
    // ======================================
    pub fn render_settings_json(&self) -> serde_json::Value {
        cstr_to_string(unsafe { Ignite_SceneRenderer_GetSettingsJson() })
            .and_then(|s| serde_json::from_str(&s).ok())
            .unwrap_or_else(|| serde_json::json!({}))
    }

    pub fn set_render_settings_json(&self, v: &serde_json::Value) -> bool {
        let Ok(c_str) = CString::new(v.to_string()) else { return false };
        self.initialized && unsafe { Ignite_SceneRenderer_SetSettingsJson(c_str.as_ptr()) }
    }

    pub fn apply_scalability_preset(&self, level: i32) -> bool {
        self.initialized && unsafe { Ignite_SceneRenderer_ApplyScalabilityPreset(level) }
    }

    pub fn renderer_stats_json(&self) -> serde_json::Value {
        cstr_to_string(unsafe { Ignite_SceneRenderer_GetStatsJson() })
            .and_then(|s| serde_json::from_str(&s).ok())
            .unwrap_or_else(|| serde_json::json!({}))
    }

    pub fn shader_list_json(&self) -> Vec<serde_json::Value> {
        cstr_to_string(unsafe { Ignite_Shader_ListJson() })
            .and_then(|s| serde_json::from_str(&s).ok())
            .unwrap_or_default()
    }

    pub fn recompile_shader(&self, name_or_path: &str) -> bool {
        let Ok(c_str) = CString::new(name_or_path) else { return false };
        self.initialized && unsafe { Ignite_Shader_Recompile(c_str.as_ptr()) }
    }

    pub fn recompile_all_shaders(&self) -> i32 {
        if self.initialized { unsafe { Ignite_Shader_RecompileAll() } } else { 0 }
    }

    pub fn start_gi_bake(&self) -> bool {
        self.initialized && unsafe { Ignite_GI_StartBake() }
    }

    pub fn bake_reflection_probes(&self) -> bool {
        self.initialized && unsafe { Ignite_GI_BakeReflectionProbes() }
    }

    pub fn clear_gi_baked_data(&self) -> bool {
        self.initialized && unsafe { Ignite_GI_ClearBakedData() }
    }

    pub fn cancel_gi_bake(&self) {
        if self.initialized {
            unsafe { Ignite_GI_CancelBake() };
        }
    }

    pub fn gi_status_json(&self) -> serde_json::Value {
        cstr_to_string(unsafe { Ignite_GI_GetStatusJson() })
            .and_then(|s| serde_json::from_str(&s).ok())
            .unwrap_or_else(|| serde_json::json!({}))
    }

    pub fn last_fps(&self) -> f32 {
        if self.initialized { unsafe { Ignite_Engine_GetLastFPS() } } else { 0.0 }
    }

    // ======================================
    // M5 Project Settings, Asset Registry, Network & Undo History
    // ======================================
    pub fn project_settings_json(&self) -> serde_json::Value {
        cstr_to_string(unsafe { Ignite_Project_GetSettingsJson() })
            .and_then(|s| serde_json::from_str(&s).ok())
            .unwrap_or_else(|| serde_json::json!({}))
    }

    pub fn set_project_settings_json(&self, v: &serde_json::Value) -> bool {
        let Ok(c_str) = CString::new(v.to_string()) else { return false };
        self.initialized && unsafe { Ignite_Project_SetSettingsJson(c_str.as_ptr()) }
    }

    pub fn set_default_scene(&self, handle: u64) -> bool {
        self.initialized && unsafe { Ignite_Project_SetDefaultScene(handle) }
    }

    pub fn invalidate_asset_registry_cache(&self) {
        self.asset_registry_cache.borrow_mut().valid = false;
    }

    pub fn sync_asset_registry_if_count_changed(&self) -> bool {
        if !self.initialized {
            return false;
        }
        let count = unsafe { Ignite_AssetManager_GetAssetCount() };
        let mut cache = self.asset_registry_cache.borrow_mut();
        if !cache.valid || cache.last_asset_count != count {
            cache.valid = false;
            true
        } else {
            false
        }
    }

    fn ensure_asset_registry_cache(&self) {
        if self.asset_registry_cache.borrow().valid {
            return;
        }
        let items: Vec<serde_json::Value> = if self.initialized {
            cstr_to_string(unsafe { Ignite_AssetRegistry_ListJson() })
                .and_then(|s| serde_json::from_str(&s).ok())
                .unwrap_or_default()
        } else {
            Vec::new()
        };
        let count = if self.initialized {
            unsafe { Ignite_AssetManager_GetAssetCount() }
        } else {
            0
        };
        self.asset_registry_cache
            .borrow_mut()
            .populate_from_json_items(items, count);
    }

    pub fn asset_registry_entries(&self) -> Vec<AssetRegistryEntry> {
        self.ensure_asset_registry_cache();
        self.asset_registry_cache.borrow().entries.clone()
    }

    pub fn asset_registry_list_json(&self) -> Vec<serde_json::Value> {
        self.ensure_asset_registry_cache();
        self.asset_registry_cache.borrow().raw_json_items.clone()
    }

    /// Returns `(relative_path, asset_type)` for a known AssetHandle in the AssetRegistry.
    pub fn asset_info_by_handle(&self, handle: u64) -> Option<(String, String)> {
        if handle == 0 {
            return None;
        }
        self.ensure_asset_registry_cache();
        self.asset_registry_cache.borrow().info_by_handle(handle)
    }

    pub fn asset_display_name(&self, handle: u64) -> String {
        if handle == 0 {
            return "None".to_string();
        }
        if let Some((path, _)) = self.asset_info_by_handle(handle) {
            if let Some(fname) = std::path::Path::new(&path)
                .file_name()
                .and_then(|s| s.to_str())
            {
                return fname.to_string();
            }
            if !path.is_empty() {
                return path;
            }
        }
        format!("{handle:#x}")
    }

    /// Resolves a disk path (e.g. from Content Browser drag) to `(handle, asset_type)`.
    pub fn asset_handle_by_path(&self, disk_path: &str) -> Option<(u64, String)> {
        let norm_input = disk_path.replace('\\', "/").to_ascii_lowercase();
        let asset_root = self
            .project_asset_directory()
            .or_else(|| self.project_directory().map(|p| format!("{p}/Assets")))
            .map(|r| r.replace('\\', "/").trim_end_matches('/').to_ascii_lowercase());
        let proj_root = self
            .project_directory()
            .map(|r| r.replace('\\', "/").trim_end_matches('/').to_ascii_lowercase());

        let rel_from_asset = asset_root
            .as_deref()
            .and_then(|r| norm_input.strip_prefix(&format!("{r}/")));
        let rel_from_proj = proj_root
            .as_deref()
            .and_then(|r| norm_input.strip_prefix(&format!("{r}/")));

        self.ensure_asset_registry_cache();
        self.asset_registry_cache.borrow().handle_by_norm_paths(
            &norm_input,
            rel_from_asset,
            rel_from_proj,
        )
    }

    /// Resolves an AssetHandle to an absolute path inside the active project for Content Browser reveal.
    pub fn project_asset_abs_path(&self, handle: u64) -> Option<std::path::PathBuf> {
        let (rel_raw, _) = self.asset_info_by_handle(handle)?;
        let sep = std::path::MAIN_SEPARATOR_STR;
        let rel = rel_raw.replace(['/', '\\'], sep);
        let p = std::path::PathBuf::from(&rel);
        if p.is_absolute() && p.exists() {
            return Some(p);
        }
        if let Some(adir) = self.project_asset_directory() {
            let cand = std::path::Path::new(&adir).join(&rel);
            if cand.exists() {
                return Some(cand);
            }
        }
        if let Some(pdir) = self.project_directory() {
            let cand = std::path::Path::new(&pdir).join(&rel);
            if cand.exists() {
                return Some(cand);
            }
            let cand_assets = std::path::Path::new(&pdir).join("Assets").join(&rel);
            if cand_assets.exists() {
                return Some(cand_assets);
            }
        }
        None
    }

    pub fn network_stats_json(&self) -> serde_json::Value {
        cstr_to_string(unsafe { Ignite_Network_GetStatsJson() })
            .and_then(|s| serde_json::from_str(&s).ok())
            .unwrap_or_else(|| serde_json::json!({}))
    }

    pub fn network_chat_json(&self) -> Vec<serde_json::Value> {
        cstr_to_string(unsafe { Ignite_Network_GetChatJson() })
            .and_then(|s| serde_json::from_str(&s).ok())
            .unwrap_or_default()
    }

    pub fn network_connect(&self, host: &str, port: u16) -> bool {
        let Ok(c_host) = CString::new(host) else { return false };
        self.initialized && unsafe { Ignite_Network_Connect(c_host.as_ptr(), port) }
    }

    pub fn network_disconnect(&self) {
        if self.initialized {
            unsafe { Ignite_Network_Disconnect() };
        }
    }

    pub fn network_start_server(&self, port: u16) -> bool {
        self.initialized && unsafe { Ignite_Network_StartServer(port) }
    }

    pub fn network_stop_server(&self) {
        if self.initialized {
            unsafe { Ignite_Network_StopServer() };
        }
    }

    pub fn network_send_chat(&self, msg: &str) -> bool {
        let Ok(c_msg) = CString::new(msg) else { return false };
        self.initialized && unsafe { Ignite_Network_SendChat(c_msg.as_ptr()) }
    }

    pub fn network_set_simulation(&self, latency_ms: f32, loss_pct: f32, jitter_ms: f32) -> bool {
        self.initialized && unsafe { Ignite_Network_SetSimulation(latency_ms, loss_pct, jitter_ms) }
    }

    pub fn undo_history_json(&self) -> serde_json::Value {
        cstr_to_string(unsafe { Ignite_Editor_GetUndoHistoryJson() })
            .and_then(|s| serde_json::from_str(&s).ok())
            .unwrap_or_else(|| serde_json::json!({}))
    }

    // ======================================
    // M6 Thumbnails, Asset CRUD & Importer
    // ======================================
    pub fn get_thumbnail_rgba(&self, handle: u64) -> Result<Option<(u32, u32, Vec<u8>)>, ()> {
        if !self.initialized || handle == 0 {
            return Err(());
        }
        let mut buf = self.thumb_scratch.borrow_mut();
        const BUF_LEN: usize = 256 * 256 * 4;
        if buf.len() < BUF_LEN {
            buf.resize(BUF_LEN, 0);
        }
        let mut w: c_int = 0;
        let mut h: c_int = 0;
        let rc = unsafe {
            Ignite_Asset_GetThumbnailRGBA(
                handle,
                buf.as_mut_ptr(),
                buf.len() as c_int,
                &mut w,
                &mut h,
            )
        };
        if rc == 1 && w > 0 && h > 0 {
            let len = (w as usize) * (h as usize) * 4;
            if len <= buf.len() {
                return Ok(Some((w as u32, h as u32, buf[..len].to_vec())));
            }
            return Ok(None);
        }
        if rc == 0 {
            return Ok(None);
        }
        Err(())
    }

    pub fn create_asset(&self, asset_type: &str, dest_dir: &str, name: &str) -> Option<u64> {
        let c_type = CString::new(asset_type).ok()?;
        let c_dir = CString::new(dest_dir).ok()?;
        let c_name = CString::new(name).ok()?;
        let h = unsafe { Ignite_Asset_Create(c_type.as_ptr(), c_dir.as_ptr(), c_name.as_ptr()) };
        if h != 0 {
            self.invalidate_asset_registry_cache();
            Some(h)
        } else {
            None
        }
    }

    pub fn duplicate_asset(&self, handle: u64) -> Option<u64> {
        let h = unsafe { Ignite_Asset_Duplicate(handle) };
        if h != 0 {
            self.invalidate_asset_registry_cache();
            Some(h)
        } else {
            None
        }
    }

    pub fn delete_asset(&self, handle: u64) -> bool {
        let ok = self.initialized && unsafe { Ignite_Asset_Delete(handle) };
        if ok {
            self.invalidate_asset_registry_cache();
        }
        ok
    }

    pub fn rename_asset(&self, handle: u64, new_name: &str) -> bool {
        let Ok(c_name) = CString::new(new_name) else { return false };
        let ok = self.initialized && unsafe { Ignite_Asset_Rename(handle, c_name.as_ptr()) };
        if ok {
            self.invalidate_asset_registry_cache();
        }
        ok
    }

    pub fn move_asset(&self, handle: u64, dest_dir: &str) -> bool {
        let Ok(c_dir) = CString::new(dest_dir) else { return false };
        let ok = self.initialized && unsafe { Ignite_Asset_Move(handle, c_dir.as_ptr()) };
        if ok {
            self.invalidate_asset_registry_cache();
        }
        ok
    }

    pub fn reimport_asset(&self, handle: u64) -> bool {
        let ok = self.initialized && unsafe { Ignite_Asset_Reimport(handle) };
        if ok {
            self.invalidate_asset_registry_cache();
        }
        ok
    }

    pub fn create_asset_folder(&self, parent_dir: &str, name: &str) -> bool {
        let Ok(c_parent) = CString::new(parent_dir) else { return false };
        let Ok(c_name) = CString::new(name) else { return false };
        let ok = self.initialized && unsafe { Ignite_Asset_CreateFolder(c_parent.as_ptr(), c_name.as_ptr()) };
        if ok {
            self.invalidate_asset_registry_cache();
        }
        ok
    }

    pub fn delete_asset_folder(&self, folder_path: &str) -> bool {
        let Ok(c_path) = CString::new(folder_path) else { return false };
        let ok = self.initialized && unsafe { Ignite_Asset_DeleteFolder(c_path.as_ptr()) };
        if ok {
            self.invalidate_asset_registry_cache();
        }
        ok
    }

    pub fn inspect_mesh_file(&self, filepath: &str) -> serde_json::Value {
        let Ok(c_path) = CString::new(filepath) else { return serde_json::json!({}); };
        cstr_to_string(unsafe { Ignite_Importer_InspectFile(c_path.as_ptr()) })
            .and_then(|s| serde_json::from_str(&s).ok())
            .unwrap_or_else(|| serde_json::json!({}))
    }

    pub fn import_mesh_file(&self, source_path: &str, dest_dir: &str, options: &serde_json::Value) -> bool {
        let Ok(c_src) = CString::new(source_path) else { return false };
        let Ok(c_dst) = CString::new(dest_dir) else { return false };
        let Ok(c_opts) = CString::new(options.to_string()) else { return false };
        let ok = self.initialized && unsafe { Ignite_Importer_ImportMesh(c_src.as_ptr(), c_dst.as_ptr(), c_opts.as_ptr()) };
        if ok {
            self.invalidate_asset_registry_cache();
        }
        ok
    }

    // ======================================
    // M7 Generic Component Inspector
    // ======================================
    pub fn component_cache_epoch(&self) -> u64 {
        self.component_cache_epoch.get()
    }

    pub fn mark_hierarchy_dirty(&self) {
        self.hierarchy_dirty.set(true);
    }

    pub fn take_hierarchy_dirty(&self) -> bool {
        self.hierarchy_dirty.replace(false)
    }

    fn bump_component_cache_epoch(&self) {
        self.component_cache_epoch
            .set(self.component_cache_epoch.get().wrapping_add(1));
    }

    pub fn has_component(&self, uuid: u64, comp_type: i32) -> bool {
        self.initialized && unsafe { Ignite_Entity_HasComponent(uuid, comp_type) }
    }

    pub fn component_get_json(&self, uuid: u64, comp_type: i32) -> serde_json::Value {
        cstr_to_string(unsafe { Ignite_Component_GetJson(uuid, comp_type) })
            .and_then(|s| serde_json::from_str(&s).ok())
            .unwrap_or_else(|| serde_json::json!({}))
    }

    pub fn component_set_json(&self, uuid: u64, comp_type: i32, value: &serde_json::Value) -> bool {
        let Ok(c_json) = CString::new(value.to_string()) else { return false };
        let ok = self.initialized && unsafe { Ignite_Component_SetJson(uuid, comp_type, c_json.as_ptr()) };
        if ok {
            self.bump_component_cache_epoch();
            self.mark_hierarchy_dirty();
        }
        ok
    }

    pub fn component_action(&self, uuid: u64, comp_type: i32, action: &str, arg: &serde_json::Value) -> bool {
        let Ok(c_act) = CString::new(action) else { return false };
        let Ok(c_arg) = CString::new(arg.to_string()) else { return false };
        let ok = self.initialized && unsafe { Ignite_Component_Action(uuid, comp_type, c_act.as_ptr(), c_arg.as_ptr()) };
        if ok {
            self.bump_component_cache_epoch();
        }
        ok
    }

    // ======================================
    // M8/M9 Hosted Asset Editors
    // ======================================
    pub fn asset_editor_open(&self, handle: u64) -> bool {
        self.initialized && unsafe { Ignite_AssetEditor_Open(handle) }
    }

    pub fn asset_editor_close(&self, handle: u64, save: bool) -> bool {
        self.initialized && unsafe { Ignite_AssetEditor_Close(handle, save) }
    }

    pub fn asset_editor_save(&self, handle: u64) -> bool {
        self.initialized && unsafe { Ignite_AssetEditor_Save(handle) }
    }

    pub fn asset_editor_state_json(&self, handle: u64) -> serde_json::Value {
        cstr_to_string(unsafe { Ignite_AssetEditor_GetStateJson(handle) })
            .and_then(|s| serde_json::from_str(&s).ok())
            .unwrap_or_else(|| serde_json::json!({}))
    }

    pub fn asset_editor_set_state_json(&self, handle: u64, value: &serde_json::Value) -> bool {
        let Ok(c_json) = CString::new(value.to_string()) else { return false };
        self.initialized && unsafe { Ignite_AssetEditor_SetStateJson(handle, c_json.as_ptr()) }
    }

    pub fn asset_editor_action(&self, handle: u64, action: &str, payload: &serde_json::Value) -> bool {
        let Ok(c_act) = CString::new(action) else { return false };
        let Ok(c_pay) = CString::new(payload.to_string()) else { return false };
        self.initialized && unsafe { Ignite_AssetEditor_Action(handle, c_act.as_ptr(), c_pay.as_ptr()) }
    }

    pub fn asset_editor_undo(&self, handle: u64) -> bool {
        self.initialized && unsafe { Ignite_AssetEditor_Undo(handle) }
    }

    pub fn asset_editor_redo(&self, handle: u64) -> bool {
        self.initialized && unsafe { Ignite_AssetEditor_Redo(handle) }
    }

    pub fn asset_editor_undo_info_json(&self, handle: u64) -> serde_json::Value {
        cstr_to_string(unsafe { Ignite_AssetEditor_GetUndoInfoJson(handle) })
            .and_then(|s| serde_json::from_str(&s).ok())
            .unwrap_or_else(|| serde_json::json!({}))
    }

    pub fn asset_editor_resize_preview(&self, handle: u64, width: u32, height: u32) {
        if self.initialized {
            unsafe { Ignite_AssetEditor_ResizePreview(handle, width.max(64), height.max(64)) };
        }
    }

    pub fn asset_editor_preview_surface(&self, handle: u64) -> Option<WindowsSharedSurface> {
        if !self.initialized {
            return None;
        }
        let mut info = IgniteSharedSurfaceInfo::default();
        if unsafe { Ignite_AssetEditor_GetPreviewSurfaceInfo(handle, &mut info) }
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
        }
    }

    pub fn asset_editor_preview_input(
        &self,
        handle: u64,
        event_type: i32,
        x: f32,
        y: f32,
        dx: f32,
        dy: f32,
        buttons: i32,
    ) {
        if self.initialized {
            unsafe { Ignite_AssetEditor_PreviewInput(handle, event_type, x, y, dx, dy, buttons) };
        }
    }

    pub fn asset_editor_get_texture_rgba(&self, handle: u64) -> Result<Option<(u32, u32, Vec<u8>)>, ()> {
        if !self.initialized || handle == 0 {
            return Err(());
        }
        let mut w: c_int = 0;
        let mut h: c_int = 0;
        let max_side = 512usize;
        let mut buf = vec![0u8; max_side * max_side * 4];
        let rc = unsafe {
            Ignite_AssetEditor_GetTextureRGBA(
                handle,
                buf.as_mut_ptr(),
                buf.len() as c_int,
                &mut w,
                &mut h,
            )
        };
        match rc {
            1 if w > 0 && h > 0 => {
                let len = (w as usize) * (h as usize) * 4;
                if len <= buf.len() {
                    buf.truncate(len);
                    Ok(Some((w as u32, h as u32, buf)))
                } else {
                    Err(())
                }
            }
            0 => Ok(None),
            _ => Err(()),
        }
    }

    pub fn engine_status_json(&self) -> serde_json::Value {
        if !self.initialized {
            return serde_json::json!({ "status": "Idle", "progress": 0.0, "allReady": true, "workerBusy": false });
        }
        cstr_to_string(unsafe { Ignite_Editor_GetEngineStatusJson() })
            .and_then(|s| serde_json::from_str(&s).ok())
            .unwrap_or_else(|| serde_json::json!({ "status": "Ready", "progress": 0.0, "allReady": true, "workerBusy": false }))
    }

    pub fn prefab_enter_isolation(&mut self, handle: u64) -> bool {
        if !self.initialized || handle == 0 {
            return false;
        }
        let ok = unsafe { Ignite_Prefab_EnterIsolation(handle) };
        if ok {
            self.selected_entity = None;
        }
        ok
    }

    pub fn prefab_exit_isolation(&mut self, save: bool) -> bool {
        if !self.initialized {
            return false;
        }
        let ok = unsafe { Ignite_Prefab_ExitIsolation(save) };
        if ok {
            self.selected_entity = None;
        }
        ok
    }

    pub fn prefab_isolation_json(&self) -> serde_json::Value {
        if !self.initialized {
            return serde_json::json!({ "active": false });
        }
        cstr_to_string(unsafe { Ignite_Prefab_GetIsolationJson() })
            .and_then(|s| serde_json::from_str(&s).ok())
            .unwrap_or_else(|| serde_json::json!({ "active": false }))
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

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn asset_registry_cache_resolves_handles_and_paths() {
        let mut cache = AssetRegistryCache::default();
        let items = vec![
            serde_json::json!({
                "handle": 101u64,
                "path": "Materials\\Wood.ixmat",
                "type": "Material",
                "loaded": true,
            }),
            serde_json::json!({
                "handle": 202u64,
                "path": "Scenes/Main.ixscene",
                "type": "Scene",
                "loaded": false,
            }),
        ];
        cache.populate_from_json_items(items, 2);
        assert!(cache.valid);
        assert_eq!(cache.last_asset_count, 2);

        // info_by_handle returns (path, type) in exact order
        assert_eq!(
            cache.info_by_handle(101),
            Some(("Materials\\Wood.ixmat".to_string(), "Material".to_string()))
        );
        assert_eq!(cache.info_by_handle(999), None);

        // handle_by_norm_paths resolves exact, relative, and suffix paths
        assert_eq!(
            cache.handle_by_norm_paths("d:/proj/assets/materials/wood.ixmat", Some("materials/wood.ixmat"), None),
            Some((101, "Material".to_string()))
        );
        assert_eq!(
            cache.handle_by_norm_paths("d:/proj/assets/scenes/main.ixscene", None, None),
            Some((202, "Scene".to_string()))
        );
        assert_eq!(cache.handle_by_norm_paths("missing/file.png", None, None), None);
    }
}
