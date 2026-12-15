#![allow(dead_code)]

//! Interactive 2D canvas primitives for blend-space samples and axes.

use std::cell::RefCell;
use std::rc::Rc;

use gpui::{
    AnyElement, App, Bounds, ElementId, InteractiveElement, MouseButton, MouseDownEvent,
    MouseMoveEvent, MouseUpEvent, ParentElement, Pixels, Point, Styled, canvas, div, prelude::*,
    px,
};

use crate::ui::controls::ui_badge;
use crate::ui::theme::{
    ACCENT_ANIMATION, ACCENT_PREFAB, BG, BORDER_SUBTLE, PANEL_BG, RADIUS_SM, SURFACE, TEXT,
    TEXT_MUTED, TEXT_SECONDARY, c, c_alpha, font_xs,
};

#[derive(Clone, Debug)]
/// Blend-space sample position and its source animation asset.
pub struct BlendSamplePoint {
    pub index: usize,
    pub pos: [f32; 2],
    pub anim_handle: u64,
}

#[derive(Clone, Copy, PartialEq, Eq)]
/// Current pointer operation on the blend-space canvas.
pub enum BlendDragMode {
    None,
    DragSample(usize),
    PreviewCrosshair,
}

/// Selection, pointer, and preview state for a blend-space canvas.
pub struct BlendSpaceCanvasState {
    pub bounds: Bounds<Pixels>,
    pub selected_sample: Option<usize>,
    pub drag_mode: BlendDragMode,
    pub drag_pos: [f32; 2],
    pub preview_pos: [f32; 2],
}

impl Default for BlendSpaceCanvasState {
    fn default() -> Self {
        Self {
            bounds: Bounds::default(),
            selected_sample: None,
            drag_mode: BlendDragMode::None,
            drag_pos: [0.0, 0.0],
            preview_pos: [0.0, 0.0],
        }
    }
}

/// Owner callbacks for sample selection and coordinate changes.
pub struct BlendSpaceCallbacks {
    pub on_select_sample: Rc<dyn Fn(usize, &mut App)>,
    pub on_move_sample: Rc<dyn Fn(usize, [f32; 2], &mut App)>,
}

/// Computes normalized inverse-distance blend weights for the preview position.
pub fn compute_blend_weights(samples: &[BlendSamplePoint], preview: [f32; 2]) -> Vec<(usize, f32)> {
    if samples.is_empty() {
        return Vec::new();
    }
    let mut inv_d = Vec::with_capacity(samples.len());
    let mut sum = 0.0f32;
    for s in samples {
        let dx = s.pos[0] - preview[0];
        let dy = s.pos[1] - preview[1];
        let d = (dx * dx + dy * dy).sqrt();
        if d < 1e-3 {
            return samples
                .iter()
                .map(|x| (x.index, if x.index == s.index { 1.0 } else { 0.0 }))
                .collect();
        }
        let w = 1.0 / (d * d);
        sum += w;
        inv_d.push((s.index, w));
    }
    inv_d
        .into_iter()
        .map(|(i, w)| (i, w / sum.max(1e-5)))
        .collect()
}

/// Clamps a blend coordinate to the axis bounds and optionally snaps to divisions.
pub fn snap_blend_coord(
    v: [f32; 2],
    min: [f32; 2],
    max: [f32; 2],
    divs: [i64; 2],
    snap: bool,
) -> [f32; 2] {
    let mut out = [v[0].clamp(min[0], max[0]), v[1].clamp(min[1], max[1])];
    if !snap {
        return out;
    }
    for i in 0..2 {
        let span = (max[i] - min[i]).abs().max(1e-3);
        let step = span / (divs[i].max(1) as f32);
        let rel = ((out[i] - min[i]) / step).round() * step;
        out[i] = (min[i] + rel).clamp(min[i], max[i]);
    }
    out
}

