#![allow(dead_code)]

//! Inspector panel routing for scene entities and asset editor targets.

use std::cell::{Cell, RefCell};
use std::collections::{HashMap, HashSet};
use std::path::PathBuf;
use std::rc::Rc;
use std::time::Duration;

use gpui::{
    AnyElement, App, Context, Entity, EntityId, FocusHandle, IntoElement, KeyDownEvent,
    MouseButton, MouseDownEvent, MouseMoveEvent, ParentElement, Pixels, Point, ScrollHandle,
    Styled, Window, div, prelude::*, px,
};
use serde_json::Value;

use crate::engine::{
    ADDABLE_COMPONENTS, EngineBridge, HierarchyNodeJson, comp_type_from_str,
    count_entities_in_tree, find_entity_in_tree,
};
use crate::panels::asset_editors::AssetEditorPanel;
use crate::panels::inspector_components::{
    ALL_INSPECTABLE_COMPONENTS, TextInputMap, render_extended_component_body,
};
use crate::ui::context_menu::MenuItem;
use crate::ui::controls::{
    ButtonSize, ButtonVariant, collapsible_card, color_swatch, icon_button, segmented_pill,
    ui_badge, ui_button, ui_switch,
};
use crate::ui::icons::{Icon, lucide_icon};
use crate::ui::numeric_input::{
    InlineNumericEditor, format_compact_float, render_axis_tag, render_numeric_box,
};
use crate::ui::overlay::{
    EditorViewKind, OverlayState, notify_editor_views, notify_overlay_views, notify_scene_views,
    register_editor_view, unregister_editor_view,
};
use crate::ui::popover::{
    PopoverPlacement, TriggerBoundsMap, get_trigger_bounds, new_trigger_bounds_map, ui_combo_box,
};
use crate::ui::scrollbar::{AxisMode, scroll_area};
use crate::ui::text_input::TextInput;
use crate::ui::theme::{
    ACCENT_AUDIO, ACCENT_CAMERA, ACCENT_ENVIRONMENT, ACCENT_MATERIAL, ACCENT_PHYSICS,
    ACCENT_PREFAB, ACCENT_SCRIPT_LUA, ACCENT_SKELETAL_MESH, ACCENT_STATIC_MESH,
    AXIS_W, AXIS_X, AXIS_Y, AXIS_Z, BORDER, BORDER_STRONG, BORDER_SUBTLE, BTN_BG, BTN_HOVER,
    FONT_MONO, FONT_UI, HEADER_BG,
    PANEL_BG, POPOVER_BG, RADIUS_MD, RADIUS_SM, STATUS_WARNING, SURFACE, TEXT, TEXT_MUTED,
    TEXT_SECONDARY, c, font_md, font_sm, font_xs,
};
use crate::ui::tooltip::TooltipExt;

#[derive(Clone, Debug)]
/// Target whose editable properties are currently shown in the Inspector.
pub enum InspectorTarget {
    None,
    Entity(u64),
    Asset(PathBuf),
    AssetEditor(u64),
}

struct ActiveScrub {
    key: String,
    start_x: f32,
    start_val: f32,
    last_val: f32,
    step: f32,
    did_drag: bool,
    apply: Rc<dyn Fn(f32)>,
}

/// Inspector that renders components for scene entities or asset editors.
pub struct InspectorPanel {
    entity_id: Option<EntityId>,
    engine: Rc<RefCell<EngineBridge>>,
    inspector_target: Rc<RefCell<InspectorTarget>>,
    overlay: Rc<RefCell<OverlayState>>,
    dropdown_trigger_bounds: TriggerBoundsMap,
    hierarchy_cache: Rc<RefCell<Vec<HierarchyNodeJson>>>,
    asset_editors: Rc<RefCell<HashMap<u64, Entity<AssetEditorPanel>>>>,
    scroll_handle: ScrollHandle,
    collapsed_components: HashSet<String>,
    show_add_component: bool,
    locked_uuid: Option<u64>,
    add_comp_search: Option<Entity<TextInput>>,
    add_comp_query: String,
    add_comp_search_generation: Rc<Cell<u64>>,
    on_spawn_inspector: Option<Rc<dyn Fn(&mut Window, &mut App)>>,
    active_scrub: Rc<RefCell<Option<ActiveScrub>>>,
    numeric_editor: Rc<RefCell<Option<(String, Entity<InlineNumericEditor>)>>>,
    name_input: Option<(u64, String, Entity<TextInput>)>,
    cached_comp_key: Option<(u64, u64, u64)>,
    cached_extra_comps: Vec<Value>,
    cached_ext_json: Rc<RefCell<HashMap<(u64, i32), Value>>>,
    cached_asset_meta: RefCell<Option<(PathBuf, String)>>,
    asset_details_path: Rc<RefCell<Option<PathBuf>>>,
    text_inputs: TextInputMap,
}

impl InspectorPanel {
    /// Creates an Inspector connected to the engine and shared scene target.
    pub fn new(
        engine: Rc<RefCell<EngineBridge>>,
        inspector_target: Rc<RefCell<InspectorTarget>>,
    ) -> Self {
        Self {
            entity_id: None,
            engine,
            inspector_target,
            overlay: Rc::new(RefCell::new(OverlayState::default())),
            dropdown_trigger_bounds: new_trigger_bounds_map(),
            hierarchy_cache: Rc::new(RefCell::new(Vec::new())),
            asset_editors: Rc::new(RefCell::new(HashMap::new())),
            scroll_handle: ScrollHandle::new(),
            collapsed_components: HashSet::new(),
            show_add_component: false,
            locked_uuid: None,
            add_comp_search: None,
            add_comp_query: String::new(),
            add_comp_search_generation: Rc::new(Cell::new(0)),
            on_spawn_inspector: None,
            active_scrub: Rc::new(RefCell::new(None)),
            numeric_editor: Rc::new(RefCell::new(None)),
            name_input: None,
            cached_comp_key: None,
            cached_extra_comps: Vec::new(),
            cached_ext_json: Rc::new(RefCell::new(HashMap::new())),
            cached_asset_meta: RefCell::new(None),
            asset_details_path: Rc::new(RefCell::new(None)),
            text_inputs: Rc::new(RefCell::new(HashMap::new())),
        }
    }

    /// Shares hierarchy and asset-editor caches with this panel.
    pub fn set_shared_caches(
        &mut self,
        hierarchy_cache: Rc<RefCell<Vec<HierarchyNodeJson>>>,
        asset_editors: Rc<RefCell<HashMap<u64, Entity<AssetEditorPanel>>>>,
    ) {
        self.hierarchy_cache = hierarchy_cache;
        self.asset_editors = asset_editors;
    }

    /// Shares the Content Browser's selected asset with the details section.
    pub fn set_asset_details_path(&mut self, path: Rc<RefCell<Option<PathBuf>>>) {
        self.asset_details_path = path;
    }

    /// Reports whether a numeric field is currently being scrubbed.
    pub fn is_scrubbing(&self) -> bool {
        self.active_scrub.borrow().is_some()
    }

    /// Sets the callback used to spawn a related editor or asset.
    pub fn set_on_spawn(&mut self, cb: Rc<dyn Fn(&mut Window, &mut App)>) {
        self.on_spawn_inspector = Some(cb);
    }

    fn ensure_add_comp_search(&mut self, cx: &mut Context<Self>) -> Entity<TextInput> {
        if let Some(ent) = &self.add_comp_search {
            return ent.clone();
        }
        let owner = cx.entity().downgrade();
        let generation = self.add_comp_search_generation.clone();
        let ent = cx.new(|cx| {
            TextInput::new("Search components...", cx)
                .with_leading_icon(Icon::Search)
                .with_clearable(true)
                .with_compact(true)
                .on_debounced_change(
                    owner,
                    generation,
                    Duration::from_millis(100),
                    |this, value, cx| {
                        let query = value.trim().to_ascii_lowercase();
                        if this.add_comp_query != query {
                            this.add_comp_query = query;
                            cx.notify();
                        }
                    },
                )
        });
        self.add_comp_search = Some(ent.clone());
        ent
    }

    /// Connects the Inspector to workspace overlay state.
    pub fn set_overlay(&mut self, overlay: Rc<RefCell<OverlayState>>) {
        self.overlay = overlay;
    }

    /// Returns focus targets exposed by this panel.
    pub fn focus_handles(&self, cx: &App) -> Vec<FocusHandle> {
        let mut out = Vec::new();
        if let Some((_, _, ent)) = &self.name_input {
            out.push(ent.read(cx).focus_handle.clone());
        }
        if let Some((_, num_ent)) = &*self.numeric_editor.borrow() {
            out.push(num_ent.read(cx).focus_handle.clone());
        }
        for (_, ent) in self.text_inputs.borrow().values() {
            out.push(ent.read(cx).focus_handle.clone());
        }
        out
    }

    /// Refreshes the shared hierarchy snapshot when the engine marks it dirty.
    pub fn refresh_hierarchy_if_dirty(&self) {
        if self.engine.borrow().take_hierarchy_dirty() {
            let fresh = self.engine.borrow().scene_hierarchy();
            *self.hierarchy_cache.borrow_mut() = fresh;
        }
    }

    /// Commits the active numeric edit and reports whether it was handled.
    pub fn commit_numeric_edit(&self, cx: &mut App) -> bool {
        let taken = self.numeric_editor.borrow_mut().take();
        if let Some((_, ent)) = taken {
            let parsed = ent.read(cx).parse_and_clamp();
            let on_commit = ent.read(cx).on_commit.clone();
            if let Some(v) = parsed {
                on_commit(v, cx);
                self.refresh_hierarchy_if_dirty();
            }
            notify_editor_views(EditorViewKind::Inspector, cx);
            return true;
        }
        false
    }

    /// Routes a root-level pointer move to an active numeric scrub.
    pub fn handle_root_mouse_move(&self, ev: &MouseMoveEvent, cx: &mut App) {
        if ev.pressed_button != Some(MouseButton::Left) {
            let finished = self.active_scrub.borrow_mut().take();
            if let Some(scrub) = finished {
                if scrub.did_drag {
                    (scrub.apply)(scrub.last_val);
                    self.refresh_hierarchy_if_dirty();
                }
                notify_editor_views(EditorViewKind::Inspector, cx);
            }
            return;
        }

        let apply_call = {
            let mut scrub_ref = self.active_scrub.borrow_mut();
            if let Some(scrub) = scrub_ref.as_mut() {
                let dx = f32::from(ev.position.x) - scrub.start_x;
                if !scrub.did_drag && dx.abs() >= 3.0 {
                    scrub.did_drag = true;
                }
                if scrub.did_drag {
                    let next = scrub.start_val + dx * scrub.step;
                    scrub.last_val = next;
                    Some((next, scrub.apply.clone()))
                } else {
                    None
                }
            } else {
                None
            }
        };

        if let Some((next, apply)) = apply_call {
            (apply)(next);
            self.refresh_hierarchy_if_dirty();
            notify_editor_views(EditorViewKind::Inspector, cx);
        }
    }

    /// Finishes an active numeric scrub on pointer release.
    pub fn handle_root_mouse_up(&self, window: &mut Window, cx: &mut App) -> bool {
        let finished = self.active_scrub.borrow_mut().take();
        if let Some(scrub) = finished {
            if scrub.did_drag {
                (scrub.apply)(scrub.last_val);
                self.refresh_hierarchy_if_dirty();
            } else {
                let key = scrub.key.clone();
                let apply = scrub.apply.clone();
                let ent = cx.new(|cx| {
                    InlineNumericEditor::new(
                        key.clone(),
                        scrub.start_val,
                        false,
                        None,
                        Rc::new(move |val, _| apply(val)),
                        window,
                        cx,
                    )
                });
                *self.numeric_editor.borrow_mut() = Some((key, ent));
            }
            notify_editor_views(EditorViewKind::Inspector, cx);
            return true;
        }
        false
    }

    fn sync_name_input(
        &mut self,
        uuid: u64,
        current_name: &str,
        window: &Window,
        cx: &mut Context<Self>,
    ) -> Entity<TextInput> {
        let need_rebuild = match &self.name_input {
            Some((prev_id, prev_synced, ent)) => {
                if *prev_id != uuid {
                    true
                } else if prev_synced != current_name
                    && !ent.read(cx).focus_handle.is_focused(window)
                {
                    ent.update(cx, |ti, _| ti.set_value(current_name.to_string()));
                    false
                } else {
                    false
                }
            }
            None => true,
        };

        if let Some((_, prev_synced, ent)) = &mut self.name_input {
            if !need_rebuild {
                *prev_synced = current_name.to_string();
                return ent.clone();
            }
        }

        let eng = self.engine.clone();
        let init_name = current_name.to_string();
        let ent = cx.new(|cx| {
            TextInput::new("Entity name", cx)
                .with_value(init_name)
                .with_compact(true)
                .on_submit(move |val, _, cx| {
                    let clean = val.trim();
                    if !clean.is_empty() {
                        eng.borrow().rename_entity(uuid, clean);
                        notify_scene_views(cx);
                    }
                })
        });
        self.name_input = Some((uuid, current_name.to_string(), ent.clone()));
        ent
    }

    /// Renders the active target's component or asset property controls.
    // Routes the inspector to the selected entity or asset.
    pub fn render_panel(
        &mut self,
        hierarchy: &[HierarchyNodeJson],
        selected_uuid: Option<u64>,
        asset_editors: &HashMap<u64, Entity<AssetEditorPanel>>,
        window: &mut Window,
        cx: &mut Context<Self>,
    ) -> AnyElement {
        let target = self.inspector_target.borrow().clone();
        let effective_uuid = self.locked_uuid.or(match target {
            InspectorTarget::Entity(uid) => Some(uid),
            InspectorTarget::None => selected_uuid,
            InspectorTarget::Asset(_) | InspectorTarget::AssetEditor(_) => selected_uuid,
        });
        let resolved_node =
            effective_uuid.and_then(|id| find_entity_in_tree(hierarchy, id).cloned());
        let is_locked = self.locked_uuid.is_some();

        let (subtitle, body): (String, AnyElement) = if is_locked {
            if let Some(node) = resolved_node.as_ref() {
                (
                    format!("Locked: {}", node.name),
                    self.render_entity_inspector(node, window, cx),
                )
            } else {
                (
                    "Locked (missing)".to_string(),
                    div()
                        .p_4()
                        .text_size(font_xs())
                        .text_color(c(TEXT_MUTED))
                        .child("Locked entity no longer exists in scene.")
                        .into_any_element(),
                )
            }
        } else {
            match &target {
                InspectorTarget::Entity(_) | InspectorTarget::None => {
                    if let Some(node) = resolved_node.as_ref() {
                        (
                            "Entity".to_string(),
                            self.render_entity_inspector(node, window, cx),
                        )
                    } else {
                        (
                            "Nothing Selected".to_string(),
                            div()
                                .p_4()
                                .text_size(font_xs())
                                .text_color(c(TEXT_MUTED))
                                .child("Select an entity in the Hierarchy or Viewport to inspect.")
                                .into_any_element(),
                        )
                    }
                }
                InspectorTarget::Asset(path) => {
                    ("Asset".to_string(), self.render_asset_inspector(path, cx))
                }
                InspectorTarget::AssetEditor(handle) => {
                    if let Some(ae) = asset_editors.get(handle) {
                        ae.update(cx, |panel, cx| {
                            let label = if panel.last_name.is_empty() {
                                "Asset Editor".to_string()
                            } else {
                                format!("Editing: {}", panel.last_name)
                            };
                            (label, panel.render_inspector_sidebar(window, cx))
                        })
                    } else {
                        (
                            "Asset Editor".to_string(),
                            div()
                                .p_4()
                                .text_size(font_xs())
                                .text_color(c(TEXT_MUTED))
                                .child("Asset editor tab is no longer open.")
                                .into_any_element(),
                        )
                    }
                }
            }
        };

        let asset_details_path = self.asset_details_path.borrow().clone();
        let asset_details = self.render_asset_details_section(asset_details_path.as_ref(), cx);
        let lock_target_uid = resolved_node.as_ref().map(|n| n.raw_id);
        let spawn_cb = self.on_spawn_inspector.clone();

        div()
            .id("inspector-panel")
            .size_full()
            .flex()
            .flex_col()
            .bg(c(PANEL_BG))
            .font_family(FONT_UI)
            .on_mouse_down(
                MouseButton::Left,
                cx.listener(|this, _, _, cx| {
                    let _ = this.commit_numeric_edit(cx);
                }),
            )
            .on_mouse_move(cx.listener(|this, ev: &MouseMoveEvent, _, cx| {
                if this.is_scrubbing() {
                    this.handle_root_mouse_move(ev, cx);
                    cx.stop_propagation();
                }
            }))
            .on_mouse_up(
                MouseButton::Left,
                cx.listener(|this, _, window, cx| {
                    this.handle_root_mouse_up(window, cx);
                }),
            )
            // Panel header
            .child(
                div()
                    .h(px(30.0))
                    .px_2p5()
                    .flex()
                    .items_center()
                    .justify_between()
                    .bg(c(HEADER_BG))
                    .border_b_1()
                    .border_color(c(BORDER_SUBTLE))
                    .child(
                        div()
                            .flex()
                            .items_center()
                            .gap_1p5()
                            .child(lucide_icon(Icon::SlidersHorizontal, 13.0, ACCENT_CAMERA))
                            .child(
                                div()
                                    .text_size(font_sm())
                                    .font_weight(gpui::FontWeight::SEMIBOLD)
                                    .text_color(c(TEXT))
                                    .child("Inspector"),
                            ),
                    )
                    .child(
                        div()
                            .flex()
                            .items_center()
                            .gap_1()
                            .child(ui_badge(subtitle, None))
                            .child(
                                icon_button("insp-lock-btn", Icon::Lock, is_locked, 20.0)
                                    .on_click(cx.listener(move |this, _, _, cx| {
                                        if this.locked_uuid.is_some() {
                                            this.locked_uuid = None;
                                        } else if let Some(uid) = lock_target_uid {
                                            this.locked_uuid = Some(uid);
                                        }
                                        cx.notify();
                                    }))
                                    .with_tooltip(
                                        "insp-lock-btn",
                                        "Lock Inspector to Current Entity",
                                    ),
                            )
                            .when_some(spawn_cb, |d, cb| {
                                d.child(
                                    icon_button("insp-spawn-btn", Icon::Plus, false, 20.0)
                                        .on_click(move |_, win, cx| cb(win, cx))
                                        .with_tooltip(
                                            "insp-spawn-btn",
                                            "Open Another Inspector Tab",
                                        ),
                                )
                            }),
                    ),
            )
            // Scroll body
            .child(scroll_area(
                "inspector-scroll",
                &self.scroll_handle,
                AxisMode::Both,
                div()
                    .flex()
                    .flex_col()
                    .child(body)
                    .child(asset_details)
                    .into_any_element(),
            ))
            .into_any_element()
    }

