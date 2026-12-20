#![allow(dead_code)]

//! Custom scrollbar state and global drag handling.

use std::cell::RefCell;

use gpui::{
    AnyElement, App, Bounds, ElementId, InteractiveElement, IntoElement, MouseButton,
    MouseDownEvent, MouseMoveEvent, ParentElement, Pixels, Point, ScrollHandle, Styled,
    UniformListScrollHandle, div, prelude::*, px,
};

use crate::ui::theme::{
    ACCENT_CAMERA, BORDER_STRONG, BORDER_SUBTLE, PANEL_BG, RADIUS_FULL, c, c_alpha,
};

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
/// Axis or axes enabled in a custom scroll area.
pub enum AxisMode {
    Vertical,
    Horizontal,
    Both,
}

#[derive(Clone, Debug)]
struct ActiveScrollbarDrag {
    handle: ScrollHandle,
    vertical: bool,
    start_cursor: f32,
    start_offset: f32,
    track_span: f32,
    thumb_span: f32,
    max_scroll: f32,
}

thread_local! {
    static ACTIVE_SCROLLBAR_DRAG: RefCell<Option<ActiveScrollbarDrag>> = const { RefCell::new(None) };
}

/// Called from root workspace `on_mouse_move` so scrollbar thumb dragging works smoothly
/// even when the cursor moves outside the narrow 8px track.
pub fn handle_global_scrollbar_mouse_move(pos: Point<Pixels>, cx: &mut App) -> bool {
    let drag_opt = ACTIVE_SCROLLBAR_DRAG.with(|d| d.borrow().clone());
    let Some(drag) = drag_opt else {
        return false;
    };
    let cursor = if drag.vertical {
        f32::from(pos.y)
    } else {
        f32::from(pos.x)
    };
    let delta_px = cursor - drag.start_cursor;
    let usable = (drag.track_span - drag.thumb_span).max(1.0);
    let scroll_delta = -(delta_px / usable) * drag.max_scroll;
    let new_axis = (drag.start_offset + scroll_delta).clamp(-drag.max_scroll, 0.0);
    let mut cur = drag.handle.offset();
    if drag.vertical {
        cur.y = px(new_axis);
    } else {
        cur.x = px(new_axis);
    }
    drag.handle.set_offset(cur);
    cx.refresh_windows();
    true
}

/// Called from root workspace `on_mouse_up(Left)` to release any active scrollbar drag.
pub fn handle_global_scrollbar_mouse_up(cx: &mut App) -> bool {
    let was = ACTIVE_SCROLLBAR_DRAG.with(|d| d.borrow_mut().take().is_some());
    if was {
        cx.refresh_windows();
    }
    was
}

/// Reports whether a custom scrollbar is currently being dragged.
pub fn is_dragging_scrollbar() -> bool {
    ACTIVE_SCROLLBAR_DRAG.with(|d| d.borrow().is_some())
}

/// Reusable scrollable container with visible rounded vertical and/or horizontal overlay scrollbars.
pub fn scroll_area(
    id: impl Into<ElementId>,
    handle: &ScrollHandle,
    axis: AxisMode,
    content: impl IntoElement,
) -> AnyElement {
    let base_id = id.into();
    let scroll_id = ElementId::Name(format!("{:?}-inner", base_id).into());
    let mut scroller = div().id(scroll_id).size_full().track_scroll(handle);

    scroller = match axis {
        AxisMode::Vertical => scroller.overflow_y_scroll(),
        AxisMode::Horizontal => scroller.overflow_x_scroll(),
        AxisMode::Both => scroller.overflow_scroll(),
    };

    // Inner wrapper ensures vertical flow with non-collapsing content width so horizontal overflow works cleanly.
    let inner = match axis {
        AxisMode::Vertical => div().w_full().flex().flex_col().child(content),
        AxisMode::Horizontal => div().min_w_full().h_full().flex().flex_col().child(content),
        AxisMode::Both => div().min_w_full().flex().flex_col().child(content),
    };
    scroller = scroller.child(inner);

    let show_v = matches!(axis, AxisMode::Vertical | AxisMode::Both);
    let show_h = matches!(axis, AxisMode::Horizontal | AxisMode::Both);

    let (v_bar, h_bar) = build_scrollbar_overlays(base_id.clone(), handle, show_v, show_h);

    div()
        .id(base_id)
        .relative()
        .size_full()
        .min_h_0()
        .min_w_0()
        .child(scroller)
        .when_some(v_bar, |d, bar| d.child(bar))
        .when_some(h_bar, |d, bar| d.child(bar))
        .into_any_element()
}

