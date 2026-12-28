#![allow(dead_code)]

//! Tooltip extension and hover-delay behavior for editor elements.

use std::cell::{Cell, RefCell};
use std::rc::Rc;

use gpui::{
    AnimationExt, AnyElement, App, Bounds, InteractiveElement, ParentElement, Pixels, Point, Size,
    Stateful, Styled, Window, canvas, div, prelude::*, px,
};

use crate::ui::theme::{
    BORDER_STRONG, FONT_UI, POPOVER_BG, RADIUS_SM, TEXT, c, font_xs, shadow_popover,
};

#[derive(Clone, Debug)]
struct ActiveTooltip {
    tag: String,
    text: String,
    trigger: Bounds<Pixels>,
    last_paint_epoch: u64,
}

thread_local! {
    static ACTIVE_TOOLTIP: RefCell<Option<ActiveTooltip>> = const { RefCell::new(None) };
    static WORKSPACE_PAINT_EPOCH: Cell<u64> = const { Cell::new(0) };
}

/// Advances the global paint epoch once per workspace/floating-window render pass so
/// tooltips whose trigger elements unmounted (e.g. closed panel or switched tab) auto-clear.
pub fn begin_workspace_paint() {
    WORKSPACE_PAINT_EPOCH.with(|cell| {
        cell.set(cell.get().wrapping_add(1));
    });
}

fn current_paint_epoch() -> u64 {
    WORKSPACE_PAINT_EPOCH.with(|cell| cell.get())
}

/// Makes a tooltip active and reports whether its displayed state changed.
pub fn show_tooltip(tag: &str, text: &str, trigger: Bounds<Pixels>) -> bool {
    if text.is_empty() {
        return false;
    }
    let epoch = current_paint_epoch();
    ACTIVE_TOOLTIP.with(|cell| {
        let mut slot = cell.borrow_mut();
        if let Some(cur) = slot.as_mut() {
            if cur.tag == tag && cur.text == text && cur.trigger == trigger {
                cur.last_paint_epoch = epoch;
                return false;
            }
        }
        *slot = Some(ActiveTooltip {
            tag: tag.to_string(),
            text: text.to_string(),
            trigger,
            last_paint_epoch: epoch,
        });
        true
    })
}

/// Updates the trigger geometry if the active tooltip belongs to `tag`.
pub fn update_tooltip_bounds_if_active(tag: &str, trigger: Bounds<Pixels>) {
    let epoch = current_paint_epoch();
    ACTIVE_TOOLTIP.with(|cell| {
        if let Some(tip) = cell.borrow_mut().as_mut() {
            if tip.tag == tag {
                tip.trigger = trigger;
                tip.last_paint_epoch = epoch;
            }
        }
    });
}

/// Clears the active tooltip when the pointer is no longer inside its trigger bounds.
pub fn clear_tooltip_if_outside(pos: Point<Pixels>) -> bool {
    ACTIVE_TOOLTIP.with(|cell| {
        let outside = cell
            .borrow()
            .as_ref()
            .is_some_and(|t| !t.trigger.contains(&pos));
        if outside {
            *cell.borrow_mut() = None;
            true
        } else {
            false
        }
    })
}

/// Clears the active tooltip and reports whether one was present.
pub fn clear_tooltip() -> bool {
    ACTIVE_TOOLTIP.with(|cell| cell.borrow_mut().take().is_some())
}

/// Clears the active tooltip only when it belongs to `tag`.
pub fn clear_tooltip_tag(tag: &str) -> bool {
    ACTIVE_TOOLTIP.with(|cell| {
        let should_clear = cell.borrow().as_ref().is_some_and(|t| t.tag == tag);
        if should_clear {
            *cell.borrow_mut() = None;
            true
        } else {
            false
        }
    })
}

/// Reports whether a tooltip is currently active.
pub fn has_active_tooltip() -> bool {
    ACTIVE_TOOLTIP.with(|cell| cell.borrow().is_some())
}

