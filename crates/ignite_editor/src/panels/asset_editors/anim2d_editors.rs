#![allow(dead_code)]

//! Editing controls and canvas rendering for 2D animations and controllers.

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
    ae_card, ae_float_step_row, ae_int_step_row, ae_pill_choice_row, ae_switch_row,
    apply_asset_patch, json_bool, json_f32, json_i64, json_str, json_u64, json_vec2,
};
use crate::ui::canvases::node_graph::{
    GraphCallbacks, GraphEdge, GraphNode, NodeGraphState, render_node_graph,
};
use crate::ui::controls::{ButtonSize, ButtonVariant, ui_badge, ui_button};
use crate::ui::icons::{Icon, lucide_icon};
use crate::ui::scrollbar::{AxisMode, scroll_area};
use crate::ui::theme::{
    ACCENT_ANIMATION, ACCENT_PREFAB, BG, BORDER_SUBTLE, PANEL_BG, RADIUS_MD, RADIUS_SM, SURFACE,
    TEXT, TEXT_MUTED, TEXT_SECONDARY, c, c_alpha, font_xs,
};

#[derive(Default)]
/// Transient canvas state for 2D animation and controller editors.
pub struct Anim2DUiState {
    pub playing: bool,
    pub selected_frame: usize,
    pub selected_state: usize,
    pub selected_param: usize,
    pub selected_transition: usize,
    pub graph: Rc<RefCell<NodeGraphState>>,
}

