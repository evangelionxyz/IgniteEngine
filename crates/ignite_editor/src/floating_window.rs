//! Floating panel windows used when editor panels are detached from the dock.

use std::cell::{Cell, RefCell};
use std::rc::Rc;

use gpui::{
    App, Context, Entity, EntityId, FocusHandle, Focusable, IntoElement, KeyDownEvent, MouseButton,
    MouseMoveEvent, ParentElement, StyleRefinement, Styled, Window, WindowControlArea, div,
    prelude::*, px,
};

use crate::ui::controls::{ButtonSize, ButtonVariant, ui_button};
use crate::ui::dock::PanelId;
use crate::ui::drag_number::{
    commit_global_numeric_edit, handle_global_numeric_mouse_move, handle_global_numeric_mouse_up,
};
use crate::ui::icons::{Icon, lucide_icon};
use crate::ui::overlay::{
    EditorViewKind, OverlayLayerView, OverlayState, notify_overlay_views, register_editor_view,
    unregister_editor_view,
};
use crate::ui::scrollbar::{handle_global_scrollbar_mouse_move, handle_global_scrollbar_mouse_up};
use crate::ui::theme::{
    BG, BORDER_SUBTLE, BTN_HOVER, FONT_UI, HEADER_BG, PANEL_BG, RADIUS_SM, TEXT, TEXT_SECONDARY, c,
    font_sm,
};
use crate::ui::tooltip::TooltipExt;
use crate::workspace::EditorWorkspace;

/// A GPUI window hosting a detached editor panel.
pub struct FloatingPanelWindow {
    entity_id: EntityId,
    pub panel: PanelId,
    workspace: Entity<EditorWorkspace>,
    overlay: Rc<RefCell<OverlayState>>,
    overlay_layer: Entity<OverlayLayerView>,
    pending_redock: Rc<RefCell<Vec<PanelId>>>,
    pending_float_closed: Rc<RefCell<Vec<PanelId>>>,
    focus_handle: FocusHandle,
    redocked: bool,
}

impl FloatingPanelWindow {
    /// Creates a floating window for the requested panel and initial bounds.
    pub fn new(
        panel: PanelId,
        workspace: Entity<EditorWorkspace>,
        overlay: Rc<RefCell<OverlayState>>,
        pending_redock: Rc<RefCell<Vec<PanelId>>>,
        pending_float_closed: Rc<RefCell<Vec<PanelId>>>,
        cx: &mut Context<Self>,
    ) -> Self {
        let entity_id = cx.entity_id();
        register_editor_view(EditorViewKind::FloatingWindow, entity_id);
        let has_floats = Rc::new(Cell::new(true));
        let overlay_layer =
            cx.new(|cx| OverlayLayerView::new(overlay.clone(), false, has_floats, cx));
        Self {
            entity_id,
            panel,
            workspace,
            overlay,
            overlay_layer,
            pending_redock,
            pending_float_closed,
            focus_handle: cx.focus_handle(),
            redocked: false,
        }
    }
}

impl Drop for FloatingPanelWindow {
    fn drop(&mut self) {
        unregister_editor_view(EditorViewKind::FloatingWindow, self.entity_id);
        if !self.redocked {
            self.pending_float_closed.borrow_mut().push(self.panel);
        }
    }
}

impl Focusable for FloatingPanelWindow {
    fn focus_handle(&self, _cx: &App) -> FocusHandle {
        self.focus_handle.clone()
    }
}

