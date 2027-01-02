#![allow(dead_code)]

//! Safe Rust-side bridge to the native Ignite editor and rendering APIs.
//!
//! The bridge owns callback delivery, editor state snapshots, and the shared
//! viewport surface consumed by GPUI.

use std::cell::{Cell, RefCell};
use std::collections::{HashMap, VecDeque};
use std::ffi::{CStr, CString, c_char, c_int, c_void};
use std::rc::Rc;
use std::sync::OnceLock;

use crossbeam_channel::{Receiver, Sender, unbounded};
use gpui::WindowsSharedSurface;
use ignite_engine_sys::*;
use serde::Deserialize;

use crate::mock_engine::MockEngineState;
use crate::selection::SelectionState;

#[derive(Clone, Debug)]
/// Event delivered from a native engine callback to the editor event loop.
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

/// Returns the thread-local engine bridge, initializing it on first use.
///
/// Subsequent calls reuse the same `Rc<RefCell<_>>`; the first call initializes
/// the offscreen viewport with dimensions clamped to at least one pixel.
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

/// Shuts down and releases the shared engine after the GPUI loop has exited.
///
/// Keeping shutdown explicit prevents native window destruction from
/// re-entering GPUI while its application state is mutably borrowed.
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
/// A node in the scene hierarchy JSON returned by the native engine.
///
/// Missing optional JSON fields use editor-friendly defaults so older
/// hierarchy payloads remain readable.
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

/// Finds a hierarchy node by its native entity UUID using a depth-first search.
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

/// Counts all hierarchy nodes, including descendants, in a tree forest.
pub fn count_entities_in_tree(nodes: &[HierarchyNodeJson]) -> usize {
    nodes
        .iter()
        .map(|n| 1 + count_entities_in_tree(&n.children))
        .sum()
}

/// Returns all nonzero entity UUIDs in the hierarchy's depth-first display order.
///
/// Both hierarchy rows and viewport picking use this order so Shift selection
/// produces the same ranges regardless of which surface receives the click.
pub fn hierarchy_entity_order(nodes: &[HierarchyNodeJson]) -> Vec<u64> {
    fn append(nodes: &[HierarchyNodeJson], out: &mut Vec<u64>) {
        for node in nodes {
            if node.raw_id != 0 {
                out.push(node.raw_id);
            }
            append(&node.children, out);
        }
    }

    let mut order = Vec::new();
    append(nodes, &mut order);
    order
}

/// Maps a component display/type name to the native component identifier.
///
/// Returns `None` for names that are not recognized by the editor bridge.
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
        "VirtualCamera" => 46,
        "SpringArm" => 47,
        "TimeDilation" => 48,
        "GameplayTag" => 49,
        "VfxEffect" => 50,
        "TrailRenderer" => 51,
        "AudioReverbZone" => 52,
        "SaveableEntity" => 53,
        "StreamingVolume" => 54,
        _ => return None,
    })
}

/// Component choices exposed by the Inspector's add-component menu.
///
/// Each tuple contains the visible label, category label, and native type ID.
pub const ADDABLE_COMPONENTS: &[(&str, &str, i32)] = &[
    // Core & Rendering
    ("Rendering", "Core", 2),
    ("Arrow", "Core", 3),
    ("Camera", "Camera", 5),
    ("Virtual Camera", "Camera", 46),
    ("Spring Arm", "Camera", 47),
    ("Time Dilation", "Gameplay", 48),
    ("Gameplay Tag", "Gameplay", 49),
    ("Saveable Entity", "Gameplay", 53),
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
    ("Streaming Volume", "World", 54),
    ("Particle System", "VFX", 33),
    ("VFX Effect (Effekseer)", "VFX", 50),
    ("Trail Renderer", "VFX", 51),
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
    ("Audio Reverb Zone", "Audio", 52),
    ("NavMesh", "AI", 42),
    ("NavAgent", "AI", 43),
    ("Behavior Tree", "AI", 44),
    ("Network Identity", "Network", 35),
    ("Lua Script", "Scripting", 36),
    ("C# Script", "Scripting", 24),
];

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
/// The editor's current scene execution mode.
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
/// A native engine log message with its local display timestamp.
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
    format!(
        "{:02}:{:02}:{:02}.{:03}",
        st.hour, st.minute, st.second, st.milliseconds
    )
}

#[derive(Clone, Debug)]
/// Per-frame engine output needed to update the editor UI and viewport.
pub struct EngineTickResult {
    pub surface: Option<WindowsSharedSurface>,
    pub ui_dirty: bool,
    pub fps_updated: bool,
    pub selected_entity: Option<u64>,
    pub logs_changed: bool,
    pub gizmo_changed: bool,
}

#[derive(Clone, Debug)]
/// Cached editor-facing metadata for one registered asset.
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
    last_revision: u64,
    entries: Vec<AssetRegistryEntry>,
    by_handle: HashMap<u64, usize>,
    by_norm_path: HashMap<String, usize>,
}

impl AssetRegistryCache {
    fn populate_from_entries(&mut self, mut entries: Vec<AssetRegistryEntry>, revision: u64) {
        self.by_handle.clear();
        self.by_norm_path.clear();
        self.by_handle.reserve(entries.len());
        self.by_norm_path.reserve(entries.len());

        for (idx, entry) in entries.iter_mut().enumerate() {
            entry.norm_path = entry.path.replace('\\', "/").to_ascii_lowercase();
            self.by_handle.insert(entry.handle, idx);
            if !entry.norm_path.is_empty() {
                self.by_norm_path.insert(entry.norm_path.clone(), idx);
            }
        }

        self.entries = entries;
        self.last_revision = revision;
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

/// Owns the native engine session and exposes editor operations to GPUI.
///
/// Methods that query or mutate native state become inert when initialization
/// fails; callers can inspect [`EngineBridge::is_initialized`] before relying
/// on engine-backed data.
pub struct EngineBridge {
    initialized: bool,
    rx: Receiver<EngineCallbackEvent>,
    pub logs: VecDeque<LogEntry>,
    pub logs_revision: u64,
    pub selected_entity: Option<u64>,
    selection: SelectionState<u64>,
    pub gizmo_op: i32,
    pub gizmo_mode: i32,
    pub snap_enabled: bool,
    pub nav_mode: i32,
    pub viewport_width: u32,
    pub viewport_height: u32,
    pub camera_width: u32,
    pub camera_height: u32,
    pub fps: f32,
    frame_count: u32,
    fps_accum: f32,
    asset_registry_cache: RefCell<AssetRegistryCache>,
    thumb_scratch: RefCell<Vec<u8>>,
    pub thumbnails: RefCell<crate::ui::thumbnail_cache::AssetThumbnailCache>,
    component_cache_epoch: Cell<u64>,
    asset_editor_state_epoch: Cell<u64>,
    hierarchy_dirty: Cell<bool>,
    last_viewport_dpi_scale: Cell<f32>,
    last_game_viewport_dpi_scale: Cell<f32>,
    mock: Option<RefCell<MockEngineState>>,
}

impl EngineBridge {
    /// Initializes a native offscreen editor engine and registers its callbacks.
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
                Ignite_Viewport_SetExternalSelectionManaged(true);
                Ignite_Camera_SetNavigationMode(1); // Fly is the default (Alt + drag orbits selection)
            }
        }

