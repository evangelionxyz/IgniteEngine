#![allow(dead_code)]

//! Serialization and persistence helpers for editor layouts and window state.

use std::path::{Path, PathBuf};

use ignite_engine_sys::IgniteCameraState;
use serde::{Deserialize, Serialize};
use serde_json::{Map, Value, json};

use crate::engine::EngineBridge;
use crate::ui::dock::EditorLayoutConfig;

#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
/// Visibility state for auxiliary editor windows.
pub struct EditorWindowsState {
    pub console: bool,
    pub network: bool,
    pub scene_renderer: bool,
    pub gameplay_viewport: bool,
}

impl Default for EditorWindowsState {
    fn default() -> Self {
        Self {
            console: true,
            network: false,
            scene_renderer: false,
            gameplay_viewport: false,
        }
    }
}

#[derive(Clone, Debug, PartialEq)]
/// Parsed window-state snapshot ready to apply to an editor session.
pub struct EditorStatesSnapshot {
    pub windows: EditorWindowsState,
    pub camera: IgniteCameraState,
    pub show_bounding_box: bool,
    pub show_physics_collider: bool,
    pub show_entity_names: bool,
}

/// Returns the user-level path used for the default editor layout, if available.
pub fn default_global_layout_path() -> Option<PathBuf> {
    if let Ok(appdata) = std::env::var("APPDATA") {
        Some(
            PathBuf::from(appdata)
                .join("IgniteEngine")
                .join("DefaultEditorLayout.ign"),
        )
    } else {
        std::env::current_dir()
            .ok()
            .map(|d| d.join("DefaultEditorLayout.ign"))
    }
}

/// Builds the project-specific path for the serialized editor layout.
pub fn project_layout_path(project_dir: &str) -> PathBuf {
    Path::new(project_dir).join("EditorLayout.ign")
}

/// Builds the project-specific path for persisted floating-window states.
pub fn project_states_path(project_dir: &str) -> PathBuf {
    Path::new(project_dir).join("EditorStates.ign")
}

/// Loads the project layout when present, otherwise falling back to defaults.
pub fn load_editor_layout(project_dir: Option<&str>) -> EditorLayoutConfig {
    let path = project_dir
        .map(project_layout_path)
        .filter(|p| p.exists())
        .or_else(|| default_global_layout_path().filter(|p| p.exists()));

    let Some(p) = path else {
        return EditorLayoutConfig::default();
    };

    match std::fs::read_to_string(&p) {
        Ok(content) => {
            let mut cfg = serde_json::from_str::<EditorLayoutConfig>(&content).unwrap_or_else(|e| {
                log::warn!("Failed to parse EditorLayout '{}': {e}", p.display());
                EditorLayoutConfig::default()
            });
            if cfg.version < 4 {
                let scripting_preset = crate::ui::dock::WorkspaceLayout::for_stage(
                    crate::ui::stage::EditorStage::Scripting,
                );
                cfg.stage_layouts
                    .insert(crate::ui::stage::EditorStage::Scripting, scripting_preset.clone());
                if cfg.active_stage == crate::ui::stage::EditorStage::Scripting {
                    if let Some(ws) = cfg.workspaces.get_mut(cfg.active_workspace) {
                        *ws = scripting_preset;
                    }
                }
                cfg.version = 4;
            }
            if cfg.version < 5 {
                let remove_ar = |ws: &mut crate::ui::dock::WorkspaceLayout| {
                    ws.root.remove_panel(crate::ui::dock::PanelId::AssetRegistry);
                    for edge in [
                        &mut ws.sidebars.left,
                        &mut ws.sidebars.right,
                        &mut ws.sidebars.bottom,
                    ] {
                        edge.remove_panel(crate::ui::dock::PanelId::AssetRegistry);
                        if edge.panels.is_empty() && edge.dock.is_none() {
                            edge.collapsed = true;
                        }
                    }
                };
                for ws in &mut cfg.workspaces {
                    remove_ar(ws);
                }
                for ws in cfg.stage_layouts.values_mut() {
                    remove_ar(ws);
                }
                cfg.version = 5;
            }
            cfg
        }
        Err(e) => {
            log::warn!("Failed to read EditorLayout '{}': {e}", p.display());
            EditorLayoutConfig::default()
        }
    }
}

