#![allow(dead_code)]

//! Scene hierarchy panel for entity selection and hierarchy editing.

use std::cell::{Cell, RefCell};
use std::collections::{HashMap, HashSet};
use std::rc::Rc;
use std::time::Duration;

use gpui::{
    App, Context, Entity, EntityId, FocusHandle, IntoElement, KeyDownEvent, ParentElement, Styled,
    Window, div, prelude::*,
};

use crate::engine::{
    EngineBridge, HierarchyNodeJson, count_entities_in_tree, hierarchy_entity_order,
};
use crate::panels::inspector::InspectorTarget;
use crate::ui::context_menu::MenuItem;
use crate::ui::controls::{ButtonSize, ButtonVariant, icon_button, ui_button};
use crate::ui::icons::{Icon, lucide_icon};
use crate::ui::modal::ModalState;
use crate::ui::overlay::{
    EditorViewKind, OverlayState, notify_editor_views, notify_overlay_views, notify_scene_views,
    notify_selection_views, register_editor_view, unregister_editor_view,
};
use crate::ui::popover::{
    PopoverPlacement, TriggerBoundsMap, get_trigger_bounds, new_trigger_bounds_map,
    track_trigger_bounds,
};
use crate::ui::text_input::TextInput;
use crate::ui::theme::{
    ACCENT_AUDIO, ACCENT_CAMERA, ACCENT_ENVIRONMENT, ACCENT_FOLDER, ACCENT_PHYSICS, ACCENT_PREFAB,
    ACCENT_SCRIPT_LUA, ACCENT_STATIC_MESH, BORDER_SUBTLE, FONT_UI, PANEL_BG, STATUS_WARNING, TEXT,
    TEXT_MUTED, TEXT_SECONDARY, c, font_sm, font_xs,
};
use crate::ui::tooltip::TooltipExt;
use crate::ui::tree_view::{TreeCallbacks, TreeRow, TreeState, render_tree_view};

#[derive(Clone)]
struct EntityMeta {
    name: String,
    parent_uuid: u64,
    is_active: bool,
    is_folder: bool,
    is_prefab: bool,
    has_mesh: bool,
    child_count: usize,
}

fn build_create_submenu(
    engine: Rc<RefCell<EngineBridge>>,
    inspector_target: Rc<RefCell<InspectorTarget>>,
    parent_uid: u64,
) -> Vec<MenuItem> {
    let make_item = |label: &'static str, preset: &'static str, icon: Icon| {
        let eng = engine.clone();
        let tgt = inspector_target.clone();
        MenuItem::action(label, move |_, cx| {
            if let Some(id) = eng.borrow_mut().create_entity_preset(preset, parent_uid) {
                *tgt.borrow_mut() = InspectorTarget::Entity(id);
            }
            notify_scene_views(cx);
        })
        .with_icon(icon, None)
    };

    vec![
        make_item("Empty Entity", "Empty", Icon::Dot),
        make_item("Folder", "Folder", Icon::FolderPlus),
        MenuItem::Separator,
        MenuItem::submenu(
            "3D Primitives",
            vec![
                make_item("Cube", "Cube", Icon::Box),
                make_item("Sphere", "Sphere", Icon::Globe),
                make_item("UV Sphere", "UVSphere", Icon::Globe),
                make_item("Icosphere", "Icosphere", Icon::Globe),
                make_item("Plane", "Plane", Icon::Square),
                make_item("Cylinder", "Cylinder", Icon::Box),
                make_item("Capsule", "Capsule", Icon::Box),
                make_item("Cone", "Cone", Icon::Box),
                make_item("Torus", "Torus", Icon::Globe),
            ],
        )
        .with_icon(Icon::Box, Some(ACCENT_STATIC_MESH)),
        MenuItem::submenu(
            "2D Objects",
            vec![
                make_item("Sprite 2D", "Sprite2D", Icon::Image),
                make_item("Circle 2D", "Circle2D", Icon::Dot),
                make_item("Point Light 2D", "PointLight2D", Icon::Lightbulb),
                make_item("Text", "Text", Icon::Pencil),
            ],
        )
        .with_icon(Icon::Image, Some(ACCENT_PREFAB)),
        MenuItem::submenu(
            "Lighting & Environment",
            vec![
                make_item("Directional Light", "DirectionalLight", Icon::Sun),
                make_item("Point Light", "PointLight", Icon::Lightbulb),
                make_item("Spot Light", "SpotLight", Icon::Zap),
                make_item("World Environment", "WorldEnvironment", Icon::Globe),
                make_item("Irradiance Volume", "IrradianceVolume", Icon::Box),
                make_item("Reflection Probe", "ReflectionProbe", Icon::Sparkles),
                make_item("Decal", "Decal", Icon::Layers),
            ],
        )
        .with_icon(Icon::Sun, Some(STATUS_WARNING)),
        MenuItem::submenu(
            "Gameplay & World",
            vec![
                make_item("Camera", "Camera", Icon::Camera),
                make_item("Audio Source", "AudioSource", Icon::Volume2),
                make_item("Audio Listener", "AudioListener", Icon::Volume2),
                make_item("Particle System", "ParticleSystem", Icon::Flame),
                make_item("Terrain", "Terrain", Icon::Map),
                make_item("NavMesh", "NavMesh", Icon::Grid2x2),
                make_item("Widget", "Widget", Icon::LayoutGrid),
            ],
        )
        .with_icon(Icon::Map, Some(ACCENT_ENVIRONMENT)),
    ]
}

