#![allow(dead_code)]

use std::cell::RefCell;
use std::collections::HashSet;
use std::rc::Rc;

use gpui::{
    AnyElement, ElementId, InteractiveElement, MouseButton, ParentElement, ScrollHandle, Styled,
    Window, div, prelude::*, px,
};
use serde_json::{Value, json};

use crate::engine::EngineBridge;
use crate::panels::asset_editors::helpers::{
    ae_card, ae_float_step_row, ae_int_step_row, ae_kv_row, ae_pill_choice_row, ae_switch_row,
    apply_asset_patch, json_bool, json_f32, json_i64, json_str, json_u64,
};
use crate::panels::asset_editors::preview_3d::{AssetPreviewState, render_asset_preview_3d};
use crate::ui::canvases::anim_timeline::{
    AnimTimelineCallbacks, AnimTimelineState, TimelineMarker, TimelineMarkerKind,
    render_anim_timeline,
};
use crate::ui::controls::{ButtonSize, ButtonVariant, ui_button};
use crate::ui::icons::{Icon, lucide_icon};
use crate::ui::scrollbar::{AxisMode, scroll_area};
use crate::ui::theme::{
    ACCENT_ANIMATION, ACCENT_AUDIO, ACCENT_MESH, ACCENT_PREFAB, BORDER_SUBTLE, PANEL_BG,
    RADIUS_SM, SURFACE, TEXT, TEXT_MUTED, TEXT_SECONDARY, c, font_xs,
};

pub struct SkeletalUiState {
    pub selected_joint: Option<i64>,
    pub selected_socket: usize,
    pub selected_event: usize,
    pub selected_notify: usize,
    pub body_parts_mask: HashSet<i64>,
    pub montage_tab: usize,
    pub timeline: Rc<RefCell<AnimTimelineState>>,
}

impl Default for SkeletalUiState {
    fn default() -> Self {
        Self {
            selected_joint: None,
            selected_socket: 0,
            selected_event: 0,
            selected_notify: 0,
            body_parts_mask: HashSet::new(),
            montage_tab: 0,
            timeline: Rc::new(RefCell::new(AnimTimelineState::default())),
        }
    }
}

fn json_vec3(v: &Value, key: &str, default: [f32; 3]) -> [f32; 3] {
    v.get(key)
        .and_then(|x| x.as_array())
        .map(|a| {
            [
                a.first().and_then(|x| x.as_f64()).unwrap_or(default[0] as f64) as f32,
                a.get(1).and_then(|x| x.as_f64()).unwrap_or(default[1] as f64) as f32,
                a.get(2).and_then(|x| x.as_f64()).unwrap_or(default[2] as f64) as f32,
            ]
        })
        .unwrap_or(default)
}

fn render_joint_tree(
    joints: &[Value],
    ui_state: &Rc<RefCell<SkeletalUiState>>,
    highlight_animated: bool,
) -> AnyElement {
    if joints.is_empty() {
        return div()
            .text_size(font_xs())
            .text_color(c(TEXT_MUTED))
            .child("No joints found in skeleton.")
            .into_any_element();
    }
    let sel_joint = ui_state.borrow().selected_joint;
    let mut rows = div().flex().flex_col().gap_0p5();
    for (idx, j) in joints.iter().enumerate() {
        let jid = json_i64(j, "id", idx as i64);
        let jname = json_str(j, "name", "Bone");
        let parent_id = json_i64(j, "parentId", -1);
        let animated = json_bool(j, "animated", false);
        let depth = if parent_id < 0 { 0usize } else { 1usize };
        let active = sel_joint == Some(jid);
        let st_pick = ui_state.clone();

        rows = rows.child(
            div()
                .id(ElementId::Name(format!("skel-j-{jid}").into()))
                .h(px(22.0))
                .pl(px(8.0 + depth as f32 * 10.0))
                .pr_2()
                .rounded(px(RADIUS_SM))
                .bg(c(if active { SURFACE } else { PANEL_BG }))
                .border_1()
                .border_color(c(if active { ACCENT_PREFAB } else { BORDER_SUBTLE }))
                .flex()
                .items_center()
                .justify_between()
                .cursor_pointer()
                .on_click(move |_, _, cx| {
                    st_pick.borrow_mut().selected_joint = Some(jid);
                    cx.refresh_windows();
                })
                .child(
                    div()
                        .flex()
                        .items_center()
                        .gap_1p5()
                        .child(
                            div()
                                .w(px(6.0))
                                .h(px(6.0))
                                .rounded(px(99.0))
                                .bg(c(if highlight_animated && animated {
                                    0x22c55e
                                } else {
                                    TEXT_MUTED
                                })),
                        )
                        .child(
                            div()
                                .text_size(font_xs())
                                .text_color(c(if highlight_animated && animated {
                                    0x86efac
                                } else if active {
                                    TEXT
                                } else {
                                    TEXT_SECONDARY
                                }))
                                .child(jname),
                        ),
                )
                .child(
                    div()
                        .text_size(font_xs())
                        .text_color(c(TEXT_MUTED))
                        .child(format!("#{jid} (p:{parent_id})")),
                ),
        );
    }
    rows.into_any_element()
}