    // Read-only asset metadata shown in the inspector.
    fn render_asset_details_section(
        &self,
        path: Option<&PathBuf>,
        cx: &mut Context<Self>,
    ) -> AnyElement {
        let details = if let Some(path) = path {
            self.render_asset_inspector(path, cx)
        } else {
            div()
                .p_3()
                .text_size(font_xs())
                .text_color(c(TEXT_MUTED))
                .child("Select an asset in the Content Browser to see its details.")
                .into_any_element()
        };

        div()
            .mx_2()
            .mb_2()
            .rounded(px(RADIUS_MD))
            .border_1()
            .border_color(c(BORDER_SUBTLE))
            .flex()
            .flex_col()
            .overflow_hidden()
            .child(
                div()
                    .h(px(28.0))
                    .px_2p5()
                    .bg(c(HEADER_BG))
                    .border_b_1()
                    .border_color(c(BORDER_SUBTLE))
                    .flex()
                    .items_center()
                    .gap_1p5()
                    .child(lucide_icon(Icon::File, 13.0, ACCENT_CAMERA))
                    .child(
                        div()
                            .text_size(font_sm())
                            .font_weight(gpui::FontWeight::SEMIBOLD)
                            .text_color(c(TEXT))
                            .child("Asset Details"),
                    ),
            )
            .child(details)
            .into_any_element()
    }