/// Scene tree panel for selecting, renaming, and rearranging entities.
pub struct HierarchyPanel {
    entity_id: Option<EntityId>,
    engine: Rc<RefCell<EngineBridge>>,
    inspector_target: Rc<RefCell<InspectorTarget>>,
    overlay: Rc<RefCell<OverlayState>>,
    hierarchy_cache: Rc<RefCell<Vec<HierarchyNodeJson>>>,
    tree_state: Rc<RefCell<TreeState>>,
    trigger_bounds: TriggerBoundsMap,
    search_input: Option<Entity<TextInput>>,
    filter_query: String,
    search_generation: Rc<Cell<u64>>,
}

impl HierarchyPanel {
    /// Creates a hierarchy panel backed by shared scene and selection state.
    pub fn new(
        engine: Rc<RefCell<EngineBridge>>,
        inspector_target: Rc<RefCell<InspectorTarget>>,
    ) -> Self {
        Self {
            entity_id: None,
            engine,
            inspector_target,
            overlay: Rc::new(RefCell::new(OverlayState::default())),
            hierarchy_cache: Rc::new(RefCell::new(Vec::new())),
            tree_state: Rc::new(RefCell::new(TreeState::default())),
            trigger_bounds: new_trigger_bounds_map(),
            search_input: None,
            filter_query: String::new(),
            search_generation: Rc::new(Cell::new(0)),
        }
    }

    /// Shares the latest hierarchy snapshot with the panel.
    pub fn set_hierarchy_cache(&mut self, cache: Rc<RefCell<Vec<HierarchyNodeJson>>>) {
        self.hierarchy_cache = cache;
    }

    /// Connects the panel to workspace overlay state.
    pub fn set_overlay(&mut self, overlay: Rc<RefCell<OverlayState>>) {
        self.overlay = overlay;
    }

    /// Returns focus targets exposed by this panel.
    pub fn focus_handles(&self, cx: &App) -> Vec<FocusHandle> {
        self.search_input
            .as_ref()
            .map(|e| vec![e.read(cx).focus_handle.clone()])
            .unwrap_or_default()
    }

    fn ensure_search(&mut self, cx: &mut Context<Self>) -> Entity<TextInput> {
        if let Some(ent) = &self.search_input {
            return ent.clone();
        }
        let owner = cx.entity().downgrade();
        let generation = self.search_generation.clone();
        let ent = cx.new(|cx| {
            TextInput::new("Search entities...", cx)
                .with_leading_icon(Icon::Search)
                .with_clearable(true)
                .with_compact(true)
                .on_debounced_change(
                    owner,
                    generation,
                    Duration::from_millis(100),
                    |this, value, cx| {
                        let query = value.trim().to_ascii_lowercase();
                        if this.filter_query != query {
                            this.filter_query = query;
                            cx.notify();
                        }
                    },
                )
        });
        self.search_input = Some(ent.clone());
        ent
    }