/// Persists the active editor layout at project or user scope.
pub fn save_editor_layout(project_dir: Option<&str>, config: &EditorLayoutConfig) {
    let path = project_dir
        .map(project_layout_path)
        .or_else(default_global_layout_path);

    let Some(p) = path else {
        return;
    };

    if let Some(parent) = p.parent() {
        let _ = std::fs::create_dir_all(parent);
    }

    let mut sanitized = config.clone();
    for ws in &mut sanitized.workspaces {
        ws.strip_ephemeral();
    }
    for ws in sanitized.stage_layouts.values_mut() {
        ws.strip_ephemeral();
    }

    match serde_json::to_string_pretty(&sanitized) {
        Ok(json_str) => {
            if let Err(e) = std::fs::write(&p, json_str) {
                log::warn!("Failed to write EditorLayout '{}': {e}", p.display());
            }
        }
        Err(e) => log::warn!("Failed to serialize EditorLayout: {e}"),
    }
}

/// Parses `<ProjectDir>/EditorStates.ign` matching the exact C++ ImGui `EditorStates` JSON schema.
/// Parses persisted editor window states without applying them to a live engine.
pub fn parse_editor_states_str(content: &str) -> Option<EditorStatesSnapshot> {
    let root: Value = serde_json::from_str(content).ok()?;
    let st = root.get("EditorStates")?;

    let mut windows = EditorWindowsState::default();
    if let Some(w) = st.get("Windows") {
        if let Some(v) = w.get("Console").and_then(Value::as_bool) {
            windows.console = v;
        }
        if let Some(v) = w.get("Network").and_then(Value::as_bool) {
            windows.network = v;
        }
        if let Some(v) = w.get("SceneRenderer").and_then(Value::as_bool) {
            windows.scene_renderer = v;
        }
        if let Some(v) = w.get("GameplayViewport").and_then(Value::as_bool) {
            windows.gameplay_viewport = v;
        }
    }

    let mut cam = IgniteCameraState {
        fov: 45.0,
        farPlane: 1000.0,
        nearPlane: 0.1,
        orthoSize: 10.0,
        distance: 10.0,
        projectionType: 1,
        ..Default::default()
    };
    if let Some(c) = st.get("Camera") {
        if let Some(arr) = c.get("Translation").and_then(Value::as_array) {
            if arr.len() >= 3 {
                cam.translation = [
                    arr[0].as_f64().unwrap_or(0.0) as f32,
                    arr[1].as_f64().unwrap_or(0.0) as f32,
                    arr[2].as_f64().unwrap_or(0.0) as f32,
                ];
            }
        }
        if let Some(v) = c.get("Yaw").and_then(Value::as_f64) {
            cam.yaw = v as f32;
        }
        if let Some(v) = c.get("Pitch").and_then(Value::as_f64) {
            cam.pitch = v as f32;
        }
        if let Some(v) = c.get("Fov").and_then(Value::as_f64) {
            cam.fov = v as f32;
        }
        if let Some(v) = c.get("FarPlane").and_then(Value::as_f64) {
            cam.farPlane = v as f32;
        }
        if let Some(v) = c.get("NearPlane").and_then(Value::as_f64) {
            cam.nearPlane = v as f32;
        }
        if let Some(v) = c.get("OrthoSize").and_then(Value::as_f64) {
            cam.orthoSize = v as f32;
        }
        if let Some(v) = c.get("Distance").and_then(Value::as_f64) {
            cam.distance = v as f32;
        }
        if let Some(arr) = c.get("FocusTarget").and_then(Value::as_array) {
            if arr.len() >= 3 {
                cam.focusTarget = [
                    arr[0].as_f64().unwrap_or(0.0) as f32,
                    arr[1].as_f64().unwrap_or(0.0) as f32,
                    arr[2].as_f64().unwrap_or(0.0) as f32,
                ];
            }
        }
        if let Some(v) = c.get("ProjectionType").and_then(Value::as_i64) {
            cam.projectionType = v as i32;
        }
    }

    let mut show_bbox = false;
    let mut show_collider = false;
    let mut show_names = true;
    if let Some(sr) = st.get("SceneRenderer") {
        if let Some(v) = sr.get("ShowBoundingBox").and_then(Value::as_bool) {
            show_bbox = v;
        }
        if let Some(v) = sr.get("ShowPhysicsCollider").and_then(Value::as_bool) {
            show_collider = v;
        }
        if let Some(v) = sr.get("ShowEntityNames").and_then(Value::as_bool) {
            show_names = v;
        }
    }

    Some(EditorStatesSnapshot {
        windows,
        camera: cam,
        show_bounding_box: show_bbox,
        show_physics_collider: show_collider,
        show_entity_names: show_names,
    })
}