/// Adds hover-driven tooltip behavior to a stateful GPUI element.
pub fn with_tooltip(
    el: Stateful<gpui::Div>,
    tag: impl Into<String>,
    text: impl Into<String>,
) -> Stateful<gpui::Div> {
    let tag_str = tag.into();
    let text_str = text.into();
    if text_str.is_empty() {
        return el;
    }
    let bounds_cell = Rc::new(Cell::new(Bounds::default()));
    let b_write = bounds_cell.clone();
    let b_read = bounds_cell;
    let tag_paint = tag_str.clone();
    let tag_hover = tag_str;
    let text_hover = text_str;

    el.relative()
        .child(
            canvas(
                |_, _, _| {},
                move |bounds, _, _, _| {
                    b_write.set(bounds);
                    update_tooltip_bounds_if_active(&tag_paint, bounds);
                },
            )
            .absolute()
            .inset_0(),
        )
        .on_hover(move |hovered, _, cx| {
            let changed = if *hovered {
                show_tooltip(&tag_hover, &text_hover, b_read.get())
            } else {
                clear_tooltip_tag(&tag_hover)
            };
            if changed {
                crate::ui::overlay::notify_overlay_views(cx);
            }
        })
}

/// Convenience extension for adding a tooltip to a stateful GPUI element.
pub trait TooltipExt: Sized {
    /// Adds a tooltip to this element using a stable key and display text.
    fn with_tooltip(self, tag: impl Into<String>, text: impl Into<String>) -> Self;
}

impl TooltipExt for Stateful<gpui::Div> {
    fn with_tooltip(self, tag: impl Into<String>, text: impl Into<String>) -> Self {
        with_tooltip(self, tag, text)
    }
}

/// Computes a non-overlapping screen origin for a tooltip around `trigger` inside `viewport`.
/// Prefers below -> above -> right -> left with a strict minimum gap (`gap_px`) so the
/// tooltip box never overlaps the hovered element.
pub fn compute_tooltip_origin(
    trigger: Bounds<Pixels>,
    tip_w: f32,
    tip_h: f32,
    viewport: Size<Pixels>,
    gap_px: f32,
) -> Point<Pixels> {
    let vw = f32::from(viewport.width).max(tip_w + 16.0);
    let vh = f32::from(viewport.height).max(tip_h + 16.0);
    let tx = f32::from(trigger.origin.x);
    let ty = f32::from(trigger.origin.y);
    let tw = f32::from(trigger.size.width);
    let th = f32::from(trigger.size.height);
    let margin = 6.0_f32;

    if tw <= 0.0 || th <= 0.0 {
        return gpui::point(px(margin), px(margin));
    }

    let centered_x = (tx + (tw - tip_w) * 0.5).clamp(margin, (vw - tip_w - margin).max(margin));

    let below_y = ty + th + gap_px;
    if below_y + tip_h <= vh - margin {
        return gpui::point(px(centered_x), px(below_y));
    }

    let above_y = ty - gap_px - tip_h;
    if above_y >= margin {
        return gpui::point(px(centered_x), px(above_y));
    }

    let right_x = tx + tw + gap_px;
    let centered_y = (ty + (th - tip_h) * 0.5).clamp(margin, (vh - tip_h - margin).max(margin));
    if right_x + tip_w <= vw - margin {
        return gpui::point(px(right_x), px(centered_y));
    }

    let left_x = (tx - gap_px - tip_w).max(margin);
    gpui::point(px(left_x), px(centered_y))
}

