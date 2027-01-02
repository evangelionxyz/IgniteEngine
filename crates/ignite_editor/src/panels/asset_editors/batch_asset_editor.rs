#![allow(dead_code)]

//! Dedicated Batch Asset Editor for editing a snapshot of selected Content Browser assets
//! (e.g. replacing materials across dozens of meshes or textures across dozens of materials)
//! while allowing free selection/dragging of other assets in the Content Browser.
//!
//! Tracks each asset's handle, original path, and last-known modification time, and validates
//! live on every render and before every batch patch so deleted, moved, or externally modified
//! assets are flagged and skipped instead of overwritten.

use std::cell::RefCell;
use std::collections::{BTreeMap, HashMap, HashSet};
use std::path::PathBuf;
use std::rc::Rc;
use std::time::SystemTime;

use gpui::{
    AnyElement, App, ParentElement, ScrollHandle, Styled, Window, div, prelude::*, px,
};
use serde_json::{Value, json};

use crate::engine::EngineBridge;
use crate::panels::asset_editors::helpers::{
    ae_card, json_bool, json_f32, json_i64, json_u64, json_vec2, json_vec4,
};
use crate::ui::asset_slot::ui_asset_slot;
use crate::ui::controls::{
    ButtonSize, ButtonVariant, color_swatch, segmented_pill, ui_badge, ui_button, ui_switch,
};
use crate::ui::icons::{Icon, lucide_icon};
use crate::ui::overlay::{EditorViewKind, OverlayState, notify_editor_views};
use crate::ui::scrollbar::{AxisMode, scroll_area};
use crate::ui::theme::{
    ACCENT_MATERIAL, ACCENT_SKELETAL_MESH, ACCENT_STATIC_MESH, BORDER_SUBTLE, PANEL_BG, RADIUS_SM,
    STATUS_WARNING, SURFACE, TEXT, TEXT_MUTED, TEXT_SECONDARY, c, font_xs,
};

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum BatchAssetStatus {
    Valid,
    Deleted,
    Moved,
    Modified,
}

impl BatchAssetStatus {
    pub fn label(self) -> &'static str {
        match self {
            Self::Valid => "Valid",
            Self::Deleted => "Deleted",
            Self::Moved => "Moved",
            Self::Modified => "Modified",
        }
    }
}

#[derive(Clone, Debug)]
pub struct BatchTrackedAsset {
    pub handle: u64,
    pub initial_path: PathBuf,
    pub initial_rel_path: String,
    pub name: String,
    pub asset_type: String,
    pub initial_mtime: Option<SystemTime>,
    pub status: BatchAssetStatus,
}

pub struct BatchAssetEditorState {
    pub tracked_assets: Vec<BatchTrackedAsset>,
    pub auto_save: bool,
    pub active_type_filter: Option<String>,
    pub show_asset_list: bool,
    pub status_message: Option<String>,
    pub scroll_handle: ScrollHandle,
}

impl Default for BatchAssetEditorState {
    fn default() -> Self {
        Self {
            tracked_assets: Vec::new(),
            auto_save: true,
            active_type_filter: None,
            show_asset_list: true,
            status_message: None,
            scroll_handle: ScrollHandle::new(),
        }
    }
}

fn norm_path_key(p: &str) -> String {
    p.replace('\\', "/").to_ascii_lowercase()
}

fn is_batch_editable_type(t: &str) -> bool {
    matches!(
        t,
        "Material" | "Material2D" | "StaticMesh" | "SkeletalMesh" | "Texture"
    )
}

fn file_mtime(path: &PathBuf) -> Option<SystemTime> {
    std::fs::metadata(path).ok().and_then(|m| m.modified().ok())
}

impl BatchAssetEditorState {
    /// Captures a snapshot of the selected Content Browser assets so the user can freely select
    /// and drag other assets while this editor window stays open.
    pub fn open_snapshot(&mut self, paths: &[PathBuf], engine: &EngineBridge) {
        self.tracked_assets.clear();
        self.active_type_filter = None;
        self.status_message = None;
        self.show_asset_list = true;

        let entries = engine.asset_registry_entries();
        let proj_dir = engine
            .project_directory()
            .map(|s| norm_path_key(&s).trim_end_matches('/').to_string())
            .unwrap_or_default();

        let mut by_abs: HashMap<String, (u64, String, String)> =
            HashMap::with_capacity(entries.len());
        for e in entries {
            if e.handle == 0 {
                continue;
            }
            let rel = e.norm_path.trim_start_matches('/').to_string();
            by_abs.insert(rel.clone(), (e.handle, rel.clone(), e.asset_type.clone()));
            if !proj_dir.is_empty() {
                by_abs.insert(
                    format!("{proj_dir}/{rel}"),
                    (e.handle, rel, e.asset_type.clone()),
                );
            }
        }

        let mut seen_handles: HashSet<u64> = HashSet::new();
        for p in paths {
            if p.is_dir() {
                continue;
            }
            let norm_p = norm_path_key(&p.to_string_lossy());
            let found = by_abs.get(&norm_p).cloned().or_else(|| {
                if !proj_dir.is_empty() {
                    norm_p
                        .strip_prefix(&proj_dir)
                        .map(|s| s.trim_start_matches('/').to_string())
                        .and_then(|rel| by_abs.get(&rel).cloned())
                } else {
                    None
                }
            });
            if let Some((handle, rel_path, asset_type)) = found {
                if seen_handles.insert(handle) {
                    let name = p
                        .file_name()
                        .map(|s| s.to_string_lossy().into_owned())
                        .unwrap_or_else(|| rel_path.clone());
                    let initial_mtime = file_mtime(p);
                    self.tracked_assets.push(BatchTrackedAsset {
                        handle,
                        initial_path: p.clone(),
                        initial_rel_path: rel_path,
                        name,
                        asset_type,
                        initial_mtime,
                        status: BatchAssetStatus::Valid,
                    });
                }
            }
        }
    }

    /// Re-validates every tracked asset against the live asset registry and filesystem.
    pub fn validate_tracked_assets(&mut self, engine: &EngineBridge) {
        let entries = engine.asset_registry_entries();
        let mut by_handle: HashMap<u64, String> = HashMap::with_capacity(entries.len());
        for e in entries {
            if e.handle != 0 {
                by_handle.insert(e.handle, e.norm_path.trim_start_matches('/').to_string());
            }
        }

        for asset in &mut self.tracked_assets {
            let Some(current_rel) = by_handle.get(&asset.handle) else {
                asset.status = BatchAssetStatus::Deleted;
                continue;
            };
            if *current_rel != asset.initial_rel_path {
                asset.status = BatchAssetStatus::Moved;
                continue;
            }
            if !asset.initial_path.exists() {
                asset.status = BatchAssetStatus::Deleted;
                continue;
            }
            if let Some(orig_mtime) = asset.initial_mtime {
                let cur_mtime = file_mtime(&asset.initial_path);
                if cur_mtime != Some(orig_mtime) {
                    asset.status = BatchAssetStatus::Modified;
                    continue;
                }
            }
            asset.status = BatchAssetStatus::Valid;
        }
    }

