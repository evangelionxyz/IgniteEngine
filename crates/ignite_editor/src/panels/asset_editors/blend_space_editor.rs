#![allow(dead_code)]

//! Blend-space asset editing and point manipulation.

use std::cell::RefCell;
use std::rc::Rc;

use gpui::{
    AnyElement, ElementId, InteractiveElement, MouseButton, ParentElement, ScrollHandle, Styled,
    Window, div, prelude::*, px,
};
use serde_json::{Value, json};

use crate::engine::EngineBridge;
use crate::panels::asset_editors::AssetEditorPart;
use crate::panels::asset_editors::helpers::{
    ae_card, ae_float_step_row, ae_int_step_row, ae_kv_row, ae_pill_choice_row, ae_switch_row,
    apply_asset_patch, json_bool, json_f32, json_i64, json_str, json_u64, json_vec2,
};
use crate::panels::asset_editors::preview_3d::{AssetPreviewState, render_asset_preview_3d};
use crate::ui::canvases::blend_space_canvas::{
    BlendSamplePoint, BlendSpaceCallbacks, BlendSpaceCanvasState, render_blend_space_canvas,
};
use crate::ui::controls::{ButtonSize, ButtonVariant, ui_button};
use crate::ui::icons::{Icon, lucide_icon};
use crate::ui::scrollbar::{AxisMode, scroll_area};
use crate::ui::theme::{
    ACCENT_ANIMATION, ACCENT_PREFAB, BORDER_SUBTLE, PANEL_BG, RADIUS_SM, SURFACE, TEXT, TEXT_MUTED,
    c, font_xs,
};

/// Transient selection and canvas state for a blend-space editor.
pub struct BlendSpaceUiState {
    pub canvas: Rc<RefCell<BlendSpaceCanvasState>>,
    pub selected_sample: usize,
}

impl Default for BlendSpaceUiState {
    fn default() -> Self {
        Self {
            canvas: Rc::new(RefCell::new(BlendSpaceCanvasState::default())),
            selected_sample: 0,
        }
    }
}

