#![allow(dead_code)]

//! Animator Controller state machine editor featuring:
//! - Skeleton slot & `+ Add State` in Inspector
//! - Drag-and-drop `.ixanim` / `.bsp` directly onto the node graph
//! - Asset Manager display names on every state node
//! - Atomic state rename (updating `defaultState`, `transitions`, and selection) & clean delete
//! - String-typed Parameter editing (`Float`/`Int`/`Bool`/`String`), Condition editor, & live test values
//! - Collapsible, resizable PiP 3D preview overlay with `.skmesh` drop & `Ctrl+Hover` state/transition testing

use std::cell::RefCell;
use std::collections::HashMap;
use std::rc::Rc;

use gpui::{
    AnyElement, App, ElementId, InteractiveElement, MouseButton, ParentElement, ScrollHandle,
    Styled, Window, div, prelude::*, px,
};
use serde_json::{Value, json};

use crate::engine::EngineBridge;
use crate::panels::asset_editors::AssetEditorPart;
use crate::panels::asset_editors::helpers::{
    ae_card, ae_float_step_row, ae_int_step_row, ae_kv_row, ae_pill_choice_row, ae_switch_row,
    apply_asset_patch, json_bool, json_f32, json_i64, json_str, json_u64, json_vec2,
};
use crate::panels::asset_editors::preview_3d::{AssetPreviewState, render_asset_preview_3d};
use crate::panels::inspector_components::TextInputMap;
use crate::ui::asset_slot::{drag_matches_types, ui_asset_slot};
use crate::ui::canvases::node_graph::{
    GraphCallbacks, GraphEdge, GraphNode, NodeGraphExtras, NodeGraphState, render_node_graph_ex,
};
use crate::ui::context_menu::MenuItem;
use crate::ui::controls::{ButtonSize, ButtonVariant, icon_button, ui_badge, ui_button};
use crate::ui::icons::{Icon, lucide_icon};
use crate::ui::overlay::{OverlayState, notify_asset_drag_targets, notify_overlay_views};
use crate::ui::scrollbar::{AxisMode, scroll_area};
use crate::ui::text_input::TextInput;
use crate::ui::theme::{
    ACCENT_ANIMATION, ACCENT_PREFAB, ACCENT_SKELETAL_MESH, BORDER, BORDER_SUBTLE, HEADER_BG,
    PANEL_BG, RADIUS_MD, RADIUS_SM, SURFACE, TEXT, TEXT_MUTED, TEXT_SECONDARY, c, c_alpha,
    font_xs, shadow_modal,
};

const ANY_STATE_NODE_ID: &str = "Any State";
const PIP_SIZES: [(f32, f32, &str); 3] = [(240.0, 200.0, "S"), (320.0, 260.0, "M"), (420.0, 340.0, "L")];

type LiveCommitCb = Rc<RefCell<Rc<dyn Fn(String, &mut App)>>>;

/// Transient graph, rename, and PiP preview state for an animator-controller editor.
pub struct AnimatorUiState {
    pub graph: Rc<RefCell<NodeGraphState>>,
    pub right_tab: usize,
    pub selected_state: Option<String>,
    pub selected_edge: Option<usize>,
    pub selected_param: usize,
    pub selected_layer: usize,
    pub text_inputs: TextInputMap,
    pub text_input_commits: Rc<RefCell<HashMap<String, LiveCommitCb>>>,
    pub focus_rename_state: bool,
    pub pip_collapsed: bool,
    pub pip_size_idx: usize,
}

impl Default for AnimatorUiState {
    fn default() -> Self {
        Self {
            graph: Rc::new(RefCell::new(NodeGraphState::default())),
            right_tab: 0,
            selected_state: None,
            selected_edge: None,
            selected_param: 0,
            selected_layer: 0,
            text_inputs: Rc::new(RefCell::new(HashMap::new())),
            text_input_commits: Rc::new(RefCell::new(HashMap::new())),
            focus_rename_state: false,
            pip_collapsed: false,
            pip_size_idx: 1,
        }
    }
}

fn unique_state_name(existing: &[Value], base: &str) -> String {
    let cleaned = base.trim();
    let stem = if cleaned.is_empty() { "State" } else { cleaned };
    let taken = |cand: &str| {
        existing.iter().any(|s| json_str(s, "name", "") == cand)
            || cand.eq_ignore_ascii_case(ANY_STATE_NODE_ID)
    };
    if !taken(stem) {
        return stem.to_string();
    }
    let mut i = 1;
    loop {
        let cand = format!("{stem}_{i}");
        if !taken(&cand) {
            return cand;
        }
        i += 1;
    }
}

fn unique_param_name(existing: &[Value], base: &str) -> String {
    let stem = base.trim();
    let base_s = if stem.is_empty() { "Param" } else { stem };
    let taken = |cand: &str| existing.iter().any(|p| json_str(p, "name", "") == cand);
    if !taken(base_s) {
        return base_s.to_string();
    }
    let mut i = 1;
    loop {
        let cand = format!("{base_s}_{i}");
        if !taken(&cand) {
            return cand;
        }
        i += 1;
    }
}

fn param_type_str(p: &Value) -> &'static str {
    match p.get("type") {
        Some(Value::String(s)) => match s.to_ascii_lowercase().as_str() {
            "int" => "Int",
            "bool" => "Bool",
            "string" => "String",
            "trigger" => "Trigger",
            _ => "Float",
        },
        Some(Value::Number(n)) => match n.as_i64().unwrap_or(0) {
            1 => "Bool",
            2 => "Int",
            3 => "String",
            4 => "Trigger",
            _ => "Float",
        },
        _ => "Float",
    }
}

fn param_type_to_idx(t: &str) -> i64 {
    match t {
        "Int" => 1,
        "Bool" => 2,
        "String" => 3,
        "Trigger" => 4,
        _ => 0,
    }
}

fn idx_to_param_type(i: i64) -> &'static str {
    match i {
        1 => "Int",
        2 => "Bool",
        3 => "String",
        4 => "Trigger",
        _ => "Float",
    }
}

fn get_or_sync_text_input(
    inputs: &TextInputMap,
    commits: &Rc<RefCell<HashMap<String, LiveCommitCb>>>,
    key: String,
    value: &str,
    placeholder: &str,
    window: &mut Window,
    cx: &mut App,
    on_commit: impl Fn(String, &mut App) + 'static,
) -> gpui::Entity<TextInput> {
    let new_cb: Rc<dyn Fn(String, &mut App)> = Rc::new(on_commit);
    let cb_slot = {
        let mut cmap = commits.borrow_mut();
        if let Some(slot) = cmap.get(&key) {
            *slot.borrow_mut() = new_cb;
            slot.clone()
        } else {
            let slot = Rc::new(RefCell::new(new_cb));
            cmap.insert(key.clone(), slot.clone());
            slot
        }
    };
    let mut map = inputs.borrow_mut();
    if let Some((last_val, ent)) = map.get_mut(&key) {
        if last_val != value && !ent.read(cx).focus_handle.is_focused(window) {
            *last_val = value.to_string();
            let v_owned = value.to_string();
            ent.update(cx, |inp, _| inp.set_value(v_owned));
        }
        return ent.clone();
    }
    let v_init = value.to_string();
    let ph = placeholder.to_string();
    let ent = cx.new(|cx| {
        TextInput::new(ph, cx)
            .with_value(v_init.clone())
            .with_compact(true)
            .on_submit(move |txt, _, cx| {
                let cb = cb_slot.borrow().clone();
                cb(txt.to_string(), cx);
            })
    });
    map.insert(key, (v_init, ent.clone()));
    ent
}

fn atomic_rename_state(
    eng: &Rc<RefCell<EngineBridge>>,
    handle: u64,
    states: &[Value],
    transitions: &[Value],
    default_state: &str,
    old_name: &str,
    raw_new_name: &str,
    ui_state: &Rc<RefCell<AnimatorUiState>>,
    cx: &mut App,
) {
    let trimmed = raw_new_name.trim();
    if trimmed.is_empty()
        || trimmed == old_name
        || trimmed.eq_ignore_ascii_case(ANY_STATE_NODE_ID)
    {
        return;
    }
    if states.iter().any(|s| json_str(s, "name", "") == trimmed) {
        return;
    }
    let mut next_states = states.to_vec();
    for s in &mut next_states {
        if json_str(s, "name", "") == old_name {
            if let Some(obj) = s.as_object_mut() {
                obj.insert("name".to_string(), json!(trimmed));
            }
        }
    }
    let mut next_trs = transitions.to_vec();
    for tr in &mut next_trs {
        if let Some(obj) = tr.as_object_mut() {
            if obj.get("fromState").and_then(|v| v.as_str()) == Some(old_name) {
                obj.insert("fromState".to_string(), json!(trimmed));
            }
            if obj.get("toState").and_then(|v| v.as_str()) == Some(old_name) {
                obj.insert("toState".to_string(), json!(trimmed));
            }
        }
    }
    let mut patch = json!({
        "states": next_states,
        "transitions": next_trs,
    });
    if default_state == old_name {
        patch
            .as_object_mut()
            .unwrap()
            .insert("defaultState".to_string(), json!(trimmed));
    }
    {
        let mut st = ui_state.borrow_mut();
        st.selected_state = Some(trimmed.to_string());
        let mut g = st.graph.borrow_mut();
        if g.selected_nodes.remove(old_name) {
            g.selected_nodes.insert(trimmed.to_string());
        }
    }
    apply_asset_patch(eng, handle, patch, cx);
}

