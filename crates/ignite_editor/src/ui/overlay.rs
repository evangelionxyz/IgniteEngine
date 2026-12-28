#![allow(dead_code)]

//! Shared overlay state and view registration for popovers and floating UI.

use std::cell::{Cell, RefCell};
use std::rc::Rc;

use gpui::{
    AnimationExt, AnyElement, App, Bounds, Context, Entity, EntityId, IntoElement, MouseButton,
    MouseMoveEvent, ParentElement, Pixels, Point, Render, Size, Styled, Window, div, prelude::*,
    px,
};

use crate::ui::color_picker::ColorPickerPopover;
use crate::ui::context_menu::{ContextMenuState, MenuItem, render_context_menu_tree};
use crate::ui::icons::{Icon, lucide_icon};
use crate::ui::modal::{ModalState, render_modal};
use crate::ui::popover::{
    AnchoredPopoverState, PopoverPlacement, compute_popover_origin, render_anchored_popover_frame,
};
use crate::ui::theme::{
    ACCENT_CAMERA, BORDER, POPOVER_BG, RADIUS_MD, STATUS_WARNING, SURFACE, TEXT, TEXT_MUTED,
    TEXT_SECONDARY, c, font_xs, shadow_popover,
};

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
/// Category used to notify the GPUI views that depend on shared editor state.
pub enum EditorViewKind {
    Overlay,
    Workspace,
    Hierarchy,
    Inspector,
    Viewport,
    ContentBrowser,
    AssetRegistry,
    Console,
    SceneRenderer,
    FloatingWindow,
    Network,
    AssetEditor,
}

thread_local! {
    static REGISTERED_VIEWS: RefCell<Vec<(EditorViewKind, EntityId)>> = const { RefCell::new(Vec::new()) };
}

/// Registers a view for notifications of the specified editor-state category.
pub fn register_editor_view(kind: EditorViewKind, id: EntityId) {
    REGISTERED_VIEWS.with(|cell| {
        let mut list = cell.borrow_mut();
        if !list.iter().any(|&(k, eid)| k == kind && eid == id) {
            list.push((kind, id));
        }
    });
}

/// Removes a view from a category's notification list.
pub fn unregister_editor_view(kind: EditorViewKind, id: EntityId) {
    REGISTERED_VIEWS.with(|cell| {
        cell.borrow_mut()
            .retain(|&(k, eid)| !(k == kind && eid == id));
    });
}

/// Notifies all registered views in one category.
pub fn notify_editor_views(kind: EditorViewKind, cx: &mut App) {
    let ids: Vec<EntityId> = REGISTERED_VIEWS.with(|cell| {
        cell.borrow()
            .iter()
            .filter_map(|&(k, id)| if k == kind { Some(id) } else { None })
            .collect()
    });
    for id in ids {
        cx.notify(id);
    }
}

/// Notifies views that render shared overlays.
pub fn notify_overlay_views(cx: &mut App) {
    notify_editor_views(EditorViewKind::Overlay, cx);
}

/// Notifies overlay, Inspector, AssetEditor, and detached window views when an asset drag
/// begins or ends so compatible `ui_asset_slot` drop targets highlight/unhighlight immediately.
pub fn notify_asset_drag_targets(cx: &mut App) {
    notify_editor_views(EditorViewKind::Overlay, cx);
    notify_editor_views(EditorViewKind::Inspector, cx);
    notify_editor_views(EditorViewKind::AssetEditor, cx);
    notify_editor_views(EditorViewKind::FloatingWindow, cx);
}

/// Notifies hierarchy, Inspector, and detached panel views of selection changes.
pub fn notify_selection_views(cx: &mut App) {
    notify_editor_views(EditorViewKind::Hierarchy, cx);
    notify_editor_views(EditorViewKind::Inspector, cx);
    notify_editor_views(EditorViewKind::FloatingWindow, cx);
}

/// Notifies views whose content depends on the active scene.
pub fn notify_scene_views(cx: &mut App) {
    notify_editor_views(EditorViewKind::Workspace, cx);
    notify_editor_views(EditorViewKind::Hierarchy, cx);
    notify_editor_views(EditorViewKind::Inspector, cx);
    notify_editor_views(EditorViewKind::Viewport, cx);
    notify_editor_views(EditorViewKind::FloatingWindow, cx);
}