pub fn render_skeletal_mesh_editor(
    handle: u64,
    data: &Value,
    engine: &Rc<RefCell<EngineBridge>>,
    overlay: &Rc<RefCell<crate::ui::overlay::OverlayState>>,
    preview_state: &Rc<RefCell<AssetPreviewState>>,
    ui_state: &Rc<RefCell<SkeletalUiState>>,
    scroll_handle: &ScrollHandle,
    window: &Window,
) -> AnyElement {
    let skel_h = json_u64(data, "skeletonHandle", 0);
    let anim_h = json_u64(data, "animatorHandle", 0);
    let lod_cnt = json_u64(data, "lodCount", 1);
    let verts = json_u64(data, "totalVertices", 0);
    let tris = json_u64(data, "totalTriangles", 0);
    let wireframe = json_bool(data, "wireframe", false);
    let joints: Vec<Value> = data
        .get("joints")
        .and_then(|v| v.as_array())
        .cloned()
        .unwrap_or_default();

    let preview = div().flex_1().min_w_0().h_full().p_2().child(render_asset_preview_3d(
        "smesh-prev",
        handle,
        engine,
        preview_state,
        window,
    ));

    let right = div()
        .w(px(330.0))
        .flex_shrink_0()
        .h_full()
        .border_l_1()
        .border_color(c(BORDER_SUBTLE))
        .child(scroll_area(
            "skm-scroll",
            scroll_handle,
            AxisMode::Both,
            div()
                .p_3()
                .flex()
                .flex_col()
                .gap_2()
                .child(ae_card(
                    "skm-summary",
                    "Skeletal Mesh",
                    Icon::Package,
                    ACCENT_MESH,
                    div()
                        .flex()
                        .flex_col()
                        .gap_1p5()
                        .child(crate::ui::asset_slot::ui_asset_slot(
                            format!("skm-{handle}-skel"),
                            "Skeleton",
                            skel_h,
                            &["Skeleton"],
                            true,
                            engine,
                            overlay,
                            {
                                let eng = engine.clone();
                                move |new_h, cx| apply_asset_patch(&eng, handle, json!({ "skeletonHandle": new_h }), cx)
                            },
                        ))
                        .child(crate::ui::asset_slot::ui_asset_slot(
                            format!("skm-{handle}-anim"),
                            "Animator",
                            anim_h,
                            &["AnimatorController", "LocomotionController"],
                            true,
                            engine,
                            overlay,
                            {
                                let eng = engine.clone();
                                move |new_h, cx| apply_asset_patch(&eng, handle, json!({ "animatorHandle": new_h }), cx)
                            },
                        ))
                        .child(ae_kv_row("LODs", format!("{lod_cnt}")))
                        .child(ae_kv_row("Vertices", format!("{verts}")))
                        .child(ae_kv_row("Triangles", format!("{tris}")))
                        .child(ae_switch_row("skm-wf", "Wireframe Preview", wireframe, {
                            let eng = engine.clone();
                            move |_, cx| {
                                apply_asset_patch(&eng, handle, json!({ "wireframe": !wireframe }), cx);
                            }
                        }))
                        .into_any_element(),
                ))
                .child(ae_card(
                    "skm-joints",
                    "Rig Hierarchy",
                    Icon::Layers,
                    ACCENT_ANIMATION,
                    render_joint_tree(&joints, ui_state, false),
                )),
        ));

    div()
        .size_full()
        .flex()
        .flex_row()
        .child(preview)
        .child(right)
        .into_any_element()
}