/// Renders the animation clip editor, including keyframe controls.
// 2D animation preview and frame timeline.
pub fn render_animation_2d_editor(
    handle: u64,
    data: &Value,
    engine: &Rc<RefCell<EngineBridge>>,
    overlay: &Rc<RefCell<crate::ui::overlay::OverlayState>>,
    ui_state: &Rc<RefCell<Anim2DUiState>>,
    scroll_handle: &ScrollHandle,
    part: AssetEditorPart,
) -> AnyElement {
    let name = json_str(data, "name", "Animation2D");
    let texture_handle = json_u64(data, "textureHandle", 0);
    let fps = json_f32(data, "fps", 12.0).max(1.0);
    let looping = json_bool(data, "loop", true);
    let current_frame = json_i64(data, "currentFrame", 0).max(0) as usize;
    let frames: Vec<Value> = data
        .get("frames")
        .and_then(|v| v.as_array())
        .cloned()
        .unwrap_or_default();

    let (playing, sel_frame) = {
        let mut st = ui_state.borrow_mut();
        if !frames.is_empty() && st.selected_frame >= frames.len() {
            st.selected_frame = frames.len() - 1;
        }
        (st.playing, st.selected_frame)
    };

    let active_frame_uv = frames
        .get(current_frame.min(frames.len().saturating_sub(1)))
        .map(|f| {
            (
                json_vec2(f, "uv0", [0.0, 0.0]),
                json_vec2(f, "uv1", [1.0, 1.0]),
            )
        })
        .unwrap_or(([0.0, 0.0], [1.0, 1.0]));

    let mut frame_dots = div().flex().flex_wrap().items_center().gap_1p5();
    for (idx, f) in frames.iter().enumerate() {
        let is_cur = idx == current_frame;
        let is_sel = idx == sel_frame;
        let eng = engine.clone();
        let st_pick = ui_state.clone();
        let eng_del = engine.clone();
        let frames_del = frames.clone();
        let uv0 = json_vec2(f, "uv0", [0.0, 0.0]);
        let uv1 = json_vec2(f, "uv1", [1.0, 1.0]);
        frame_dots = frame_dots.child(
            div()
                .id(ElementId::Name(format!("a2d-frame-{idx}").into()))
                .h(px(28.0))
                .px_2()
                .rounded(px(RADIUS_SM))
                .bg(c(if is_cur || is_sel { SURFACE } else { PANEL_BG }))
                .border_1()
                .border_color(c(if is_cur {
                    ACCENT_PREFAB
                } else if is_sel {
                    ACCENT_ANIMATION
                } else {
                    BORDER_SUBTLE
                }))
                .flex()
                .items_center()
                .gap_2()
                .cursor_pointer()
                .on_click(move |_, _, cx| {
                    st_pick.borrow_mut().selected_frame = idx;
                    apply_asset_patch(&eng, handle, json!({ "currentFrame": idx }), cx);
                })
                .child(
                    div()
                        .w(px(7.0))
                        .h(px(7.0))
                        .rounded(px(99.0))
                        .bg(c(if is_cur { ACCENT_PREFAB } else { TEXT_MUTED })),
                )
                .child(
                    div()
                        .text_size(font_xs())
                        .text_color(c(TEXT))
                        .child(format!(
                            "F{idx} [{:.2},{:.2}]..[{:.2},{:.2}]",
                            uv0[0], uv0[1], uv1[0], uv1[1]
                        )),
                )
                .child(
                    div()
                        .id(ElementId::Name(format!("a2d-del-{idx}").into()))
                        .cursor_pointer()
                        .on_mouse_down(MouseButton::Left, |_, _, cx| cx.stop_propagation())
                        .on_click(move |_, _, cx| {
                            let mut next = frames_del.clone();
                            if idx < next.len() {
                                next.remove(idx);
                                apply_asset_patch(&eng_del, handle, json!({ "frames": next }), cx);
                            }
                        })
                        .child(lucide_icon(Icon::Trash2, 11.0, TEXT_MUTED)),
                ),
        );
    }

    let selected_editor = if let Some(f) = frames.get(sel_frame) {
        let uv0 = json_vec2(f, "uv0", [0.0, 0.0]);
        let uv1 = json_vec2(f, "uv1", [1.0, 1.0]);
        let fields = [
            ("a2d-u0x", "UV0 X", uv0[0], 0usize, 0usize),
            ("a2d-u0y", "UV0 Y", uv0[1], 0usize, 1usize),
            ("a2d-u1x", "UV1 X", uv1[0], 1usize, 0usize),
            ("a2d-u1y", "UV1 Y", uv1[1], 1usize, 1usize),
        ];
        let mut col = div().flex().flex_col().gap_1p5();
        for (id, lbl, val, end_i, comp_i) in fields {
            let eng = engine.clone();
            let frames_c = frames.clone();
            col = col.child(ae_float_step_row(
                id,
                lbl,
                val,
                0.05,
                0.0,
                1.0,
                "",
                Rc::new(move |nv, cx| {
                    let mut next = frames_c.clone();
                    if let Some(obj) = next.get_mut(sel_frame).and_then(|x| x.as_object_mut()) {
                        let key = if end_i == 0 { "uv0" } else { "uv1" };
                        let mut pair = if end_i == 0 { uv0 } else { uv1 };
                        pair[comp_i] = nv.clamp(0.0, 1.0);
                        obj.insert(key.to_string(), json!([pair[0], pair[1]]));
                        apply_asset_patch(&eng, handle, json!({ "frames": next }), cx);
                    }
                }),
            ));
        }
        // Frame bounds determine the sampled region of the sprite sheet.
        ae_card(
            "a2d-frame-edit",
            "Selected Frame UVs",
            Icon::SquarePen,
            ACCENT_PREFAB,
            col.into_any_element(),
        )
    } else {
        // Frame bounds determine the sampled region of the sprite sheet.
        ae_card(
            "a2d-frame-edit",
            "Selected Frame UVs",
            Icon::SquarePen,
            ACCENT_PREFAB,
            div()
                .text_size(font_xs())
                .text_color(c(TEXT_MUTED))
                .child("Add a frame to inspect and edit UVs.")
                .into_any_element(),
        )
    };

    let st_play = ui_state.clone();
    let eng_stop = engine.clone();
    let st_stop = ui_state.clone();
    let eng_prev = engine.clone();
    let eng_next = engine.clone();
    let eng_add = engine.clone();
    let frames_add = frames.clone();
    let frame_count = frames.len();

    // Preview surface for the selected animation frame.
    let preview_pane = div()
        .flex_1()
        .min_w_0()
        .h_full()
        .flex()
        .flex_col()
        .bg(c(BG))
        .child(
            div()
                .h(px(32.0))
                .px_2()
                .bg(c(PANEL_BG))
                .border_b_1()
                .border_color(c(BORDER_SUBTLE))
                .flex()
                .items_center()
                .justify_between()
                .child(
                    div()
                        .flex()
                        .items_center()
                        .gap_1p5()
                        .child(
                            ui_button(
                                "a2d-play",
                                if playing { "Pause" } else { "Play" },
                                if playing {
                                    ButtonVariant::Primary
                                } else {
                                    ButtonVariant::Secondary
                                },
                                ButtonSize::Xs,
                                None,
                            )
                            .on_click(move |_, _, cx| {
                                let mut st = st_play.borrow_mut();
                                st.playing = !st.playing;
                                cx.refresh_windows();
                            }),
                        )
                        .child(
                            ui_button(
                                "a2d-stop",
                                "Stop",
                                ButtonVariant::Ghost,
                                ButtonSize::Xs,
                                None,
                            )
                            .on_click(move |_, _, cx| {
                                st_stop.borrow_mut().playing = false;
                                apply_asset_patch(
                                    &eng_stop,
                                    handle,
                                    json!({ "currentFrame": 0 }),
                                    cx,
                                );
                            }),
                        )
                        .child(
                            ui_button(
                                "a2d-prev",
                                "Prev",
                                ButtonVariant::Ghost,
                                ButtonSize::Xs,
                                None,
                            )
                            .on_click(move |_, _, cx| {
                                if frame_count > 0 {
                                    let prev = (current_frame + frame_count - 1) % frame_count;
                                    apply_asset_patch(
                                        &eng_prev,
                                        handle,
                                        json!({ "currentFrame": prev }),
                                        cx,
                                    );
                                }
                            }),
                        )
                        .child(
                            ui_button(
                                "a2d-next",
                                "Next",
                                ButtonVariant::Ghost,
                                ButtonSize::Xs,
                                None,
                            )
                            .on_click(move |_, _, cx| {
                                if frame_count > 0 {
                                    let nxt = (current_frame + 1) % frame_count;
                                    apply_asset_patch(
                                        &eng_next,
                                        handle,
                                        json!({ "currentFrame": nxt }),
                                        cx,
                                    );
                                }
                            }),
                        ),
                )
                .child(
                    div()
                        .flex()
                        .items_center()
                        .gap_1p5()
                        .child(ui_badge(
                            format!("Frame {current_frame}/{}", frames.len()),
                            None,
                        ))
                        .child(ui_badge(format!("{fps:.1} FPS"), None)),
                ),
        )
        .child(
            div()
                .flex_1()
                .min_h_0()
                .p_4()
                .flex()
                .items_center()
                .justify_center()
                .child(
                    div()
                        .w(px(260.0))
                        .h(px(260.0))
                        .rounded(px(RADIUS_MD))
                        .bg(c(PANEL_BG))
                        .border_1()
                        .border_color(c(BORDER_SUBTLE))
                        .flex()
                        .flex_col()
                        .items_center()
                        .justify_center()
                        .gap_2()
                        .child(lucide_icon(Icon::Film, 28.0, ACCENT_ANIMATION))
                        .child(
                            div()
                                .text_size(font_xs())
                                .text_color(c(TEXT))
                                .child(format!("{name} - Frame {current_frame}")),
                        )
                        .child(div().text_size(font_xs()).text_color(c(TEXT_MUTED)).child(
                            format!(
                                "UV [{:.2}, {:.2}] -> [{:.2}, {:.2}]",
                                active_frame_uv.0[0],
                                active_frame_uv.0[1],
                                active_frame_uv.1[0],
                                active_frame_uv.1[1]
                            ),
                        )),
                ),
        )
        .child(
            div()
                .p_2()
                .bg(c(PANEL_BG))
                .border_t_1()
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
                                .text_color(c(TEXT_SECONDARY))
                                .child("Frame Timeline"),
                        )
                        .child(
                            ui_button(
                                "a2d-add-frame",
                                "+ Add Frame",
                                ButtonVariant::Primary,
                                ButtonSize::Xs,
                                None,
                            )
                            .on_click(move |_, _, cx| {
                                let mut next = frames_add.clone();
                                next.push(json!({ "uv0": [0.0, 0.0], "uv1": [1.0, 1.0] }));
                                apply_asset_patch(&eng_add, handle, json!({ "frames": next }), cx);
                            }),
                        ),
                )
                .child(frame_dots),
        );

    let inspector = div().size_full().bg(c(PANEL_BG)).child(scroll_area(
        "a2d-scroll",
        scroll_handle,
        AxisMode::Both,
        crate::ui::panel_layout::asset_property_stack()
            // Animation timing and playback properties for the clip.
            .child(ae_card(
                "a2d-props",
                "Animation2D Properties",
                Icon::Film,
                ACCENT_ANIMATION,
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(crate::ui::asset_slot::ui_asset_slot(
                        format!("a2d-{handle}-tex"),
                        "Texture",
                        texture_handle,
                        &["Texture"],
                        true,
                        engine,
                        overlay,
                        {
                            let eng = engine.clone();
                            move |new_h, cx| {
                                apply_asset_patch(
                                    &eng,
                                    handle,
                                    json!({ "textureHandle": new_h }),
                                    cx,
                                )
                            }
                        },
                    ))
                    .child(ae_float_step_row(
                        "a2d-fps",
                        "Playback FPS",
                        fps,
                        1.0,
                        1.0,
                        120.0,
                        "fps",
                        {
                            let eng = engine.clone();
                            Rc::new(move |v, cx| {
                                apply_asset_patch(&eng, handle, json!({ "fps": v }), cx)
                            })
                        },
                    ))
                    .child(ae_switch_row("a2d-loop", "Loop Playback", looping, {
                        let eng = engine.clone();
                        move |_, cx| {
                            apply_asset_patch(&eng, handle, json!({ "loop": !looping }), cx)
                        }
                    }))
                    .child(ae_int_step_row(
                        "a2d-cur",
                        "Current Frame",
                        current_frame as i64,
                        1,
                        0,
                        (frames.len().saturating_sub(1)) as i64,
                        {
                            let eng = engine.clone();
                            Rc::new(move |v, cx| {
                                apply_asset_patch(&eng, handle, json!({ "currentFrame": v }), cx)
                            })
                        },
                    ))
                    .into_any_element(),
            ))
            .child(selected_editor),
    ));

    match part {
        AssetEditorPart::Canvas => preview_pane.into_any_element(),
        AssetEditorPart::Inspector => inspector.into_any_element(),
    }
}