/// Notifies views that may host a numeric drag edit.
pub fn notify_numeric_host_views(cx: &mut App) {
    notify_editor_views(EditorViewKind::Workspace, cx);
    notify_editor_views(EditorViewKind::Inspector, cx);
    notify_editor_views(EditorViewKind::SceneRenderer, cx);
    notify_editor_views(EditorViewKind::Overlay, cx);
    notify_editor_views(EditorViewKind::FloatingWindow, cx);
    notify_editor_views(EditorViewKind::Network, cx);
    notify_editor_views(EditorViewKind::AssetEditor, cx);
}

/// Renders overlays in a window and unregisters itself when that view is dropped.
pub struct OverlayLayerView {
    entity_id: EntityId,
    overlay: Rc<RefCell<OverlayState>>,
    main_window: bool,
    has_floating_windows: Rc<Cell<bool>>,
}

impl OverlayLayerView {
    /// Creates and registers an overlay layer for a main or floating window.
    pub fn new(
        overlay: Rc<RefCell<OverlayState>>,
        main_window: bool,
        has_floating_windows: Rc<Cell<bool>>,
        cx: &mut Context<Self>,
    ) -> Self {
        let entity_id = cx.entity_id();
        register_editor_view(EditorViewKind::Overlay, entity_id);
        Self {
            entity_id,
            overlay,
            main_window,
            has_floating_windows,
        }
    }
}

impl Drop for OverlayLayerView {
    fn drop(&mut self) {
        unregister_editor_view(EditorViewKind::Overlay, self.entity_id);
    }
}

impl Render for OverlayLayerView {
    fn render(&mut self, window: &mut Window, cx: &mut Context<Self>) -> impl IntoElement {
        let should_show = if self.main_window {
            !self.has_floating_windows.get() || window.is_window_active()
        } else {
            window.is_window_active()
        };
        if !should_show {
            return div().into_any_element();
        }
        render_overlay_layer(&self.overlay, window.viewport_size(), window, cx)
            .unwrap_or_else(|| div().into_any_element())
    }
}

#[derive(Clone, Debug)]
/// Data displayed by the cursor-following ghost during asset or entity dragging.
pub struct DragGhostState {
    pub position: Point<Pixels>,
    pub icon: Icon,
    pub label: String,
    pub count: usize,
    /// Paths carried by a content-browser drag; empty for non-asset ghosts.
    pub asset_paths: Vec<String>,
    /// The single path accepted by viewport drops, when the drag has one asset.
    pub asset_path: Option<String>,
}

#[derive(Clone, Debug, PartialEq)]
/// Non-blocking bottom-right notification shown while opening a project or loading assets.
pub struct LoadingNotificationState {
    pub title: String,
    pub detail: String,
    /// `Some(0.0..=1.0)` for determinate progress, or `None` for an indeterminate bar.
    pub progress: Option<f32>,
    pub count_label: Option<String>,
}

#[derive(Default)]
/// Shared state for transient menus, popovers, modals, and drag feedback.
///
/// Opening one transient surface clears conflicting popovers so only the
/// intended interaction receives input.
pub struct OverlayState {
    pub context_menu: Option<ContextMenuState>,
    pub anchored_popover: Option<AnchoredPopoverState>,
    pub modal: Option<ModalState>,
    pub color_picker: Option<Entity<ColorPickerPopover>>,
    pub color_picker_anchor: Option<Point<Pixels>>,
    pub drag_ghost: Option<DragGhostState>,
    pub loading_notification: Option<LoadingNotificationState>,
    pub pending_reveal_asset: Option<u64>,
    pub pending_open_timeline: bool,
    pub revision: u64,
}

impl OverlayState {
    fn bump(&mut self) {
        self.revision = self.revision.wrapping_add(1);
    }

    /// Opens a pointer-anchored context menu and dismisses competing popovers.
    pub fn open_context_menu(&mut self, anchor: Point<Pixels>, items: Vec<MenuItem>) {
        crate::ui::tooltip::clear_tooltip();
        self.color_picker = None;
        self.color_picker_anchor = None;
        self.anchored_popover = None;
        self.context_menu = Some(ContextMenuState::new(anchor, items));
        self.bump();
    }