    /// Opens a rename prompt for the requested entity.
    pub fn open_rename_modal(
        engine: Rc<RefCell<EngineBridge>>,
        overlay: Rc<RefCell<OverlayState>>,
        uid: u64,
        current_name: String,
        cx: &mut App,
    ) {
        let modal = ModalState::prompt(
            "Rename Entity",
            "Enter a new entity name:",
            "Entity name",
            current_name,
            "Rename",
            move |new_name, _, cx| {
                let trimmed = new_name.trim();
                if !trimmed.is_empty() {
                    engine.borrow().rename_entity(uid, trimmed);
                    notify_scene_views(cx);
                }
                notify_overlay_views(cx);
            },
            cx,
        );
        overlay.borrow_mut().open_modal(modal);
        notify_overlay_views(cx);
    }

    /// Renders the entity tree and its selection and hierarchy actions.
    // Scene hierarchy header, search field and selectable entity tree.
    pub fn render_panel(
        &mut self,
        hierarchy: &[HierarchyNodeJson],
        selected_uuid: Option<u64>,
        selected_uuids: &[u64],
        window: &mut Window,
        cx: &mut Context<Self>,
    ) -> gpui::AnyElement {
        if self.entity_id.is_none() {
            let id = cx.entity_id();
            self.entity_id = Some(id);
            register_editor_view(EditorViewKind::Hierarchy, id);
        }
        let native_selection: HashSet<u64> = selected_uuids.iter().copied().collect();
        let selection_anchor = self.engine.borrow().selection_anchor();
        // The tree's own click handler syncs `primary_selected` before the next render, so a
        // mismatch here means the selection changed elsewhere (e.g. picked in the viewport).
        let mut reveal_target: Option<u64> = None;
        {
            let mut st = self.tree_state.borrow_mut();
            if st.selected != native_selection {
                st.selected = native_selection;
                st.anchor_selected = selection_anchor.or(selected_uuid);
            }
            let new_primary = selected_uuid.filter(|uid| st.selected.contains(uid));
            if new_primary.is_some() && new_primary != st.primary_selected {
                reveal_target = new_primary;
            }
            st.primary_selected = new_primary;
        }

        // Expand collapsed ancestors so the selected row exists in the flattened list.
        if let Some(target) = reveal_target {
            let mut path = Vec::new();
            if collect_ancestors(hierarchy, target, &mut path) {
                let mut st = self.tree_state.borrow_mut();
                for ancestor in path {
                    st.collapsed.remove(&ancestor);
                }
            }
        }

        let search_ent = self.ensure_search(cx);
        let filter_query = self.filter_query.clone();

        let total_entities = count_entities_in_tree(hierarchy);
        let mut flat: Vec<TreeRow> = Vec::new();
        let mut meta_map: HashMap<u64, EntityMeta> = HashMap::new();
        {
            let st = self.tree_state.borrow();
            flatten_tree(
                hierarchy,
                0,
                0,
                &st.collapsed,
                &filter_query,
                &mut flat,
                &mut meta_map,
            );
        }
        if let Some(target) = reveal_target {
            if let Some(index) = flat.iter().position(|row| row.id == target) {
                self.tree_state
                    .borrow()
                    .scroll_handle
                    .scroll_to_item(index, gpui::ScrollStrategy::Center);
            }
        }
        let selection_order = hierarchy_entity_order(hierarchy);
        let order_select = selection_order.clone();
        let meta_rc = Rc::new(meta_map);

        let eng_select = self.engine.clone();
        let tgt_select = self.inspector_target.clone();
        let st_select = self.tree_state.clone();

        let st_ctx_sel = self.tree_state.clone();
        let order_context = selection_order.clone();
        let st_collapse = self.tree_state.clone();
        let eng_focus = self.engine.clone();
        let tgt_activate = self.inspector_target.clone();
        let eng_drop = self.engine.clone();
        let eng_root = self.engine.clone();

        let eng_ctx = self.engine.clone();
        let tgt_ctx = self.inspector_target.clone();
        let ov_ctx = self.overlay.clone();
        let meta_ctx = meta_rc.clone();

        let eng_ctx_key = self.engine.clone();
        let ov_key = self.overlay.clone();
        let meta_key = meta_rc.clone();
        let tgt_key = self.inspector_target.clone();

        let eng_vis = self.engine.clone();
        let meta_vis = meta_rc.clone();

        let callbacks = TreeCallbacks {
            on_select: Rc::new(move |uid, ctrl, shift, _, cx| {
                let selected_vec = eng_select.borrow_mut().select_entity_with_modifiers(
                    Some(uid),
                    ctrl,
                    shift,
                    &order_select,
                );
                let (primary, anchor) = {
                    let engine = eng_select.borrow();
                    (engine.selected_entity, engine.selection_anchor())
                };
                {
                    let mut state = st_select.borrow_mut();
                    state.selected = selected_vec.into_iter().collect();
                    state.primary_selected = primary;
                    state.anchor_selected = anchor;
                }
                *tgt_select.borrow_mut() = primary
                    .map(InspectorTarget::Entity)
                    .unwrap_or(InspectorTarget::None);
                notify_selection_views(cx);
            }),
            on_toggle_collapse: Rc::new(move |uid, _, cx| {
                let mut st = st_collapse.borrow_mut();
                if !st.collapsed.remove(&uid) {
                    st.collapsed.insert(uid);
                }
                drop(st);
                notify_editor_views(EditorViewKind::Hierarchy, cx);
            }),
            on_toggle_visibility: Some(Rc::new(move |uid, _, cx| {
                let cur_active = meta_vis.get(&uid).map(|m| m.is_active).unwrap_or(true);
                eng_vis.borrow().set_entity_active(uid, !cur_active);
                notify_scene_views(cx);
            })),
            on_activate: Rc::new(move |uid, _, cx| {
                eng_focus.borrow_mut().select_entity(Some(uid));
                *tgt_activate.borrow_mut() = InspectorTarget::Entity(uid);
                let _ = eng_focus.borrow().focus_selected_entity();
                notify_selection_views(cx);
            }),
            on_context_menu: Rc::new(move |opt_uid, pos, window, cx| {
                let eng = eng_ctx.clone();
                let tgt = tgt_ctx.clone();
                let ov = ov_ctx.clone();
                let meta = meta_ctx.clone();
                let selected_set = st_ctx_sel.borrow().selected.clone();
                let sel_ids: Vec<u64> = order_context
                    .iter()
                    .copied()
                    .filter(|id| selected_set.contains(id))
                    .collect();

                let items = if let Some(uid) = opt_uid {
                    let info = meta.get(&uid).cloned();
                    let current_name = info
                        .as_ref()
                        .map(|m| m.name.clone())
                        .unwrap_or_else(|| "Entity".to_string());
                    let is_active = info.as_ref().map(|m| m.is_active).unwrap_or(true);
                    let is_folder = info.as_ref().map(|m| m.is_folder).unwrap_or(false);
                    let is_prefab = info.as_ref().map(|m| m.is_prefab).unwrap_or(false);
                    let has_mesh = info.as_ref().map(|m| m.has_mesh).unwrap_or(false);

                    let e_fld = eng.clone();
                    let t_fld = tgt.clone();
                    let e_dup = eng.clone();
                    let t_dup = tgt.clone();
                    let e_ren = eng.clone();
                    let o_ren = ov.clone();
                    let name_ren = current_name.clone();
                    let e_act = eng.clone();
                    let e_del = eng.clone();
                    let t_del = tgt.clone();
                    let e_grp = eng.clone();
                    let t_grp = tgt.clone();
                    let grp_ids = if sel_ids.contains(&uid) {
                        sel_ids.clone()
                    } else {
                        vec![uid]
                    };
                    let duplicate_ids = grp_ids.clone();
                    let delete_ids = grp_ids.clone();
                    let e_ungrp = eng.clone();
                    let t_ungrp = tgt.clone();
                    let e_ext = eng.clone();
                    let e_p_create = eng.clone();
                    let e_p_apply = eng.clone();
                    let e_p_rev = eng.clone();
                    let e_p_unp = eng.clone();

                    let mut list = vec![
                        MenuItem::submenu(
                            "Create Child",
                            build_create_submenu(eng.clone(), tgt.clone(), uid),
                        )
                        .with_icon(Icon::Plus, None),
                        MenuItem::action("Create Child Folder", move |_, cx| {
                            if let Some(id) = e_fld.borrow_mut().create_folder(uid, "Folder") {
                                *t_fld.borrow_mut() = InspectorTarget::Entity(id);
                            }
                            notify_scene_views(cx);
                        })
                        .with_icon(Icon::FolderPlus, None),
                        MenuItem::Separator,
                        MenuItem::action("Group in Folder", move |_, cx| {
                            if let Some(id) = e_grp.borrow_mut().group_in_folder(&grp_ids) {
                                *t_grp.borrow_mut() = InspectorTarget::Entity(id);
                            }
                            notify_scene_views(cx);
                        })
                        .with_icon(Icon::FolderPlus, Some(ACCENT_FOLDER)),
                    ];

                    if is_folder {
                        list.push(
                            MenuItem::action("Ungroup Folder", move |_, cx| {
                                if e_ungrp.borrow_mut().ungroup_folder(uid) {
                                    *t_ungrp.borrow_mut() = InspectorTarget::None;
                                }
                                notify_scene_views(cx);
                            })
                            .with_icon(Icon::FolderOpen, Some(ACCENT_FOLDER)),
                        );
                    }
                    if has_mesh {
                        list.push(
                            MenuItem::action("Extract Mesh Parts", move |_, cx| {
                                e_ext.borrow().extract_mesh_parts(uid);
                                notify_scene_views(cx);
                            })
                            .with_icon(Icon::Layers, Some(ACCENT_STATIC_MESH)),
                        );
                    }

                    let mut prefab_items = vec![
                        MenuItem::action("Create Prefab from Entity", move |_, cx| {
                            let dest = e_p_create
                                .borrow()
                                .project_asset_directory()
                                .unwrap_or_default();
                            let _ = e_p_create.borrow().create_prefab_from_entity(uid, &dest);
                            notify_scene_views(cx);
                        })
                        .with_icon(Icon::Package, Some(ACCENT_PREFAB)),
                    ];
                    if is_prefab {
                        prefab_items.push(
                            MenuItem::action("Apply Changes to Prefab", move |_, cx| {
                                e_p_apply.borrow().apply_prefab(uid);
                                notify_scene_views(cx);
                            })
                            .with_icon(Icon::Check, Some(ACCENT_PREFAB)),
                        );
                        prefab_items.push(
                            MenuItem::action("Revert to Prefab", move |_, cx| {
                                e_p_rev.borrow().revert_prefab(uid);
                                notify_scene_views(cx);
                            })
                            .with_icon(Icon::RefreshCw, None),
                        );
                        prefab_items.push(
                            MenuItem::action("Unpack Prefab", move |_, cx| {
                                e_p_unp.borrow().unpack_prefab(uid);
                                notify_scene_views(cx);
                            })
                            .with_icon(Icon::Trash2, None),
                        );
                    }
                    list.push(
                        MenuItem::submenu("Prefab", prefab_items)
                            .with_icon(Icon::Package, Some(ACCENT_PREFAB)),
                    );
                    list.push(MenuItem::Separator);
                    list.push(
                        MenuItem::action("Duplicate", move |_, cx| {
                            let new_id = e_dup
                                .borrow_mut()
                                .duplicate_entities(&duplicate_ids)
                                .last()
                                .copied();
                            if let Some(id) = new_id {
                                *t_dup.borrow_mut() = InspectorTarget::Entity(id);
                            }
                            notify_scene_views(cx);
                        })
                        .with_icon(Icon::Copy, None)
                        .with_shortcut("Ctrl+D"),
                    );
                    list.push(
                        MenuItem::action("Rename...", move |_, cx| {
                            HierarchyPanel::open_rename_modal(
                                e_ren.clone(),
                                o_ren.clone(),
                                uid,
                                name_ren.clone(),
                                cx,
                            );
                        })
                        .with_icon(Icon::Pencil, None)
                        .with_shortcut("F2"),
                    );
                    list.push(MenuItem::toggle("Active", is_active, move |_, cx| {
                        e_act.borrow().set_entity_active(uid, !is_active);
                        notify_scene_views(cx);
                    }));
                    list.push(MenuItem::Separator);
                    list.push(
                        MenuItem::action("Delete", move |_, cx| {
                            if e_del.borrow_mut().delete_entities(&delete_ids) {
                                *t_del.borrow_mut() = InspectorTarget::None;
                            }
                            notify_scene_views(cx);
                        })
                        .with_icon(Icon::Trash2, None)
                        .with_shortcut("Del")
                        .destructive(),
                    );
                    list
                } else {
                    let e_fld = eng.clone();
                    let t_fld = tgt.clone();
                    let mut list = build_create_submenu(eng.clone(), tgt.clone(), 0);
                    list.push(MenuItem::Separator);
                    list.push(
                        MenuItem::action("Create Root Folder", move |_, cx| {
                            if let Some(id) = e_fld.borrow_mut().create_folder(0, "Folder") {
                                *t_fld.borrow_mut() = InspectorTarget::Entity(id);
                            }
                            notify_scene_views(cx);
                        })
                        .with_icon(Icon::FolderPlus, None),
                    );
                    list
                };

                let _ = window;
                ov.borrow_mut().open_context_menu(pos, items);
                notify_overlay_views(cx);
            }),
            drop_inside_label: "Reparent",
            drop_root_label: "Drop here to move to Scene Root",
            on_drop: Some(Rc::new(move |dragged_ids, target_uid, drop_pos, _, cx| {
                let drop_code = match drop_pos {
                    crate::ui::tree_view::DropPosition::Above => 0,
                    crate::ui::tree_view::DropPosition::Inside => 1,
                    crate::ui::tree_view::DropPosition::Below => 2,
                };
                let eng = eng_drop.borrow();
                eng.reorder_batch_relative_to(&dragged_ids, target_uid, drop_code);
                notify_scene_views(cx);
            })),
            on_drop_root: Some(Rc::new(move |dragged_ids, _, cx| {
                eng_root.borrow().move_entities_to_root(&dragged_ids);
                notify_scene_views(cx);
            })),
            on_rename_commit: None,
            on_rename_cancel: None,
        };

        let empty_msg = if filter_query.is_empty() {
            "No entities in scene."
        } else {
            "No matching entities."
        };
        let tree_el = render_tree_view(
            "hierarchy-tree",
            flat,
            &self.tree_state,
            empty_msg,
            callbacks,
            window,
            cx,
        );

        let st_key = self.tree_state.clone();
        let order_key = selection_order.clone();
        let eng_dup_key = self.engine.clone();
        let tgt_dup_key = self.inspector_target.clone();

        div()
            .id("hierarchy-panel")
            .size_full()
            .flex()
            .flex_col()
            .bg(c(PANEL_BG))
            .font_family(FONT_UI)
            .on_key_down(move |ev: &KeyDownEvent, _, cx| {
                if ev.keystroke.modifiers.control && ev.keystroke.key.eq_ignore_ascii_case("d") {
                    let selected = st_key.borrow().selected.clone();
                    let mut ids: Vec<u64> = order_key
                        .iter()
                        .copied()
                        .filter(|id| selected.contains(id))
                        .collect();
                    if ids.is_empty() {
                        ids = eng_dup_key.borrow().selected_entities();
                    }
                    if !ids.is_empty() {
                        cx.stop_propagation();
                        let new_id = eng_dup_key
                            .borrow_mut()
                            .duplicate_entities(&ids)
                            .last()
                            .copied();
                        if let Some(id) = new_id {
                            *tgt_dup_key.borrow_mut() = InspectorTarget::Entity(id);
                        }
                        notify_scene_views(cx);
                    }
                } else if ev.keystroke.key == "f2" {
                    let sel = {
                        let state = st_key.borrow();
                        state
                            .primary_selected
                            .or_else(|| state.selected.iter().next().copied())
                    };
                    if let Some(uid) = sel {
                        cx.stop_propagation();
                        let name = meta_key
                            .get(&uid)
                            .map(|m| m.name.clone())
                            .unwrap_or_else(|| "Entity".to_string());
                        HierarchyPanel::open_rename_modal(
                            eng_ctx_key.clone(),
                            ov_key.clone(),
                            uid,
                            name,
                            cx,
                        );
                    }
                } else if ev.keystroke.key == "delete" {
                    let selected = st_key.borrow().selected.clone();
                    let sel: Vec<u64> = order_key
                        .iter()
                        .copied()
                        .filter(|id| selected.contains(id))
                        .collect();
                    if !sel.is_empty() {
                        cx.stop_propagation();
                        if eng_ctx_key.borrow_mut().delete_entities(&sel) {
                            *tgt_key.borrow_mut() = InspectorTarget::None;
                        }
                        notify_scene_views(cx);
                    }
                }
            })
            // Header
            .child(
                crate::ui::panel_layout::panel_header()
                    .child(
                        div()
                            .flex()
                            .items_center()
                            .gap_1p5()
                            .child(lucide_icon(Icon::Layers, 13.0, ACCENT_CAMERA))
                            .child(
                                div()
                                    .text_size(font_sm())
                                    .font_weight(gpui::FontWeight::SEMIBOLD)
                                    .text_color(c(TEXT))
                                    .child("Hierarchy"),
                            )
                            .child(
                                div()
                                    .text_size(font_xs())
                                    .text_color(c(TEXT_MUTED))
                                    .child(format!("({total_entities})")),
                            ),
                    )
                    .child(
                        div()
                            .flex()
                            .items_center()
                            .gap_1()
                            .child(
                                icon_button("hier-add-folder", Icon::FolderPlus, false, 20.0)
                                    .on_click(cx.listener(|this, _, _, cx| {
                                        let parent =
                                            this.engine.borrow().selected_entity.unwrap_or(0);
                                        if let Some(id) =
                                            this.engine.borrow_mut().create_folder(parent, "Folder")
                                        {
                                            *this.inspector_target.borrow_mut() =
                                                InspectorTarget::Entity(id);
                                        }
                                        cx.notify();
                                    }))
                                    .with_tooltip("hier-add-folder", "Create Folder in Hierarchy"),
                            )
                            .child(
                                ui_button(
                                    "hier-add-entity",
                                    "Create",
                                    ButtonVariant::Secondary,
                                    ButtonSize::Xs,
                                    Some(Icon::Plus),
                                )
                                .relative()
                                .child(track_trigger_bounds(
                                    "hier-create",
                                    self.trigger_bounds.clone(),
                                ))
                                .on_click(cx.listener(|this, ev: &gpui::ClickEvent, _, cx| {
                                    let parent = this.engine.borrow().selected_entity.unwrap_or(0);
                                    let items = build_create_submenu(
                                        this.engine.clone(),
                                        this.inspector_target.clone(),
                                        parent,
                                    );
                                    let bounds = get_trigger_bounds(
                                        &this.trigger_bounds,
                                        "hier-create",
                                        ev.position(),
                                    );
                                    this.overlay.borrow_mut().open_anchored_menu(
                                        bounds,
                                        PopoverPlacement::BottomEnd,
                                        items,
                                    );
                                    cx.notify();
                                }))
                                .with_tooltip("hier-add-entity", "Create New Entity"),
                            ),
                    ),
            )
            // Search filter row
            .child(
                div()
                    .px_2()
                    .py_1()
                    .border_b_1()
                    .border_color(c(BORDER_SUBTLE))
                    .bg(c(PANEL_BG))
                    .child(search_ent),
            )
            // Virtualized tree body
            .child(div().flex_1().min_h_0().child(tree_el))
            .into_any_element()
    }
}

