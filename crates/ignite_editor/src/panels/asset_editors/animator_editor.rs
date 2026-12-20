#![allow(dead_code)]

//! Animator-controller state and graph editor rendering.

use std::cell::RefCell;
use std::rc::Rc;

use gpui::{
    AnyElement, ElementId, InteractiveElement, MouseButton, ParentElement, ScrollHandle, Styled,
    div, prelude::*, px,
};
use serde_json::{Value, json};

use crate::engine::EngineBridge;
use crate::panels::asset_editors::AssetEditorPart;
use crate::panels::asset_editors::helpers::{
    ae_card, ae_float_step_row, ae_kv_row, ae_pill_choice_row, ae_switch_row, apply_asset_patch,
    json_bool, json_f32, json_i64, json_str, json_u64, json_vec2,
};
use crate::ui::canvases::node_graph::{
    GraphCallbacks, GraphEdge, GraphNode, NodeGraphState, render_node_graph,
};
use crate::ui::controls::{ButtonSize, ButtonVariant, ui_badge, ui_button};
use crate::ui::icons::{Icon, lucide_icon};
use crate::ui::scrollbar::{AxisMode, scroll_area};
use crate::ui::theme::{
    ACCENT_ANIMATION, ACCENT_PREFAB, ACCENT_SKELETAL_MESH, BORDER_SUBTLE, PANEL_BG, RADIUS_SM,
    SURFACE, TEXT, TEXT_MUTED, c, font_xs,
};

/// Transient graph state for an animator-controller editor.
pub struct AnimatorUiState {
    pub graph: Rc<RefCell<NodeGraphState>>,
    pub right_tab: usize,
    pub selected_state: Option<String>,
    pub selected_edge: Option<usize>,
    pub selected_param: usize,
    pub selected_layer: usize,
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
        }
    }
}