    /// Opens a context menu anchored to a control's bounds.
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
        self.bump();
    }

    /// Shows an anchored popover, replacing menus and other popover surfaces.
    pub fn open_anchored_popover(&mut self, popover: AnchoredPopoverState) {
        crate::ui::tooltip::clear_tooltip();
        self.context_menu = None;
        self.color_picker = None;
        self.color_picker_anchor = None;
        self.anchored_popover = Some(popover);
        self.bump();
    }

    /// Closes the anchored popover, if any.
    pub fn close_anchored_popover(&mut self) {
        self.anchored_popover = None;
        self.bump();
    }

    /// Closes the context menu, if any.
    pub fn close_context_menu(&mut self) {
        self.context_menu = None;
        self.bump();
    }

    /// Opens a modal and dismisses competing transient surfaces.
    pub fn open_modal(&mut self, modal: ModalState) {
        self.context_menu = None;
        self.anchored_popover = None;
        self.color_picker = None;
        self.color_picker_anchor = None;
        self.modal = Some(modal);
        self.bump();
    }

    /// Closes the active modal.
    pub fn close_modal(&mut self) {
        self.modal = None;
        self.bump();
    }

    /// Creates and opens a color picker initialized with the supplied RGBA value.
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
        self.bump();
    }

    /// Closes the color picker and clears its anchor.
    pub fn close_color_picker(&mut self) {
        self.color_picker = None;
        self.color_picker_anchor = None;
        self.bump();
    }

    /// Dismisses all popovers and menus without closing a modal.
    pub fn dismiss_popovers(&mut self) {
        self.context_menu = None;
        self.anchored_popover = None;
        self.color_picker = None;
        self.color_picker_anchor = None;
        self.bump();
    }

    /// Dismisses the topmost active overlay and reports whether one was closed.
    pub fn dismiss_top(&mut self) -> bool {
        if self.context_menu.is_some() {
            self.context_menu = None;
            self.bump();
            return true;
        }
        if self.anchored_popover.is_some() {
            self.anchored_popover = None;
            self.bump();
            return true;
        }
        if self.color_picker.is_some() {
            self.color_picker = None;
            self.color_picker_anchor = None;
            self.bump();
            return true;
        }
        if self.modal.is_some() {
            self.modal = None;
            self.bump();
            return true;
        }
        false
    }

    /// Reports whether an active overlay should block interaction with the editor.
    pub fn has_blocking_overlay(&self) -> bool {
        self.context_menu.is_some()
            || self.anchored_popover.is_some()
            || self.modal.is_some()
            || self.color_picker.is_some()
    }
}