/// Renders the 2D animator controller state and transitions.
// 2D animator graph with state, parameter and transition panels.
pub fn render_animator_controller_2d_editor(
    handle: u64,
    data: &Value,
    engine: &Rc<RefCell<EngineBridge>>,
    overlay: &Rc<RefCell<crate::ui::overlay::OverlayState>>,
    ui_state: &Rc<RefCell<Anim2DUiState>>,
    scroll_handle: &ScrollHandle,
    part: AssetEditorPart,
) -> AnyElement {
    let default_state = json_str(data, "defaultState", "");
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

    let (sel_state, sel_param, sel_tr) = {
        let mut st = ui_state.borrow_mut();
        if !states.is_empty() && st.selected_state >= states.len() {
            st.selected_state = 0;
        }
        if !params.is_empty() && st.selected_param >= params.len() {
            st.selected_param = 0;
        }
        if !transitions.is_empty() && st.selected_transition >= transitions.len() {
            st.selected_transition = 0;
        }
        (st.selected_state, st.selected_param, st.selected_transition)
    };

    // States card rows
    let mut state_list = div().flex().flex_col().gap_1();
    for (idx, s) in states.iter().enumerate() {
        let sname = json_str(s, "name", "State");
        let anim_h = json_u64(s, "animHandle", 0);
        let is_def = sname == default_state;
        let active = idx == sel_state;
        let st_pick = ui_state.clone();
        let eng_def = engine.clone();
        let sname_def = sname.clone();
        let eng_del = engine.clone();
        let states_del = states.clone();

        state_list = state_list.child(
            div()
                .id(ElementId::Name(format!("ac2d-st-{idx}").into()))
                .h(px(26.0))
                .px_2()
                .rounded(px(RADIUS_SM))
                .bg(c(if active { SURFACE } else { PANEL_BG }))
                .border_1()
                .border_color(c(if active { ACCENT_PREFAB } else { BORDER_SUBTLE }))
                .flex()
                .items_center()
                .justify_between()
                .gap_2()
                .cursor_pointer()
                .on_click(move |_, _, cx| {
                    st_pick.borrow_mut().selected_state = idx;
                    cx.refresh_windows();
                })
                .child(
                    div()
                        .flex()
                        .items_center()
                        .gap_1p5()
                        .child(div().text_size(font_xs()).text_color(c(TEXT)).child(sname))
                        .children(if is_def {
                            Some(ui_badge("Default", None))
                        } else {
                            None
                        })
                        .child(
                            div()
                                .text_size(font_xs())
                                .text_color(c(TEXT_MUTED))
                                .child(format!("clip:{anim_h}")),
                        ),
                )
                .child(
                    div()
                        .flex()
                        .items_center()
                        .gap_1()
                        .child(
                            ui_button(
                                ElementId::Name(format!("ac2d-def-{idx}").into()),
                                "Set Default",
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
                                .id(ElementId::Name(format!("ac2d-st-del-{idx}").into()))
                                .cursor_pointer()
                                .on_mouse_down(MouseButton::Left, |_, _, cx| cx.stop_propagation())
                                .on_click(move |_, _, cx| {
                                    let mut next = states_del.clone();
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

    // Parameter rows
    let mut param_list = div().flex().flex_col().gap_1();
    for (idx, p) in params.iter().enumerate() {
        let pname = json_str(p, "name", "Param");
        let ptype = json_i64(p, "type", 0);
        let st_pick = ui_state.clone();
        let eng_del = engine.clone();
        let params_del = params.clone();
        let type_lbl = match ptype {
            0 => "Float",
            1 => "Int",
            2 => "Bool",
            3 => "Trigger",
            _ => "String",
        };
        param_list = param_list.child(
            div()
                .id(ElementId::Name(format!("ac2d-prm-{idx}").into()))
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
                    st_pick.borrow_mut().selected_param = idx;
                    cx.refresh_windows();
                })
                .child(
                    div()
                        .flex()
                        .items_center()
                        .gap_1p5()
                        .child(div().text_size(font_xs()).text_color(c(TEXT)).child(pname))
                        .child(ui_badge(type_lbl, None)),
                )
                .child(
                    div()
                        .id(ElementId::Name(format!("ac2d-prm-del-{idx}").into()))
                        .cursor_pointer()
                        .on_mouse_down(MouseButton::Left, |_, _, cx| cx.stop_propagation())
                        .on_click(move |_, _, cx| {
                            let mut next = params_del.clone();
                            if idx < next.len() {
                                next.remove(idx);
                                apply_asset_patch(&eng_del, handle, json!({ "params": next }), cx);
                            }
                        })
                        .child(lucide_icon(Icon::Trash2, 11.0, TEXT_MUTED)),
                ),
        );
    }

    // Selected param inspector
    let param_editor = if let Some(p) = params.get(sel_param) {
        let ptype = json_i64(p, "type", 0);
        let fval = json_f32(p, "floatVal", 0.0);
        let ival = json_i64(p, "intVal", 0);
        let bval = json_bool(p, "boolVal", false);
        let mut col = div().flex().flex_col().gap_1p5();
        col = col.child(ae_pill_choice_row(
            "ac2d-pt",
            "Type",
            &[("Float", 0), ("Int", 1), ("Bool", 2), ("Trig", 3)],
            ptype,
            {
                let eng = engine.clone();
                let params_c = params.clone();
                move |v, cx| {
                    let mut next = params_c.clone();
                    if let Some(obj) = next.get_mut(sel_param).and_then(|x| x.as_object_mut()) {
                        obj.insert("type".to_string(), json!(v));
                        apply_asset_patch(&eng, handle, json!({ "params": next }), cx);
                    }
                }
            },
        ));
        match ptype {
            0 => {
                let eng = engine.clone();
                let params_c = params.clone();
                col = col.child(ae_float_step_row(
                    "ac2d-pf",
                    "Default Float",
                    fval,
                    0.1,
                    -1000.0,
                    1000.0,
                    "",
                    Rc::new(move |v, cx| {
                        let mut next = params_c.clone();
                        if let Some(obj) = next.get_mut(sel_param).and_then(|x| x.as_object_mut()) {
                            obj.insert("floatVal".to_string(), json!(v));
                            apply_asset_patch(&eng, handle, json!({ "params": next }), cx);
                        }
                    }),
                ));
            }
            1 => {
                let eng = engine.clone();
                let params_c = params.clone();
                col = col.child(ae_int_step_row(
                    "ac2d-pi",
                    "Default Int",
                    ival,
                    1,
                    -1000,
                    1000,
                    Rc::new(move |v, cx| {
                        let mut next = params_c.clone();
                        if let Some(obj) = next.get_mut(sel_param).and_then(|x| x.as_object_mut()) {
                            obj.insert("intVal".to_string(), json!(v));
                            apply_asset_patch(&eng, handle, json!({ "params": next }), cx);
                        }
                    }),
                ));
            }
            _ => {
                let eng = engine.clone();
                let params_c = params.clone();
                col = col.child(ae_switch_row(
                    "ac2d-pb",
                    "Default Bool",
                    bval,
                    move |_, cx| {
                        let mut next = params_c.clone();
                        if let Some(obj) = next.get_mut(sel_param).and_then(|x| x.as_object_mut()) {
                            obj.insert("boolVal".to_string(), json!(!bval));
                            apply_asset_patch(&eng, handle, json!({ "params": next }), cx);
                        }
                    },
                ));
            }
        }
        col.into_any_element()
    } else {
        div()
            .text_size(font_xs())
            .text_color(c(TEXT_MUTED))
            .child("No parameter selected.")
            .into_any_element()
    };

    // Transitions summary + editor
    let mut tr_list = div().flex().flex_col().gap_1();
    for (idx, tr) in transitions.iter().enumerate() {
        let from = json_str(tr, "fromState", "");
        let to = json_str(tr, "toState", "");
        let dur = json_f32(tr, "duration", 0.2);
        let st_pick = ui_state.clone();
        let eng_del = engine.clone();
        let trs_del = transitions.clone();
        tr_list = tr_list.child(
            div()
                .id(ElementId::Name(format!("ac2d-tr-{idx}").into()))
                .h(px(24.0))
                .px_2()
                .rounded(px(RADIUS_SM))
                .bg(c(if idx == sel_tr { SURFACE } else { PANEL_BG }))
                .border_1()
                .border_color(c(if idx == sel_tr {
                    ACCENT_PREFAB
                } else {
                    BORDER_SUBTLE
                }))
                .flex()
                .items_center()
                .justify_between()
                .cursor_pointer()
                .on_click(move |_, _, cx| {
                    st_pick.borrow_mut().selected_transition = idx;
                    cx.refresh_windows();
                })
                .child(
                    div()
                        .text_size(font_xs())
                        .text_color(c(TEXT))
                        .child(format!("{from} -> {to} ({dur:.2}s)")),
                )
                .child(
                    div()
                        .id(ElementId::Name(format!("ac2d-tr-del-{idx}").into()))
                        .cursor_pointer()
                        .on_mouse_down(MouseButton::Left, |_, _, cx| cx.stop_propagation())
                        .on_click(move |_, _, cx| {
                            let mut next = trs_del.clone();
                            if idx < next.len() {
                                next.remove(idx);
                                apply_asset_patch(
                                    &eng_del,
                                    handle,
                                    json!({ "transitions": next }),
                                    cx,
                                );
                            }
                        })
                        .child(lucide_icon(Icon::Trash2, 11.0, TEXT_MUTED)),
                ),
        );
    }

    let tr_inspector = if let Some(tr) = transitions.get(sel_tr) {
        let has_exit = json_bool(tr, "hasExitTime", true);
        let exit_time = json_f32(tr, "exitTime", 0.9);
        let dur = json_f32(tr, "duration", 0.15);
        div()
            .flex()
            .flex_col()
            .gap_1p5()
            .child(ae_switch_row("ac2d-tr-ex", "Has Exit Time", has_exit, {
                let eng = engine.clone();
                let trs_c = transitions.clone();
                move |_, cx| {
                    let mut next = trs_c.clone();
                    if let Some(obj) = next.get_mut(sel_tr).and_then(|x| x.as_object_mut()) {
                        obj.insert("hasExitTime".to_string(), json!(!has_exit));
                        apply_asset_patch(&eng, handle, json!({ "transitions": next }), cx);
                    }
                }
            }))
            .child(ae_float_step_row(
                "ac2d-tr-et",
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
                        if let Some(obj) = next.get_mut(sel_tr).and_then(|x| x.as_object_mut()) {
                            obj.insert("exitTime".to_string(), json!(v));
                            apply_asset_patch(&eng, handle, json!({ "transitions": next }), cx);
                        }
                    })
                },
            ))
            .child(ae_float_step_row(
                "ac2d-tr-du",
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
                        if let Some(obj) = next.get_mut(sel_tr).and_then(|x| x.as_object_mut()) {
                            obj.insert("duration".to_string(), json!(v));
                            apply_asset_patch(&eng, handle, json!({ "transitions": next }), cx);
                        }
                    })
                },
            ))
            .into_any_element()
    } else {
        div()
            .text_size(font_xs())
            .text_color(c(TEXT_MUTED))
            .child("No transition selected.")
            .into_any_element()
    };

    let eng_add_st = engine.clone();
    let states_add = states.clone();
    let eng_add_prm = engine.clone();
    let params_add = params.clone();
    let eng_add_tr = engine.clone();
    let trs_add = transitions.clone();
    let states_for_tr = states.clone();

    let graph_nodes: Vec<GraphNode> = states
        .iter()
        .enumerate()
        .map(|(idx, s)| {
            let sname = json_str(s, "name", "State");
            let is_def = sname == default_state;
            GraphNode {
                id: sname,
                subtitle: format!("Clip {}", json_u64(s, "animHandle", 0)),
                pos: json_vec2(s, "editorPos", [60.0 + (idx as f32) * 185.0, 80.0]),
                is_entry: is_def,
                is_any_state: false,
                accent: if is_def {
                    ACCENT_ANIMATION
                } else {
                    ACCENT_PREFAB
                },
            }
        })
        .collect();
    let graph_edges: Vec<GraphEdge> = transitions
        .iter()
        .enumerate()
        .map(|(idx, tr)| GraphEdge {
            index: idx,
            from: json_str(tr, "fromState", ""),
            to: json_str(tr, "toState", ""),
            label: format!("{:.2}s", json_f32(tr, "duration", 0.15)),
        })
        .collect();
    let st_gn = ui_state.clone();
    let st_ge = ui_state.clone();
    let states_for_sel = states.clone();
    let eng_gm = engine.clone();
    let states_gm = states.clone();
    let eng_gc = engine.clone();
    let trs_gc = transitions.clone();
    // Interactive state graph for the animator.
    let node_graph_el = render_node_graph(
        "ac2d-ng",
        graph_nodes,
        graph_edges,
        &ui_state.borrow().graph,
        GraphCallbacks {
            on_select_node: Rc::new(move |nid, cx| {
                if let Some(i) = states_for_sel
                    .iter()
                    .position(|s| json_str(s, "name", "") == nid)
                {
                    st_gn.borrow_mut().selected_state = i;
                }
                cx.refresh_windows();
            }),
            on_select_edge: Rc::new(move |e_idx, cx| {
                st_ge.borrow_mut().selected_transition = e_idx;
                cx.refresh_windows();
            }),
            on_move_nodes: Rc::new(move |moves, cx| {
                let mut next = states_gm.clone();
                for (id, pos) in moves {
                    for s in &mut next {
                        if json_str(s, "name", "") == *id {
                            if let Some(obj) = s.as_object_mut() {
                                obj.insert("editorPos".to_string(), json!([pos[0], pos[1]]));
                            }
                        }
                    }
                }
                apply_asset_patch(&eng_gm, handle, json!({ "states": next }), cx);
            }),
            on_create_edge: Rc::new(move |from, to, cx| {
                let mut next = trs_gc.clone();
                next.push(json!({
                    "fromState": from,
                    "toState": to,
                    "hasExitTime": true,
                    "exitTime": 0.9,
                    "duration": 0.15,
                    "conditions": [],
                }));
                apply_asset_patch(&eng_gc, handle, json!({ "transitions": next }), cx);
            }),
        },
    );

    // Canvas pane containing the graph and its toolbar.
    let left_canvas = div()
        .flex_1()
        .min_w_0()
        .h_full()
        .bg(c(BG))
        .flex()
        .flex_col()
        .child(
            crate::ui::panel_layout::canvas_header()
                .child(
                    div()
                        .text_size(font_xs())
                        .text_color(c(TEXT_SECONDARY))
                        .child("2D State Machine Graph"),
                )
                .child(
                    div()
                        .flex()
                        .items_center()
                        .gap_1()
                        .child(
                            ui_button(
                                "ac2d-add-st",
                                "+ State",
                                ButtonVariant::Primary,
                                ButtonSize::Xs,
                                None,
                            )
                            .on_click(move |_, _, cx| {
                                let mut next = states_add.clone();
                                let idx = next.len();
                                next.push(json!({
                                    "name": format!("State_{idx}"),
                                    "editorPos": [60.0 + (idx as f32) * 180.0, 80.0],
                                    "animHandle": 0,
                                }));
                                apply_asset_patch(
                                    &eng_add_st,
                                    handle,
                                    json!({ "states": next }),
                                    cx,
                                );
                            }),
                        )
                        .child(
                            ui_button(
                                "ac2d-add-tr",
                                "+ Transition",
                                ButtonVariant::Secondary,
                                ButtonSize::Xs,
                                None,
                            )
                            .on_click(move |_, _, cx| {
                                if states_for_tr.len() >= 2 {
                                    let from = json_str(&states_for_tr[0], "name", "State_0");
                                    let to = json_str(&states_for_tr[1], "name", "State_1");
                                    let mut next = trs_add.clone();
                                    next.push(json!({
                                        "fromState": from,
                                        "toState": to,
                                        "hasExitTime": true,
                                        "exitTime": 0.9,
                                        "duration": 0.15,
                                        "conditions": [],
                                    }));
                                    apply_asset_patch(
                                        &eng_add_tr,
                                        handle,
                                        json!({ "transitions": next }),
                                        cx,
                                    );
                                }
                            }),
                        ),
                ),
        )
        .child(
            div()
                .flex_1()
                .min_h_0()
                .bg(c_alpha(0x000000, 0x2e))
                .child(node_graph_el),
        );

    let right_col = div().size_full().bg(c(PANEL_BG)).child(scroll_area(
        "ac2d-scroll",
        scroll_handle,
        AxisMode::Both,
        crate::ui::panel_layout::asset_property_stack()
            // State list and the controls for managing animation states.
            .child(ae_card(
                "ac2d-states",
                "States",
                Icon::Activity,
                ACCENT_ANIMATION,
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(state_list)
                    .when(sel_state < states.len(), |d| {
                        let anim_h = json_u64(&states[sel_state], "animHandle", 0);
                        let eng_s = engine.clone();
                        let st_s = states.clone();
                        d.child(crate::ui::asset_slot::ui_asset_slot(
                            format!("ac2d-{handle}-st-clip-{sel_state}"),
                            format!("State {sel_state} Clip"),
                            anim_h,
                            &["Animation2D", "Anim2D"],
                            true,
                            engine,
                            overlay,
                            move |new_h, cx| {
                                let mut next = st_s.clone();
                                if let Some(obj) =
                                    next.get_mut(sel_state).and_then(|x| x.as_object_mut())
                                {
                                    obj.insert("animHandle".to_string(), json!(new_h));
                                    apply_asset_patch(
                                        &eng_s,
                                        handle,
                                        json!({ "states": next }),
                                        cx,
                                    );
                                }
                            },
                        ))
                    })
                    .into_any_element(),
            ))
            // Values used by transition conditions.
            .child(ae_card(
                "ac2d-params",
                "Parameters",
                Icon::SlidersHorizontal,
                ACCENT_PREFAB,
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(
                        ui_button(
                            "ac2d-add-prm",
                            "+ Add Parameter",
                            ButtonVariant::Secondary,
                            ButtonSize::Xs,
                            None,
                        )
                        .on_click(move |_, _, cx| {
                            let mut next = params_add.clone();
                            next.push(json!({
                                "name": format!("Param_{}", next.len()),
                                "type": 2,
                                "boolVal": false,
                                "floatVal": 0.0,
                                "intVal": 0,
                                "strVal": "",
                            }));
                            apply_asset_patch(&eng_add_prm, handle, json!({ "params": next }), cx);
                        }),
                    )
                    .child(param_list)
                    .child(param_editor)
                    .into_any_element(),
            ))
            // Connections and conditions between animation states.
            .child(ae_card(
                "ac2d-trs",
                "Transitions",
                Icon::Activity,
                ACCENT_ANIMATION,
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(tr_list)
                    .child(tr_inspector)
                    .into_any_element(),
            )),
    ));

    match part {
        AssetEditorPart::Canvas => left_canvas.into_any_element(),
        AssetEditorPart::Inspector => right_col.into_any_element(),
    }
}
