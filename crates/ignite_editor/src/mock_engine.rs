//! In-memory mock engine state for headless GPUI editor tests.
//!
//! When attached to `EngineBridge::new_mock`, editor panels can be mounted and
//! exercised in `#[gpui::test]` suites without initializing Vulkan, SDL3, or
//! loading the native C++ DLL.

use std::collections::HashMap;

use serde_json::Value;

use crate::engine::{AssetRegistryEntry, HierarchyNodeJson, LogEntry};
use crate::ui::unsaved_assets::UnsavedItem;

/// Scriptable snapshot of project, scene, asset, and component state.
#[derive(Clone, Debug, Default)]
pub struct MockEngineState {
    pub project_open: bool,
    pub project_name: Option<String>,
    pub project_dir: Option<String>,
    pub project_asset_dir: Option<String>,
    pub project_scripts_dir: Option<String>,
    pub project_solution_path: Option<String>,
    pub exposed_script_fields: HashMap<String, Value>,
    pub hierarchy: Vec<HierarchyNodeJson>,
    pub components: HashMap<(u64, i32), Value>,
    pub script_classes: Vec<String>,
    pub assets: Vec<AssetRegistryEntry>,
    pub dirty_items: Vec<UnsavedItem>,
    pub recorded_actions: Vec<(u64, i32, String, Value)>,
    pub scene_revision: u64,
    pub logs: Vec<LogEntry>,
    pub last_error: String,
    pub script_build_state: i32,
    pub script_build_revision: u64,
    pub script_build_summary: String,
    pub script_build_log: String,
    pub project_op_state: i32,
    pub project_op_kind: i32,
    pub project_op_revision: u64,
    pub project_op_path: String,
    pub project_op_status: String,
    pub project_op_error: String,
}

impl MockEngineState {
    /// Creates an empty mock state with an open project at `dir`.
    pub fn with_project(name: impl Into<String>, dir: impl Into<String>) -> Self {
        let dir_str = dir.into();
        let asset_dir = format!("{dir_str}/Assets");
        let scripts_dir = format!("{dir_str}/Scripts");
        let name_str = name.into();
        let slnx_path = format!("{dir_str}/{name_str}.slnx");
        Self {
            project_open: true,
            project_name: Some(name_str),
            project_dir: Some(dir_str),
            project_asset_dir: Some(asset_dir),
            project_scripts_dir: Some(scripts_dir),
            project_solution_path: Some(slnx_path),
            scene_revision: 1,
            ..Default::default()
        }
    }

    /// Recursively renames an entity in the mock hierarchy.
    pub fn rename_entity(&mut self, uuid: u64, new_name: &str) -> bool {
        fn rename_rec(nodes: &mut [HierarchyNodeJson], uuid: u64, new_name: &str) -> bool {
            for node in nodes {
                if node.raw_id == uuid {
                    node.name = new_name.to_string();
                    return true;
                }
                if rename_rec(&mut node.children, uuid, new_name) {
                    return true;
                }
            }
            false
        }
        let ok = rename_rec(&mut self.hierarchy, uuid, new_name);
        if ok {
            self.scene_revision = self.scene_revision.wrapping_add(1);
        }
        ok
    }

    /// Recursively toggles `is_active` for an entity in the mock hierarchy.
    pub fn set_entity_active(&mut self, uuid: u64, active: bool) -> bool {
        fn active_rec(nodes: &mut [HierarchyNodeJson], uuid: u64, active: bool) -> bool {
            for node in nodes {
                if node.raw_id == uuid {
                    node.is_active = active;
                    return true;
                }
                if active_rec(&mut node.children, uuid, active) {
                    return true;
                }
            }
            false
        }
        let ok = active_rec(&mut self.hierarchy, uuid, active);
        if ok {
            self.scene_revision = self.scene_revision.wrapping_add(1);
        }
        ok
    }

    /// Deep-merges JSON keys into a mock component entry.
    pub fn merge_component_json(&mut self, uuid: u64, comp_type: i32, patch: &Value) -> bool {
        let entry = self
            .components
            .entry((uuid, comp_type))
            .or_insert_with(|| serde_json::json!({}));
        if let (Some(dst), Some(src)) = (entry.as_object_mut(), patch.as_object()) {
            for (k, v) in src {
                if k == "fields" {
                    if let Some(src_fields) = v.as_object() {
                        let dst_fields = dst
                            .entry("fields".to_string())
                            .or_insert_with(|| serde_json::json!({}));
                        if let Some(df) = dst_fields.as_object_mut() {
                            for (fk, fv) in src_fields {
                                df.insert(fk.clone(), fv.clone());
                            }
                            continue;
                        }
                    }
                }
                dst.insert(k.clone(), v.clone());
            }
            self.scene_revision = self.scene_revision.wrapping_add(1);
            return true;
        }
        false
    }
}