/// Renders blend-space axes, sample configuration, and interactive canvas.
// Blend space canvas and sample property list.
pub fn render_blend_space_editor(
    handle: u64,
    data: &Value,
    engine: &Rc<RefCell<EngineBridge>>,
    overlay: &Rc<RefCell<crate::ui::overlay::OverlayState>>,
    preview_state: &Rc<RefCell<AssetPreviewState>>,
    ui_state: &Rc<RefCell<BlendSpaceUiState>>,
    scroll_handle: &ScrollHandle,
    window: &Window,
    part: AssetEditorPart,
) -> AnyElement {
    let skel_h = json_u64(data, "skeletonHandle", 0);
    let ax_x = json_str(data, "axisXName", "Speed");
    let ax_y = json_str(data, "axisYName", "Direction");
    let ax_min = json_vec2(data, "axisMin", [0.0, 0.0]);
    let ax_max = json_vec2(data, "axisMax", [1.0, 1.0]);
    let divs_v = json_vec2(data, "gridDivisions", [4.0, 4.0]);
    let grid_divs = [divs_v[0].round() as i64, divs_v[1].round() as i64];
    let snap = json_bool(data, "snapToGrid", true);
    let smooth_type = json_i64(data, "smoothingType", 0);
    let damping = json_f32(data, "dampingRatio", 0.8);
    let preview_in_scene = json_bool(data, "previewInScene", false);
    let raw_samples: Vec<Value> = data
        .get("samples")
        .and_then(|v| v.as_array())
        .cloned()
        .unwrap_or_default();

    let sel_sample = {
        let mut st = ui_state.borrow_mut();
        if !raw_samples.is_empty() && st.selected_sample >= raw_samples.len() {
            st.selected_sample = 0;
        }
        st.selected_sample
    };

    let sample_points: Vec<BlendSamplePoint> = raw_samples
        .iter()
        .enumerate()
        .map(|(i, s)| BlendSamplePoint {
            index: i,
            pos: json_vec2(s, "position", [0.0, 0.0]),
            anim_handle: json_u64(s, "animHandle", 0),
        })
        .collect();

    let st_sel = ui_state.clone();
    let eng_mv = engine.clone();
    let samples_mv = raw_samples.clone();

    // Blend space plot with sample positions.
    let canvas_el = render_blend_space_canvas(
        "bs-canvas",
        &ax_x,
        &ax_y,
        ax_min,
        ax_max,
        grid_divs,
        snap,
        sample_points,
        &ui_state.borrow().canvas,
        BlendSpaceCallbacks {
            on_select_sample: Rc::new(move |idx, cx| {
                st_sel.borrow_mut().selected_sample = idx;
                cx.refresh_windows();
            }),
            on_move_sample: Rc::new(move |idx, pos, cx| {
                let mut next = samples_mv.clone();
                if let Some(obj) = next.get_mut(idx).and_then(|x| x.as_object_mut()) {
                    obj.insert("position".to_string(), json!([pos[0], pos[1]]));
                    apply_asset_patch(&eng_mv, handle, json!({ "samples": next }), cx);
                }
            }),
        },
    );

    let left_split = div()
        .flex_1()
        .min_w_0()
        .h_full()
        .flex()
        .flex_col()
        .child(
            div()
                .h(px(230.0))
                .flex_shrink_0()
                .p_2()
                .child(render_asset_preview_3d(
                    "bs-prev",
                    handle,
                    engine,
                    preview_state,
                    window,
                )),
        )
        .child(
            div()
                .flex_1()
                .min_h_0()
                .border_t_1()
                .border_color(c(BORDER_SUBTLE))
                .child(canvas_el),
        );

    // Editable sample entries.
    let mut s_list = div().flex().flex_col().gap_1();
    for (idx, s) in raw_samples.iter().enumerate() {
        let p = json_vec2(s, "position", [0.0, 0.0]);
        let ah = json_u64(s, "animHandle", 0);
        let st_p = ui_state.clone();
        let eng_del = engine.clone();
        let s_del = raw_samples.clone();
        s_list = s_list.child(
            div()
                .id(ElementId::Name(format!("bs-s-{idx}").into()))
                .h(px(24.0))
                .px_2()
                .rounded(px(RADIUS_SM))
                .bg(c(if idx == sel_sample { SURFACE } else { PANEL_BG }))
                .border_1()
                .border_color(c(if idx == sel_sample {
                    ACCENT_PREFAB
                } else {
                    BORDER_SUBTLE
                }))
                .flex()
                .items_center()
                .justify_between()
                .cursor_pointer()
                .on_click(move |_, _, cx| {
                    st_p.borrow_mut().selected_sample = idx;
                    cx.refresh_windows();
                })
                .child(
                    div()
                        .text_size(font_xs())
                        .text_color(c(TEXT))
                        .child(format!("S{idx} [{:.2},{:.2}] clip:{ah}", p[0], p[1])),
                )
                .child(
                    div()
                        .id(ElementId::Name(format!("bs-s-del-{idx}").into()))
                        .cursor_pointer()
                        .on_mouse_down(MouseButton::Left, |_, _, cx| cx.stop_propagation())
                        .on_click(move |_, _, cx| {
                            let mut next = s_del.clone();
                            if idx < next.len() {
                                next.remove(idx);
                                apply_asset_patch(&eng_del, handle, json!({ "samples": next }), cx);
                            }
                        })
                        .child(lucide_icon(Icon::Trash2, 11.0, TEXT_MUTED)),
                ),
        );
    }

    let eng_add = engine.clone();
    let samples_add = raw_samples.clone();

    let right_col = div()
        .size_full()
        .bg(c(PANEL_BG))
        .child(scroll_area(
            "bs-scroll",
            scroll_handle,
            AxisMode::Both,
            crate::ui::panel_layout::asset_property_stack()
                // Axis ranges and blend space settings.
                .child(ae_card(
                    "bs-axes",
                    "BlendSpace Config",
                    Icon::SlidersHorizontal,
                    ACCENT_ANIMATION,
                    div()
                        .flex()
                        .flex_col()
                        .gap_1p5()
                        .child(crate::ui::asset_slot::ui_asset_slot(
                            format!("bs-{handle}-skel"),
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
                        .child(ae_kv_row("Axes", format!("{ax_x} x {ax_y}")))
                        .child(ae_switch_row("bs-prev-scn", "Preview in Scene", preview_in_scene, {
                            let eng = engine.clone();
                            move |_, cx| {
                                apply_asset_patch(&eng, handle, json!({ "previewInScene": !preview_in_scene }), cx);
                            }
                        }))
                        .child(ae_switch_row("bs-snap", "Snap To Grid", snap, {
                            let eng = engine.clone();
                            move |_, cx| {
                                apply_asset_patch(&eng, handle, json!({ "snapToGrid": !snap }), cx);
                            }
                        }))
                        .child(ae_int_step_row("bs-gx", "Grid Divisions X", grid_divs[0], 1, 1, 16, {
                            let eng = engine.clone();
                            Rc::new(move |v, cx| {
                                apply_asset_patch(&eng, handle, json!({ "gridDivisions": [v, grid_divs[1]] }), cx);
                            })
                        }))
                        .child(ae_int_step_row("bs-gy", "Grid Divisions Y", grid_divs[1], 1, 1, 16, {
                            let eng = engine.clone();
                            Rc::new(move |v, cx| {
                                apply_asset_patch(&eng, handle, json!({ "gridDivisions": [grid_divs[0], v] }), cx);
                            })
                        }))
                        .child(ae_float_step_row("bs-min-x", "Axis Min X", ax_min[0], 0.5, -1000.0, 1000.0, "", {
                            let eng = engine.clone();
                            Rc::new(move |v, cx| apply_asset_patch(&eng, handle, json!({ "axisMin": [v, ax_min[1]] }), cx))
                        }))
                        .child(ae_float_step_row("bs-max-x", "Axis Max X", ax_max[0], 0.5, -1000.0, 1000.0, "", {
                            let eng = engine.clone();
                            Rc::new(move |v, cx| apply_asset_patch(&eng, handle, json!({ "axisMax": [v, ax_max[1]] }), cx))
                        }))
                        .child(ae_float_step_row("bs-min-y", "Axis Min Y", ax_min[1], 0.5, -1000.0, 1000.0, "", {
                            let eng = engine.clone();
                            Rc::new(move |v, cx| apply_asset_patch(&eng, handle, json!({ "axisMin": [ax_min[0], v] }), cx))
                        }))
                        .child(ae_float_step_row("bs-max-y", "Axis Max Y", ax_max[1], 0.5, -1000.0, 1000.0, "", {
                            let eng = engine.clone();
                            Rc::new(move |v, cx| apply_asset_patch(&eng, handle, json!({ "axisMax": [ax_max[0], v] }), cx))
                        }))
                        .child(ae_pill_choice_row(
                            "bs-sm-type",
                            "Smoothing",
                            &[
                                ("Avg", 0),
                                ("Linear", 1),
                                ("Cubic", 2),
                                ("EaseIO", 3),
                                ("Exp", 4),
                                ("Spring", 5),
                            ],
                            smooth_type,
                            {
                                let eng = engine.clone();
                                move |v, cx| apply_asset_patch(&eng, handle, json!({ "smoothingType": v }), cx)
                            },
                        ))
                        .child(ae_float_step_row("bs-sm-tx", "Smooth Time X", json_vec2(data, "smoothingTime", [0.1, 0.1])[0], 0.02, 0.0, 5.0, "s", {
                            let eng = engine.clone();
                            let st_y = json_vec2(data, "smoothingTime", [0.1, 0.1])[1];
                            Rc::new(move |v, cx| apply_asset_patch(&eng, handle, json!({ "smoothingTime": [v, st_y] }), cx))
                        }))
                        .child(ae_float_step_row("bs-sm-ty", "Smooth Time Y", json_vec2(data, "smoothingTime", [0.1, 0.1])[1], 0.02, 0.0, 5.0, "s", {
                            let eng = engine.clone();
                            let st_x = json_vec2(data, "smoothingTime", [0.1, 0.1])[0];
                            Rc::new(move |v, cx| apply_asset_patch(&eng, handle, json!({ "smoothingTime": [st_x, v] }), cx))
                        }))
                        .child(ae_float_step_row("bs-damp", "Damping Ratio", damping, 0.05, 0.0, 4.0, "", {
                            let eng = engine.clone();
                            Rc::new(move |v, cx| apply_asset_patch(&eng, handle, json!({ "dampingRatio": v }), cx))
                        }))
                        .into_any_element(),
                ))
                // Animation clips and their positions in the blend space.
                .child(ae_card(
                    "bs-samples",
                    "Samples",
                    Icon::Crosshair,
                    ACCENT_PREFAB,
                    div()
                        .flex()
                        .flex_col()
                        .gap_1p5()
                        .child(
                            ui_button("bs-add-s", "+ Add Sample", ButtonVariant::Primary, ButtonSize::Xs, None)
                                .on_click(move |_, _, cx| {
                                    let mut next = samples_add.clone();
                                    next.push(json!({
                                        "position": [(ax_min[0] + ax_max[0]) * 0.5, (ax_min[1] + ax_max[1]) * 0.5],
                                        "animHandle": 0,
                                    }));
                                    apply_asset_patch(&eng_add, handle, json!({ "samples": next }), cx);
                                }),
                        )
                        .child(s_list)
                        .when(sel_sample < raw_samples.len(), |d| {
                            let sample_anim = json_u64(&raw_samples[sel_sample], "animHandle", 0);
                            let eng_sa = engine.clone();
                            let samples_sa = raw_samples.clone();
                            d.child(crate::ui::asset_slot::ui_asset_slot(
                                format!("bs-{handle}-sample-anim-{sel_sample}"),
                                format!("S{sel_sample} Clip"),
                                sample_anim,
                                &["SkeletalAnimation"],
                                true,
                                engine,
                                overlay,
                                move |new_h, cx| {
                                    let mut next = samples_sa.clone();
                                    if let Some(obj) = next.get_mut(sel_sample).and_then(|x| x.as_object_mut()) {
                                        obj.insert("animHandle".to_string(), json!(new_h));
                                        apply_asset_patch(&eng_sa, handle, json!({ "samples": next }), cx);
                                    }
                                },
                            ))
                        })
                        .into_any_element(),
                )),
        ));

    match part {
        AssetEditorPart::Canvas => left_split.into_any_element(),
        AssetEditorPart::Inspector => right_col.into_any_element(),
    }
}