pub fn scroll_horizontally(ev: &gpui::ScrollEvent, handle: &ScrollHandle) {
    let delta = ev.delta.pixel_delta(px(20.0));
    let horizontal_delta = if delta.x != px(0.0) { delta.x } else { delta.y };
    let mut offset = handle.offset();
    let max_x = f32::from(handle.max_offset().x);
    offset.x = px((f32::from(offset.x) + f32::from(horizontal_delta)).clamp(-max_x, 0.0));
    handle.set_offset(offset);
}

pub fn horizontal_toolbar_scroll(
    id: impl Into<ElementId>,
    handle: &ScrollHandle,
    content: impl IntoElement,
) -> AnyElement {
    div()
        .id(id)
        .w_full()
        .min_w_0()
        .flex()
        .items_center()
        .track_scroll(handle)
        .overflow_x_scroll()
        .child(content)
        .into_any_element()
}

/// Renders a vertical scrollbar for a GPUI uniform list.
pub fn uniform_list_scrollbar(
    id: impl Into<ElementId>,
    handle: &UniformListScrollHandle,
) -> Option<AnyElement> {
    let base_handle = handle.0.borrow().base_handle.clone();
    let (v_bar, _) = build_scrollbar_overlays(id, &base_handle, true, false);
    v_bar
}

/// Renders selected overlay scrollbars for an existing scroll handle.
pub fn overlay_scrollbars(
    id: impl Into<ElementId>,
    handle: &ScrollHandle,
    show_v: bool,
    show_h: bool,
) -> (Option<AnyElement>, Option<AnyElement>) {
    build_scrollbar_overlays(id, handle, show_v, show_h)
}

