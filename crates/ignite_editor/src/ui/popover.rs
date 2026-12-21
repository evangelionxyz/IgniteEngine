#![allow(dead_code)]

//! Popover positioning, trigger bounds, and dismissal helpers.

use std::cell::RefCell;
use std::collections::HashMap;
use std::rc::Rc;

use gpui::{
    AnimationExt, AnyElement, App, Bounds, ElementId, InteractiveElement, IntoElement, MouseButton,
    ParentElement, Pixels, Point, Size, Styled, Window, canvas, div, prelude::*, px,
};

use crate::ui::icons::{Icon, lucide_icon};
use crate::ui::theme::{
    BORDER, BORDER_STRONG, BTN_BG, BTN_HOVER, FONT_UI, POPOVER_BG, PRIMARY_BG, PRIMARY_FG,
    RADIUS_MD, RADIUS_SM, SURFACE, TEXT, TEXT_MUTED, TEXT_SECONDARY, c, font_xs, shadow_popover,
};

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
/// Preferred alignment of a popover relative to its trigger bounds.
pub enum PopoverPlacement {
    BottomStart,
    BottomEnd,
    TopStart,
    TopEnd,
    RightStart,
    LeftStart,
}

/// Shared map of measured UI trigger bounds keyed by stable string identifiers.
pub type TriggerBoundsMap = Rc<RefCell<HashMap<String, Bounds<Pixels>>>>;

/// Creates an empty trigger-bounds map for one editor view.
pub fn new_trigger_bounds_map() -> TriggerBoundsMap {
    Rc::new(RefCell::new(HashMap::new()))
}

/// Looks up a trigger's bounds or returns a small fallback at `fallback`.
pub fn get_trigger_bounds(
    map: &TriggerBoundsMap,
    key: &str,
    fallback: Point<Pixels>,
) -> Bounds<Pixels> {
    map.borrow()
        .get(key)
        .copied()
        .unwrap_or_else(|| Bounds::new(fallback, gpui::size(px(1.0), px(1.0))))
}

/// Wraps an element and records its screen bounds for a later popover placement.
pub fn track_trigger_bounds(key: impl Into<String>, map: TriggerBoundsMap) -> AnyElement {
    let key_str = key.into();
    canvas(
        move |bounds, _, _| bounds,
        move |bounds, _, _, _| {
            map.borrow_mut().insert(key_str.clone(), bounds);
        },
    )
    .absolute()
    .inset_0()
    .into_any_element()
}

/// Computes top-left screen coordinates for a popover anchored adjacent to `trigger` with `gap`,
/// automatically flipping across the edge when near viewport boundaries so it never overlaps `trigger`.
pub fn compute_popover_origin(
    trigger: Bounds<Pixels>,
    popover_w: f32,
    popover_h: f32,
    viewport: Size<Pixels>,
    placement: PopoverPlacement,
    gap: f32,
) -> Point<Pixels> {
    let vw = f32::from(viewport.width).max(200.0);
    let vh = f32::from(viewport.height).max(200.0);
    let margin = 6.0;

    let tx = f32::from(trigger.origin.x);
    let ty = f32::from(trigger.origin.y);
    let tw = f32::from(trigger.size.width).max(0.0);
    let th = f32::from(trigger.size.height).max(0.0);
    let tr = tx + tw;
    let tb = ty + th;

    let mut effective = placement;
    match placement {
        PopoverPlacement::BottomStart | PopoverPlacement::BottomEnd => {
            if tb + gap + popover_h > vh - margin && ty - gap - popover_h >= margin {
                effective = if placement == PopoverPlacement::BottomStart {
                    PopoverPlacement::TopStart
                } else {
                    PopoverPlacement::TopEnd
                };
            }
        }
        PopoverPlacement::TopStart | PopoverPlacement::TopEnd => {
            if ty - gap - popover_h < margin && tb + gap + popover_h <= vh - margin {
                effective = if placement == PopoverPlacement::TopStart {
                    PopoverPlacement::BottomStart
                } else {
                    PopoverPlacement::BottomEnd
                };
            }
        }
        PopoverPlacement::RightStart => {
            if tr + gap + popover_w > vw - margin && tx - gap - popover_w >= margin {
                effective = PopoverPlacement::LeftStart;
            }
        }
        PopoverPlacement::LeftStart => {
            if tx - gap - popover_w < margin && tr + gap + popover_w <= vw - margin {
                effective = PopoverPlacement::RightStart;
            }
        }
    }

    let (raw_x, raw_y) = match effective {
        PopoverPlacement::BottomStart => (tx, tb + gap),
        PopoverPlacement::BottomEnd => (tr - popover_w, tb + gap),
        PopoverPlacement::TopStart => (tx, ty - gap - popover_h),
        PopoverPlacement::TopEnd => (tr - popover_w, ty - gap - popover_h),
        PopoverPlacement::RightStart => (tr + gap, ty),
        PopoverPlacement::LeftStart => (tx - gap - popover_w, ty),
    };

    let x = raw_x.clamp(margin, (vw - popover_w - margin).max(margin));
    let y = raw_y.clamp(margin, (vh - popover_h - margin).max(margin));

    Point::new(px(x), px(y))
}

#[derive(Clone)]
/// Contents and trigger information for an anchored popover.
pub struct AnchoredPopoverState {
    pub tag: String,
    pub trigger: Bounds<Pixels>,
    pub placement: PopoverPlacement,
    pub width: f32,
    pub est_height: f32,
    pub gap: f32,
    pub renderer: Rc<dyn Fn(&mut Window, &mut App) -> AnyElement>,
}