    /// Updates cached modification times for handles just saved by this Batch Asset Editor so its
    /// own writes do not flag assets as externally modified.
    pub fn refresh_mtimes_for_handles(&mut self, handles: &[u64]) {
        let set: HashSet<u64> = handles.iter().copied().collect();
        for asset in &mut self.tracked_assets {
            if set.contains(&asset.handle) && asset.initial_path.exists() {
                asset.initial_mtime = file_mtime(&asset.initial_path);
                asset.status = BatchAssetStatus::Valid;
            }
        }
    }

    /// Removes all assets whose status is no longer `Valid`.
    pub fn remove_invalid(&mut self) {
        self.tracked_assets
            .retain(|a| a.status == BatchAssetStatus::Valid);
    }

    /// Groups currently valid tracked assets by `asset_type`.
    pub fn valid_groups(&self) -> BTreeMap<String, Vec<(u64, String, PathBuf)>> {
        let mut groups: BTreeMap<String, Vec<(u64, String, PathBuf)>> = BTreeMap::new();
        for a in &self.tracked_assets {
            if a.status == BatchAssetStatus::Valid {
                groups
                    .entry(a.asset_type.clone())
                    .or_default()
                    .push((a.handle, a.name.clone(), a.initial_path.clone()));
            }
        }
        groups
    }

    pub fn invalid_count(&self) -> usize {
        self.tracked_assets
            .iter()
            .filter(|a| a.status != BatchAssetStatus::Valid)
            .count()
    }
}

/// Chooses the active editable type group: honors `requested` when present, otherwise picks the
/// largest supported editable group (falling back to the largest overall group).
pub fn choose_active_group<'a>(
    groups: &'a BTreeMap<String, Vec<(u64, String, PathBuf)>>,
    requested: Option<&str>,
) -> Option<(&'a str, &'a [(u64, String, PathBuf)])> {
    if let Some(req) = requested {
        if let Some((k, v)) = groups.get_key_value(req) {
            return Some((k.as_str(), v.as_slice()));
        }
    }
    groups
        .iter()
        .filter(|(k, _)| is_batch_editable_type(k))
        .max_by_key(|(_, v)| v.len())
        .or_else(|| groups.iter().max_by_key(|(_, v)| v.len()))
        .map(|(k, v)| (k.as_str(), v.as_slice()))
}

fn mixed_label(label: &'static str, key: &str, mixed: &HashSet<String>) -> AnyElement {
    let is_mixed = mixed.contains(key);
    div()
        .flex()
        .items_center()
        .gap_1()
        .child(
            div()
                .text_size(font_xs())
                .text_color(c(TEXT_SECONDARY))
                .child(label),
        )
        .when(is_mixed, |d| d.child(ui_badge("Multiple", None)))
        .into_any_element()
}

fn batch_row(
    label: &'static str,
    key: &str,
    mixed: &HashSet<String>,
    control: AnyElement,
) -> AnyElement {
    div()
        .min_h(px(24.0))
        .flex()
        .items_center()
        .justify_between()
        .gap_2()
        .child(mixed_label(label, key, mixed))
        .child(control)
        .into_any_element()
}

fn batch_step_row(
    id_prefix: &'static str,
    label: &'static str,
    key: &'static str,
    val: f32,
    step: f32,
    min_v: f32,
    max_v: f32,
    mixed: &HashSet<String>,
    apply: Rc<dyn Fn(f32, &mut App)>,
) -> AnyElement {
    let is_mixed = mixed.contains(key);
    let a0 = apply.clone();
    let a1 = apply;
    let display = if is_mixed {
        "—".to_string()
    } else {
        format!("{val:.2}")
    };
    batch_row(
        label,
        key,
        mixed,
        div()
            .flex()
            .items_center()
            .gap_1()
            .child(
                ui_button(
                    format!("{id_prefix}-dn"),
                    "-",
                    ButtonVariant::Ghost,
                    ButtonSize::Xs,
                    None,
                )
                .on_click(move |_, _, cx| {
                    a0((val - step).clamp(min_v, max_v), cx);
                }),
            )
            .child(
                div()
                    .w(px(44.0))
                    .text_center()
                    .text_size(font_xs())
                    .text_color(c(if is_mixed { TEXT_MUTED } else { TEXT }))
                    .child(display),
            )
            .child(
                ui_button(
                    format!("{id_prefix}-up"),
                    "+",
                    ButtonVariant::Ghost,
                    ButtonSize::Xs,
                    None,
                )
                .on_click(move |_, _, cx| {
                    a1((val + step).clamp(min_v, max_v), cx);
                }),
            )
            .into_any_element(),
    )
}