/// Renders the active tooltip if its trigger is still mounted and hovered.
pub fn render_active_tooltip(
    viewport: Size<Pixels>,
    window: &Window,
    _cx: &App,
) -> Option<AnyElement> {
    let tip = ACTIVE_TOOLTIP.with(|cell| cell.borrow().clone())?;
    if f32::from(tip.trigger.size.width) <= 0.0 || f32::from(tip.trigger.size.height) <= 0.0 {
        clear_tooltip();
        return None;
    }
    // Dismiss if trigger element unmounted/closed across workspace render passes.
    let epoch = current_paint_epoch();
    if epoch.saturating_sub(tip.last_paint_epoch) >= 2 {
        clear_tooltip();
        return None;
    }
    // Dismiss if pointer is no longer over the trigger bounds.
    let mouse = window.mouse_position();
    if !tip.trigger.contains(&mouse) {
        clear_tooltip();
        return None;
    }

    let max_line_chars = tip
        .text
        .lines()
        .map(|l| l.chars().count())
        .max()
        .unwrap_or(10);
    let line_count = tip.text.lines().count().max(1);
    let est_w = (max_line_chars as f32 * 6.6 + 18.0).clamp(56.0, 340.0);
    let est_h = (line_count as f32 * 16.0 + 8.0).max(24.0);

    let origin = compute_tooltip_origin(tip.trigger, est_w, est_h, viewport, 6.0);

    Some(
        div()
            .id("global-editor-tooltip")
            .absolute()
            .left(origin.x)
            .top(origin.y)
            .max_w(px(340.0))
            .px_2()
            .py_1()
            .rounded(px(RADIUS_SM))
            .bg(c(POPOVER_BG))
            .border_1()
            .border_color(c(BORDER_STRONG))
            .shadow(shadow_popover())
            .font_family(FONT_UI)
            .text_size(font_xs())
            .text_color(c(TEXT))
            .with_animation(
                "tooltip-enter",
                crate::ui::motion::popup_entrance_animation(),
                move |tooltip, progress| {
                    tooltip
                        .opacity(progress.clamp(0.0, 1.0))
                        .top(origin.y + px(4.0 * (1.0 - progress)))
                },
            )
            .child(tip.text)
            .into_any_element(),
    )
}

#[cfg(test)]
mod tests {
    use super::*;
    use gpui::size;

    #[test]
    fn clear_tooltip_if_outside_dismisses_stale_hover() {
        clear_tooltip();
        let b = Bounds::new(gpui::point(px(20.0), px(20.0)), size(px(80.0), px(24.0)));
        assert!(show_tooltip("outside-test", "Hello", b));
        assert!(!clear_tooltip_if_outside(gpui::point(px(40.0), px(30.0))));
        assert!(has_active_tooltip());
        assert!(clear_tooltip_if_outside(gpui::point(px(200.0), px(30.0))));
        assert!(!has_active_tooltip());
    }

    #[test]
    fn tooltip_never_overlaps_trigger_at_top_or_bottom() {
        let vp = size(px(1280.0), px(720.0));
        // Near top (titlebar) -> places below with >= 6px gap
        let top_btn = Bounds::new(gpui::point(px(100.0), px(6.0)), size(px(60.0), px(22.0)));
        let p_top = compute_tooltip_origin(top_btn, 140.0, 24.0, vp, 6.0);
        assert!(f32::from(p_top.y) >= f32::from(top_btn.bottom()) + 6.0);

        // Near bottom (status bar) -> flips above with >= 6px gap
        let bot_btn = Bounds::new(gpui::point(px(100.0), px(696.0)), size(px(60.0), px(20.0)));
        let p_bot = compute_tooltip_origin(bot_btn, 140.0, 24.0, vp, 6.0);
        assert!(f32::from(p_bot.y) + 24.0 <= f32::from(bot_btn.top()) - 6.0);
    }

    #[test]
    fn show_and_clear_tooltip_report_state_changes() {
        clear_tooltip();
        let b1 = Bounds::new(gpui::point(px(10.0), px(10.0)), size(px(24.0), px(24.0)));
        let b2 = Bounds::new(gpui::point(px(40.0), px(10.0)), size(px(24.0), px(24.0)));

        assert!(show_tooltip("btn-a", "Tooltip A", b1));
        assert!(!show_tooltip("btn-a", "Tooltip A", b1));
        assert!(show_tooltip("btn-a", "Tooltip A2", b1));
        assert!(show_tooltip("btn-a", "Tooltip A2", b2));
        assert!(!clear_tooltip_tag("other-tag"));
        assert!(clear_tooltip_tag("btn-a"));
        assert!(!clear_tooltip_tag("btn-a"));
    }
}