fn atomic_rename_param(
    eng: &Rc<RefCell<EngineBridge>>,
    handle: u64,
    params: &[Value],
    transitions: &[Value],
    idx: usize,
    old_name: &str,
    raw_new_name: &str,
    cx: &mut App,
) {
    let trimmed = raw_new_name.trim();
    if trimmed.is_empty() || trimmed == old_name || idx >= params.len() {
        return;
    }
    if params
        .iter()
        .enumerate()
        .any(|(i, p)| i != idx && json_str(p, "name", "") == trimmed)
    {
        return;
    }
    let mut next_params = params.to_vec();
    if let Some(obj) = next_params[idx].as_object_mut() {
        obj.insert("name".to_string(), json!(trimmed));
    }
    let mut next_trs = transitions.to_vec();
    for tr in &mut next_trs {
        if let Some(conds) = tr.get_mut("conditions").and_then(|c| c.as_array_mut()) {
            for c in conds {
                if let Some(cobj) = c.as_object_mut() {
                    if cobj.get("paramName").and_then(|v| v.as_str()) == Some(old_name) {
                        cobj.insert("paramName".to_string(), json!(trimmed));
                    }
                }
            }
        }
    }
    apply_asset_patch(
        eng,
        handle,
        json!({ "params": next_params, "transitions": next_trs }),
        cx,
    );
}

fn atomic_delete_state(
    eng: &Rc<RefCell<EngineBridge>>,
    handle: u64,
    states: &[Value],
    transitions: &[Value],
    default_state: &str,
    target_name: &str,
    ui_state: &Rc<RefCell<AnimatorUiState>>,
    cx: &mut App,
) {
    let next_states: Vec<Value> = states
        .iter()
        .filter(|s| json_str(s, "name", "") != target_name)
        .cloned()
        .collect();
    let next_trs: Vec<Value> = transitions
        .iter()
        .filter(|tr| {
            json_str(tr, "fromState", "") != target_name
                && json_str(tr, "toState", "") != target_name
        })
        .cloned()
        .collect();
    let mut patch = json!({
        "states": next_states,
        "transitions": next_trs,
    });
    if default_state == target_name {
        let fallback_def = next_states
            .first()
            .map(|s| json_str(s, "name", ""))
            .unwrap_or_default();
        patch
            .as_object_mut()
            .unwrap()
            .insert("defaultState".to_string(), json!(fallback_def));
    }
    {
        let mut st = ui_state.borrow_mut();
        if st.selected_state.as_deref() == Some(target_name) {
            st.selected_state = None;
        }
        st.selected_edge = None;
        st.graph.borrow_mut().selected_nodes.remove(target_name);
    }
    apply_asset_patch(eng, handle, patch, cx);
}