fn entity_icon_and_tint(node: &HierarchyNodeJson) -> (Icon, u32) {
    let mut comp_types: Vec<&str> = Vec::new();
    for c_val in &node.components {
        if let Some(t) = c_val.get("type").and_then(|v| v.as_str()) {
            comp_types.push(t);
        }
    }
    let has = |name: &str| comp_types.iter().any(|&t| t == name);

    if has("Camera") {
        (Icon::Camera, ACCENT_CAMERA)
    } else if has("DirectionalLight")
        || has("PointLight")
        || has("SpotLight")
        || has("PointLight2D")
    {
        (Icon::Sun, STATUS_WARNING)
    } else if has("WorldEnvironment") {
        (Icon::Globe, ACCENT_ENVIRONMENT)
    } else if has("AudioSource") {
        (Icon::Volume2, ACCENT_AUDIO)
    } else if has("StaticMesh") || has("SkeletalMesh") {
        (Icon::Box, ACCENT_STATIC_MESH)
    } else if has("Sprite2D") || has("Circle2D") {
        (Icon::Image, ACCENT_PREFAB)
    } else if has("LuaScript") || has("Script") || has("CSharpScript") {
        (Icon::Code, ACCENT_SCRIPT_LUA)
    } else if has("Rigidbody") || has("Rigidbody2D") || has("CharacterController") {
        (Icon::Shield, ACCENT_PHYSICS)
    } else if !node.children.is_empty() && comp_types.len() <= 1 {
        (Icon::Folder, ACCENT_FOLDER)
    } else {
        (Icon::Layers, TEXT_SECONDARY)
    }
}

