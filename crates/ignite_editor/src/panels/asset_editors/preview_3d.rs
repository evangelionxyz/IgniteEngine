#![allow(dead_code)]

//! State and rendering helpers for interactive 3D asset previews.

use std::cell::RefCell;
use std::rc::Rc;
use std::time::{Duration, Instant};

use gpui::{
    AnyElement, Bounds, ElementId, InteractiveElement, MouseButton, MouseDownEvent, MouseMoveEvent,
    MouseUpEvent, ObjectFit, ParentElement, Pixels, Point, ScrollEvent, Styled, Window, canvas,
    div, prelude::*, px, surface,
};

use crate::engine::EngineBridge;
use crate::ui::controls::{ButtonSize, ButtonVariant, ui_button};
use crate::ui::icons::Icon;
use crate::ui::overlay::{EditorViewKind, notify_editor_views};
use crate::ui::theme::{BG, BORDER_SUBTLE, PANEL_BG, RADIUS_MD, TEXT_MUTED, c, c_alpha, font_xs};

#[derive(Default)]
/// Resizable render-surface state for an asset editor's 3D preview.
pub struct AssetPreviewState {
    pub last_bounds: Bounds<Pixels>,
    pub drag_buttons: i32,
    pub last_pos: Option<Point<Pixels>>,
    pub pending_resize: Option<((u32, u32), Instant)>,
    pub applied_size: (u32, u32),
    pub last_surface_size: (u32, u32),
    pub last_resize_applied: Option<Instant>,
}

impl AssetPreviewState {
    /// Sends a pending preview resize to the native engine rate-limited (~20 Hz) to avoid
    /// thrashing D3D11/Vulkan shared-surface allocations while dragging panel dividers.
    pub fn flush_resize(&mut self, handle: u64, engine: &EngineBridge) {
        if let Some((sz, _)) = self.pending_resize {
            let now = Instant::now();
            let can_apply = self
                .last_resize_applied
                .is_none_or(|last| now.duration_since(last) >= Duration::from_millis(50));
            if can_apply {
                self.pending_resize = None;
                if sz != self.last_surface_size {
                    self.applied_size = sz;
                    self.last_resize_applied = Some(now);
                    engine.asset_editor_resize_preview(handle, sz.0, sz.1);
                }
            }
        }
    }
}