/// Renders the animator-controller graph and its state/transition controls.
// Animator state graph and its state, parameter and transition properties.
pub fn render_animator_controller_editor(
    handle: u64,
    data: &Value,
    engine: &Rc<RefCell<EngineBridge>>,
    overlay: &Rc<RefCell<crate::ui::overlay::OverlayState>>,
    ui_state: &Rc<RefCell<AnimatorUiState>>,
    scroll_handle: &ScrollHandle,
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

    let (right_tab, sel_state_name, sel_edge, sel_param, _sel_layer) = {
        let st = ui_state.borrow();
        (
            st.right_tab,
            st.selected_state.clone(),
            st.selected_edge,
            st.selected_param,
            st.selected_layer,
        )
    };

    let mut graph_nodes: Vec<GraphNode> = states
        .iter()
        .enumerate()
        .map(|(i, s)| {
            let sid = json_str(s, "name", &format!("State_{i}"));
            let mtype = json_i64(s, "motionType", 0);
            let mh = json_u64(s, "motionHandle", 0);
            let pos = json_vec2(s, "editorPos", [60.0 + (i as f32) * 190.0, 90.0]);
            let subtitle = match mtype {
                1 => format!("BlendSpace #{mh}"),
                _ => format!("Clip #{mh}"),
            };
            GraphNode {
                is_entry: sid == default_state,
                is_any_state: sid.eq_ignore_ascii_case("any state")
                    || sid.eq_ignore_ascii_case("any"),
                accent: if sid == default_state {
                    ACCENT_ANIMATION
                } else {
                    ACCENT_SKELETAL_MESH
                },
                id: sid,
                subtitle,
                pos,
            }
        })
        .collect();

    if graph_nodes.is_empty() {
        graph_nodes.push(GraphNode {
            id: "Entry".to_string(),
            subtitle: "No States".to_string(),
            pos: [60.0, 90.0],
            is_entry: true,
            is_any_state: false,
            accent: ACCENT_ANIMATION,
        });
    }

    let graph_edges: Vec<GraphEdge> = transitions
        .iter()
        .enumerate()
        .map(|(idx, tr)| GraphEdge {
            index: idx,
            from: json_str(tr, "fromState", ""),
            to: json_str(tr, "toState", ""),
            label: format!("{:.2}s", json_f32(tr, "duration", 0.2)),
        })
        .collect();

    let st_sel_n = ui_state.clone();
    let st_sel_e = ui_state.clone();
    let eng_mv = engine.clone();
    let states_mv = states.clone();
    let eng_conn = engine.clone();
    let tr_conn = transitions.clone();

    // Interactive graph of animator states and transitions.
    let graph_el = render_node_graph(
        "ac3d-graph",
        graph_nodes,
        graph_edges,
        &ui_state.borrow().graph,
        GraphCallbacks {
            on_select_node: Rc::new(move |nid, cx| {
                let mut st = st_sel_n.borrow_mut();
                st.selected_state = Some(nid.to_string());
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
                let mut next = tr_conn.clone();
                next.push(json!({
                    "fromState": from,
                    "toState": to,
                    "hasExitTime": true,
                    "exitTime": 0.9,
                    "duration": 0.2,
                    "conditions": [],
                }));
                apply_asset_patch(&eng_conn, handle, json!({ "transitions": next }), cx);
            }),
        },
    );

    let eng_add_st = engine.clone();
    let states_add = states.clone();
    // Graph pane with its asset toolbar.
    let left_graph = div()
        .flex_1()
        .min_w_0()
        .h_full()
        .flex()
        .flex_col()
        .child(
            crate::ui::panel_layout::canvas_header()
                .child(
                    div()
                        .w(px(230.0))
                        .child(crate::ui::asset_slot::ui_asset_slot(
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
                                    apply_asset_patch(
                                        &eng,
                                        handle,
                                        json!({ "skeletonHandle": new_h }),
                                        cx,
                                    )
                                }
                            },
                        )),
                )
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
                        next.push(json!({
                            "name": format!("State_{i}"),
                            "editorPos": [80.0 + (i as f32) * 185.0, 100.0],
                            "motionType": 0,
                            "motionHandle": 0,
                        }));
                        apply_asset_patch(&eng_add_st, handle, json!({ "states": next }), cx);
                    }),
                ),
        )
        .child(div().flex_1().min_h_0().child(graph_el));

    let st_tabs = ui_state.clone();
    let right_body: AnyElement = match right_tab {
        0 => {
            // State cards shown beside the graph.
            let mut state_list = div().flex().flex_col().gap_1();
            for (idx, s) in states.iter().enumerate() {
                let sname = json_str(s, "name", "State");
                let is_def = sname == default_state;
                let active = sel_state_name.as_deref() == Some(sname.as_str());
                let st_p = ui_state.clone();
                let eng_def = engine.clone();
                let sname_def = sname.clone();
                let sname_p = sname.clone();
                let eng_del = engine.clone();
                let s_del = states.clone();
                state_list = state_list.child(
                    div()
                        .id(ElementId::Name(format!("ac3d-st-{idx}").into()))
                        .h(px(26.0))
                        .px_2()
                        .rounded(px(RADIUS_SM))
                        .bg(c(if active { SURFACE } else { PANEL_BG }))
                        .border_1()
                        .border_color(c(if active { ACCENT_PREFAB } else { BORDER_SUBTLE }))
                        .flex()
                        .items_center()
                        .justify_between()
                        .cursor_pointer()
                        .on_click(move |_, _, cx| {
                            let mut st = st_p.borrow_mut();
                            st.selected_state = Some(sname_p.clone());
                            st.graph.borrow_mut().selected_nodes.clear();
                            st.graph.borrow_mut().selected_nodes.insert(sname_p.clone());
                            cx.refresh_windows();
                        })
                        .child(
                            div()
                                .flex()
                                .items_center()
                                .gap_1()
                                .child(div().text_size(font_xs()).text_color(c(TEXT)).child(sname))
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
                                    .on_click(
                                        move |_, _, cx| {
                                            apply_asset_patch(
                                                &eng_def,
                                                handle,
                                                json!({ "defaultState": sname_def }),
                                                cx,
                                            );
                                        },
                                    ),
                                )
                                .child(
                                    div()
                                        .id(ElementId::Name(format!("ac3d-st-del-{idx}").into()))
                                        .cursor_pointer()
                                        .on_mouse_down(MouseButton::Left, |_, _, cx| {
                                            cx.stop_propagation()
                                        })
                                        .on_click(move |_, _, cx| {
                                            let mut next = s_del.clone();
                                            if idx < next.len() {
                                                next.remove(idx);
                                                apply_asset_patch(
                                                    &eng_del,
                                                    handle,
                                                    json!({ "states": next }),
                                                    cx,
                                                );
                                            }
                                        })
                                        .child(lucide_icon(Icon::Trash2, 11.0, TEXT_MUTED)),
                                ),
                        ),
                );
            }

            let sel_inspector =
                if let Some(e_idx) = sel_edge.filter(|&i| i < transitions.len()) {
                    let tr = &transitions[e_idx];
                    let from = json_str(tr, "fromState", "");
                    let to = json_str(tr, "toState", "");
                    let has_exit = json_bool(tr, "hasExitTime", true);
                    let dur = json_f32(tr, "duration", 0.2);
                    // Settings for the currently selected graph connection.
                    ae_card(
                        "ac3d-tr-insp",
                        "Selected Transition",
                        Icon::Activity,
                        ACCENT_PREFAB,
                        div()
                            .flex()
                            .flex_col()
                            .gap_1p5()
                            .child(ae_kv_row("Route", format!("{from} -> {to}")))
                            .child(ae_switch_row("ac3d-tr-ex", "Has Exit Time", has_exit, {
                                let eng = engine.clone();
                                let trs_c = transitions.clone();
                                move |_, cx| {
                                    let mut next = trs_c.clone();
                                    if let Some(obj) =
                                        next.get_mut(e_idx).and_then(|x| x.as_object_mut())
                                    {
                                        obj.insert("hasExitTime".to_string(), json!(!has_exit));
                                        apply_asset_patch(
                                            &eng,
                                            handle,
                                            json!({ "transitions": next }),
                                            cx,
                                        );
                                    }
                                }
                            }))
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
                                        if let Some(obj) =
                                            next.get_mut(e_idx).and_then(|x| x.as_object_mut())
                                        {
                                            obj.insert("duration".to_string(), json!(v));
                                            apply_asset_patch(
                                                &eng,
                                                handle,
                                                json!({ "transitions": next }),
                                                cx,
                                            );
                                        }
                                    })
                                },
                            ))
                            .into_any_element(),
                    )
                } else if let Some((s_idx, st_val)) = states.iter().enumerate().find(|(_, s)| {
                    sel_state_name.as_deref() == Some(json_str(s, "name", "").as_str())
                }) {
                    let mtype = json_i64(st_val, "motionType", 0);
                    let mh = json_u64(st_val, "motionHandle", 0);
                    let motion_types: &'static [&'static str] = if mtype == 1 {
                        &["BlendSpace"]
                    } else {
                        &["SkeletalAnimation"]
                    };
                    // Properties for the state selected in the graph.
                    ae_card(
                        "ac3d-st-insp",
                        "Selected State",
                        Icon::SlidersHorizontal,
                        ACCENT_ANIMATION,
                        div()
                            .flex()
                            .flex_col()
                            .gap_1p5()
                            .child(ae_kv_row("State", json_str(st_val, "name", "State")))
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
                                        if let Some(obj) =
                                            next.get_mut(s_idx).and_then(|x| x.as_object_mut())
                                        {
                                            obj.insert("motionType".to_string(), json!(v));
                                            apply_asset_patch(
                                                &eng,
                                                handle,
                                                json!({ "states": next }),
                                                cx,
                                            );
                                        }
                                    }
                                },
                            ))
                            .child(crate::ui::asset_slot::ui_asset_slot(
                                format!("ac3d-{handle}-st-mot-{s_idx}"),
                                if mtype == 1 {
                                    "BlendSpace"
                                } else {
                                    "Animation Clip"
                                },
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
                                        if let Some(obj) =
                                            next.get_mut(s_idx).and_then(|x| x.as_object_mut())
                                        {
                                            obj.insert("motionHandle".to_string(), json!(new_h));
                                            apply_asset_patch(
                                                &eng,
                                                handle,
                                                json!({ "states": next }),
                                                cx,
                                            );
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
                        .child("Select a state or transition in the graph.")
                        .into_any_element()
                };

            div()
                .flex()
                .flex_col()
                .gap_2()
                // State list and the controls for managing animation states.
                .child(ae_card(
                    "ac3d-states",
                    "States",
                    Icon::Layers,
                    ACCENT_ANIMATION,
                    state_list.into_any_element(),
                ))
                .child(sel_inspector)
                .into_any_element()
        }
        1 => {
            let eng_add_p = engine.clone();
            let prm_add = params.clone();
            // Editable animator parameters.
            let mut prm_list = div().flex().flex_col().gap_1();
            for (idx, p) in params.iter().enumerate() {
                let pname = json_str(p, "name", "Param");
                let ptype = json_i64(p, "type", 0);
                let eng_del = engine.clone();
                let prm_del = params.clone();
                let st_p = ui_state.clone();
                prm_list = prm_list.child(
                    div()
                        .id(ElementId::Name(format!("ac3d-p-{idx}").into()))
                        .h(px(24.0))
                        .px_2()
                        .rounded(px(RADIUS_SM))
                        .bg(c(if idx == sel_param { SURFACE } else { PANEL_BG }))
                        .border_1()
                        .border_color(c(if idx == sel_param {
                            ACCENT_PREFAB
                        } else {
                            BORDER_SUBTLE
                        }))
                        .flex()
                        .items_center()
                        .justify_between()
                        .cursor_pointer()
                        .on_click(move |_, _, cx| {
                            st_p.borrow_mut().selected_param = idx;
                            cx.refresh_windows();
                        })
                        .child(
                            div()
                                .text_size(font_xs())
                                .text_color(c(TEXT))
                                .child(format!("{pname} (type {ptype})")),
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
                                        apply_asset_patch(
                                            &eng_del,
                                            handle,
                                            json!({ "params": next }),
                                            cx,
                                        );
                                    }
                                })
                                .child(lucide_icon(Icon::Trash2, 11.0, TEXT_MUTED)),
                        ),
                );
            }
            // Values used by transition conditions.
            ae_card(
                "ac3d-params",
                "Parameters",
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
                            next.push(json!({
                                "name": format!("Param_{}", next.len()),
                                "type": 0,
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
            // Animation layer controls.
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
                        .child(ae_switch_row(
                            ElementId::Name(format!("ac3d-le-{idx}").into()),
                            lname,
                            enabled,
                            move |_, cx| {
                                let mut next = layers_t.clone();
                                if let Some(obj) = next.get_mut(idx).and_then(|x| x.as_object_mut())
                                {
                                    obj.insert("enabled".to_string(), json!(!enabled));
                                    apply_asset_patch(
                                        &eng_t,
                                        handle,
                                        json!({ "layers": next }),
                                        cx,
                                    );
                                }
                            },
                        ))
                        .child(crate::ui::asset_slot::ui_asset_slot(
                            format!("ac3d-{handle}-lc-{idx}"),
                            "Clip",
                            clip_h,
                            &["SkeletalAnimation"],
                            true,
                            engine,
                            overlay,
                            move |new_h, cx| {
                                let mut next = layers_c.clone();
                                if let Some(obj) = next.get_mut(idx).and_then(|x| x.as_object_mut())
                                {
                                    obj.insert("clipHandle".to_string(), json!(new_h));
                                    apply_asset_patch(
                                        &eng_c,
                                        handle,
                                        json!({ "layers": next }),
                                        cx,
                                    );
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
                                if let Some(obj) = next.get_mut(idx).and_then(|x| x.as_object_mut())
                                {
                                    obj.insert("weight".to_string(), json!(v));
                                    apply_asset_patch(
                                        &eng_w,
                                        handle,
                                        json!({ "layers": next }),
                                        cx,
                                    );
                                }
                            }),
                        )),
                );
            }
            // Layer configuration for combining animation states.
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