/// Collects the ids of every ancestor of `target` (excluding itself). Returns false if not found.
fn collect_ancestors(nodes: &[HierarchyNodeJson], target: u64, path: &mut Vec<u64>) -> bool {
    for node in nodes {
        if node.raw_id == target {
            return true;
        }
        path.push(node.raw_id);
        if collect_ancestors(&node.children, target, path) {
            return true;
        }
        path.pop();
    }
    false
}

fn node_matches_filter(node: &HierarchyNodeJson, query: &str) -> bool {
    if query.is_empty() || node.name.to_ascii_lowercase().contains(query) {
        return true;
    }
    node.children.iter().any(|c| node_matches_filter(c, query))
}

fn flatten_tree(
    nodes: &[HierarchyNodeJson],
    parent_uuid: u64,
    depth: usize,
    collapsed: &std::collections::HashSet<u64>,
    filter_query: &str,
    out: &mut Vec<TreeRow>,
    meta: &mut HashMap<u64, EntityMeta>,
) {
    for node in nodes {
        let name = if node.name.is_empty() {
            format!("Entity {}", node.raw_id)
        } else {
            node.name.clone()
        };
        let has_comp = |name: &str| {
            node.components
                .iter()
                .any(|c| c.get("type").and_then(|v| v.as_str()) == Some(name))
        };
        let is_folder = !node.children.is_empty() && node.components.len() <= 1;
        let is_prefab = has_comp("Prefab");
        let has_mesh = has_comp("StaticMesh") || has_comp("SkeletalMesh");
        meta.insert(
            node.raw_id,
            EntityMeta {
                name: name.clone(),
                parent_uuid,
                is_active: node.is_active,
                is_folder,
                is_prefab,
                has_mesh,
                child_count: node.children.len(),
            },
        );
        if !filter_query.is_empty() && !node_matches_filter(node, filter_query) {
            continue;
        }
        let has_children = !node.children.is_empty();
        let is_collapsed = filter_query.is_empty() && collapsed.contains(&node.raw_id);
        let (icon, tint) = entity_icon_and_tint(node);
        let badge = if !node.is_active {
            Some("off".to_string())
        } else if is_folder {
            Some(format!("{}", node.children.len()))
        } else if is_prefab {
            Some("Prefab".to_string())
        } else {
            None
        };

        out.push(TreeRow {
            id: node.raw_id,
            label: name,
            icon,
            icon_color: if node.is_active { tint } else { TEXT_MUTED },
            badge,
            depth,
            has_children,
            is_collapsed,
            is_dimmed: !node.is_active,
            is_visible: Some(node.is_active),
            accent_label: None,
        });

        if has_children && !is_collapsed {
            flatten_tree(
                &node.children,
                node.raw_id,
                depth + 1,
                collapsed,
                filter_query,
                out,
                meta,
            );
        }
    }
}

impl Drop for HierarchyPanel {
    fn drop(&mut self) {
        if let Some(id) = self.entity_id {
            unregister_editor_view(EditorViewKind::Hierarchy, id);
        }
    }
}

impl gpui::Render for HierarchyPanel {
    fn render(&mut self, window: &mut Window, cx: &mut Context<Self>) -> impl IntoElement {
        let (selected_uuid, selected_uuids) = {
            let engine = self.engine.borrow();
            (engine.selected_entity, engine.selected_entities())
        };
        let hierarchy = self.hierarchy_cache.clone();
        let hierarchy_ref = hierarchy.borrow();
        self.render_panel(&hierarchy_ref, selected_uuid, &selected_uuids, window, cx)
    }
}