pub fn render_skeleton_editor(
    handle: u64,
    data: &Value,
    engine: &Rc<RefCell<EngineBridge>>,
    overlay: &Rc<RefCell<crate::ui::overlay::OverlayState>>,
    preview_state: &Rc<RefCell<AssetPreviewState>>,
    ui_state: &Rc<RefCell<SkeletalUiState>>,
    scroll_handle: &ScrollHandle,
    window: &Window,
) -> AnyElement {
    let _ = overlay;
    let joints: Vec<Value> = data
        .get("joints")
        .and_then(|v| v.as_array())
        .cloned()
        .unwrap_or_default();
    let sockets: Vec<Value> = data
        .get("sockets")
        .and_then(|v| v.as_array())
        .cloned()
        .unwrap_or_default();

    let sel_sock = {
        let mut st = ui_state.borrow_mut();
        if !sockets.is_empty() && st.selected_socket >= sockets.len() {
            st.selected_socket = 0;
        }
        st.selected_socket
    };

    let mut socket_rows = div().flex().flex_col().gap_1();
    for (idx, sock) in sockets.iter().enumerate() {
        let sname = json_str(sock, "name", "Socket");
        let jid = json_i64(sock, "parentJointId", -1);
        let active = idx == sel_sock;
        let st_pick = ui_state.clone();
        let eng_del = engine.clone();
        let socks_del = sockets.clone();
        socket_rows = socket_rows.child(
            div()
                .id(ElementId::Name(format!("skel-sock-{idx}").into()))
                .h(px(24.0))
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
                    st_pick.borrow_mut().selected_socket = idx;
                    cx.refresh_windows();
                })
                .child(
                    div()
                        .text_size(font_xs())
                        .text_color(c(TEXT))
                        .child(format!("{sname} (joint #{jid})")),
                )
                .child(
                    div()
                        .id(ElementId::Name(format!("skel-sock-del-{idx}").into()))
                        .cursor_pointer()
                        .on_mouse_down(MouseButton::Left, |_, _, cx| cx.stop_propagation())
                        .on_click(move |_, _, cx| {
                            let mut next = socks_del.clone();
                            if idx < next.len() {
                                next.remove(idx);
                                apply_asset_patch(&eng_del, handle, json!({ "sockets": next }), cx);
                            }
                        })
                        .child(lucide_icon(Icon::Trash2, 11.0, TEXT_MUTED)),
                ),
        );
    }

    let sock_editor = if let Some(sock) = sockets.get(sel_sock) {
        let pos = json_vec3(sock, "position", [0.0, 0.0, 0.0]);
        let rot = json_vec3(sock, "rotation", [0.0, 0.0, 0.0]);
        let parent_id = json_i64(sock, "parentJointId", 0);
        let mut col = div().flex().flex_col().gap_1();
        col = col.child(ae_int_step_row(
            "sk-pj",
            "Parent Joint ID",
            parent_id,
            1,
            -1,
            (joints.len() as i64).saturating_sub(1).max(0),
            {
                let eng = engine.clone();
                let socks_c = sockets.clone();
                Rc::new(move |v, cx| {
                    let mut next = socks_c.clone();
                    if let Some(obj) = next.get_mut(sel_sock).and_then(|x| x.as_object_mut()) {
                        obj.insert("parentJointId".to_string(), json!(v));
                        apply_asset_patch(&eng, handle, json!({ "sockets": next }), cx);
                    }
                })
            },
        ));
        for (axis_i, (lbl, id)) in [("Pos X", "sk-px"), ("Pos Y", "sk-py"), ("Pos Z", "sk-pz")]
            .into_iter()
            .enumerate()
        {
            let eng = engine.clone();
            let socks_c = sockets.clone();
            col = col.child(ae_float_step_row(
                id,
                lbl,
                pos[axis_i],
                0.05,
                -100.0,
                100.0,
                "m",
                Rc::new(move |v, cx| {
                    let mut next = socks_c.clone();
                    if let Some(obj) = next.get_mut(sel_sock).and_then(|x| x.as_object_mut()) {
                        let mut p = pos;
                        p[axis_i] = v;
                        obj.insert("position".to_string(), json!(p));
                        apply_asset_patch(&eng, handle, json!({ "sockets": next }), cx);
                    }
                }),
            ));
        }
        for (axis_i, (lbl, id)) in [("Rot X", "sk-rx"), ("Rot Y", "sk-ry"), ("Rot Z", "sk-rz")]
            .into_iter()
            .enumerate()
        {
            let eng = engine.clone();
            let socks_c = sockets.clone();
            col = col.child(ae_float_step_row(
                id,
                lbl,
                rot[axis_i],
                5.0,
                -360.0,
                360.0,
                "deg",
                Rc::new(move |v, cx| {
                    let mut next = socks_c.clone();
                    if let Some(obj) = next.get_mut(sel_sock).and_then(|x| x.as_object_mut()) {
                        let mut r = rot;
                        r[axis_i] = v;
                        obj.insert("rotation".to_string(), json!(r));
                        apply_asset_patch(&eng, handle, json!({ "sockets": next }), cx);
                    }
                }),
            ));
        }
        col.into_any_element()
    } else {
        div()
            .text_size(font_xs())
            .text_color(c(TEXT_MUTED))
            .child("Select or add a socket to edit transform.")
            .into_any_element()
    };

    let eng_add = engine.clone();
    let socks_add = sockets.clone();
    let sel_j_default = ui_state.borrow().selected_joint.unwrap_or(0).max(0);

    let preview = div().flex_1().min_w_0().h_full().p_2().child(render_asset_preview_3d(
        "skel-prev",
        handle,
        engine,
        preview_state,
        window,
    ));

    let right = div()
        .w(px(340.0))
        .flex_shrink_0()
        .h_full()
        .border_l_1()
        .border_color(c(BORDER_SUBTLE))
        .child(scroll_area(
            "skel-scroll",
            scroll_handle,
            AxisMode::Both,
            div()
                .p_3()
                .flex()
                .flex_col()
                .gap_2()
                .child(ae_card(
                    "skel-bones",
                    "Skeleton Hierarchy",
                    Icon::Layers,
                    ACCENT_ANIMATION,
                    render_joint_tree(&joints, ui_state, false),
                ))
                .child(ae_card(
                    "skel-sockets",
                    "Sockets",
                    Icon::Crosshair,
                    ACCENT_PREFAB,
                    div()
                        .flex()
                        .flex_col()
                        .gap_1p5()
                        .child(
                            ui_button("skel-add-sock", "+ Add Socket", ButtonVariant::Primary, ButtonSize::Xs, None)
                                .on_click(move |_, _, cx| {
                                    let mut next = socks_add.clone();
                                    let idx = next.len();
                                    next.push(json!({
                                        "name": format!("Socket_{idx}"),
                                        "parentJointId": sel_j_default,
                                        "position": [0.0, 0.0, 0.0],
                                        "rotation": [0.0, 0.0, 0.0],
                                        "scale": [1.0, 1.0, 1.0],
                                    }));
                                    apply_asset_patch(&eng_add, handle, json!({ "sockets": next }), cx);
                                }),
                        )
                        .child(socket_rows)
                        .child(sock_editor)
                        .into_any_element(),
                )),
        ));

    div()
        .size_full()
        .flex()
        .flex_row()
        .child(preview)
        .child(right)
        .into_any_element()
}

