#![allow(dead_code)]

//! Tree-structured context menus with actions, shortcuts, and submenus.

use std::rc::Rc;

use gpui::{
    AnimationExt, AnyElement, App, Bounds, IntoElement, MouseButton, MouseDownEvent, ParentElement,
    Pixels, Point, Size, Styled, Window, div, prelude::*, px,
};

use crate::ui::icons::{Icon, lucide_icon};
use crate::ui::popover::{PopoverPlacement, compute_popover_origin};
use crate::ui::theme::{
    BORDER, BTN_HOVER, DANGER_BG, DANGER_TEXT, FONT_UI, POPOVER_BG, RADIUS_MD, RADIUS_SM,
    STATUS_INFO, TEXT, TEXT_DISABLED, TEXT_MUTED, TEXT_SECONDARY, c, font_sm, font_xs,
    shadow_popover,
};

/// Shared callback used by menu actions and toggles.
pub type MenuCallback = Rc<dyn Fn(&mut Window, &mut App)>;

#[derive(Clone)]
/// One actionable, toggled, nested, or decorative row in a context menu.
pub enum MenuItem {
    Action {
        label: String,
        icon: Option<Icon>,
        icon_color: Option<u32>,
        shortcut: &'static str,
        enabled: bool,
        destructive: bool,
        on_click: MenuCallback,
    },
    Toggle {
        label: String,
        checked: bool,
        shortcut: &'static str,
        enabled: bool,
        on_toggle: MenuCallback,
    },
    Submenu {
        label: String,
        icon: Option<Icon>,
        icon_color: Option<u32>,
        enabled: bool,
        items: Vec<MenuItem>,
    },
    Header(String),
    Separator,
}

impl MenuItem {
    /// Creates an enabled action row with no icon or keyboard shortcut.
    pub fn action(label: impl Into<String>, on_click: impl Fn(&mut Window, &mut App) + 'static) -> Self {
        Self::Action {
            label: label.into(),
            icon: None,
            icon_color: None,
            shortcut: "",
            enabled: true,
            destructive: false,
            on_click: Rc::new(on_click),
        }
    }

    /// Adds an icon to action or submenu items; other variants are unchanged.
    pub fn with_icon(mut self, ico: Icon, color: Option<u32>) -> Self {
        match &mut self {
            Self::Action {
                icon, icon_color, ..
            }
            | Self::Submenu {
                icon, icon_color, ..
            } => {
                *icon = Some(ico);
                *icon_color = color;
            }
            _ => {}
        }
        self
    }

    /// Sets the displayed shortcut on action or toggle items.
    pub fn with_shortcut(mut self, sc: &'static str) -> Self {
        match &mut self {
            Self::Action { shortcut, .. } | Self::Toggle { shortcut, .. } => {
                *shortcut = sc;
            }
            _ => {}
        }
        self
    }

    /// Sets whether an action, toggle, or submenu can be activated.
    pub fn enabled(mut self, is_enabled: bool) -> Self {
        match &mut self {
            Self::Action { enabled, .. }
            | Self::Toggle { enabled, .. }
            | Self::Submenu { enabled, .. } => {
                *enabled = is_enabled;
            }
            _ => {}
        }
        self
    }

    /// Marks an action as destructive for warning-style rendering.
    pub fn destructive(mut self) -> Self {
        if let Self::Action { destructive, .. } = &mut self {
            *destructive = true;
        }
        self
    }

    /// Creates a toggle row with the supplied initial checked state.
    pub fn toggle(
        label: impl Into<String>,
        checked: bool,
        on_toggle: impl Fn(&mut Window, &mut App) + 'static,
    ) -> Self {
        Self::Toggle {
            label: label.into(),
            checked,
            shortcut: "",
            enabled: true,
            on_toggle: Rc::new(on_toggle),
        }
    }

    /// Creates an enabled submenu containing the supplied child items.
    pub fn submenu(label: impl Into<String>, items: Vec<MenuItem>) -> Self {
        Self::Submenu {
            label: label.into(),
            icon: None,
            icon_color: None,
            enabled: true,
            items,
        }
    }
}

#[derive(Clone)]
/// Position, placement, contents, and submenu hover path for a context menu.
pub struct ContextMenuState {
    pub anchor: Point<Pixels>,
    pub anchor_bounds: Option<Bounds<Pixels>>,
    pub placement: PopoverPlacement,
    pub items: Vec<MenuItem>,
    /// Index path of currently hovered submenus (e.g. `[2, 0]`)
    pub open_path: Vec<usize>,
    pub width: f32,
}