    // Asset details and editor-specific property controls.
    fn render_asset_inspector(&self, path: &PathBuf, cx: &mut Context<Self>) -> AnyElement {
        let name = path
            .file_name()
            .map(|n| n.to_string_lossy().into_owned())
            .unwrap_or_else(|| path.to_string_lossy().into_owned());
        let is_dir = path.is_dir();
        let ext = path
            .extension()
            .map(|e| e.to_string_lossy().to_ascii_lowercase())
            .unwrap_or_default();
        let size_str = if is_dir {
            "Folder".to_string()
        } else {
            let cached = self
                .cached_asset_meta
                .borrow()
                .as_ref()
                .filter(|(p, _)| p == path)
                .map(|(_, s)| s.clone());
            if let Some(s) = cached {
                s
            } else {
                let s = if let Ok(meta) = std::fs::metadata(path) {
                    let b = meta.len();
                    if b < 1024 {
                        format!("{b} B")
                    } else if b < 1024 * 1024 {
                        format!("{:.1} KB", b as f64 / 1024.0)
                    } else {
                        format!("{:.2} MB", b as f64 / (1024.0 * 1024.0))
                    }
                } else {
                    "Unknown".to_string()
                };
                *self.cached_asset_meta.borrow_mut() = Some((path.clone(), s.clone()));
                s
            }
        };
        let type_label = if is_dir {
            "Directory".to_string()
        } else if ext.is_empty() {
            "File".to_string()
        } else {
            format!(".{ext}")
        };
        let path_str = path.to_string_lossy().into_owned();
        let open_path = path_str.clone();

        div()
            .p_2()
            .flex()
            .flex_col()
            .gap_2()
            .child(
                div()
                    .p_2p5()
                    .rounded(px(RADIUS_MD))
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
                                    .min_w_0()
                                    .child(lucide_icon(
                                        if is_dir { Icon::Folder } else { Icon::File },
                                        14.0,
                                        ACCENT_CAMERA,
                                    ))
                                    .child(
                                        div()
                                            .text_size(font_md())
                                            .font_weight(gpui::FontWeight::SEMIBOLD)
                                            .text_color(c(TEXT))
                                            .truncate()
                                            .child(name),
                                    ),
                            )
                            .child(ui_badge(type_label, None)),
                    )
                    .child(kv_row("Size", size_str))
                    .child(
                        div()
                            .id("insp-asset-path")
                            .child(kv_row("Path", path_str.clone()))
                            .with_tooltip("insp-asset-path-tip", path_str.clone()),
                    ),
            )
            .when(ext == "cs" || ext == "lua", |this| {
                let info = self.engine.borrow().script_exposed_fields_json(&path_str);
                let fields = info
                    .get("fields")
                    .and_then(|v| v.as_array())
                    .cloned()
                    .unwrap_or_default();
                let cls = info
                    .get("className")
                    .and_then(|v| v.as_str())
                    .unwrap_or("")
                    .to_string();
                let mut card = div()
                    .p_2p5()
                    .rounded(px(RADIUS_MD))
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
                            .child(
                                div()
                                    .text_size(font_xs())
                                    .font_weight(gpui::FontWeight::SEMIBOLD)
                                    .text_color(c(TEXT))
                                    .child("Exposed Fields"),
                            )
                            .child(ui_badge(format!("{}", fields.len()), None)),
                    );
                if !cls.is_empty() {
                    card = card.child(kv_row("Class", cls));
                }
                if fields.is_empty() {
                    card = card.child(
                        div()
                            .text_size(font_xs())
                            .text_color(c(TEXT_MUTED))
                            .child(if ext == "cs" {
                                "No exposed fields. Use [SerializeField] or public fields and rebuild C#."
                            } else {
                                "No exposed fields declared in this Lua script."
                            }),
                    );
                } else {
                    for f in &fields {
                        let fname = f.get("name").and_then(|v| v.as_str()).unwrap_or("field");
                        let ftype = f.get("type").and_then(|v| v.as_str()).unwrap_or("Any");
                        let def_str = match f.get("defaultValue") {
                            Some(serde_json::Value::Null) | None => "—".to_string(),
                            Some(serde_json::Value::String(s)) => format!("\"{s}\""),
                            Some(other) => other.to_string(),
                        };
                        card = card.child(
                            div()
                                .flex()
                                .items_center()
                                .justify_between()
                                .gap_2()
                                .text_size(font_xs())
                                .child(
                                    div()
                                        .flex()
                                        .items_center()
                                        .gap_1()
                                        .min_w_0()
                                        .child(
                                            div()
                                                .text_color(c(TEXT_SECONDARY))
                                                .truncate()
                                                .child(fname.to_string()),
                                        )
                                        .child(ui_badge(ftype.to_string(), None)),
                                )
                                .child(
                                    div()
                                        .font_family(FONT_MONO)
                                        .text_color(c(TEXT_MUTED))
                                        .child(def_str),
                                ),
                        );
                    }
                }
                this.child(card)
            })
            .when(ext == "ixscene", |this| {
                this.child(
                    ui_button(
                        "inspector-open-scene",
                        "Open Scene",
                        ButtonVariant::Primary,
                        ButtonSize::Sm,
                        Some(Icon::Globe),
                    )
                    .on_click(cx.listener(move |this, _, _, cx| {
                        this.engine.borrow_mut().scene_open(&open_path);
                        *this.inspector_target.borrow_mut() = InspectorTarget::None;
                        cx.notify();
                    })),
                )
            })
            .into_any_element()
    }

    // Entity header and the stack of component cards.
    fn render_entity_inspector(
        &mut self,
        node: &HierarchyNodeJson,
        window: &mut Window,
        cx: &mut Context<Self>,
    ) -> AnyElement {
        let uuid = node.raw_id;
        let is_active = node.is_active;
        let name = if node.name.is_empty() {
            format!("Entity {uuid}")
        } else {
            node.name.clone()
        };

        let name_ent = self.sync_name_input(uuid, &name, window, cx);
        let eng_active = self.engine.clone();
        let is_folder = !node.children.is_empty() && node.components.len() <= 1;
        let subtree_count = count_entities_in_tree(&node.children);

        // Merge serialized components with any dynamically added C++ components (cached per entity+revision+epoch)
        let mut all_comps = node.components.clone();
        let existing_types: HashSet<String> = all_comps
            .iter()
            .filter_map(|c| {
                c.get("type")
                    .and_then(|v| v.as_str())
                    .map(|s| s.to_string())
            })
            .collect();
        {
            let eng = self.engine.borrow();
            let key = (uuid, eng.scene_revision(), eng.component_cache_epoch());
            if self.cached_comp_key != Some(key) {
                self.cached_comp_key = Some(key);
                self.cached_ext_json.borrow_mut().clear();
                self.cached_extra_comps.clear();
                for &(ctype, dname, cid) in ALL_INSPECTABLE_COMPONENTS {
                    if !existing_types.contains(ctype) && eng.has_component(uuid, cid) {
                        self.cached_extra_comps.push(serde_json::json!({
                            "type": ctype,
                            "displayName": dname,
                        }));
                    }
                }
            }
            all_comps.extend(self.cached_extra_comps.iter().cloned());
        }

        let (add_search_input, add_query) = if self.show_add_component {
            let s_ent = self.ensure_add_comp_search(cx);
            (Some(s_ent), self.add_comp_query.clone())
        } else {
            (None, String::new())
        };

        let categories = [
            "Core",
            "Camera",
            "Gameplay",
            "UI",
            "Lighting",
            "Mesh",
            "World",
            "VFX",
            "2D",
            "Physics",
            "Audio",
            "AI",
            "Network",
            "Scripting",
        ];

        div()
            .p_2()
            .flex()
            .flex_col()
            .gap_2()
            // Folder Summary Card when inspecting a Folder
            .when(is_folder, |this| {
                let eng_ungrp = self.engine.clone();
                let tgt_ungrp = self.inspector_target.clone();
                this.child(
                    div()
                        .p_2()
                        .rounded(px(RADIUS_MD))
                        .bg(c(SURFACE))
                        .border_1()
                        .border_color(c(BORDER_SUBTLE))
                        .flex()
                        .items_center()
                        .justify_between()
                        .child(
                            div()
                                .flex()
                                .items_center()
                                .gap_1p5()
                                .child(lucide_icon(Icon::FolderOpen, 14.0, STATUS_WARNING))
                                .child(
                                    div()
                                        .text_size(font_xs())
                                        .text_color(c(TEXT_SECONDARY))
                                        .child(format!(
                                            "Folder: {} direct / {} total children",
                                            node.children.len(),
                                            subtree_count
                                        )),
                                ),
                        )
                        .child(
                            ui_button(
                                "insp-ungroup-folder",
                                "Ungroup",
                                ButtonVariant::Secondary,
                                ButtonSize::Xs,
                                Some(Icon::FolderOpen),
                            )
                            .on_click(move |_, _, cx| {
                                if eng_ungrp.borrow_mut().ungroup_folder(uuid) {
                                    *tgt_ungrp.borrow_mut() = InspectorTarget::None;
                                }
                                notify_scene_views(cx);
                            }),
                        ),
                )
            })
            // Rounded Entity Header Card
            .child(
                div()
                    .p_2p5()
                    .rounded(px(RADIUS_MD))
                    .bg(c(SURFACE))
                    .border_1()
                    .border_color(c(BORDER_SUBTLE))
                    .flex()
                    .flex_col()
                    .gap_1()
                    // Name Input & Entity Active Switcher
                    .child(
                        div()
                            .flex()
                            .flex_row()
                            .gap_1()
                            .items_center()
                            .child(name_ent)
                            .child(ui_switch(
                                "inspector-active-toggle",
                                is_active,
                                move |_, cx| {
                                    eng_active.borrow().set_entity_active(uuid, !is_active);
                                    notify_scene_views(cx);
                                },
                            )),
                    )
                    // UUID
                    .child(
                        div().child(
                            div()
                                .text_size(font_xs())
                                .text_color(c(TEXT_MUTED))
                                .child(format!("UUID: {uuid}")),
                        ),
                    )
                    .child(
                        div()
                            .flex()
                            .items_center()
                            .gap_1()
                            .child(
                                ui_button(
                                    "inspector-add-comp-btn",
                                    "Add Component",
                                    if self.show_add_component {
                                        ButtonVariant::Primary
                                    } else {
                                        ButtonVariant::Secondary
                                    },
                                    ButtonSize::Xs,
                                    Some(Icon::Plus),
                                )
                                .flex_1()
                                .on_click(cx.listener(
                                    |this, _, _, cx| {
                                        this.show_add_component = !this.show_add_component;
                                        cx.notify();
                                    },
                                )),
                            )
                            .child(
                                icon_button("inspector-dup-btn", Icon::Copy, false, 20.0).on_click(
                                    cx.listener(move |this, _, _, cx| {
                                        if let Some(new_id) =
                                            this.engine.borrow_mut().duplicate_entity(uuid)
                                        {
                                            *this.inspector_target.borrow_mut() =
                                                InspectorTarget::Entity(new_id);
                                        }
                                        cx.notify();
                                    }),
                                ),
                            )
                            .child(
                                ui_button(
                                    "inspector-del-btn",
                                    "",
                                    ButtonVariant::Destructive,
                                    ButtonSize::IconSm,
                                    Some(Icon::Trash2),
                                )
                                .on_click(cx.listener(
                                    move |this, _, _, cx| {
                                        if this.engine.borrow_mut().delete_entity(uuid) {
                                            *this.inspector_target.borrow_mut() =
                                                InspectorTarget::None;
                                        }
                                        cx.notify();
                                    },
                                )),
                            ),
                    ),
            )
            // Searchable Categorized Add Component Popover
            .when(self.show_add_component, |this| {
                let eng_has = self.engine.borrow();
                let cat_blocks: Vec<AnyElement> = categories
                    .iter()
                    .filter_map(|&cat| {
                        let matching: Vec<(usize, &'static str, i32, bool)> = ADDABLE_COMPONENTS
                            .iter()
                            .enumerate()
                            .filter(|(_, (label, c_cat, _))| {
                                *c_cat == cat
                                    && (add_query.is_empty()
                                        || label.to_ascii_lowercase().contains(&add_query)
                                        || cat.to_ascii_lowercase().contains(&add_query))
                            })
                            .map(|(idx, (lbl, _, cid))| {
                                let attached = existing_types
                                    .iter()
                                    .any(|t| comp_type_from_str(t) == Some(*cid))
                                    || eng_has.has_component(uuid, *cid);
                                (idx, *lbl, *cid, attached)
                            })
                            .collect();
                        if matching.is_empty() {
                            return None;
                        }
                        Some(
                            div()
                                .flex()
                                .flex_col()
                                .gap_0p5()
                                .child(
                                    div()
                                        .text_size(font_xs())
                                        .font_weight(gpui::FontWeight::SEMIBOLD)
                                        .text_color(c(TEXT_MUTED))
                                        .child(cat),
                                )
                                .child(div().flex().flex_wrap().gap_1().children(
                                    matching.into_iter().map(|(idx, label, cid, attached)| {
                                        div()
                                            .id(("add-comp-item", idx))
                                            .h(px(20.0))
                                            .px_1p5()
                                            .rounded(px(RADIUS_SM))
                                            .flex()
                                            .items_center()
                                            .gap_1()
                                            .bg(c(BTN_BG))
                                            .border_1()
                                            .border_color(c(BORDER_SUBTLE))
                                            .text_size(font_xs())
                                            .text_color(c(if attached {
                                                TEXT_MUTED
                                            } else {
                                                TEXT_SECONDARY
                                            }))
                                            .when(!attached, |d| {
                                                d.cursor_pointer()
                                                    .hover(|s| {
                                                        s.bg(c(BTN_HOVER))
                                                            .border_color(c(BORDER_STRONG))
                                                            .text_color(c(TEXT))
                                                    })
                                                    .on_click(cx.listener(move |this, _, _, cx| {
                                                        this.engine
                                                            .borrow()
                                                            .add_component(uuid, cid);
                                                        this.show_add_component = false;
                                                        cx.notify();
                                                    }))
                                            })
                                            .child(label)
                                            .when(attached, |d| d.child(ui_badge("Added", None)))
                                    }),
                                ))
                                .into_any_element(),
                        )
                    })
                    .collect();
                drop(eng_has);

                this.child(
                    div()
                        .p_2()
                        .rounded(px(RADIUS_MD))
                        .bg(c(POPOVER_BG))
                        .border_1()
                        .border_color(c(BORDER))
                        .flex()
                        .flex_col()
                        .gap_1p5()
                        .when_some(add_search_input, |d, input| d.child(input))
                        .child(
                            div()
                                .id("add-comp-cat-scroll")
                                .max_h(px(260.0))
                                .overflow_y_scroll()
                                .flex()
                                .flex_col()
                                .gap_1p5()
                                .children(cat_blocks),
                        ),
                )
            })
            // Component cards
            .children(
                all_comps
                    .iter()
                    .enumerate()
                    .map(|(idx, comp)| self.render_component_card(uuid, idx, comp, window, cx)),
            )
            .into_any_element()
    }

    // Component header, actions and expandable property body.
    fn render_component_card(
        &self,
        uuid: u64,
        idx: usize,
        comp: &Value,
        window: &mut Window,
        cx: &mut Context<Self>,
    ) -> AnyElement {
        let comp_type = comp
            .get("type")
            .and_then(|v| v.as_str())
            .unwrap_or("Unknown");

        let display_name = comp
            .get("displayName")
            .and_then(|v| v.as_str())
            .unwrap_or(comp_type)
            .to_string();

        let collapse_key = format!("{uuid}:{comp_type}");
        let is_collapsed = self.collapsed_components.contains(&collapse_key);
        let can_remove = comp_type != "Transform" && comp_type_from_str(comp_type).is_some();
        let comp_type_id = comp_type_from_str(comp_type).unwrap_or(0);
        let (ico, accent) = component_icon_and_accent(comp_type);

        let mut component_state = comp.clone();
        if let Some(component_type_id) = comp_type_from_str(comp_type) {
            let current_state = self
                .engine
                .borrow()
                .component_get_json(uuid, component_type_id);
            if let (Some(component), Some(current)) =
                (component_state.as_object_mut(), current_state.as_object())
            {
                for (key, value) in current {
                    component.insert(key.clone(), value.clone());
                }
            }
        }

        let body = if is_collapsed {
            div().into_any_element()
        } else {
            div()
                .flex()
                .flex_col()
                .child(self.render_component_body(uuid, comp_type, &component_state, window, cx))
                .into_any_element()
        };

        let view_toggle = cx.entity().clone();
        let key_toggle = collapse_key.clone();
        let on_menu: Option<Rc<dyn Fn(Point<Pixels>, &mut Window, &mut App)>> = if can_remove {
            let eng = self.engine.clone();
            let ov = self.overlay.clone();
            let key_m = collapse_key.clone();
            let view_m = cx.entity().clone();
            Some(Rc::new(move |pos, _, cx| {
                let eng_rm = eng.clone();
                let view_col = view_m.clone();
                let key_col = key_m.clone();
                let items = vec![
                    MenuItem::action(
                        if is_collapsed { "Expand" } else { "Collapse" },
                        move |_, cx| {
                            view_col.update(cx, |panel, cx| {
                                if !panel.collapsed_components.remove(&key_col) {
                                    panel.collapsed_components.insert(key_col.clone());
                                }
                                cx.notify();
                            });
                        },
                    ),
                    MenuItem::Separator,
                    MenuItem::action("Remove Component", move |_, cx| {
                        eng_rm.borrow().remove_component(uuid, comp_type_id);
                        notify_scene_views(cx);
                    })
                    .with_icon(Icon::Trash2, None)
                    .destructive(),
                ];
                ov.borrow_mut().open_context_menu(pos, items);
                notify_overlay_views(cx);
            }))
        } else {
            None
        };

        collapsible_card(
            ("comp-hdr", idx),
            display_name,
            ico,
            accent,
            true,
            is_collapsed,
            move |_, cx| {
                view_toggle.update(cx, |panel, cx| {
                    if !panel.collapsed_components.remove(&key_toggle) {
                        panel.collapsed_components.insert(key_toggle.clone());
                    }
                    cx.notify();
                });
            },
            on_menu,
            body,
        )
    }

    // Property controls for the selected component type.
    fn render_component_body(
        &self,
        uuid: u64,
        comp_type: &str,
        comp: &Value,
        window: &mut Window,
        cx: &mut Context<Self>,
    ) -> AnyElement {
        match comp_type {
            "Transform" => {
                let pos = json_vec3(comp, "position", [0.0, 0.0, 0.0]);
                let rot = json_vec3(comp, "rotation", [0.0, 0.0, 0.0]);
                let scale = json_vec3(comp, "scale", [1.0, 1.0, 1.0]);
                let eng = self.engine.clone();
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(self.vec3_scrub(
                        uuid,
                        "Position",
                        "tr_p",
                        pos,
                        [0.0, 0.0, 0.0],
                        0.05,
                        cx,
                        {
                            let eng = eng.clone();
                            move |v| {
                                eng.borrow().set_entity_transform(uuid, v, rot, scale);
                            }
                        },
                    ))
                    .child(self.vec3_scrub(
                        uuid,
                        "Rotation",
                        "tr_r",
                        rot,
                        [0.0, 0.0, 0.0],
                        0.5,
                        cx,
                        {
                            let eng = eng.clone();
                            move |v| {
                                eng.borrow().set_entity_transform(uuid, pos, v, scale);
                            }
                        },
                    ))
                    .child(self.vec3_scrub(
                        uuid,
                        "Scale",
                        "tr_s",
                        scale,
                        [1.0, 1.0, 1.0],
                        0.02,
                        cx,
                        {
                            let eng = eng.clone();
                            move |v| {
                                eng.borrow().set_entity_transform(uuid, pos, rot, v);
                            }
                        },
                    ))
                    .into_any_element()
            }
            "Camera" => {
                let camera = comp;
                let pp = camera.get("postProcessing").unwrap_or(&Value::Null);
                let cg = pp.get("colorGrading").unwrap_or(&Value::Null);
                let ae = pp.get("autoExposure").unwrap_or(&Value::Null);
                let lens = camera.get("lens").unwrap_or(&Value::Null);
                let projection = json_i32(camera, "projectionType", 1).clamp(0, 1);
                let aspect = json_i32(camera, "aspectPreset", 0).clamp(0, 5);
                let primary = json_bool(camera, "primary", false);
                let fov = json_f32(camera, "fov", 45.0);
                let near = json_f32(camera, "nearPlane", 0.1);
                let far = json_f32(camera, "farPlane", 1000.0);
                let ortho = json_f32(camera, "orthoSize", 10.0);
                let eng = self.engine.clone();
                let mut rows = vec![
                    self.segmented_pair("Projection", "cam_proj", "Perspective", "Orthographic", projection == 1, cx, {
                        let eng = eng.clone();
                        move |is_perspective| patch_component(&eng, uuid, 5, serde_json::json!({ "projectionType": if is_perspective { 1 } else { 0 } }))
                    }),
                    self.cycle_row("Aspect Ratio", ["Free", "16:9", "16:10", "4:3", "21:9", "1:1"][aspect as usize], "cam_aspect", cx, {
                        let eng = eng.clone();
                        move || patch_component(&eng, uuid, 5, serde_json::json!({ "aspectPreset": (aspect + 1) % 6 }))
                    }),
                    self.bool_row("Primary", "cam_primary", primary, {
                        let eng = eng.clone();
                        move |value| patch_component(&eng, uuid, 5, serde_json::json!({ "primary": value }))
                    }),
                    self.float_row(uuid, "Near", "cam_near", near, 0.025, cx, {
                        let eng = eng.clone();
                        move |v| patch_component(&eng, uuid, 5, serde_json::json!({ "nearPlane": v.max(0.0) }))
                    }),
                    self.float_row(uuid, "Far", "cam_far", far, 0.025, cx, {
                        let eng = eng.clone();
                        move |v| patch_component(&eng, uuid, 5, serde_json::json!({ "farPlane": v.max(0.0) }))
                    }),
                ];
                if projection == 1 {
                    rows.push(self.float_row(uuid, "FOV", "cam_fov", fov, 0.025, cx, {
                        let eng = eng.clone();
                        move |v| {
                            patch_component(&eng, uuid, 5, serde_json::json!({ "fov": v.max(0.0) }))
                        }
                    }));
                } else {
                    rows.push(
                        self.float_row(uuid, "Ortho Size", "cam_ortho", ortho, 0.025, cx, {
                            let eng = eng.clone();
                            move |v| {
                                patch_component(
                                    &eng,
                                    uuid,
                                    5,
                                    serde_json::json!({ "orthoSize": v.max(0.0) }),
                                )
                            }
                        }),
                    );
                }
                let mut sections = vec![
                    self.inspector_group(
                        uuid,
                        "Camera",
                        "cam-main",
                        div()
                            .flex()
                            .flex_col()
                            .gap_1p5()
                            .children(rows)
                            .into_any_element(),
                        cx,
                    ),
                ];

                let dof_enabled = json_bool(lens, "enabledDOF", false);
                let mut dof_rows = vec![self.bool_row("Enable DOF", "cam_dof", dof_enabled, {
                    let eng = eng.clone();
                    move |value| {
                        patch_component(
                            &eng,
                            uuid,
                            5,
                            serde_json::json!({ "lens": { "enabledDOF": value } }),
                        )
                    }
                })];
                for (label, key, id, value, step, min) in [
                    (
                        "Focal Length",
                        "focalLength",
                        "cam_focal_len",
                        json_f32(lens, "focalLength", 50.0),
                        0.1,
                        0.0,
                    ),
                    (
                        "Focal Distance",
                        "focalDistance",
                        "cam_focal_dist",
                        json_f32(lens, "focalDistance", 10.0),
                        0.05,
                        0.0,
                    ),
                    (
                        "fStop",
                        "fStop",
                        "cam_fstop",
                        json_f32(lens, "fStop", 2.8),
                        0.05,
                        0.0,
                    ),
                    (
                        "Focus Range",
                        "focusRange",
                        "cam_focus_range",
                        json_f32(lens, "focusRange", 5.0),
                        0.05,
                        0.0,
                    ),
                    (
                        "Blur Amount",
                        "blurAmount",
                        "cam_blur",
                        json_f32(lens, "blurAmount", 1.0),
                        0.05,
                        0.0,
                    ),
                ] {
                    dof_rows.push(self.float_row(uuid, label, id, value, step, cx, {
                        let eng = eng.clone();
                        move |v| {
                            patch_component(
                                &eng,
                                uuid,
                                5,
                                serde_json::json!({ "lens": { (key): v.max(min) } }),
                            )
                        }
                    }));
                }
                sections.push(
                    self.inspector_group(
                        uuid,
                        "Depth of Field",
                        "cam-dof",
                        div()
                            .flex()
                            .flex_col()
                            .gap_1p5()
                            .children(dof_rows)
                            .into_any_element(),
                        cx,
                    ),
                );

                let sample = json_i32(pp, "sampleMethod", 0).clamp(0, 3);
                let mut aa_rows = vec![self.dropdown_row(
                    uuid,
                    "Method",
                    "cam_sample",
                    &["NONE", "TAA", "MSAA", "FXAA"],
                    sample as usize,
                    {
                        let eng = eng.clone();
                        move |idx, _cx| {
                            patch_component(
                                &eng,
                                uuid,
                                5,
                                serde_json::json!({ "postProcessing": { "sampleMethod": idx } }),
                            )
                        }
                    },
                )];
                match sample {
                    1 => aa_rows.push(self.float_row(uuid, "Blend Factor", "cam_taa_blend", json_f32(pp.get("taaProperties").unwrap_or(&Value::Null), "blendFactor", 1.0), 0.025, cx, {
                        let eng = eng.clone();
                        move |v| patch_component(&eng, uuid, 5, serde_json::json!({ "postProcessing": { "taaProperties": { "blendFactor": v.clamp(0.01, 1.0) } } }))
                    })),
                    2 => aa_rows.push(self.float_row(uuid, "Samples", "cam_msaa_samples", json_f32(pp.get("msaaProperties").unwrap_or(&Value::Null), "sampleCount", 4.0), 1.0, cx, {
                        let eng = eng.clone();
                        move |v| patch_component(&eng, uuid, 5, serde_json::json!({ "postProcessing": { "msaaProperties": { "sampleCount": (v.round() as i32).clamp(1, 16) } } }))
                    })),
                    3 => {
                        let fxaa = pp.get("fxaaProperties").unwrap_or(&Value::Null);
                        for (label, key, id, value, step, min, max) in [
                            ("Subpixel Quality", "subpixQuality", "cam_fxaa_subpix", json_f32(fxaa, "subpixQuality", 0.75), 0.02, 0.0, 1.0),
                            ("Edge Threshold", "edgeThreshold", "cam_fxaa_edge", json_f32(fxaa, "edgeThreshold", 0.125), 0.01, 0.063, 0.333),
                            ("Min Threshold", "edgeThresholdMin", "cam_fxaa_min", json_f32(fxaa, "edgeThresholdMin", 0.0417), 0.005, 0.015, 0.0833),
                        ] {
                            aa_rows.push(self.float_row(uuid, label, id, value, step, cx, {
                                let eng = eng.clone();
                                move |v| patch_component(&eng, uuid, 5, serde_json::json!({ "postProcessing": { "fxaaProperties": { (key): v.clamp(min, max) } } }))
                            }));
                        }
                    }
                    _ => {}
                }
                sections.push(
                    self.inspector_group(
                        uuid,
                        "Anti-Aliasing",
                        "cam-aa",
                        div()
                            .flex()
                            .flex_col()
                            .gap_1p5()
                            .children(aa_rows)
                            .into_any_element(),
                        cx,
                    ),
                );

                let upscale = json_i32(pp, "upscalingMode", 0).clamp(0, 3);
                let mut scale_rows = vec![
                    self.dropdown_row(
                        uuid,
                        "Upscaling Mode",
                        "cam_upscale",
                        &["Off", "TAAU", "FSR 1", "FSR 3"],
                        upscale as usize,
                        {
                            let eng = eng.clone();
                            move |idx, _cx| {
                                patch_component(
                                    &eng,
                                    uuid,
                                    5,
                                    serde_json::json!({ "postProcessing": { "upscalingMode": idx } }),
                                )
                            }
                        },
                    ),
                    self.float_row(uuid, "Render Scale", "cam_render_scale", json_f32(pp, "renderScale", 1.0), 0.025, cx, {
                        let eng = eng.clone();
                        move |v| patch_component(&eng, uuid, 5, serde_json::json!({ "postProcessing": { "renderScale": v.clamp(0.25, 1.0) } }))
                    }),
                ];
                if upscale != 0 {
                    scale_rows.push(self.float_row(uuid, "Sharpness", "cam_sharpness", json_f32(pp, "upscaleSharpness", 0.25), 0.01, cx, {
                        let eng = eng.clone();
                        move |v| patch_component(&eng, uuid, 5, serde_json::json!({ "postProcessing": { "upscaleSharpness": v.clamp(0.0, 1.0) } }))
                    }));
                }
                sections.push(
                    self.inspector_group(
                        uuid,
                        "Render Scale & Upscaling",
                        "cam-scale",
                        div()
                            .flex()
                            .flex_col()
                            .gap_1p5()
                            .children(scale_rows)
                            .into_any_element(),
                        cx,
                    ),
                );

                let tonemap = json_i32(pp, "tonemapMode", 0).clamp(0, 4);
                let mut grade_rows = vec![self.dropdown_row(
                    uuid,
                    "Tonemap Mode",
                    "cam_tonemap",
                    &[
                        "Reinhard",
                        "Uncharted 2",
                        "ACES Filmic",
                        "AgX",
                        "PBR Neutral",
                    ],
                    tonemap as usize,
                    {
                        let eng = eng.clone();
                        move |idx, _cx| {
                            patch_component(
                                &eng,
                                uuid,
                                5,
                                serde_json::json!({ "postProcessing": { "tonemapMode": idx } }),
                            )
                        }
                    },
                )];
                let grade_enabled = json_bool(cg, "enabled", false);
                grade_rows.push(self.bool_row("Enable Color Grading", "cam_cg_enabled", grade_enabled, {
                    let eng = eng.clone();
                    move |v| patch_component(&eng, uuid, 5, serde_json::json!({ "postProcessing": { "colorGrading": { "enabled": v } } }))
                }));
                for (label, key, id, default, step, min, max) in [
                    ("Exposure", "exposure", "cam_cg_exp", 1.0, 0.025, 0.05, 10.0),
                    ("Gamma", "gamma", "cam_cg_gamma", 2.2, 0.025, 0.1, 5.0),
                ] {
                    grade_rows.push(self.float_row(uuid, label, id, json_f32(cg, key, default), step, cx, {
                        let eng = eng.clone();
                        move |v| patch_component(&eng, uuid, 5, serde_json::json!({ "postProcessing": { "colorGrading": { (key): v.clamp(min, max) } } }))
                    }));
                }
                for (label, key, id, default, step, min, max) in [
                    (
                        "Temperature",
                        "temperature",
                        "cam_cg_temp",
                        0.0,
                        0.01,
                        -1.0,
                        1.0,
                    ),
                    ("Tint", "tint", "cam_cg_tint", 0.0, 0.01, -1.0, 1.0),
                    (
                        "Contrast",
                        "contrast",
                        "cam_cg_contrast",
                        1.0,
                        0.01,
                        0.0,
                        2.0,
                    ),
                    (
                        "Saturation",
                        "saturation",
                        "cam_cg_sat",
                        1.0,
                        0.01,
                        0.0,
                        2.0,
                    ),
                    ("Vibrance", "vibrance", "cam_cg_vib", 0.0, 0.01, -1.0, 1.0),
                ] {
                    grade_rows.push(self.float_row(uuid, label, id, json_f32(cg, key, default), step, cx, {
                        let eng = eng.clone();
                        move |v| patch_component(&eng, uuid, 5, serde_json::json!({ "postProcessing": { "colorGrading": { (key): v.clamp(min, max) } } }))
                    }));
                }
                for (label, key, id, default) in [
                    ("Lift (Shadows)", "lift", "cam_cg_lift", [0.0, 0.0, 0.0]),
                    (
                        "Gamma (Midtones)",
                        "gammaColor",
                        "cam_cg_gamma_color",
                        [1.0, 1.0, 1.0],
                    ),
                    ("Gain (Highlights)", "gain", "cam_cg_gain", [1.0, 1.0, 1.0]),
                ] {
                    let color = json_vec3(cg, key, default);
                    grade_rows.push(self.color_row(label, id, [color[0], color[1], color[2], 1.0], false, {
                        let eng = eng.clone();
                        move |v| patch_component(&eng, uuid, 5, serde_json::json!({ "postProcessing": { "colorGrading": { (key): [v[0], v[1], v[2]] } } }))
                    }));
                }
                let lut_handle = cg
                    .get("lutTextureHandle")
                    .and_then(Value::as_u64)
                    .unwrap_or(0);
                let eng_lut = eng.clone();
                grade_rows.push(crate::ui::asset_slot::ui_asset_slot(
                    format!("{uuid}-cam-lut"), "LUT Texture", lut_handle, &["Texture"], true,
                    &self.engine, &self.overlay,
                    move |h, _| patch_component(&eng_lut, uuid, 5, serde_json::json!({ "postProcessing": { "colorGrading": { "lutTextureHandle": h } } })),
                ));
                grade_rows.push(self.float_row(uuid, "LUT Intensity", "cam_lut_intensity", json_f32(cg, "lutIntensity", 1.0), 0.01, cx, {
                    let eng = eng.clone();
                    move |v| patch_component(&eng, uuid, 5, serde_json::json!({ "postProcessing": { "colorGrading": { "lutIntensity": v.clamp(0.0, 1.0) } } }))
                }));
                let mut exposure_rows = vec![self.bool_row("Enable Auto Exposure", "cam_ae_enabled", json_bool(ae, "enabled", false), {
                    let eng = eng.clone();
                    move |v| patch_component(&eng, uuid, 5, serde_json::json!({ "postProcessing": { "autoExposure": { "enabled": v } } }))
                })];
                for (label, key, id, default, step, min, max) in [
                    ("Min EV", "minEV", "cam_ae_min", -4.0, 0.1, -10.0, 10.0),
                    ("Max EV", "maxEV", "cam_ae_max", 8.0, 0.1, -10.0, 16.0),
                    (
                        "Adapt Speed Up",
                        "adaptSpeedUp",
                        "cam_ae_up",
                        3.0,
                        0.1,
                        0.1,
                        20.0,
                    ),
                    (
                        "Adapt Speed Down",
                        "adaptSpeedDown",
                        "cam_ae_down",
                        1.5,
                        0.1,
                        0.1,
                        20.0,
                    ),
                    (
                        "EV Compensation",
                        "exposureCompensation",
                        "cam_ae_comp",
                        0.0,
                        0.05,
                        -6.0,
                        6.0,
                    ),
                ] {
                    exposure_rows.push(self.float_row(uuid, label, id, json_f32(ae, key, default), step, cx, {
                        let eng = eng.clone();
                        move |v| patch_component(&eng, uuid, 5, serde_json::json!({ "postProcessing": { "autoExposure": { (key): v.clamp(min, max) } } }))
                    }));
                }
                grade_rows.extend(exposure_rows);
                sections.push(
                    self.inspector_group(
                        uuid,
                        "Color Grading & Exposure",
                        "cam-grade",
                        div()
                            .flex()
                            .flex_col()
                            .gap_1p5()
                            .children(grade_rows)
                            .into_any_element(),
                        cx,
                    ),
                );

                for (label, key, id, enabled) in [
                    (
                        "Bloom",
                        "enableBloom",
                        "cam_bloom_en",
                        json_bool(pp, "enableBloom", true),
                    ),
                    (
                        "Vignette",
                        "enableVignette",
                        "cam_vignette_en",
                        json_bool(pp, "enableVignette", false),
                    ),
                    (
                        "Chromatic Aberration",
                        "enableChromAb",
                        "cam_chrom_en",
                        json_bool(pp, "enableChromAb", false),
                    ),
                    (
                        "Ambient Occlusion",
                        "enableSSAO",
                        "cam_ssao_en",
                        json_bool(pp, "enableSSAO", false),
                    ),
                ] {
                    let eng_toggle = eng.clone();
                    let toggle_label = match key {
                        "enableBloom" => "Enable Bloom",
                        "enableVignette" => "Enable Vignette",
                        "enableChromAb" => "Enable Chromatic Aberration",
                        _ => "Enable Ambient Occlusion",
                    };
                    let toggle = self.bool_row(toggle_label, id, enabled, move |v| {
                        patch_component(
                            &eng_toggle,
                            uuid,
                            5,
                            serde_json::json!({ "postProcessing": { (key): v } }),
                        )
                    });
                    let mut effect_rows = vec![toggle];
                    match key {
                        "enableBloom" => {
                            for (name, prop, field, default, step, min, max) in [
                                (
                                    "Intensity",
                                    "bloomIntensity",
                                    "cam_bloom_i",
                                    0.1,
                                    0.01,
                                    0.0,
                                    100.0,
                                ),
                                (
                                    "Threshold",
                                    "bloomThreshold",
                                    "cam_bloom_t",
                                    1.0,
                                    0.01,
                                    0.0,
                                    10.0,
                                ),
                                ("Knee", "bloomKnee", "cam_bloom_k", 0.5, 0.01, 0.0, 10.0),
                                ("Radius", "bloomRadius", "cam_bloom_r", 1.0, 0.01, 0.0, 10.0),
                            ] {
                                effect_rows.push(self.float_row(uuid, name, field, json_f32(pp, prop, default), step, cx, {
                                    let eng = eng.clone();
                                    move |v| patch_component(&eng, uuid, 5, serde_json::json!({ "postProcessing": { (prop): v.clamp(min, max) } }))
                                }));
                            }
                            effect_rows.push(self.float_row(uuid, "Iterations", "cam_bloom_iter", json_f32(pp, "bloomIterations", 6.0), 1.0, cx, {
                                let eng = eng.clone();
                                move |v| patch_component(&eng, uuid, 5, serde_json::json!({ "postProcessing": { "bloomIterations": (v.round() as i32).clamp(1, 16) } }))
                            }));
                        }
                        "enableVignette" => {
                            let color = json_vec3(pp, "vignetteColor", [0.0, 0.0, 0.0]);
                            effect_rows.push(self.color_row("Color", "cam_vignette_col", [color[0], color[1], color[2], 1.0], false, {
                                let eng = eng.clone();
                                move |v| patch_component(&eng, uuid, 5, serde_json::json!({ "postProcessing": { "vignetteColor": [v[0], v[1], v[2]] } }))
                            }));
                            for (name, prop, field, default) in [
                                ("Radius", "vignetteRadius", "cam_vignette_r", 0.5),
                                ("Softness", "vignetteSoftness", "cam_vignette_s", 0.5),
                                ("Intensity", "vignetteIntensity", "cam_vignette_i", 1.0),
                            ] {
                                effect_rows.push(self.float_row(uuid, name, field, json_f32(pp, prop, default), 0.01, cx, {
                                    let eng = eng.clone();
                                    move |v| patch_component(&eng, uuid, 5, serde_json::json!({ "postProcessing": { (prop): v.clamp(0.0, 10.0) } }))
                                }));
                            }
                        }
                        "enableChromAb" => {
                            for (name, prop, field, default, step, max) in [
                                (
                                    "Amount",
                                    "chromAbAmount",
                                    "cam_chrom_amount",
                                    0.002,
                                    0.0001,
                                    0.1,
                                ),
                                (
                                    "Radial",
                                    "chromAbRadial",
                                    "cam_chrom_radial",
                                    0.5,
                                    0.01,
                                    10.0,
                                ),
                            ] {
                                effect_rows.push(self.float_row(uuid, name, field, json_f32(pp, prop, default), step, cx, {
                                    let eng = eng.clone();
                                    move |v| patch_component(&eng, uuid, 5, serde_json::json!({ "postProcessing": { (prop): v.clamp(0.0, max) } }))
                                }));
                            }
                        }
                        _ => {
                            effect_rows.push(self.bool_row("Debug SSAO", "cam_ssao_debug", json_bool(pp, "debugSSAO", false), {
                                let eng = eng.clone();
                                move |v| patch_component(&eng, uuid, 5, serde_json::json!({ "postProcessing": { "debugSSAO": v } }))
                            }));
                            let ao = json_i32(pp, "aoMode", 2).clamp(0, 2);
                            effect_rows.push(self.dropdown_row(
                                uuid,
                                "AO Mode",
                                "cam_ao_mode",
                                &["None", "SSAO", "GTAO"],
                                ao as usize,
                                {
                                    let eng = eng.clone();
                                    move |idx, _cx| {
                                        patch_component(
                                            &eng,
                                            uuid,
                                            5,
                                            serde_json::json!({ "postProcessing": { "aoMode": idx } }),
                                        )
                                    }
                                },
                            ));
                            for (name, prop, field, default, step, min, max) in [
                                ("Radius", "aoRadius", "cam_ao_radius", 0.5, 0.01, 0.05, 2.5),
                                ("Bias", "aoBias", "cam_ao_bias", 0.025, 0.001, 0.0, 0.1),
                                (
                                    "Intensity",
                                    "aoIntensity",
                                    "cam_ao_intensity",
                                    1.0,
                                    0.05,
                                    0.0,
                                    3.0,
                                ),
                                ("Power", "aoPower", "cam_ao_power", 1.0, 0.025, 0.1, 5.0),
                            ] {
                                effect_rows.push(self.float_row(uuid, name, field, json_f32(pp, prop, default), step, cx, {
                                    let eng = eng.clone();
                                    move |v| patch_component(&eng, uuid, 5, serde_json::json!({ "postProcessing": { (prop): v.clamp(min, max) } }))
                                }));
                            }
                        }
                    }
                    sections.push(
                        self.inspector_group(
                            uuid,
                            label,
                            id,
                            div()
                                .flex()
                                .flex_col()
                                .gap_1p5()
                                .children(effect_rows)
                                .into_any_element(),
                            cx,
                        ),
                    );
                }
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .children(sections)
                    .into_any_element()
            }
            "DirectionalLight" => {
                let color = json_vec4(comp, "color", [1.0, 1.0, 1.0, 1.0]);
                let eng = self.engine.clone();
                let mut light_rows = vec![self.color_row("Color", "dl_col", color, true, {
                    let eng = eng.clone();
                    move |v| patch_component(&eng, uuid, 13, serde_json::json!({ "color": v }))
                })];
                for (label, key, id, default, step, min, max) in [
                    (
                        "Intensity",
                        "intensity",
                        "dl_intensity",
                        3.0,
                        0.01,
                        0.0,
                        100.0,
                    ),
                    (
                        "Angular Radius",
                        "angularRadius",
                        "dl_angular",
                        45.0,
                        0.01,
                        0.0,
                        45.0,
                    ),
                ] {
                    light_rows.push(self.float_row(
                        uuid,
                        label,
                        id,
                        json_f32(comp, key, default),
                        step,
                        cx,
                        {
                            let eng = eng.clone();
                            move |v| {
                                patch_component(
                                    &eng,
                                    uuid,
                                    13,
                                    serde_json::json!({ (key): v.clamp(min, max) }),
                                )
                            }
                        },
                    ));
                }
                let cascade = json_bool(comp, "cascadeShadow", true);
                light_rows.push(self.bool_row("Cascade Shadow", "dl_cascade", cascade, {
                    let eng = eng.clone();
                    move |v| {
                        patch_component(&eng, uuid, 13, serde_json::json!({ "cascadeShadow": v }))
                    }
                }));
                light_rows.push(self.bool_row(
                    "Bake Indirect",
                    "dl_bake",
                    json_bool(comp, "bakeIndirect", true),
                    {
                        let eng = eng.clone();
                        move |v| {
                            patch_component(
                                &eng,
                                uuid,
                                13,
                                serde_json::json!({ "bakeIndirect": v }),
                            )
                        }
                    },
                ));
                let mut shadow_rows = vec![self.bool_row(
                    "Soft Shadow Maps",
                    "dl_soft",
                    json_bool(comp, "softShadows", true),
                    {
                        let eng = eng.clone();
                        move |v| {
                            patch_component(&eng, uuid, 13, serde_json::json!({ "softShadows": v }))
                        }
                    },
                )];
                for (label, key, id, default, step, min, max) in [
                    (
                        "Strength",
                        "shadowStrength",
                        "dl_shadow_strength",
                        1.0,
                        0.01,
                        0.0,
                        1.0,
                    ),
                    (
                        "Min Bias",
                        "shadowMinBias",
                        "dl_shadow_min_bias",
                        0.0002,
                        0.0001,
                        0.0,
                        0.1,
                    ),
                    (
                        "Max Bias",
                        "shadowMaxBias",
                        "dl_shadow_max_bias",
                        0.002,
                        0.0001,
                        0.0,
                        0.1,
                    ),
                    ("PCF Radius", "pcfRadius", "dl_pcf", 1.5, 0.01, 0.0, 8.0),
                    (
                        "Shadow Distance",
                        "shadowDistance",
                        "dl_shadow_dist",
                        200.0,
                        1.0,
                        10.0,
                        2000.0,
                    ),
                ] {
                    shadow_rows.push(self.float_row(
                        uuid,
                        label,
                        id,
                        json_f32(comp, key, default),
                        step,
                        cx,
                        {
                            let eng = eng.clone();
                            move |v| {
                                patch_component(
                                    &eng,
                                    uuid,
                                    13,
                                    serde_json::json!({ (key): v.clamp(min, max) }),
                                )
                            }
                        },
                    ));
                }
                let resolution = json_i32(comp, "shadowResolution", 2).clamp(0, 3);
                shadow_rows.push(self.dropdown_row(
                    uuid,
                    "Resolution",
                    "dl_resolution",
                    &[
                        "Low - 512px",
                        "Medium - 1024px",
                        "High - 2048px",
                        "Ultra - 4096px",
                    ],
                    resolution as usize,
                    {
                        let eng = eng.clone();
                        move |idx, _cx| {
                            patch_component(
                                &eng,
                                uuid,
                                13,
                                serde_json::json!({ "shadowResolution": idx }),
                            )
                        }
                    },
                ));
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(div().flex().flex_col().gap_1p5().children(light_rows))
                    .when(cascade, |this| {
                        this.child(
                            self.inspector_group(
                                uuid,
                                "Shadow",
                                "dl-shadow",
                                div()
                                    .flex()
                                    .flex_col()
                                    .gap_1p5()
                                    .children(shadow_rows)
                                    .into_any_element(),
                                cx,
                            ),
                        )
                    })
                    .into_any_element()
            }
            "PointLight" => {
                let color = json_vec4(comp, "color", [1.0, 1.0, 1.0, 1.0]);
                let intensity = json_f32(comp, "intensity", 1.0);
                let range = json_f32(comp, "range", 10.0);
                let enabled = json_bool(comp, "enabled", true);
                let eng = self.engine.clone();
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(self.color_row("Color", "pl_col", color, true, {
                        let eng = eng.clone();
                        move |c| {
                            eng.borrow()
                                .set_point_light(uuid, c, intensity, range, enabled);
                        }
                    }))
                    .child(
                        self.float_row(uuid, "Intensity", "pl_i", intensity, 0.05, cx, {
                            let eng = eng.clone();
                            move |v| {
                                eng.borrow().set_point_light(
                                    uuid,
                                    color,
                                    v.max(0.0),
                                    range,
                                    enabled,
                                );
                            }
                        }),
                    )
                    .child(self.float_row(uuid, "Range", "pl_r", range, 0.1, cx, {
                        let eng = eng.clone();
                        move |v| {
                            eng.borrow().set_point_light(
                                uuid,
                                color,
                                intensity,
                                v.max(0.1),
                                enabled,
                            );
                        }
                    }))
                    .child(self.bool_row("Enabled", "pl_en", enabled, {
                        let eng = eng.clone();
                        move |b| {
                            eng.borrow()
                                .set_point_light(uuid, color, intensity, range, b);
                        }
                    }))
                    .into_any_element()
            }
            "SpotLight" => {
                let color = json_vec4(comp, "color", [1.0, 1.0, 1.0, 1.0]);
                let intensity = json_f32(comp, "intensity", 1.0);
                let range = json_f32(comp, "range", 10.0);
                let inner = json_f32(comp, "innerCone", 12.5);
                let outer = json_f32(comp, "outerCone", 17.5);
                let enabled = json_bool(comp, "enabled", true);
                let eng = self.engine.clone();
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(self.color_row("Color", "sl_col", color, true, {
                        let eng = eng.clone();
                        move |c| {
                            eng.borrow()
                                .set_spot_light(uuid, c, intensity, range, inner, outer, enabled);
                        }
                    }))
                    .child(
                        self.float_row(uuid, "Intensity", "sl_i", intensity, 0.05, cx, {
                            let eng = eng.clone();
                            move |v| {
                                eng.borrow().set_spot_light(
                                    uuid,
                                    color,
                                    v.max(0.0),
                                    range,
                                    inner,
                                    outer,
                                    enabled,
                                );
                            }
                        }),
                    )
                    .child(self.float_row(uuid, "Range", "sl_r", range, 0.1, cx, {
                        let eng = eng.clone();
                        move |v| {
                            eng.borrow().set_spot_light(
                                uuid,
                                color,
                                intensity,
                                v.max(0.1),
                                inner,
                                outer,
                                enabled,
                            );
                        }
                    }))
                    .child(
                        self.float_row(uuid, "Inner Cone", "sl_in", inner, 0.25, cx, {
                            let eng = eng.clone();
                            move |v| {
                                eng.borrow().set_spot_light(
                                    uuid,
                                    color,
                                    intensity,
                                    range,
                                    v.clamp(0.0, outer),
                                    outer,
                                    enabled,
                                );
                            }
                        }),
                    )
                    .child(
                        self.float_row(uuid, "Outer Cone", "sl_out", outer, 0.25, cx, {
                            let eng = eng.clone();
                            move |v| {
                                eng.borrow().set_spot_light(
                                    uuid,
                                    color,
                                    intensity,
                                    range,
                                    inner,
                                    v.max(inner),
                                    enabled,
                                );
                            }
                        }),
                    )
                    .child(self.bool_row("Enabled", "sl_en", enabled, {
                        let eng = eng.clone();
                        move |b| {
                            eng.borrow()
                                .set_spot_light(uuid, color, intensity, range, inner, outer, b);
                        }
                    }))
                    .into_any_element()
            }
            "PointLight2D" => {
                let color = json_vec4(comp, "color", [1.0, 1.0, 1.0, 1.0]);
                let radius = json_f32(comp, "radius", 5.0);
                let intensity = json_f32(comp, "intensity", 1.0);
                let enabled = json_bool(comp, "enabled", true);
                let eng = self.engine.clone();
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(self.color_row("Color", "pl2_col", color, true, {
                        let eng = eng.clone();
                        move |c| {
                            eng.borrow()
                                .set_point_light_2d(uuid, c, radius, intensity, enabled);
                        }
                    }))
                    .child(self.float_row(uuid, "Radius", "pl2_r", radius, 0.1, cx, {
                        let eng = eng.clone();
                        move |v| {
                            eng.borrow().set_point_light_2d(
                                uuid,
                                color,
                                v.max(0.1),
                                intensity,
                                enabled,
                            );
                        }
                    }))
                    .child(
                        self.float_row(uuid, "Intensity", "pl2_i", intensity, 0.05, cx, {
                            let eng = eng.clone();
                            move |v| {
                                eng.borrow().set_point_light_2d(
                                    uuid,
                                    color,
                                    radius,
                                    v.max(0.0),
                                    enabled,
                                );
                            }
                        }),
                    )
                    .child(self.bool_row("Enabled", "pl2_en", enabled, {
                        let eng = eng.clone();
                        move |b| {
                            eng.borrow()
                                .set_point_light_2d(uuid, color, radius, intensity, b);
                        }
                    }))
                    .into_any_element()
            }
            "Sprite2D" => {
                let tex_h = comp.get("handle").and_then(|v| v.as_u64()).unwrap_or(0);
                let mat_h = comp
                    .get("materialHandle")
                    .and_then(|v| v.as_u64())
                    .unwrap_or(0);
                let color = json_vec4(comp, "color", [1.0, 1.0, 1.0, 1.0]);
                let tiling = json_vec2(comp, "tiling", [1.0, 1.0]);
                let flip_x = json_bool(comp, "flipX", false);
                let flip_y = json_bool(comp, "flipY", false);
                let eng = self.engine.clone();
                let eng_t = self.engine.clone();
                let eng_m = self.engine.clone();
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(crate::ui::asset_slot::ui_asset_slot(
                        format!("{uuid}-sp-tex"),
                        "Texture",
                        tex_h,
                        &["Texture"],
                        true,
                        &self.engine,
                        &self.overlay,
                        move |h, _| {
                            eng_t.borrow().component_set_json(
                                uuid,
                                7,
                                &serde_json::json!({ "handle": h }),
                            );
                        },
                    ))
                    .child(crate::ui::asset_slot::ui_asset_slot(
                        format!("{uuid}-sp-mat"),
                        "Material2D",
                        mat_h,
                        &["Material2D"],
                        true,
                        &self.engine,
                        &self.overlay,
                        move |h, _| {
                            eng_m.borrow().component_set_json(
                                uuid,
                                7,
                                &serde_json::json!({ "materialHandle": h }),
                            );
                        },
                    ))
                    .child(self.color_row("Tint", "sp_col", color, true, {
                        let eng = eng.clone();
                        move |c| {
                            eng.borrow().set_sprite_2d(uuid, c, tiling, flip_x, flip_y);
                        }
                    }))
                    .child(
                        self.vec2_scrub(uuid, "Tiling", "sp_t", tiling, [1.0, 1.0], 0.05, cx, {
                            let eng = eng.clone();
                            move |t| {
                                eng.borrow().set_sprite_2d(uuid, color, t, flip_x, flip_y);
                            }
                        }),
                    )
                    .child(self.bool_row("Flip X", "sp_fx", flip_x, {
                        let eng = eng.clone();
                        move |b| {
                            eng.borrow().set_sprite_2d(uuid, color, tiling, b, flip_y);
                        }
                    }))
                    .child(self.bool_row("Flip Y", "sp_fy", flip_y, {
                        let eng = eng.clone();
                        move |b| {
                            eng.borrow().set_sprite_2d(uuid, color, tiling, flip_x, b);
                        }
                    }))
                    .into_any_element()
            }
            "Circle2D" => {
                let color = json_vec4(comp, "color", [1.0, 1.0, 1.0, 1.0]);
                let thickness = json_f32(comp, "thickness", 1.0);
                let fade = json_f32(comp, "fade", 0.005);
                let eng = self.engine.clone();
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(self.color_row("Color", "ci_col", color, true, {
                        let eng = eng.clone();
                        move |c| {
                            eng.borrow().set_circle_2d(uuid, c, thickness, fade);
                        }
                    }))
                    .child(
                        self.float_row(uuid, "Thickness", "ci_th", thickness, 0.01, cx, {
                            let eng = eng.clone();
                            move |v| {
                                eng.borrow()
                                    .set_circle_2d(uuid, color, v.clamp(0.0, 1.0), fade);
                            }
                        }),
                    )
                    .child(self.float_row(uuid, "Fade", "ci_fd", fade, 0.005, cx, {
                        let eng = eng.clone();
                        move |v| {
                            eng.borrow()
                                .set_circle_2d(uuid, color, thickness, v.clamp(0.0, 1.0));
                        }
                    }))
                    .into_any_element()
            }
            "Rigidbody" => {
                let body_type = json_i32(comp, "bodyType", 0).clamp(0, 2);
                let motion_quality = json_i32(comp, "motionQuality", 0).clamp(0, 1);
                let mass = json_f32(comp, "mass", 1.0);
                let grav_factor = json_f32(comp, "gravityFactor", 1.0);
                let lin_d = json_f32(comp, "linearDamping", 0.05);
                let ang_d = json_f32(comp, "angularDamping", 0.05);
                let fric = json_f32(comp, "friction", 0.5);
                let rest = json_f32(comp, "restitution", 0.0);
                let grav = json_bool(comp, "useGravity", true);
                let is_sensor = json_bool(comp, "isSensor", false);
                let allow_sleep = json_bool(comp, "allowSleeping", true);
                let eng = self.engine.clone();
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(self.dropdown_row(
                        uuid,
                        "Body Type",
                        "rb_bt",
                        &["Static", "Kinematic", "Dynamic"],
                        body_type as usize,
                        {
                            let eng = eng.clone();
                            move |idx, _cx| {
                                eng.borrow().set_rigidbody(
                                    uuid, idx as i32, mass, lin_d, ang_d, fric, rest, grav,
                                );
                            }
                        },
                    ))
                    .child(self.dropdown_row(
                        uuid,
                        "Motion Quality",
                        "rb_mq",
                        &["Discrete", "LinearCast"],
                        motion_quality as usize,
                        {
                            let eng = eng.clone();
                            move |idx, _cx| {
                                patch_component(
                                    &eng,
                                    uuid,
                                    17,
                                    serde_json::json!({ "motionQuality": idx as i32 }),
                                );
                            }
                        },
                    ))
                    .child(self.float_row(uuid, "Mass", "rb_m", mass, 0.1, cx, {
                        let eng = eng.clone();
                        move |v| {
                            eng.borrow().set_rigidbody(
                                uuid,
                                body_type,
                                v.max(0.01),
                                lin_d,
                                ang_d,
                                fric,
                                rest,
                                grav,
                            );
                        }
                    }))
                    .child(self.float_row(
                        uuid,
                        "Gravity Factor",
                        "rb_gf",
                        grav_factor,
                        0.05,
                        cx,
                        {
                            let eng = eng.clone();
                            move |v| {
                                patch_component(
                                    &eng,
                                    uuid,
                                    17,
                                    serde_json::json!({ "gravityFactor": v }),
                                );
                            }
                        },
                    ))
                    .child(self.float_row(uuid, "Friction", "rb_f", fric, 0.02, cx, {
                        let eng = eng.clone();
                        move |v| {
                            eng.borrow().set_rigidbody(
                                uuid,
                                body_type,
                                mass,
                                lin_d,
                                ang_d,
                                v.clamp(0.0, 1.0),
                                rest,
                                grav,
                            );
                        }
                    }))
                    .child(
                        self.float_row(uuid, "Restitution", "rb_r", rest, 0.02, cx, {
                            let eng = eng.clone();
                            move |v| {
                                eng.borrow().set_rigidbody(
                                    uuid,
                                    body_type,
                                    mass,
                                    lin_d,
                                    ang_d,
                                    fric,
                                    v.clamp(0.0, 1.0),
                                    grav,
                                );
                            }
                        }),
                    )
                    .child(self.bool_row("Use Gravity", "rb_g", grav, {
                        let eng = eng.clone();
                        move |b| {
                            eng.borrow()
                                .set_rigidbody(uuid, body_type, mass, lin_d, ang_d, fric, rest, b);
                        }
                    }))
                    .child(self.bool_row("Is Sensor", "rb_sen", is_sensor, {
                        let eng = eng.clone();
                        move |b| {
                            patch_component(&eng, uuid, 17, serde_json::json!({ "isSensor": b }));
                        }
                    }))
                    .child(self.bool_row("Allow Sleeping", "rb_slp", allow_sleep, {
                        let eng = eng.clone();
                        move |b| {
                            patch_component(
                                &eng,
                                uuid,
                                17,
                                serde_json::json!({ "allowSleeping": b }),
                            );
                        }
                    }))
                    .into_any_element()
            }
            "Rigidbody2D" => {
                let body_type = json_i32(comp, "bodyType", 0).clamp(0, 2);
                let grav_scale = json_f32(comp, "gravityScale", 1.0);
                let lin_d = json_f32(comp, "linearDamping", 0.0);
                let ang_d = json_f32(comp, "angularDamping", 0.0);
                let fixed_rot = json_bool(comp, "fixedRotation", false);
                let awake = json_bool(comp, "isAwake", true);
                let enabled = json_bool(comp, "isEnabled", true);
                let eng = self.engine.clone();
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(self.dropdown_row(
                        uuid,
                        "Body Type",
                        "rb2_bt",
                        &["Static", "Kinematic", "Dynamic"],
                        body_type as usize,
                        {
                            let eng = eng.clone();
                            move |idx, _cx| {
                                eng.borrow().set_rigidbody_2d(
                                    uuid, idx as i32, grav_scale, lin_d, ang_d, fixed_rot, awake,
                                    enabled,
                                );
                            }
                        },
                    ))
                    .child(
                        self.float_row(uuid, "Gravity Scale", "rb2_gs", grav_scale, 0.05, cx, {
                            let eng = eng.clone();
                            move |v| {
                                eng.borrow().set_rigidbody_2d(
                                    uuid, body_type, v, lin_d, ang_d, fixed_rot, awake, enabled,
                                );
                            }
                        }),
                    )
                    .child(self.bool_row("Fixed Rotation", "rb2_fr", fixed_rot, {
                        let eng = eng.clone();
                        move |b| {
                            eng.borrow().set_rigidbody_2d(
                                uuid, body_type, grav_scale, lin_d, ang_d, b, awake, enabled,
                            );
                        }
                    }))
                    .into_any_element()
            }
            "BoxCollider" => {
                let center = json_vec3(comp, "center", [0.0, 0.0, 0.0]);
                let size = json_vec3(comp, "size", [1.0, 1.0, 1.0]);
                let edit_bounds = self
                    .engine
                    .borrow()
                    .component_get_json(uuid, 19)
                    .get("editBounds")
                    .and_then(|v| v.as_bool())
                    .unwrap_or(false);
                let eng = self.engine.clone();
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(self.bool_row("Edit Bounds", "bc_edit", edit_bounds, {
                        let eng = eng.clone();
                        move |b| {
                            eng.borrow().component_set_json(
                                uuid,
                                19,
                                &serde_json::json!({ "editBounds": b }),
                            );
                        }
                    }))
                    .child(self.vec3_scrub(
                        uuid,
                        "Center",
                        "bc_c",
                        center,
                        [0.0, 0.0, 0.0],
                        0.02,
                        cx,
                        {
                            let eng = eng.clone();
                            move |v| {
                                eng.borrow().set_box_collider(uuid, v, size);
                            }
                        },
                    ))
                    .child(self.vec3_scrub(
                        uuid,
                        "Size",
                        "bc_s",
                        size,
                        [1.0, 1.0, 1.0],
                        0.02,
                        cx,
                        {
                            let eng = eng.clone();
                            move |v| {
                                eng.borrow().set_box_collider(uuid, center, v);
                            }
                        },
                    ))
                    .into_any_element()
            }
            "SphereCollider" => {
                let center = json_vec3(comp, "center", [0.0, 0.0, 0.0]);
                let radius = json_f32(comp, "radius", 0.5);
                let edit_bounds = self
                    .engine
                    .borrow()
                    .component_get_json(uuid, 20)
                    .get("editBounds")
                    .and_then(|v| v.as_bool())
                    .unwrap_or(false);
                let eng = self.engine.clone();
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(self.bool_row("Edit Bounds", "sc_edit", edit_bounds, {
                        let eng = eng.clone();
                        move |b| {
                            eng.borrow().component_set_json(
                                uuid,
                                20,
                                &serde_json::json!({ "editBounds": b }),
                            );
                        }
                    }))
                    .child(self.vec3_scrub(
                        uuid,
                        "Center",
                        "sc_c",
                        center,
                        [0.0, 0.0, 0.0],
                        0.02,
                        cx,
                        {
                            let eng = eng.clone();
                            move |v| {
                                eng.borrow().set_sphere_collider(uuid, v, radius);
                            }
                        },
                    ))
                    .child(self.float_row(uuid, "Radius", "sc_r", radius, 0.02, cx, {
                        let eng = eng.clone();
                        move |v| {
                            eng.borrow().set_sphere_collider(uuid, center, v.max(0.01));
                        }
                    }))
                    .into_any_element()
            }
            "CapsuleCollider" => {
                let center = json_vec3(comp, "center", [0.0, 0.0, 0.0]);
                let radius = json_f32(comp, "radius", 0.5);
                let height = json_f32(comp, "height", 1.0);
                let edit_bounds = self
                    .engine
                    .borrow()
                    .component_get_json(uuid, 21)
                    .get("editBounds")
                    .and_then(|v| v.as_bool())
                    .unwrap_or(false);
                let eng = self.engine.clone();
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(self.bool_row("Edit Bounds", "cc_edit", edit_bounds, {
                        let eng = eng.clone();
                        move |b| {
                            eng.borrow().component_set_json(
                                uuid,
                                21,
                                &serde_json::json!({ "editBounds": b }),
                            );
                        }
                    }))
                    .child(self.vec3_scrub(
                        uuid,
                        "Center",
                        "cc_c",
                        center,
                        [0.0, 0.0, 0.0],
                        0.02,
                        cx,
                        {
                            let eng = eng.clone();
                            move |v| {
                                eng.borrow().set_capsule_collider(uuid, v, radius, height);
                            }
                        },
                    ))
                    .child(self.float_row(uuid, "Radius", "cc_r", radius, 0.02, cx, {
                        let eng = eng.clone();
                        move |v| {
                            eng.borrow()
                                .set_capsule_collider(uuid, center, v.max(0.01), height);
                        }
                    }))
                    .child(self.float_row(uuid, "Height", "cc_h", height, 0.02, cx, {
                        let eng = eng.clone();
                        move |v| {
                            eng.borrow()
                                .set_capsule_collider(uuid, center, radius, v.max(0.01));
                        }
                    }))
                    .into_any_element()
            }
            "BoxCollider2D" => {
                let offset = json_vec2(comp, "offset", [0.0, 0.0]);
                let size = json_vec2(comp, "size", [0.5, 0.5]);
                let density = json_f32(comp, "density", 1.0);
                let friction = json_f32(comp, "friction", 0.5);
                let restitution = json_f32(comp, "restitution", 0.0);
                let is_sensor = json_bool(comp, "isSensor", false);
                let edit_bounds = self
                    .engine
                    .borrow()
                    .component_get_json(uuid, 14)
                    .get("editBounds")
                    .and_then(|v| v.as_bool())
                    .unwrap_or(false);
                let eng = self.engine.clone();
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(self.bool_row("Edit Bounds", "bc2_edit", edit_bounds, {
                        let eng = eng.clone();
                        move |b| {
                            eng.borrow().component_set_json(
                                uuid,
                                14,
                                &serde_json::json!({ "editBounds": b }),
                            );
                        }
                    }))
                    .child(self.vec2_scrub(
                        uuid,
                        "Offset",
                        "bc2_o",
                        offset,
                        [0.0, 0.0],
                        0.02,
                        cx,
                        {
                            let eng = eng.clone();
                            move |v| {
                                eng.borrow().set_box_collider_2d(
                                    uuid,
                                    v,
                                    size,
                                    density,
                                    friction,
                                    restitution,
                                    is_sensor,
                                );
                            }
                        },
                    ))
                    .child(
                        self.vec2_scrub(uuid, "Size", "bc2_s", size, [0.5, 0.5], 0.02, cx, {
                            let eng = eng.clone();
                            move |v| {
                                eng.borrow().set_box_collider_2d(
                                    uuid,
                                    offset,
                                    v,
                                    density,
                                    friction,
                                    restitution,
                                    is_sensor,
                                );
                            }
                        }),
                    )
                    .child(self.bool_row("Sensor", "bc2_sen", is_sensor, {
                        let eng = eng.clone();
                        move |b| {
                            eng.borrow().set_box_collider_2d(
                                uuid,
                                offset,
                                size,
                                density,
                                friction,
                                restitution,
                                b,
                            );
                        }
                    }))
                    .into_any_element()
            }
            "CircleCollider2D" => {
                let center = json_vec2(comp, "center", [0.0, 0.0]);
                let radius = json_f32(comp, "radius", 0.5);
                let density = json_f32(comp, "density", 1.0);
                let friction = json_f32(comp, "friction", 0.5);
                let restitution = json_f32(comp, "restitution", 0.0);
                let is_sensor = json_bool(comp, "isSensor", false);
                let edit_bounds = self
                    .engine
                    .borrow()
                    .component_get_json(uuid, 15)
                    .get("editBounds")
                    .and_then(|v| v.as_bool())
                    .unwrap_or(false);
                let eng = self.engine.clone();
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(self.bool_row("Edit Bounds", "cc2_edit", edit_bounds, {
                        let eng = eng.clone();
                        move |b| {
                            eng.borrow().component_set_json(
                                uuid,
                                15,
                                &serde_json::json!({ "editBounds": b }),
                            );
                        }
                    }))
                    .child(self.vec2_scrub(
                        uuid,
                        "Center",
                        "cc2_c",
                        center,
                        [0.0, 0.0],
                        0.02,
                        cx,
                        {
                            let eng = eng.clone();
                            move |v| {
                                eng.borrow().set_circle_collider_2d(
                                    uuid,
                                    v,
                                    radius,
                                    density,
                                    friction,
                                    restitution,
                                    is_sensor,
                                );
                            }
                        },
                    ))
                    .child(self.float_row(uuid, "Radius", "cc2_r", radius, 0.02, cx, {
                        let eng = eng.clone();
                        move |v| {
                            eng.borrow().set_circle_collider_2d(
                                uuid,
                                center,
                                v.max(0.01),
                                density,
                                friction,
                                restitution,
                                is_sensor,
                            );
                        }
                    }))
                    .into_any_element()
            }
            "CharacterController" => {
                let radius = json_f32(comp, "radius", 0.35);
                let height = json_f32(comp, "height", 1.8);
                let step = json_f32(comp, "maxStepHeight", 0.35);
                let slope = json_f32(comp, "maxSlopeAngle", 45.0);
                let mass = json_f32(comp, "mass", 70.0);
                let friction = json_f32(comp, "friction", 0.5);
                let edit_bounds = self
                    .engine
                    .borrow()
                    .component_get_json(uuid, 29)
                    .get("editBounds")
                    .and_then(|v| v.as_bool())
                    .unwrap_or(false);
                let eng = self.engine.clone();
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(self.bool_row("Edit Bounds", "ch_edit", edit_bounds, {
                        let eng = eng.clone();
                        move |b| {
                            eng.borrow().component_set_json(
                                uuid,
                                29,
                                &serde_json::json!({ "editBounds": b }),
                            );
                        }
                    }))
                    .child(self.float_row(uuid, "Radius", "ch_r", radius, 0.01, cx, {
                        let eng = eng.clone();
                        move |v| {
                            eng.borrow().set_character_controller(
                                uuid,
                                v.max(0.05),
                                height,
                                step,
                                slope,
                                mass,
                                friction,
                            );
                        }
                    }))
                    .child(self.float_row(uuid, "Height", "ch_h", height, 0.02, cx, {
                        let eng = eng.clone();
                        move |v| {
                            eng.borrow().set_character_controller(
                                uuid,
                                radius,
                                v.max(0.1),
                                step,
                                slope,
                                mass,
                                friction,
                            );
                        }
                    }))
                    .child(self.float_row(uuid, "Mass", "ch_m", mass, 0.5, cx, {
                        let eng = eng.clone();
                        move |v| {
                            eng.borrow().set_character_controller(
                                uuid,
                                radius,
                                height,
                                step,
                                slope,
                                v.max(1.0),
                                friction,
                            );
                        }
                    }))
                    .child(self.float_row(
                        uuid,
                        "Stick To Floor",
                        "ch_stick",
                        json_f32(comp, "stickToFloorStepDown", 0.4),
                        0.05,
                        cx,
                        {
                            let eng = eng.clone();
                            move |v| {
                                eng.borrow().component_set_json(
                                    uuid,
                                    29,
                                    &serde_json::json!({ "stickToFloorStepDown": v.max(0.0) }),
                                );
                            }
                        },
                    ))
                    .child(self.float_row(
                        uuid,
                        "Layer",
                        "ch_layer",
                        comp.get("layer").and_then(|v| v.as_u64()).unwrap_or(3) as f32,
                        1.0,
                        cx,
                        {
                            let eng = eng.clone();
                            move |v| {
                                eng.borrow().component_set_json(
                                    uuid,
                                    29,
                                    &serde_json::json!({ "layer": v.clamp(0.0, 31.0) as u32 }),
                                );
                            }
                        },
                    ))
                    .child(self.float_row(
                        uuid,
                        "Coyote Time",
                        "ch_coyote",
                        json_f32(comp, "coyoteTime", 0.12),
                        0.01,
                        cx,
                        {
                            let eng = eng.clone();
                            move |v| {
                                eng.borrow().component_set_json(
                                    uuid,
                                    29,
                                    &serde_json::json!({ "coyoteTime": v.max(0.0) }),
                                );
                            }
                        },
                    ))
                    .child(self.float_row(
                        uuid,
                        "Jump Buffer",
                        "ch_jbuf",
                        json_f32(comp, "jumpBufferTime", 0.12),
                        0.01,
                        cx,
                        {
                            let eng = eng.clone();
                            move |v| {
                                eng.borrow().component_set_json(
                                    uuid,
                                    29,
                                    &serde_json::json!({ "jumpBufferTime": v.max(0.0) }),
                                );
                            }
                        },
                    ))
                    .child(self.float_row(
                        uuid,
                        "Air Control",
                        "ch_air",
                        json_f32(comp, "airControlFactor", 0.45),
                        0.05,
                        cx,
                        {
                            let eng = eng.clone();
                            move |v| {
                                eng.borrow().component_set_json(
                                    uuid,
                                    29,
                                    &serde_json::json!({ "airControlFactor": v.clamp(0.0, 1.0) }),
                                );
                            }
                        },
                    ))
                    .child(self.float_row(
                        uuid,
                        "Slope Slide",
                        "ch_slide",
                        json_f32(comp, "slopeSlideSpeed", 3.5),
                        0.1,
                        cx,
                        {
                            let eng = eng.clone();
                            move |v| {
                                eng.borrow().component_set_json(
                                    uuid,
                                    29,
                                    &serde_json::json!({ "slopeSlideSpeed": v.max(0.0) }),
                                );
                            }
                        },
                    ))
                    .child(self.float_row(
                        uuid,
                        "Root Motion Mode",
                        "ch_rmmode",
                        json_i32(comp, "rootMotionMode", 2) as f32,
                        1.0,
                        cx,
                        {
                            let eng = eng.clone();
                            move |v| {
                                eng.borrow().component_set_json(
                                    uuid,
                                    29,
                                    &serde_json::json!({ "rootMotionMode": v.clamp(0.0, 2.0) as i32 }),
                                );
                            }
                        },
                    ))
                    .into_any_element()
            }
            "AudioSource" => {
                let clip_h = comp.get("handle").and_then(|v| v.as_u64()).unwrap_or(0);
                let volume = json_f32(comp, "volume", 1.0);
                let pitch = json_f32(comp, "pitch", 1.0);
                let pan = json_f32(comp, "pan", 0.0);
                let play_on_start = json_bool(comp, "playOnStart", false);
                let loop_audio = json_bool(comp, "loop", false);
                let spatial = json_bool(comp, "spatial", false);
                let min_dist = json_f32(comp, "minDistance", 1.0);
                let max_dist = json_f32(comp, "maxDistance", 50.0);
                let rolloff = json_i32(comp, "rolloffMode", 0).clamp(0, 3) as usize;
                let mixer_bus = comp
                    .get("mixerBus")
                    .and_then(|v| v.as_str())
                    .unwrap_or("SFX")
                    .to_string();
                let occlusion = json_bool(comp, "enableOcclusion", false);
                let occ_str = json_f32(comp, "occlusionStrength", 0.65);
                let occ_smooth = json_f32(comp, "occlusionSmoothSpeed", 8.0);
                let eng = self.engine.clone();
                let eng_h = self.engine.clone();
                let eng_bus = self.engine.clone();
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(crate::ui::asset_slot::ui_asset_slot(
                        format!("{uuid}-aud-clip"),
                        "Audio Clip",
                        clip_h,
                        &["Audio", "SoundCue"],
                        true,
                        &self.engine,
                        &self.overlay,
                        move |h, _| {
                            eng_h.borrow().component_set_json(
                                uuid,
                                23,
                                &serde_json::json!({ "handle": h }),
                            );
                        },
                    ))
                    .child(self.float_row(uuid, "Volume", "au_v", volume, 0.02, cx, {
                        let eng = eng.clone();
                        move |v| {
                            eng.borrow().set_audio_source(
                                uuid,
                                v.clamp(0.0, 4.0),
                                pitch,
                                pan,
                                play_on_start,
                                loop_audio,
                            );
                        }
                    }))
                    .child(self.float_row(uuid, "Pitch", "au_p", pitch, 0.02, cx, {
                        let eng = eng.clone();
                        move |v| {
                            eng.borrow().set_audio_source(
                                uuid,
                                volume,
                                v.clamp(0.1, 4.0),
                                pan,
                                play_on_start,
                                loop_audio,
                            );
                        }
                    }))
                    .child(self.bool_row("Play On Start", "au_pos", play_on_start, {
                        let eng = eng.clone();
                        move |b| {
                            eng.borrow()
                                .set_audio_source(uuid, volume, pitch, pan, b, loop_audio);
                        }
                    }))
                    .child(self.bool_row("Loop", "au_lp", loop_audio, {
                        let eng = eng.clone();
                        move |b| {
                            eng.borrow().set_audio_source(
                                uuid,
                                volume,
                                pitch,
                                pan,
                                play_on_start,
                                b,
                            );
                        }
                    }))
                    .child(crate::panels::inspector_components::text_row(
                        &self.text_inputs,
                        format!("{uuid}-au-bus"),
                        "Mixer Bus",
                        &mixer_bus,
                        "SFX",
                        window,
                        cx,
                        move |next, cx| {
                            patch_component(&eng_bus, uuid, 23, serde_json::json!({ "mixerBus": next }));
                            notify_editor_views(EditorViewKind::Inspector, cx);
                        },
                    ))
                    .child(self.bool_row("Spatial (3D)", "au_sp", spatial, {
                        let eng = eng.clone();
                        move |b| {
                            patch_component(&eng, uuid, 23, serde_json::json!({ "spatial": b }));
                        }
                    }))
                    .child(self.dropdown_row(
                        uuid,
                        "Rolloff Mode",
                        "au_rm",
                        &["Inverse", "Linear", "LinearSq", "InvTaper"],
                        rolloff,
                        {
                            let eng = eng.clone();
                            move |idx, _cx| {
                                patch_component(
                                    &eng,
                                    uuid,
                                    23,
                                    serde_json::json!({ "rolloffMode": idx as i32 }),
                                );
                            }
                        },
                    ))
                    .child(self.float_row(uuid, "Min Distance", "au_mind", min_dist, 0.2, cx, {
                        let eng = eng.clone();
                        move |v| {
                            patch_component(
                                &eng,
                                uuid,
                                23,
                                serde_json::json!({ "minDistance": v.max(0.01) }),
                            );
                        }
                    }))
                    .child(self.float_row(uuid, "Max Distance", "au_maxd", max_dist, 1.0, cx, {
                        let eng = eng.clone();
                        move |v| {
                            patch_component(
                                &eng,
                                uuid,
                                23,
                                serde_json::json!({ "maxDistance": v.max(min_dist) }),
                            );
                        }
                    }))
                    .child(self.bool_row("Occlusion", "au_occ", occlusion, {
                        let eng = eng.clone();
                        move |b| {
                            patch_component(
                                &eng,
                                uuid,
                                23,
                                serde_json::json!({ "enableOcclusion": b }),
                            );
                        }
                    }))
                    .child(self.float_row(uuid, "Occ Strength", "au_occs", occ_str, 0.05, cx, {
                        let eng = eng.clone();
                        move |v| {
                            patch_component(
                                &eng,
                                uuid,
                                23,
                                serde_json::json!({ "occlusionStrength": v.clamp(0.0, 1.0) }),
                            );
                        }
                    }))
                    .child(self.float_row(uuid, "Occ Smooth", "au_occsm", occ_smooth, 0.5, cx, {
                        let eng = eng.clone();
                        move |v| {
                            patch_component(
                                &eng,
                                uuid,
                                23,
                                serde_json::json!({ "occlusionSmoothSpeed": v.max(0.0) }),
                            );
                        }
                    }))
                    .into_any_element()
            }
            "WorldEnvironment" => {
                let sky_type = json_i32(comp, "skyType", 0).clamp(0, 1);
                let hdr_h = comp.get("hdrHandle").and_then(Value::as_u64).unwrap_or(0);
                let atmo = comp.get("atmosphere").unwrap_or(&Value::Null);
                let vf = comp.get("volumetricFog").unwrap_or(&Value::Null);
                let vc = comp.get("volumetricClouds").unwrap_or(&Value::Null);
                let eng = self.engine.clone();
                let mut environment_rows = vec![
                    self.dropdown_row(
                        uuid,
                        "Sky Type",
                        "we_sky_type",
                        &["HDRI", "Procedural Sky"],
                        sky_type as usize,
                        {
                            let eng = eng.clone();
                            move |idx, _cx| {
                                patch_component(
                                    &eng,
                                    uuid,
                                    25,
                                    serde_json::json!({ "skyType": idx }),
                                )
                            }
                        },
                    ),
                    self.bool_row(
                        "IBL Environment Lighting",
                        "we_ibl",
                        json_bool(comp, "enableIBL", true),
                        {
                            let eng = eng.clone();
                            move |v| {
                                patch_component(
                                    &eng,
                                    uuid,
                                    25,
                                    serde_json::json!({ "enableIBL": v }),
                                )
                            }
                        },
                    ),
                ];
                for (label, key, id, default, step, min) in [
                    ("Exposure", "exposure", "we_exp", 1.0, 0.025, 0.1),
                    ("Gamma", "gamma", "we_gamma", 2.2, 0.025, 1.4),
                    ("Ambient", "ambient", "we_ambient", 0.5, 0.025, 0.0),
                ] {
                    environment_rows.push(self.float_row(
                        uuid,
                        label,
                        id,
                        json_f32(comp, key, default),
                        step,
                        cx,
                        {
                            let eng = eng.clone();
                            let max = if key == "exposure" {
                                4.0
                            } else if key == "gamma" {
                                2.8
                            } else {
                                f32::MAX
                            };
                            move |v| {
                                patch_component(
                                    &eng,
                                    uuid,
                                    25,
                                    serde_json::json!({ (key): v.clamp(min, max) }),
                                )
                            }
                        },
                    ));
                }
                environment_rows.push(self.float_row(
                    uuid,
                    "Fog Density",
                    "we_fog_density",
                    json_f32(comp, "fogDensity", 0.0),
                    0.01,
                    cx,
                    {
                        let eng = eng.clone();
                        move |v| {
                            patch_component(
                                &eng,
                                uuid,
                                25,
                                serde_json::json!({ "fogDensity": v.max(0.0) }),
                            )
                        }
                    },
                ));
                if json_f32(comp, "fogDensity", 0.0) > 0.0 {
                    environment_rows.push(self.color_row(
                        "Fog Color",
                        "we_fog_color",
                        json_vec4(comp, "fogColor", [0.5, 0.6, 0.7, 1.0]),
                        true,
                        {
                            let eng = eng.clone();
                            move |v| {
                                patch_component(
                                    &eng,
                                    uuid,
                                    25,
                                    serde_json::json!({ "fogColor": v }),
                                )
                            }
                        },
                    ));
                    for (label, key, id, default) in [
                        ("Fog Start", "fogStart", "we_fog_start", 10.0),
                        ("Fog End", "fogEnd", "we_fog_end", 100.0),
                    ] {
                        environment_rows.push(self.float_row(
                            uuid,
                            label,
                            id,
                            json_f32(comp, key, default),
                            0.1,
                            cx,
                            {
                                let eng = eng.clone();
                                move |v| {
                                    patch_component(
                                        &eng,
                                        uuid,
                                        25,
                                        serde_json::json!({ (key): v.max(0.0) }),
                                    )
                                }
                            },
                        ));
                    }
                }
                if sky_type == 0 {
                    let eng_hdr = eng.clone();
                    environment_rows.push(crate::ui::asset_slot::ui_asset_slot(
                        format!("{uuid}-we-hdr"),
                        "Environment HDR",
                        hdr_h,
                        &["Texture"],
                        true,
                        &self.engine,
                        &self.overlay,
                        move |h, _| {
                            patch_component(
                                &eng_hdr,
                                uuid,
                                25,
                                serde_json::json!({ "hdrHandle": h }),
                            )
                        },
                    ));
                }
                let mut sections = vec![
                    self.inspector_group(
                        uuid,
                        "World Environment",
                        "we-main",
                        div()
                            .flex()
                            .flex_col()
                            .gap_1p5()
                            .children(environment_rows)
                            .into_any_element(),
                        cx,
                    ),
                ];

                if sky_type == 1 {
                    let mut atmosphere_rows = Vec::new();
                    for (label, key, id, default) in [
                        (
                            "Rayleigh Scattering",
                            "rayleighScattering",
                            "we_rayleigh",
                            [5.8, 13.5, 33.1],
                        ),
                        ("Mie Scattering", "mieScattering", "we_mie", [3.9, 3.9, 3.9]),
                        (
                            "Ground Albedo",
                            "groundAlbedo",
                            "we_ground",
                            [0.3, 0.3, 0.3],
                        ),
                    ] {
                        let v = json_vec3(atmo, key, default);
                        atmosphere_rows.push(self.color_row(label, id, [v[0], v[1], v[2], 1.0], false, {
                            let eng = eng.clone();
                            move |c| patch_component(&eng, uuid, 25, serde_json::json!({ "atmosphere": { (key): [c[0], c[1], c[2]] } }))
                        }));
                    }
                    for (label, key, id, default, step, min, max) in [
                        (
                            "Rayleigh Scale Height (km)",
                            "rayleighDensityH",
                            "we_rayleigh_h",
                            8.0,
                            0.025,
                            0.1,
                            50.0,
                        ),
                        (
                            "Mie Scale Height (km)",
                            "mieDensityH",
                            "we_mie_h",
                            1.2,
                            0.025,
                            0.1,
                            20.0,
                        ),
                        (
                            "Mie Anisotropy (g)",
                            "mieG",
                            "we_mie_g",
                            0.76,
                            0.01,
                            0.0,
                            0.99,
                        ),
                        (
                            "Planet Radius (km)",
                            "planetRadius",
                            "we_planet_r",
                            6360.0,
                            10.0,
                            100.0,
                            100000.0,
                        ),
                        (
                            "Atmosphere Radius (km)",
                            "atmosphereRadius",
                            "we_atmo_r",
                            6460.0,
                            10.0,
                            100.0,
                            100000.0,
                        ),
                    ] {
                        atmosphere_rows.push(self.float_row(uuid, label, id, json_f32(atmo, key, default), step, cx, {
                            let eng = eng.clone();
                            move |v| patch_component(&eng, uuid, 25, serde_json::json!({ "atmosphere": { (key): v.clamp(min, max) } }))
                        }));
                    }
                    sections.push(
                        self.inspector_group(
                            uuid,
                            "Atmosphere Parameters",
                            "we-atmosphere",
                            div()
                                .flex()
                                .flex_col()
                                .gap_1p5()
                                .children(atmosphere_rows)
                                .into_any_element(),
                            cx,
                        ),
                    );
                }

                let fog_enabled = json_bool(vf, "enabled", false);
                let mut fog_rows =
                    vec![
                        self.bool_row("Enable Volumetric Fog", "we_vfog_enabled", fog_enabled, {
                            let eng = eng.clone();
                            move |v| {
                                patch_component(
                                    &eng,
                                    uuid,
                                    25,
                                    serde_json::json!({ "volumetricFog": { "enabled": v } }),
                                )
                            }
                        }),
                    ];
                let fog_albedo = json_vec3(vf, "albedo", [0.85, 0.9, 1.0]);
                fog_rows.push(self.color_row("Fog Albedo", "we_vfog_albedo", [fog_albedo[0], fog_albedo[1], fog_albedo[2], 1.0], false, {
                    let eng = eng.clone();
                    move |v| patch_component(&eng, uuid, 25, serde_json::json!({ "volumetricFog": { "albedo": [v[0], v[1], v[2]] } }))
                }));
                for (label, key, id, default, step, min, max) in [
                    (
                        "Density",
                        "density",
                        "we_vfog_density",
                        0.02,
                        0.002,
                        0.0,
                        1.0,
                    ),
                    (
                        "Scattering",
                        "scattering",
                        "we_vfog_scattering",
                        0.75,
                        0.02,
                        0.0,
                        4.0,
                    ),
                    (
                        "Absorption",
                        "absorption",
                        "we_vfog_absorption",
                        0.15,
                        0.02,
                        0.0,
                        4.0,
                    ),
                    (
                        "Anisotropy (g)",
                        "anisotropy",
                        "we_vfog_anisotropy",
                        0.55,
                        0.02,
                        -0.9,
                        0.9,
                    ),
                    (
                        "Height Falloff",
                        "heightFalloff",
                        "we_vfog_falloff",
                        0.15,
                        0.01,
                        0.0,
                        4.0,
                    ),
                    (
                        "Height Offset",
                        "heightOffset",
                        "we_vfog_offset",
                        0.0,
                        0.25,
                        -500.0,
                        500.0,
                    ),
                    (
                        "Max Distance",
                        "maxDistance",
                        "we_vfog_distance",
                        120.0,
                        2.0,
                        10.0,
                        1000.0,
                    ),
                    (
                        "Light Shaft Intensity",
                        "lightShaftIntensity",
                        "we_vfog_shafts",
                        1.0,
                        0.05,
                        0.0,
                        8.0,
                    ),
                    (
                        "Temporal Blend",
                        "temporalBlend",
                        "we_vfog_temporal",
                        0.85,
                        0.01,
                        0.0,
                        0.98,
                    ),
                ] {
                    fog_rows.push(self.float_row(uuid, label, id, json_f32(vf, key, default), step, cx, {
                        let eng = eng.clone();
                        move |v| patch_component(&eng, uuid, 25, serde_json::json!({ "volumetricFog": { (key): v.clamp(min, max) } }))
                    }));
                }
                sections.push(
                    self.inspector_group(
                        uuid,
                        "Volumetric Fog & Light Shafts",
                        "we-volumetric-fog",
                        div()
                            .flex()
                            .flex_col()
                            .gap_1p5()
                            .children(fog_rows)
                            .into_any_element(),
                        cx,
                    ),
                );

                let cloud_enabled = json_bool(vc, "enabled", false);
                let mut cloud_rows = vec![self.bool_row(
                    "Enable Volumetric Clouds",
                    "we_cloud_enabled",
                    cloud_enabled,
                    {
                        let eng = eng.clone();
                        move |v| {
                            patch_component(
                                &eng,
                                uuid,
                                25,
                                serde_json::json!({ "volumetricClouds": { "enabled": v } }),
                            )
                        }
                    },
                )];
                let cloud_color = json_vec3(vc, "cloudColor", [1.0, 0.98, 0.95]);
                cloud_rows.push(self.color_row("Cloud Color", "we_cloud_color", [cloud_color[0], cloud_color[1], cloud_color[2], 1.0], false, {
                    let eng = eng.clone();
                    move |v| patch_component(&eng, uuid, 25, serde_json::json!({ "volumetricClouds": { "cloudColor": [v[0], v[1], v[2]] } }))
                }));
                for (label, key, id, default, step, min, max) in [
                    (
                        "Coverage",
                        "coverage",
                        "we_cloud_coverage",
                        0.52,
                        0.01,
                        0.0,
                        1.0,
                    ),
                    (
                        "Density",
                        "density",
                        "we_cloud_density",
                        0.045,
                        0.002,
                        0.0,
                        0.5,
                    ),
                    (
                        "Bottom Altitude",
                        "cloudBottomAltitude",
                        "we_cloud_bottom",
                        180.0,
                        5.0,
                        10.0,
                        5000.0,
                    ),
                    (
                        "Top Altitude",
                        "cloudTopAltitude",
                        "we_cloud_top",
                        520.0,
                        5.0,
                        50.0,
                        10000.0,
                    ),
                    (
                        "Scale",
                        "scale",
                        "we_cloud_scale",
                        0.0012,
                        0.0001,
                        0.0001,
                        0.02,
                    ),
                    (
                        "Detail Scale",
                        "detailScale",
                        "we_cloud_detail",
                        0.0065,
                        0.0005,
                        0.0005,
                        0.05,
                    ),
                    (
                        "Wind Speed",
                        "windSpeed",
                        "we_cloud_wind_speed",
                        8.0,
                        0.25,
                        0.0,
                        100.0,
                    ),
                    (
                        "Silver Lining",
                        "silverLiningIntensity",
                        "we_cloud_silver",
                        1.4,
                        0.05,
                        0.0,
                        5.0,
                    ),
                    (
                        "Ambient Intensity",
                        "ambientIntensity",
                        "we_cloud_ambient",
                        0.35,
                        0.02,
                        0.0,
                        2.0,
                    ),
                    (
                        "Max Distance",
                        "maxDistance",
                        "we_cloud_distance",
                        12000.0,
                        100.0,
                        500.0,
                        50000.0,
                    ),
                    (
                        "Temporal Blend",
                        "temporalBlend",
                        "we_cloud_temporal",
                        0.8,
                        0.01,
                        0.0,
                        0.95,
                    ),
                ] {
                    cloud_rows.push(self.float_row(uuid, label, id, json_f32(vc, key, default), step, cx, {
                        let eng = eng.clone();
                        move |v| patch_component(&eng, uuid, 25, serde_json::json!({ "volumetricClouds": { (key): v.clamp(min, max) } }))
                    }));
                }
                let wind = json_vec2(vc, "windDirection", [1.0, 0.25]);
                for (label, axis, value) in [("Wind Dir X", 0, wind[0]), ("Wind Dir Z", 1, wind[1])]
                {
                    cloud_rows.push(self.float_row(uuid, label, if axis == 0 { "we_cloud_wind_x" } else { "we_cloud_wind_z" }, value, 0.05, cx, {
                        let eng = eng.clone();
                        move |v| {
                            let mut direction = wind;
                            direction[axis] = v.clamp(-1.0, 1.0);
                            patch_component(&eng, uuid, 25, serde_json::json!({ "volumetricClouds": { "windDirection": direction } }));
                        }
                    }));
                }
                sections.push(
                    self.inspector_group(
                        uuid,
                        "Volumetric Clouds",
                        "we-volumetric-clouds",
                        div()
                            .flex()
                            .flex_col()
                            .gap_1p5()
                            .children(cloud_rows)
                            .into_any_element(),
                        cx,
                    ),
                );
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .children(sections)
                    .into_any_element()
            }
            _ => {
                let hierarchy = self.hierarchy_cache.borrow();
                if let Some(ext) = render_extended_component_body(
                    &self.engine,
                    &self.overlay,
                    &self.cached_ext_json,
                    &self.text_inputs,
                    &hierarchy,
                    uuid,
                    comp_type,
                    window,
                    cx,
                ) {
                    return ext;
                }
                let mut rows = Vec::new();
                if let Some(obj) = comp.as_object() {
                    for (k, v) in obj {
                        if k == "type" || k == "displayName" {
                            continue;
                        }
                        rows.push(kv_row(k.clone(), v.to_string()));
                    }
                }
                if rows.is_empty() {
                    div()
                        .text_size(font_xs())
                        .text_color(c(TEXT_MUTED))
                        .child("No editable properties.")
                        .into_any_element()
                } else {
                    div()
                        .flex()
                        .flex_col()
                        .gap_1()
                        .children(rows)
                        .into_any_element()
                }
            }
        }
    }

    fn inspector_group(
        &self,
        uuid: u64,
        title: &'static str,
        key: &'static str,
        body: AnyElement,
        cx: &mut Context<Self>,
    ) -> AnyElement {
        let collapse_key = format!("{uuid}:group:{key}");
        let collapsed = self.collapsed_components.contains(&collapse_key);
        let view = cx.entity().clone();
        let toggle_key = collapse_key;
        collapsible_card(
            format!("inspector-group-{uuid}-{key}"),
            title,
            Icon::Layers,
            ACCENT_CAMERA,
            true,
            collapsed,
            move |_, cx| {
                view.update(cx, |panel, cx| {
                    if !panel.collapsed_components.remove(&toggle_key) {
                        panel.collapsed_components.insert(toggle_key.clone());
                    }
                    cx.notify();
                });
            },
            None,
            body,
        )
    }

    #[allow(clippy::too_many_arguments)]
    fn vec2_scrub(
        &self,
        uuid: u64,
        label: &'static str,
        id_prefix: &'static str,
        v: [f32; 2],
        default_v: [f32; 2],
        step: f32,
        cx: &mut Context<Self>,
        apply: impl Fn([f32; 2]) + 'static,
    ) -> AnyElement {
        let apply = Rc::new(apply);
        let a0 = apply.clone();
        let a1 = apply;
        div()
            .flex()
            .items_center()
            .justify_between()
            .gap_2()
            .child(
                div()
                    .w(px(62.0))
                    .flex_shrink_0()
                    .text_size(font_xs())
                    .text_color(c(TEXT_MUTED))
                    .truncate()
                    .child(label),
            )
            .child(
                div()
                    .flex_1()
                    .min_w_0()
                    .flex()
                    .items_center()
                    .gap_1()
                    .child(self.axis_chip(
                        uuid,
                        id_prefix,
                        0,
                        "X",
                        AXIS_X,
                        v[0],
                        default_v[0],
                        step,
                        cx,
                        move |nx| a0([nx, v[1]]),
                    ))
                    .child(self.axis_chip(
                        uuid,
                        id_prefix,
                        1,
                        "Y",
                        AXIS_Y,
                        v[1],
                        default_v[1],
                        step,
                        cx,
                        move |ny| a1([v[0], ny]),
                    )),
            )
            .into_any_element()
    }

    #[allow(clippy::too_many_arguments)]
    fn vec3_scrub(
        &self,
        uuid: u64,
        label: &'static str,
        id_prefix: &'static str,
        v: [f32; 3],
        default_v: [f32; 3],
        step: f32,
        cx: &mut Context<Self>,
        apply: impl Fn([f32; 3]) + 'static,
    ) -> AnyElement {
        let apply = Rc::new(apply);
        let a0 = apply.clone();
        let a1 = apply.clone();
        let a2 = apply;
        div()
            .flex()
            .items_center()
            .justify_between()
            .gap_2()
            .child(
                div()
                    .w(px(62.0))
                    .flex_shrink_0()
                    .text_size(font_xs())
                    .text_color(c(TEXT_MUTED))
                    .truncate()
                    .child(label),
            )
            .child(
                div()
                    .flex_1()
                    .min_w_0()
                    .flex()
                    .items_center()
                    .gap_1()
                    .child(self.axis_chip(
                        uuid,
                        id_prefix,
                        0,
                        "X",
                        AXIS_X,
                        v[0],
                        default_v[0],
                        step,
                        cx,
                        move |nx| a0([nx, v[1], v[2]]),
                    ))
                    .child(self.axis_chip(
                        uuid,
                        id_prefix,
                        1,
                        "Y",
                        AXIS_Y,
                        v[1],
                        default_v[1],
                        step,
                        cx,
                        move |ny| a1([v[0], ny, v[2]]),
                    ))
                    .child(self.axis_chip(
                        uuid,
                        id_prefix,
                        2,
                        "Z",
                        AXIS_Z,
                        v[2],
                        default_v[2],
                        step,
                        cx,
                        move |nz| a2([v[0], v[1], nz]),
                    )),
            )
            .into_any_element()
    }

    #[allow(clippy::too_many_arguments)]
    fn axis_chip(
        &self,
        uuid: u64,
        id_prefix: &'static str,
        axis_idx: usize,
        axis_label: &'static str,
        axis_hex: u32,
        value: f32,
        default_val: f32,
        step: f32,
        cx: &mut Context<Self>,
        apply: impl Fn(f32) + 'static,
    ) -> AnyElement {
        let apply = Rc::new(apply);
        let apply_reset = apply.clone();
        let num_el = self.numeric_field_el(uuid, id_prefix, axis_idx, value, step, cx, apply);
        div()
            .flex_1()
            .min_w_0()
            .flex()
            .items_center()
            .gap(px(1.0))
            .child(render_axis_tag(axis_label, axis_hex, move |_, cx| {
                apply_reset(default_val);
                notify_editor_views(EditorViewKind::Inspector, cx);
            }))
            .child(num_el)
            .into_any_element()
    }

    // Property fields: each row supplies a widget to the shared label layout.
    // The inspector retains ownership of edits and view notifications.
    #[allow(clippy::too_many_arguments)]
    fn float_row(
        &self,
        uuid: u64,
        label: &'static str,
        id_prefix: &'static str,
        value: f32,
        step: f32,
        cx: &mut Context<Self>,
        apply: impl Fn(f32) + 'static,
    ) -> AnyElement {
        let apply = Rc::new(apply);
        crate::ui::property_row::property_row(
            label,
            div()
                .w(px(110.0))
                .child(self.numeric_field_el(uuid, id_prefix, 0, value, step, cx, apply)),
        )
    }

    fn numeric_field_el(
        &self,
        uuid: u64,
        id_prefix: &'static str,
        axis_idx: usize,
        value: f32,
        step: f32,
        cx: &mut Context<Self>,
        apply: Rc<dyn Fn(f32)>,
    ) -> AnyElement {
        let field_key = format!("{uuid}:{id_prefix}:{axis_idx}");
        let active_scrub = self.active_scrub.clone();
        let editor_ref = self.numeric_editor.clone();

        let (is_editing, editing_info, focus_handle, key_cb) = {
            let guard = editor_ref.borrow();
            if let Some((active_key, ent)) = guard.as_ref() {
                if active_key == &field_key {
                    let ed = ent.read(cx);
                    let info = Some((ed.text.clone(), ed.cursor, ed.selected_all));
                    let fh = Some(ed.focus_handle.clone());
                    let ent_kd = ent.clone();
                    let ed_ref_kd = editor_ref.clone();
                    let kd: Rc<dyn Fn(&KeyDownEvent, &mut Window, &mut App)> =
                        Rc::new(move |ev, _, cx| {
                            let mut finished = false;
                            ent_kd.update(cx, |ed, cx| {
                                ed.handle_key_down(ev, cx, |_, _| {
                                    finished = true;
                                });
                            });
                            if finished {
                                *ed_ref_kd.borrow_mut() = None;
                            }
                            notify_editor_views(EditorViewKind::Inspector, cx);
                        });
                    (true, info, fh, Some(kd))
                } else {
                    (false, None, None, None)
                }
            } else {
                (false, None, None, None)
            }
        };

        let display_val = format_compact_float(value);
        let editor_ref_click = self.numeric_editor.clone();
        let fk_down = field_key.clone();

        render_numeric_box(
            (id_prefix, axis_idx),
            display_val,
            is_editing,
            editing_info.as_ref().map(|(t, c, s)| (t.as_str(), *c, *s)),
            move |ev: &MouseDownEvent, _, cx| {
                cx.stop_propagation();
                if !is_editing {
                    let prev_edit = editor_ref_click.borrow_mut().take();
                    if let Some((_, prev_ent)) = prev_edit {
                        let parsed = prev_ent.read(cx).parse_and_clamp();
                        let on_commit = prev_ent.read(cx).on_commit.clone();
                        if let Some(v) = parsed {
                            on_commit(v, cx);
                        }
                    }
                    *active_scrub.borrow_mut() = Some(ActiveScrub {
                        key: fk_down.clone(),
                        start_x: f32::from(ev.position.x),
                        start_val: value,
                        last_val: value,
                        step,
                        did_drag: false,
                        apply: apply.clone(),
                    });
                    notify_editor_views(EditorViewKind::Inspector, cx);
                }
            },
            key_cb,
            focus_handle,
        )
    }

    fn color_row(
        &self,
        label: &'static str,
        id: &'static str,
        color: [f32; 4],
        with_alpha: bool,
        apply: impl Fn([f32; 4]) + 'static,
    ) -> AnyElement {
        let apply = Rc::new(apply);
        let ov = self.overlay.clone();
        let r_u8 = (color[0].clamp(0.0, 1.0) * 255.0).round() as u8;
        let g_u8 = (color[1].clamp(0.0, 1.0) * 255.0).round() as u8;
        let b_u8 = (color[2].clamp(0.0, 1.0) * 255.0).round() as u8;

        crate::ui::property_row::property_row(
            label,
            div()
                .flex()
                .items_center()
                .gap_1p5()
                .child(
                    div()
                        .text_size(font_xs())
                        .text_color(c(TEXT_MUTED))
                        .child(format!("#{r_u8:02X}{g_u8:02X}{b_u8:02X}")),
                )
                .child(color_swatch(id, color, move |pos, _, cx| {
                    let apply_cb = apply.clone();
                    ov.borrow_mut().open_color_picker(
                        pos,
                        color,
                        with_alpha,
                        Rc::new(move |next_rgba, cx| {
                            apply_cb(next_rgba);
                            notify_editor_views(EditorViewKind::Inspector, cx);
                        }),
                        cx,
                    );
                    notify_overlay_views(cx);
                })),
        )
    }

    fn bool_row(
        &self,
        label: &'static str,
        id: &'static str,
        current: bool,
        apply: impl Fn(bool) + 'static,
    ) -> AnyElement {
        crate::ui::property_row::property_row(
            label,
            ui_switch(id, current, move |_, cx| {
                apply(!current);
                notify_editor_views(EditorViewKind::Inspector, cx);
            }),
        )
    }

    #[allow(clippy::too_many_arguments)]
    fn segmented_pair(
        &self,
        label: &'static str,
        id_prefix: &'static str,
        true_lbl: &'static str,
        false_lbl: &'static str,
        current: bool,
        cx: &mut Context<Self>,
        apply: impl Fn(bool) + 'static,
    ) -> AnyElement {
        let apply = Rc::new(apply);
        let a_t = apply.clone();
        let a_f = apply;
        crate::ui::property_row::property_row(
            label,
            div()
                .p(px(2.0))
                .rounded(px(RADIUS_SM))
                .bg(c(PANEL_BG))
                .border_1()
                .border_color(c(BORDER_SUBTLE))
                .flex()
                .items_center()
                .gap(px(2.0))
                .child(
                    segmented_pill((id_prefix, 0usize), true_lbl, None, current).on_click(
                        cx.listener(move |_, _, _, cx| {
                            a_t(true);
                            cx.notify();
                        }),
                    ),
                )
                .child(
                    segmented_pill((id_prefix, 1usize), false_lbl, None, !current).on_click(
                        cx.listener(move |_, _, _, cx| {
                            a_f(false);
                            cx.notify();
                        }),
                    ),
                ),
        )
    }

    fn dropdown_row(
        &self,
        uuid: u64,
        label: &'static str,
        id: &'static str,
        options: &'static [&'static str],
        selected: usize,
        apply: impl Fn(usize, &mut App) + 'static,
    ) -> AnyElement {
        let selected = selected.min(options.len().saturating_sub(1));
        let trigger_key = format!("inspector-dropdown-{uuid}-{id}");
        let trigger_bounds = self.dropdown_trigger_bounds.clone();
        let overlay = self.overlay.clone();
        let apply = Rc::new(apply);

        crate::ui::property_row::property_row(
            label,
            ui_combo_box(
                format!("{trigger_key}-button"),
                options.get(selected).copied().unwrap_or_default(),
                None,
                false,
                Some(144.0),
                trigger_key.clone(),
                trigger_bounds.clone(),
            )
            .on_click(move |ev: &gpui::ClickEvent, _, cx| {
                let bounds = get_trigger_bounds(&trigger_bounds, &trigger_key, ev.position());
                let items: Vec<MenuItem> = options
                    .iter()
                    .enumerate()
                    .map(|(index, option)| {
                        let apply = apply.clone();
                        MenuItem::toggle(*option, index == selected, move |_, cx| {
                            apply(index, cx);
                            notify_scene_views(cx);
                        })
                    })
                    .collect();
                overlay.borrow_mut().open_anchored_menu(
                    bounds,
                    PopoverPlacement::BottomStart,
                    items,
                );
                notify_overlay_views(cx);
            }),
        )
    }

    fn cycle_row(
        &self,
        label: &'static str,
        current_text: &'static str,
        id: &'static str,
        cx: &mut Context<Self>,
        apply: impl Fn() + 'static,
    ) -> AnyElement {
        crate::ui::property_row::property_row(
            label,
            ui_button(
                id,
                current_text,
                ButtonVariant::Secondary,
                ButtonSize::Xs,
                None,
            )
            .on_click(cx.listener(move |_, _, _, cx| {
                apply();
                cx.notify();
            })),
        )
    }
}