/// Renders the animator-controller graph (with collapsible PiP 3D preview) and its Inspector.
#[allow(clippy::too_many_arguments)]
pub fn render_animator_controller_editor(
    handle: u64,
    data: &Value,
    engine: &Rc<RefCell<EngineBridge>>,
    overlay: &Rc<RefCell<OverlayState>>,
    preview_state: &Rc<RefCell<AssetPreviewState>>,
    ui_state: &Rc<RefCell<AnimatorUiState>>,
    scroll_handle: &ScrollHandle,
    window: &mut Window,
    cx: &mut App,
    part: AssetEditorPart,
) -> AnyElement {
    let default_state = json_str(data, "defaultState", "");
    let skel_h = json_u64(data, "skeletonHandle", 0);
    let states: Vec<Value> = data
        .get("states")
        .and_then(|v| v.as_array())
        .cloned()
        .unwrap_or_default();
    let params: Vec<Value> = data
        .get("params")
        .and_then(|v| v.as_array())
        .cloned()
        .unwrap_or_default();
    let transitions: Vec<Value> = data
        .get("transitions")
        .and_then(|v| v.as_array())
        .cloned()
        .unwrap_or_default();
    let layers: Vec<Value> = data
        .get("layers")
        .and_then(|v| v.as_array())
        .cloned()
        .unwrap_or_default();

    let preview_mesh_h = json_u64(data, "previewSkeletalMeshHandle", 0);
    let preview_cur_state = json_str(data, "previewCurrentState", "");
    let preview_cur_norm = json_f32(data, "previewStateNormalized", 0.0);
    let preview_is_tr = json_bool(data, "previewIsTransitioning", false);
    let preview_tr_tgt = json_str(data, "previewTransitionTarget", "");
    let preview_ov_state = json_str(data, "previewOverrideState", "");
    let preview_ov_tr = json_i64(data, "previewOverrideTransitionIdx", -1);
    let anim_playing = json_bool(data, "animPlaying", true);
    let preview_params = data.get("previewParams").cloned().unwrap_or(Value::Null);

    let (right_tab, sel_state_name, sel_edge, sel_param, pip_collapsed, pip_size_idx, focus_rename) = {
        let mut st = ui_state.borrow_mut();
        let fr = std::mem::take(&mut st.focus_rename_state);
        (
            st.right_tab,
            st.selected_state.clone(),
            st.selected_edge,
            st.selected_param,
            st.pip_collapsed,
            st.pip_size_idx.min(PIP_SIZES.len() - 1),
            fr,
        )
    };

    // Resolve Asset Manager display names (Item 2d) for every state node!
    let mut graph_nodes: Vec<GraphNode> = Vec::with_capacity(states.len() + 1);
    let has_any_transitions = transitions.iter().any(|t| json_str(t, "fromState", "").is_empty());
    if has_any_transitions || !states.is_empty() {
        graph_nodes.push(GraphNode {
            id: ANY_STATE_NODE_ID.to_string(),
            subtitle: "Transition from any".to_string(),
            pos: [60.0, 220.0],
            is_entry: false,
            is_any_state: true,
            accent: 0x2dd4bf,
        });
    }
    for (i, s) in states.iter().enumerate() {
        let sid = json_str(s, "name", &format!("State_{i}"));
        let mtype = json_i64(s, "motionType", 0);
        let mh = json_u64(s, "motionHandle", 0);
        let pos = json_vec2(s, "editorPos", [270.0 + (i as f32) * 210.0, 90.0]);
        let disp_name = if mh == 0 {
            "Unassigned".to_string()
        } else {
            engine.borrow().asset_display_name(mh)
        };
        let subtitle = if mh == 0 {
            if mtype == 1 {
                "BlendSpace: None".to_string()
            } else {
                "Clip: None".to_string()
            }
        } else if mtype == 1 {
            format!("BS: {disp_name}")
        } else {
            disp_name
        };
        graph_nodes.push(GraphNode {
            is_entry: sid == default_state,
            is_any_state: false,
            accent: if sid == default_state {
                ACCENT_ANIMATION
            } else {
                ACCENT_SKELETAL_MESH
            },
            id: sid,
            subtitle,
            pos,
        });
    }

    let graph_edges: Vec<GraphEdge> = transitions
        .iter()
        .enumerate()
        .map(|(idx, tr)| {
            let from_raw = json_str(tr, "fromState", "");
            let from = if from_raw.is_empty() {
                ANY_STATE_NODE_ID.to_string()
            } else {
                from_raw
            };
            let dur = json_f32(tr, "duration", 0.2);
            let cond_cnt = tr
                .get("conditions")
                .and_then(|v| v.as_array())
                .map(|a| a.len())
                .unwrap_or(0);
            let label = if cond_cnt > 0 {
                format!("{dur:.2}s • {cond_cnt}")
            } else {
                format!("{dur:.2}s")
            };
            GraphEdge {
                index: idx,
                from,
                to: json_str(tr, "toState", ""),
                label,
            }
        })
        .collect();

    // Check if user is dragging a compatible animation / blendspace asset (Item 2c)
    let drag_path_opt = overlay
        .borrow()
        .drag_ghost
        .as_ref()
        .and_then(|g| g.asset_path.clone());
    let drag_accepts_motion = drag_path_opt
        .as_deref()
        .and_then(|p| drag_matches_types(p, &["SkeletalAnimation", "BlendSpace"], engine))
        .is_some();
    let drag_accepts_skmesh = drag_path_opt
        .as_deref()
        .and_then(|p| drag_matches_types(p, &["SkeletalMesh"], engine))
        .is_some();

    // Ensure graph focus handle exists for Delete key support.
    {
        let graph_rc = ui_state.borrow().graph.clone();
        let mut g = graph_rc.borrow_mut();
        if g.focus_handle.is_none() {
            g.focus_handle = Some(cx.focus_handle());
        }
    }

    // Build collapsible PiP 3D preview overlay (Item 2f)
    let (pip_w, pip_h, pip_sz_lbl) = PIP_SIZES[pip_size_idx];
    let st_pip_col = ui_state.clone();
    let st_pip_sz = ui_state.clone();
    let eng_pip_play = engine.clone();
    let eng_pip_rst = engine.clone();
    let eng_pip_drop = engine.clone();
    let ov_pip_drop = overlay.clone();

    let preview_status_text = if !preview_ov_state.is_empty() {
        format!("Preview: {preview_ov_state}")
    } else if preview_ov_tr >= 0 {
        format!("Blend Tr #{preview_ov_tr}")
    } else if preview_is_tr && !preview_tr_tgt.is_empty() {
        format!("{preview_cur_state} -> {preview_tr_tgt}")
    } else if !preview_cur_state.is_empty() {
        preview_cur_state.clone()
    } else {
        "No State".to_string()
    };

    let pip_overlay: AnyElement = if pip_collapsed {
        div()
            .id("ac3d-pip-collapsed")
            .occlude()
            .absolute()
            .right_3()
            .bottom_3()
            .h(px(28.0))
            .px_2p5()
            .rounded(px(99.0))
            .bg(c_alpha(PANEL_BG, 0xEE))
            .border_1()
            .border_color(c(if drag_accepts_skmesh {
                ACCENT_SKELETAL_MESH
            } else {
                BORDER
            }))
            .shadow(shadow_modal())
            .flex()
            .items_center()
            .gap_1p5()
            .cursor_pointer()
            .on_mouse_down(MouseButton::Left, |_, _, cx| cx.stop_propagation())
            .on_mouse_down(MouseButton::Right, |_, _, cx| cx.stop_propagation())
            .on_mouse_down(MouseButton::Middle, |_, _, cx| cx.stop_propagation())
            .on_mouse_move(|_, _, cx| cx.stop_propagation())
            .on_scroll(|_, _, cx| cx.stop_propagation())
            .on_mouse_up(MouseButton::Right, |_, _, cx| cx.stop_propagation())
            .on_mouse_up(MouseButton::Middle, |_, _, cx| cx.stop_propagation())
            .on_mouse_up(MouseButton::Left, move |_, _, cx| {
                cx.stop_propagation();
                let path = ov_pip_drop
                    .borrow()
                    .drag_ghost
                    .as_ref()
                    .and_then(|g| g.asset_path.clone());
                if let Some(p) = path {
                    if let Some(new_h) = drag_matches_types(&p, &["SkeletalMesh"], &eng_pip_drop) {
                        ov_pip_drop.borrow_mut().drag_ghost = None;
                        apply_asset_patch(
                            &eng_pip_drop,
                            handle,
                            json!({ "previewSkeletalMeshHandle": new_h }),
                            cx,
                        );
                        notify_asset_drag_targets(cx);
                    }
                }
            })
            .on_click(move |_, _, cx| {
                st_pip_col.borrow_mut().pip_collapsed = false;
                cx.refresh_windows();
            })
            .child(lucide_icon(Icon::Box, 12.0, TEXT_SECONDARY))
            .child(
                div()
                    .text_size(font_xs())
                    .text_color(c(TEXT))
                    .child("3D Preview"),
            )
            .child(ui_badge(preview_status_text, None))
            .into_any_element()
    } else {
        let preview_canvas = render_asset_preview_3d(
            "ac3d-pip-3d",
            handle,
            engine,
            preview_state,
            window,
        );
        let st_pip_hov = ui_state.clone();
        let eng_pip_hov = engine.clone();
        div()
            .id("ac3d-pip-card")
            .occlude()
            .absolute()
            .right_3()
            .bottom_3()
            .w(px(pip_w))
            .h(px(pip_h))
            .rounded(px(RADIUS_MD))
            .bg(c_alpha(PANEL_BG, 0xF2))
            .when(drag_accepts_skmesh, |d| {
                d.border_2().border_dashed().border_color(c(ACCENT_SKELETAL_MESH))
            })
            .when(!drag_accepts_skmesh, |d| {
                d.border_1().border_color(c(BORDER))
            })
            .shadow(shadow_modal())
            .overflow_hidden()
            .flex()
            .flex_col()
            .on_hover(move |hovered, _, cx| {
                if *hovered {
                    let g_rc = st_pip_hov.borrow().graph.clone();
                    let changed = {
                        let mut g = g_rc.borrow_mut();
                        let had = g.hovered_node.is_some() || g.hovered_edge.is_some();
                        g.hovered_node = None;
                        g.hovered_edge = None;
                        had
                    };
                    if changed {
                        eng_pip_hov.borrow().asset_editor_action(
                            handle,
                            "set_preview_override",
                            &json!({ "state": "", "transitionIndex": -1 }),
                        );
                        cx.refresh_windows();
                    }
                }
            })
            .on_mouse_down(MouseButton::Left, |_, _, cx| cx.stop_propagation())
            .on_mouse_down(MouseButton::Right, |_, _, cx| cx.stop_propagation())
            .on_mouse_down(MouseButton::Middle, |_, _, cx| cx.stop_propagation())
            .on_mouse_move(|_, _, cx| cx.stop_propagation())
            .on_scroll(|_, _, cx| cx.stop_propagation())
            .on_mouse_up(MouseButton::Right, |_, _, cx| cx.stop_propagation())
            .on_mouse_up(MouseButton::Middle, |_, _, cx| cx.stop_propagation())
            .on_mouse_up(MouseButton::Left, move |_, _, cx| {
                cx.stop_propagation();
                let path = ov_pip_drop
                    .borrow()
                    .drag_ghost
                    .as_ref()
                    .and_then(|g| g.asset_path.clone());
                if let Some(p) = path {
                    if let Some(new_h) = drag_matches_types(&p, &["SkeletalMesh"], &eng_pip_drop) {
                        ov_pip_drop.borrow_mut().drag_ghost = None;
                        apply_asset_patch(
                            &eng_pip_drop,
                            handle,
                            json!({ "previewSkeletalMeshHandle": new_h }),
                            cx,
                        );
                        notify_asset_drag_targets(cx);
                    }
                }
            })
            // PiP header bar
            .child(
                div()
                    .h(px(26.0))
                    .px_2()
                    .bg(c(HEADER_BG))
                    .border_b_1()
                    .border_color(c(BORDER_SUBTLE))
                    .flex()
                    .items_center()
                    .justify_between()
                    .gap_1()
                    .child(
                        div()
                            .flex()
                            .items_center()
                            .gap_1()
                            .min_w_0()
                            .child(lucide_icon(Icon::Box, 11.0, ACCENT_SKELETAL_MESH))
                            .child(
                                div()
                                    .text_size(px(10.0))
                                    .font_weight(gpui::FontWeight::SEMIBOLD)
                                    .text_color(c(TEXT))
                                    .truncate()
                                    .child(preview_status_text),
                            ),
                    )
                    .child(
                        div()
                            .flex()
                            .items_center()
                            .gap_0p5()
                            .child(
                                icon_button(
                                    "ac3d-pip-play",
                                    if anim_playing { Icon::Pause } else { Icon::Play },
                                    anim_playing,
                                    18.0,
                                )
                                .on_click(move |_, _, cx| {
                                    apply_asset_patch(
                                        &eng_pip_play,
                                        handle,
                                        json!({ "animPlaying": !anim_playing }),
                                        cx,
                                    );
                                }),
                            )
                            .child(
                                icon_button("ac3d-pip-rst", Icon::RefreshCw, false, 18.0).on_click(
                                    move |_, _, cx| {
                                        eng_pip_rst.borrow().asset_editor_action(
                                            handle,
                                            "reset_preview_runtime",
                                            &json!({}),
                                        );
                                        cx.refresh_windows();
                                    },
                                ),
                            )
                            .child(
                                ui_button(
                                    "ac3d-pip-sz",
                                    pip_sz_lbl,
                                    ButtonVariant::Ghost,
                                    ButtonSize::Xs,
                                    None,
                                )
                                .on_click(move |_, _, cx| {
                                    let mut st = st_pip_sz.borrow_mut();
                                    st.pip_size_idx = (st.pip_size_idx + 1) % PIP_SIZES.len();
                                    cx.refresh_windows();
                                }),
                            )
                            .child(
                                icon_button("ac3d-pip-min", Icon::Minus, false, 18.0).on_click(
                                    move |_, _, cx| {
                                        st_pip_col.borrow_mut().pip_collapsed = true;
                                        cx.refresh_windows();
                                    },
                                ),
                            ),
                    ),
            )
            // Preview body
            .child(
                div()
                    .flex_1()
                    .min_h_0()
                    .relative()
                    .child(preview_canvas)
                    .when(preview_mesh_h == 0 || drag_accepts_skmesh, |d| {
                        d.child(
                            div()
                                .absolute()
                                .bottom_1p5()
                                .left_1p5()
                                .right_1p5()
                                .px_2()
                                .py_1()
                                .rounded(px(RADIUS_SM))
                                .bg(c_alpha(PANEL_BG, 0xCC))
                                .border_1()
                                .border_color(c(if drag_accepts_skmesh {
                                    ACCENT_SKELETAL_MESH
                                } else {
                                    BORDER_SUBTLE
                                }))
                                .text_size(px(9.5))
                                .text_color(c(TEXT_SECONDARY))
                                .child(if drag_accepts_skmesh {
                                    "Drop Skeletal Mesh (.skmesh) to Preview"
                                } else {
                                    "Drop a .skmesh here to preview states"
                                }),
                        )
                    }),
            )
            .into_any_element()
    };

    // Callbacks for node graph
    let st_sel_n = ui_state.clone();
    let st_sel_e = ui_state.clone();
    let eng_mv = engine.clone();
    let states_mv = states.clone();
    let eng_conn = engine.clone();
    let tr_conn = transitions.clone();
    let st_dbl = ui_state.clone();
    let eng_del_g = engine.clone();
    let states_del_g = states.clone();
    let tr_del_g = transitions.clone();
    let def_del_g = default_state.clone();
    let st_del_g = ui_state.clone();
    let ov_ctx_n = overlay.clone();
    let eng_ctx_n = engine.clone();
    let states_ctx_n = states.clone();
    let tr_ctx_n = transitions.clone();
    let def_ctx_n = default_state.clone();
    let st_ctx_n = ui_state.clone();
    let ov_ctx_e = overlay.clone();
    let eng_ctx_e = engine.clone();
    let tr_ctx_e = transitions.clone();
    let st_ctx_e = ui_state.clone();
    let eng_hov_p = engine.clone();
    let eng_drop_g = engine.clone();
    let ov_drop_g = overlay.clone();
    let states_drop_g = states.clone();
    let def_drop_g = default_state.clone();
    let st_drop_g = ui_state.clone();

    let active_node_highlight = if !preview_ov_state.is_empty() {
        Some((preview_ov_state.clone(), preview_cur_norm))
    } else if !preview_cur_state.is_empty() {
        Some((preview_cur_state.clone(), preview_cur_norm))
    } else {
        None
    };

    let active_edge_highlight = if preview_is_tr && !preview_cur_state.is_empty() && !preview_tr_tgt.is_empty() {
        transitions.iter().position(|tr| {
            let f = json_str(tr, "fromState", "");
            (f.is_empty() || f == preview_cur_state) && json_str(tr, "toState", "") == preview_tr_tgt
        })
    } else {
        None
    };

    let graph_el = render_node_graph_ex(
        "ac3d-graph",
        graph_nodes,
        graph_edges,
        &ui_state.borrow().graph,
        GraphCallbacks {
            on_select_node: Rc::new(move |nid, cx| {
                let mut st = st_sel_n.borrow_mut();
                if nid != ANY_STATE_NODE_ID {
                    st.selected_state = Some(nid.to_string());
                } else {
                    st.selected_state = None;
                }
                st.selected_edge = None;
                cx.refresh_windows();
            }),
            on_select_edge: Rc::new(move |e_idx, cx| {
                let mut st = st_sel_e.borrow_mut();
                st.selected_edge = Some(e_idx);
                cx.refresh_windows();
            }),
            on_move_nodes: Rc::new(move |moves, cx| {
                let mut next = states_mv.clone();
                for (id, pos) in moves {
                    for s in &mut next {
                        if json_str(s, "name", "") == *id {
                            if let Some(obj) = s.as_object_mut() {
                                obj.insert("editorPos".to_string(), json!([pos[0], pos[1]]));
                            }
                        }
                    }
                }
                apply_asset_patch(&eng_mv, handle, json!({ "states": next }), cx);
            }),
            on_create_edge: Rc::new(move |from, to, cx| {
                if to == ANY_STATE_NODE_ID {
                    return;
                }
                let from_val = if from == ANY_STATE_NODE_ID { "" } else { from };
                let mut next = tr_conn.clone();
                next.push(json!({
                    "fromState": from_val,
                    "toState": to,
                    "hasExitTime": from_val != "",
                    "exitTime": 0.9,
                    "duration": 0.2,
                    "conditions": [],
                }));
                apply_asset_patch(&eng_conn, handle, json!({ "transitions": next }), cx);
            }),
        },
        NodeGraphExtras {
            active_node: active_node_highlight,
            active_edge: active_edge_highlight,
            preview_node: (!preview_ov_state.is_empty()).then_some(preview_ov_state.clone()),
            preview_edge: (preview_ov_tr >= 0).then_some(preview_ov_tr as usize),
            drag_accepts_asset: drag_accepts_motion,
            drop_hint: Some("Drop Animation (.ixanim) or BlendSpace (.bsp) to add state".into()),
            on_double_click_node: Some(Rc::new(move |nid, cx| {
                if nid != ANY_STATE_NODE_ID {
                    let mut st = st_dbl.borrow_mut();
                    st.selected_state = Some(nid.to_string());
                    st.selected_edge = None;
                    st.right_tab = 0;
                    st.focus_rename_state = true;
                    cx.refresh_windows();
                }
            })),
            on_delete: Some(Rc::new(move |sel_nodes, sel_edge_opt, cx| {
                if let Some(e_idx) = sel_edge_opt.filter(|&i| i < tr_del_g.len()) {
                    let mut next = tr_del_g.clone();
                    next.remove(e_idx);
                    st_del_g.borrow_mut().selected_edge = None;
                    apply_asset_patch(&eng_del_g, handle, json!({ "transitions": next }), cx);
                    return;
                }
                if let Some(target) = sel_nodes.iter().find(|n| n.as_str() != ANY_STATE_NODE_ID) {
                    atomic_delete_state(
                        &eng_del_g,
                        handle,
                        &states_del_g,
                        &tr_del_g,
                        &def_del_g,
                        target,
                        &st_del_g,
                        cx,
                    );
                }
            })),
            on_context_menu_node: Some(Rc::new(move |nid, pos, cx| {
                if nid == ANY_STATE_NODE_ID {
                    return;
                }
                let nid_def = nid.to_string();
                let nid_ren = nid.to_string();
                let nid_del = nid.to_string();
                let eng_d = eng_ctx_n.clone();
                let eng_x = eng_ctx_n.clone();
                let sts_x = states_ctx_n.clone();
                let trs_x = tr_ctx_n.clone();
                let def_x = def_ctx_n.clone();
                let st_r = st_ctx_n.clone();
                let st_d = st_ctx_n.clone();
                let items = vec![
                    MenuItem::action("Set as Entry State", move |_, cx| {
                        apply_asset_patch(&eng_d, handle, json!({ "defaultState": nid_def }), cx);
                    })
                    .with_icon(Icon::Play, None),
                    MenuItem::action("Rename State", move |_, cx| {
                        let mut st = st_r.borrow_mut();
                        st.selected_state = Some(nid_ren.clone());
                        st.selected_edge = None;
                        st.right_tab = 0;
                        st.focus_rename_state = true;
                        cx.refresh_windows();
                    })
                    .with_icon(Icon::Pencil, None),
                    MenuItem::Separator,
                    MenuItem::action("Delete State", move |_, cx| {
                        atomic_delete_state(&eng_x, handle, &sts_x, &trs_x, &def_x, &nid_del, &st_d, cx);
                    })
                    .with_icon(Icon::Trash2, None)
                    .destructive(),
                ];
                ov_ctx_n.borrow_mut().open_context_menu(pos, items);
                notify_overlay_views(cx);
            })),
            on_context_menu_edge: Some(Rc::new(move |e_idx, pos, cx| {
                let eng_d = eng_ctx_e.clone();
                let trs_d = tr_ctx_e.clone();
                let st_d = st_ctx_e.clone();
                let items = vec![MenuItem::action("Delete Transition", move |_, cx| {
                    if e_idx < trs_d.len() {
                        let mut next = trs_d.clone();
                        next.remove(e_idx);
                        st_d.borrow_mut().selected_edge = None;
                        apply_asset_patch(&eng_d, handle, json!({ "transitions": next }), cx);
                    }
                })
                .with_icon(Icon::Trash2, None)
                .destructive()];
                ov_ctx_e.borrow_mut().open_context_menu(pos, items);
                notify_overlay_views(cx);
            })),
            on_hover_preview: Some(Rc::new(move |hov_node, hov_edge, ctrl_held, cx| {
                let (state_ov, tr_ov) = if ctrl_held {
                    if let Some(nid) = hov_node.filter(|n| n != ANY_STATE_NODE_ID) {
                        (nid, -1i64)
                    } else if let Some(ei) = hov_edge {
                        (String::new(), ei as i64)
                    } else {
                        (String::new(), -1i64)
                    }
                } else {
                    (String::new(), -1i64)
                };
                eng_hov_p.borrow().asset_editor_action(
                    handle,
                    "set_preview_override",
                    &json!({ "state": state_ov, "transitionIndex": tr_ov }),
                );
                cx.refresh_windows();
            })),
            on_drop_assets: Some(Rc::new(move |world_pos, hovered_node, cx| {
                let paths: Vec<String> = {
                    let ov = ov_drop_g.borrow();
                    let Some(g) = ov.drag_ghost.as_ref() else {
                        return;
                    };
                    if !g.asset_paths.is_empty() {
                        g.asset_paths.clone()
                    } else {
                        g.asset_path.iter().cloned().collect()
                    }
                };
                if paths.is_empty() {
                    return;
                }
                let mut valid_items: Vec<(u64, i64, String)> = Vec::new();
                for p in &paths {
                    if let Some(h) = drag_matches_types(p, &["SkeletalAnimation"], &eng_drop_g) {
                        let stem = std::path::Path::new(p)
                            .file_stem()
                            .map(|s| s.to_string_lossy().into_owned())
                            .unwrap_or_else(|| "State".into());
                        valid_items.push((h, 0, stem));
                    } else if let Some(h) = drag_matches_types(p, &["BlendSpace"], &eng_drop_g) {
                        let stem = std::path::Path::new(p)
                            .file_stem()
                            .map(|s| s.to_string_lossy().into_owned())
                            .unwrap_or_else(|| "BlendSpace".into());
                        valid_items.push((h, 1, stem));
                    }
                }
                if valid_items.is_empty() {
                    return;
                }
                ov_drop_g.borrow_mut().drag_ghost = None;
                cx.stop_propagation();

                let mut next_states = states_drop_g.clone();
                // Single asset dropped onto an existing state node assigns its motion.
                if valid_items.len() == 1 {
                    if let Some(target_id) = hovered_node.filter(|n| n != ANY_STATE_NODE_ID) {
                        if let Some(obj) = next_states
                            .iter_mut()
                            .find(|s| json_str(s, "name", "") == target_id)
                            .and_then(|s| s.as_object_mut())
                        {
                            let (mh, mt, _) = valid_items[0];
                            obj.insert("motionType".to_string(), json!(mt));
                            obj.insert("motionHandle".to_string(), json!(mh));
                            apply_asset_patch(&eng_drop_g, handle, json!({ "states": next_states }), cx);
                            notify_asset_drag_targets(cx);
                            return;
                        }
                    }
                }

                // Otherwise create new state(s) at cursor world coordinates!
                let mut first_created: Option<String> = None;
                for (offset_i, (mh, mt, stem)) in valid_items.into_iter().enumerate() {
                    let sname = unique_state_name(&next_states, &stem);
                    if first_created.is_none() {
                        first_created = Some(sname.clone());
                    }
                    next_states.push(json!({
                        "name": sname,
                        "editorPos": [world_pos[0] + (offset_i as f32) * 190.0, world_pos[1]],
                        "motionType": mt,
                        "motionHandle": mh,
                    }));
                }
                let mut patch = json!({ "states": next_states });
                if def_drop_g.is_empty() {
                    if let Some(fc) = &first_created {
                        patch.as_object_mut().unwrap().insert("defaultState".to_string(), json!(fc));
                    }
                }
                if let Some(fc) = first_created {
                    let mut st = st_drop_g.borrow_mut();
                    st.selected_state = Some(fc.clone());
                    st.selected_edge = None;
                    st.graph.borrow_mut().selected_nodes.clear();
                    st.graph.borrow_mut().selected_nodes.insert(fc);
                }
                apply_asset_patch(&eng_drop_g, handle, patch, cx);
                notify_asset_drag_targets(cx);
            })),
            overlays: vec![pip_overlay],
        },
    );

    // Canvas part: clean full-bleed graph without Skeleton/Add-State header bar (Items 2a, 2b)
    let left_graph = div().flex_1().min_w_0().h_full().child(graph_el);

    // Inspector part (Skeleton slot + Add State moved here!)
    let eng_add_st = engine.clone();
    let states_add = states.clone();
    let def_add = default_state.clone();
    let st_add = ui_state.clone();
    let st_tabs = ui_state.clone();

    let right_body: AnyElement = match right_tab {
        0 => {
            let mut state_list = div().flex().flex_col().gap_1();
            for (idx, s) in states.iter().enumerate() {
                let sname = json_str(s, "name", "State");
                let is_def = sname == default_state;
                let active = sel_state_name.as_deref() == Some(sname.as_str());
                let is_playing_now = preview_cur_state == sname;
                let st_p = ui_state.clone();
                let eng_def = engine.clone();
                let sname_def = sname.clone();
                let sname_p = sname.clone();
                let eng_del = engine.clone();
                let s_del = states.clone();
                let tr_del = transitions.clone();
                let def_del = default_state.clone();
                let st_del = ui_state.clone();
                state_list = state_list.child(
                    div()
                        .id(ElementId::Name(format!("ac3d-st-{idx}").into()))
                        .h(px(26.0))
                        .px_2()
                        .rounded(px(RADIUS_SM))
                        .bg(c(if active { SURFACE } else { PANEL_BG }))
                        .border_1()
                        .border_color(c(if is_playing_now {
                            0x4ade80
                        } else if active {
                            ACCENT_PREFAB
                        } else {
                            BORDER_SUBTLE
                        }))
                        .flex()
                        .items_center()
                        .justify_between()
                        .cursor_pointer()
                        .on_click(move |_, _, cx| {
                            let mut st = st_p.borrow_mut();
                            st.selected_state = Some(sname_p.clone());
                            st.selected_edge = None;
                            st.graph.borrow_mut().selected_nodes.clear();
                            st.graph.borrow_mut().selected_nodes.insert(sname_p.clone());
                            cx.refresh_windows();
                        })
                        .child(
                            div()
                                .flex()
                                .items_center()
                                .gap_1()
                                .min_w_0()
                                .child(
                                    div()
                                        .w(px(6.0))
                                        .h(px(6.0))
                                        .rounded(px(99.0))
                                        .bg(c(if is_playing_now {
                                            0x4ade80
                                        } else if is_def {
                                            ACCENT_ANIMATION
                                        } else {
                                            ACCENT_SKELETAL_MESH
                                        })),
                                )
                                .child(
                                    div()
                                        .text_size(font_xs())
                                        .text_color(c(TEXT))
                                        .truncate()
                                        .child(sname.clone()),
                                )
                                .children(if is_def {
                                    Some(ui_badge("Entry", None))
                                } else {
                                    None
                                }),
                        )
                        .child(
                            div()
                                .flex()
                                .items_center()
                                .gap_1()
                                .child(
                                    ui_button(
                                        ElementId::Name(format!("ac3d-def-{idx}").into()),
                                        "Entry",
                                        ButtonVariant::Ghost,
                                        ButtonSize::Xs,
                                        None,
                                    )
                                    .on_click(move |_, _, cx| {
                                        apply_asset_patch(
                                            &eng_def,
                                            handle,
                                            json!({ "defaultState": sname_def }),
                                            cx,
                                        );
                                    }),
                                )
                                .child(
                                    div()
                                        .id(ElementId::Name(format!("ac3d-st-del-{idx}").into()))
                                        .cursor_pointer()
                                        .on_mouse_down(MouseButton::Left, |_, _, cx| {
                                            cx.stop_propagation()
                                        })
                                        .on_click(move |_, _, cx| {
                                            atomic_delete_state(
                                                &eng_del,
                                                handle,
                                                &s_del,
                                                &tr_del,
                                                &def_del,
                                                &sname,
                                                &st_del,
                                                cx,
                                            );
                                        })
                                        .child(lucide_icon(Icon::Trash2, 11.0, TEXT_MUTED)),
                                ),
                        ),
                );
            }

            let sel_inspector = if let Some(e_idx) = sel_edge.filter(|&i| i < transitions.len()) {
                let tr = &transitions[e_idx];
                let from_raw = json_str(tr, "fromState", "");
                let from_disp = if from_raw.is_empty() { ANY_STATE_NODE_ID } else { from_raw.as_str() };
                let to = json_str(tr, "toState", "");
                let has_exit = json_bool(tr, "hasExitTime", true);
                let exit_time = json_f32(tr, "exitTime", 0.9);
                let dur = json_f32(tr, "duration", 0.2);
                let conditions: Vec<Value> = tr
                    .get("conditions")
                    .and_then(|v| v.as_array())
                    .cloned()
                    .unwrap_or_default();

                let mut cond_list = div().flex().flex_col().gap_1();
                for (c_idx, cond) in conditions.iter().enumerate() {
                    let pname = json_str(cond, "paramName", "");
                    let op = json_str(cond, "op", "Greater");
                    let p_match = params.iter().find(|p| json_str(p, "name", "") == pname);
                    let pt = p_match.map(param_type_str).unwrap_or("Float");

                    let eng_cd = engine.clone();
                    let trs_cd = transitions.clone();
                    let conds_cd = conditions.clone();
                    let eng_cp = engine.clone();
                    let trs_cp = transitions.clone();
                    let conds_cp = conditions.clone();
                    let params_cp = params.clone();
                    let eng_co = engine.clone();
                    let trs_co = transitions.clone();
                    let conds_co = conditions.clone();
                    let eng_cv = engine.clone();
                    let trs_cv = transitions.clone();
                    let conds_cv = conditions.clone();

                    let ops = ["Equals", "NotEquals", "Greater", "Less", "GreaterEq", "LessEq"];
                    let cur_op_idx = ops.iter().position(|&o| o == op).unwrap_or(0);
                    let next_op = ops[(cur_op_idx + 1) % ops.len()];
                    let cur_p_idx = params_cp
                        .iter()
                        .position(|p| json_str(p, "name", "") == pname)
                        .unwrap_or(0);
                    let next_p_name = if params_cp.is_empty() {
                        String::new()
                    } else {
                        json_str(&params_cp[(cur_p_idx + 1) % params_cp.len()], "name", "")
                    };

                    let thresh_el: AnyElement = match pt {
                        "Bool" => {
                            let bv = json_bool(cond, "boolThreshold", true);
                            ui_button(
                                ElementId::Name(format!("ac3d-c-bv-{c_idx}").into()),
                                if bv { "true" } else { "false" },
                                ButtonVariant::Secondary,
                                ButtonSize::Xs,
                                None,
                            )
                            .on_click(move |_, _, cx| {
                                let mut n_conds = conds_cv.clone();
                                if let Some(o) = n_conds.get_mut(c_idx).and_then(|x| x.as_object_mut()) {
                                    o.insert("boolThreshold".to_string(), json!(!bv));
                                }
                                let mut n_trs = trs_cv.clone();
                                if let Some(o) = n_trs.get_mut(e_idx).and_then(|x| x.as_object_mut()) {
                                    o.insert("conditions".to_string(), json!(n_conds));
                                    apply_asset_patch(&eng_cv, handle, json!({ "transitions": n_trs }), cx);
                                }
                            })
                            .into_any_element()
                        }
                        "Int" => {
                            let iv = json_i64(cond, "intThreshold", 0);
                            ae_int_step_row(
                                "ac3d-c-iv",
                                "",
                                iv,
                                1,
                                -9999,
                                9999,
                                Rc::new(move |v, cx| {
                                    let mut n_conds = conds_cv.clone();
                                    if let Some(o) = n_conds.get_mut(c_idx).and_then(|x| x.as_object_mut()) {
                                        o.insert("intThreshold".to_string(), json!(v));
                                    }
                                    let mut n_trs = trs_cv.clone();
                                    if let Some(o) = n_trs.get_mut(e_idx).and_then(|x| x.as_object_mut()) {
                                        o.insert("conditions".to_string(), json!(n_conds));
                                        apply_asset_patch(&eng_cv, handle, json!({ "transitions": n_trs }), cx);
                                    }
                                }),
                            )
                            .into_any_element()
                        }
                        _ => {
                            let fv = json_f32(cond, "floatThreshold", 0.0);
                            ae_float_step_row(
                                "ac3d-c-fv",
                                "",
                                fv,
                                0.1,
                                -1000.0,
                                1000.0,
                                "",
                                Rc::new(move |v, cx| {
                                    let mut n_conds = conds_cv.clone();
                                    if let Some(o) = n_conds.get_mut(c_idx).and_then(|x| x.as_object_mut()) {
                                        o.insert("floatThreshold".to_string(), json!(v));
                                    }
                                    let mut n_trs = trs_cv.clone();
                                    if let Some(o) = n_trs.get_mut(e_idx).and_then(|x| x.as_object_mut()) {
                                        o.insert("conditions".to_string(), json!(n_conds));
                                        apply_asset_patch(&eng_cv, handle, json!({ "transitions": n_trs }), cx);
                                    }
                                }),
                            )
                            .into_any_element()
                        }
                    };

                    cond_list = cond_list.child(
                        div()
                            .p_1()
                            .rounded(px(RADIUS_SM))
                            .bg(c(SURFACE))
                            .border_1()
                            .border_color(c(BORDER_SUBTLE))
                            .flex()
                            .items_center()
                            .justify_between()
                            .gap_1()
                            .child(
                                ui_button(
                                    ElementId::Name(format!("ac3d-c-p-{c_idx}").into()),
                                    if pname.is_empty() { "<param>" } else { &pname },
                                    ButtonVariant::Ghost,
                                    ButtonSize::Xs,
                                    None,
                                )
                                .on_click(move |_, _, cx| {
                                    if next_p_name.is_empty() {
                                        return;
                                    }
                                    let mut n_conds = conds_cp.clone();
                                    if let Some(o) = n_conds.get_mut(c_idx).and_then(|x| x.as_object_mut()) {
                                        o.insert("paramName".to_string(), json!(next_p_name));
                                    }
                                    let mut n_trs = trs_cp.clone();
                                    if let Some(o) = n_trs.get_mut(e_idx).and_then(|x| x.as_object_mut()) {
                                        o.insert("conditions".to_string(), json!(n_conds));
                                        apply_asset_patch(&eng_cp, handle, json!({ "transitions": n_trs }), cx);
                                    }
                                }),
                            )
                            .child(
                                ui_button(
                                    ElementId::Name(format!("ac3d-c-o-{c_idx}").into()),
                                    op,
                                    ButtonVariant::Secondary,
                                    ButtonSize::Xs,
                                    None,
                                )
                                .on_click(move |_, _, cx| {
                                    let mut n_conds = conds_co.clone();
                                    if let Some(o) = n_conds.get_mut(c_idx).and_then(|x| x.as_object_mut()) {
                                        o.insert("op".to_string(), json!(next_op));
                                    }
                                    let mut n_trs = trs_co.clone();
                                    if let Some(o) = n_trs.get_mut(e_idx).and_then(|x| x.as_object_mut()) {
                                        o.insert("conditions".to_string(), json!(n_conds));
                                        apply_asset_patch(&eng_co, handle, json!({ "transitions": n_trs }), cx);
                                    }
                                }),
                            )
                            .child(thresh_el)
                            .child(
                                icon_button(
                                    ElementId::Name(format!("ac3d-c-del-{c_idx}").into()),
                                    Icon::Trash2,
                                    false,
                                    18.0,
                                )
                                .on_click(move |_, _, cx| {
                                    let mut n_conds = conds_cd.clone();
                                    if c_idx < n_conds.len() {
                                        n_conds.remove(c_idx);
                                    }
                                    let mut n_trs = trs_cd.clone();
                                    if let Some(o) = n_trs.get_mut(e_idx).and_then(|x| x.as_object_mut()) {
                                        o.insert("conditions".to_string(), json!(n_conds));
                                        apply_asset_patch(&eng_cd, handle, json!({ "transitions": n_trs }), cx);
                                    }
                                }),
                            ),
                    );
                }

                let eng_add_c = engine.clone();
                let trs_add_c = transitions.clone();
                let conds_add = conditions.clone();
                let def_pname = params.first().map(|p| json_str(p, "name", "")).unwrap_or_default();
                let eng_del_tr = engine.clone();
                let trs_del_tr = transitions.clone();
                let st_del_tr = ui_state.clone();

                ae_card(
                    "ac3d-tr-insp",
                    "Selected Transition",
                    Icon::Activity,
                    ACCENT_PREFAB,
                    div()
                        .flex()
                        .flex_col()
                        .gap_1p5()
                        .child(ae_kv_row("Route", format!("{from_disp} -> {to}")))
                        .child(ae_switch_row("ac3d-tr-ex", "Has Exit Time", has_exit, {
                            let eng = engine.clone();
                            let trs_c = transitions.clone();
                            move |_, cx| {
                                let mut next = trs_c.clone();
                                if let Some(obj) = next.get_mut(e_idx).and_then(|x| x.as_object_mut()) {
                                    obj.insert("hasExitTime".to_string(), json!(!has_exit));
                                    apply_asset_patch(&eng, handle, json!({ "transitions": next }), cx);
                                }
                            }
                        }))
                        .when(has_exit, |d| {
                            d.child(ae_float_step_row(
                                "ac3d-tr-et",
                                "Exit Time",
                                exit_time,
                                0.05,
                                0.0,
                                1.0,
                                "",
                                {
                                    let eng = engine.clone();
                                    let trs_c = transitions.clone();
                                    Rc::new(move |v, cx| {
                                        let mut next = trs_c.clone();
                                        if let Some(obj) = next.get_mut(e_idx).and_then(|x| x.as_object_mut()) {
                                            obj.insert("exitTime".to_string(), json!(v));
                                            apply_asset_patch(&eng, handle, json!({ "transitions": next }), cx);
                                        }
                                    })
                                },
                            ))
                        })
                        .child(ae_float_step_row(
                            "ac3d-tr-d",
                            "Duration",
                            dur,
                            0.05,
                            0.0,
                            5.0,
                            "s",
                            {
                                let eng = engine.clone();
                                let trs_c = transitions.clone();
                                Rc::new(move |v, cx| {
                                    let mut next = trs_c.clone();
                                    if let Some(obj) = next.get_mut(e_idx).and_then(|x| x.as_object_mut()) {
                                        obj.insert("duration".to_string(), json!(v));
                                        apply_asset_patch(&eng, handle, json!({ "transitions": next }), cx);
                                    }
                                })
                            },
                        ))
                        .child(
                            div()
                                .flex()
                                .items_center()
                                .justify_between()
                                .child(
                                    div()
                                        .text_size(font_xs())
                                        .text_color(c(TEXT_SECONDARY))
                                        .child("Conditions"),
                                )
                                .child(
                                    ui_button(
                                        "ac3d-add-cond",
                                        "+ Condition",
                                        ButtonVariant::Secondary,
                                        ButtonSize::Xs,
                                        None,
                                    )
                                    .on_click(move |_, _, cx| {
                                        let mut n_conds = conds_add.clone();
                                        n_conds.push(json!({
                                            "paramName": def_pname,
                                            "op": "Equals",
                                            "floatThreshold": 0.0,
                                            "intThreshold": 0,
                                            "boolThreshold": true,
                                            "strThreshold": "",
                                        }));
                                        let mut n_trs = trs_add_c.clone();
                                        if let Some(o) = n_trs.get_mut(e_idx).and_then(|x| x.as_object_mut()) {
                                            o.insert("conditions".to_string(), json!(n_conds));
                                            apply_asset_patch(&eng_add_c, handle, json!({ "transitions": n_trs }), cx);
                                        }
                                    }),
                                ),
                        )
                        .child(cond_list)
                        .child(
                            ui_button(
                                "ac3d-del-tr",
                                "Delete Transition",
                                ButtonVariant::Ghost,
                                ButtonSize::Xs,
                                Some(Icon::Trash2),
                            )
                            .on_click(move |_, _, cx| {
                                if e_idx < trs_del_tr.len() {
                                    let mut next = trs_del_tr.clone();
                                    next.remove(e_idx);
                                    st_del_tr.borrow_mut().selected_edge = None;
                                    apply_asset_patch(&eng_del_tr, handle, json!({ "transitions": next }), cx);
                                }
                            }),
                        )
                        .into_any_element(),
                )
            } else if let Some((s_idx, st_val)) = states
                .iter()
                .enumerate()
                .find(|(_, s)| sel_state_name.as_deref() == Some(json_str(s, "name", "").as_str()))
            {
                let cur_name = json_str(st_val, "name", "State");
                let mtype = json_i64(st_val, "motionType", 0);
                let mh = json_u64(st_val, "motionHandle", 0);
                let motion_types: &'static [&'static str] = if mtype == 1 {
                    &["BlendSpace"]
                } else {
                    &["SkeletalAnimation"]
                };

                // Editable State Name input (Item 2e)
                let rename_input = get_or_sync_text_input(
                    &ui_state.borrow().text_inputs,
                    &ui_state.borrow().text_input_commits,
                    format!("ac3d-{handle}-st-name-{s_idx}"),
                    &cur_name,
                    "State name...",
                    window,
                    cx,
                    {
                        let eng = engine.clone();
                        let sts = states.clone();
                        let trs = transitions.clone();
                        let def_s = default_state.clone();
                        let old_n = cur_name.clone();
                        let ui_st = ui_state.clone();
                        move |new_name, cx| {
                            atomic_rename_state(
                                &eng, handle, &sts, &trs, &def_s, &old_n, &new_name, &ui_st, cx,
                            );
                        }
                    },
                );
                if focus_rename {
                    let fh = rename_input.read(cx).focus_handle.clone();
                    window.focus(&fh, cx);
                    rename_input.update(cx, |inp, _| inp.select_all());
                }

                ae_card(
                    "ac3d-st-insp",
                    "Selected State",
                    Icon::SlidersHorizontal,
                    ACCENT_ANIMATION,
                    div()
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
                                        .w(px(72.0))
                                        .flex_shrink_0()
                                        .text_size(font_xs())
                                        .text_color(c(TEXT_SECONDARY))
                                        .child("Name"),
                                )
                                .child(div().flex_1().min_w_0().child(rename_input)),
                        )
                        .child(ae_pill_choice_row(
                            "ac3d-st-mt",
                            "Motion Type",
                            &[("Clip", 0), ("BlendSpace", 1)],
                            mtype,
                            {
                                let eng = engine.clone();
                                let st_c = states.clone();
                                move |v, cx| {
                                    let mut next = st_c.clone();
                                    if let Some(obj) = next.get_mut(s_idx).and_then(|x| x.as_object_mut()) {
                                        obj.insert("motionType".to_string(), json!(v));
                                        apply_asset_patch(&eng, handle, json!({ "states": next }), cx);
                                    }
                                }
                            },
                        ))
                        .child(ui_asset_slot(
                            format!("ac3d-{handle}-st-mot-{s_idx}"),
                            if mtype == 1 { "BlendSpace" } else { "Animation Clip" },
                            mh,
                            motion_types,
                            true,
                            engine,
                            overlay,
                            {
                                let eng = engine.clone();
                                let st_c = states.clone();
                                move |new_h, cx| {
                                    let mut next = st_c.clone();
                                    if let Some(obj) = next.get_mut(s_idx).and_then(|x| x.as_object_mut()) {
                                        obj.insert("motionHandle".to_string(), json!(new_h));
                                        apply_asset_patch(&eng, handle, json!({ "states": next }), cx);
                                    }
                                }
                            },
                        ))
                        .into_any_element(),
                )
            } else {
                div()
                    .text_size(font_xs())
                    .text_color(c(TEXT_MUTED))
                    .child("Select a state or transition in the graph. Hold Ctrl while hovering a node or transition to preview it live.")
                    .into_any_element()
            };

            div()
                .flex()
                .flex_col()
                .gap_2()
                // Controller card holds Skeleton slot (Item 2a) and Preview Mesh slot
                .child(ae_card(
                    "ac3d-ctrl",
                    "Controller",
                    Icon::Settings,
                    ACCENT_SKELETAL_MESH,
                    div()
                        .flex()
                        .flex_col()
                        .gap_1p5()
                        .child(ui_asset_slot(
                            format!("ac3d-{handle}-skel"),
                            "Skeleton",
                            skel_h,
                            &["Skeleton"],
                            true,
                            engine,
                            overlay,
                            {
                                let eng = engine.clone();
                                move |new_h, cx| {
                                    apply_asset_patch(&eng, handle, json!({ "skeletonHandle": new_h }), cx)
                                }
                            },
                        ))
                        .child(ui_asset_slot(
                            format!("ac3d-{handle}-pmesh"),
                            "Preview Mesh",
                            preview_mesh_h,
                            &["SkeletalMesh"],
                            true,
                            engine,
                            overlay,
                            {
                                let eng = engine.clone();
                                move |new_h, cx| {
                                    apply_asset_patch(
                                        &eng,
                                        handle,
                                        json!({ "previewSkeletalMeshHandle": new_h }),
                                        cx,
                                    )
                                }
                            },
                        ))
                        .into_any_element(),
                ))
                // States card with "+ Add State" button moved into Inspector (Item 2b)
                .child(ae_card(
                    "ac3d-states",
                    "States",
                    Icon::Layers,
                    ACCENT_ANIMATION,
                    div()
                        .flex()
                        .flex_col()
                        .gap_1p5()
                        .child(
                            ui_button(
                                "ac3d-add-state",
                                "+ Add State",
                                ButtonVariant::Primary,
                                ButtonSize::Xs,
                                None,
                            )
                            .on_click(move |_, _, cx| {
                                let mut next = states_add.clone();
                                let i = next.len();
                                let sname = unique_state_name(&next, &format!("State_{i}"));
                                next.push(json!({
                                    "name": sname,
                                    "editorPos": [270.0 + (i as f32) * 200.0, 100.0],
                                    "motionType": 0,
                                    "motionHandle": 0,
                                }));
                                let mut patch = json!({ "states": next });
                                if def_add.is_empty() {
                                    patch.as_object_mut().unwrap().insert("defaultState".to_string(), json!(sname));
                                }
                                st_add.borrow_mut().selected_state = Some(sname);
                                apply_asset_patch(&eng_add_st, handle, patch, cx);
                            }),
                        )
                        .child(state_list)
                        .into_any_element(),
                ))
                .child(sel_inspector)
                .into_any_element()
        }
        1 => {
            let eng_add_p = engine.clone();
            let prm_add = params.clone();
            let mut prm_list = div().flex().flex_col().gap_1p5();
            for (idx, p) in params.iter().enumerate() {
                let pname = json_str(p, "name", "Param");
                let ptype = param_type_str(p);
                let live_p = preview_params.get(&pname).unwrap_or(p);
                let eng_del = engine.clone();
                let prm_del = params.clone();
                let st_p = ui_state.clone();

                let live_ctrl: AnyElement = match ptype {
                    "Bool" => {
                        let bv = json_bool(live_p, "boolVal", false);
                        let eng_t = engine.clone();
                        let pn = pname.clone();
                        ui_button(
                            ElementId::Name(format!("ac3d-pt-{idx}").into()),
                            if bv { "True" } else { "False" },
                            if bv { ButtonVariant::Primary } else { ButtonVariant::Secondary },
                            ButtonSize::Xs,
                            None,
                        )
                        .on_click(move |_, _, cx| {
                            eng_t.borrow().asset_editor_action(
                                handle,
                                "set_preview_param",
                                &json!({ "name": pn, "boolVal": !bv }),
                            );
                            cx.refresh_windows();
                        })
                        .into_any_element()
                    }
                    "Int" => {
                        let iv = json_i64(live_p, "intVal", 0);
                        let eng_t = engine.clone();
                        let pn = pname.clone();
                        ae_int_step_row(
                            "ac3d-pi",
                            "Test",
                            iv,
                            1,
                            -9999,
                            9999,
                            Rc::new(move |v, cx| {
                                eng_t.borrow().asset_editor_action(
                                    handle,
                                    "set_preview_param",
                                    &json!({ "name": pn, "intVal": v }),
                                );
                                cx.refresh_windows();
                            }),
                        )
                        .into_any_element()
                    }
                    "String" => {
                        let cur_sv = json_str(p, "strVal", "");
                        let sv_input = get_or_sync_text_input(
                            &ui_state.borrow().text_inputs,
                            &ui_state.borrow().text_input_commits,
                            format!("ac3d-{handle}-p-str-{idx}"),
                            &cur_sv,
                            "String value...",
                            window,
                            cx,
                            {
                                let eng_t = engine.clone();
                                let prm_t = params.clone();
                                let pn = pname.clone();
                                move |new_val, cx| {
                                    let mut next = prm_t.clone();
                                    if let Some(obj) = next.get_mut(idx).and_then(|x| x.as_object_mut()) {
                                        obj.insert("strVal".to_string(), json!(new_val));
                                    }
                                    eng_t.borrow().asset_editor_action(
                                        handle,
                                        "set_preview_param",
                                        &json!({ "name": pn, "strVal": new_val }),
                                    );
                                    apply_asset_patch(&eng_t, handle, json!({ "params": next }), cx);
                                }
                            },
                        );
                        div()
                            .flex()
                            .items_center()
                            .gap_1p5()
                            .child(
                                div()
                                    .w(px(36.0))
                                    .flex_shrink_0()
                                    .text_size(font_xs())
                                    .text_color(c(TEXT_SECONDARY))
                                    .child("Test"),
                            )
                            .child(
                                div()
                                    .flex_1()
                                    .min_w_0()
                                    .on_mouse_down(MouseButton::Left, |_, _, cx| cx.stop_propagation())
                                    .child(sv_input),
                            )
                            .into_any_element()
                    }
                    _ => {
                        let fv = json_f32(live_p, "floatVal", 0.0);
                        let eng_t = engine.clone();
                        let pn = pname.clone();
                        ae_float_step_row(
                            "ac3d-pf",
                            "Test",
                            fv,
                            0.1,
                            -1000.0,
                            1000.0,
                            "",
                            Rc::new(move |v, cx| {
                                eng_t.borrow().asset_editor_action(
                                    handle,
                                    "set_preview_param",
                                    &json!({ "name": pn, "floatVal": v }),
                                );
                                cx.refresh_windows();
                            }),
                        )
                        .into_any_element()
                    }
                };

                let pname_input = get_or_sync_text_input(
                    &ui_state.borrow().text_inputs,
                    &ui_state.borrow().text_input_commits,
                    format!("ac3d-{handle}-p-name-{idx}"),
                    &pname,
                    "Param name...",
                    window,
                    cx,
                    {
                        let eng_r = engine.clone();
                        let prm_r = params.clone();
                        let trs_r = transitions.clone();
                        let old_n = pname.clone();
                        move |new_name, cx| {
                            atomic_rename_param(
                                &eng_r, handle, &prm_r, &trs_r, idx, &old_n, &new_name, cx,
                            );
                        }
                    },
                );

                prm_list = prm_list.child(
                    div()
                        .id(ElementId::Name(format!("ac3d-p-{idx}").into()))
                        .p_1p5()
                        .rounded(px(RADIUS_SM))
                        .bg(c(if idx == sel_param { SURFACE } else { PANEL_BG }))
                        .border_1()
                        .border_color(c(if idx == sel_param { ACCENT_PREFAB } else { BORDER_SUBTLE }))
                        .flex()
                        .flex_col()
                        .gap_1()
                        .cursor_pointer()
                        .on_click(move |_, _, cx| {
                            st_p.borrow_mut().selected_param = idx;
                            cx.refresh_windows();
                        })
                        .child(
                            div()
                                .flex()
                                .items_center()
                                .justify_between()
                                .gap_1p5()
                                .child(
                                    div()
                                        .flex_1()
                                        .min_w_0()
                                        .flex()
                                        .items_center()
                                        .gap_1()
                                        .child(
                                            div()
                                                .flex_1()
                                                .min_w_0()
                                                .on_mouse_down(MouseButton::Left, |_, _, cx| cx.stop_propagation())
                                                .child(pname_input),
                                        )
                                        .child(ui_badge(ptype, None)),
                                )
                                .child(
                                    div()
                                        .id(ElementId::Name(format!("ac3d-p-del-{idx}").into()))
                                        .cursor_pointer()
                                        .on_mouse_down(MouseButton::Left, |_, _, cx| cx.stop_propagation())
                                        .on_click(move |_, _, cx| {
                                            let mut next = prm_del.clone();
                                            if idx < next.len() {
                                                next.remove(idx);
                                                apply_asset_patch(&eng_del, handle, json!({ "params": next }), cx);
                                            }
                                        })
                                        .child(lucide_icon(Icon::Trash2, 11.0, TEXT_MUTED)),
                                ),
                        )
                        .child(
                            div()
                                .flex()
                                .items_center()
                                .justify_between()
                                .gap_1()
                                .child(
                                    div()
                                        .text_size(font_xs())
                                        .text_color(c(TEXT_SECONDARY))
                                        .child("Type"),
                                )
                                .child(
                                    div()
                                        .flex()
                                        .items_center()
                                        .gap_0p5()
                                        .children([("Float", 0i64), ("Int", 1), ("Bool", 2), ("String", 3), ("Trigger", 4)].into_iter().map(|(lbl, tv)| {
                                            let active = param_type_to_idx(ptype) == tv;
                                            let eng_t = engine.clone();
                                            let prm_t = params.clone();
                                            ui_button(
                                                ElementId::Name(format!("ac3d-p-{idx}-ty-{tv}").into()),
                                                lbl,
                                                if active { ButtonVariant::Primary } else { ButtonVariant::Ghost },
                                                ButtonSize::Xs,
                                                None,
                                            )
                                            .on_click(move |_, _, cx| {
                                                let mut next = prm_t.clone();
                                                if let Some(obj) = next.get_mut(idx).and_then(|x| x.as_object_mut()) {
                                                    obj.insert("type".to_string(), json!(idx_to_param_type(tv)));
                                                    apply_asset_patch(&eng_t, handle, json!({ "params": next }), cx);
                                                }
                                            })
                                        })),
                                ),
                        )
                        .child(live_ctrl),
                );
            }
            ae_card(
                "ac3d-params",
                "Parameters & Live Test",
                Icon::SlidersHorizontal,
                ACCENT_PREFAB,
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(
                        ui_button(
                            "ac3d-add-p",
                            "+ Add Parameter",
                            ButtonVariant::Primary,
                            ButtonSize::Xs,
                            None,
                        )
                        .on_click(move |_, _, cx| {
                            let mut next = prm_add.clone();
                            let pname = unique_param_name(&next, &format!("Param_{}", next.len()));
                            next.push(json!({
                                "name": pname,
                                "type": "Float",
                                "floatVal": 0.0,
                                "intVal": 0,
                                "boolVal": false,
                                "strVal": "",
                            }));
                            apply_asset_patch(&eng_add_p, handle, json!({ "params": next }), cx);
                        }),
                    )
                    .child(prm_list)
                    .into_any_element(),
            )
        }
        _ => {
            let eng_add_l = engine.clone();
            let layers_add = layers.clone();
            let mut l_list = div().flex().flex_col().gap_1p5();
            for (idx, l) in layers.iter().enumerate() {
                let lname = json_str(l, "name", "Layer");
                let enabled = json_bool(l, "enabled", true);
                let weight = json_f32(l, "weight", 1.0);
                let eng_t = engine.clone();
                let layers_t = layers.clone();
                let eng_w = engine.clone();
                let layers_w = layers.clone();
                let clip_h = json_u64(l, "clipHandle", 0);
                let eng_c = engine.clone();
                let layers_c = layers.clone();
                let eng_del_l = engine.clone();
                let layers_del_l = layers.clone();
                let lname_input = get_or_sync_text_input(
                    &ui_state.borrow().text_inputs,
                    &ui_state.borrow().text_input_commits,
                    format!("ac3d-{handle}-l-name-{idx}"),
                    &lname,
                    "Layer name...",
                    window,
                    cx,
                    {
                        let eng_r = engine.clone();
                        let layers_r = layers.clone();
                        move |new_name, cx| {
                            let trimmed = new_name.trim();
                            if trimmed.is_empty() {
                                return;
                            }
                            let mut next = layers_r.clone();
                            if let Some(obj) = next.get_mut(idx).and_then(|x| x.as_object_mut()) {
                                obj.insert("name".to_string(), json!(trimmed));
                                apply_asset_patch(&eng_r, handle, json!({ "layers": next }), cx);
                            }
                        }
                    },
                );
                l_list = l_list.child(
                    div()
                        .p_2()
                        .rounded(px(RADIUS_SM))
                        .bg(c(SURFACE))
                        .border_1()
                        .border_color(c(BORDER_SUBTLE))
                        .flex()
                        .flex_col()
                        .gap_1()
                        .child(
                            div()
                                .flex()
                                .items_center()
                                .justify_between()
                                .gap_1p5()
                                .child(
                                    div()
                                        .flex_1()
                                        .min_w_0()
                                        .on_mouse_down(MouseButton::Left, |_, _, cx| cx.stop_propagation())
                                        .child(lname_input),
                                )
                                .child(crate::ui::controls::ui_switch(
                                    ElementId::Name(format!("ac3d-le-{idx}").into()),
                                    enabled,
                                    move |_, cx| {
                                        let mut next = layers_t.clone();
                                        if let Some(obj) = next.get_mut(idx).and_then(|x| x.as_object_mut()) {
                                            obj.insert("enabled".to_string(), json!(!enabled));
                                            apply_asset_patch(&eng_t, handle, json!({ "layers": next }), cx);
                                        }
                                    },
                                ))
                                .child(
                                    div()
                                        .id(ElementId::Name(format!("ac3d-l-del-{idx}").into()))
                                        .cursor_pointer()
                                        .on_mouse_down(MouseButton::Left, |_, _, cx| cx.stop_propagation())
                                        .on_click(move |_, _, cx| {
                                            let mut next = layers_del_l.clone();
                                            if idx < next.len() {
                                                next.remove(idx);
                                                apply_asset_patch(&eng_del_l, handle, json!({ "layers": next }), cx);
                                            }
                                        })
                                        .child(lucide_icon(Icon::Trash2, 11.0, TEXT_MUTED)),
                                ),
                        )
                        .child(ui_asset_slot(
                            format!("ac3d-{handle}-lc-{idx}"),
                            "Clip",
                            clip_h,
                            &["SkeletalAnimation"],
                            true,
                            engine,
                            overlay,
                            move |new_h, cx| {
                                let mut next = layers_c.clone();
                                if let Some(obj) = next.get_mut(idx).and_then(|x| x.as_object_mut()) {
                                    obj.insert("clipHandle".to_string(), json!(new_h));
                                    apply_asset_patch(&eng_c, handle, json!({ "layers": next }), cx);
                                }
                            },
                        ))
                        .child(ae_float_step_row(
                            match idx {
                                0 => "ac3d-lw-0",
                                1 => "ac3d-lw-1",
                                _ => "ac3d-lw-n",
                            },
                            "Weight",
                            weight,
                            0.1,
                            0.0,
                            1.0,
                            "",
                            Rc::new(move |v, cx| {
                                let mut next = layers_w.clone();
                                if let Some(obj) = next.get_mut(idx).and_then(|x| x.as_object_mut()) {
                                    obj.insert("weight".to_string(), json!(v));
                                    apply_asset_patch(&eng_w, handle, json!({ "layers": next }), cx);
                                }
                            }),
                        )),
                );
            }
            ae_card(
                "ac3d-layers",
                "Animation Layers",
                Icon::Layers,
                ACCENT_ANIMATION,
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(
                        ui_button(
                            "ac3d-add-l",
                            "+ Add Layer",
                            ButtonVariant::Primary,
                            ButtonSize::Xs,
                            None,
                        )
                        .on_click(move |_, _, cx| {
                            let mut next = layers_add.clone();
                            next.push(json!({
                                "name": format!("Layer_{}", next.len()),
                                "clipHandle": 0,
                                "weight": 1.0,
                                "blendMode": 0,
                                "loop": true,
                                "enabled": true,
                            }));
                            apply_asset_patch(&eng_add_l, handle, json!({ "layers": next }), cx);
                        }),
                    )
                    .child(l_list)
                    .into_any_element(),
            )
        }
    };

    let right_col = div().size_full().bg(c(PANEL_BG)).child(scroll_area(
        "ac3d-scroll",
        scroll_handle,
        AxisMode::Both,
        crate::ui::panel_layout::asset_property_stack()
            .child(ae_pill_choice_row(
                "ac3d-tabs",
                "Tab",
                &[("States", 0), ("Params", 1), ("Layers", 2)],
                right_tab as i64,
                move |v, cx| {
                    st_tabs.borrow_mut().right_tab = v.max(0) as usize;
                    cx.refresh_windows();
                },
            ))
            .child(right_body),
    ));

    match part {
        AssetEditorPart::Canvas => left_graph.into_any_element(),
        AssetEditorPart::Inspector => right_col.into_any_element(),
    }
}