impl ContextMenuState {
    /// Creates a menu anchored to a pointer position.
    pub fn new(anchor: Point<Pixels>, items: Vec<MenuItem>) -> Self {
        Self {
            anchor,
            anchor_bounds: None,
            placement: PopoverPlacement::BottomStart,
            items,
            open_path: Vec::new(),
            width: 220.0,
        }
    }

    /// Creates a menu positioned relative to a trigger's bounds.
    pub fn anchored(
        trigger: Bounds<Pixels>,
        placement: PopoverPlacement,
        items: Vec<MenuItem>,
    ) -> Self {
        Self {
            anchor: Point::new(trigger.origin.x, trigger.bottom()),
            anchor_bounds: Some(trigger),
            placement,
            items,
            open_path: Vec::new(),
            width: 220.0,
        }
    }
}

fn estimate_menu_height(items: &[MenuItem]) -> f32 {
    let mut h = 8.0;
    for item in items {
        h += match item {
            MenuItem::Separator => 9.0,
            MenuItem::Header(_) => 22.0,
            _ => 26.0,
        };
    }
    h
}

/// Clamps a desired menu origin so the menu remains within the viewport.
pub fn clamp_menu_origin(
    desired: Point<Pixels>,
    menu_w: f32,
    menu_h: f32,
    viewport: Size<Pixels>,
) -> Point<Pixels> {
    let vw = f32::from(viewport.width).max(200.0);
    let vh = f32::from(viewport.height).max(200.0);
    let x = f32::from(desired.x).min(vw - menu_w - 8.0).max(4.0);
    let y = f32::from(desired.y).min(vh - menu_h - 8.0).max(4.0);
    Point::new(px(x), px(y))
}

/// Renders the root context menu and any currently open submenu layers.
pub fn render_context_menu_tree(
    state: &ContextMenuState,
    viewport: Size<Pixels>,
    on_close: Rc<dyn Fn(&mut Window, &mut App)>,
    on_set_open_path: Rc<dyn Fn(Vec<usize>, &mut Window, &mut App)>,
) -> Vec<AnyElement> {
    let mut layers = Vec::new();
    let est_h = estimate_menu_height(&state.items);
    let root_origin = if let Some(trigger) = state.anchor_bounds {
        compute_popover_origin(
            trigger,
            state.width,
            est_h,
            viewport,
            state.placement,
            4.0,
        )
    } else {
        let pt_bounds = Bounds::new(state.anchor, gpui::size(px(0.0), px(0.0)));
        compute_popover_origin(
            pt_bounds,
            state.width,
            est_h,
            viewport,
            PopoverPlacement::BottomStart,
            2.0,
        )
    };
    render_menu_level(
        &state.items,
        root_origin,
        state.width,
        &state.open_path,
        &[],
        viewport,
        &on_close,
        &on_set_open_path,
        &mut layers,
    );
    layers
}