        Self {
            initialized,
            rx,
            logs: VecDeque::with_capacity(512),
            logs_revision: 0,
            selected_entity: None,
            selection: SelectionState::default(),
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
            camera_width: width.max(1),
            camera_height: height.max(1),
            fps: 0.0,
            frame_count: 0,
            fps_accum: 0.0,
            asset_registry_cache: RefCell::new(AssetRegistryCache::default()),
            thumb_scratch: RefCell::new(Vec::new()),
            thumbnails: RefCell::new(crate::ui::thumbnail_cache::AssetThumbnailCache::new()),
            component_cache_epoch: Cell::new(0),
            asset_editor_state_epoch: Cell::new(0),
            hierarchy_dirty: Cell::new(false),
            last_viewport_dpi_scale: Cell::new(-1.0),
            last_game_viewport_dpi_scale: Cell::new(-1.0),
            mock: None,
        }
    }

    /// Creates a headless mock-backed `EngineBridge` for `#[gpui::test]` suites.
    ///
    /// No native C++ engine, Vulkan device, or SDL3 window is initialized.
    pub fn new_mock(state: MockEngineState) -> Self {
        let (_tx, rx) = unbounded();
        let assets = state.assets.clone();
        let mut cache = AssetRegistryCache::default();
        cache.populate_from_entries(assets, state.scene_revision);
        Self {
            initialized: false,
            rx,
            logs: VecDeque::from(state.logs.clone()),
            logs_revision: 0,
            selected_entity: None,
            selection: SelectionState::default(),
            gizmo_op: 0,
            gizmo_mode: 0,
            snap_enabled: true,
            nav_mode: 1,
            viewport_width: 1280,
            viewport_height: 720,
            camera_width: 1280,
            camera_height: 720,
            fps: 60.0,
            frame_count: 0,
            fps_accum: 0.0,
            asset_registry_cache: RefCell::new(cache),
            thumb_scratch: RefCell::new(Vec::new()),
            thumbnails: RefCell::new(crate::ui::thumbnail_cache::AssetThumbnailCache::new()),
            component_cache_epoch: Cell::new(0),
            asset_editor_state_epoch: Cell::new(0),
            hierarchy_dirty: Cell::new(false),
            last_viewport_dpi_scale: Cell::new(-1.0),
            last_game_viewport_dpi_scale: Cell::new(-1.0),
            mock: Some(RefCell::new(state)),
        }
    }

    /// Borrows the attached mock engine state when running in headless test mode.
    pub fn mock_state(&self) -> Option<std::cell::Ref<'_, MockEngineState>> {
        self.mock.as_ref().map(|m| m.borrow())
    }

    /// Mutably borrows the attached mock engine state when running in headless test mode.
    pub fn mock_state_mut(&self) -> Option<std::cell::RefMut<'_, MockEngineState>> {
        self.mock.as_ref().map(|m| m.borrow_mut())
    }

    /// Reports whether the native engine initialized successfully and is active.
    pub fn is_initialized(&self) -> bool {
        self.initialized
    }

    /// Reports whether the native viewport gizmo is currently interacting.
    pub fn is_gizmo_being_used(&self) -> bool {
        self.initialized && unsafe { Ignite_Viewport_IsGizmoBeingUsed() }
    }

    /// Reads the live gizmo delta overlay state from the native engine.
    pub fn gizmo_overlay_info(&self) -> Option<IgniteGizmoOverlayInfo> {
        if !self.initialized {
            return None;
        }
        let mut info = IgniteGizmoOverlayInfo::default();
        let active = unsafe { Ignite_Viewport_GetGizmoOverlayInfo(&mut info) };
        (active && info.active != 0).then_some(info)
    }

    /// Sets precision mesh vertex/edge snap mode.
    pub fn set_vertex_snap_enabled(&self, enabled: bool) {
        if self.initialized {
            unsafe { Ignite_Viewport_SetVertexSnapEnabled(enabled) };
        }
    }

    /// Reports whether precision mesh vertex/edge snap mode is enabled.
    pub fn vertex_snap_enabled(&self) -> bool {
        self.initialized && unsafe { Ignite_Viewport_GetVertexSnapEnabled() }
    }

    /// Reports whether a dynamic physics body is currently grabbed in Simulate mode.
    pub fn is_physics_grab_active(&self) -> bool {
        self.initialized && unsafe { Ignite_Viewport_IsPhysicsGrabActive() }
    }

    /// Shows or hides clickable camera/light/volume icons in the editor viewport.
    pub fn set_show_world_icons(&self, enabled: bool) {
        if self.initialized {
            unsafe { Ignite_Viewport_SetShowWorldIcons(enabled) };
        }
    }

    /// Reports whether clickable camera/light/volume icons are shown in the editor viewport.
    pub fn show_world_icons(&self) -> bool {
        !self.initialized || unsafe { Ignite_Viewport_GetShowWorldIcons() }
    }

    /// Propagates the window DPI scale factor to the editor viewport renderer.
    pub fn set_viewport_dpi_scale(&self, dpi_scale: f32) {
        if !self.initialized {
            return;
        }
        let clamped = dpi_scale.clamp(0.5, 4.0);
        if (self.last_viewport_dpi_scale.get() - clamped).abs() > 1e-4 {
            self.last_viewport_dpi_scale.set(clamped);
            unsafe { Ignite_Viewport_SetDpiScale(clamped) };
        }
    }

    /// Propagates the window DPI scale factor to the game viewport renderer.
    pub fn set_game_viewport_dpi_scale(&self, dpi_scale: f32) {
        if !self.initialized {
            return;
        }
        let clamped = dpi_scale.clamp(0.5, 4.0);
        if (self.last_game_viewport_dpi_scale.get() - clamped).abs() > 1e-4 {
            self.last_game_viewport_dpi_scale.set(clamped);
            unsafe { Ignite_GameViewport_SetDpiScale(clamped) };
        }
    }

    /// Returns the active scene's change revision, or zero when unavailable.
    pub fn scene_revision(&self) -> u64 {
        if let Some(m) = &self.mock {
            return m.borrow().scene_revision;
        }
        if !self.initialized {
            return 0;
        }
        unsafe { Ignite_Scene_GetRevision() }
    }

    /// Returns the name of the next scene undo operation, if available.
    pub fn undo_name(&self) -> Option<String> {
        if !self.initialized {
            return None;
        }
        cstr_to_string(unsafe { Ignite_Editor_GetUndoName() })
    }

    /// Returns the name of the next scene redo operation, if available.
    pub fn redo_name(&self) -> Option<String> {
        if !self.initialized {
            return None;
        }
        cstr_to_string(unsafe { Ignite_Editor_GetRedoName() })
    }

    /// Reads the current camera state from the native editor.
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

    /// Applies a camera state to the native editor.
    pub fn set_camera_state(&self, state: &IgniteCameraState) -> bool {
        self.initialized && unsafe { Ignite_Camera_SetState(state) }
    }

    /// Returns the bounding-box, collider, and entity-name debug flags.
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

    /// Sets the scene renderer's bounding-box, collider, and name overlays.
    pub fn set_debug_flags(&self, bbox: bool, collider: bool, names: bool) -> bool {
        self.initialized && unsafe { Ignite_SceneRenderer_SetDebugFlags(bbox, collider, names) }
    }

    /// Reads AI/Animation/Ragdoll debug overlay flags without JSON overhead.
    pub fn ai_debug_flags(&self) -> IgniteAIDebugFlags {
        let mut flags = IgniteAIDebugFlags::default();
        if self.initialized {
            unsafe { Ignite_AIDebug_GetFlags(&mut flags) };
        }
        flags
    }

    /// Writes AI/Animation/Ragdoll debug overlay flags without JSON overhead.
    pub fn set_ai_debug_flags(&self, flags: &IgniteAIDebugFlags) -> bool {
        self.initialized && unsafe { Ignite_AIDebug_SetFlags(flags) }
    }

    /// Returns the active scene simulation time scale (1.0 = normal, 0.2 = slow-mo).
    pub fn scene_time_scale(&self) -> f32 {
        if !self.initialized {
            return 1.0;
        }
        unsafe { Ignite_Scene_GetTimeScale() }
    }

    /// Sets the active scene simulation time scale (clamped to `[0.05, 4.0]`).
    pub fn set_scene_time_scale(&self, scale: f32) -> bool {
        self.initialized && unsafe { Ignite_Scene_SetTimeScale(scale) }
    }

    /// Loads project game settings through the native engine.
    pub fn load_game_settings(&self) -> bool {
        self.initialized && unsafe { Ignite_GameSettings_Load() }
    }

    /// Saves project game settings through the native engine.
    pub fn save_game_settings(&self) -> bool {
        self.initialized && unsafe { Ignite_GameSettings_Save() }
    }

    /// Advances one engine frame and drains callbacks into an editor snapshot.
    ///
    /// The returned shared surface is borrowed by the UI for presentation; native
    /// callbacks are queued first and handled here to avoid re-entering GPUI.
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
                EngineCallbackEvent::EntitySelected { uuid, multi_select } => {
                    if multi_select {
                        let capacity = unsafe { Ignite_Viewport_GetSelectedEntityCount() } as usize;
                        let mut native = vec![0u64; capacity];
                        let count = unsafe {
                            Ignite_Viewport_GetSelectedEntities(
                                native.as_mut_ptr(),
                                native.len() as u32,
                            )
                        } as usize;
                        native.truncate(count.min(native.len()));
                        let native = native.as_slice();
                        let native_set: std::collections::HashSet<u64> =
                            native.iter().copied().collect();
                        let mut ordered: Vec<u64> = self
                            .selection
                            .selected()
                            .iter()
                            .copied()
                            .filter(|id| native_set.contains(id))
                            .collect();
                        for &id in native {
                            if !ordered.contains(&id) {
                                ordered.push(id);
                            }
                        }
                        if uuid != 0 && native_set.contains(&uuid) {
                            ordered.retain(|id| *id != uuid);
                            ordered.push(uuid);
                        }
                        self.selection.replace(ordered);
                    } else {
                        self.selection.set_single((uuid != 0).then_some(uuid));
                    }
                    self.selected_entity = self.selection.primary().copied();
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
            if info.width > 0 && info.height > 0 {
                self.viewport_width = info.width;
                self.viewport_height = info.height;
            }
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

    /// Updates only the editor camera projection aspect ratio without reallocating GPU textures.
    pub fn resize_camera(&mut self, width: u32, height: u32) {
        let w = width.max(1);
        let h = height.max(1);
        if self.camera_width == w && self.camera_height == h {
            return;
        }
        self.camera_width = w;
        self.camera_height = h;
        if self.initialized {
            unsafe { Ignite_ResizeCamera(w, h) };
        }
    }

    /// Resizes the offscreen viewport, clamping each dimension to at least one.
    pub fn resize(&mut self, width: u32, height: u32) {
        let w = width.max(1);
        let h = height.max(1);
        self.camera_width = w;
        self.camera_height = h;
        if !self.initialized || (self.viewport_width == w && self.viewport_height == h) {
            return;
        }
        self.viewport_width = w;
        self.viewport_height = h;
        unsafe { Ignite_Resize(w, h) };
    }

    /// Unregisters native callbacks and shuts down the engine if it is active.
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
    /// Reports whether a project is currently open.
    pub fn project_is_open(&self) -> bool {
        if let Some(m) = &self.mock {
            return m.borrow().project_open;
        }
        self.initialized && unsafe { Ignite_Project_IsOpen() }
    }

    /// Returns the active project name, if a project is open.
    pub fn project_name(&self) -> Option<String> {
        if let Some(m) = &self.mock {
            let st = m.borrow();
            return if st.project_open {
                st.project_name.clone()
            } else {
                None
            };
        }
        if !self.project_is_open() {
            return None;
        }
        cstr_to_string(unsafe { Ignite_Project_GetName() })
    }

    /// Returns the active project root directory.
    pub fn project_directory(&self) -> Option<String> {
        if let Some(m) = &self.mock {
            let st = m.borrow();
            return if st.project_open {
                st.project_dir.clone()
            } else {
                None
            };
        }
        if !self.project_is_open() {
            return None;
        }
        cstr_to_string(unsafe { Ignite_Project_GetDirectory() })
    }

    /// Returns the active project's asset directory.
    pub fn project_asset_directory(&self) -> Option<String> {
        if let Some(m) = &self.mock {
            let st = m.borrow();
            return if st.project_open {
                st.project_asset_dir.clone()
            } else {
                None
            };
        }
        if !self.project_is_open() {
            return None;
        }
        cstr_to_string(unsafe { Ignite_Project_GetAssetDirectory() })
    }

    /// Returns the active project's scripts directory (`{project_dir}/Scripts`).
    pub fn project_scripts_directory(&self) -> Option<String> {
        if let Some(m) = &self.mock {
            let st = m.borrow();
            return if st.project_open {
                st.project_scripts_dir.clone()
            } else {
                None
            };
        }
        if !self.project_is_open() {
            return None;
        }
        let s = cstr_to_string(unsafe { Ignite_Project_GetScriptsDirectory() });
        s.filter(|p| !p.is_empty())
    }

    /// Returns the active project's `.slnx` solution path.
    pub fn project_solution_path(&self) -> Option<String> {
        if let Some(m) = &self.mock {
            let st = m.borrow();
            return if st.project_open {
                st.project_solution_path.clone()
            } else {
                None
            };
        }
        if !self.project_is_open() {
            return None;
        }
        let s = cstr_to_string(unsafe { Ignite_Project_GetSolutionPath() });
        s.filter(|p| !p.is_empty())
    }

    /// Builds the active project's C# solution and returns `(success, compiler_log)`.
    pub fn script_build_solution(&self, force_rebuild: bool) -> (bool, String) {
        if self.mock.is_some() {
            return (true, "Mock C# build succeeded.".to_string());
        }
        if !self.initialized {
            return (false, "Engine not initialized.".to_string());
        }
        let mut buf = vec![0u8; 64 * 1024];
        let ok = unsafe {
            Ignite_Script_BuildSolution(
                force_rebuild,
                buf.as_mut_ptr() as *mut c_char,
                buf.len() as u32,
            )
        };
        let log = unsafe { CStr::from_ptr(buf.as_ptr() as *const c_char) }
            .to_string_lossy()
            .into_owned();
        (ok, log)
    }

    /// Starts an asynchronous C# solution build on `AssetWorker`.
    pub fn script_build_solution_async(&self, force_rebuild: bool) -> bool {
        if let Some(m) = &self.mock {
            let mut st = m.borrow_mut();
            st.script_build_state = 2;
            st.script_build_revision = st.script_build_revision.wrapping_add(1);
            st.script_build_summary = "Mock C# build succeeded.".to_string();
            st.script_build_log = "Mock C# build succeeded.".to_string();
            return true;
        }
        self.initialized && unsafe { Ignite_Script_BuildSolutionAsync(force_rebuild) }
    }

    /// Polls `(state, revision, summary)` for the active/last async C# build.
    /// `state`: 0=idle, 1=building, 2=succeeded, 3=failed.
    pub fn script_build_status(&self) -> (i32, u64, String) {
        if let Some(m) = &self.mock {
            let st = m.borrow();
            return (
                st.script_build_state,
                st.script_build_revision,
                st.script_build_summary.clone(),
            );
        }
        if !self.initialized {
            return (0, 0, String::new());
        }
        let mut out = IgniteScriptBuildStatus::default();
        if unsafe { Ignite_Script_GetBuildStatus(&mut out) } {
            (out.state, out.revision, fixed_c_buf_to_string(&out.summary))
        } else {
            (0, 0, String::new())
        }
    }

    /// Returns the full compiler output from the most recent async C# build.
    pub fn script_last_build_log(&self) -> String {
        if let Some(m) = &self.mock {
            return m.borrow().script_build_log.clone();
        }
        if !self.initialized {
            return String::new();
        }
        cstr_to_string(unsafe { Ignite_Script_GetLastBuildLog() }).unwrap_or_default()
    }

    /// Opens the project `.slnx` solution in Visual Studio, optionally jumping to `file_path:line`.
    pub fn script_open_in_visual_studio(&self, file_path: Option<&str>, line: i32) -> bool {
        if self.mock.is_some() {
            return true;
        }
        if !self.initialized {
            return false;
        }
        let c_file = file_path.and_then(|p| CString::new(p).ok());
        let ptr = c_file.as_ref().map_or(std::ptr::null(), |s| s.as_ptr());
        unsafe { Ignite_Script_OpenInVisualStudio(ptr, line) }
    }

    /// Queries exposed serialized fields and default values for a `.cs` or `.lua` script.
    pub fn script_exposed_fields_json(&self, file_path: &str) -> serde_json::Value {
        if let Some(m) = &self.mock {
            let st = m.borrow();
            if let Some(v) = st.exposed_script_fields.get(file_path) {
                return v.clone();
            }
            return serde_json::json!({
                "language": if file_path.to_ascii_lowercase().ends_with(".cs") { "CSharp" } else { "Lua" },
                "className": "",
                "filepath": file_path,
                "fields": []
            });
        }
        if !self.initialized {
            return serde_json::json!({ "language": "Unknown", "className": "", "filepath": file_path, "fields": [] });
        }
        let Ok(c_path) = CString::new(file_path) else {
            return serde_json::json!({ "language": "Unknown", "className": "", "filepath": file_path, "fields": [] });
        };
        let raw = cstr_to_string(unsafe { Ignite_Script_GetExposedFieldsJson(c_path.as_ptr()) })
            .unwrap_or_default();
        serde_json::from_str(&raw).unwrap_or_else(|_| {
            serde_json::json!({ "language": "Unknown", "className": "", "filepath": file_path, "fields": [] })
        })
    }

    /// Invalidates the Lua field cache and reloads the matching script asset.
    pub fn script_reload_lua_file(&self, file_path: &str) -> bool {
        if self.mock.is_some() {
            return true;
        }
        if !self.initialized {
            return false;
        }
        let Ok(c_path) = CString::new(file_path) else {
            return false;
        };
        unsafe { Ignite_Script_ReloadLuaFile(c_path.as_ptr()) }
    }

    /// Creates a project with the given name under `parent_dir`.
    pub fn project_new(&mut self, name: &str, parent_dir: &str) -> bool {
        let Ok(c_name) = CString::new(name) else {
            return false;
        };
        let Ok(c_dir) = CString::new(parent_dir) else {
            return false;
        };
        self.clear_selection_state();
        self.invalidate_asset_registry_cache();
        self.clear_thumbnails();
        self.initialized && unsafe { Ignite_Project_New(c_name.as_ptr(), c_dir.as_ptr()) }
    }

    /// Opens the project file at `filepath`.
    pub fn project_open(&mut self, filepath: &str) -> bool {
        let Ok(c_path) = CString::new(filepath) else {
            return false;
        };
        self.clear_selection_state();
        self.invalidate_asset_registry_cache();
        self.clear_thumbnails();
        self.initialized && unsafe { Ignite_Project_Open(c_path.as_ptr()) }
    }

    /// Starts asynchronous project creation on `AssetWorker`.
    pub fn project_new_async(&mut self, name: &str, parent_dir: &str) -> bool {
        if let Some(m) = &self.mock {
            let mut st = m.borrow_mut();
            let dir = format!("{parent_dir}/{name}");
            let proj_path = format!("{dir}/{name}.ixproj");
            st.project_open = true;
            st.project_name = Some(name.to_string());
            st.project_dir = Some(dir.clone());
            st.project_asset_dir = Some(format!("{dir}/Assets"));
            st.project_scripts_dir = Some(format!("{dir}/Scripts"));
            st.project_solution_path = Some(format!("{dir}/{name}.slnx"));
            st.project_op_state = 2;
            st.project_op_kind = 2;
            st.project_op_revision = st.project_op_revision.wrapping_add(1);
            st.project_op_path = proj_path;
            st.project_op_status = "Project created".to_string();
            st.project_op_error.clear();
            return true;
        }
        let Ok(c_name) = CString::new(name) else {
            return false;
        };
        let Ok(c_dir) = CString::new(parent_dir) else {
            return false;
        };
        self.clear_selection_state();
        self.invalidate_asset_registry_cache();
        self.clear_thumbnails();
        self.initialized && unsafe { Ignite_Project_NewAsync(c_name.as_ptr(), c_dir.as_ptr()) }
    }

    /// Starts asynchronous project opening on `AssetWorker`.
    pub fn project_open_async(&mut self, filepath: &str) -> bool {
        if let Some(m) = &self.mock {
            let mut st = m.borrow_mut();
            st.project_open = true;
            st.project_op_state = 2;
            st.project_op_kind = 1;
            st.project_op_revision = st.project_op_revision.wrapping_add(1);
            st.project_op_path = filepath.to_string();
            st.project_op_status = "Project opened".to_string();
            st.project_op_error.clear();
            return true;
        }
        let Ok(c_path) = CString::new(filepath) else {
            return false;
        };
        self.clear_selection_state();
        self.invalidate_asset_registry_cache();
        self.clear_thumbnails();
        self.initialized && unsafe { Ignite_Project_OpenAsync(c_path.as_ptr()) }
    }

    /// Polls `(state, op_kind, revision, project_path, status, error)` for async project open/create.
    pub fn project_async_op_status(&self) -> (i32, i32, u64, String, String, String) {
        if let Some(m) = &self.mock {
            let st = m.borrow();
            return (
                st.project_op_state,
                st.project_op_kind,
                st.project_op_revision,
                st.project_op_path.clone(),
                st.project_op_status.clone(),
                st.project_op_error.clone(),
            );
        }
        if !self.initialized {
            return (0, 0, 0, String::new(), String::new(), String::new());
        }
        let mut out = IgniteAsyncProjectOpStatus::default();
        if unsafe { Ignite_Project_GetAsyncOpStatus(&mut out) } {
            (
                out.state,
                out.op_kind,
                out.revision,
                fixed_c_buf_to_string(&out.project_path),
                fixed_c_buf_to_string(&out.status),
                fixed_c_buf_to_string(&out.error),
            )
        } else {
            (0, 0, 0, String::new(), String::new(), String::new())
        }
    }

    /// Saves the current project.
    pub fn project_save(&self) -> bool {
        self.initialized && unsafe { Ignite_Project_Save() }
    }

    /// Starts an asynchronous native standalone game export.
    pub fn export_start(
        &self,
        target_platform: i32,
        configuration: i32,
        pack_assets: bool,
        include_dedicated_server: bool,
        include_pdbs: bool,
        build_script_assembly: bool,
        output_dir: &str,
        executable_name: &str,
    ) -> bool {
        if !self.initialized {
            return false;
        }
        let mut cfg = IgniteExportConfig {
            target_platform,
            configuration,
            pack_assets: u8::from(pack_assets),
            include_dedicated_server: u8::from(include_dedicated_server),
            include_pdbs: u8::from(include_pdbs),
            build_script_assembly: u8::from(build_script_assembly),
            overwrite_existing: 1,
            _pad: [0; 3],
            output_dir: [0; 512],
            executable_name: [0; 128],
        };
        let out_bytes = output_dir.as_bytes();
        let out_len = out_bytes.len().min(cfg.output_dir.len().saturating_sub(1));
        for (i, &b) in out_bytes[..out_len].iter().enumerate() {
            cfg.output_dir[i] = b as std::ffi::c_char;
        }
        let exe_bytes = executable_name.as_bytes();
        let exe_len = exe_bytes.len().min(cfg.executable_name.len().saturating_sub(1));
        for (i, &b) in exe_bytes[..exe_len].iter().enumerate() {
            cfg.executable_name[i] = b as std::ffi::c_char;
        }
        unsafe { Ignite_Export_Start(&cfg) }
    }

    /// Polls progress of the native standalone export worker.
    /// Returns `(state, progress, files_copied, total_bytes, broken_refs, status, error, out_exe, out_pack)`.
    pub fn export_poll_progress(
        &self,
    ) -> (i32, f32, u64, u64, u32, String, String, String, String) {
        if !self.initialized {
            return (
                0,
                0.0,
                0,
                0,
                0,
                String::new(),
                String::new(),
                String::new(),
                String::new(),
            );
        }
        let mut st = IgniteExportProgress::default();
        let ok = unsafe { Ignite_Export_PollProgress(&mut st) };
        if !ok {
            return (
                0,
                0.0,
                0,
                0,
                0,
                String::new(),
                String::new(),
                String::new(),
                String::new(),
            );
        }
        let cstr = |buf: &[std::ffi::c_char]| -> String {
            unsafe { CStr::from_ptr(buf.as_ptr()).to_string_lossy().into_owned() }
        };
        (
            st.state,
            st.progress,
            st.files_copied,
            st.total_bytes_copied,
            st.broken_reference_count,
            cstr(&st.status),
            cstr(&st.error),
            cstr(&st.output_executable),
            cstr(&st.output_pack_path),
        )
    }

    /// Returns the accumulated log text from the native export worker.
    pub fn export_get_log(&self) -> String {
        if !self.initialized {
            return String::new();
        }
        unsafe {
            let ptr = Ignite_Export_GetLog();
            if ptr.is_null() {
                String::new()
            } else {
                CStr::from_ptr(ptr).to_string_lossy().into_owned()
            }
        }
    }

    /// Requests cancellation of the active native export worker.
    pub fn export_cancel(&self) {
        if self.initialized {
            unsafe { Ignite_Export_Cancel() };
        }
    }

    /// Closes the project and clears cached selection and asset state.
    pub fn project_close(&mut self) {
        if self.initialized {
            self.clear_selection_state();
            self.invalidate_asset_registry_cache();
            self.clear_thumbnails();
            unsafe { Ignite_Project_Close() };
        }
    }

    /// Refreshes the native asset manager and invalidates the Rust-side registry cache.
    pub fn asset_manager_refresh(&self) {
        if self.initialized {
            unsafe { Ignite_AssetManager_Refresh() };
            self.invalidate_asset_registry_cache();
        }
    }

    // ---- Scene ----
    /// Creates a new empty scene and clears the current entity selection.
    pub fn scene_new(&mut self) -> bool {
        self.clear_selection_state();
        self.initialized && unsafe { Ignite_Scene_New() }
    }

    /// Opens a scene file and clears the current entity selection.
    pub fn scene_open(&mut self, filepath: &str) -> bool {
        let Ok(c_path) = CString::new(filepath) else {
            return false;
        };
        self.clear_selection_state();
        self.initialized && unsafe { Ignite_Scene_Open(c_path.as_ptr()) }
    }

    /// Saves the active scene to its current file.
    pub fn scene_save(&self) -> bool {
        self.initialized && unsafe { Ignite_Scene_Save() }
    }

    /// Saves the active scene to a new path and refreshes the asset cache on success.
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

    /// Returns the current scene file path, if one is assigned.
    pub fn scene_filepath(&self) -> Option<String> {
        if !self.initialized {
            return None;
        }
        cstr_to_string(unsafe { Ignite_Scene_GetFilePath() })
    }

    /// Reports whether the active scene has no unsaved changes.
    pub fn scene_is_saved(&self) -> bool {
        !self.initialized || unsafe { Ignite_Scene_IsSaved() }
    }

    /// Returns the current scene execution mode.
    pub fn scene_state(&self) -> SceneState {
        if !self.initialized {
            return SceneState::Edit;
        }
        SceneState::from(unsafe { Ignite_Scene_GetState() })
    }

    /// Starts scene play mode.
    pub fn scene_play(&self) {
        if self.initialized {
            unsafe { Ignite_Scene_Play() };
        }
    }

    /// Starts scene simulation without entering gameplay mode.
    pub fn scene_simulate(&self) {
        if self.initialized {
            unsafe { Ignite_Scene_Simulate() };
        }
    }

    /// Pauses the running scene.
    pub fn scene_pause(&self) {
        if self.initialized {
            unsafe { Ignite_Scene_Pause() };
        }
    }

    /// Sets the in-game pause state while keeping scripts running for pause menus.
    pub fn scene_set_gameplay_paused(&self, paused: bool) {
        if self.initialized {
            unsafe { Ignite_Scene_SetGameplayPaused(paused) };
        }
    }

    /// Returns whether the active scene is currently in the gameplay-paused state.
    pub fn scene_is_gameplay_paused(&self) -> bool {
        if self.initialized {
            unsafe { Ignite_Scene_IsGameplayPaused() }
        } else {
            false
        }
    }

    /// Stops play or simulation and returns the scene to edit mode.
    pub fn scene_stop(&self) {
        if self.initialized {
            unsafe { Ignite_Scene_Stop() };
        }
    }

    /// Advances a paused scene by one frame.
    pub fn scene_step(&self) {
        if self.initialized {
            unsafe { Ignite_Scene_StepFrame(1) };
        }
    }

    /// Toggles PIE ejected editor camera inspection during Play/Pause.
    pub fn scene_set_pie_ejected(&self, ejected: bool) {
        if self.initialized {
            unsafe { Ignite_Scene_SetPieEjected(ejected) };
        }
    }

    /// Reports whether PIE camera inspection is currently ejected.
    pub fn scene_is_pie_ejected(&self) -> bool {
        if self.initialized {
            unsafe { Ignite_Scene_IsPieEjected() }
        } else {
            false
        }
    }

    /// Returns the current scene hierarchy as a recursive node tree.
    pub fn scene_hierarchy(&self) -> Vec<HierarchyNodeJson> {
        if let Some(m) = &self.mock {
            return m.borrow().hierarchy.clone();
        }
        if !self.initialized {
            return Vec::new();
        }
        let Some(json) = cstr_to_string(unsafe { Ignite_Scene_GetActiveHierarchyJson() }) else {
            return Vec::new();
        };
        serde_json::from_str(&json).unwrap_or_default()
    }

    // ---- Undo/Redo & Window ----
    /// Undoes the most recent scene edit when one is available.
    pub fn undo(&self) -> bool {
        self.initialized && unsafe { Ignite_Editor_Undo() }
    }

    /// Redoes the most recently undone scene edit when one is available.
    pub fn redo(&self) -> bool {
        self.initialized && unsafe { Ignite_Editor_Redo() }
    }

    /// Reports whether scene history contains an undo operation.
    pub fn can_undo(&self) -> bool {
        self.initialized && unsafe { Ignite_Editor_CanUndo() }
    }

    /// Reports whether scene history contains a redo operation.
    pub fn can_redo(&self) -> bool {
        self.initialized && unsafe { Ignite_Editor_CanRedo() }
    }

    /// Reports whether vertical synchronization is enabled.
    pub fn is_vsync(&self) -> bool {
        self.initialized && unsafe { Ignite_Window_IsVsyncEnabled() }
    }

    /// Enables or disables vertical synchronization.
    pub fn set_vsync(&self, enabled: bool) {
        if self.initialized {
            unsafe { Ignite_Window_SetVsyncEnabled(enabled) };
        }
    }

    // ---- Camera & Gizmo ----
    /// Sets the camera navigation mode and updates the cached mode.
    pub fn set_navigation_mode(&mut self, mode: i32) {
        self.nav_mode = mode;
        if self.initialized {
            unsafe { Ignite_Camera_SetNavigationMode(mode) };
        }
    }

    /// Sets the active viewport transform operation.
    pub fn set_gizmo_operation(&mut self, op: i32) {
        self.gizmo_op = op;
        if self.initialized {
            unsafe { Ignite_Viewport_SetGizmoOperation(op) };
        }
    }

    /// Sets the active gizmo coordinate mode.
    pub fn set_gizmo_mode(&mut self, mode: i32) {
        self.gizmo_mode = mode;
        if self.initialized {
            unsafe { Ignite_Viewport_SetGizmoMode(mode) };
        }
    }

    /// Enables or disables transform snapping.
    pub fn set_snap_enabled(&mut self, enabled: bool) {
        self.snap_enabled = enabled;
        if self.initialized {
            unsafe { Ignite_Viewport_SetSnapEnabled(enabled) };
        }
    }

    /// Returns the snap increment for the requested gizmo operation.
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

    /// Sets the snap increment for the requested gizmo operation.
    pub fn set_snap_value(&self, op: i32, value: f32) {
        if self.initialized {
            unsafe { Ignite_Viewport_SetSnapValue(op, value) };
        }
    }

    // ---- Selection & Entities ----
    /// Resolves the entity under the viewport cursor without changing selection.
    ///
    /// `precise_pick` bypasses the usual parent-group preference for modified
    /// clicks; callers apply the returned UUID through the shared selection model.
    pub fn pick_entity(&self, x: f32, y: f32, double_click: bool, precise_pick: bool) -> u64 {
        if !self.initialized {
            return 0;
        }
        unsafe {
            Ignite_Viewport_PickEntity(
                x,
                y,
                self.viewport_width,
                self.viewport_height,
                double_click,
                precise_pick,
            )
        }
    }

    /// Selects one optional entity and synchronizes native viewport selection.
    pub fn select_entity(&mut self, uuid: Option<u64>) {
        self.selection.set_single(uuid.filter(|id| *id != 0));
        self.selected_entity = self.selection.primary().copied();
        self.sync_native_selection();
    }

    /// Applies Shift-range, Ctrl-toggle, or plain-click selection in `order`.
    ///
    /// The same method is used by hierarchy rows and viewport picking so both
    /// surfaces always update the shared selection and gizmo together.
    pub fn select_entity_with_modifiers(
        &mut self,
        uuid: Option<u64>,
        control: bool,
        shift: bool,
        order: &[u64],
    ) -> Vec<u64> {
        self.selection
            .select_click(uuid.filter(|id| *id != 0), control, shift, order);
        self.selected_entity = self.selection.primary().copied();
        self.sync_native_selection();
        self.selection.selected().to_vec()
    }

    /// Returns the UUID anchoring the next Shift-range selection.
    pub fn selection_anchor(&self) -> Option<u64> {
        self.selection.anchor().copied()
    }

    fn clear_selection_state(&mut self) {
        self.selection.clear();
        self.selected_entity = None;
        self.sync_native_selection();
    }

    fn sync_native_selection(&self) {
        if !self.initialized {
            return;
        }
        let selected = self.selection.selected();
        if selected.is_empty() {
            unsafe { Ignite_Viewport_SyncClearSelection() };
        } else {
            unsafe {
                Ignite_Viewport_SyncSelectedEntities(selected.as_ptr(), selected.len() as u32)
            };
        }
    }

    /// Creates an entity under `parent` and returns its UUID on success.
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

    /// Deletes one entity using the same undoable native batch command as multi-delete.
    pub fn delete_entity(&mut self, uuid: u64) -> bool {
        self.delete_entities(&[uuid])
    }

    /// Deletes selected entity roots as one undoable operation.
    pub fn delete_entities(&mut self, uuids: &[u64]) -> bool {
        if !self.initialized || uuids.is_empty() {
            return false;
        }
        let ok = unsafe { Ignite_Entity_DeleteBatch(uuids.as_ptr(), uuids.len() as u32) };
        if ok {
            self.clear_selection_state();
        }
        ok
    }

    /// Duplicates one entity and returns the new engine-generated UUID.
    pub fn duplicate_entity(&mut self, uuid: u64) -> Option<u64> {
        self.duplicate_entities(&[uuid]).into_iter().next()
    }

    /// Duplicates selected entity roots as one undoable operation.
    ///
    /// UUID allocation and subtree cloning are performed by the native engine.
    pub fn duplicate_entities(&mut self, uuids: &[u64]) -> Vec<u64> {
        if !self.initialized || uuids.is_empty() {
            return Vec::new();
        }
        let mut output = vec![0u64; uuids.len()];
        let count = unsafe {
            Ignite_Entity_DuplicateBatch(
                uuids.as_ptr(),
                uuids.len() as u32,
                output.as_mut_ptr(),
                output.len() as u32,
            )
        } as usize;
        output.truncate(count.min(output.len()));
        output.retain(|id| *id != 0);
        if !output.is_empty() {
            self.select_entities(&output);
            self.mark_hierarchy_dirty();
        }
        output
    }

    /// Changes an entity's display name.
    pub fn rename_entity(&self, uuid: u64, name: &str) -> bool {
        if let Some(m) = &self.mock {
            let ok = m.borrow_mut().rename_entity(uuid, name);
            if ok {
                self.mark_hierarchy_dirty();
            }
            return ok;
        }
        let Ok(c_name) = CString::new(name) else {
            return false;
        };
        let ok = self.initialized && unsafe { Ignite_Entity_Rename(uuid, c_name.as_ptr()) };
        if ok {
            self.mark_hierarchy_dirty();
        }
        ok
    }

    /// Enables or disables an entity in the active scene.
    pub fn set_entity_active(&self, uuid: u64, active: bool) -> bool {
        if let Some(m) = &self.mock {
            let ok = m.borrow_mut().set_entity_active(uuid, active);
            if ok {
                self.mark_hierarchy_dirty();
            }
            return ok;
        }
        let ok = self.initialized && unsafe { Ignite_Entity_SetActive(uuid, active) };
        if ok {
            self.mark_hierarchy_dirty();
        }
        ok
    }

    /// Adds a native component type to an entity.
    pub fn add_component(&self, uuid: u64, comp_type: i32) -> bool {
        if let Some(m) = &self.mock {
            let mut st = m.borrow_mut();
            let inserted = st
                .components
                .entry((uuid, comp_type))
                .or_insert_with(|| serde_json::json!({}));
            let _ = inserted;
            st.scene_revision = st.scene_revision.wrapping_add(1);
            self.bump_component_cache_epoch();
            self.mark_hierarchy_dirty();
            return true;
        }
        let ok = self.initialized && unsafe { Ignite_Entity_AddComponent(uuid, comp_type) };
        if ok {
            self.bump_component_cache_epoch();
            self.mark_hierarchy_dirty();
        }
        ok
    }

    /// Removes a native component type from an entity.
    pub fn remove_component(&self, uuid: u64, comp_type: i32) -> bool {
        if let Some(m) = &self.mock {
            let mut st = m.borrow_mut();
            let ok = st.components.remove(&(uuid, comp_type)).is_some();
            if ok {
                st.scene_revision = st.scene_revision.wrapping_add(1);
                self.bump_component_cache_epoch();
                self.mark_hierarchy_dirty();
            }
            return ok;
        }
        let ok = self.initialized && unsafe { Ignite_Entity_RemoveComponent(uuid, comp_type) };
        if ok {
            self.bump_component_cache_epoch();
            self.mark_hierarchy_dirty();
        }
        ok
    }

    /// Sets an entity's local position, rotation, and scale.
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

    /// Updates the camera component attached to an entity.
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
            && unsafe { Ignite_Entity_SetCamera(uuid, is_perspective, fov, near, far, ortho_size) };
        if ok {
            self.mark_hierarchy_dirty();
        }
        ok
    }

    /// Updates directional-light parameters on an entity.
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

    /// Updates point-light parameters on an entity.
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

    /// Updates spot-light parameters on an entity.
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
                    uuid, color[0], color[1], color[2], color[3], intensity, range, inner_cone,
                    outer_cone, enabled,
                )
            };
        if ok {
            self.mark_hierarchy_dirty();
        }
        ok
    }

    /// Updates 2D point-light parameters on an entity.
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

    /// Updates sprite texture, color, and display settings for an entity.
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

    /// Updates the 2D circle renderer on an entity.
    pub fn set_circle_2d(&self, uuid: u64, color: [f32; 4], thickness: f32, fade: f32) -> bool {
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

    /// Updates the 3D rigid-body configuration on an entity.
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

    /// Updates the 2D rigid-body configuration on an entity.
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

    /// Sets a 3D box collider's center and dimensions.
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

    /// Sets a 3D sphere collider's center and radius.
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

    /// Sets a 3D capsule collider's center, radius, and height.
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

    /// Sets a 2D box collider's center, dimensions, and angle.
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

    /// Sets a 2D circle collider's center and radius.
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

    /// Updates a character controller's capsule and movement parameters.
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

    /// Updates the audio source component on an entity.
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

    /// Updates world-environment settings for the scene.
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
    /// Forwards a keyboard event to the native editor input system.
    pub fn inject_key(&self, sdl_key: i32, down: bool, mod_mask: u16, repeat: bool) {
        if self.initialized {
            unsafe { Ignite_Input_InjectKeyEvent(sdl_key, down, mod_mask, repeat) };
        }
    }

    /// Forwards a mouse-button event in viewport coordinates to the engine.
    pub fn inject_mouse_button(&self, sdl_button: i32, down: bool, x: f32, y: f32) {
        if self.initialized {
            unsafe { Ignite_Input_InjectMouseButton(sdl_button, down, x, y) };
        }
    }

    /// Returns the most recent backend validation or error message, if any.
    pub fn last_error(&self) -> String {
        if let Some(m) = &self.mock {
            return m.borrow().last_error.clone();
        }
        unsafe { cstr_to_string(Ignite_GetLastError()).unwrap_or_default() }
    }

    /// Forwards a mouse-move event in viewport coordinates to the engine.
    pub fn inject_mouse_move(&self, x: f32, y: f32) {
        if self.initialized {
            unsafe { Ignite_Input_InjectMouseMove(x, y) };
        }
    }

    /// Forwards pure sub-pixel relative mouse motion to the engine without integer truncation.
    pub fn inject_mouse_delta(&self, dx: f32, dy: f32) {
        if self.initialized && (dx != 0.0 || dy != 0.0) {
            unsafe { Ignite_Input_InjectMouseDelta(dx, dy) };
        }
    }

    /// Enables or disables strict relative-delta mouse drag mode so idle frames never jump.
    pub fn set_relative_drag_active(&self, active: bool) {
        if self.initialized {
            unsafe { Ignite_Input_SetRelativeDragActive(active) };
        }
    }

    /// Reads flat editor camera settings without JSON serialization overhead.
    pub fn camera_settings(&self) -> IgniteCameraSettings {
        let mut s = IgniteCameraSettings::default();
        if self.initialized {
            unsafe { Ignite_Camera_GetSettings(&mut s) };
        }
        s
    }

    /// Writes flat editor camera settings without JSON parsing overhead.
    pub fn set_camera_settings(&self, settings: &IgniteCameraSettings) -> bool {
        self.initialized && unsafe { Ignite_Camera_SetSettings(settings) }
    }

    /// Resets editor camera control settings to defaults without JSON overhead.
    pub fn reset_camera_settings(&self) -> bool {
        self.initialized && unsafe { Ignite_Camera_ResetSettings() }
    }

    /// Reads flat scene renderer & scalability settings without JSON overhead.
    pub fn render_settings(&self) -> IgniteRenderSettings {
        let mut s = IgniteRenderSettings::default();
        if self.initialized {
            unsafe { Ignite_SceneRenderer_GetSettings(&mut s) };
        }
        s
    }

    /// Writes flat scene renderer & scalability settings without JSON overhead.
    pub fn set_render_settings(&self, settings: &IgniteRenderSettings) -> bool {
        self.initialized && unsafe { Ignite_SceneRenderer_SetSettings(settings) }
    }

    /// Reads flat 5D World-Space Patch SCGI controls without JSON overhead.
    pub fn scgi_settings(&self) -> IgniteSCGISettings {
        let mut s = IgniteSCGISettings::default();
        if self.initialized {
            unsafe { Ignite_SceneRenderer_GetSCGISettings(&mut s) };
        }
        s
    }

    /// Writes flat 5D World-Space Patch SCGI controls without JSON overhead.
    pub fn set_scgi_settings(&self, settings: &IgniteSCGISettings) -> bool {
        self.initialized && unsafe { Ignite_SceneRenderer_SetSCGISettings(settings) }
    }

    /// Reads flat Virtualized Geometry controls and telemetry without JSON overhead.
    pub fn vgeom_settings(&self) -> IgniteVGeomSettings {
        let mut s = IgniteVGeomSettings::default();
        if self.initialized {
            unsafe { Ignite_SceneRenderer_GetVGeomSettings(&mut s) };
        }
        s
    }

    /// Writes flat Virtualized Geometry controls without JSON overhead.
    pub fn set_vgeom_settings(&self, settings: &IgniteVGeomSettings) -> bool {
        self.initialized && unsafe { Ignite_SceneRenderer_SetVGeomSettings(settings) }
    }

    /// Returns the active scene renderer visualization mode (`RENDER_MODE_*`, 0..23).
    pub fn render_mode(&self) -> i32 {
        if self.initialized {
            unsafe { Ignite_SceneRenderer_GetRenderMode() }
        } else {
            0
        }
    }

    /// Sets the active scene renderer visualization mode (`RENDER_MODE_*`, 0..23).
    pub fn set_render_mode(&self, mode: i32) -> bool {
        self.initialized && unsafe { Ignite_SceneRenderer_SetRenderMode(mode) }
    }

    /// Returns the active shadow debug mode (0 = Off, 1 = Cascades, 2 = Mask).
    pub fn debug_shadow_mode(&self) -> i32 {
        if self.initialized {
            unsafe { Ignite_SceneRenderer_GetDebugShadowMode() }
        } else {
            0
        }
    }

    /// Sets the active shadow debug mode (0 = Off, 1 = Cascades, 2 = Mask).
    pub fn set_debug_shadow_mode(&self, mode: i32) -> bool {
        self.initialized && unsafe { Ignite_SceneRenderer_SetDebugShadowMode(mode) }
    }

    /// Reads flat frame counters and GPU pass timings without JSON overhead.
    pub fn renderer_stats(&self) -> IgniteRenderStats {
        let mut s = IgniteRenderStats::default();
        if self.initialized {
            unsafe { Ignite_SceneRenderer_GetStats(&mut s) };
        }
        s
    }

    /// Reads flat engine/asset-worker status without JSON overhead.
    pub fn engine_status(&self) -> IgniteEngineStatus {
        let mut s = IgniteEngineStatus::default();
        if self.initialized {
            unsafe { Ignite_Editor_GetEngineStatus(&mut s) };
        }
        s
    }

    /// Reads flat GI bake status without JSON overhead.
    pub fn gi_status(&self) -> IgniteGIStatus {
        let mut s = IgniteGIStatus::default();
        if self.initialized {
            unsafe { Ignite_GI_GetStatus(&mut s) };
        }
        s
    }

    /// Reads flat prefab isolation state without JSON overhead.
    pub fn prefab_isolation(&self) -> (bool, String) {
        let mut info = IgnitePrefabIsolation::default();
        if self.initialized && unsafe { Ignite_Prefab_GetIsolation(&mut info) } {
            let name = fixed_c_buf_to_string(&info.name);
            return (
                info.active != 0,
                if name.is_empty() {
                    "Prefab".to_string()
                } else {
                    name
                },
            );
        }
        (false, "Prefab".to_string())
    }

    /// Forwards a mouse-wheel delta to the engine.
    pub fn inject_mouse_scroll(&self, dx: f32, dy: f32) {
        if self.initialized {
            unsafe { Ignite_Input_InjectMouseScroll(dx, dy) };
        }
    }

    /// Reparents an entity beneath a new parent entity.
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

    /// Returns all selected entity UUIDs in stable selection order.
    pub fn selected_entities(&self) -> Vec<u64> {
        let selected = self.selection.selected();
        if !selected.is_empty() {
            return selected.to_vec();
        }
        // Fall back to the primary viewport-selected entity when batch selection is empty.
        self.selected_entity
            .into_iter()
            .filter(|&id| id != 0)
            .collect()
    }

    /// Replaces the scene selection with the supplied entity UUIDs.
    pub fn select_entities(&mut self, uuids: &[u64]) {
        self.selection
            .replace(uuids.iter().copied().filter(|id| *id != 0));
        self.selected_entity = self.selection.primary().copied();
        self.sync_native_selection();
    }

    /// Moves the editor camera to frame a world-space target position.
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

    /// Restores the editor camera to its default view.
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

    /// Resets native mouse tracking after the editor releases viewport capture.
    pub fn reset_mouse_tracking(&self) {
        if self.initialized {
            unsafe { Ignite_Input_ResetMouseTracking() };
        }
    }

    /// Controls whether gameplay scripts (Lua/C#) and in-game UI accept live input.
    pub fn set_gameplay_input_enabled(&self, enabled: bool) {
        if self.initialized {
            unsafe { Ignite_Input_SetGameplayInputEnabled(enabled) };
        }
    }

    /// Returns the effective cursor mode (0=Normal, 1=Hidden, 2=Disabled, 3=Captured).
    pub fn input_get_cursor_mode(&self) -> i32 {
        if self.initialized { unsafe { Ignite_Input_GetCursorMode() } } else { 0 }
    }

    /// Returns the script-requested cursor mode (ignoring editor force-unlock).
    pub fn input_get_requested_cursor_mode(&self) -> i32 {
        if self.initialized { unsafe { Ignite_Input_GetRequestedCursorMode() } } else { 0 }
    }

    /// Forces the OS cursor unlocked (e.g. ESC / Shift+F1 releasing game viewport focus).
    pub fn input_set_cursor_force_unlocked(&self, unlocked: bool) {
        if self.initialized { unsafe { Ignite_Input_SetCursorForceUnlocked(unlocked) }; }
    }

    /// Forwards raw relative mouse delta to gameplay input and virtual unclamped mouse position.
    pub fn game_viewport_inject_mouse_delta(&self, dx: f32, dy: f32) {
        if self.initialized { unsafe { Ignite_GameViewport_InjectMouseDelta(dx, dy) }; }
    }

    /// Reports whether `(x, y)` in game viewport pixels is over an interactive RmlUi element.
    pub fn game_viewport_is_mouse_over_ui(&self, x: f32, y: f32) -> bool {
        self.initialized && unsafe { Ignite_GameViewport_IsMouseOverUI(x, y) }
    }

    /// Sets whether the main editor scene viewport is visible and should render.
    pub fn editor_viewport_set_active(&self, active: bool) {
        if self.initialized { unsafe { Ignite_EditorViewport_SetActive(active) }; }
    }

    /// Triggers an immediate RmlUI hot-reload pass across active documents.
    pub fn trigger_ui_hot_reload(&self) {
        if self.initialized {
            unsafe { Ignite_UI_TriggerHotReload() };
        }
    }

    /// Forwards game-viewport-local pointer movement for gameplay and RmlUI hover.
    pub fn game_viewport_inject_mouse_move(&self, x: f32, y: f32, hovered: bool) {
        if self.initialized {
            unsafe { Ignite_GameViewport_InjectMouseMove(x, y, hovered) };
        }
    }

    /// Forwards a game-viewport mouse button event; returns true if RmlUI consumed it.
    pub fn game_viewport_inject_mouse_button(
        &self,
        button: i32,
        down: bool,
        x: f32,
        y: f32,
    ) -> bool {
        self.initialized && unsafe { Ignite_GameViewport_InjectMouseButton(button, down, x, y) }
    }

    /// Forwards a game-viewport mouse wheel event; returns true if RmlUI consumed it.
    pub fn game_viewport_inject_mouse_wheel(&self, dx: f32, dy: f32) -> bool {
        self.initialized && unsafe { Ignite_GameViewport_InjectMouseWheel(dx, dy) }
    }

    // ======================================
    // Hierarchy, Prefab, Camera & Game Viewport
    // ======================================
    /// Creates a hierarchy folder beneath the requested parent.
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

    /// Creates a predefined entity under `parent_uuid`.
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

    /// Moves an entity relative to a sibling or into the target hierarchy node.
    pub fn reorder_relative_to(&self, entity_uuid: u64, target_uuid: u64, drop_pos: i32) -> bool {
        self.initialized
            && unsafe { Ignite_Scene_ReorderRelativeTo(entity_uuid, target_uuid, drop_pos) }
    }

    /// Reorders a group of entities relative to one hierarchy target.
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

    /// Moves the specified entities to the scene root.
    pub fn move_entities_to_root(&self, uuids: &[u64]) -> bool {
        self.initialized
            && !uuids.is_empty()
            && unsafe { Ignite_Scene_MoveToRoot(uuids.as_ptr(), uuids.len() as u32) }
    }

    /// Creates a folder containing the selected entities and returns its UUID.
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

    /// Moves a folder's children to its parent and removes the folder.
    pub fn ungroup_folder(&mut self, folder_uuid: u64) -> bool {
        let ok = self.initialized && unsafe { Ignite_Scene_UngroupFolder(folder_uuid) };
        if ok && self.selected_entity == Some(folder_uuid) {
            self.clear_selection_state();
        }
        ok
    }

    /// Extracts mesh parts from an entity into separate scene entities.
    pub fn extract_mesh_parts(&self, entity_uuid: u64) -> bool {
        self.initialized && unsafe { Ignite_Scene_ExtractMeshParts(entity_uuid) }
    }

    /// Instantiates a prefab asset beneath a parent and returns the root UUID.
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

    /// Saves an entity subtree as a prefab asset in the destination directory.
    pub fn create_prefab_from_entity(&self, entity_uuid: u64, dest_dir: &str) -> Option<String> {
        let c_dir = CString::new(dest_dir).ok()?;
        let res =
            cstr_to_string(unsafe { Ignite_Prefab_CreateFromEntity(entity_uuid, c_dir.as_ptr()) });
        if res.is_some() {
            self.invalidate_asset_registry_cache();
        }
        res
    }

    /// Applies instance overrides back to the source prefab asset.
    pub fn apply_prefab(&self, entity_uuid: u64) -> bool {
        self.initialized && unsafe { Ignite_Prefab_Apply(entity_uuid) }
    }

    /// Reverts a prefab instance to the current source asset state.
    pub fn revert_prefab(&self, entity_uuid: u64) -> bool {
        self.initialized && unsafe { Ignite_Prefab_Revert(entity_uuid) }
    }

    /// Unpacks a prefab instance into ordinary scene entities.
    pub fn unpack_prefab(&self, entity_uuid: u64) -> bool {
        self.initialized && unsafe { Ignite_Prefab_Unpack(entity_uuid) }
    }

    /// Frames the currently selected entity in the editor viewport.
    pub fn focus_selected_entity(&self) -> bool {
        if !self.initialized || unsafe { Ignite_Viewport_GetSelectedEntity() } == 0 {
            return false;
        }
        unsafe { Ignite_Camera_FocusSelected() }
    }

    /// Synchronizes the cached camera navigation mode from the native engine.
    pub fn sync_nav_mode(&mut self) {
        if self.initialized {
            self.nav_mode = unsafe { Ignite_Camera_GetNavigationMode() };
        }
    }

    /// Applies a predefined editor camera view and refreshes `nav_mode`.
    pub fn set_camera_view_preset(&mut self, preset: i32) {
        if self.initialized {
            unsafe { Ignite_Camera_SetViewPreset(preset) };
            self.nav_mode = unsafe { Ignite_Camera_GetNavigationMode() };
        }
    }

    /// Reads persistent editor camera settings as JSON.
    pub fn camera_settings_json(&self) -> serde_json::Value {
        cstr_to_string(unsafe { Ignite_Camera_GetSettingsJson() })
            .and_then(|s| serde_json::from_str(&s).ok())
            .unwrap_or_else(|| serde_json::json!({}))
    }

    /// Applies editor camera settings from JSON.
    pub fn set_camera_settings_json(&self, v: &serde_json::Value) -> bool {
        let Ok(c_str) = CString::new(v.to_string()) else {
            return false;
        };
        self.initialized && unsafe { Ignite_Camera_SetSettingsJson(c_str.as_ptr()) }
    }

    /// Drops an asset path into the scene viewport and returns the created entity.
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

    /// Reports whether the active scene contains a primary camera.
    pub fn has_primary_camera(&self) -> bool {
        self.initialized && unsafe { Ignite_GameViewport_HasPrimaryCamera() }
    }

    /// Selects whether the game viewport renders through the primary camera.
    pub fn set_use_primary_camera(&self, enabled: bool) {
        if self.initialized {
            unsafe { Ignite_GameViewport_SetUsePrimaryCamera(enabled) };
        }
    }

    /// Reports whether the game viewport uses the primary camera.
    pub fn get_use_primary_camera(&self) -> bool {
        self.initialized && unsafe { Ignite_GameViewport_GetUsePrimaryCamera() }
    }

    /// Returns primary-camera settings for the game viewport.
    pub fn primary_camera_info_json(&self) -> serde_json::Value {
        cstr_to_string(unsafe { Ignite_GameViewport_GetPrimaryCameraInfoJson() })
            .and_then(|s| serde_json::from_str(&s).ok())
            .unwrap_or_else(|| serde_json::json!({}))
    }

    /// Activates or deactivates native game-viewport rendering.
    pub fn game_viewport_set_active(&self, active: bool) {
        if self.initialized {
            unsafe { Ignite_GameViewport_SetActive(active) };
        }
    }

    /// Resizes the game viewport's render surface.
    pub fn game_viewport_resize(&self, width: u32, height: u32) {
        if self.initialized {
            unsafe { Ignite_GameViewport_Resize(width.max(32), height.max(32)) };
        }
    }

    /// Updates only the game viewport camera projection without reallocating GPU textures.
    pub fn game_viewport_resize_camera(&self, width: u32, height: u32) {
        if self.initialized {
            unsafe { Ignite_GameViewport_ResizeCamera(width.max(32), height.max(32)) };
        }
    }

    /// Returns the shared render surface for the game viewport, if available.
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
    /// Returns scene-render settings as JSON for the renderer panel.
    pub fn render_settings_json(&self) -> serde_json::Value {
        cstr_to_string(unsafe { Ignite_SceneRenderer_GetSettingsJson() })
            .and_then(|s| serde_json::from_str(&s).ok())
            .unwrap_or_else(|| serde_json::json!({}))
    }

    /// Applies scene-render settings supplied by the editor UI.
    pub fn set_render_settings_json(&self, v: &serde_json::Value) -> bool {
        let Ok(c_str) = CString::new(v.to_string()) else {
            return false;
        };
        self.initialized && unsafe { Ignite_SceneRenderer_SetSettingsJson(c_str.as_ptr()) }
    }

    /// Applies a graphics scalability preset to the active scene.
    pub fn apply_scalability_preset(&self, level: i32) -> bool {
        self.initialized && unsafe { Ignite_SceneRenderer_ApplyScalabilityPreset(level) }
    }

    /// Returns renderer timing and diagnostic statistics as JSON.
    pub fn renderer_stats_json(&self) -> serde_json::Value {
        cstr_to_string(unsafe { Ignite_SceneRenderer_GetStatsJson() })
            .and_then(|s| serde_json::from_str(&s).ok())
            .unwrap_or_else(|| serde_json::json!({}))
    }

    /// Lists shader assets exposed by the native renderer.
    pub fn shader_list_json(&self) -> Vec<serde_json::Value> {
        cstr_to_string(unsafe { Ignite_Shader_ListJson() })
            .and_then(|s| serde_json::from_str(&s).ok())
            .unwrap_or_default()
    }

    /// Requests recompilation of one shader by name or path.
    pub fn recompile_shader(&self, name_or_path: &str) -> bool {
        let Ok(c_str) = CString::new(name_or_path) else {
            return false;
        };
        self.initialized && unsafe { Ignite_Shader_Recompile(c_str.as_ptr()) }
    }

    /// Requests recompilation of all known shaders and returns the native result.
    pub fn recompile_all_shaders(&self) -> i32 {
        if self.initialized {
            unsafe { Ignite_Shader_RecompileAll() }
        } else {
            0
        }
    }

    /// Starts baking global-illumination data for the current scene.
    pub fn start_gi_bake(&self) -> bool {
        self.initialized && unsafe { Ignite_GI_StartBake() }
    }

    /// Starts baking reflection probes in the current scene.
    pub fn bake_reflection_probes(&self) -> bool {
        self.initialized && unsafe { Ignite_GI_BakeReflectionProbes() }
    }

    /// Clears baked GI and probe data from the current scene.
    pub fn clear_gi_baked_data(&self) -> bool {
        self.initialized && unsafe { Ignite_GI_ClearBakedData() }
    }

    /// Requests cancellation of the active GI bake.
    pub fn cancel_gi_bake(&self) {
        if self.initialized {
            unsafe { Ignite_GI_CancelBake() };
        }
    }

    /// Returns the current GI bake state and progress as JSON.
    pub fn gi_status_json(&self) -> serde_json::Value {
        cstr_to_string(unsafe { Ignite_GI_GetStatusJson() })
            .and_then(|s| serde_json::from_str(&s).ok())
            .unwrap_or_else(|| serde_json::json!({}))
    }

    /// Returns the most recently calculated engine frame rate.
    pub fn last_fps(&self) -> f32 {
        if self.initialized {
            unsafe { Ignite_Engine_GetLastFPS() }
        } else {
            0.0
        }
    }

    // ======================================
    // M5 Project Settings, Asset Registry, Network & Undo History
    // ======================================
    /// Reads project settings exposed by the native engine.
    pub fn project_settings_json(&self) -> serde_json::Value {
        cstr_to_string(unsafe { Ignite_Project_GetSettingsJson() })
            .and_then(|s| serde_json::from_str(&s).ok())
            .unwrap_or_else(|| serde_json::json!({}))
    }

    /// Applies project settings supplied by the editor UI.
    pub fn set_project_settings_json(&self, v: &serde_json::Value) -> bool {
        let Ok(c_str) = CString::new(v.to_string()) else {
            return false;
        };
        self.initialized && unsafe { Ignite_Project_SetSettingsJson(c_str.as_ptr()) }
    }

    /// Sets the project's default scene asset handle.
    pub fn set_default_scene(&self, handle: u64) -> bool {
        self.initialized && unsafe { Ignite_Project_SetDefaultScene(handle) }
    }

    /// Marks cached asset registry data stale so it will be refreshed.
    pub fn invalidate_asset_registry_cache(&self) {
        self.asset_registry_cache.borrow_mut().valid = false;
    }

    /// Refreshes the editor cache when the native asset registry changes.
    pub fn sync_asset_registry_if_revision_changed(&self) -> bool {
        if let Some(m) = &self.mock {
            let revision = m.borrow().scene_revision;
            let mut cache = self.asset_registry_cache.borrow_mut();
            if !cache.valid || cache.last_revision != revision {
                cache.valid = false;
                return true;
            }
            return false;
        }
        if !self.initialized {
            return false;
        }
        let revision = unsafe { Ignite_AssetManager_GetAssetRegistryRevision() };
        let mut cache = self.asset_registry_cache.borrow_mut();
        if !cache.valid || cache.last_revision != revision {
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
        if let Some(m) = &self.mock {
            let st = m.borrow();
            self.asset_registry_cache
                .borrow_mut()
                .populate_from_entries(st.assets.clone(), st.scene_revision);
            return;
        }
        let (revision, entries) = if self.initialized {
            read_asset_registry_snapshot().unwrap_or_default()
        } else {
            (0, Vec::new())
        };
        self.asset_registry_cache
            .borrow_mut()
            .populate_from_entries(entries, revision);
    }

    /// Returns cached asset metadata, synchronizing it with native state first.
    pub fn asset_registry_entries(&self) -> Vec<AssetRegistryEntry> {
        self.ensure_asset_registry_cache();
        self.asset_registry_cache.borrow().entries.clone()
    }

    /// Returns `(relative_path, asset_type)` for a known AssetHandle in the AssetRegistry.
    /// Returns an asset's path and type for its registry handle.
    pub fn asset_info_by_handle(&self, handle: u64) -> Option<(String, String)> {
        if handle == 0 {
            return None;
        }
        self.ensure_asset_registry_cache();
        self.asset_registry_cache.borrow().info_by_handle(handle)
    }

    /// Returns a display name derived from registered asset metadata.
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
    /// Resolves a disk path to an asset handle and registered asset type.
    pub fn asset_handle_by_path(&self, disk_path: &str) -> Option<(u64, String)> {
        let norm_input = disk_path.replace('\\', "/").to_ascii_lowercase();
        let asset_root = self
            .project_asset_directory()
            .or_else(|| self.project_directory().map(|p| format!("{p}/Assets")))
            .map(|r| {
                r.replace('\\', "/")
                    .trim_end_matches('/')
                    .to_ascii_lowercase()
            });
        let proj_root = self.project_directory().map(|r| {
            r.replace('\\', "/")
                .trim_end_matches('/')
                .to_ascii_lowercase()
        });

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
    /// Returns the absolute on-disk path for a project asset handle.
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

    /// Returns network connection and simulation statistics as JSON.
    pub fn network_stats_json(&self) -> serde_json::Value {
        cstr_to_string(unsafe { Ignite_Network_GetStatsJson() })
            .and_then(|s| serde_json::from_str(&s).ok())
            .unwrap_or_else(|| serde_json::json!({}))
    }

    /// Returns the current network chat history as JSON entries.
    pub fn network_chat_json(&self) -> Vec<serde_json::Value> {
        cstr_to_string(unsafe { Ignite_Network_GetChatJson() })
            .and_then(|s| serde_json::from_str(&s).ok())
            .unwrap_or_default()
    }

    /// Connects the multiplayer client to a host and port.
    pub fn network_connect(&self, host: &str, port: u16) -> bool {
        let Ok(c_host) = CString::new(host) else {
            return false;
        };
        self.initialized && unsafe { Ignite_Network_Connect(c_host.as_ptr(), port) }
    }

    /// Disconnects the multiplayer client from its current server.
    pub fn network_disconnect(&self) {
        if self.initialized {
            unsafe { Ignite_Network_Disconnect() };
        }
    }

    /// Starts a multiplayer server listening on the requested port.
    pub fn network_start_server(&self, port: u16) -> bool {
        self.initialized && unsafe { Ignite_Network_StartServer(port) }
    }

    /// Stops the currently running multiplayer server.
    pub fn network_stop_server(&self) {
        if self.initialized {
            unsafe { Ignite_Network_StopServer() };
        }
    }

    /// Sends a chat message through the active network session.
    pub fn network_send_chat(&self, msg: &str) -> bool {
        let Ok(c_msg) = CString::new(msg) else {
            return false;
        };
        self.initialized && unsafe { Ignite_Network_SendChat(c_msg.as_ptr()) }
    }

    /// Configures simulated latency, packet loss, and jitter for testing.
    pub fn network_set_simulation(&self, latency_ms: f32, loss_pct: f32, jitter_ms: f32) -> bool {
        self.initialized && unsafe { Ignite_Network_SetSimulation(latency_ms, loss_pct, jitter_ms) }
    }

    /// Returns the current undo/redo history summary as JSON.
    pub fn undo_history_json(&self) -> serde_json::Value {
        cstr_to_string(unsafe { Ignite_Editor_GetUndoHistoryJson() })
            .and_then(|s| serde_json::from_str(&s).ok())
            .unwrap_or_else(|| serde_json::json!({}))
    }

    // ======================================
    // M6 Thumbnails, Asset CRUD & Importer
    // ======================================
    /// Reads a generated thumbnail as width, height, and RGBA8 bytes.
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

    /// Creates an asset of the requested type and returns its registry handle.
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

    /// Duplicates a project asset and returns the new asset handle.
    pub fn duplicate_asset(&self, handle: u64) -> Option<u64> {
        let h = unsafe { Ignite_Asset_Duplicate(handle) };
        if h != 0 {
            self.invalidate_asset_registry_cache();
            Some(h)
        } else {
            None
        }
    }

    /// Deletes the asset associated with a registry handle.
    pub fn delete_asset(&self, handle: u64) -> bool {
        let ok = self.initialized && unsafe { Ignite_Asset_Delete(handle) };
        if ok {
            self.invalidate_asset_registry_cache();
        }
        ok
    }

    /// Renames a project asset without changing its registry handle.
    pub fn rename_asset(&self, handle: u64, new_name: &str) -> bool {
        let Ok(c_name) = CString::new(new_name) else {
            return false;
        };
        let ok = self.initialized && unsafe { Ignite_Asset_Rename(handle, c_name.as_ptr()) };
        if ok {
            self.invalidate_asset_registry_cache();
        }
        ok
    }

    /// Moves a project asset into another asset directory.
    pub fn move_asset(&self, handle: u64, dest_dir: &str) -> bool {
        let Ok(c_dir) = CString::new(dest_dir) else {
            return false;
        };
        let ok = self.initialized && unsafe { Ignite_Asset_Move(handle, c_dir.as_ptr()) };
        if ok {
            self.invalidate_asset_registry_cache();
        }
        ok
    }

    /// Renames a project asset file or directory while preserving all registry handles.
    pub fn rename_path(&self, old_path: &std::path::Path, new_path: &std::path::Path) -> bool {
        let (Ok(c_old), Ok(c_new)) = (
            CString::new(old_path.to_string_lossy().as_bytes()),
            CString::new(new_path.to_string_lossy().as_bytes()),
        ) else {
            return false;
        };
        let ok = self.initialized && unsafe { Ignite_Asset_RenamePath(c_old.as_ptr(), c_new.as_ptr()) };
        if ok {
            self.invalidate_asset_registry_cache();
        }
        ok
    }

    /// Resets the shared thumbnail cache frame budget (called once per thumbnail poll tick).
    pub fn begin_thumbnail_frame(&self, budget: usize) {
        self.thumbnails.borrow_mut().begin_frame(budget);
    }

    /// Returns a cached GPU thumbnail or polls the native engine within the shared frame budget.
    pub fn get_or_poll_thumbnail(
        &self,
        handle: u64,
    ) -> Option<std::sync::Arc<gpui::RenderImage>> {
        if handle == 0 {
            return None;
        }
        if self.mock.is_some() {
            return self.thumbnails.borrow().get_cached(handle);
        }
        self.thumbnails
            .borrow_mut()
            .poll_with(handle, |h| self.get_thumbnail_rgba(h))
    }

    /// Reports whether the shared thumbnail cache still has pending entries.
    pub fn has_pending_thumbnails(&self) -> bool {
        self.thumbnails.borrow().has_pending()
    }

    /// Invalidates a cached thumbnail so it refreshes on the next poll.
    pub fn invalidate_thumbnail(&self, handle: u64) {
        self.thumbnails.borrow_mut().invalidate(handle);
    }

    /// Clears all cached thumbnails (e.g., on project close or switch).
    pub fn clear_thumbnails(&self) {
        self.thumbnails.borrow_mut().clear();
    }

    /// Reports whether the active scene has unsaved modifications.
    pub fn scene_is_dirty(&self) -> bool {
        if let Some(m) = &self.mock {
            return m
                .borrow()
                .dirty_items
                .iter()
                .any(|d| d.kind == crate::ui::unsaved_assets::UnsavedKind::Scene);
        }
        self.initialized && unsafe { Ignite_Scene_IsDirty() }
    }

    /// Returns all currently unsaved scenes, projects, assets, and hosted editors.
    pub fn dirty_assets_list(&self) -> Vec<crate::ui::unsaved_assets::UnsavedItem> {
        if let Some(m) = &self.mock {
            return m.borrow().dirty_items.clone();
        }
        if !self.initialized {
            return Vec::new();
        }
        let Some(json_str) = cstr_to_string(unsafe { Ignite_Assets_GetDirtyListJson() }) else {
            return Vec::new();
        };
        let Ok(serde_json::Value::Array(arr)) = serde_json::from_str(&json_str) else {
            return Vec::new();
        };
        arr.into_iter()
            .filter_map(|v| {
                let obj = v.as_object()?;
                Some(crate::ui::unsaved_assets::UnsavedItem {
                    handle: obj.get("handle").and_then(|x| x.as_u64()).unwrap_or(0),
                    name: obj
                        .get("name")
                        .and_then(|x| x.as_str())
                        .unwrap_or("Untitled")
                        .to_string(),
                    asset_type: obj
                        .get("type")
                        .and_then(|x| x.as_str())
                        .unwrap_or("Asset")
                        .to_string(),
                    path: obj
                        .get("path")
                        .and_then(|x| x.as_str())
                        .unwrap_or("")
                        .to_string(),
                    kind: crate::ui::unsaved_assets::UnsavedKind::from_json(
                        obj.get("kind").and_then(|x| x.as_str()).unwrap_or("asset"),
                    ),
                })
            })
            .collect()
    }

    /// Saves the specified dirty handles (and optionally active scene/project).
    pub fn save_dirty_assets(
        &self,
        handles: &[u64],
        save_scene: bool,
        save_project: bool,
    ) -> bool {
        if let Some(m) = &self.mock {
            let mut st = m.borrow_mut();
            st.dirty_items.retain(|d| match d.kind {
                crate::ui::unsaved_assets::UnsavedKind::Scene => !save_scene,
                crate::ui::unsaved_assets::UnsavedKind::Project => !save_project,
                _ => !handles.contains(&d.handle),
            });
            return true;
        }
        if !self.initialized {
            return false;
        }
        unsafe {
            Ignite_Assets_SaveHandles(
                if handles.is_empty() {
                    std::ptr::null()
                } else {
                    handles.as_ptr()
                },
                handles.len() as u32,
                save_scene,
                save_project,
            )
        }
    }

    /// Clears dirty flags for the specified handles (and optionally active scene/project).
    pub fn discard_dirty_assets(
        &self,
        handles: &[u64],
        discard_scene: bool,
        discard_project: bool,
    ) -> bool {
        if let Some(m) = &self.mock {
            let mut st = m.borrow_mut();
            st.dirty_items.retain(|d| match d.kind {
                crate::ui::unsaved_assets::UnsavedKind::Scene => !discard_scene,
                crate::ui::unsaved_assets::UnsavedKind::Project => !discard_project,
                _ => !handles.contains(&d.handle),
            });
            return true;
        }
        if !self.initialized {
            return false;
        }
        unsafe {
            Ignite_Assets_DiscardHandles(
                if handles.is_empty() {
                    std::ptr::null()
                } else {
                    handles.as_ptr()
                },
                handles.len() as u32,
                discard_scene,
                discard_project,
            )
        }
    }

    /// Reimports an asset from its original source.
    pub fn reimport_asset(&self, handle: u64) -> bool {
        let ok = self.initialized && unsafe { Ignite_Asset_Reimport(handle) };
        if ok {
            self.invalidate_asset_registry_cache();
            self.invalidate_thumbnail(handle);
        }
        ok
    }

    /// Queries common/mixed editable properties across a batch of asset handles.
    pub fn get_batch_asset_properties(&self, handles: &[u64]) -> serde_json::Value {
        if !self.initialized || handles.is_empty() {
            return serde_json::json!({
                "assetType": "Empty",
                "count": handles.len(),
                "validCount": 0,
                "assets": [],
                "common": {},
                "mixed": [],
                "sample": {}
            });
        }
        let ptr = unsafe {
            Ignite_Asset_GetBatchPropertiesJson(handles.as_ptr(), handles.len() as std::ffi::c_int)
        };
        if ptr.is_null() {
            return serde_json::Value::Object(serde_json::Map::new());
        }
        let s = unsafe { CStr::from_ptr(ptr).to_string_lossy().into_owned() };
        serde_json::from_str(&s).unwrap_or_else(|_| serde_json::Value::Object(serde_json::Map::new()))
    }

    /// Applies a JSON property patch to a batch of assets and optionally saves each to disk.
    pub fn batch_patch_assets(
        &self,
        handles: &[u64],
        patch: &serde_json::Value,
        save_to_disk: bool,
    ) -> i32 {
        if !self.initialized || handles.is_empty() {
            return 0;
        }
        let Ok(c_patch) = CString::new(patch.to_string()) else {
            return 0;
        };
        let count = unsafe {
            Ignite_Asset_BatchPatchAndSave(
                handles.as_ptr(),
                handles.len() as std::ffi::c_int,
                c_patch.as_ptr(),
                save_to_disk,
            )
        };
        if count > 0 {
            self.invalidate_asset_registry_cache();
            for &h in handles {
                self.invalidate_thumbnail(h);
            }
        }
        count
    }

    /// Scans registered assets and the active scene for references to any of `handles`.
    pub fn find_asset_references(&self, handles: &[u64]) -> serde_json::Value {
        if !self.initialized || handles.is_empty() {
            return serde_json::json!({ "totalReferences": 0, "items": [] });
        }
        let ptr = unsafe {
            Ignite_Asset_FindReferencesJson(handles.as_ptr(), handles.len() as std::ffi::c_int)
        };
        if ptr.is_null() {
            return serde_json::json!({ "totalReferences": 0, "items": [] });
        }
        let s = unsafe { CStr::from_ptr(ptr).to_string_lossy().into_owned() };
        serde_json::from_str(&s)
            .unwrap_or_else(|_| serde_json::json!({ "totalReferences": 0, "items": [] }))
    }

    /// Creates a directory beneath the project asset root.
    pub fn create_asset_folder(&self, parent_dir: &str, name: &str) -> bool {
        let Ok(c_parent) = CString::new(parent_dir) else {
            return false;
        };
        let Ok(c_name) = CString::new(name) else {
            return false;
        };
        let ok = self.initialized
            && unsafe { Ignite_Asset_CreateFolder(c_parent.as_ptr(), c_name.as_ptr()) };
        if ok {
            self.invalidate_asset_registry_cache();
        }
        ok
    }

    /// Deletes an empty project asset folder.
    pub fn delete_asset_folder(&self, folder_path: &str) -> bool {
        let Ok(c_path) = CString::new(folder_path) else {
            return false;
        };
        let ok = self.initialized && unsafe { Ignite_Asset_DeleteFolder(c_path.as_ptr()) };
        if ok {
            self.invalidate_asset_registry_cache();
        }
        ok
    }

    /// Thread-safe mesh inspection safe to call from a background worker without borrowing `EngineBridge`.
    pub fn inspect_mesh_file_owned(filepath: &str) -> serde_json::Value {
        let Ok(c_path) = CString::new(filepath) else {
            return serde_json::json!({});
        };
        let raw = unsafe { Ignite_Importer_InspectFileOwned(c_path.as_ptr()) };
        if raw.is_null() {
            return serde_json::json!({});
        }
        let parsed = unsafe { CStr::from_ptr(raw) }
            .to_str()
            .ok()
            .and_then(|s| serde_json::from_str(s).ok())
            .unwrap_or_else(|| serde_json::json!({}));
        unsafe { Ignite_FreeString(raw) };
        parsed
    }

    /// Asynchronously imports a texture file into `dest_dir` on `AssetWorker`.
    pub fn import_texture_file_async(&self, source_path: &str, dest_dir: &str) -> bool {
        if self.mock.is_some() {
            return true;
        }
        let Ok(c_src) = CString::new(source_path) else {
            return false;
        };
        let Ok(c_dst) = CString::new(dest_dir) else {
            return false;
        };
        let ok = self.initialized
            && unsafe { Ignite_Importer_ImportTextureAsync(c_src.as_ptr(), c_dst.as_ptr()) };
        if ok {
            self.invalidate_asset_registry_cache();
        }
        ok
    }

    /// Asynchronously imports any supported asset file into `dest_dir` on `AssetWorker`.
    pub fn import_asset_file_async(&self, source_path: &str, dest_dir: &str) -> bool {
        if self.mock.is_some() {
            return true;
        }
        let Ok(c_src) = CString::new(source_path) else {
            return false;
        };
        let Ok(c_dst) = CString::new(dest_dir) else {
            return false;
        };
        let ok = self.initialized
            && unsafe { Ignite_Importer_ImportAssetAsync(c_src.as_ptr(), c_dst.as_ptr()) };
        if ok {
            self.invalidate_asset_registry_cache();
        }
        ok
    }

    /// Reads import metadata for an external mesh file.
    pub fn inspect_mesh_file(&self, filepath: &str) -> serde_json::Value {
        let Ok(c_path) = CString::new(filepath) else {
            return serde_json::json!({});
        };
        cstr_to_string(unsafe { Ignite_Importer_InspectFile(c_path.as_ptr()) })
            .and_then(|s| serde_json::from_str(&s).ok())
            .unwrap_or_else(|| serde_json::json!({}))
    }

    /// Imports a mesh file using the supplied options into a project directory.
    pub fn import_mesh_file(
        &self,
        source_path: &str,
        dest_dir: &str,
        options: &serde_json::Value,
    ) -> bool {
        let Ok(c_src) = CString::new(source_path) else {
            return false;
        };
        let Ok(c_dst) = CString::new(dest_dir) else {
            return false;
        };
        let Ok(c_opts) = CString::new(options.to_string()) else {
            return false;
        };
        let ok = self.initialized
            && unsafe {
                Ignite_Importer_ImportMesh(c_src.as_ptr(), c_dst.as_ptr(), c_opts.as_ptr())
            };
        if ok {
            self.invalidate_asset_registry_cache();
        }
        ok
    }

    /// Asynchronously imports an external mesh file on `AssetWorker`.
    pub fn import_mesh_file_async(
        &self,
        source_path: &str,
        dest_dir: &str,
        options: &serde_json::Value,
    ) -> bool {
        if self.mock.is_some() {
            return true;
        }
        let Ok(c_src) = CString::new(source_path) else {
            return false;
        };
        let Ok(c_dst) = CString::new(dest_dir) else {
            return false;
        };
        let Ok(c_opts) = CString::new(options.to_string()) else {
            return false;
        };
        let ok = self.initialized
            && unsafe {
                Ignite_Importer_ImportMeshAsync(c_src.as_ptr(), c_dst.as_ptr(), c_opts.as_ptr())
            };
        if ok {
            self.invalidate_asset_registry_cache();
        }
        ok
    }

    // ======================================
    // M7 Generic Component Inspector
    // ======================================
    /// Returns the current revision of cached component data.
    pub fn component_cache_epoch(&self) -> u64 {
        self.component_cache_epoch.get()
    }

    /// Marks the cached scene hierarchy as needing a fresh native snapshot.
    pub fn mark_hierarchy_dirty(&self) {
        self.hierarchy_dirty.set(true);
    }

    /// Clears and returns the hierarchy-dirty flag.
    pub fn take_hierarchy_dirty(&self) -> bool {
        self.hierarchy_dirty.replace(false)
    }

    fn bump_component_cache_epoch(&self) {
        self.component_cache_epoch
            .set(self.component_cache_epoch.get().wrapping_add(1));
    }

    /// Reports whether an entity has a component of the requested native type.
    pub fn has_component(&self, uuid: u64, comp_type: i32) -> bool {
        if let Some(m) = &self.mock {
            return m.borrow().components.contains_key(&(uuid, comp_type));
        }
        self.initialized && unsafe { Ignite_Entity_HasComponent(uuid, comp_type) }
    }

    /// Reads an entity component's editable state as JSON.
    pub fn component_get_json(&self, uuid: u64, comp_type: i32) -> serde_json::Value {
        if let Some(m) = &self.mock {
            return m
                .borrow()
                .components
                .get(&(uuid, comp_type))
                .cloned()
                .unwrap_or_else(|| serde_json::json!({}));
        }
        cstr_to_string(unsafe { Ignite_Component_GetJson(uuid, comp_type) })
            .and_then(|s| serde_json::from_str(&s).ok())
            .unwrap_or_else(|| serde_json::json!({}))
    }

    /// Replaces editable component state from a JSON value.
    pub fn component_set_json(&self, uuid: u64, comp_type: i32, value: &serde_json::Value) -> bool {
        if let Some(m) = &self.mock {
            let ok = m
                .borrow_mut()
                .merge_component_json(uuid, comp_type, value);
            if ok {
                self.bump_component_cache_epoch();
                self.mark_hierarchy_dirty();
            }
            return ok;
        }
        let Ok(c_json) = CString::new(value.to_string()) else {
            return false;
        };
        let ok = self.initialized
            && unsafe { Ignite_Component_SetJson(uuid, comp_type, c_json.as_ptr()) };
        if ok {
            self.bump_component_cache_epoch();
            self.mark_hierarchy_dirty();
        }
        ok
    }

    /// Invokes a component-specific action with a JSON argument.
    pub fn component_action(
        &self,
        uuid: u64,
        comp_type: i32,
        action: &str,
        arg: &serde_json::Value,
    ) -> bool {
        if let Some(m) = &self.mock {
            m.borrow_mut()
                .recorded_actions
                .push((uuid, comp_type, action.to_string(), arg.clone()));
            self.bump_component_cache_epoch();
            return true;
        }
        let Ok(c_act) = CString::new(action) else {
            return false;
        };
        let Ok(c_arg) = CString::new(arg.to_string()) else {
            return false;
        };
        let ok = self.initialized
            && unsafe { Ignite_Component_Action(uuid, comp_type, c_act.as_ptr(), c_arg.as_ptr()) };
        if ok {
            self.bump_component_cache_epoch();
        }
        ok
    }

    /// Returns the list of discovered C# entity script class names.
    pub fn script_class_list(&self) -> Vec<String> {
        if let Some(m) = &self.mock {
            return m.borrow().script_classes.clone();
        }
        if !self.initialized {
            return Vec::new();
        }
        cstr_to_string(unsafe { Ignite_Script_GetClassListJson() })
            .and_then(|s| serde_json::from_str::<Vec<String>>(&s).ok())
            .unwrap_or_default()
    }

    // ======================================
    // M8/M9 Hosted Asset Editors
    // ======================================
    /// Opens native editor state for an asset handle.
    pub fn asset_editor_open(&self, handle: u64) -> bool {
        self.initialized && unsafe { Ignite_AssetEditor_Open(handle) }
    }

    /// Closes an asset editor and optionally saves its pending changes.
    pub fn asset_editor_close(&self, handle: u64, save: bool) -> bool {
        self.initialized && unsafe { Ignite_AssetEditor_Close(handle, save) }
    }

    /// Returns a monotonic counter incremented whenever asset-editor state mutates.
    pub fn asset_editor_state_epoch(&self) -> u64 {
        self.asset_editor_state_epoch.get()
    }

    fn bump_asset_editor_state_epoch(&self) {
        self.asset_editor_state_epoch
            .set(self.asset_editor_state_epoch.get().wrapping_add(1));
    }

    /// Saves the current state of one asset editor.
    pub fn asset_editor_save(&self, handle: u64) -> bool {
        let ok = self.initialized && unsafe { Ignite_AssetEditor_Save(handle) };
        if ok {
            self.bump_asset_editor_state_epoch();
        }
        ok
    }

    /// Reads an asset editor's state and metadata as JSON.
    pub fn asset_editor_state_json(&self, handle: u64) -> serde_json::Value {
        cstr_to_string(unsafe { Ignite_AssetEditor_GetStateJson(handle) })
            .and_then(|s| serde_json::from_str(&s).ok())
            .unwrap_or_else(|| serde_json::json!({}))
    }

    /// Fetches per-bone animation keyframe/curve tracks JSON on demand.
    pub fn asset_editor_animation_tracks_json(&self, handle: u64) -> serde_json::Value {
        if !self.initialized {
            return serde_json::json!({});
        }
        cstr_to_string(unsafe { Ignite_AssetEditor_GetAnimationTracksJson(handle) })
            .and_then(|s| serde_json::from_str(&s).ok())
            .unwrap_or_else(|| serde_json::json!({}))
    }

    /// Replaces an asset editor's state from JSON.
    pub fn asset_editor_set_state_json(&self, handle: u64, value: &serde_json::Value) -> bool {
        let Ok(c_json) = CString::new(value.to_string()) else {
            return false;
        };
        let ok = self.initialized
            && unsafe { Ignite_AssetEditor_SetStateJson(handle, c_json.as_ptr()) };
        if ok {
            self.bump_asset_editor_state_epoch();
        }
        ok
    }

    /// Runs a named asset-editor operation with its JSON payload.
    pub fn asset_editor_action(
        &self,
        handle: u64,
        action: &str,
        payload: &serde_json::Value,
    ) -> bool {
        let Ok(c_act) = CString::new(action) else {
            return false;
        };
        let Ok(c_pay) = CString::new(payload.to_string()) else {
            return false;
        };
        let ok = self.initialized
            && unsafe { Ignite_AssetEditor_Action(handle, c_act.as_ptr(), c_pay.as_ptr()) };
        if ok {
            self.bump_asset_editor_state_epoch();
        }
        ok
    }

    /// Undoes the most recent asset-specific editor operation.
    pub fn asset_editor_undo(&self, handle: u64) -> bool {
        let ok = self.initialized && unsafe { Ignite_AssetEditor_Undo(handle) };
        if ok {
            self.bump_asset_editor_state_epoch();
        }
        ok
    }

    /// Redoes the most recently undone asset-editor operation.
    pub fn asset_editor_redo(&self, handle: u64) -> bool {
        let ok = self.initialized && unsafe { Ignite_AssetEditor_Redo(handle) };
        if ok {
            self.bump_asset_editor_state_epoch();
        }
        ok
    }

    /// Returns undo/redo availability and labels for one asset editor.
    pub fn asset_editor_undo_info_json(&self, handle: u64) -> serde_json::Value {
        cstr_to_string(unsafe { Ignite_AssetEditor_GetUndoInfoJson(handle) })
            .and_then(|s| serde_json::from_str(&s).ok())
            .unwrap_or_else(|| serde_json::json!({}))
    }

    /// Resizes the native preview surface for one edited asset.
    pub fn asset_editor_resize_preview(&self, handle: u64, width: u32, height: u32) {
        if self.initialized {
            unsafe { Ignite_AssetEditor_ResizePreview(handle, width.max(64), height.max(64)) };
        }
    }

    /// Returns the current shared preview surface for an asset editor.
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

    /// Sets whether a hosted asset editor preview is visible and should render.
    pub fn asset_editor_set_active(&self, handle: u64, active: bool) {
        if self.initialized { unsafe { Ignite_AssetEditor_SetActive(handle, active) }; }
    }

    /// Opens the isolated RmlUi Live Studio preview session.
    pub fn ui_studio_open(&self) -> bool {
        self.initialized && unsafe { Ignite_UIStudio_Open() }
    }

    /// Closes the isolated RmlUi Live Studio preview session.
    pub fn ui_studio_close(&self) {
        if self.initialized { unsafe { Ignite_UIStudio_Close() }; }
    }

    /// Sets whether the RmlUi Live Studio preview is visible and should render.
    pub fn ui_studio_set_active(&self, active: bool) {
        if self.initialized { unsafe { Ignite_UIStudio_SetActive(active) }; }
    }

    /// Pushes in-memory HTML/RML and CSS/RCSS sources to the live studio preview.
    pub fn ui_studio_set_sources(&self, rml: &str, rcss: &str, base_dir: &str, doc_path: &str) {
        if !self.initialized { return; }
        let c_rml = CString::new(rml).unwrap_or_default();
        let c_rcss = CString::new(rcss).unwrap_or_default();
        let c_base = CString::new(base_dir).unwrap_or_default();
        let c_doc = CString::new(doc_path).unwrap_or_default();
        unsafe { Ignite_UIStudio_SetSources(c_rml.as_ptr(), c_rcss.as_ptr(), c_base.as_ptr(), c_doc.as_ptr()); }
    }

    /// Applies resolution/DPI/scale/backdrop/debugger settings to the live studio preview.
    pub fn ui_studio_set_settings_json(&self, json: &serde_json::Value) {
        if !self.initialized { return; }
        if let Ok(c_json) = CString::new(json.to_string()) {
            unsafe { Ignite_UIStudio_SetSettingsJson(c_json.as_ptr()) };
        }
    }

    /// Returns the live studio shared surface (aux surface id = 2).
    pub fn ui_studio_shared_surface(&self) -> Option<WindowsSharedSurface> {
        if !self.initialized { return None; }
        let mut info = IgniteSharedSurfaceInfo::default();
        if unsafe { Ignite_UIStudio_GetSharedSurfaceInfo(&mut info) } && !info.sharedTextureHandle.is_null() {
            Some(WindowsSharedSurface {
                texture_handle: info.sharedTextureHandle as usize,
                fence_handle: info.sharedFenceHandle as usize,
                fence_value: info.fenceValue,
                generation: info.surfaceGeneration,
                width: info.width,
                height: info.height,
            })
        } else { None }
    }

    /// Forwards hover/move pointer coordinates into the live studio preview.
    pub fn ui_studio_inject_mouse_move(&self, x: f32, y: f32, hovered: bool) {
        if self.initialized { unsafe { Ignite_UIStudio_InjectMouseMove(x, y, hovered) }; }
    }

    /// Forwards a mouse button event into the live studio preview.
    pub fn ui_studio_inject_mouse_button(&self, rml_btn: i32, down: bool, x: f32, y: f32) -> bool {
        self.initialized && unsafe { Ignite_UIStudio_InjectMouseButton(rml_btn, down, x, y) }
    }

    /// Forwards mouse wheel deltas into the live studio preview.
    pub fn ui_studio_inject_mouse_wheel(&self, dx: f32, dy: f32) -> bool {
        self.initialized && unsafe { Ignite_UIStudio_InjectMouseWheel(dx, dy) }
    }

    /// Picks the RmlUi element under `(x, y)` in preview pixels.
    pub fn ui_studio_pick_element_json(&self, x: f32, y: f32) -> serde_json::Value {
        if !self.initialized { return serde_json::json!({ "found": false }); }
        cstr_to_string(unsafe { Ignite_UIStudio_PickElementJson(x, y) })
            .and_then(|s| serde_json::from_str(&s).ok())
            .unwrap_or_else(|| serde_json::json!({ "found": false }))
    }

    /// Returns the live studio DOM tree JSON.
    pub fn ui_studio_dom_tree_json(&self) -> serde_json::Value {
        if !self.initialized { return serde_json::json!([]); }
        cstr_to_string(unsafe { Ignite_UIStudio_GetDomTreeJson() })
            .and_then(|s| serde_json::from_str(&s).ok())
            .unwrap_or_else(|| serde_json::json!([]))
    }

    /// Returns the live studio reload diagnostics JSON.
    pub fn ui_studio_diagnostics_json(&self) -> serde_json::Value {
        if !self.initialized { return serde_json::json!([]); }
        cstr_to_string(unsafe { Ignite_UIStudio_GetDiagnosticsJson() })
            .and_then(|s| serde_json::from_str(&s).ok())
            .unwrap_or_else(|| serde_json::json!([]))
    }

    /// Clears captured studio diagnostics.
    pub fn ui_studio_clear_diagnostics(&self) {
        if self.initialized { unsafe { Ignite_UIStudio_ClearDiagnostics() }; }
    }

    /// Returns discovered data-model mock bindings from the active studio document.
    pub fn ui_studio_mock_bindings_json(&self) -> serde_json::Value {
        if !self.initialized { return serde_json::json!([]); }
        cstr_to_string(unsafe { Ignite_UIStudio_GetMockBindingsJson() })
            .and_then(|s| serde_json::from_str(&s).ok())
            .unwrap_or_else(|| serde_json::json!([]))
    }

    /// Updates a mock data-model binding value inside the isolated studio preview.
    pub fn ui_studio_set_mock_value(&self, payload: &serde_json::Value) {
        if !self.initialized { return; }
        if let Ok(c) = CString::new(payload.to_string()) {
            unsafe { Ignite_UIStudio_SetMockValueJson(c.as_ptr()) };
        }
    }

    /// Forwards pointer and button input to an asset's native preview viewport.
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

    /// Reads an asset texture preview as width, height, and RGBA8 bytes.
    pub fn asset_editor_get_texture_rgba(
        &self,
        handle: u64,
    ) -> Result<Option<(u32, u32, Vec<u8>)>, ()> {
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

    /// Returns high-level native engine and editor status as JSON.
    pub fn engine_status_json(&self) -> serde_json::Value {
        if !self.initialized {
            return serde_json::json!({ "status": "Idle", "progress": 0.0, "allReady": true, "workerBusy": false });
        }
        cstr_to_string(unsafe { Ignite_Editor_GetEngineStatusJson() })
            .and_then(|s| serde_json::from_str(&s).ok())
            .unwrap_or_else(|| serde_json::json!({ "status": "Ready", "progress": 0.0, "allReady": true, "workerBusy": false }))
    }

    /// Enters isolated prefab editing for the asset handle.
    pub fn prefab_enter_isolation(&mut self, handle: u64) -> bool {
        if !self.initialized || handle == 0 {
            return false;
        }
        let ok = unsafe { Ignite_Prefab_EnterIsolation(handle) };
        if ok {
            self.clear_selection_state();
        }
        ok
    }

    /// Exits prefab isolation and optionally saves its edits.
    pub fn prefab_exit_isolation(&mut self, save: bool) -> bool {
        if !self.initialized {
            return false;
        }
        let ok = unsafe { Ignite_Prefab_ExitIsolation(save) };
        if ok {
            self.clear_selection_state();
        }
        ok
    }

    /// Returns active prefab-isolation status and metadata as JSON.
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

struct AssetRegistrySnapshotGuard(*mut c_void);

impl Drop for AssetRegistrySnapshotGuard {
    fn drop(&mut self) {
        unsafe { Ignite_AssetRegistry_DestroySnapshot(self.0) };
    }
}

fn read_asset_registry_snapshot() -> Option<(u64, Vec<AssetRegistryEntry>)> {
    let snapshot = unsafe { Ignite_AssetRegistry_CreateSnapshot() };
    if snapshot.is_null() {
        return None;
    }
    let snapshot = AssetRegistrySnapshotGuard(snapshot);
    let revision = unsafe { Ignite_AssetRegistry_GetSnapshotRevision(snapshot.0) };
    let count = unsafe { Ignite_AssetRegistry_GetSnapshotCount(snapshot.0) };
    let mut entries = Vec::with_capacity(count as usize);

    for index in 0..count {
        let mut native_entry = IgniteAssetRegistryEntry::default();
        if !unsafe { Ignite_AssetRegistry_GetSnapshotEntry(snapshot.0, index, &mut native_entry) } {
            continue;
        }

        let Some(path_capacity) = (native_entry.pathLength as usize).checked_add(1) else {
            continue;
        };
        let mut path_buffer = vec![0u8; path_capacity];
        if !unsafe {
            Ignite_AssetRegistry_CopySnapshotPath(
                snapshot.0,
                index,
                path_buffer.as_mut_ptr() as *mut c_char,
                path_capacity as u32,
            )
        } {
            continue;
        }
        let path = unsafe { CStr::from_ptr(path_buffer.as_ptr() as *const c_char) }
            .to_string_lossy()
            .into_owned();
        let asset_type = IgniteAssetType::try_from(native_entry.assetType)
            .map(IgniteAssetType::as_str)
            .unwrap_or("Invalid")
            .to_string();
        entries.push(AssetRegistryEntry {
            handle: native_entry.handle,
            path,
            norm_path: String::new(),
            asset_type,
            loaded: native_entry.loaded != 0,
        });
    }

    Some((revision, entries))
}

/// Decodes a fixed-size NUL-terminated C byte buffer into a Rust `String`.
pub fn fixed_c_buf_to_string(buf: &[c_char]) -> String {
    let bytes: Vec<u8> = buf
        .iter()
        .take_while(|&&ch| ch != 0)
        .map(|&ch| ch as u8)
        .collect();
    String::from_utf8_lossy(&bytes).into_owned()
}

fn cstr_to_string(ptr: *const c_char) -> Option<String> {
    if ptr.is_null() {
        return None;
    }
    let s = unsafe { CStr::from_ptr(ptr) }
        .to_string_lossy()
        .into_owned();
    if s.is_empty() { None } else { Some(s) }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn hierarchy_entity_order_is_depth_first_and_skips_zero_ids() {
        let hierarchy: Vec<HierarchyNodeJson> = serde_json::from_value(serde_json::json!([
            {
                "rawId": 10,
                "children": [
                    { "rawId": 30 },
                    { "rawId": 40, "children": [{ "rawId": 41 }] }
                ]
            },
            { "rawId": 20 },
            { "rawId": 0 }
        ]))
        .unwrap();

        assert_eq!(hierarchy_entity_order(&hierarchy), vec![10, 30, 40, 41, 20]);
    }

    #[test]
    fn asset_registry_cache_resolves_handles_and_paths() {
        let mut cache = AssetRegistryCache::default();
        let entries = vec![
            AssetRegistryEntry {
                handle: 101,
                path: "Materials\\Wood.ixmat".to_string(),
                norm_path: String::new(),
                asset_type: "Material".to_string(),
                loaded: true,
            },
            AssetRegistryEntry {
                handle: 202,
                path: "Scenes/Main.ixscene".to_string(),
                norm_path: String::new(),
                asset_type: "Scene".to_string(),
                loaded: false,
            },
        ];
        cache.populate_from_entries(entries, 7);
        assert!(cache.valid);
        assert_eq!(cache.last_revision, 7);

        assert_eq!(
            cache.info_by_handle(101),
            Some(("Materials\\Wood.ixmat".to_string(), "Material".to_string()))
        );
        assert_eq!(cache.info_by_handle(999), None);

        assert_eq!(
            cache.handle_by_norm_paths(
                "d:/proj/assets/materials/wood.ixmat",
                Some("materials/wood.ixmat"),
                None
            ),
            Some((101, "Material".to_string()))
        );
        assert_eq!(
            cache.handle_by_norm_paths("d:/proj/assets/scenes/main.ixscene", None, None),
            Some((202, "Scene".to_string()))
        );
        assert_eq!(
            cache.handle_by_norm_paths("missing/file.png", None, None),
            None
        );
    }

    #[test]
    fn selected_entities_falls_back_to_primary_entity() {
        let mut engine = EngineBridge::new_mock(MockEngineState::default());
        engine.selection.clear();
        engine.selected_entity = Some(42);
        assert_eq!(engine.selected_entities(), vec![42]);

        engine.selected_entity = Some(0);
        assert!(engine.selected_entities().is_empty());

        engine.selection.replace([10, 20]);
        engine.selected_entity = Some(42);
        assert_eq!(engine.selected_entities(), vec![10, 20]);
    }
}