/// Serializes `EditorStatesSnapshot` into JSON while preserving any unknown keys in `existing_json`.
/// Serializes editor window states into the on-disk representation.
pub fn write_editor_states_str(
    snapshot: &EditorStatesSnapshot,
    existing_json: Option<&str>,
) -> Result<String, serde_json::Error> {
    let mut root: Value = existing_json
        .and_then(|s| serde_json::from_str::<Value>(s).ok())
        .filter(|v| v.is_object())
        .unwrap_or_else(|| Value::Object(Map::new()));

    let root_obj = root.as_object_mut().unwrap();
    let es_val = root_obj
        .entry("EditorStates")
        .or_insert_with(|| Value::Object(Map::new()));
    if !es_val.is_object() {
        *es_val = Value::Object(Map::new());
    }
    let es_obj = es_val.as_object_mut().unwrap();

    // Windows
    let win_val = es_obj
        .entry("Windows")
        .or_insert_with(|| Value::Object(Map::new()));
    if !win_val.is_object() {
        *win_val = Value::Object(Map::new());
    }
    let win_obj = win_val.as_object_mut().unwrap();
    win_obj.insert("Console".into(), json!(snapshot.windows.console));
    win_obj.insert("Network".into(), json!(snapshot.windows.network));
    win_obj.insert(
        "SceneRenderer".into(),
        json!(snapshot.windows.scene_renderer),
    );
    win_obj.insert(
        "GameplayViewport".into(),
        json!(snapshot.windows.gameplay_viewport),
    );

    // Camera
    let cam_val = es_obj
        .entry("Camera")
        .or_insert_with(|| Value::Object(Map::new()));
    if !cam_val.is_object() {
        *cam_val = Value::Object(Map::new());
    }
    let cam_obj = cam_val.as_object_mut().unwrap();
    let c = &snapshot.camera;
    cam_obj.insert(
        "Translation".into(),
        json!([c.translation[0], c.translation[1], c.translation[2]]),
    );
    cam_obj.insert("Yaw".into(), json!(c.yaw));
    cam_obj.insert("Pitch".into(), json!(c.pitch));
    cam_obj.insert("Fov".into(), json!(c.fov));
    cam_obj.insert("FarPlane".into(), json!(c.farPlane));
    cam_obj.insert("NearPlane".into(), json!(c.nearPlane));
    cam_obj.insert("OrthoSize".into(), json!(c.orthoSize));
    cam_obj.insert("Distance".into(), json!(c.distance));
    cam_obj.insert(
        "FocusTarget".into(),
        json!([c.focusTarget[0], c.focusTarget[1], c.focusTarget[2]]),
    );
    cam_obj.insert("ProjectionType".into(), json!(c.projectionType));

    // SceneRenderer
    let sr_val = es_obj
        .entry("SceneRenderer")
        .or_insert_with(|| Value::Object(Map::new()));
    if !sr_val.is_object() {
        *sr_val = Value::Object(Map::new());
    }
    let sr_obj = sr_val.as_object_mut().unwrap();
    sr_obj.insert("ShowBoundingBox".into(), json!(snapshot.show_bounding_box));
    sr_obj.insert(
        "ShowPhysicsCollider".into(),
        json!(snapshot.show_physics_collider),
    );
    sr_obj.insert("ShowEntityNames".into(), json!(snapshot.show_entity_names));

    serde_json::to_string_pretty(&root)
}