pub fn render_skeletal_animation_editor(
    handle: u64,
    data: &Value,
    engine: &Rc<RefCell<EngineBridge>>,
    overlay: &Rc<RefCell<crate::ui::overlay::OverlayState>>,
    preview_state: &Rc<RefCell<AssetPreviewState>>,
    ui_state: &Rc<RefCell<SkeletalUiState>>,
    scroll_handle: &ScrollHandle,
    window: &Window,
) -> AnyElement {
    let duration = json_f32(data, "duration", 1.0).max(0.05);
    let tps = json_f32(data, "ticksPerSeconds", 30.0);
    let root_motion = json_bool(data, "rootMotion", false);
    let in_place = json_bool(data, "inPlace", false);
    let anim_time = json_f32(data, "animTime", 0.0);
    let playing = json_bool(data, "animPlaying", false);
    let looping = json_bool(data, "animLoop", true);
    let speed = json_f32(data, "animSpeed", 1.0);
    let joints: Vec<Value> = data
        .get("joints")
        .and_then(|v| v.as_array())
        .cloned()
        .unwrap_or_default();
    let events: Vec<Value> = data
        .get("events")
        .and_then(|v| v.as_array())
        .cloned()
        .unwrap_or_default();

    let sel_ev = {
        let mut st = ui_state.borrow_mut();
        if !events.is_empty() && st.selected_event >= events.len() {
            st.selected_event = 0;
        }
        st.selected_event
    };

    let markers: Vec<TimelineMarker> = events
        .iter()
        .enumerate()
        .map(|(i, ev)| TimelineMarker {
            index: i,
            time: json_f32(ev, "time", 0.0),
            label: json_str(ev, "name", "Event"),
            kind: TimelineMarkerKind::EventDiamond,
            has_audio: json_u64(ev, "audioHandle", 0) != 0,
        })
        .collect();

    let eng_tl = engine.clone();
    let eng_play = engine.clone();
    let eng_stop = engine.clone();
    let eng_loop = engine.clone();
    let eng_spd = engine.clone();
    let eng_mv = engine.clone();
    let events_mv = events.clone();
    let st_sel = ui_state.clone();

    let timeline = render_anim_timeline(
        "ska-tl",
        anim_time,
        duration,
        playing,
        looping,
        speed,
        markers,
        &ui_state.borrow().timeline,
        AnimTimelineCallbacks {
            on_scrub: Rc::new(move |t, cx| {
                apply_asset_patch(&eng_tl, handle, json!({ "animTime": t }), cx);
            }),
            on_toggle_play: Rc::new(move |cx| {
                apply_asset_patch(&eng_play, handle, json!({ "animPlaying": !playing }), cx);
            }),
            on_stop: Rc::new(move |cx| {
                apply_asset_patch(&eng_stop, handle, json!({ "animPlaying": false, "animTime": 0.0 }), cx);
            }),
            on_toggle_loop: Rc::new(move |cx| {
                apply_asset_patch(&eng_loop, handle, json!({ "animLoop": !looping }), cx);
            }),
            on_step_speed: Rc::new(move |ns, cx| {
                apply_asset_patch(&eng_spd, handle, json!({ "animSpeed": ns }), cx);
            }),
            on_select_marker: Rc::new(move |idx, cx| {
                st_sel.borrow_mut().selected_event = idx;
                cx.refresh_windows();
            }),
            on_move_marker: Rc::new(move |idx, nt, cx| {
                let mut next = events_mv.clone();
                if let Some(obj) = next.get_mut(idx).and_then(|x| x.as_object_mut()) {
                    obj.insert("time".to_string(), json!(nt));
                    apply_asset_patch(&eng_mv, handle, json!({ "events": next }), cx);
                }
            }),
        },
    );

    let eng_add_ev = engine.clone();
    let events_add = events.clone();

    let left_col = div()
        .flex_1()
        .min_w_0()
        .h_full()
        .flex()
        .flex_col()
        .child(div().flex_1().min_h_0().p_2().child(render_asset_preview_3d(
            "ska-prev",
            handle,
            engine,
            preview_state,
            window,
        )))
        .child(timeline);

    let mut ev_list = div().flex().flex_col().gap_1();
    for (idx, ev) in events.iter().enumerate() {
        let ename = json_str(ev, "name", "Event");
        let etime = json_f32(ev, "time", 0.0);
        let st_p = ui_state.clone();
        let eng_del = engine.clone();
        let ev_del = events.clone();
        ev_list = ev_list.child(
            div()
                .id(ElementId::Name(format!("ska-ev-{idx}").into()))
                .h(px(24.0))
                .px_2()
                .rounded(px(RADIUS_SM))
                .bg(c(if idx == sel_ev { SURFACE } else { PANEL_BG }))
                .border_1()
                .border_color(c(if idx == sel_ev { ACCENT_PREFAB } else { BORDER_SUBTLE }))
                .flex()
                .items_center()
                .justify_between()
                .cursor_pointer()
                .on_click(move |_, _, cx| {
                    st_p.borrow_mut().selected_event = idx;
                    cx.refresh_windows();
                })
                .child(
                    div()
                        .text_size(font_xs())
                        .text_color(c(TEXT))
                        .child(format!("{ename} @ {etime:.2}s")),
                )
                .child(
                    div()
                        .id(ElementId::Name(format!("ska-ev-del-{idx}").into()))
                        .cursor_pointer()
                        .on_mouse_down(MouseButton::Left, |_, _, cx| cx.stop_propagation())
                        .on_click(move |_, _, cx| {
                            let mut next = ev_del.clone();
                            if idx < next.len() {
                                next.remove(idx);
                                apply_asset_patch(&eng_del, handle, json!({ "events": next }), cx);
                            }
                        })
                        .child(lucide_icon(Icon::Trash2, 11.0, TEXT_MUTED)),
                ),
        );
    }

    let right_col = div()
        .w(px(340.0))
        .flex_shrink_0()
        .h_full()
        .border_l_1()
        .border_color(c(BORDER_SUBTLE))
        .child(scroll_area(
            "ska-scroll",
            scroll_handle,
            AxisMode::Both,
            div()
                .p_3()
                .flex()
                .flex_col()
                .gap_2()
                .child(ae_card(
                    "ska-props",
                    "Skeletal Animation",
                    Icon::Film,
                    ACCENT_ANIMATION,
                    div()
                        .flex()
                        .flex_col()
                        .gap_1p5()
                        .child(ae_kv_row("Duration", format!("{duration:.3} s")))
                        .child(ae_kv_row("Ticks / Sec", format!("{tps:.1}")))
                        .child(ae_switch_row("ska-rm", "Root Motion", root_motion, {
                            let eng = engine.clone();
                            move |_, cx| apply_asset_patch(&eng, handle, json!({ "rootMotion": !root_motion }), cx)
                        }))
                        .child(ae_switch_row("ska-ip", "In Place", in_place, {
                            let eng = engine.clone();
                            move |_, cx| apply_asset_patch(&eng, handle, json!({ "inPlace": !in_place }), cx)
                        }))
                        .into_any_element(),
                ))
                .child(ae_card(
                    "ska-events",
                    "Animation Events",
                    Icon::Volume2,
                    ACCENT_AUDIO,
                    div()
                        .flex()
                        .flex_col()
                        .gap_1p5()
                        .child(
                            ui_button("ska-add-ev", "+ Add Event @ Playhead", ButtonVariant::Primary, ButtonSize::Xs, None)
                                .on_click(move |_, _, cx| {
                                    let mut next = events_add.clone();
                                    next.push(json!({
                                        "time": anim_time,
                                        "name": format!("Event_{}", next.len()),
                                        "action": "",
                                        "audioHandle": 0,
                                    }));
                                    apply_asset_patch(&eng_add_ev, handle, json!({ "events": next }), cx);
                                }),
                        )
                        .child(ev_list)
                        .when(sel_ev < events.len(), |d| {
                            let audio_h = json_u64(&events[sel_ev], "audioHandle", 0);
                            let eng_au = engine.clone();
                            let ev_au = events.clone();
                            d.child(crate::ui::asset_slot::ui_asset_slot(
                                format!("ska-{handle}-ev-aud-{sel_ev}"),
                                format!("Event {sel_ev} Audio"),
                                audio_h,
                                &["Audio", "SoundCue"],
                                true,
                                engine,
                                overlay,
                                move |new_h, cx| {
                                    let mut next = ev_au.clone();
                                    if let Some(obj) = next.get_mut(sel_ev).and_then(|x| x.as_object_mut()) {
                                        obj.insert("audioHandle".to_string(), json!(new_h));
                                        apply_asset_patch(&eng_au, handle, json!({ "events": next }), cx);
                                    }
                                },
                            ))
                        })
                        .into_any_element(),
                ))
                .child(ae_card(
                    "ska-channels",
                    "Animated Bone Channels",
                    Icon::Layers,
                    ACCENT_ANIMATION,
                    render_joint_tree(&joints, ui_state, true),
                )),
        ));

    div()
        .size_full()
        .flex()
        .flex_row()
        .child(left_col)
        .child(right_col)
        .into_any_element()
}