fn component_icon_and_accent(comp_type: &str) -> (Icon, u32) {
    match comp_type {
        "Transform" => (Icon::Move, ACCENT_PREFAB),
        "Camera" => (Icon::Camera, ACCENT_CAMERA),
        "DirectionalLight" | "PointLight" | "SpotLight" | "PointLight2D" | "IrradianceVolume"
        | "ReflectionProbe" => (Icon::Sun, STATUS_WARNING),
        "StaticMesh" | "Decal" => (Icon::Box, ACCENT_STATIC_MESH),
        "Arrow" => (Icon::Navigation, ACCENT_CAMERA),
        "SkeletalMesh" => (Icon::Box, ACCENT_SKELETAL_MESH),
        "Sprite2D" | "Circle2D" | "Animator2D" => (Icon::Image, ACCENT_MATERIAL),
        "Rigidbody"
        | "Rigidbody2D"
        | "BoxCollider"
        | "SphereCollider"
        | "CapsuleCollider"
        | "PlaneCollider"
        | "MeshCollider"
        | "HeightFieldCollider"
        | "PhysicsJoint"
        | "Vehicle"
        | "Ragdoll"
        | "BoxCollider2D"
        | "CircleCollider2D"
        | "CharacterController" => (Icon::Shield, ACCENT_PHYSICS),
        "AudioSource" | "AudioListener" | "AudioReverbZone" => (Icon::Volume2, ACCENT_AUDIO),
        "WorldEnvironment" | "Terrain" | "StreamingVolume" => (Icon::Globe, ACCENT_ENVIRONMENT),
        "LuaScript" | "Script" | "CSharpScript" | "BehaviorTree" => (Icon::Code, ACCENT_SCRIPT_LUA),
        "ParticleSystem" | "VfxEffect" | "TrailRenderer" => (Icon::Flame, STATUS_WARNING),
        "VirtualCamera" | "SpringArm" => (Icon::Camera, ACCENT_CAMERA),
        "GameplayTag" | "TimeDilation" | "SaveableEntity" => (Icon::SlidersHorizontal, TEXT_SECONDARY),
        "NavMesh" | "NavAgent" => (Icon::Map, ACCENT_ENVIRONMENT),
        "Prefab" => (Icon::Package, ACCENT_PREFAB),
        "NetworkIdentity" => (Icon::Radio, ACCENT_CAMERA),
        _ => (Icon::Layers, TEXT_SECONDARY),
    }
}