fn build_scrollbar_overlays(
    id: impl Into<ElementId>,
    handle: &ScrollHandle,
    show_v: bool,
    show_h: bool,
) -> (Option<AnyElement>, Option<AnyElement>) {
    let base_id = id.into();
    let max_off = handle.max_offset();
    let cur_off = handle.offset();
    let bounds: Bounds<Pixels> = handle.bounds();
    let view_w = f32::from(bounds.size.width).max(1.0);
    let view_h = f32::from(bounds.size.height).max(1.0);

    let max_y = f32::from(max_off.y).max(0.0);
    let max_x = f32::from(max_off.x).max(0.0);
    let has_v = show_v && max_y > 1.0;
    let has_h = show_h && max_x > 1.0;

    let mut v_bar = None;
    if has_v {
        let track_bottom_pad = if has_h { 10.0 } else { 2.0 };
        let track_span = (view_h - 4.0 - track_bottom_pad).max(24.0);
        let content_h = view_h + max_y;
        let thumb_span = ((view_h / content_h) * track_span).clamp(24.0, track_span);
        let scroll_frac = (-f32::from(cur_off.y) / max_y).clamp(0.0, 1.0);
        let thumb_top = scroll_frac * (track_span - thumb_span);

        let h_track = handle.clone();
        let h_thumb = handle.clone();
        let track_origin_y = f32::from(bounds.origin.y) + 2.0;

        v_bar = Some(
            div()
                .id(ElementId::Name(format!("{:?}-vbar", base_id).into()))
                .absolute()
                .top(px(2.0))
                .bottom(px(track_bottom_pad))
                .right(px(1.0))
                .w(px(8.0))
                .rounded(px(RADIUS_FULL))
                .bg(c_alpha(PANEL_BG, 0x70))
                .cursor_pointer()
                .on_mouse_down(MouseButton::Left, move |ev: &MouseDownEvent, _, cx| {
                    cx.stop_propagation();
                    let local_y =
                        (f32::from(ev.position.y) - track_origin_y).clamp(0.0, track_span);
                    let usable = (track_span - thumb_span).max(1.0);
                    let target_frac = ((local_y - thumb_span * 0.5) / usable).clamp(0.0, 1.0);
                    let mut off = h_track.offset();
                    off.y = px(-target_frac * max_y);
                    h_track.set_offset(off);
                    cx.refresh_windows();
                })
                .child(
                    div()
                        .id(ElementId::Name(format!("{:?}-vthumb", base_id).into()))
                        .absolute()
                        .left(px(1.5))
                        .right(px(1.5))
                        .top(px(thumb_top))
                        .h(px(thumb_span))
                        .rounded(px(RADIUS_FULL))
                        .bg(c_alpha(BORDER_STRONG, 0xCC))
                        .border_1()
                        .border_color(c_alpha(BORDER_SUBTLE, 0x80))
                        .hover(|s| s.bg(c(ACCENT_CAMERA)))
                        .on_mouse_down(MouseButton::Left, move |ev: &MouseDownEvent, _, cx| {
                            cx.stop_propagation();
                            let start_offset = f32::from(h_thumb.offset().y);
                            ACTIVE_SCROLLBAR_DRAG.with(|d| {
                                *d.borrow_mut() = Some(ActiveScrollbarDrag {
                                    handle: h_thumb.clone(),
                                    vertical: true,
                                    start_cursor: f32::from(ev.position.y),
                                    start_offset,
                                    track_span,
                                    thumb_span,
                                    max_scroll: max_y,
                                });
                            });
                            cx.refresh_windows();
                        })
                        .on_mouse_move(|ev: &MouseMoveEvent, _, cx| {
                            handle_global_scrollbar_mouse_move(ev.position, cx);
                        }),
                )
                .into_any_element(),
        );
    }

    let mut h_bar = None;
    if has_h {
        let track_right_pad = if has_v { 10.0 } else { 2.0 };
        let track_span = (view_w - 4.0 - track_right_pad).max(24.0);
        let content_w = view_w + max_x;
        let thumb_span = ((view_w / content_w) * track_span).clamp(24.0, track_span);
        let scroll_frac = (-f32::from(cur_off.x) / max_x).clamp(0.0, 1.0);
        let thumb_left = scroll_frac * (track_span - thumb_span);

        let h_track = handle.clone();
        let h_thumb = handle.clone();
        let track_origin_x = f32::from(bounds.origin.x) + 2.0;

        h_bar = Some(
            div()
                .id(ElementId::Name(format!("{:?}-hbar", base_id).into()))
                .absolute()
                .left(px(2.0))
                .right(px(track_right_pad))
                .bottom(px(1.0))
                .h(px(8.0))
                .rounded(px(RADIUS_FULL))
                .bg(c_alpha(PANEL_BG, 0x70))
                .cursor_pointer()
                .on_mouse_down(MouseButton::Left, move |ev: &MouseDownEvent, _, cx| {
                    cx.stop_propagation();
                    let local_x =
                        (f32::from(ev.position.x) - track_origin_x).clamp(0.0, track_span);
                    let usable = (track_span - thumb_span).max(1.0);
                    let target_frac = ((local_x - thumb_span * 0.5) / usable).clamp(0.0, 1.0);
                    let mut off = h_track.offset();
                    off.x = px(-target_frac * max_x);
                    h_track.set_offset(off);
                    cx.refresh_windows();
                })
                .child(
                    div()
                        .id(ElementId::Name(format!("{:?}-hthumb", base_id).into()))
                        .absolute()
                        .top(px(1.5))
                        .bottom(px(1.5))
                        .left(px(thumb_left))
                        .w(px(thumb_span))
                        .rounded(px(RADIUS_FULL))
                        .bg(c_alpha(BORDER_STRONG, 0xCC))
                        .border_1()
                        .border_color(c_alpha(BORDER_SUBTLE, 0x80))
                        .hover(|s| s.bg(c(ACCENT_CAMERA)))
                        .on_mouse_down(MouseButton::Left, move |ev: &MouseDownEvent, _, cx| {
                            cx.stop_propagation();
                            let start_offset = f32::from(h_thumb.offset().x);
                            ACTIVE_SCROLLBAR_DRAG.with(|d| {
                                *d.borrow_mut() = Some(ActiveScrollbarDrag {
                                    handle: h_thumb.clone(),
                                    vertical: false,
                                    start_cursor: f32::from(ev.position.x),
                                    start_offset,
                                    track_span,
                                    thumb_span,
                                    max_scroll: max_x,
                                });
                            });
                            cx.refresh_windows();
                        })
                        .on_mouse_move(|ev: &MouseMoveEvent, _, cx| {
                            handle_global_scrollbar_mouse_move(ev.position, cx);
                        }),
                )
                .into_any_element(),
        );
    }

    (v_bar, h_bar)
}