/// Renders the axes, sample points, and preview position for a blend space.
pub fn render_blend_space_canvas(
    id_prefix: &'static str,
    axis_x_name: &str,
    axis_y_name: &str,
    axis_min: [f32; 2],
    axis_max: [f32; 2],
    grid_divs: [i64; 2],
    snap_to_grid: bool,
    samples: Vec<BlendSamplePoint>,
    state: &Rc<RefCell<BlendSpaceCanvasState>>,
    callbacks: BlendSpaceCallbacks,
) -> AnyElement {
    let st_canvas = state.clone();
    let st_paint = state.clone();
    let st_down_l = state.clone();
    let st_down_r = state.clone();
    let st_move = state.clone();
    let st_up_l = state.clone();
    let st_up_r = state.clone();

    let samples_down = samples.clone();
    let samples_paint = samples.clone();

    let cb_sel = callbacks.on_select_sample.clone();
    let cb_move = callbacks.on_move_sample.clone();

    let preview = state.borrow().preview_pos;
    let weights = compute_blend_weights(&samples, preview);

    let screen_to_param = move |pos: Point<Pixels>, bounds: Bounds<Pixels>| -> [f32; 2] {
        let pad = 28.0f32;
        let ox = f32::from(bounds.origin.x) + pad;
        let oy = f32::from(bounds.origin.y) + pad;
        let w = (f32::from(bounds.size.width) - pad * 2.0).max(1.0);
        let h = (f32::from(bounds.size.height) - pad * 2.0).max(1.0);
        let ux = ((f32::from(pos.x) - ox) / w).clamp(0.0, 1.0);
        let uy = 1.0 - ((f32::from(pos.y) - oy) / h).clamp(0.0, 1.0);
        [
            axis_min[0] + ux * (axis_max[0] - axis_min[0]),
            axis_min[1] + uy * (axis_max[1] - axis_min[1]),
        ]
    };

    let param_to_screen = move |p: [f32; 2], bounds: Bounds<Pixels>| -> Point<Pixels> {
        let pad = 28.0f32;
        let ox = f32::from(bounds.origin.x) + pad;
        let oy = f32::from(bounds.origin.y) + pad;
        let w = (f32::from(bounds.size.width) - pad * 2.0).max(1.0);
        let h = (f32::from(bounds.size.height) - pad * 2.0).max(1.0);
        let sx = (axis_max[0] - axis_min[0]).abs().max(1e-3);
        let sy = (axis_max[1] - axis_min[1]).abs().max(1e-3);
        let ux = ((p[0] - axis_min[0]) / sx).clamp(0.0, 1.0);
        let uy = ((p[1] - axis_min[1]) / sy).clamp(0.0, 1.0);
        Point::new(px(ox + ux * w), px(oy + (1.0 - uy) * h))
    };

    div()
        .size_full()
        .flex()
        .flex_col()
        .bg(c(BG))
        .child(
            div()
                .h(px(28.0))
                .px_2()
                .bg(c(PANEL_BG))
                .border_b_1()
                .border_color(c(BORDER_SUBTLE))
                .flex()
                .items_center()
                .justify_between()
                .child(
                    div()
                        .text_size(font_xs())
                        .text_color(c(TEXT_SECONDARY))
                        .child(format!(
                            "LMB Drag Sample • RMB Crosshair ({axis_x_name} x {axis_y_name})"
                        )),
                )
                .child(ui_badge(
                    format!("Preview: [{:.2}, {:.2}]", preview[0], preview[1]),
                    Some(ACCENT_ANIMATION),
                )),
        )
        .child(
            div()
                .id(ElementId::Name(format!("{id_prefix}-grid").into()))
                .flex_1()
                .min_h_0()
                .relative()
                .on_mouse_down(MouseButton::Left, move |ev: &MouseDownEvent, _, cx| {
                    let mut st = st_down_l.borrow_mut();
                    let bounds = st.bounds;
                    for s in &samples_down {
                        let p = param_to_screen(s.pos, bounds);
                        if (f32::from(ev.position.x) - f32::from(p.x)).abs() <= 9.0
                            && (f32::from(ev.position.y) - f32::from(p.y)).abs() <= 9.0
                        {
                            st.selected_sample = Some(s.index);
                            st.drag_mode = BlendDragMode::DragSample(s.index);
                            st.drag_pos = s.pos;
                            let idx = s.index;
                            drop(st);
                            cb_sel(idx, cx);
                            cx.refresh_windows();
                            return;
                        }
                    }
                })
                .on_mouse_down(MouseButton::Right, move |ev: &MouseDownEvent, _, cx| {
                    let mut st = st_down_r.borrow_mut();
                    st.drag_mode = BlendDragMode::PreviewCrosshair;
                    st.preview_pos = screen_to_param(ev.position, st.bounds);
                    cx.refresh_windows();
                })
                .on_mouse_move(move |ev: &MouseMoveEvent, _, cx| {
                    let mut st = st_move.borrow_mut();
                    let bounds = st.bounds;
                    match st.drag_mode {
                        BlendDragMode::DragSample(_) => {
                            let raw = screen_to_param(ev.position, bounds);
                            st.drag_pos =
                                snap_blend_coord(raw, axis_min, axis_max, grid_divs, snap_to_grid);
                            cx.refresh_windows();
                        }
                        BlendDragMode::PreviewCrosshair => {
                            st.preview_pos = screen_to_param(ev.position, bounds);
                            cx.refresh_windows();
                        }
                        BlendDragMode::None => {}
                    }
                })
                .on_mouse_up(MouseButton::Left, move |_: &MouseUpEvent, _, cx| {
                    let (mode, pos) = {
                        let mut st = st_up_l.borrow_mut();
                        let res = (st.drag_mode, st.drag_pos);
                        st.drag_mode = BlendDragMode::None;
                        res
                    };
                    if let BlendDragMode::DragSample(idx) = mode {
                        cb_move(idx, pos, cx);
                        cx.refresh_windows();
                    }
                })
                .on_mouse_up(MouseButton::Right, move |_: &MouseUpEvent, _, _| {
                    st_up_r.borrow_mut().drag_mode = BlendDragMode::None;
                })
                .child(
                    canvas(
                        move |bounds, _, _| {
                            st_canvas.borrow_mut().bounds = bounds;
                        },
                        move |bounds, _, window, _cx| {
                            let st = st_paint.borrow();
                            let pad = 28.0f32;
                            let ox = f32::from(bounds.origin.x) + pad;
                            let oy = f32::from(bounds.origin.y) + pad;
                            let w = (f32::from(bounds.size.width) - pad * 2.0).max(1.0);
                            let h = (f32::from(bounds.size.height) - pad * 2.0).max(1.0);
                            let rect =
                                Bounds::new(Point::new(px(ox), px(oy)), gpui::size(px(w), px(h)));
                            window.paint_quad(gpui::fill(rect, c(SURFACE)));
                            window.paint_quad(gpui::outline(
                                rect,
                                c(BORDER_SUBTLE),
                                gpui::BorderStyle::Solid,
                            ));

                            let gx_n = grid_divs[0].max(1) as usize;
                            let gy_n = grid_divs[1].max(1) as usize;
                            for i in 1..gx_n {
                                let x = ox + w * (i as f32 / gx_n as f32);
                                window.paint_quad(gpui::fill(
                                    Bounds::new(
                                        Point::new(px(x), px(oy)),
                                        gpui::size(px(1.0), px(h)),
                                    ),
                                    c_alpha(0xffffff, 0x16),
                                ));
                            }
                            for i in 1..gy_n {
                                let y = oy + h * (i as f32 / gy_n as f32);
                                window.paint_quad(gpui::fill(
                                    Bounds::new(
                                        Point::new(px(ox), px(y)),
                                        gpui::size(px(w), px(1.0)),
                                    ),
                                    c_alpha(0xffffff, 0x16),
                                ));
                            }

                            // Sample points
                            for s in &samples_paint {
                                let pos = if st.drag_mode == BlendDragMode::DragSample(s.index) {
                                    st.drag_pos
                                } else {
                                    s.pos
                                };
                                let pt = param_to_screen(pos, bounds);
                                let is_sel = st.selected_sample == Some(s.index);
                                let rad = if is_sel { 7.0 } else { 5.5 };
                                let b = Bounds::new(
                                    Point::new(pt.x - px(rad), pt.y - px(rad)),
                                    gpui::size(px(rad * 2.0), px(rad * 2.0)),
                                );
                                window.paint_quad(gpui::fill(
                                    b,
                                    c(if is_sel {
                                        ACCENT_PREFAB
                                    } else {
                                        ACCENT_ANIMATION
                                    }),
                                ));
                            }

                            // Preview crosshair
                            let cp = param_to_screen(st.preview_pos, bounds);
                            window.paint_quad(gpui::fill(
                                Bounds::new(
                                    Point::new(cp.x - px(8.0), cp.y - px(1.0)),
                                    gpui::size(px(16.0), px(2.0)),
                                ),
                                c(TEXT),
                            ));
                            window.paint_quad(gpui::fill(
                                Bounds::new(
                                    Point::new(cp.x - px(1.0), cp.y - px(8.0)),
                                    gpui::size(px(2.0), px(16.0)),
                                ),
                                c(TEXT),
                            ));
                        },
                    )
                    .size_full(),
                ),
        )
        .child(
            div()
                .px_2()
                .py_1()
                .bg(c(PANEL_BG))
                .border_t_1()
                .border_color(c(BORDER_SUBTLE))
                .flex()
                .flex_wrap()
                .items_center()
                .gap_2()
                .child(
                    div()
                        .text_size(font_xs())
                        .text_color(c(TEXT_MUTED))
                        .child("Live Weights:"),
                )
                .children(weights.into_iter().map(|(i, w)| {
                    div()
                        .px_1p5()
                        .rounded(px(RADIUS_SM))
                        .bg(c(SURFACE))
                        .text_size(font_xs())
                        .text_color(c(TEXT_SECONDARY))
                        .child(format!("S{i}: {:.0}%", w * 100.0))
                })),
        )
        .into_any_element()
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn blend_weights_sum_to_one_and_exact_hit() {
        let samples = vec![
            BlendSamplePoint {
                index: 0,
                pos: [0.0, 0.0],
                anim_handle: 1,
            },
            BlendSamplePoint {
                index: 1,
                pos: [1.0, 0.0],
                anim_handle: 2,
            },
            BlendSamplePoint {
                index: 2,
                pos: [0.0, 1.0],
                anim_handle: 3,
            },
        ];
        let exact = compute_blend_weights(&samples, [1.0, 0.0]);
        assert_eq!(exact, vec![(0, 0.0), (1, 1.0), (2, 0.0)]);

        let mid = compute_blend_weights(&samples, [0.3, 0.2]);
        let sum: f32 = mid.iter().map(|(_, w)| *w).sum();
        assert!((sum - 1.0).abs() < 1e-4);
    }

    #[test]
    fn blend_grid_snap_works() {
        let snapped = snap_blend_coord([0.23, 0.78], [0.0, 0.0], [1.0, 1.0], [4, 4], true);
        assert!((snapped[0] - 0.25).abs() < 1e-4);
        assert!((snapped[1] - 0.75).abs() < 1e-4);
    }
}