fn kv_row(key: impl Into<String>, val: impl Into<String>) -> AnyElement {
    crate::ui::property_row::property_row(
        key,
        div()
            .text_color(c(TEXT_SECONDARY))
            .text_size(font_md())
            .truncate()
            .child(val.into()),
    )
}

fn patch_component(
    engine: &Rc<RefCell<EngineBridge>>,
    uuid: u64,
    component_type: i32,
    patch: Value,
) {
    engine
        .borrow()
        .component_set_json(uuid, component_type, &patch);
}

fn json_f32(comp: &Value, key: &str, default: f32) -> f32 {
    comp.get(key)
        .and_then(|v| v.as_f64())
        .map(|f| f as f32)
        .unwrap_or(default)
}

fn json_i32(comp: &Value, key: &str, default: i32) -> i32 {
    comp.get(key)
        .and_then(|v| v.as_i64())
        .map(|i| i as i32)
        .unwrap_or(default)
}

fn json_bool(comp: &Value, key: &str, default: bool) -> bool {
    comp.get(key).and_then(|v| v.as_bool()).unwrap_or(default)
}

fn json_vec2(comp: &Value, key: &str, default: [f32; 2]) -> [f32; 2] {
    let Some(arr) = comp.get(key).and_then(|v| v.as_array()) else {
        return default;
    };
    if arr.len() < 2 {
        return default;
    }
    [
        arr[0].as_f64().unwrap_or(default[0] as f64) as f32,
        arr[1].as_f64().unwrap_or(default[1] as f64) as f32,
    ]
}