/// Composes the active overlay surfaces in display order.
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
    let has_loading = state.loading_notification.is_some();
    let has_tooltip = !has_menu
        && !has_popover
        && !has_modal
        && !has_picker
        && !has_ghost
        && crate::ui::tooltip::has_active_tooltip();

    if !has_menu
        && !has_popover
        && !has_modal
        && !has_picker
        && !has_ghost
        && !has_loading
        && !has_tooltip
    {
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
                notify_overlay_views(cx);
            }),
            window,
            cx,
        ));
    }

    // Color picker popover
    if let (Some(picker), Some(anchor)) = (&state.color_picker, state.color_picker_anchor) {
        let ov_close = overlay.clone();
        let picker_move = picker.clone();
        let picker_up = picker.clone();
        let picker_up_card = picker.clone();
        children.push(
            div()
                .id("overlay-picker-backdrop")
                .occlude()
                .absolute()
                .inset_0()
                .on_mouse_down(MouseButton::Left, move |_, _, cx| {
                    ov_close.borrow_mut().close_color_picker();
                    notify_overlay_views(cx);
                })
                .on_mouse_move(move |ev: &MouseMoveEvent, _, cx| {
                    picker_move.update(cx, |p, cx| {
                        if !p.is_dragging() {
                            return;
                        }
                        if ev.pressed_button != Some(MouseButton::Left) {
                            p.end_drag();
                            return;
                        }
                        p.drag_to(ev.position, cx);
                    });
                })
                .on_mouse_up(MouseButton::Left, move |_, _, cx| {
                    picker_up.update(cx, |p, _| p.end_drag());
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
                .on_mouse_up(MouseButton::Left, move |_, _, cx| {
                    picker_up_card.update(cx, |p, _| p.end_drag());
                })
                .with_animation(
                    "color-picker-enter",
                    crate::ui::surface_entrance_animation(),
                    move |picker, progress| {
                        picker
                            .opacity(progress)
                            .top(px(px_y + 6.0 * (1.0 - progress)))
                    },
                )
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
                    notify_overlay_views(cx);
                })
                .on_mouse_down(MouseButton::Right, move |_, _, cx| {
                    ov_backdrop_r.borrow_mut().close_anchored_popover();
                    notify_overlay_views(cx);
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
                    notify_overlay_views(cx);
                })
                .on_mouse_down(MouseButton::Right, move |_, _, cx| {
                    ov_backdrop_r.borrow_mut().close_context_menu();
                    notify_overlay_views(cx);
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
                notify_overlay_views(cx);
            }),
            Rc::new(move |path, _, cx| {
                if let Some(m) = &mut ov_path.borrow_mut().context_menu {
                    if m.open_path != path {
                        m.open_path = path;
                        notify_overlay_views(cx);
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

    // Non-blocking bottom-right loading notification (projects & async assets)
    if let Some(loading) = &state.loading_notification {
        let bar_w = 256.0_f32;
        let fill_w = match loading.progress {
            Some(p) => (p.clamp(0.0, 1.0) * bar_w).max(8.0),
            None => bar_w * 0.42,
        };
        let bar_color = if loading.progress.is_some() {
            STATUS_WARNING
        } else {
            ACCENT_CAMERA
        };
        let mut header = div()
            .flex()
            .items_center()
            .justify_between()
            .gap_2()
            .child(
                div()
                    .flex()
                    .items_center()
                    .gap_1p5()
                    .min_w_0()
                    .child(lucide_icon(Icon::RefreshCw, 12.0, bar_color))
                    .child(
                        div()
                            .text_size(font_xs())
                            .font_weight(gpui::FontWeight::SEMIBOLD)
                            .text_color(c(TEXT))
                            .truncate()
                            .child(loading.title.clone()),
                    ),
            );
        if let Some(count) = &loading.count_label {
            header = header.child(
                div()
                    .flex_shrink_0()
                    .text_size(font_xs())
                    .text_color(c(TEXT_MUTED))
                    .child(count.clone()),
            );
        }
        let card = div()
            .w(px(280.0))
            .p_2p5()
            .rounded(px(RADIUS_MD))
            .bg(c(POPOVER_BG))
            .border_1()
            .border_color(c(BORDER))
            .shadow(shadow_popover())
            .flex()
            .flex_col()
            .gap_1p5()
            .child(header)
            .child(
                div()
                    .text_size(font_xs())
                    .text_color(c(TEXT_SECONDARY))
                    .truncate()
                    .child(loading.detail.clone()),
            )
            .child(
                div()
                    .w(px(bar_w))
                    .h(px(4.0))
                    .rounded(px(2.0))
                    .bg(c(SURFACE))
                    .overflow_hidden()
                    .child(
                        div()
                            .h_full()
                            .w(px(fill_w))
                            .rounded(px(2.0))
                            .bg(c(bar_color)),
                    ),
            )
            .with_animation(
                "loading-toast-in",
                gpui::Animation::new(std::time::Duration::from_millis(160)),
                |el, delta| el.opacity(delta.clamp(0.0, 1.0)).mt(px((1.0 - delta) * 6.0)),
            );
        children.push(
            div()
                .absolute()
                .bottom(px(32.0))
                .right(px(14.0))
                .child(card)
                .into_any_element(),
        );
    }

    // Non-overlapping hover tooltip (above any panel, omitted while blocking overlays or drags are open)
    if has_tooltip {
        if let Some(tip_el) = crate::ui::tooltip::render_active_tooltip(viewport, window, cx) {
            children.push(tip_el);
        }
    }

    Some(
        div()
            .id("editor-overlay-root")
            .absolute()
            .inset_0()
            // Keep the full-window overlay transparent to ordinary pointer routing.
            // Global mouse handling lives on the workspace so panel drop targets still
            // receive releases before the workspace clears an active drag ghost.
            .children(children)
            .into_any_element(),
    )
}