#[allow(clippy::too_many_arguments)]
fn render_menu_level(
    items: &[MenuItem],
    desired_origin: Point<Pixels>,
    width: f32,
    open_path: &[usize],
    prefix_path: &[usize],
    viewport: Size<Pixels>,
    on_close: &Rc<dyn Fn(&mut Window, &mut App)>,
    on_set_open_path: &Rc<dyn Fn(Vec<usize>, &mut Window, &mut App)>,
    out_layers: &mut Vec<AnyElement>,
) {
    let est_h = estimate_menu_height(items);
    let origin = clamp_menu_origin(desired_origin, width, est_h, viewport);
    let depth = prefix_path.len();
    let active_child = open_path.first().copied();

    let mut row_y_offset = 4.0f32;
    let mut submenu_to_render: Option<(&[MenuItem], Point<Pixels>, Vec<usize>)> = None;

    let mut rows = Vec::with_capacity(items.len());
    for (idx, item) in items.iter().enumerate() {
        let mut item_path = prefix_path.to_vec();
        item_path.push(idx);

        match item {
            MenuItem::Separator => {
                row_y_offset += 9.0;
                rows.push(
                    div()
                        .h(px(1.0))
                        .my_1()
                        .mx_1p5()
                        .bg(c(BORDER))
                        .into_any_element(),
                );
            }
            MenuItem::Header(title) => {
                row_y_offset += 22.0;
                rows.push(
                    div()
                        .h(px(22.0))
                        .px_2p5()
                        .flex()
                        .items_center()
                        .text_size(font_xs())
                        .font_weight(gpui::FontWeight::SEMIBOLD)
                        .text_color(c(TEXT_MUTED))
                        .child(title.clone())
                        .into_any_element(),
                );
            }
            MenuItem::Action {
                label,
                icon,
                icon_color,
                shortcut,
                enabled,
                destructive,
                on_click,
            } => {
                let on_close = on_close.clone();
                let on_click = on_click.clone();
                let on_hover_set = on_set_open_path.clone();
                let hover_path = prefix_path.to_vec();
                let ico = *icon;
                let ico_col = icon_color.unwrap_or(if *destructive {
                    DANGER_TEXT
                } else {
                    TEXT_MUTED
                });
                let is_enabled = *enabled;
                let is_destructive = *destructive;
                let sc = *shortcut;
                let lbl = label.clone();
                row_y_offset += 26.0;

                rows.push(
                    div()
                        .id(("ctx-item", depth * 1000 + idx))
                        .h(px(26.0))
                        .mx_1()
                        .px_2()
                        .rounded(px(RADIUS_SM))
                        .flex()
                        .items_center()
                        .justify_between()
                        .gap_2()
                        .font_family(FONT_UI)
                        .text_size(font_sm())
                        .text_color(c(if !is_enabled {
                            TEXT_DISABLED
                        } else if is_destructive {
                            DANGER_TEXT
                        } else {
                            TEXT_SECONDARY
                        }))
                        .when(is_enabled, |s| {
                            s.cursor_pointer()
                                .hover(move |h| {
                                    h.bg(c(if is_destructive { DANGER_BG } else { BTN_HOVER }))
                                        .text_color(c(if is_destructive {
                                            DANGER_TEXT
                                        } else {
                                            TEXT
                                        }))
                                })
                                .on_hover(move |hovered, window, cx| {
                                    if *hovered {
                                        on_hover_set(hover_path.clone(), window, cx);
                                    }
                                })
                                .on_mouse_down(MouseButton::Left, |_: &MouseDownEvent, _, cx| {
                                    cx.stop_propagation();
                                })
                                .on_click(move |_, window, cx| {
                                    on_close(window, cx);
                                    on_click(window, cx);
                                })
                        })
                        .child(
                            div()
                                .flex()
                                .items_center()
                                .gap_2()
                                .min_w_0()
                                .child(if let Some(ic) = ico {
                                    lucide_icon(
                                        ic,
                                        13.0,
                                        if is_enabled { ico_col } else { TEXT_DISABLED },
                                    )
                                    .into_any_element()
                                } else {
                                    div().w(px(13.0)).flex_shrink_0().into_any_element()
                                })
                                .child(div().truncate().child(lbl)),
                        )
                        .when(!sc.is_empty(), |s| {
                            s.child(
                                div()
                                    .text_size(font_xs())
                                    .text_color(c(TEXT_MUTED))
                                    .child(sc),
                            )
                        })
                        .into_any_element(),
                );
            }
            MenuItem::Toggle {
                label,
                checked,
                shortcut,
                enabled,
                on_toggle,
            } => {
                let on_close = on_close.clone();
                let on_toggle = on_toggle.clone();
                let on_hover_set = on_set_open_path.clone();
                let hover_path = prefix_path.to_vec();
                let is_enabled = *enabled;
                let is_checked = *checked;
                let sc = *shortcut;
                let lbl = label.clone();
                row_y_offset += 26.0;

                rows.push(
                    div()
                        .id(("ctx-toggle", depth * 1000 + idx))
                        .h(px(26.0))
                        .mx_1()
                        .px_2()
                        .rounded(px(RADIUS_SM))
                        .flex()
                        .items_center()
                        .justify_between()
                        .gap_2()
                        .font_family(FONT_UI)
                        .text_size(font_sm())
                        .text_color(c(if is_enabled {
                            TEXT_SECONDARY
                        } else {
                            TEXT_DISABLED
                        }))
                        .when(is_enabled, |s| {
                            s.cursor_pointer()
                                .hover(|h| h.bg(c(BTN_HOVER)).text_color(c(TEXT)))
                                .on_hover(move |hovered, window, cx| {
                                    if *hovered {
                                        on_hover_set(hover_path.clone(), window, cx);
                                    }
                                })
                                .on_mouse_down(MouseButton::Left, |_: &MouseDownEvent, _, cx| {
                                    cx.stop_propagation();
                                })
                                .on_click(move |_, window, cx| {
                                    on_close(window, cx);
                                    on_toggle(window, cx);
                                })
                        })
                        .child(
                            div()
                                .flex()
                                .items_center()
                                .gap_2()
                                .min_w_0()
                                .child(if is_checked {
                                    lucide_icon(Icon::Check, 13.0, STATUS_INFO).into_any_element()
                                } else {
                                    div().w(px(13.0)).flex_shrink_0().into_any_element()
                                })
                                .child(div().truncate().child(lbl)),
                        )
                        .when(!sc.is_empty(), |s| {
                            s.child(
                                div()
                                    .text_size(font_xs())
                                    .text_color(c(TEXT_MUTED))
                                    .child(sc),
                            )
                        })
                        .into_any_element(),
                );
            }
            MenuItem::Submenu {
                label,
                icon,
                icon_color,
                enabled,
                items: sub_items,
            } => {
                let is_open = active_child == Some(idx);
                let is_enabled = *enabled;
                let ico = *icon;
                let ico_col = icon_color.unwrap_or(TEXT_MUTED);
                let lbl = label.clone();

                let sub_y = f32::from(origin.y) + row_y_offset - 4.0;
                let vw = f32::from(viewport.width).max(200.0);
                let right_x = f32::from(origin.x) + width - 2.0;
                let sub_x = if right_x + width > vw - 8.0 {
                    (f32::from(origin.x) - width + 2.0).max(4.0)
                } else {
                    right_x
                };

                if is_open && is_enabled {
                    submenu_to_render = Some((
                        sub_items.as_slice(),
                        Point::new(px(sub_x), px(sub_y)),
                        item_path.clone(),
                    ));
                }

                let on_hover_set = on_set_open_path.clone();
                let open_sub_path = item_path.clone();
                row_y_offset += 26.0;

                rows.push(
                    div()
                        .id(("ctx-sub", depth * 1000 + idx))
                        .h(px(26.0))
                        .mx_1()
                        .px_2()
                        .rounded(px(RADIUS_SM))
                        .flex()
                        .items_center()
                        .justify_between()
                        .gap_2()
                        .font_family(FONT_UI)
                        .text_size(font_sm())
                        .bg(c(if is_open { BTN_HOVER } else { POPOVER_BG }))
                        .text_color(c(if !is_enabled {
                            TEXT_DISABLED
                        } else if is_open {
                            TEXT
                        } else {
                            TEXT_SECONDARY
                        }))
                        .when(is_enabled, |s| {
                            s.cursor_pointer()
                                .hover(|h| h.bg(c(BTN_HOVER)).text_color(c(TEXT)))
                                .on_hover(move |hovered, window, cx| {
                                    if *hovered {
                                        on_hover_set(open_sub_path.clone(), window, cx);
                                    }
                                })
                                .on_mouse_down(MouseButton::Left, |_: &MouseDownEvent, _, cx| {
                                    cx.stop_propagation();
                                })
                        })
                        .child(
                            div()
                                .flex()
                                .items_center()
                                .gap_2()
                                .min_w_0()
                                .child(if let Some(ic) = ico {
                                    lucide_icon(
                                        ic,
                                        13.0,
                                        if is_enabled { ico_col } else { TEXT_DISABLED },
                                    )
                                    .into_any_element()
                                } else {
                                    div().w(px(13.0)).flex_shrink_0().into_any_element()
                                })
                                .child(div().truncate().child(lbl)),
                        )
                        .child(lucide_icon(Icon::ChevronRight, 12.0, TEXT_MUTED))
                        .into_any_element(),
                );
            }
        }
    }

    let menu_box = div()
        .id(("ctx-menu-level", depth))
        .occlude()
        .absolute()
        .left(origin.x)
        .top(origin.y)
        .w(px(width))
        .py_1()
        .rounded(px(RADIUS_MD))
        .bg(c(POPOVER_BG))
        .border_1()
        .border_color(c(BORDER))
        .shadow(shadow_popover())
        .flex()
        .flex_col()
        .children(rows)
        .on_mouse_down(MouseButton::Left, |_, _, cx| cx.stop_propagation())
        .on_mouse_down(MouseButton::Right, |_, _, cx| cx.stop_propagation())
        .with_animation(
            ("context-menu-enter", depth),
            crate::ui::surface_entrance_animation(),
            move |menu, progress| {
                menu.opacity(progress)
                    .top(origin.y + px(6.0 * (1.0 - progress)))
            },
        )
        .into_any_element();

    out_layers.push(menu_box);

    if let Some((sub_items, sub_origin, sub_prefix)) = submenu_to_render {
        let rest_path = if open_path.len() > 1 {
            &open_path[1..]
        } else {
            &[]
        };
        render_menu_level(
            sub_items,
            sub_origin,
            width,
            rest_path,
            &sub_prefix,
            viewport,
            on_close,
            on_set_open_path,
            out_layers,
        );
    }
}