fn json_vec3(comp: &Value, key: &str, default: [f32; 3]) -> [f32; 3] {
    let Some(arr) = comp.get(key).and_then(|v| v.as_array()) else {
        return default;
    };
    if arr.len() < 3 {
        return default;
    }
    [
        arr[0].as_f64().unwrap_or(default[0] as f64) as f32,
        arr[1].as_f64().unwrap_or(default[1] as f64) as f32,
        arr[2].as_f64().unwrap_or(default[2] as f64) as f32,
    ]
}

fn json_vec4(comp: &Value, key: &str, default: [f32; 4]) -> [f32; 4] {
    let Some(arr) = comp.get(key).and_then(|v| v.as_array()) else {
        return default;
    };
    if arr.len() < 4 {
        return default;
    }
    [
        arr[0].as_f64().unwrap_or(default[0] as f64) as f32,
        arr[1].as_f64().unwrap_or(default[1] as f64) as f32,
        arr[2].as_f64().unwrap_or(default[2] as f64) as f32,
        arr[3].as_f64().unwrap_or(default[3] as f64) as f32,
    ]
}

#[allow(dead_code)]
fn _unused_import_guard() {
    let _ = AXIS_W;
}

impl Drop for InspectorPanel {
    fn drop(&mut self) {
        if let Some(id) = self.entity_id {
            unregister_editor_view(EditorViewKind::Inspector, id);
        }
    }
}

impl gpui::Render for InspectorPanel {
    fn render(&mut self, window: &mut Window, cx: &mut Context<Self>) -> impl IntoElement {
        if self.entity_id.is_none() {
            let id = cx.entity_id();
            self.entity_id = Some(id);
            register_editor_view(EditorViewKind::Inspector, id);
        }
        self.refresh_hierarchy_if_dirty();
        let selected_uuid = self.engine.borrow().selected_entity;
        let hierarchy_rc = self.hierarchy_cache.clone();
        let ae_rc = self.asset_editors.clone();
        let hierarchy_ref = hierarchy_rc.borrow();
        let ae_map = ae_rc.borrow().clone();
        self.render_panel(&hierarchy_ref, selected_uuid, &ae_map, window, cx)
    }
}