pub fn render_animation_montage_editor(
    handle: u64,
    data: &Value,
    engine: &Rc<RefCell<EngineBridge>>,
    overlay: &Rc<RefCell<crate::ui::overlay::OverlayState>>,
    preview_state: &Rc<RefCell<AssetPreviewState>>,
    ui_state: &Rc<RefCell<SkeletalUiState>>,
    scroll_handle: &ScrollHandle,
    window: &Window,
) -> AnyElement {
    let anim_h = json_u64(data, "animationHandle", 0);
    let skel_h = json_u64(data, "skeletonHandle", 0);
    let duration = json_f32(data, "duration", 1.0).max(0.05);
    let anim_time = json_f32(data, "animTime", 0.0);
    let playing = json_bool(data, "animPlaying", false);
    let looping = json_bool(data, "animLoop", true);
    let speed = json_f32(data, "animSpeed", 1.0);
    let notifies: Vec<Value> = data
        .get("notifies")
        .and_then(|v| v.as_array())
        .cloned()
        .unwrap_or_default();
    let masked: HashSet<i64> = data
        .get("maskedJoints")
        .and_then(|v| v.as_array())
        .map(|a| a.iter().filter_map(|x| x.as_i64()).collect())
        .unwrap_or_default();
    let joints: Vec<Value> = data
        .get("joints")
        .and_then(|v| v.as_array())
        .cloned()
        .unwrap_or_default();

    let (tab, sel_notif) = {
        let mut st = ui_state.borrow_mut();
        if !notifies.is_empty() && st.selected_notify >= notifies.len() {
            st.selected_notify = 0;
        }
        (st.montage_tab, st.selected_notify)
    };

    let markers: Vec<TimelineMarker> = notifies
        .iter()
        .enumerate()
        .map(|(i, n)| TimelineMarker {
            index: i,
            time: json_f32(n, "timestep", 0.0),
            label: json_str(n, "name", "Notify"),
            kind: TimelineMarkerKind::NotifyCircle,
            has_audio: json_u64(n, "audioHandle", 0) != 0,
        })
        .collect();

    let eng_tl = engine.clone();
    let eng_play = engine.clone();
    let eng_stop = engine.clone();
    let eng_loop = engine.clone();
    let eng_spd = engine.clone();
    let eng_mv = engine.clone();
    let notifies_mv = notifies.clone();
    let st_sel = ui_state.clone();

    let timeline = render_anim_timeline(
        "mont-tl",
        anim_time,
        duration,
        playing,
        looping,
        speed,
        markers,
        &ui_state.borrow().timeline,
        AnimTimelineCallbacks {
            on_scrub: Rc::new(move |t, cx| {
                apply_asset_patch(&eng_tl, handle, json!({ "animTime": t }), cx);
            }),
            on_toggle_play: Rc::new(move |cx| {
                apply_asset_patch(&eng_play, handle, json!({ "animPlaying": !playing }), cx);
            }),
            on_stop: Rc::new(move |cx| {
                apply_asset_patch(&eng_stop, handle, json!({ "animPlaying": false, "animTime": 0.0 }), cx);
            }),
            on_toggle_loop: Rc::new(move |cx| {
                apply_asset_patch(&eng_loop, handle, json!({ "animLoop": !looping }), cx);
            }),
            on_step_speed: Rc::new(move |ns, cx| {
                apply_asset_patch(&eng_spd, handle, json!({ "animSpeed": ns }), cx);
            }),
            on_select_marker: Rc::new(move |idx, cx| {
                st_sel.borrow_mut().selected_notify = idx;
                cx.refresh_windows();
            }),
            on_move_marker: Rc::new(move |idx, nt, cx| {
                let mut next = notifies_mv.clone();
                if let Some(obj) = next.get_mut(idx).and_then(|x| x.as_object_mut()) {
                    obj.insert("timestep".to_string(), json!(nt));
                    apply_asset_patch(&eng_mv, handle, json!({ "notifies": next }), cx);
                }
            }),
        },
    );

    let tab_body: AnyElement = match tab {
        0 => ae_card(
            "mont-settings",
            "Montage Settings",
            Icon::SlidersHorizontal,
            ACCENT_ANIMATION,
            div()
                .flex()
                .flex_col()
                .gap_1p5()
                .child(crate::ui::asset_slot::ui_asset_slot(
                    format!("mont-{handle}-clip"),
                    "Animation Clip",
                    anim_h,
                    &["SkeletalAnimation"],
                    true,
                    engine,
                    overlay,
                    {
                        let eng = engine.clone();
                        move |new_h, cx| apply_asset_patch(&eng, handle, json!({ "animationHandle": new_h }), cx)
                    },
                ))
                .child(crate::ui::asset_slot::ui_asset_slot(
                    format!("mont-{handle}-skel"),
                    "Skeleton",
                    skel_h,
                    &["Skeleton"],
                    true,
                    engine,
                    overlay,
                    {
                        let eng = engine.clone();
                        move |new_h, cx| apply_asset_patch(&eng, handle, json!({ "skeletonHandle": new_h }), cx)
                    },
                ))
                .child(ae_kv_row("Masked Joints", format!("{}", masked.len())))
                .child(ae_kv_row("Notifies", format!("{}", notifies.len())))
                .into_any_element(),
        ),
        1 => {
            let eng_add = engine.clone();
            let notifies_add = notifies.clone();
            let mut n_list = div().flex().flex_col().gap_1();
            for (idx, n) in notifies.iter().enumerate() {
                let nname = json_str(n, "name", "Notify");
                let ts = json_f32(n, "timestep", 0.0);
                let eng_del = engine.clone();
                let n_del = notifies.clone();
                let st_p = ui_state.clone();
                n_list = n_list.child(
                    div()
                        .id(ElementId::Name(format!("mont-n-{idx}").into()))
                        .h(px(24.0))
                        .px_2()
                        .rounded(px(RADIUS_SM))
                        .bg(c(if idx == sel_notif { SURFACE } else { PANEL_BG }))
                        .border_1()
                        .border_color(c(if idx == sel_notif { ACCENT_PREFAB } else { BORDER_SUBTLE }))
                        .flex()
                        .items_center()
                        .justify_between()
                        .cursor_pointer()
                        .on_click(move |_, _, cx| {
                            st_p.borrow_mut().selected_notify = idx;
                            cx.refresh_windows();
                        })
                        .child(div().text_size(font_xs()).text_color(c(TEXT)).child(format!("{nname} @ {ts:.2}s")))
                        .child(
                            div()
                                .id(ElementId::Name(format!("mont-n-del-{idx}").into()))
                                .cursor_pointer()
                                .on_mouse_down(MouseButton::Left, |_, _, cx| cx.stop_propagation())
                                .on_click(move |_, _, cx| {
                                    let mut next = n_del.clone();
                                    if idx < next.len() {
                                        next.remove(idx);
                                        apply_asset_patch(&eng_del, handle, json!({ "notifies": next }), cx);
                                    }
                                })
                                .child(lucide_icon(Icon::Trash2, 11.0, TEXT_MUTED)),
                        ),
                );
            }
            ae_card(
                "mont-callbacks",
                "Montage Notifies",
                Icon::Volume2,
                ACCENT_AUDIO,
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(
                        ui_button("mont-add-n", "+ Add Notify @ Playhead", ButtonVariant::Primary, ButtonSize::Xs, None)
                            .on_click(move |_, _, cx| {
                                let mut next = notifies_add.clone();
                                next.push(json!({
                                    "timestep": anim_time,
                                    "name": format!("Notify_{}", next.len()),
                                    "actionType": 0,
                                    "audioHandle": 0,
                                }));
                                apply_asset_patch(&eng_add, handle, json!({ "notifies": next }), cx);
                            }),
                    )
                    .child(n_list)
                    .when(sel_notif < notifies.len(), |d| {
                        let audio_h = json_u64(&notifies[sel_notif], "audioHandle", 0);
                        let eng_au = engine.clone();
                        let n_au = notifies.clone();
                        d.child(crate::ui::asset_slot::ui_asset_slot(
                            format!("mont-{handle}-ntf-aud-{sel_notif}"),
                            format!("Notify {sel_notif} Audio"),
                            audio_h,
                            &["Audio", "SoundCue"],
                            true,
                            engine,
                            overlay,
                            move |new_h, cx| {
                                let mut next = n_au.clone();
                                if let Some(obj) = next.get_mut(sel_notif).and_then(|x| x.as_object_mut()) {
                                    obj.insert("audioHandle".to_string(), json!(new_h));
                                    apply_asset_patch(&eng_au, handle, json!({ "notifies": next }), cx);
                                }
                            },
                        ))
                    })
                    .into_any_element(),
            )
        }
        _ => {
            let mut bp_rows = div().flex().flex_col().gap_1();
            for j in &joints {
                let jid = json_i64(j, "id", 0);
                let jname = json_str(j, "name", "Bone");
                let is_masked = masked.contains(&jid);
                let eng_t = engine.clone();
                let masked_c = masked.clone();
                bp_rows = bp_rows.child(ae_switch_row(
                    ElementId::Name(format!("mont-bp-{jid}").into()),
                    jname,
                    is_masked,
                    move |_, cx| {
                        let mut next: HashSet<i64> = masked_c.clone();
                        if next.contains(&jid) {
                            next.remove(&jid);
                        } else {
                            next.insert(jid);
                        }
                        let mut arr: Vec<i64> = next.into_iter().collect();
                        arr.sort_unstable();
                        apply_asset_patch(&eng_t, handle, json!({ "maskedJoints": arr }), cx);
                    },
                ));
            }
            ae_card(
                "mont-bodyparts",
                "Body Parts Mask",
                Icon::Layers,
                ACCENT_PREFAB,
                bp_rows.into_any_element(),
            )
        }
    };

    let st_t = ui_state.clone();
    let left_col = div()
        .flex_1()
        .min_w_0()
        .h_full()
        .flex()
        .flex_col()
        .child(div().flex_1().min_h_0().p_2().child(render_asset_preview_3d(
            "mont-prev",
            handle,
            engine,
            preview_state,
            window,
        )))
        .child(timeline);

    let right_col = div()
        .w(px(340.0))
        .flex_shrink_0()
        .h_full()
        .border_l_1()
        .border_color(c(BORDER_SUBTLE))
        .child(scroll_area(
            "mont-scroll",
            scroll_handle,
            AxisMode::Both,
            div()
                .p_3()
                .flex()
                .flex_col()
                .gap_2()
                .child(ae_pill_choice_row(
                    "mont-tabs",
                    "Section",
                    &[("Settings", 0), ("Callbacks", 1), ("Body Parts", 2)],
                    tab as i64,
                    move |v, cx| {
                        st_t.borrow_mut().montage_tab = v.max(0) as usize;
                        cx.refresh_windows();
                    },
                ))
                .child(tab_body),
        ));

    div()
        .size_full()
        .flex()
        .flex_row()
        .child(left_col)
        .child(right_col)
        .into_any_element()
}
