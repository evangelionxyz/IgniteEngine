#![allow(dead_code)]

//! Common editor controls such as buttons, toggles, badges, and progress bars.

use std::rc::Rc;

use gpui::{
    AnimationExt, AnyElement, App, IntoElement, MouseButton, ParentElement, Point, Styled, Window,
    div, prelude::*, px,
};

use crate::ui::icons::{Icon, lucide_icon};
use crate::ui::theme::{
    BORDER, BORDER_STRONG, BORDER_SUBTLE, BTN_ACTIVE, BTN_BG, BTN_HOVER, DANGER_BG, DANGER_HOVER,
    DANGER_TEXT, FONT_UI, HEADER_BG, PRIMARY_BG, PRIMARY_FG, PRIMARY_HOVER, RADIUS_FULL, RADIUS_MD,
    RADIUS_SM, RADIUS_XS, SURFACE, TEXT, TEXT_MUTED, TEXT_SECONDARY, c, c_alpha, font_sm, font_xs,
};

/// Compact text button used for toolbar steps and simulation controls.
/// Callers attach their own click handlers and label.
pub fn mini_button(id: impl Into<gpui::ElementId>) -> gpui::Stateful<gpui::Div> {
    div()
        .id(id)
        .w(px(18.0))
        .h(px(18.0))
        .rounded(px(RADIUS_SM))
        .bg(c(BTN_BG))
        .hover(|s| s.bg(c(BTN_HOVER)))
        .flex()
        .items_center()
        .justify_center()
        .text_size(font_xs())
        .text_color(c(TEXT))
        .cursor_pointer()
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
/// Visual treatment used by [`ui_button`].
pub enum ButtonVariant {
    Primary,
    Secondary,
    Outline,
    Ghost,
    Destructive,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
/// Preset dimensions and typography for [`ui_button`].
pub enum ButtonSize {
    Xs,
    Sm,
    Md,
    IconSm,
}

/// Builds a labeled button with an optional leading icon.
pub fn ui_button(
    id: impl Into<gpui::ElementId>,
    label: impl Into<String>,
    variant: ButtonVariant,
    size: ButtonSize,
    leading_icon: Option<Icon>,
) -> gpui::Stateful<gpui::Div> {
    let label_str = label.into();
    let (h, px_pad, font_sz) = match size {
        ButtonSize::Xs => (20.0, 6.0, font_xs()),
        ButtonSize::Sm => (24.0, 8.0, font_xs()),
        ButtonSize::Md => (28.0, 12.0, font_sm()),
        ButtonSize::IconSm => (22.0, 4.0, font_xs()),
    };

    let (bg, hover_bg, fg, border_col) = match variant {
        ButtonVariant::Primary => (PRIMARY_BG, PRIMARY_HOVER, PRIMARY_FG, PRIMARY_BG),
        ButtonVariant::Secondary => (BTN_BG, BTN_HOVER, TEXT_SECONDARY, BORDER),
        ButtonVariant::Outline => (SURFACE, BTN_BG, TEXT_SECONDARY, BORDER_STRONG),
        ButtonVariant::Ghost => (0x00000000, BTN_HOVER, TEXT_SECONDARY, 0x00000000),
        ButtonVariant::Destructive => (DANGER_BG, DANGER_HOVER, DANGER_TEXT, DANGER_BG),
    };

    let mut el = div()
        .id(id)
        .h(px(h))
        .px(px(px_pad))
        .rounded(px(RADIUS_SM))
        .flex()
        .items_center()
        .justify_center()
        .gap_1()
        .font_family(FONT_UI)
        .text_size(font_sz)
        .font_weight(gpui::FontWeight::MEDIUM)
        .cursor_pointer()
        .text_color(c(fg));

    if variant == ButtonVariant::Ghost {
        el = el.hover(move |s| s.bg(c(hover_bg)).text_color(c(TEXT)));
    } else {
        el = el
            .bg(c(bg))
            .border_1()
            .border_color(c(border_col))
            .hover(move |s| s.bg(c(hover_bg)));
    }

    if let Some(ico) = leading_icon {
        el = el.child(lucide_icon(ico, 12.0, fg));
    }
    if !label_str.is_empty() {
        el = el.child(label_str);
    }
    el
}

/// Builds a compact icon-only button with an active-state treatment.
pub fn icon_button(
    id: impl Into<gpui::ElementId>,
    ico: Icon,
    active: bool,
    size_px: f32,
) -> gpui::Stateful<gpui::Div> {
    let icon_col = if active { PRIMARY_FG } else { TEXT_SECONDARY };
    div()
        .id(id)
        .w(px(size_px))
        .h(px(size_px))
        .rounded(px(RADIUS_SM))
        .flex()
        .items_center()
        .justify_center()
        .cursor_pointer()
        .bg(c(if active { PRIMARY_BG } else { BTN_BG }))
        .border_1()
        .border_color(c(if active { PRIMARY_BG } else { BORDER }))
        .hover(move |s| {
            if active {
                s.bg(c(PRIMARY_HOVER))
            } else {
                s.bg(c(BTN_HOVER)).border_color(c(BORDER_STRONG))
            }
        })
        .child(lucide_icon(ico, (size_px * 0.58).max(11.0), icon_col))
}

/// Builds a compact pill used to choose among mutually exclusive options.
pub fn segmented_pill(
    id: impl Into<gpui::ElementId>,
    label: impl Into<String>,
    ico: Option<Icon>,
    active: bool,
) -> gpui::Stateful<gpui::Div> {
    let label_str = label.into();
    let fg = if active { PRIMARY_FG } else { TEXT_SECONDARY };
    let mut d = div()
        .id(id)
        .h(px(20.0))
        .px_2()
        .rounded(px(RADIUS_SM))
        .flex()
        .items_center()
        .justify_center()
        .gap_1()
        .font_family(FONT_UI)
        .text_size(font_xs())
        .font_weight(if active {
            gpui::FontWeight::SEMIBOLD
        } else {
            gpui::FontWeight::NORMAL
        })
        .cursor_pointer()
        .bg(c(if active { PRIMARY_BG } else { 0x00000000 }))
        .text_color(c(fg));

    if !active {
        d = d.hover(|s| s.bg(c(BTN_HOVER)).text_color(c(TEXT)));
    }
    if let Some(i) = ico {
        d = d.child(lucide_icon(i, 11.5, fg));
    }
    if !label_str.is_empty() {
        d = d.child(label_str);
    }
    d
}

/// Builds a checkbox that delegates its state change to the caller.
pub fn ui_checkbox(
    id: impl Into<gpui::ElementId>,
    checked: bool,
    on_toggle: impl Fn(&mut Window, &mut App) + 'static,
) -> AnyElement {
    div()
        .id(id)
        .w(px(16.0))
        .h(px(16.0))
        .rounded(px(RADIUS_XS))
        .flex()
        .items_center()
        .justify_center()
        .cursor_pointer()
        .bg(c(if checked { PRIMARY_BG } else { SURFACE }))
        .border_1()
        .border_color(c(if checked { PRIMARY_BG } else { BORDER_STRONG }))
        .hover(move |s| {
            if checked {
                s.bg(c(PRIMARY_HOVER))
            } else {
                s.bg(c(BTN_HOVER))
            }
        })
        .on_mouse_down(MouseButton::Left, |_, _, cx| cx.stop_propagation())
        .on_click(move |_, window, cx| on_toggle(window, cx))
        .child(
            div()
                .w(px(11.0))
                .h(px(11.0))
                .flex()
                .items_center()
                .justify_center()
                .with_spring(
                    "checkbox-check-reveal",
                    crate::ui::motion::spring_to(
                        crate::ui::motion::SPRING_SNAPPY,
                        if checked { 1.0 } else { 0.0 },
                    ),
                    |icon, opacity| icon.opacity(opacity),
                )
                .child(lucide_icon(Icon::Check, 11.0, PRIMARY_FG)),
        )
        .into_any_element()
}

/// Builds a switch-style toggle that delegates its state change to the caller.
pub fn ui_switch(
    id: impl Into<gpui::ElementId>,
    checked: bool,
    on_toggle: impl Fn(&mut Window, &mut App) + 'static,
) -> AnyElement {
    div()
        .id(id)
        .w(px(32.0))
        .h(px(18.0))
        .p(px(2.0))
        .rounded(px(RADIUS_FULL))
        .flex()
        .items_center()
        .justify_start()
        .cursor_pointer()
        .bg(c(if checked { PRIMARY_BG } else { BTN_ACTIVE }))
        .border_1()
        .border_color(c(if checked { PRIMARY_BG } else { BORDER_STRONG }))
        .on_mouse_down(MouseButton::Left, |_, _, cx| cx.stop_propagation())
        .on_click(move |_, window, cx| on_toggle(window, cx))
        .child(
            div()
                .w(px(12.0))
                .h(px(12.0))
                .rounded(px(RADIUS_FULL))
                .bg(c(if checked { PRIMARY_FG } else { TEXT_SECONDARY }))
                .with_spring(
                    "switch-knob-position",
                    crate::ui::motion::spring_to(
                        crate::ui::motion::SPRING_SNAPPY,
                        px(if checked { 14.0 } else { 0.0 }),
                    ),
                    |knob, offset| knob.ml(offset),
                ),
        )
        .into_any_element()
}

/// Builds a small label badge, optionally tinted with an accent color.
pub fn ui_badge(label: impl Into<String>, accent_hex: Option<u32>) -> AnyElement {
    let text_col = accent_hex.unwrap_or(TEXT_MUTED);
    let bg_col = accent_hex
        .map(|h| c_alpha(h, 0x22))
        .unwrap_or_else(|| c(BTN_BG).into());
    let border_col = accent_hex
        .map(|h| c_alpha(h, 0x55))
        .unwrap_or_else(|| c(BORDER).into());
    div()
        .px_1p5()
        .py(px(1.0))
        .rounded(px(RADIUS_XS))
        .bg(bg_col)
        .border_1()
        .border_color(border_col)
        .font_family(FONT_UI)
        .text_size(font_xs())
        .text_color(c(text_col))
        .child(label.into())
        .into_any_element()
}

/// Builds a color swatch that reports its click position to the picker callback.
pub fn color_swatch(
    id: impl Into<gpui::ElementId>,
    rgba_val: [f32; 4],
    on_open_picker: impl Fn(Point<gpui::Pixels>, &mut Window, &mut App) + 'static,
) -> AnyElement {
    let r = (rgba_val[0].clamp(0.0, 1.0) * 255.0).round() as u32;
    let g = (rgba_val[1].clamp(0.0, 1.0) * 255.0).round() as u32;
    let b = (rgba_val[2].clamp(0.0, 1.0) * 255.0).round() as u32;
    let a = (rgba_val[3].clamp(0.0, 1.0) * 255.0).round() as u32;
    let hex_rgba = (r << 24) | (g << 16) | (b << 8) | a;

    div()
        .id(id)
        .h(px(22.0))
        .w(px(46.0))
        .p(px(2.0))
        .rounded(px(RADIUS_SM))
        .bg(c(SURFACE))
        .border_1()
        .border_color(c(BORDER))
        .hover(|s| s.border_color(c(BORDER_STRONG)))
        .cursor_pointer()
        .on_mouse_down(MouseButton::Left, |_, _, cx| cx.stop_propagation())
        .on_click(move |ev, window, cx| {
            on_open_picker(ev.position(), window, cx);
        })
        .child(
            div()
                .size_full()
                .rounded(px(RADIUS_XS))
                .bg(gpui::rgba(hex_rgba)),
        )
        .into_any_element()
}

/// Builds a collapsible card with an optional contextual menu.
pub fn collapsible_card(
    id: impl Into<gpui::ElementId>,
    title: impl Into<String>,
    ico: Icon,
    accent: u32,
    collapsible: bool,
    collapsed: bool,
    on_toggle: impl Fn(&mut Window, &mut App) + 'static,
    on_menu: Option<Rc<dyn Fn(Point<gpui::Pixels>, &mut Window, &mut App)>>,
    body: AnyElement,
) -> AnyElement {
    let title_str = title.into();
    let id = id.into();
    // Card frame and header. The header contains the accent, title and menu.
    div()
        .rounded(px(RADIUS_MD))
        .bg(c(SURFACE))
        .border_1()
        .border_color(c(BORDER_SUBTLE))
        .overflow_hidden()
        .flex()
        .flex_col()
        .child(
            div()
                .id(id.clone())
                .h(px(28.0))
                .pr_2()
                .bg(c(HEADER_BG))
                .when(!collapsed, |d| {
                    d.border_b_1().border_color(c(BORDER_SUBTLE))
                })
                .flex()
                .items_center()
                .justify_between()
                .cursor_pointer()
                .hover(|s| s.bg(c(BTN_BG)))
                .on_click(move |_, window, cx| on_toggle(window, cx))
                .child(
                    div()
                        .flex()
                        .items_center()
                        .h_full()
                        .gap_1p5()
                        .child(
                            div()
                                .ml(px(1.0))
                                .w(px(3.0))
                                .h(px(18.0))
                                .rounded(px(RADIUS_FULL))
                                .bg(c(accent)),
                        )
                        .when(collapsible, |d| {
                            d.pl_1().child(lucide_icon(
                                if collapsed {
                                    Icon::ChevronRight
                                } else {
                                    Icon::ChevronDown
                                },
                                12.0,
                                TEXT_MUTED,
                            ))
                        })
                        .child(lucide_icon(ico, 13.0, accent))
                        .child(
                            div()
                                .font_family(FONT_UI)
                                .text_size(font_sm())
                                .font_weight(gpui::FontWeight::SEMIBOLD)
                                .text_color(c(TEXT))
                                .child(title_str),
                        ),
                )
                .when_some(on_menu, |d, menu_cb| {
                    d.child(
                        div()
                            .id("card-more-btn")
                            .w(px(20.0))
                            .h(px(20.0))
                            .rounded(px(RADIUS_SM))
                            .flex()
                            .items_center()
                            .justify_center()
                            .hover(|s| s.bg(c(BTN_HOVER)))
                            .on_mouse_down(MouseButton::Left, |_, _, cx| cx.stop_propagation())
                            .on_click(move |ev, window, cx| {
                                cx.stop_propagation();
                                menu_cb(ev.position(), window, cx);
                            })
                            .child(lucide_icon(Icon::Ellipsis, 13.0, TEXT_MUTED)),
                    )
                }),
        )
        // The body is mounted only while the card is expanded.
        .when(!collapsed, |d| {
            d.child(
                div()
                    .p_2p5()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(body)
                    .with_animation(
                        (id, "collapsible-card-body"),
                        crate::ui::motion::panel_entrance_animation(),
                        |body, progress| {
                            body.opacity(progress.clamp(0.0, 1.0))
                                .top(px(5.0 * (1.0 - progress)))
                        },
                    ),
            )
        })
        .into_any_element()
}

/// Builds a progress bar, clamping the fill fraction to the inclusive range 0–1.
pub fn progress_bar(fraction: f32, height_px: f32, accent_hex: u32) -> AnyElement {
    let pct = fraction.clamp(0.0, 1.0);
    div()
        .w_full()
        .h(px(height_px))
        .rounded(px(RADIUS_FULL))
        .bg(c(BTN_BG))
        .border_1()
        .border_color(c(BORDER))
        .overflow_hidden()
        .child(
            div()
                .h_full()
                .w(gpui::relative(pct))
                .rounded(px(RADIUS_FULL))
                .bg(c(accent_hex)),
        )
        .into_any_element()
}