/// Renders an interactive 3D asset preview with camera controls.
// Interactive 3D preview surface with camera input handling.
pub fn render_asset_preview_3d(
    id_prefix: &'static str,
    handle: u64,
    engine: &Rc<RefCell<EngineBridge>>,
    state: &Rc<RefCell<AssetPreviewState>>,
    window: &Window,
) -> AnyElement {
    let eng_ref = engine.borrow();
    let surf_opt = eng_ref.asset_editor_preview_surface(handle);
    let surf_w_h = surf_opt
        .map(|s| (s.width.max(1), s.height.max(1)))
        .unwrap_or((0, 0));
    {
        let mut st = state.borrow_mut();
        st.last_surface_size = surf_w_h;
        st.flush_resize(handle, &eng_ref);
    }
    drop(eng_ref);

    let sf = window.scale_factor();
    let st_canvas = state.clone();
    let st_down_l = state.clone();
    let st_down_r = state.clone();
    let st_down_m = state.clone();
    let st_up_l = state.clone();
    let st_up_r = state.clone();
    let st_up_m = state.clone();
    let st_move = state.clone();
    let st_scroll = state.clone();

    let e_dl = engine.clone();
    let e_dr = engine.clone();
    let e_dm = engine.clone();
    let e_ul = engine.clone();
    let e_ur = engine.clone();
    let e_um = engine.clone();
    let e_mv = engine.clone();
    let e_sc = engine.clone();
    let e_rst = engine.clone();

    let surf_el = if let Some(shared) = surf_opt {
        surface(shared)
            .object_fit(ObjectFit::Fill)
            .size_full()
            .into_any_element()
    } else {
        div()
            .size_full()
            .flex()
            .items_center()
            .justify_center()
            .text_size(font_xs())
            .text_color(c(TEXT_MUTED))
            .child("Initializing 3D preview...")
            .into_any_element()
    };

    div()
        .id(ElementId::Name(format!("{id_prefix}-{handle}").into()))
        .relative()
        .size_full()
        .min_h(px(180.0))
        .rounded(px(RADIUS_MD))
        .overflow_hidden()
        .bg(c(BG))
        .border_1()
        .border_color(c(BORDER_SUBTLE))
        .child(surf_el)
        .child(
            canvas(
                move |bounds, _, _| bounds,
                move |bounds, _, _, _| {
                    let mut st = st_canvas.borrow_mut();
                    st.last_bounds = bounds;
                    let pw = (f32::from(bounds.size.width) * sf).round().max(64.0) as u32;
                    let ph = (f32::from(bounds.size.height) * sf).round().max(64.0) as u32;
                    let target = (pw, ph);
                    if target != surf_w_h {
                        let upd = st
                            .pending_resize
                            .as_ref()
                            .map(|(sz, _)| *sz != target)
                            .unwrap_or(true);
                        if upd {
                            st.pending_resize = Some((target, Instant::now()));
                        }
                    } else {
                        st.pending_resize = None;
                        st.applied_size = target;
                    }
                },
            )
            .absolute()
            .inset_0(),
        )
        .on_mouse_down(MouseButton::Left, move |ev: &MouseDownEvent, _, cx| {
            cx.stop_propagation();
            let mut st = st_down_l.borrow_mut();
            st.drag_buttons |= 1;
            st.last_pos = Some(ev.position);
            let b = st.last_bounds;
            let lx = (f32::from(ev.position.x - b.origin.x) * sf).max(0.0);
            let ly = (f32::from(ev.position.y - b.origin.y) * sf).max(0.0);
            e_dl.borrow()
                .asset_editor_preview_input(handle, 0, lx, ly, 0.0, 0.0, st.drag_buttons);
        })
        .on_mouse_down(MouseButton::Right, move |ev: &MouseDownEvent, _, cx| {
            cx.stop_propagation();
            let mut st = st_down_r.borrow_mut();
            st.drag_buttons |= 2;
            st.last_pos = Some(ev.position);
            let b = st.last_bounds;
            let lx = (f32::from(ev.position.x - b.origin.x) * sf).max(0.0);
            let ly = (f32::from(ev.position.y - b.origin.y) * sf).max(0.0);
            e_dr.borrow()
                .asset_editor_preview_input(handle, 0, lx, ly, 0.0, 0.0, st.drag_buttons);
        })
        .on_mouse_down(MouseButton::Middle, move |ev: &MouseDownEvent, _, cx| {
            cx.stop_propagation();
            let mut st = st_down_m.borrow_mut();
            st.drag_buttons |= 4;
            st.last_pos = Some(ev.position);
            let b = st.last_bounds;
            let lx = (f32::from(ev.position.x - b.origin.x) * sf).max(0.0);
            let ly = (f32::from(ev.position.y - b.origin.y) * sf).max(0.0);
            e_dm.borrow()
                .asset_editor_preview_input(handle, 0, lx, ly, 0.0, 0.0, st.drag_buttons);
        })
        .on_mouse_up(MouseButton::Left, move |ev: &MouseUpEvent, _, cx| {
            cx.stop_propagation();
            let mut st = st_up_l.borrow_mut();
            st.drag_buttons &= !1;
            let b = st.last_bounds;
            let lx = (f32::from(ev.position.x - b.origin.x) * sf).max(0.0);
            let ly = (f32::from(ev.position.y - b.origin.y) * sf).max(0.0);
            e_ul.borrow()
                .asset_editor_preview_input(handle, 1, lx, ly, 0.0, 0.0, st.drag_buttons);
        })
        .on_mouse_up(MouseButton::Right, move |ev: &MouseUpEvent, _, cx| {
            cx.stop_propagation();
            let mut st = st_up_r.borrow_mut();
            st.drag_buttons &= !2;
            let b = st.last_bounds;
            let lx = (f32::from(ev.position.x - b.origin.x) * sf).max(0.0);
            let ly = (f32::from(ev.position.y - b.origin.y) * sf).max(0.0);
            e_ur.borrow()
                .asset_editor_preview_input(handle, 1, lx, ly, 0.0, 0.0, st.drag_buttons);
        })
        .on_mouse_up(MouseButton::Middle, move |ev: &MouseUpEvent, _, cx| {
            cx.stop_propagation();
            let mut st = st_up_m.borrow_mut();
            st.drag_buttons &= !4;
            let b = st.last_bounds;
            let lx = (f32::from(ev.position.x - b.origin.x) * sf).max(0.0);
            let ly = (f32::from(ev.position.y - b.origin.y) * sf).max(0.0);
            e_um.borrow()
                .asset_editor_preview_input(handle, 1, lx, ly, 0.0, 0.0, st.drag_buttons);
        })
        .on_mouse_up_out(MouseButton::Left, {
            let st_o = state.clone();
            move |_, _, _| {
                st_o.borrow_mut().drag_buttons &= !1;
            }
        })
        .on_mouse_up_out(MouseButton::Right, {
            let st_o = state.clone();
            move |_, _, _| {
                st_o.borrow_mut().drag_buttons &= !2;
            }
        })
        .on_mouse_up_out(MouseButton::Middle, {
            let st_o = state.clone();
            move |_, _, _| {
                st_o.borrow_mut().drag_buttons &= !4;
            }
        })
        .on_mouse_move(move |ev: &MouseMoveEvent, _, cx| {
            cx.stop_propagation();
            let mut st = st_move.borrow_mut();
            // Clear stuck drag state if a mouse button was released outside the preview bounds.
            if ev.pressed_button.is_none() && st.drag_buttons != 0 {
                st.drag_buttons = 0;
            }
            let b = st.last_bounds;
            let lx = (f32::from(ev.position.x - b.origin.x) * sf).max(0.0);
            let ly = (f32::from(ev.position.y - b.origin.y) * sf).max(0.0);
            let (dx, dy) = if let Some(prev) = st.last_pos {
                (
                    f32::from(ev.position.x - prev.x) * sf,
                    f32::from(ev.position.y - prev.y) * sf,
                )
            } else {
                (0.0, 0.0)
            };
            st.last_pos = Some(ev.position);
            let dragging = st.drag_buttons != 0;
            e_mv.borrow()
                .asset_editor_preview_input(handle, 2, lx, ly, dx, dy, st.drag_buttons);
            if dragging {
                notify_editor_views(EditorViewKind::AssetEditor, cx);
            }
        })
        .on_scroll(move |ev: &ScrollEvent, _, cx| {
            cx.stop_propagation();
            let st = st_scroll.borrow();
            let b = st.last_bounds;
            let lx = (f32::from(ev.position.x - b.origin.x) * sf).max(0.0);
            let ly = (f32::from(ev.position.y - b.origin.y) * sf).max(0.0);
            let delta = ev.delta.pixel_delta(px(32.0));
            let dx = (f32::from(delta.x) / 32.0).clamp(-3.0, 3.0);
            let dy = (f32::from(delta.y) / 32.0).clamp(-3.0, 3.0);
            e_sc.borrow()
                .asset_editor_preview_input(handle, 3, lx, ly, dx, dy, st.drag_buttons);
            notify_editor_views(EditorViewKind::AssetEditor, cx);
        })
        .child(
            div()
                .absolute()
                .bottom_2()
                .right_2()
                .p_0p5()
                .rounded(px(RADIUS_MD))
                .bg(c_alpha(PANEL_BG, 0xCC))
                .border_1()
                .border_color(c(BORDER_SUBTLE))
                .on_mouse_down(MouseButton::Left, |_, _, cx| cx.stop_propagation())
                .child(
                    ui_button(
                        ElementId::Name(format!("ae-rst-cam-{handle}").into()),
                        "Reset View",
                        ButtonVariant::Ghost,
                        ButtonSize::Xs,
                        Some(Icon::Crosshair),
                    )
                    .on_click(move |_, _, cx| {
                        e_rst.borrow().asset_editor_action(
                            handle,
                            "reset_preview_camera",
                            &serde_json::json!({}),
                        );
                        cx.refresh_windows();
                    }),
                ),
        )
        .into_any_element()
}
