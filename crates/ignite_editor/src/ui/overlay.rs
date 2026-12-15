#![allow(dead_code)]

use std::cell::RefCell;
use std::rc::Rc;

use gpui::{
    AnyElement, App, Bounds, Entity, IntoElement, MouseButton, ParentElement, Pixels, Point, Size,
    Styled, Window, div, prelude::*, px,
};

use crate::ui::color_picker::ColorPickerPopover;
use crate::ui::context_menu::{ContextMenuState, MenuItem, render_context_menu_tree};
use crate::ui::icons::{Icon, lucide_icon};
use crate::ui::modal::{ModalState, render_modal};
use crate::ui::popover::{
    AnchoredPopoverState, PopoverPlacement, compute_popover_origin, render_anchored_popover_frame,
};
use crate::ui::theme::{
    ACCENT_CAMERA, POPOVER_BG, RADIUS_MD, TEXT, c, font_xs, shadow_popover,
};

#[derive(Clone, Debug)]
pub struct DragGhostState {
    pub position: Point<Pixels>,
    pub icon: Icon,
    pub label: String,
    pub count: usize,
    pub asset_path: Option<String>,
}

#[derive(Default)]
pub struct OverlayState {
    pub context_menu: Option<ContextMenuState>,
    pub anchored_popover: Option<AnchoredPopoverState>,
    pub modal: Option<ModalState>,
    pub color_picker: Option<Entity<ColorPickerPopover>>,
    pub color_picker_anchor: Option<Point<Pixels>>,
    pub drag_ghost: Option<DragGhostState>,
    pub pending_reveal_asset: Option<u64>,
    pub pending_open_timeline: bool,
}

impl OverlayState {
    pub fn open_context_menu(&mut self, anchor: Point<Pixels>, items: Vec<MenuItem>) {
        crate::ui::tooltip::clear_tooltip();
        self.color_picker = None;
        self.color_picker_anchor = None;
        self.anchored_popover = None;
        self.context_menu = Some(ContextMenuState::new(anchor, items));
    }

    pub fn open_anchored_menu(
        &mut self,
        trigger: Bounds<Pixels>,
        placement: PopoverPlacement,
        items: Vec<MenuItem>,
    ) {
        crate::ui::tooltip::clear_tooltip();
        self.color_picker = None;
        self.color_picker_anchor = None;
        self.anchored_popover = None;
        self.context_menu = Some(ContextMenuState::anchored(trigger, placement, items));
    }

    pub fn open_anchored_popover(&mut self, popover: AnchoredPopoverState) {
        crate::ui::tooltip::clear_tooltip();
        self.context_menu = None;
        self.color_picker = None;
        self.color_picker_anchor = None;
        self.anchored_popover = Some(popover);
    }

    pub fn close_anchored_popover(&mut self) {
        self.anchored_popover = None;
    }

    pub fn close_context_menu(&mut self) {
        self.context_menu = None;
    }

    pub fn open_modal(&mut self, modal: ModalState) {
        self.context_menu = None;
        self.anchored_popover = None;
        self.color_picker = None;
        self.color_picker_anchor = None;
        self.modal = Some(modal);
    }

    pub fn close_modal(&mut self) {
        self.modal = None;
    }

    pub fn open_color_picker(
        &mut self,
        anchor: Point<Pixels>,
        initial: [f32; 4],
        with_alpha: bool,
        on_change: Rc<dyn Fn([f32; 4], &mut App)>,
        cx: &mut App,
    ) {
        self.context_menu = None;
        self.anchored_popover = None;
        let picker = cx.new(|cx| ColorPickerPopover::new(initial, with_alpha, on_change, cx));
        self.color_picker = Some(picker);
        self.color_picker_anchor = Some(anchor);
    }

    pub fn close_color_picker(&mut self) {
        self.color_picker = None;
        self.color_picker_anchor = None;
    }

    pub fn dismiss_popovers(&mut self) {
        self.context_menu = None;
        self.anchored_popover = None;
        self.color_picker = None;
        self.color_picker_anchor = None;
    }

    pub fn dismiss_top(&mut self) -> bool {
        if self.context_menu.is_some() {
            self.context_menu = None;
            return true;
        }
        if self.anchored_popover.is_some() {
            self.anchored_popover = None;
            return true;
        }
        if self.color_picker.is_some() {
            self.color_picker = None;
            self.color_picker_anchor = None;
            return true;
        }
        if self.modal.is_some() {
            self.modal = None;
            return true;
        }
        false
    }

    pub fn has_blocking_overlay(&self) -> bool {
        self.context_menu.is_some()
            || self.anchored_popover.is_some()
            || self.modal.is_some()
            || self.color_picker.is_some()
    }
}