/// Renders a combo-box button that tracks its bounds for popover placement.
pub fn ui_combo_box(
    id: impl Into<ElementId>,
    label: impl Into<String>,
    leading_icon: Option<Icon>,
    active: bool,
    width_px: Option<f32>,
    trigger_key: impl Into<String>,
    trigger_map: TriggerBoundsMap,
) -> gpui::Stateful<gpui::Div> {
    let fg = if active { PRIMARY_FG } else { TEXT_SECONDARY };
    let icon_col = if active { PRIMARY_FG } else { TEXT_MUTED };
    let bg = if active { PRIMARY_BG } else { SURFACE };
    let border_col = if active { PRIMARY_BG } else { BORDER };

    let mut d = div()
        .id(id)
        .relative()
        .h(px(20.0))
        .px_2()
        .rounded(px(RADIUS_SM))
        .bg(c(bg))
        .border_1()
        .border_color(c(border_col))
        .flex()
        .items_center()
        .justify_between()
        .gap_1p5()
        .font_family(FONT_UI)
        .text_size(font_xs())
        .font_weight(if active {
            gpui::FontWeight::SEMIBOLD
        } else {
            gpui::FontWeight::MEDIUM
        })
        .text_color(c(fg))
        .cursor_pointer()
        .when(!active, |s| {
            s.hover(|h| {
                h.bg(c(BTN_HOVER))
                    .border_color(c(BORDER_STRONG))
                    .text_color(c(TEXT))
            })
        })
        .when(active, |s| s.hover(|h| h.bg(c(BTN_BG)).text_color(c(TEXT))))
        .child(
            div()
                .flex()
                .items_center()
                .gap_1()
                .min_w_0()
                .when_some(leading_icon, |row, ico| {
                    row.child(lucide_icon(ico, 11.5, fg))
                })
                .child(div().truncate().child(label.into())),
        )
        .child(lucide_icon(Icon::ChevronDown, 11.0, icon_col))
        .child(track_trigger_bounds(trigger_key, trigger_map));

    if let Some(w) = width_px {
        d = d.w(px(w));
    }
    d
}

/// Reusable floating popover container frame positioned at a computed non-overlapping origin.
pub fn render_anchored_popover_frame(
    id: impl Into<ElementId>,
    origin: Point<Pixels>,
    width: f32,
    content: impl IntoElement,
) -> AnyElement {
    div()
        .id(id)
        .occlude()
        .absolute()
        .left(origin.x)
        .top(origin.y)
        .w(px(width))
        .rounded(px(RADIUS_MD))
        .bg(c(POPOVER_BG))
        .border_1()
        .border_color(c(BORDER))
        .shadow(shadow_popover())
        .font_family(FONT_UI)
        .on_mouse_down(MouseButton::Left, |_, _, cx| {
            let _ = crate::ui::drag_number::commit_global_numeric_edit(cx);
            cx.stop_propagation();
        })
        .on_mouse_down(MouseButton::Right, |_, _, cx| cx.stop_propagation())
        .on_mouse_down(MouseButton::Middle, |_, _, cx| cx.stop_propagation())
        .on_mouse_move(|ev, _, cx| {
            if crate::ui::drag_number::handle_global_numeric_mouse_move(ev, cx) {
                cx.stop_propagation();
            }
        })
        .on_mouse_up(MouseButton::Left, |_, window, cx| {
            if crate::ui::drag_number::handle_global_numeric_mouse_up(window, cx) {
                cx.stop_propagation();
            }
        })
        .with_animation(
            "anchored-popover-enter",
            crate::ui::motion::popup_entrance_animation(),
            move |popover, progress| {
                popover
                    .opacity(progress.clamp(0.0, 1.0))
                    .top(origin.y + px(8.0 * (1.0 - progress)))
            },
        )
        .child(content)
        .into_any_element()
}

#[cfg(test)]
mod tests {
    use super::*;
    use gpui::size;

    #[test]
    fn popover_places_below_trigger_without_overlap() {
        let trigger = Bounds::new(Point::new(px(100.0), px(40.0)), size(px(80.0), px(22.0)));
        let vp = size(px(1280.0), px(720.0));
        let origin = compute_popover_origin(
            trigger,
            200.0,
            150.0,
            vp,
            PopoverPlacement::BottomStart,
            4.0,
        );
        assert_eq!(f32::from(origin.x), 100.0);
        // trigger.bottom() is 62.0; plus 4.0 gap = 66.0 -> never overlaps [40..62]
        assert_eq!(f32::from(origin.y), 66.0);
    }

    #[test]
    fn popover_flips_above_when_near_bottom_edge() {
        let trigger = Bounds::new(Point::new(px(120.0), px(680.0)), size(px(80.0), px(24.0)));
        let vp = size(px(1280.0), px(720.0));
        let origin = compute_popover_origin(
            trigger,
            200.0,
            160.0,
            vp,
            PopoverPlacement::BottomStart,
            4.0,
        );
        // Should flip above: 680 - 4 - 160 = 516
        assert_eq!(f32::from(origin.y), 516.0);
    }

    #[test]
    fn popover_bottom_end_aligns_right_and_clamps() {
        let trigger = Bounds::new(Point::new(px(1200.0), px(40.0)), size(px(60.0), px(22.0)));
        let vp = size(px(1280.0), px(720.0));
        let origin =
            compute_popover_origin(trigger, 220.0, 120.0, vp, PopoverPlacement::BottomEnd, 4.0);
        // tr = 1260; 1260 - 220 = 1040 (inside 1280 - 220 - 6 = 1054)
        assert_eq!(f32::from(origin.x), 1040.0);
        assert_eq!(f32::from(origin.y), 66.0);
    }
}