/// Loads saved window state and applies its engine-backed portions.
pub fn load_and_apply_editor_states(
    project_dir: &str,
    engine: &EngineBridge,
) -> Option<EditorWindowsState> {
    let path = project_states_path(project_dir);
    let content = std::fs::read_to_string(&path).ok()?;
    let snap = parse_editor_states_str(&content)?;
    engine.set_camera_state(&snap.camera);
    engine.set_debug_flags(
        snap.show_bounding_box,
        snap.show_physics_collider,
        snap.show_entity_names,
    );
    Some(snap.windows)
}

/// Saves the current window state after capturing native editor state.
pub fn save_editor_states(project_dir: &str, engine: &EngineBridge, windows: EditorWindowsState) {
    let path = project_states_path(project_dir);
    let existing = std::fs::read_to_string(&path).ok();
    let camera = engine.camera_state().unwrap_or_default();
    let (show_bounding_box, show_physics_collider, show_entity_names) =
        engine.debug_flags().unwrap_or((false, true, true));

    let snap = EditorStatesSnapshot {
        windows,
        camera,
        show_bounding_box,
        show_physics_collider,
        show_entity_names,
    };

    if let Ok(json_str) = write_editor_states_str(&snap, existing.as_deref()) {
        if let Err(e) = std::fs::write(&path, json_str) {
            log::warn!("Failed to write EditorStates.ign '{}': {e}", path.display());
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn editor_states_preserves_unknown_keys_and_roundtrips() {
        let sample = r#"{
            "EditorStates": {
                "Windows": {
                    "Console": true,
                    "Network": false,
                    "SceneRenderer": true,
                    "GameplayViewport": false
                },
                "Camera": {
                    "Translation": [-9.8, 6.75, 16.2],
                    "Yaw": 1.77,
                    "Pitch": 0.24,
                    "Fov": 45.0,
                    "FarPlane": 1000.0,
                    "NearPlane": 0.1,
                    "OrthoSize": 10.0,
                    "Distance": 2.35,
                    "FocusTarget": [-9.35, 6.18, 13.98],
                    "ProjectionType": 1
                },
                "SceneRenderer": {
                    "ShowBoundingBox": false,
                    "ShowPhysicsCollider": true,
                    "ShowEntityNames": true
                },
                "CustomExtra": 42
            }
        }"#;

        let parsed = parse_editor_states_str(sample).expect("parse EditorStates");
        assert!(parsed.windows.console);
        assert!(!parsed.windows.network);
        assert!(parsed.windows.scene_renderer);
        assert_eq!(parsed.camera.projectionType, 1);
        assert!((parsed.camera.fov - 45.0).abs() < 1e-4);
        assert!(parsed.show_physics_collider);

        let serialized = write_editor_states_str(&parsed, Some(sample)).unwrap();
        let val: Value = serde_json::from_str(&serialized).unwrap();
        assert_eq!(val["EditorStates"]["CustomExtra"], 42);
        let reparsed = parse_editor_states_str(&serialized).unwrap();
        assert_eq!(reparsed.windows, parsed.windows);
        assert_eq!(reparsed.camera.projectionType, parsed.camera.projectionType);
    }
}