fn batch_pill_row(
    id_prefix: &'static str,
    label: &'static str,
    key: &'static str,
    options: &[(&'static str, i64)],
    current: i64,
    mixed: &HashSet<String>,
    apply: Rc<dyn Fn(i64, &mut App)>,
) -> AnyElement {
    let is_mixed = mixed.contains(key);
    let mut row = div().flex().items_center().gap_1();
    for (idx, &(opt_lbl, opt_val)) in options.iter().enumerate() {
        let a = apply.clone();
        row = row.child(
            segmented_pill(
                format!("{id_prefix}-{idx}"),
                opt_lbl,
                None,
                !is_mixed && current == opt_val,
            )
            .on_click(move |_, _, cx| a(opt_val, cx)),
        );
    }
    batch_row(label, key, mixed, row.into_any_element())
}

fn batch_color_row(
    id: &'static str,
    label: &'static str,
    key: &'static str,
    rgba: [f32; 4],
    with_alpha: bool,
    mixed: &HashSet<String>,
    overlay: Rc<RefCell<OverlayState>>,
    apply: Rc<dyn Fn([f32; 4], &mut App)>,
) -> AnyElement {
    batch_row(
        label,
        key,
        mixed,
        color_swatch(id, rgba, move |pos, _, cx| {
            let a = apply.clone();
            overlay
                .borrow_mut()
                .open_color_picker(pos, rgba, with_alpha, a, cx);
            cx.refresh_windows();
        })
        .into_any_element(),
    )
}

fn batch_tex_slot(
    id: String,
    label: &'static str,
    key: &'static str,
    sample: &Value,
    mixed: &HashSet<String>,
    allowed_types: &'static [&'static str],
    engine: &Rc<RefCell<EngineBridge>>,
    overlay: &Rc<RefCell<OverlayState>>,
    apply: Rc<dyn Fn(u64, &mut App)>,
) -> AnyElement {
    let is_mixed = mixed.contains(key);
    let h_val = if is_mixed { 0 } else { json_u64(sample, key, 0) };
    let mut wrap = div().flex().flex_col().gap_0p5();
    if is_mixed {
        wrap = wrap.child(
            div()
                .flex()
                .items_center()
                .justify_end()
                .child(ui_badge("Multiple Values", None)),
        );
    }
    wrap = wrap.child(ui_asset_slot(
        id,
        label,
        h_val,
        allowed_types,
        true,
        engine,
        overlay,
        move |new_h, cx| apply(new_h, cx),
    ));
    wrap.into_any_element()
}

pub fn render_batch_asset_editor(
    state: &Rc<RefCell<BatchAssetEditorState>>,
    engine: &Rc<RefCell<EngineBridge>>,
    overlay: &Rc<RefCell<OverlayState>>,
    _window: &mut Window,
    _cx: &mut App,
) -> AnyElement {
    // Live-validate every tracked asset against the registry & filesystem
    let (groups, invalid_count, all_tracked, auto_save, requested_filter, show_list, status_msg, scroll_handle) = {
        let mut st = state.borrow_mut();
        st.validate_tracked_assets(&engine.borrow());
        (
            st.valid_groups(),
            st.invalid_count(),
            st.tracked_assets.clone(),
            st.auto_save,
            st.active_type_filter.clone(),
            st.show_asset_list,
            st.status_message.clone(),
            st.scroll_handle.clone(),
        )
    };

    let Some((active_type, active_items)) =
        choose_active_group(&groups, requested_filter.as_deref())
    else {
        let st_rem = state.clone();
        return div()
            .size_full()
            .p_4()
            .bg(c(PANEL_BG))
            .flex()
            .flex_col()
            .gap_2()
            .child(
                div()
                    .text_size(font_xs())
                    .text_color(c(TEXT_MUTED))
                    .child(
                        "No valid assets in batch. Select multiple assets in the Content Browser and choose 'Batch Edit...' from the right-click menu.",
                    ),
            )
            .when(invalid_count > 0, |d| {
                d.child(
                    div()
                        .p_2()
                        .rounded(px(RADIUS_SM))
                        .bg(c(SURFACE))
                        .border_1()
                        .border_color(c(BORDER_SUBTLE))
                        .flex()
                        .items_center()
                        .justify_between()
                        .gap_2()
                        .child(
                            div()
                                .flex()
                                .items_center()
                                .gap_1p5()
                                .child(lucide_icon(Icon::TriangleAlert, 12.0, STATUS_WARNING))
                                .child(
                                    div()
                                        .text_size(font_xs())
                                        .text_color(c(TEXT_SECONDARY))
                                        .child(format!(
                                            "{invalid_count} tracked asset(s) became invalid (deleted, moved, or modified)."
                                        )),
                                ),
                        )
                        .child(
                            ui_button(
                                "batch-empty-remove-invalid",
                                "Clear Invalid",
                                ButtonVariant::Secondary,
                                ButtonSize::Xs,
                                None,
                            )
                            .on_click(move |_, _, cx| {
                                st_rem.borrow_mut().remove_invalid();
                                notify_editor_views(EditorViewKind::FloatingWindow, cx);
                                notify_editor_views(EditorViewKind::Workspace, cx);
                            }),
                        ),
                )
            })
            .into_any_element();
    };

    let active_type = active_type.to_string();
    let active_items: Vec<(u64, String, PathBuf)> = active_items.to_vec();
    let active_handles: Vec<u64> = active_items.iter().map(|(h, _, _)| *h).collect();

    let props = engine.borrow().get_batch_asset_properties(&active_handles);
    let sample = props.get("sample").cloned().unwrap_or_else(|| json!({}));
    let mixed: HashSet<String> = props
        .get("mixed")
        .and_then(|v| v.as_array())
        .map(|arr| {
            arr.iter()
                .filter_map(|x| x.as_str().map(|s| s.to_string()))
                .collect()
        })
        .unwrap_or_default();

    let make_patch_fn = {
        let eng = engine.clone();
        let st = state.clone();
        let t_name = active_type.clone();
        let handles_snapshot = active_handles.clone();
        move |patch: Value, force_save: bool, cx: &mut App| {
            let (save, valid_handles, skipped) = {
                let mut s = st.borrow_mut();
                s.validate_tracked_assets(&eng.borrow());
                let valid_set: HashSet<u64> = s
                    .tracked_assets
                    .iter()
                    .filter(|a| a.status == BatchAssetStatus::Valid)
                    .map(|a| a.handle)
                    .collect();
                let valid_h: Vec<u64> = handles_snapshot
                    .iter()
                    .copied()
                    .filter(|h| valid_set.contains(h))
                    .collect();
                let skipped = handles_snapshot.len().saturating_sub(valid_h.len());
                (force_save || s.auto_save, valid_h, skipped)
            };
            if valid_handles.is_empty() {
                st.borrow_mut().status_message =
                    Some("No valid assets left to update.".to_string());
                notify_editor_views(EditorViewKind::FloatingWindow, cx);
                notify_editor_views(EditorViewKind::Workspace, cx);
                return;
            }
            let count = eng.borrow().batch_patch_assets(&valid_handles, &patch, save);
            if count > 0 {
                let mut s = st.borrow_mut();
                if save {
                    s.refresh_mtimes_for_handles(&valid_handles);
                }
                let skip_note = if skipped > 0 {
                    format!(" ({skipped} invalid skipped)")
                } else {
                    String::new()
                };
                s.status_message = Some(if save {
                    format!("Updated & saved {count} {t_name}(s){skip_note}")
                } else {
                    format!("Updated {count} {t_name}(s) (unsaved){skip_note}")
                });
            }
            notify_editor_views(EditorViewKind::FloatingWindow, cx);
            notify_editor_views(EditorViewKind::Workspace, cx);
            notify_editor_views(EditorViewKind::Inspector, cx);
            notify_editor_views(EditorViewKind::ContentBrowser, cx);
            notify_editor_views(EditorViewKind::Viewport, cx);
        }
    };

    let mut body = div().p_2().flex().flex_col().gap_2();

    // Header bar
    let st_auto = state.clone();
    let do_save_all = make_patch_fn.clone();
    body = body.child(
        div()
            .p_2()
            .rounded(px(RADIUS_SM))
            .bg(c(SURFACE))
            .border_1()
            .border_color(c(BORDER_SUBTLE))
            .flex()
            .flex_col()
            .gap_1p5()
            .child(
                div()
                    .flex()
                    .items_center()
                    .justify_between()
                    .gap_2()
                    .child(
                        div()
                            .flex()
                            .items_center()
                            .gap_1p5()
                            .child(lucide_icon(Icon::SlidersHorizontal, 13.0, TEXT_SECONDARY))
                            .child(ui_badge(
                                format!("Batch Edit · {} {}s", active_items.len(), active_type),
                                None,
                            )),
                    )
                    .child(
                        div()
                            .flex()
                            .items_center()
                            .gap_1p5()
                            .child(
                                div()
                                    .flex()
                                    .items_center()
                                    .gap_1()
                                    .text_size(font_xs())
                                    .text_color(c(TEXT_SECONDARY))
                                    .child("Auto-Save")
                                    .child(ui_switch("batch-autosave", auto_save, move |_, cx| {
                                        let mut s = st_auto.borrow_mut();
                                        s.auto_save = !s.auto_save;
                                        notify_editor_views(EditorViewKind::FloatingWindow, cx);
                                        notify_editor_views(EditorViewKind::Workspace, cx);
                                    })),
                            )
                            .child(
                                ui_button(
                                    "batch-save-all",
                                    "Save All",
                                    ButtonVariant::Primary,
                                    ButtonSize::Xs,
                                    Some(Icon::Save),
                                )
                                .on_click(move |_, _, cx| {
                                    do_save_all(json!({}), true, cx);
                                }),
                            ),
                    ),
            )
            .child(
                div()
                    .text_size(px(10.0))
                    .text_color(c(TEXT_MUTED))
                    .child("Selection locked — you can freely select and drag other assets from Content Browser."),
            )
            .when_some(status_msg, |d, msg| {
                d.child(
                    div()
                        .text_size(px(10.0))
                        .text_color(c(TEXT_SECONDARY))
                        .child(msg),
                )
            }),
    );

    // Invalid assets warning strip
    if invalid_count > 0 {
        let st_rm = state.clone();
        body = body.child(
            div()
                .p_2()
                .rounded(px(RADIUS_SM))
                .bg(c(SURFACE))
                .border_1()
                .border_color(c(BORDER_SUBTLE))
                .flex()
                .items_center()
                .justify_between()
                .gap_2()
                .child(
                    div()
                        .flex()
                        .items_center()
                        .gap_1p5()
                        .min_w_0()
                        .child(lucide_icon(Icon::TriangleAlert, 12.0, STATUS_WARNING))
                        .child(
                            div()
                                .text_size(font_xs())
                                .text_color(c(TEXT_SECONDARY))
                                .truncate()
                                .child(format!(
                                    "{invalid_count} asset(s) became invalid (deleted, moved, or modified) and will be skipped."
                                )),
                        ),
                )
                .child(
                    ui_button(
                        "batch-remove-invalid",
                        "Remove Invalid",
                        ButtonVariant::Secondary,
                        ButtonSize::Xs,
                        None,
                    )
                    .on_click(move |_, _, cx| {
                        st_rm.borrow_mut().remove_invalid();
                        notify_editor_views(EditorViewKind::FloatingWindow, cx);
                        notify_editor_views(EditorViewKind::Workspace, cx);
                    }),
                ),
        );
    }

    // Multi-type filter pills when selection spans multiple asset types
    if groups.len() > 1 {
        let mut pills = div().flex().flex_wrap().gap_1();
        for (idx, (t_key, items)) in groups.iter().enumerate() {
            let st_f = state.clone();
            let t_clone = t_key.clone();
            pills = pills.child(
                segmented_pill(
                    format!("batch-type-filter-{idx}"),
                    format!("{t_key} ({})", items.len()),
                    None,
                    active_type == *t_key,
                )
                .on_click(move |_, _, cx| {
                    st_f.borrow_mut().active_type_filter = Some(t_clone.clone());
                    notify_editor_views(EditorViewKind::FloatingWindow, cx);
                    notify_editor_views(EditorViewKind::Workspace, cx);
                }),
            );
        }
        body = body.child(pills);
    }

    // Type-specific batch property cards
    match active_type.as_str() {
        "Material" => {
            let tex_slots = [
                ("Albedo Map", "baseColorTexture"),
                ("Normal Map", "normalTexture"),
                ("Metallic Map", "metallicTexture"),
                ("Roughness Map", "roughnessTexture"),
                ("AO Map", "occlusionTexture"),
                ("Emissive Map", "emissiveTexture"),
            ];

            let pf = |key: &'static str| {
                let p = make_patch_fn.clone();
                Rc::new(move |val: f32, cx: &mut App| p(json!({ key: val }), false, cx))
                    as Rc<dyn Fn(f32, &mut App)>
            };
            let pi = |key: &'static str| {
                let p = make_patch_fn.clone();
                Rc::new(move |val: i64, cx: &mut App| p(json!({ key: val }), false, cx))
                    as Rc<dyn Fn(i64, &mut App)>
            };
            let pc = |key: &'static str| {
                let p = make_patch_fn.clone();
                Rc::new(move |rgba: [f32; 4], cx: &mut App| p(json!({ key: rgba }), false, cx))
                    as Rc<dyn Fn([f32; 4], &mut App)>
            };

            let tiling = json_vec2(&sample, "tiling", [1.0, 1.0]);
            let base_col = json_vec4(&sample, "baseColor", [1.0, 1.0, 1.0, 1.0]);
            let emissive_col = json_vec4(&sample, "emissiveColor", [0.0, 0.0, 0.0, 1.0]);

            body = body.child(ae_card(
                "batch-mat-tex",
                "Textures",
                Icon::Image,
                ACCENT_MATERIAL,
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .children(tex_slots.into_iter().map(|(lbl, key)| {
                        let p = make_patch_fn.clone();
                        batch_tex_slot(
                            format!("batch-mat-{key}"),
                            lbl,
                            key,
                            &sample,
                            &mixed,
                            &["Texture"],
                            engine,
                            overlay,
                            Rc::new(move |new_h, cx| p(json!({ key: new_h }), false, cx)),
                        )
                    }))
                    .into_any_element(),
            ));

            body = body.child(ae_card(
                "batch-mat-surf",
                "Surface & Blend",
                Icon::Sparkles,
                ACCENT_MATERIAL,
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(batch_pill_row(
                        "batch-mat-blend",
                        "Blend Mode",
                        "materialType",
                        &[("Opaque", 0), ("Transparent", 1), ("Masked", 2)],
                        json_i64(&sample, "materialType", 0),
                        &mixed,
                        pi("materialType"),
                    ))
                    .child(batch_pill_row(
                        "batch-mat-cull",
                        "Cull Mode",
                        "cullMode",
                        &[("None", 0), ("Front", 1), ("Back", 2)],
                        json_i64(&sample, "cullMode", 1),
                        &mixed,
                        pi("cullMode"),
                    ))
                    .child(batch_step_row(
                        "batch-mat-alpha",
                        "Alpha Cutoff",
                        "alphaCutoff",
                        json_f32(&sample, "alphaCutoff", 0.5),
                        0.05,
                        0.0,
                        1.0,
                        &mixed,
                        pf("alphaCutoff"),
                    ))
                    .child(batch_step_row(
                        "batch-mat-tu",
                        "Tiling U",
                        "tiling",
                        tiling[0],
                        0.25,
                        0.05,
                        64.0,
                        &mixed,
                        {
                            let p = make_patch_fn.clone();
                            Rc::new(move |v, cx| p(json!({ "tiling": [v, tiling[1]] }), false, cx))
                        },
                    ))
                    .child(batch_step_row(
                        "batch-mat-tv",
                        "Tiling V",
                        "tiling",
                        tiling[1],
                        0.25,
                        0.05,
                        64.0,
                        &mixed,
                        {
                            let p = make_patch_fn.clone();
                            Rc::new(move |v, cx| p(json!({ "tiling": [tiling[0], v] }), false, cx))
                        },
                    ))
                    .child(batch_pill_row(
                        "batch-mat-mch",
                        "Metallic Ch",
                        "metallicChannel",
                        &[("R", 0), ("G", 1), ("B", 2), ("A", 3)],
                        json_i64(&sample, "metallicChannel", 2),
                        &mixed,
                        pi("metallicChannel"),
                    ))
                    .child(batch_pill_row(
                        "batch-mat-rch",
                        "Roughness Ch",
                        "roughnessChannel",
                        &[("R", 0), ("G", 1), ("B", 2), ("A", 3)],
                        json_i64(&sample, "roughnessChannel", 1),
                        &mixed,
                        pi("roughnessChannel"),
                    ))
                    .into_any_element(),
            ));

            body = body.child(ae_card(
                "batch-mat-pbr",
                "OpenPBR Base & Emission",
                Icon::Layers,
                ACCENT_MATERIAL,
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(batch_color_row(
                        "batch-mat-bcol",
                        "Base Color",
                        "baseColor",
                        base_col,
                        true,
                        &mixed,
                        overlay.clone(),
                        pc("baseColor"),
                    ))
                    .child(batch_step_row(
                        "batch-mat-bw",
                        "Base Weight",
                        "baseWeight",
                        json_f32(&sample, "baseWeight", 1.0),
                        0.05,
                        0.0,
                        1.0,
                        &mixed,
                        pf("baseWeight"),
                    ))
                    .child(batch_step_row(
                        "batch-mat-met",
                        "Metallic",
                        "metallic",
                        json_f32(&sample, "metallic", 0.0),
                        0.05,
                        0.0,
                        1.0,
                        &mixed,
                        pf("metallic"),
                    ))
                    .child(batch_step_row(
                        "batch-mat-rgh",
                        "Roughness",
                        "roughness",
                        json_f32(&sample, "roughness", 0.5),
                        0.05,
                        0.0,
                        1.0,
                        &mixed,
                        pf("roughness"),
                    ))
                    .child(batch_step_row(
                        "batch-mat-occ",
                        "Occlusion",
                        "occlusionStrength",
                        json_f32(&sample, "occlusionStrength", 1.0),
                        0.05,
                        0.0,
                        1.0,
                        &mixed,
                        pf("occlusionStrength"),
                    ))
                    .child(batch_step_row(
                        "batch-mat-nrm",
                        "Normal Scale",
                        "normalScale",
                        json_f32(&sample, "normalScale", 1.0),
                        0.1,
                        0.0,
                        4.0,
                        &mixed,
                        pf("normalScale"),
                    ))
                    .child(batch_color_row(
                        "batch-mat-ecol",
                        "Emissive Color",
                        "emissiveColor",
                        emissive_col,
                        false,
                        &mixed,
                        overlay.clone(),
                        pc("emissiveColor"),
                    ))
                    .child(batch_step_row(
                        "batch-mat-elum",
                        "Emission Lum",
                        "emissionLuminance",
                        json_f32(&sample, "emissionLuminance", 1.0),
                        0.5,
                        0.0,
                        50.0,
                        &mixed,
                        pf("emissionLuminance"),
                    ))
                    .into_any_element(),
            ));

            body = body.child(ae_card(
                "batch-mat-spec",
                "Specular, Coat, Subsurface & Fuzz",
                Icon::Sun,
                ACCENT_MATERIAL,
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(batch_step_row(
                        "batch-mat-sw",
                        "Specular Weight",
                        "specularWeight",
                        json_f32(&sample, "specularWeight", 1.0),
                        0.05,
                        0.0,
                        2.0,
                        &mixed,
                        pf("specularWeight"),
                    ))
                    .child(batch_step_row(
                        "batch-mat-ior",
                        "Specular IOR",
                        "specularIOR",
                        json_f32(&sample, "specularIOR", 1.5),
                        0.05,
                        1.0,
                        3.0,
                        &mixed,
                        pf("specularIOR"),
                    ))
                    .child(batch_step_row(
                        "batch-mat-cw",
                        "Coat Weight",
                        "coatWeight",
                        json_f32(&sample, "coatWeight", 0.0),
                        0.05,
                        0.0,
                        1.0,
                        &mixed,
                        pf("coatWeight"),
                    ))
                    .child(batch_step_row(
                        "batch-mat-cr",
                        "Coat Roughness",
                        "coatRoughness",
                        json_f32(&sample, "coatRoughness", 0.0),
                        0.05,
                        0.0,
                        1.0,
                        &mixed,
                        pf("coatRoughness"),
                    ))
                    .child(batch_step_row(
                        "batch-mat-ssw",
                        "Subsurface",
                        "subsurfaceWeight",
                        json_f32(&sample, "subsurfaceWeight", 0.0),
                        0.05,
                        0.0,
                        1.0,
                        &mixed,
                        pf("subsurfaceWeight"),
                    ))
                    .child(batch_step_row(
                        "batch-mat-tw",
                        "Transmission",
                        "transmissionWeight",
                        json_f32(&sample, "transmissionWeight", 0.0),
                        0.05,
                        0.0,
                        1.0,
                        &mixed,
                        pf("transmissionWeight"),
                    ))
                    .child(batch_step_row(
                        "batch-mat-fw",
                        "Fuzz Weight",
                        "fuzzWeight",
                        json_f32(&sample, "fuzzWeight", 0.0),
                        0.05,
                        0.0,
                        1.0,
                        &mixed,
                        pf("fuzzWeight"),
                    ))
                    .into_any_element(),
            ));
        }
        "Material2D" => {
            let p_tex = make_patch_fn.clone();
            let p_type = make_patch_fn.clone();
            let p_bc = make_patch_fn.clone();
            let p_ac = make_patch_fn.clone();
            let p_fx = make_patch_fn.clone();
            let p_fy = make_patch_fn.clone();
            let tiling = json_vec2(&sample, "tilingFactor", [1.0, 1.0]);
            let p_tx = make_patch_fn.clone();
            let p_ty = make_patch_fn.clone();
            let flip_x = json_bool(&sample, "flipX", false);
            let flip_y = json_bool(&sample, "flipY", false);

            body = body.child(ae_card(
                "batch-mat2d",
                "Material2D Properties",
                Icon::Image,
                ACCENT_MATERIAL,
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(batch_tex_slot(
                        "batch-m2d-tex".into(),
                        "Texture",
                        "textureHandle",
                        &sample,
                        &mixed,
                        &["Texture"],
                        engine,
                        overlay,
                        Rc::new(move |h, cx| p_tex(json!({ "textureHandle": h }), false, cx)),
                    ))
                    .child(batch_pill_row(
                        "batch-m2d-type",
                        "Type",
                        "material2DType",
                        &[("Unlit", 0), ("Lit", 1)],
                        json_i64(&sample, "material2DType", 0),
                        &mixed,
                        Rc::new(move |v, cx| p_type(json!({ "material2DType": v }), false, cx)),
                    ))
                    .child(batch_color_row(
                        "batch-m2d-bc",
                        "Base Color",
                        "baseColor",
                        json_vec4(&sample, "baseColor", [1.0, 1.0, 1.0, 1.0]),
                        true,
                        &mixed,
                        overlay.clone(),
                        Rc::new(move |rgba, cx| p_bc(json!({ "baseColor": rgba }), false, cx)),
                    ))
                    .child(batch_color_row(
                        "batch-m2d-ac",
                        "Additive Color",
                        "additiveColor",
                        json_vec4(&sample, "additiveColor", [0.0, 0.0, 0.0, 1.0]),
                        true,
                        &mixed,
                        overlay.clone(),
                        Rc::new(move |rgba, cx| p_ac(json!({ "additiveColor": rgba }), false, cx)),
                    ))
                    .child(batch_step_row(
                        "batch-m2d-tx",
                        "Tiling X",
                        "tilingFactor",
                        tiling[0],
                        0.25,
                        0.05,
                        64.0,
                        &mixed,
                        Rc::new(move |v, cx| {
                            p_tx(json!({ "tilingFactor": [v, tiling[1]] }), false, cx)
                        }),
                    ))
                    .child(batch_step_row(
                        "batch-m2d-ty",
                        "Tiling Y",
                        "tilingFactor",
                        tiling[1],
                        0.25,
                        0.05,
                        64.0,
                        &mixed,
                        Rc::new(move |v, cx| {
                            p_ty(json!({ "tilingFactor": [tiling[0], v] }), false, cx)
                        }),
                    ))
                    .child(batch_row(
                        "Flip X",
                        "flipX",
                        &mixed,
                        ui_switch("batch-m2d-fx", flip_x, move |_, cx| {
                            p_fx(json!({ "flipX": !flip_x }), false, cx);
                        })
                        .into_any_element(),
                    ))
                    .child(batch_row(
                        "Flip Y",
                        "flipY",
                        &mixed,
                        ui_switch("batch-m2d-fy", flip_y, move |_, cx| {
                            p_fy(json!({ "flipY": !flip_y }), false, cx);
                        })
                        .into_any_element(),
                    ))
                    .into_any_element(),
            ));
        }
        "StaticMesh" => {
            let p_mat = make_patch_fn.clone();
            let p_auto = make_patch_fn.clone();
            let p_cnt = make_patch_fn.clone();
            let p_bias = make_patch_fn.clone();
            let auto_gen = json_bool(&sample, "autoGenerate", true);

            body = body.child(ae_card(
                "batch-sm",
                "Static Mesh Batch Properties",
                Icon::Box,
                ACCENT_STATIC_MESH,
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(batch_tex_slot(
                        "batch-sm-mat".into(),
                        "Replace All Submesh Materials",
                        "allSubmeshMaterial",
                        &sample,
                        &mixed,
                        &["Material"],
                        engine,
                        overlay,
                        Rc::new(move |h, cx| {
                            p_mat(json!({ "allSubmeshMaterial": h }), false, cx)
                        }),
                    ))
                    .child(batch_row(
                        "Auto Generate LODs",
                        "autoGenerate",
                        &mixed,
                        ui_switch("batch-sm-auto", auto_gen, move |_, cx| {
                            p_auto(json!({ "autoGenerate": !auto_gen }), false, cx);
                        })
                        .into_any_element(),
                    ))
                    .child(batch_step_row(
                        "batch-sm-lodcnt",
                        "LOD Count",
                        "lodCount",
                        json_f32(&sample, "lodCount", 4.0),
                        1.0,
                        1.0,
                        8.0,
                        &mixed,
                        Rc::new(move |v, cx| p_cnt(json!({ "lodCount": v as u32 }), false, cx)),
                    ))
                    .child(batch_step_row(
                        "batch-sm-bias",
                        "LOD Bias",
                        "lodBias",
                        json_f32(&sample, "lodBias", 0.0),
                        0.25,
                        -2.0,
                        2.0,
                        &mixed,
                        Rc::new(move |v, cx| p_bias(json!({ "lodBias": v }), false, cx)),
                    ))
                    .into_any_element(),
            ));
        }
        "SkeletalMesh" => {
            let p_mat = make_patch_fn.clone();
            let p_sk = make_patch_fn.clone();
            let p_ac = make_patch_fn.clone();

            body = body.child(ae_card(
                "batch-skm",
                "Skeletal Mesh Batch Properties",
                Icon::Layers,
                ACCENT_SKELETAL_MESH,
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(batch_tex_slot(
                        "batch-skm-mat".into(),
                        "Replace All Submesh Materials",
                        "allSubmeshMaterial",
                        &sample,
                        &mixed,
                        &["Material"],
                        engine,
                        overlay,
                        Rc::new(move |h, cx| {
                            p_mat(json!({ "allSubmeshMaterial": h }), false, cx)
                        }),
                    ))
                    .child(batch_tex_slot(
                        "batch-skm-skel".into(),
                        "Skeleton",
                        "skeletonHandle",
                        &sample,
                        &mixed,
                        &["Skeleton"],
                        engine,
                        overlay,
                        Rc::new(move |h, cx| p_sk(json!({ "skeletonHandle": h }), false, cx)),
                    ))
                    .child(batch_tex_slot(
                        "batch-skm-ac".into(),
                        "Animator Controller",
                        "animatorControllerHandle",
                        &sample,
                        &mixed,
                        &["AnimatorController"],
                        engine,
                        overlay,
                        Rc::new(move |h, cx| {
                            p_ac(json!({ "animatorControllerHandle": h }), false, cx)
                        }),
                    ))
                    .into_any_element(),
            ));
        }
        "Texture" => {
            let p_flip = make_patch_fn.clone();
            let p_lin = make_patch_fn.clone();
            let p_u = make_patch_fn.clone();
            let p_v = make_patch_fn.clone();
            let p_w = make_patch_fn.clone();
            let p_cpu = make_patch_fn.clone();
            let p_init = make_patch_fn.clone();

            let flip = json_bool(&sample, "flip", false);
            let linear = json_bool(&sample, "linearFilter", true);
            let keep_cpu = json_bool(&sample, "keepCpuData", false);
            let keep_init = json_bool(&sample, "keepInitialState", true);
            let addr_u = json_i64(&sample, "addressU", 2);
            let addr_v = json_i64(&sample, "addressV", 2);
            let addr_w = json_i64(&sample, "addressW", 2);
            let wrap_opts: &[(&str, i64)] =
                &[("Repeat", 0), ("Mirror", 1), ("Clamp", 2), ("Border", 3)];

            body = body.child(ae_card(
                "batch-tex",
                "Texture Batch Properties",
                Icon::Image,
                ACCENT_MATERIAL,
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(batch_row(
                        "Flip Vertically",
                        "flip",
                        &mixed,
                        ui_switch("batch-tex-flip", flip, move |_, cx| {
                            p_flip(json!({ "flip": !flip }), false, cx);
                        })
                        .into_any_element(),
                    ))
                    .child(batch_row(
                        "Linear Filtering",
                        "linearFilter",
                        &mixed,
                        ui_switch("batch-tex-lin", linear, move |_, cx| {
                            p_lin(json!({ "linearFilter": !linear }), false, cx);
                        })
                        .into_any_element(),
                    ))
                    .child(batch_pill_row(
                        "batch-tex-u",
                        "Wrap U",
                        "addressU",
                        wrap_opts,
                        addr_u,
                        &mixed,
                        Rc::new(move |val, cx| p_u(json!({ "addressU": val }), false, cx)),
                    ))
                    .child(batch_pill_row(
                        "batch-tex-v",
                        "Wrap V",
                        "addressV",
                        wrap_opts,
                        addr_v,
                        &mixed,
                        Rc::new(move |val, cx| p_v(json!({ "addressV": val }), false, cx)),
                    ))
                    .child(batch_pill_row(
                        "batch-tex-w",
                        "Wrap W",
                        "addressW",
                        wrap_opts,
                        addr_w,
                        &mixed,
                        Rc::new(move |val, cx| p_w(json!({ "addressW": val }), false, cx)),
                    ))
                    .child(batch_row(
                        "Keep CPU Data",
                        "keepCpuData",
                        &mixed,
                        ui_switch("batch-tex-cpu", keep_cpu, move |_, cx| {
                            p_cpu(json!({ "keepCpuData": !keep_cpu }), false, cx);
                        })
                        .into_any_element(),
                    ))
                    .child(batch_row(
                        "Keep Initial State",
                        "keepInitialState",
                        &mixed,
                        ui_switch("batch-tex-init", keep_init, move |_, cx| {
                            p_init(json!({ "keepInitialState": !keep_init }), false, cx);
                        })
                        .into_any_element(),
                    ))
                    .into_any_element(),
            ));
        }
        other => {
            body = body.child(
                div()
                    .p_3()
                    .rounded(px(RADIUS_SM))
                    .bg(c(SURFACE))
                    .border_1()
                    .border_color(c(BORDER_SUBTLE))
                    .text_size(font_xs())
                    .text_color(c(TEXT_MUTED))
                    .child(format!(
                        "Batch property editing is not yet available for '{other}' assets."
                    )),
            );
        }
    }

    // Collapsible list of tracked assets with live validation status
    let st_list = state.clone();
    body = body.child(
        div()
            .rounded(px(RADIUS_SM))
            .bg(c(SURFACE))
            .border_1()
            .border_color(c(BORDER_SUBTLE))
            .flex()
            .flex_col()
            .child(
                div()
                    .id("batch-selected-list-hdr")
                    .h(px(24.0))
                    .px_2()
                    .flex()
                    .items_center()
                    .justify_between()
                    .cursor_pointer()
                    .on_mouse_down(gpui::MouseButton::Left, move |_, _, cx| {
                        let mut s = st_list.borrow_mut();
                        s.show_asset_list = !s.show_asset_list;
                        notify_editor_views(EditorViewKind::FloatingWindow, cx);
                        notify_editor_views(EditorViewKind::Workspace, cx);
                    })
                    .child(
                        div()
                            .text_size(font_xs())
                            .font_weight(gpui::FontWeight::SEMIBOLD)
                            .text_color(c(TEXT_SECONDARY))
                            .child(format!(
                                "Tracked Assets ({} valid / {} total)",
                                all_tracked.len().saturating_sub(invalid_count),
                                all_tracked.len()
                            )),
                    )
                    .child(lucide_icon(
                        if show_list {
                            Icon::ChevronDown
                        } else {
                            Icon::ChevronRight
                        },
                        12.0,
                        TEXT_MUTED,
                    )),
            )
            .when(show_list, |d| {
                d.child(
                    div()
                        .px_2()
                        .pb_2()
                        .flex()
                        .flex_col()
                        .gap_0p5()
                        .children(all_tracked.iter().map(|a| {
                            let is_valid = a.status == BatchAssetStatus::Valid;
                            div()
                                .flex()
                                .items_center()
                                .justify_between()
                                .gap_2()
                                .text_size(px(10.0))
                                .child(
                                    div()
                                        .text_color(c(if is_valid { TEXT_SECONDARY } else { TEXT_MUTED }))
                                        .truncate()
                                        .child(a.name.clone()),
                                )
                                .when(!is_valid, |row| {
                                    row.child(ui_badge(a.status.label(), Some(STATUS_WARNING)))
                                })
                        })),
                )
            }),
    );

    div()
        .size_full()
        .bg(c(PANEL_BG))
        .child(scroll_area(
            "batch-asset-scroll",
            &scroll_handle,
            AxisMode::Vertical,
            body,
        ))
        .into_any_element()
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::mock_engine::MockEngineState;

    #[test]
    fn choose_active_group_prefers_largest_editable_group() {
        let mut groups = BTreeMap::new();
        groups.insert(
            "Audio".to_string(),
            vec![
                (1, "a.wav".into(), PathBuf::from("a.wav")),
                (2, "b.wav".into(), PathBuf::from("b.wav")),
                (3, "c.wav".into(), PathBuf::from("c.wav")),
            ],
        );
        groups.insert(
            "Material".to_string(),
            vec![
                (10, "m1.ixmat".into(), PathBuf::from("m1.ixmat")),
                (11, "m2.ixmat".into(), PathBuf::from("m2.ixmat")),
            ],
        );

        let (k, v) = choose_active_group(&groups, None).unwrap();
        assert_eq!(k, "Material");
        assert_eq!(v.len(), 2);

        let (k2, v2) = choose_active_group(&groups, Some("Audio")).unwrap();
        assert_eq!(k2, "Audio");
        assert_eq!(v2.len(), 3);
    }

    #[test]
    fn texture_is_batch_editable_and_preferred_over_unsupported() {
        assert!(is_batch_editable_type("Texture"));
        let mut groups = BTreeMap::new();
        groups.insert(
            "Audio".to_string(),
            vec![
                (1, "a.wav".into(), PathBuf::from("a.wav")),
                (2, "b.wav".into(), PathBuf::from("b.wav")),
                (3, "c.wav".into(), PathBuf::from("c.wav")),
            ],
        );
        groups.insert(
            "Texture".to_string(),
            vec![
                (10, "t1.dds".into(), PathBuf::from("t1.dds")),
                (11, "t2.dds".into(), PathBuf::from("t2.dds")),
            ],
        );

        let (k, v) = choose_active_group(&groups, None).unwrap();
        assert_eq!(k, "Texture");
        assert_eq!(v.len(), 2);
    }

    #[test]
    fn batch_validation_detects_deleted_moved_and_modified_assets() {
        let tmp = std::env::temp_dir().join("ignite_batch_validate_test");
        let _ = std::fs::remove_dir_all(&tmp);
        std::fs::create_dir_all(&tmp).unwrap();

        let p_valid = tmp.join("valid.ixmat");
        let p_mod = tmp.join("modified.ixmat");
        let p_moved = tmp.join("moved.ixmat");
        let p_del = tmp.join("deleted.ixmat");
        for p in [&p_valid, &p_mod, &p_moved, &p_del] {
            std::fs::write(p, "{}").unwrap();
        }

        let mut st = BatchAssetEditorState::default();
        st.tracked_assets = vec![
            BatchTrackedAsset {
                handle: 1,
                initial_path: p_valid.clone(),
                initial_rel_path: "assets/valid.ixmat".into(),
                name: "valid.ixmat".into(),
                asset_type: "Material".into(),
                initial_mtime: file_mtime(&p_valid),
                status: BatchAssetStatus::Valid,
            },
            BatchTrackedAsset {
                handle: 2,
                initial_path: p_mod.clone(),
                initial_rel_path: "assets/modified.ixmat".into(),
                name: "modified.ixmat".into(),
                asset_type: "Material".into(),
                initial_mtime: file_mtime(&p_mod)
                    .map(|t| t - std::time::Duration::from_secs(10)),
                status: BatchAssetStatus::Valid,
            },
            BatchTrackedAsset {
                handle: 3,
                initial_path: p_moved.clone(),
                initial_rel_path: "assets/moved.ixmat".into(),
                name: "moved.ixmat".into(),
                asset_type: "Material".into(),
                initial_mtime: file_mtime(&p_moved),
                status: BatchAssetStatus::Valid,
            },
            BatchTrackedAsset {
                handle: 4,
                initial_path: p_del.clone(),
                initial_rel_path: "assets/deleted.ixmat".into(),
                name: "deleted.ixmat".into(),
                asset_type: "Material".into(),
                initial_mtime: file_mtime(&p_del),
                status: BatchAssetStatus::Valid,
            },
        ];

        // Delete p_del from disk
        std::fs::remove_file(&p_del).unwrap();

        let mut mock = MockEngineState::default();
        mock.assets = vec![
            crate::engine::AssetRegistryEntry {
                handle: 1,
                path: "Assets/valid.ixmat".into(),
                norm_path: "assets/valid.ixmat".into(),
                asset_type: "Material".into(),
                loaded: false,
            },
            crate::engine::AssetRegistryEntry {
                handle: 2,
                path: "Assets/modified.ixmat".into(),
                norm_path: "assets/modified.ixmat".into(),
                asset_type: "Material".into(),
                loaded: false,
            },
            crate::engine::AssetRegistryEntry {
                handle: 3,
                path: "Assets/NewDir/moved.ixmat".into(),
                norm_path: "assets/newdir/moved.ixmat".into(),
                asset_type: "Material".into(),
                loaded: false,
            },
        ];
        let eng = EngineBridge::new_mock(mock);
        st.validate_tracked_assets(&eng);

        assert_eq!(st.tracked_assets[0].status, BatchAssetStatus::Valid);
        assert_eq!(st.tracked_assets[1].status, BatchAssetStatus::Modified);
        assert_eq!(st.tracked_assets[2].status, BatchAssetStatus::Moved);
        assert_eq!(st.tracked_assets[3].status, BatchAssetStatus::Deleted);
        assert_eq!(st.invalid_count(), 3);

        st.remove_invalid();
        assert_eq!(st.tracked_assets.len(), 1);
        assert_eq!(st.tracked_assets[0].handle, 1);

        let _ = std::fs::remove_dir_all(&tmp);
    }
}