impl Render for FloatingPanelWindow {
    fn render(&mut self, window: &mut Window, cx: &mut Context<Self>) -> impl IntoElement {
        crate::ui::tooltip::begin_workspace_paint();
        let panel = self.panel;
        let is_maximized = window.is_maximized();
        let (title, body_el) = self.workspace.update(cx, |ws, cx| {
            (
                ws.panel_title_for(panel, cx),
                ws.render_panel_content(panel, window, cx),
            )
        });

        let overlay_el = self
            .overlay_layer
            .clone()
            .cached(StyleRefinement::default().absolute().inset_0());

        div()
            .id(("floating-win-root", panel_dom_seed(panel)))
            .track_focus(&self.focus_handle)
            .size_full()
            .bg(c(BG))
            .text_color(c(TEXT))
            .font_family(FONT_UI)
            .flex()
            .flex_col()
            .on_key_down(cx.listener(|this, ev: &KeyDownEvent, _, cx| {
                if ev.keystroke.key == "escape" {
                    let mut ov = this.overlay.borrow_mut();
                    if ov.has_blocking_overlay() {
                        ov.dismiss_popovers();
                        ov.close_modal();
                        notify_overlay_views(cx);
                    }
                }
            }))
            .on_mouse_down(
                MouseButton::Left,
                cx.listener(|this, _, _, cx| {
                    let _ = commit_global_numeric_edit(cx);
                    this.workspace
                        .update(cx, |ws, cx| ws.commit_inspector_numeric_edits(cx));
                    let mut ov = this.overlay.borrow_mut();
                    let mut changed = false;
                    if ov.context_menu.is_some() {
                        ov.close_context_menu();
                        changed = true;
                    }
                    if ov.anchored_popover.is_some() {
                        ov.close_anchored_popover();
                        changed = true;
                    }
                    drop(ov);
                    if changed {
                        notify_overlay_views(cx);
                        cx.notify();
                    }
                }),
            )
            .on_mouse_move(cx.listener(|this, ev: &MouseMoveEvent, _, cx| {
                let _ = crate::ui::canvases::anim_timeline::handle_global_timeline_mouse_move(ev, cx);
                let _ = handle_global_numeric_mouse_move(ev, cx);
                let _ = handle_global_scrollbar_mouse_move(ev.position, cx);
                this.workspace
                    .update(cx, |ws, cx| ws.handle_inspector_scrub_move(ev, cx));
            }))
            .on_mouse_up(
                MouseButton::Left,
                cx.listener(|this, _, window, cx| {
                    let _ = crate::ui::canvases::anim_timeline::handle_global_timeline_mouse_up(cx);
                    let _ = handle_global_numeric_mouse_up(window, cx);
                    let _ = handle_global_scrollbar_mouse_up(cx);
                    this.workspace
                        .update(cx, |ws, cx| ws.handle_inspector_scrub_up(window, cx));
                }),
            )
            // Custom transparent title bar
            .child(
                div()
                    .id("floating-titlebar")
                    .h(px(30.0))
                    .w_full()
                    .pl_2p5()
                    .bg(c(HEADER_BG))
                    .border_b_1()
                    .border_color(c(BORDER_SUBTLE))
                    .flex()
                    .items_center()
                    .justify_between()
                    .child(
                        div()
                            .id("floating-title-drag")
                            .flex_1()
                            .h_full()
                            .flex()
                            .items_center()
                            .gap_1p5()
                            .window_control_area(WindowControlArea::Drag)
                            .child(lucide_icon(panel.icon(), 12.0, TEXT_SECONDARY))
                            .child(
                                div()
                                    .text_size(font_sm())
                                    .font_weight(gpui::FontWeight::MEDIUM)
                                    .text_color(c(TEXT))
                                    .truncate()
                                    .child(title),
                            ),
                    )
                    .child(
                        div()
                            .flex()
                            .items_center()
                            .h_full()
                            .on_mouse_down(MouseButton::Left, |_, _, cx| cx.stop_propagation())
                            .child(
                                div().mr_1().child(
                                    ui_button(
                                        "float-dock-back",
                                        "Dock Back",
                                        ButtonVariant::Secondary,
                                        ButtonSize::Xs,
                                        Some(Icon::ArrowLeft),
                                    )
                                    .on_click(cx.listener(|this, _, window, cx| {
                                        this.redocked = true;
                                        this.pending_redock.borrow_mut().push(this.panel);
                                        window.remove_window();
                                        crate::ui::overlay::notify_editor_views(
                                            EditorViewKind::Workspace,
                                            cx,
                                        );
                                    }))
                                    .with_tooltip(
                                        "float-dock-back",
                                        "Dock Panel Back Into Main Window",
                                    ),
                                ),
                            )
                            .child(
                                div()
                                    .id("float-win-min")
                                    .w(px(34.0))
                                    .h_full()
                                    .flex()
                                    .items_center()
                                    .justify_center()
                                    .cursor_pointer()
                                    .hover(|s| s.bg(c(BTN_HOVER)))
                                    .on_click(|_, window, _| window.minimize_window())
                                    .with_tooltip("float-win-min", "Minimize Window")
                                    .child(lucide_icon(Icon::Minus, 12.0, TEXT_SECONDARY)),
                            )
                            .child(
                                div()
                                    .id("float-win-max")
                                    .w(px(34.0))
                                    .h_full()
                                    .flex()
                                    .items_center()
                                    .justify_center()
                                    .cursor_pointer()
                                    .hover(|s| s.bg(c(BTN_HOVER)))
                                    .on_click(|_, window, _| window.zoom_window())
                                    .with_tooltip(
                                        "float-win-max",
                                        if is_maximized {
                                            "Restore Window"
                                        } else {
                                            "Maximize Window"
                                        },
                                    )
                                    .child(lucide_icon(
                                        if is_maximized {
                                            Icon::Copy
                                        } else {
                                            Icon::Square
                                        },
                                        11.0,
                                        TEXT_SECONDARY,
                                    )),
                            )
                            .child(
                                div()
                                    .id("float-win-close")
                                    .w(px(36.0))
                                    .h_full()
                                    .flex()
                                    .items_center()
                                    .justify_center()
                                    .cursor_pointer()
                                    .hover(|s| s.bg(c(0xC42B1CFF)))
                                    .on_click(cx.listener(|this, _, window, cx| {
                                        if !this.redocked {
                                            this.pending_float_closed.borrow_mut().push(this.panel);
                                            this.redocked = true;
                                        }
                                        window.remove_window();
                                        crate::ui::overlay::notify_editor_views(
                                            EditorViewKind::Workspace,
                                            cx,
                                        );
                                    }))
                                    .with_tooltip("float-win-close", "Close Floating Window")
                                    .child(lucide_icon(Icon::X, 12.0, TEXT)),
                            ),
                    ),
            )
            // Body
            .child(
                div().flex_1().min_h_0().p_1().child(
                    div()
                        .size_full()
                        .rounded(px(RADIUS_SM))
                        .bg(c(PANEL_BG))
                        .border_1()
                        .border_color(c(BORDER_SUBTLE))
                        .overflow_hidden()
                        .child(body_el),
                ),
            )
            .child(overlay_el)
    }
}

fn panel_dom_seed(panel: PanelId) -> usize {
    match panel {
        PanelId::Viewport => 1,
        PanelId::Hierarchy => 2,
        PanelId::Inspector(s) => 100 + s as usize,
        PanelId::ContentBrowser(s) => 200 + s as usize,
        PanelId::Console => 3,
        PanelId::SceneRenderer => 4,
        PanelId::GameViewport => 5,
        PanelId::Network => 6,
        PanelId::AssetRegistry => 7,
        PanelId::AnimTimeline => 8,
        PanelId::Export => 9,
        PanelId::ProjectHub => 10,
        PanelId::CodeEditor => 11,
        PanelId::RmlUiStudio => 12,
        PanelId::UiInspector => 13,
        PanelId::BatchAssetEditor => 14,
        PanelId::AssetEditor(h) => 10_000 + (h as usize & 0xFFFFF),
    }
}