pub fn render_overlay_layer(
    overlay: &Rc<RefCell<OverlayState>>,
    viewport: Size<Pixels>,
    window: &mut Window,
    cx: &mut App,
) -> Option<AnyElement> {
    let state = overlay.borrow();
    let has_menu = state.context_menu.is_some();
    let has_popover = state.anchored_popover.is_some();
    let has_modal = state.modal.is_some();
    let has_picker = state.color_picker.is_some();
    let has_ghost = state.drag_ghost.is_some();
    let has_tooltip = !has_menu
        && !has_popover
        && !has_modal
        && !has_picker
        && !has_ghost
        && crate::ui::tooltip::has_active_tooltip();

    if !has_menu && !has_popover && !has_modal && !has_picker && !has_ghost && !has_tooltip {
        return None;
    }

    let mut children: Vec<AnyElement> = Vec::new();

    // Backdrop for modal
    if let Some(modal) = &state.modal {
        let ov_close = overlay.clone();
        children.push(render_modal(
            modal,
            Rc::new(move |_, cx| {
                ov_close.borrow_mut().close_modal();
                cx.refresh_windows();
            }),
            window,
            cx,
        ));
    }

    // Color picker popover
    if let (Some(picker), Some(anchor)) = (&state.color_picker, state.color_picker_anchor) {
        let ov_close = overlay.clone();
        children.push(
            div()
                .id("overlay-picker-backdrop")
                .occlude()
                .absolute()
                .inset_0()
                .on_mouse_down(MouseButton::Left, move |_, _, cx| {
                    ov_close.borrow_mut().close_color_picker();
                    cx.refresh_windows();
                })
                .into_any_element(),
        );
        let vw = f32::from(viewport.width).max(300.0);
        let vh = f32::from(viewport.height).max(300.0);
        let px_x = f32::from(anchor.x).min(vw - 252.0).max(8.0);
        let px_y = f32::from(anchor.y).min(vh - 300.0).max(8.0);
        let picker_el = picker.update(cx, |p, cx| p.render_popover(window, cx));
        children.push(
            div()
                .id("overlay-color-picker")
                .occlude()
                .absolute()
                .left(px(px_x))
                .top(px(px_y))
                .on_mouse_down(MouseButton::Left, |_, _, cx| cx.stop_propagation())
                .child(picker_el)
                .into_any_element(),
        );
    }

    // Anchored custom popover
    if let Some(popover) = &state.anchored_popover {
        let ov_backdrop_l = overlay.clone();
        let ov_backdrop_r = overlay.clone();
        children.push(
            div()
                .id("overlay-popover-backdrop")
                .occlude()
                .absolute()
                .inset_0()
                .on_mouse_down(MouseButton::Left, move |_, _, cx| {
                    ov_backdrop_l.borrow_mut().close_anchored_popover();
                    cx.refresh_windows();
                })
                .on_mouse_down(MouseButton::Right, move |_, _, cx| {
                    ov_backdrop_r.borrow_mut().close_anchored_popover();
                    cx.refresh_windows();
                })
                .into_any_element(),
        );
        let origin = compute_popover_origin(
            popover.trigger,
            popover.width,
            popover.est_height,
            viewport,
            popover.placement,
            popover.gap,
        );
        let content = (popover.renderer)(window, cx);
        children.push(render_anchored_popover_frame(
            "overlay-anchored-popover",
            origin,
            popover.width,
            content,
        ));
    }

    // Context menu popover
    if let Some(menu) = &state.context_menu {
        let ov_backdrop_l = overlay.clone();
        let ov_backdrop_r = overlay.clone();
        children.push(
            div()
                .id("overlay-ctx-backdrop")
                .occlude()
                .absolute()
                .inset_0()
                .on_mouse_down(MouseButton::Left, move |_, _, cx| {
                    ov_backdrop_l.borrow_mut().close_context_menu();
                    cx.refresh_windows();
                })
                .on_mouse_down(MouseButton::Right, move |_, _, cx| {
                    ov_backdrop_r.borrow_mut().close_context_menu();
                    cx.refresh_windows();
                })
                .into_any_element(),
        );

        let ov_close = overlay.clone();
        let ov_path = overlay.clone();
        let menu_layers = render_context_menu_tree(
            menu,
            viewport,
            Rc::new(move |_, cx| {
                ov_close.borrow_mut().close_context_menu();
                cx.refresh_windows();
            }),
            Rc::new(move |path, _, cx| {
                if let Some(m) = &mut ov_path.borrow_mut().context_menu {
                    if m.open_path != path {
                        m.open_path = path;
                        cx.refresh_windows();
                    }
                }
            }),
        );
        children.extend(menu_layers);
    }

    // Drag ghost pill
    if let Some(ghost) = &state.drag_ghost {
        let gx = f32::from(ghost.position.x) + 12.0;
        let gy = f32::from(ghost.position.y) + 12.0;
        let label = if ghost.count > 1 {
            format!("{} (+{})", ghost.label, ghost.count - 1)
        } else {
            ghost.label.clone()
        };
        children.push(
            div()
                .absolute()
                .left(px(gx))
                .top(px(gy))
                .px_2p5()
                .py_1()
                .rounded(px(RADIUS_MD))
                .bg(c(POPOVER_BG))
                .border_1()
                .border_color(c(ACCENT_CAMERA))
                .shadow(shadow_popover())
                .flex()
                .items_center()
                .gap_1p5()
                .text_size(font_xs())
                .text_color(c(TEXT))
                .child(lucide_icon(ghost.icon, 12.0, ACCENT_CAMERA))
                .child(label)
                .into_any_element(),
        );
    }

    // Non-overlapping hover tooltip (above any panel, omitted while blocking overlays or drags are open)
    if has_tooltip {
        if let Some(tip_el) = crate::ui::tooltip::render_active_tooltip(viewport, cx) {
            children.push(tip_el);
        }
    }

    Some(
        div()
            .id("editor-overlay-root")
            .absolute()
            .inset_0()
            .children(children)
            .into_any_element(),
    )
}
