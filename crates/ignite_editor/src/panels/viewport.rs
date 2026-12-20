#![allow(dead_code)]

//! Scene viewport input, camera navigation, and shared-surface presentation.

use std::cell::{Cell, RefCell};
use std::rc::Rc;
use std::time::{Duration, Instant};

use gpui::{
    AnimationExt, App, Bounds, Context, ElementId, EntityId, InteractiveElement, IntoElement,
    KeyDownEvent, KeyUpEvent, MouseButton, MouseDownEvent, MouseMoveEvent, MouseUpEvent,
    ParentElement, Pixels, Point, ScrollEvent, SpringAnimation, SpringConfig, Styled, Window,
    WindowsSharedSurface, div, prelude::*, px, surface,
};

use crate::engine::{EngineBridge, hierarchy_entity_order};
use crate::panels::inspector::InspectorTarget;
use crate::ui::context_menu::MenuItem;
use crate::ui::controls::{
    ButtonSize, ButtonVariant, icon_button, segmented_pill, ui_button, ui_switch,
};
use crate::ui::icons::{Icon, lucide_icon};
use crate::ui::numeric_input::format_compact_float;
use crate::ui::overlay::{
    EditorViewKind, OverlayState, notify_editor_views, notify_overlay_views, notify_scene_views,
    notify_selection_views, register_editor_view, unregister_editor_view,
};
use crate::ui::popover::{
    AnchoredPopoverState, PopoverPlacement, TriggerBoundsMap, get_trigger_bounds,
    new_trigger_bounds_map, track_trigger_bounds, ui_combo_box,
};
use crate::ui::theme::{
    ACCENT_CAMERA, BG, BORDER_SUBTLE, FONT_UI, PANEL_BG, RADIUS_MD, RADIUS_SM, TEXT, TEXT_MUTED,
    TEXT_SECONDARY, c, c_alpha, font_xs, shadow_hud,
};
use crate::ui::tooltip::TooltipExt;

#[cfg(target_os = "windows")]
mod win_cursor {
    #[repr(C)]
    #[derive(Clone, Copy, Default)]
    /// Windows screen coordinates used by the cursor-position bridge.
    pub struct POINT {
        pub x: i32,
        pub y: i32,
    }

    unsafe extern "system" {
        /// Shows or hides the Windows system cursor.
        pub fn ShowCursor(bShow: i32) -> i32;
        /// Reads the current cursor position in screen coordinates.
        pub fn GetCursorPos(lpPoint: *mut POINT) -> i32;
        /// Moves the Windows cursor to screen coordinates.
        pub fn SetCursorPos(X: i32, Y: i32) -> i32;
    }

    /// Reads the current cursor position in screen coordinates.
    pub fn get_cursor_pos() -> Option<(i32, i32)> {
        let mut pt = POINT::default();
        if unsafe { GetCursorPos(&mut pt) } != 0 {
            Some((pt.x, pt.y))
        } else {
            None
        }
    }

    /// Moves the cursor to screen coordinates.
    pub fn set_cursor_pos(x: i32, y: i32) {
        unsafe {
            let _ = SetCursorPos(x, y);
        }
    }

    /// Hides the system cursor.
    pub fn hide_cursor() {
        unsafe {
            for _ in 0..8 {
                if ShowCursor(0) < 0 {
                    break;
                }
            }
        }
    }

    /// Restores the system cursor visibility.
    pub fn show_cursor() {
        unsafe {
            for _ in 0..8 {
                if ShowCursor(1) >= 0 {
                    break;
                }
            }
        }
    }
}

#[cfg(not(target_os = "windows"))]
mod win_cursor {
    /// Reads the cursor position when this platform exposes cursor APIs.
    pub fn get_cursor_pos() -> Option<(i32, i32)> {
        None
    }
    /// Moves the cursor when this platform exposes cursor APIs.
    pub fn set_cursor_pos(_x: i32, _y: i32) {}
    /// Hides the cursor when supported by the current platform.
    pub fn hide_cursor() {}
    /// Shows the cursor when supported by the current platform.
    pub fn show_cursor() {}
}

#[derive(Clone, Copy, Debug)]
struct CamDragState {
    /// SDL mouse-button number currently held by the native camera.
    button: u8,
    /// Desktop cursor position to which the real cursor is returned during virtual dragging.
    anchor_screen: (i32, i32),
    /// Most recent desktop cursor position used to derive the next relative delta.
    last_screen: (i32, i32),
    /// GPUI position where the drag began, used to reject click-sized pointer jitter.
    start_local: Point<Pixels>,
    /// Physical-pixel viewport position accumulated for native input while the OS cursor is hidden.
    virtual_local: (f32, f32),
    /// Whether this drag has crossed the threshold and hidden the OS cursor.
    cursor_hidden: bool,
}

/// Scene viewport that forwards input and displays the engine's shared surface.
pub struct ViewportPanel {
    entity_id: Option<EntityId>,
    engine: Rc<RefCell<EngineBridge>>,
    inspector_target: Rc<RefCell<InspectorTarget>>,
    overlay: Rc<RefCell<OverlayState>>,
    modal_blocking: Rc<Cell<bool>>,
    trigger_bounds: TriggerBoundsMap,
    last_bounds: Rc<RefCell<Bounds<Pixels>>>,
    pending_resize: Rc<RefCell<Option<((u32, u32), Instant)>>>,
    applied_size: Rc<RefCell<(u32, u32)>>,
    last_scroll_delta: Rc<RefCell<(f32, f32)>>,
    right_down_pos: Rc<RefCell<Option<Point<Pixels>>>>,
    cam_drag: Rc<RefCell<Option<CamDragState>>>,
    shared_surface: Option<WindowsSharedSurface>,
    prefab_isolation: (bool, String),
    pub is_hud_gizmo_collapsed: bool,
    pub is_dragging_splitter: bool,
}

impl Drop for ViewportPanel {
    fn drop(&mut self) {
        if let Some(id) = self.entity_id {
            unregister_editor_view(EditorViewKind::Viewport, id);
        }
        self.release_cam_drag();
    }
}

impl ViewportPanel {
    /// Creates a scene viewport with shared engine and frame-state references.
    pub fn new(
        engine: Rc<RefCell<EngineBridge>>,
        inspector_target: Rc<RefCell<InspectorTarget>>,
        cx: &mut Context<Self>,
    ) -> Self {
        let entity_id = cx.entity_id();
        register_editor_view(EditorViewKind::Viewport, entity_id);
        Self {
            entity_id: Some(entity_id),
            engine,
            inspector_target,
            overlay: Rc::new(RefCell::new(OverlayState::default())),
            modal_blocking: Rc::new(Cell::new(false)),
            trigger_bounds: new_trigger_bounds_map(),
            last_bounds: Rc::new(RefCell::new(Bounds::default())),
            pending_resize: Rc::new(RefCell::new(None)),
            applied_size: Rc::new(RefCell::new((0, 0))),
            last_scroll_delta: Rc::new(RefCell::new((0.0, 0.0))),
            right_down_pos: Rc::new(RefCell::new(None)),
            cam_drag: Rc::new(RefCell::new(None)),
            shared_surface: None,
            prefab_isolation: (false, "Prefab".to_string()),
            is_hud_gizmo_collapsed: false,
            is_dragging_splitter: false,
        }
    }

    /// Updates the viewport's latest frame and input snapshot.
    pub fn set_frame_state(
        &mut self,
        surface: Option<WindowsSharedSurface>,
        prefab_isolation: (bool, String),
    ) {
        if surface.is_some() {
            self.shared_surface = surface;
        }
        self.prefab_isolation = prefab_isolation;
    }

    /// Connects the viewport to workspace overlay state.
    pub fn set_overlay(&mut self, overlay: Rc<RefCell<OverlayState>>) {
        self.overlay = overlay;
    }

    /// Sets whether an open modal should block viewport input.
    pub fn set_modal_blocking(&mut self, flag: Rc<Cell<bool>>) {
        self.modal_blocking = flag;
    }

    /// Reports whether camera navigation currently owns a pointer drag.
    pub fn is_camera_dragging(&self) -> bool {
        self.cam_drag.borrow().is_some()
    }

    fn is_input_blocked(&self) -> bool {
        self.modal_blocking.get() || self.overlay.borrow().has_blocking_overlay()
    }

    /// Releases camera drag tracking after the interaction ends.
    pub fn release_cam_drag(&self) {
        if let Some(drag) = self.cam_drag.borrow_mut().take() {
            if drag.cursor_hidden {
                // The cursor may have been warped to keep it inside the viewport. Restore its
                // original desktop position before showing it, then clear SDL's accumulated
                // mouse delta so that the warp is not interpreted as another camera movement.
                win_cursor::set_cursor_pos(drag.anchor_screen.0, drag.anchor_screen.1);
                win_cursor::show_cursor();
            }
            self.engine.borrow().reset_mouse_tracking();
        }
    }

    /// Returns a debounced viewport resize request when ready to apply.
    pub fn take_ready_resize(
        &self,
        now: Instant,
        is_dragging_splitter: bool,
    ) -> Option<(u32, u32)> {
        // Resizing the render target during every splitter frame is expensive and can churn
        // shared surfaces. Wait until the layout has been still for 100 ms, and don't apply a
        // pending size while either the viewport or a dock splitter is actively being resized.
        if self.is_dragging_splitter || is_dragging_splitter {
            return None;
        }
        let pending = *self.pending_resize.borrow();
        if let Some((target_size, at)) = pending {
            if now.duration_since(at) >= Duration::from_millis(100) {
                *self.pending_resize.borrow_mut() = None;
                let cur = *self.applied_size.borrow();
                if target_size != cur {
                    *self.applied_size.borrow_mut() = target_size;
                    return Some(target_size);
                }
            }
        }
        None
    }

    fn local_coords(bounds: &Bounds<Pixels>, pos: Point<Pixels>) -> (f32, f32) {
        // GPUI reports window coordinates; the engine expects viewport-local coordinates.
        // Clamp outside points to the viewport origin so edge drags never send negative pixels.
        (
            (f32::from(pos.x - bounds.origin.x)).max(0.0),
            (f32::from(pos.y - bounds.origin.y)).max(0.0),
        )
    }

    fn open_viewport_context_menu(&self, pos: Point<Pixels>, cx: &mut Context<Self>) {
        let eng_reset = self.engine.clone();
        let eng_g_none = self.engine.clone();
        let eng_g_t = self.engine.clone();
        let eng_g_r = self.engine.clone();
        let eng_g_e = self.engine.clone();
        let eng_g_q = self.engine.clone();
        let eng_g_b = self.engine.clone();
        let eng_snap = self.engine.clone();
        let eng_new = self.engine.clone();
        let tgt_new = self.inspector_target.clone();

        let items = vec![
            MenuItem::action("Create Empty Entity", move |_, cx| {
                if let Some(id) = eng_new.borrow_mut().create_entity("Entity", 0) {
                    *tgt_new.borrow_mut() = InspectorTarget::Entity(id);
                }
                notify_scene_views(cx);
            })
            .with_icon(Icon::Plus, None),
            MenuItem::Separator,
            MenuItem::action("Reset Camera", move |_, cx| {
                eng_reset.borrow().reset_camera();
                notify_editor_views(EditorViewKind::Viewport, cx);
            })
            .with_icon(Icon::RefreshCw, None),
            MenuItem::Separator,
            MenuItem::submenu(
                "Gizmo Mode",
                vec![
                    MenuItem::action("Select", move |_, cx| {
                        eng_g_none.borrow_mut().set_gizmo_operation(-1);
                        notify_editor_views(EditorViewKind::Viewport, cx);
                    })
                    .with_shortcut("Esc"),
                    MenuItem::action("Translate", move |_, cx| {
                        eng_g_t.borrow_mut().set_gizmo_operation(0);
                        notify_editor_views(EditorViewKind::Viewport, cx);
                    })
                    .with_shortcut("T"),
                    MenuItem::action("Rotate", move |_, cx| {
                        eng_g_r.borrow_mut().set_gizmo_operation(1);
                        notify_editor_views(EditorViewKind::Viewport, cx);
                    })
                    .with_shortcut("R"),
                    MenuItem::action("Scale", move |_, cx| {
                        eng_g_e.borrow_mut().set_gizmo_operation(2);
                        notify_editor_views(EditorViewKind::Viewport, cx);
                    })
                    .with_shortcut("E"),
                    MenuItem::action("2D Bounds", move |_, cx| {
                        eng_g_q.borrow_mut().set_gizmo_operation(3);
                        notify_editor_views(EditorViewKind::Viewport, cx);
                    })
                    .with_shortcut("Q"),
                    MenuItem::action("3D Bounds", move |_, cx| {
                        eng_g_b.borrow_mut().set_gizmo_operation(4);
                        notify_editor_views(EditorViewKind::Viewport, cx);
                    })
                    .with_shortcut("B"),
                ],
            )
            .with_icon(Icon::Move, None),
            MenuItem::action("Toggle Snap Grid", move |_, cx| {
                let cur = eng_snap.borrow().snap_enabled;
                eng_snap.borrow_mut().set_snap_enabled(!cur);
                notify_editor_views(EditorViewKind::Viewport, cx);
            })
            .with_icon(Icon::Magnet, None),
        ];

        self.overlay.borrow_mut().open_context_menu(pos, items);
        notify_overlay_views(cx);
        cx.notify();
    }

    fn toggle_snap_popover(&self, fallback: Point<Pixels>, cx: &mut Context<Self>) {
        let already_open = self
            .overlay
            .borrow()
            .anchored_popover
            .as_ref()
            .is_some_and(|p| p.tag == "vp-snap");
        if already_open {
            self.overlay.borrow_mut().close_anchored_popover();
            notify_overlay_views(cx);
            cx.notify();
            return;
        }
        let bounds = get_trigger_bounds(&self.trigger_bounds, "vp-snap-more", fallback);
        let eng = self.engine.clone();
        self.overlay
            .borrow_mut()
            .open_anchored_popover(AnchoredPopoverState {
                tag: "vp-snap".to_string(),
                trigger: bounds,
                placement: PopoverPlacement::BottomStart,
                width: 248.0,
                est_height: 196.0,
                gap: 4.0,
                renderer: Rc::new(move |_, _| render_snap_popover_content(&eng)),
            });
        notify_overlay_views(cx);
        cx.notify();
    }

    fn toggle_camera_settings_popover(&self, fallback: Point<Pixels>, cx: &mut Context<Self>) {
        let already_open = self
            .overlay
            .borrow()
            .anchored_popover
            .as_ref()
            .is_some_and(|p| p.tag == "vp-cam-cfg");
        if already_open {
            self.overlay.borrow_mut().close_anchored_popover();
            notify_overlay_views(cx);
            cx.notify();
            return;
        }
        let bounds = get_trigger_bounds(&self.trigger_bounds, "vp-cam-cfg", fallback);
        let eng = self.engine.clone();
        self.overlay
            .borrow_mut()
            .open_anchored_popover(AnchoredPopoverState {
                tag: "vp-cam-cfg".to_string(),
                trigger: bounds,
                placement: PopoverPlacement::BottomEnd,
                width: 248.0,
                est_height: 235.0,
                gap: 4.0,
                renderer: Rc::new(move |_, _| render_camera_settings_popover_content(&eng)),
            });
        notify_overlay_views(cx);
        cx.notify();
    }

    fn toggle_scalability_popover(&self, fallback: Point<Pixels>, cx: &mut Context<Self>) {
        let already_open = self
            .overlay
            .borrow()
            .anchored_popover
            .as_ref()
            .is_some_and(|p| p.tag == "vp-quality");
        if already_open {
            self.overlay.borrow_mut().close_anchored_popover();
            notify_overlay_views(cx);
            cx.notify();
            return;
        }
        let bounds = get_trigger_bounds(&self.trigger_bounds, "vp-quality", fallback);
        let eng = self.engine.clone();
        let overlay = self.overlay.clone();
        let trigger_bounds = self.trigger_bounds.clone();
        self.overlay
            .borrow_mut()
            .open_anchored_popover(AnchoredPopoverState {
                tag: "vp-quality".to_string(),
                trigger: bounds,
                placement: PopoverPlacement::BottomEnd,
                width: 320.0,
                est_height: 420.0,
                gap: 4.0,
                renderer: Rc::new(move |_, _| {
                    render_scalability_popover_content(&eng, &overlay, &trigger_bounds)
                }),
            });
        notify_overlay_views(cx);
        cx.notify();
    }

    fn toggle_hud_gizmo_collapse(&mut self, cx: &mut Context<Self>) {
        self.is_hud_gizmo_collapsed = !self.is_hud_gizmo_collapsed;
        cx.notify();
    }

    /// Renders the viewport using a shared native surface and input handlers.
    // Scene viewport surface with floating transform and camera toolbars.
    pub fn render_with_surface(
        &mut self,
        shared_surface: Option<WindowsSharedSurface>,
        window: &mut Window,
        cx: &mut Context<Self>,
    ) -> impl IntoElement {
        if self.modal_blocking.get() {
            self.release_cam_drag();
        }

        let last_bounds = self.last_bounds.clone();
        let pending_resize = self.pending_resize.clone();
        let applied_size = self.applied_size.clone();
        let collapsed = self.is_hud_gizmo_collapsed;

        let (nav_mode, gizmo_op, gizmo_mode, snap_enabled, engine_vp_w, engine_vp_h) = {
            let eng = self.engine.borrow();
            (
                eng.nav_mode,
                eng.gizmo_op,
                eng.gizmo_mode,
                eng.snap_enabled,
                eng.viewport_width,
                eng.viewport_height,
            )
        };
        let in_prefab = self.prefab_isolation.0;
        let prefab_name = self.prefab_isolation.1.clone();

        let active_popover_tag = self
            .overlay
            .borrow()
            .anchored_popover
            .as_ref()
            .map(|p| p.tag.clone());

        let eng_sel = self.engine.clone();
        let eng_move = self.engine.clone();
        let eng_rot = self.engine.clone();
        let eng_scale = self.engine.clone();
        let eng_b2d = self.engine.clone();
        let eng_b3d = self.engine.clone();
        let eng_space = self.engine.clone();
        let eng_snap = self.engine.clone();
        let eng_focus = self.engine.clone();

        let scale_factor = window.scale_factor();
        let (vp_w, vp_h) = if let Some(s) = shared_surface {
            (s.width.max(1), s.height.max(1))
        } else {
            (engine_vp_w.max(1), engine_vp_h.max(1))
        };

        let shared_surface_view: gpui::AnyElement = if let Some(shared) = shared_surface {
            surface(shared).size_full().into_any_element()
        } else {
            div()
                .size_full()
                .flex()
                .items_center()
                .justify_center()
                .text_color(c(TEXT_MUTED))
                .text_size(font_xs())
                .child("Waiting for Vulkan offscreen render target...")
                .into_any_element()
        };

        let glass_bg = c_alpha(PANEL_BG, 0xDC);
        let cam_mode_label = match nav_mode {
            1 => "Fly",
            2 => "2D",
            _ => "Orbit",
        };
        let cam_mode_icon = match nav_mode {
            1 => Icon::Wind,
            2 => Icon::Square,
            _ => Icon::Globe,
        };

        let drop_banner: Option<(&'static str, &'static str)> = {
            let hovered = self.last_bounds.borrow().contains(&window.mouse_position());
            if hovered {
                self.overlay
                    .borrow()
                    .drag_ghost
                    .as_ref()
                    .and_then(|g| g.asset_path.as_deref())
                    .and_then(|p| classify_viewport_drop(p, &self.engine.borrow()))
            } else {
                None
            }
        };

        let collapse_icon = if collapsed {
            Icon::ChevronRight
        } else {
            Icon::ChevronLeft
        };

        let collapse_tooltip = if collapsed {
            "Expand gizmo HUD"
        } else {
            "Collapse gizmo HUD"
        };

        div()
            .id("viewport-panel")
            .relative()
            .size_full()
            .bg(c(BG))
            .font_family(FONT_UI)
            .overflow_hidden()
            .on_mouse_down(
                MouseButton::Left,
                cx.listener(|this, ev: &MouseDownEvent, window, cx| {
                    if this.is_input_blocked() {
                        return;
                    }
                    let bounds = *this.last_bounds.borrow();
                    let (lx, ly) = Self::local_coords(&bounds, ev.position);
                    let sf = window.scale_factor();
                    if ev.modifiers.alt {
                        // GPUI may not have delivered the original Alt key-down to the viewport
                        // (for example, if Alt was pressed before focus moved here). Inject the
                        // current modifier snapshot so native camera navigation sees Alt held.
                        this.engine.borrow().inject_key(
                            0x4000_00E2_u32 as i32,
                            true,
                            gpui_mods_to_sdl(&ev.modifiers),
                            false,
                        );
                    }
                    let gizmo_busy = this.engine.borrow().is_gizmo_being_used();
                    if !ev.modifiers.alt && !gizmo_busy {
                        // Picking uses physical pixels; selection modifiers are resolved against
                        // the same depth-first hierarchy order as the hierarchy panel.
                        let mut engine = this.engine.borrow_mut();
                        let precise_pick = ev.modifiers.shift || ev.modifiers.control;
                        let picked =
                            engine.pick_entity(lx * sf, ly * sf, ev.click_count >= 2, precise_pick);
                        let hierarchy = engine.scene_hierarchy();
                        let order = hierarchy_entity_order(&hierarchy);
                        engine.select_entity_with_modifiers(
                            (picked != 0).then_some(picked),
                            ev.modifiers.control,
                            ev.modifiers.shift,
                            &order,
                        );
                        let primary = engine.selected_entity;
                        drop(engine);
                        *this.inspector_target.borrow_mut() = primary
                            .map(InspectorTarget::Entity)
                            .unwrap_or(InspectorTarget::None);
                        notify_selection_views(cx);
                    } else if ev.modifiers.alt && !gizmo_busy && this.engine.borrow().nav_mode == 1
                    {
                        if let Some(anchor_screen) = win_cursor::get_cursor_pos() {
                            *this.cam_drag.borrow_mut() = Some(CamDragState {
                                button: 1,
                                anchor_screen,
                                last_screen: anchor_screen,
                                start_local: ev.position,
                                virtual_local: (lx * sf, ly * sf),
                                cursor_hidden: false,
                            });
                        }
                    }
                    this.engine.borrow().inject_mouse_move(lx * sf, ly * sf);
                    this.engine
                        .borrow()
                        .inject_mouse_button(1, true, lx * sf, ly * sf);
                    cx.notify();
                }),
            )
            .on_mouse_up(
                MouseButton::Left,
                cx.listener(|this, ev: &MouseUpEvent, window, cx| {
                    // Keep the last virtual position before release_cam_drag clears the drag;
                    // the native button-up must use the same coordinate space as its button-down.
                    let drag_snapshot = *this.cam_drag.borrow();
                    let was_dragging = drag_snapshot.is_some_and(|d| d.button == 1);
                    if was_dragging {
                        this.release_cam_drag();
                    }
                    if this.is_input_blocked() && !was_dragging {
                        return;
                    }
                    let bounds = *this.last_bounds.borrow();
                    let (lx, ly) = Self::local_coords(&bounds, ev.position);
                    let sf = window.scale_factor();
                    if !was_dragging {
                        let asset_path_opt = this
                            .overlay
                            .borrow()
                            .drag_ghost
                            .as_ref()
                            .and_then(|g| g.asset_path.clone());
                        if let Some(asset_path) = asset_path_opt {
                            this.overlay.borrow_mut().drag_ghost = None;
                            cx.stop_propagation();
                            let kind_opt = {
                                let eng = this.engine.borrow();
                                classify_viewport_drop(&asset_path, &eng).map(|(k, _)| k)
                            };
                            if let Some(kind) = kind_opt {
                                let dropped = this.engine.borrow_mut().drop_asset_in_viewport(
                                    &asset_path,
                                    lx * sf,
                                    ly * sf,
                                );
                                if kind == "scene" {
                                    *this.inspector_target.borrow_mut() = InspectorTarget::None;
                                } else if let Some(id) = dropped {
                                    *this.inspector_target.borrow_mut() =
                                        InspectorTarget::Entity(id);
                                }
                            }
                            notify_overlay_views(cx);
                            notify_scene_views(cx);
                            return;
                        }
                    }
                    let (vx, vy) = drag_snapshot
                        .filter(|_| was_dragging)
                        .map(|d| d.virtual_local)
                        .unwrap_or((lx * sf, ly * sf));
                    this.engine.borrow().inject_mouse_move(vx, vy);
                    this.engine.borrow().inject_mouse_button(1, false, vx, vy);
                }),
            )
            .on_mouse_down(
                MouseButton::Middle,
                cx.listener(|this, ev: &MouseDownEvent, window, _cx| {
                    if this.is_input_blocked() {
                        return;
                    }
                    let bounds = *this.last_bounds.borrow();
                    let (lx, ly) = Self::local_coords(&bounds, ev.position);
                    let sf = window.scale_factor();
                    if !this.engine.borrow().is_gizmo_being_used() {
                        if let Some(anchor_screen) = win_cursor::get_cursor_pos() {
                            *this.cam_drag.borrow_mut() = Some(CamDragState {
                                button: 2,
                                anchor_screen,
                                last_screen: anchor_screen,
                                start_local: ev.position,
                                virtual_local: (lx * sf, ly * sf),
                                cursor_hidden: false,
                            });
                        }
                    }
                    this.engine.borrow().inject_mouse_move(lx * sf, ly * sf);
                    this.engine
                        .borrow()
                        .inject_mouse_button(2, true, lx * sf, ly * sf);
                }),
            )
            .on_mouse_up(
                MouseButton::Middle,
                cx.listener(|this, ev: &MouseUpEvent, window, _cx| {
                    // Release at the accumulated virtual position, not at the OS cursor's
                    // possibly-warped location, so native input sees a continuous drag.
                    let was_dragging = this.cam_drag.borrow().is_some_and(|d| d.button == 2);
                    let virtual_xy = this.cam_drag.borrow().map(|d| d.virtual_local);
                    if was_dragging {
                        this.release_cam_drag();
                    }
                    if this.is_input_blocked() && !was_dragging {
                        return;
                    }
                    let (vx, vy) = virtual_xy.unwrap_or_else(|| {
                        let bounds = *this.last_bounds.borrow();
                        let (lx, ly) = Self::local_coords(&bounds, ev.position);
                        let sf = window.scale_factor();
                        (lx * sf, ly * sf)
                    });
                    this.engine.borrow().inject_mouse_move(vx, vy);
                    this.engine.borrow().inject_mouse_button(2, false, vx, vy);
                }),
            )
            .on_mouse_down(
                MouseButton::Right,
                cx.listener(|this, ev: &MouseDownEvent, window, _cx| {
                    if this.is_input_blocked() {
                        return;
                    }
                    *this.right_down_pos.borrow_mut() = Some(ev.position);
                    let bounds = *this.last_bounds.borrow();
                    let (lx, ly) = Self::local_coords(&bounds, ev.position);
                    let sf = window.scale_factor();
                    if !this.engine.borrow().is_gizmo_being_used() {
                        if let Some(anchor_screen) = win_cursor::get_cursor_pos() {
                            *this.cam_drag.borrow_mut() = Some(CamDragState {
                                button: 3,
                                anchor_screen,
                                last_screen: anchor_screen,
                                start_local: ev.position,
                                virtual_local: (lx * sf, ly * sf),
                                cursor_hidden: false,
                            });
                        }
                    }
                    this.engine.borrow().inject_mouse_move(lx * sf, ly * sf);
                    this.engine
                        .borrow()
                        .inject_mouse_button(3, true, lx * sf, ly * sf);
                }),
            )
            .on_mouse_up(
                MouseButton::Right,
                cx.listener(|this, ev: &MouseUpEvent, window, cx| {
                    // Snapshot drag state before releasing it: cursor-hidden drags are camera
                    // navigation, while a short, visible right click opens the context menu.
                    let drag_snapshot = *this.cam_drag.borrow();
                    let was_dragging = drag_snapshot.is_some_and(|d| d.button == 3);
                    let was_hidden = drag_snapshot.is_some_and(|d| d.cursor_hidden);
                    if was_dragging {
                        this.release_cam_drag();
                    }
                    let (vx, vy) = drag_snapshot.map(|d| d.virtual_local).unwrap_or_else(|| {
                        let bounds = *this.last_bounds.borrow();
                        let (lx, ly) = Self::local_coords(&bounds, ev.position);
                        let sf = window.scale_factor();
                        (lx * sf, ly * sf)
                    });
                    this.engine.borrow().inject_mouse_move(vx, vy);
                    this.engine.borrow().inject_mouse_button(3, false, vx, vy);

                    let down_pos = this.right_down_pos.borrow_mut().take();
                    if !this.is_input_blocked() && !was_hidden {
                        if let Some(p0) = down_pos {
                            let dx = f32::from(ev.position.x - p0.x);
                            let dy = f32::from(ev.position.y - p0.y);
                            if (dx * dx + dy * dy) <= 16.0 {
                                this.open_viewport_context_menu(ev.position, cx);
                            }
                        }
                    }
                }),
            )
            .on_mouse_move(cx.listener(|this, ev: &MouseMoveEvent, window, cx| {
                if this.is_input_blocked() {
                    this.release_cam_drag();
                    return;
                }
                let cam_drag_snap = *this.cam_drag.borrow();
                if let Some(drag) = cam_drag_snap {
                    cx.stop_propagation();
                    if let Some((cur_x, cur_y)) = win_cursor::get_cursor_pos() {
                        let dx = (cur_x - drag.last_screen.0) as f32;
                        let dy = (cur_y - drag.last_screen.1) as f32;
                        let moved_local_x = f32::from(ev.position.x - drag.start_local.x);
                        let moved_local_y = f32::from(ev.position.y - drag.start_local.y);

                        // Only warp back to anchor when drifting outside a small window
                        // around anchor or outside viewport bounds; calling SetCursorPos
                        // on every move generates synthetic WM_MOUSEMOVE feedback traffic.
                        let bounds = *this.last_bounds.borrow();
                        let near_edge = f32::from(ev.position.x) < f32::from(bounds.origin.x) + 8.0
                            || f32::from(ev.position.x) > f32::from(bounds.right()) - 8.0
                            || f32::from(ev.position.y) < f32::from(bounds.origin.y) + 8.0
                            || f32::from(ev.position.y) > f32::from(bounds.bottom()) - 8.0;
                        let far_from_anchor = (cur_x - drag.anchor_screen.0).abs() > 48
                            || (cur_y - drag.anchor_screen.1).abs() > 48
                            || near_edge;

                        if !drag.cursor_hidden {
                            if (dx * dx + dy * dy) > 6.25
                                || (moved_local_x * moved_local_x + moved_local_y * moved_local_y)
                                    > 6.25
                            {
                                // Accumulate relative desktop motion into a virtual viewport
                                // point. Once movement is intentional, hide the cursor and keep
                                // it near its anchor; camera rotation can then continue without
                                // the OS pointer reaching a screen edge.
                                let next_virtual =
                                    (drag.virtual_local.0 + dx, drag.virtual_local.1 + dy);
                                win_cursor::hide_cursor();
                                let next_last = if far_from_anchor {
                                    win_cursor::set_cursor_pos(
                                        drag.anchor_screen.0,
                                        drag.anchor_screen.1,
                                    );
                                    drag.anchor_screen
                                } else {
                                    (cur_x, cur_y)
                                };
                                *this.cam_drag.borrow_mut() = Some(CamDragState {
                                    cursor_hidden: true,
                                    last_screen: next_last,
                                    virtual_local: next_virtual,
                                    ..drag
                                });
                                this.engine
                                    .borrow()
                                    .inject_mouse_move(next_virtual.0, next_virtual.1);
                            }
                        } else if dx != 0.0 || dy != 0.0 {
                            let next_virtual =
                                (drag.virtual_local.0 + dx, drag.virtual_local.1 + dy);
                            let next_last = if far_from_anchor {
                                win_cursor::set_cursor_pos(
                                    drag.anchor_screen.0,
                                    drag.anchor_screen.1,
                                );
                                drag.anchor_screen
                            } else {
                                (cur_x, cur_y)
                            };
                            *this.cam_drag.borrow_mut() = Some(CamDragState {
                                last_screen: next_last,
                                virtual_local: next_virtual,
                                ..drag
                            });
                            this.engine
                                .borrow()
                                .inject_mouse_move(next_virtual.0, next_virtual.1);
                        }
                        return;
                    }
                }
                let bounds = *this.last_bounds.borrow();
                let (lx, ly) = Self::local_coords(&bounds, ev.position);
                let sf = window.scale_factor();
                this.engine.borrow().inject_mouse_move(lx * sf, ly * sf);
            }))
            .on_scroll(cx.listener(|this, ev: &ScrollEvent, window, _cx| {
                if this.is_input_blocked() {
                    return;
                }
                // GPUI scroll deltas are pixel-based; normalize to wheel-like 32-pixel units
                // and cap large trackpad bursts before forwarding them to the native camera.
                let delta = ev.delta.pixel_delta(px(32.0));
                let dx = (f32::from(delta.x) / 32.0).clamp(-3.0, 3.0);
                let dy = (f32::from(delta.y) / 32.0).clamp(-3.0, 3.0);
                *this.last_scroll_delta.borrow_mut() = (dx, dy);
                // While a camera drag owns the (virtual) cursor, injecting the real cursor
                // position would produce a huge mouse delta and snap the camera rotation.
                let drag_active = this.cam_drag.borrow().is_some();
                if !drag_active {
                    let sf = window.scale_factor();
                    let bounds = *this.last_bounds.borrow();
                    let (lx, ly) = Self::local_coords(&bounds, ev.position);
                    this.engine.borrow().inject_mouse_move(lx * sf, ly * sf);
                }
                this.engine.borrow().inject_mouse_scroll(dx, dy);
            }))
            .on_key_down(cx.listener(|this, ev: &KeyDownEvent, _, _cx| {
                if this.is_input_blocked() {
                    return;
                }
                if let Some(code) = gpui_key_to_sdl(&ev.keystroke.key) {
                    let mods = gpui_mods_to_sdl(&ev.keystroke.modifiers);
                    this.engine
                        .borrow()
                        .inject_key(code, true, mods, ev.is_held);
                }
            }))
            .on_key_up(cx.listener(|this, ev: &KeyUpEvent, _, _cx| {
                if this.modal_blocking.get() {
                    return;
                }
                if let Some(code) = gpui_key_to_sdl(&ev.keystroke.key) {
                    let mods = gpui_mods_to_sdl(&ev.keystroke.modifiers);
                    this.engine.borrow().inject_key(code, false, mods, false);
                }
            }))
            .child(shared_surface_view)
            .child(
                gpui::canvas(
                    move |bounds, _, _| bounds,
                    move |bounds, _, _, _| {
                        *last_bounds.borrow_mut() = bounds;
                        // The engine renders at physical-pixel resolution. Queue size changes
                        // here, then let take_ready_resize debounce them outside active splitter
                        // drags before replacing the shared render surface.
                        let phys_w = (f32::from(bounds.size.width) * scale_factor)
                            .round()
                            .max(64.0) as u32;
                        let phys_h = (f32::from(bounds.size.height) * scale_factor)
                            .round()
                            .max(64.0) as u32;
                        if phys_w != vp_w || phys_h != vp_h {
                            let target = (phys_w, phys_h);
                            if target != *applied_size.borrow() {
                                let mut pending = pending_resize.borrow_mut();
                                let needs_update = pending
                                    .as_ref()
                                    .map(|(sz, _)| *sz != target)
                                    .unwrap_or(true);
                                if needs_update {
                                    *pending = Some((target, Instant::now()));
                                }
                            }
                        } else {
                            *pending_resize.borrow_mut() = None;
                            *applied_size.borrow_mut() = (phys_w, phys_h);
                        }
                    },
                )
                .absolute()
                .inset_0(),
            )
            // Top-left floating HUD toolbar (rounded glass pill)
            .child(
                div()
                    .absolute()
                    .top_2()
                    .left_2()
                    .h(px(28.0))
                    .px_1p5()
                    .rounded(px(RADIUS_MD))
                    .bg(glass_bg)
                    .border_1()
                    .border_color(c(BORDER_SUBTLE))
                    .shadow(shadow_hud())
                    .flex()
                    .items_center()
                    .gap_1()
                    .overflow_hidden()
                    .on_mouse_down(MouseButton::Left, |_, _, cx| cx.stop_propagation())
                    .on_mouse_down(MouseButton::Right, |_, _, cx| cx.stop_propagation())
                    // Render hud when NOT collapsed
                    .when(!collapsed, |hud| {
                        hud.child(
                            div()
                                .flex()
                                .items_center()
                                .gap_1()
                                .child(
                                    ui_combo_box(
                                        "hud-cam-mode",
                                        cam_mode_label,
                                        Some(cam_mode_icon),
                                        false,
                                        None,
                                        "vp-cam-mode",
                                        self.trigger_bounds.clone(),
                                    )
                                    .on_click(cx.listener(
                                        move |this, ev: &gpui::ClickEvent, _, cx| {
                                            let bounds = get_trigger_bounds(
                                                &this.trigger_bounds,
                                                "vp-cam-mode",
                                                ev.position(),
                                            );
                                            let modes = [
                                                ("Orbit Camera", 0, Icon::Globe),
                                                ("Fly Camera (RMB + WASD)", 1, Icon::Wind),
                                                ("2D Ortho Camera", 2, Icon::Square),
                                            ];
                                            let items: Vec<MenuItem> = modes
                                                .into_iter()
                                                .map(|(lbl, mode_id, ico)| {
                                                    let eng = this.engine.clone();
                                                    MenuItem::toggle(
                                                        lbl,
                                                        nav_mode == mode_id,
                                                        move |_, cx| {
                                                            let _ = ico;
                                                            eng.borrow_mut()
                                                                .set_navigation_mode(mode_id);
                                                            notify_editor_views(
                                                                EditorViewKind::Viewport,
                                                                cx,
                                                            );
                                                        },
                                                    )
                                                })
                                                .collect();
                                            this.overlay.borrow_mut().open_anchored_menu(
                                                bounds,
                                                PopoverPlacement::BottomStart,
                                                items,
                                            );
                                            notify_overlay_views(cx);
                                            cx.notify();
                                        },
                                    )),
                                )
                                .child(div().w(px(1.0)).h(px(14.0)).mx_0p5().bg(c(BORDER_SUBTLE)))
                                .child(
                                    segmented_pill("hud-sel", "", Some(Icon::Scan), gizmo_op < 0)
                                        .on_click(cx.listener(move |_, _, _, cx| {
                                            eng_sel.borrow_mut().set_gizmo_operation(-1);
                                            cx.notify();
                                        }))
                                        .with_tooltip("hud-sel", "Select Only (Q)"),
                                )
                                .child(
                                    segmented_pill("hud-move", "", Some(Icon::Move), gizmo_op == 0)
                                        .on_click(cx.listener(move |_, _, _, cx| {
                                            eng_move.borrow_mut().set_gizmo_operation(0);
                                            cx.notify();
                                        }))
                                        .with_tooltip("hud-move", "Translate Gizmo (W)"),
                                )
                                .child(
                                    segmented_pill(
                                        "hud-rot",
                                        "",
                                        Some(Icon::RotateCw),
                                        gizmo_op == 1,
                                    )
                                    .on_click(cx.listener(move |_, _, _, cx| {
                                        eng_rot.borrow_mut().set_gizmo_operation(1);
                                        cx.notify();
                                    }))
                                    .with_tooltip("hud-rot", "Rotate Gizmo (E)"),
                                )
                                .child(
                                    segmented_pill(
                                        "hud-scale",
                                        "",
                                        Some(Icon::Maximize2),
                                        gizmo_op == 2,
                                    )
                                    .on_click(cx.listener(move |_, _, _, cx| {
                                        eng_scale.borrow_mut().set_gizmo_operation(2);
                                        cx.notify();
                                    }))
                                    .with_tooltip("hud-scale", "Scale Gizmo (R)"),
                                )
                                .child(
                                    segmented_pill("hud-b2d", "2D B", None, gizmo_op == 3)
                                        .on_click(cx.listener(move |_, _, _, cx| {
                                            eng_b2d.borrow_mut().set_gizmo_operation(3);
                                            cx.notify();
                                        }))
                                        .with_tooltip("hud-b2d", "2D Bounds Gizmo"),
                                )
                                .child(
                                    segmented_pill("hud-b3d", "3D B", None, gizmo_op == 4)
                                        .on_click(cx.listener(move |_, _, _, cx| {
                                            eng_b3d.borrow_mut().set_gizmo_operation(4);
                                            cx.notify();
                                        }))
                                        .with_tooltip("hud-b3d", "3D Bounds Gizmo"),
                                )
                                .child(div().w(px(1.0)).h(px(14.0)).mx_0p5().bg(c(BORDER_SUBTLE)))
                                .child(
                                    segmented_pill(
                                        "hud-space",
                                        if gizmo_mode == 1 { "Local" } else { "World" },
                                        Some(Icon::Globe),
                                        gizmo_mode == 1,
                                    )
                                    .on_click(cx.listener(move |_, _, _, cx| {
                                        eng_space.borrow_mut().set_gizmo_mode(if gizmo_mode == 1 {
                                            0
                                        } else {
                                            1
                                        });
                                        cx.notify();
                                    }))
                                    .with_tooltip(
                                        "hud-space",
                                        "Toggle World / Local Transform Space",
                                    ),
                                )
                                .child(
                                    segmented_pill(
                                        "hud-snap",
                                        "Snap",
                                        Some(Icon::Magnet),
                                        snap_enabled,
                                    )
                                    .on_click(cx.listener(move |_, _, _, cx| {
                                        eng_snap.borrow_mut().set_snap_enabled(!snap_enabled);
                                        cx.notify();
                                    }))
                                    .with_tooltip("hud-snap", "Toggle Grid Snapping"),
                                )
                                .child(
                                    icon_button(
                                        "hud-snap-more",
                                        Icon::Ellipsis,
                                        active_popover_tag.as_deref() == Some("vp-snap"),
                                        20.0,
                                    )
                                    .relative()
                                    .child(track_trigger_bounds(
                                        "vp-snap-more",
                                        self.trigger_bounds.clone(),
                                    ))
                                    .on_click(cx.listener(|this, ev: &gpui::ClickEvent, _, cx| {
                                        this.toggle_snap_popover(ev.position(), cx);
                                    }))
                                    .with_tooltip(
                                        "hud-snap-more",
                                        "Configure Move / Rotate / Scale Snap Values",
                                    ),
                                )
                                .with_animation(
                                    "gizmo-controls-enter",
                                    crate::ui::surface_entrance_animation(),
                                    |controls, progress| controls.opacity(progress),
                                ),
                        )
                    })
                    .child(
                        icon_button("hud-collapse", collapse_icon, true, 20.0)
                            .relative()
                            .on_click(cx.listener(|this, _, _, cx| {
                                this.toggle_hud_gizmo_collapse(cx);
                            }))
                            .with_tooltip("hud-collapse", collapse_tooltip),
                    )
                    .with_spring(
                        "gizmo-button-container",
                        SpringAnimation::new(SpringConfig::new(320.0, 35.0, 1.0))
                            .to(if collapsed { 32.0 } else { 496.0 }),
                        |button, width| button.w(px(width)),
                    ),
            )
            // Top-right floating HUD (View Presets + Focus + Camera Settings + Quality)
            .child(
                div()
                    .absolute()
                    .top_2()
                    .right_2()
                    .h(px(28.0))
                    .px_1p5()
                    .rounded(px(RADIUS_MD))
                    .bg(glass_bg)
                    .border_1()
                    .border_color(c(BORDER_SUBTLE))
                    .shadow(shadow_hud())
                    .flex()
                    .items_center()
                    .gap_1()
                    .on_mouse_down(MouseButton::Left, |_, _, cx| cx.stop_propagation())
                    .on_mouse_down(MouseButton::Right, |_, _, cx| cx.stop_propagation())
                    .child(
                        ui_combo_box(
                            "hud-view-presets",
                            "View",
                            Some(Icon::Eye),
                            false,
                            None,
                            "vp-view-presets",
                            self.trigger_bounds.clone(),
                        )
                        .on_click(cx.listener(
                            |this, ev: &gpui::ClickEvent, _, cx| {
                                let presets = [
                                    ("Perspective", 0),
                                    ("Top", 1),
                                    ("Bottom", 2),
                                    ("Left", 3),
                                    ("Right", 4),
                                    ("Front", 5),
                                    ("Back", 6),
                                ];
                                let items: Vec<MenuItem> = presets
                                    .into_iter()
                                    .map(|(lbl, p_idx)| {
                                        let eng = this.engine.clone();
                                        MenuItem::action(lbl, move |_, cx| {
                                            eng.borrow().set_camera_view_preset(p_idx);
                                            notify_editor_views(EditorViewKind::Viewport, cx);
                                        })
                                    })
                                    .collect();
                                let bounds = get_trigger_bounds(
                                    &this.trigger_bounds,
                                    "vp-view-presets",
                                    ev.position(),
                                );
                                this.overlay.borrow_mut().open_anchored_menu(
                                    bounds,
                                    PopoverPlacement::BottomEnd,
                                    items,
                                );
                                notify_overlay_views(cx);
                                cx.notify();
                            },
                        )),
                    )
                    .child(
                        icon_button("hud-focus", Icon::Crosshair, false, 20.0)
                            .on_click(cx.listener(move |_, _, _, cx| {
                                eng_focus.borrow().focus_selected_entity();
                                cx.notify();
                            }))
                            .with_tooltip(
                                "hud-focus",
                                "Focus Camera on Selected Entity Bounds (F)",
                            ),
                    )
                    .child(
                        icon_button(
                            "hud-cam-cfg",
                            Icon::Settings,
                            active_popover_tag.as_deref() == Some("vp-cam-cfg"),
                            20.0,
                        )
                        .relative()
                        .child(track_trigger_bounds(
                            "vp-cam-cfg",
                            self.trigger_bounds.clone(),
                        ))
                        .on_click(cx.listener(|this, ev: &gpui::ClickEvent, _, cx| {
                            this.toggle_camera_settings_popover(ev.position(), cx);
                        }))
                        .with_tooltip("hud-cam-cfg", "Editor Camera Speed, FOV & Clip Settings"),
                    )
                    .child(
                        segmented_pill(
                            "hud-scal-btn",
                            "Quality",
                            Some(Icon::Sparkles),
                            active_popover_tag.as_deref() == Some("vp-quality"),
                        )
                        .relative()
                        .child(track_trigger_bounds(
                            "vp-quality",
                            self.trigger_bounds.clone(),
                        ))
                        .on_click(cx.listener(|this, ev: &gpui::ClickEvent, _, cx| {
                            this.toggle_scalability_popover(ev.position(), cx);
                        }))
                        .with_tooltip("hud-scal-btn", "Graphics Quality & Anti-Aliasing Settings"),
                    ),
            )
            // Top-center Prefab Isolation Mode banner
            .when(in_prefab, |this| {
                let eng_save = self.engine.clone();
                let eng_discard = self.engine.clone();
                let tgt_save = self.inspector_target.clone();
                let tgt_discard = self.inspector_target.clone();
                this.child(
                    div()
                        .id("vp-prefab-banner-wrap")
                        .absolute()
                        .top(px(40.0))
                        .left_0()
                        .right_0()
                        .flex()
                        .justify_center()
                        .child(
                            div()
                                .id("vp-prefab-banner")
                                .h(px(28.0))
                                .px_2p5()
                                .rounded(px(RADIUS_MD))
                                .bg(glass_bg)
                                .border_1()
                                .border_color(c(crate::ui::theme::ACCENT_PREFAB))
                                .shadow(shadow_hud())
                                .flex()
                                .items_center()
                                .gap_2()
                                .on_mouse_down(MouseButton::Left, |_, _, cx| cx.stop_propagation())
                                .on_mouse_down(MouseButton::Right, |_, _, cx| cx.stop_propagation())
                                .child(lucide_icon(
                                    Icon::Package,
                                    12.5,
                                    crate::ui::theme::ACCENT_PREFAB,
                                ))
                                .child(
                                    div()
                                        .text_size(font_xs())
                                        .font_weight(gpui::FontWeight::SEMIBOLD)
                                        .text_color(c(crate::ui::theme::ACCENT_PREFAB))
                                        .child(format!("Editing Prefab: {prefab_name}")),
                                )
                                .child(
                                    ui_button(
                                        "vp-prefab-save-exit",
                                        "Save & Exit",
                                        ButtonVariant::Primary,
                                        ButtonSize::Xs,
                                        Some(Icon::Check),
                                    )
                                    .on_click(
                                        move |_, _, cx| {
                                            eng_save.borrow_mut().prefab_exit_isolation(true);
                                            *tgt_save.borrow_mut() = InspectorTarget::None;
                                            notify_scene_views(cx);
                                        },
                                    ),
                                )
                                .child(
                                    ui_button(
                                        "vp-prefab-discard-exit",
                                        "Exit Without Saving",
                                        ButtonVariant::Secondary,
                                        ButtonSize::Xs,
                                        Some(Icon::X),
                                    )
                                    .on_click(
                                        move |_, _, cx| {
                                            eng_discard.borrow_mut().prefab_exit_isolation(false);
                                            *tgt_discard.borrow_mut() = InspectorTarget::None;
                                            notify_scene_views(cx);
                                        },
                                    ),
                                ),
                        ),
                )
            })
            // Bottom Left - Viewport Resolution
            .child(
                div()
                    .absolute()
                    .bottom_2()
                    .left_2()
                    .h(px(26.0))
                    .px_1p5()
                    .rounded(px(RADIUS_MD))
                    .bg(glass_bg)
                    .border_1()
                    .border_color(c(BORDER_SUBTLE))
                    .shadow(shadow_hud())
                    .flex()
                    .items_center()
                    .gap_1p5()
                    .on_mouse_down(MouseButton::Left, |_, _, cx| cx.stop_propagation())
                    .child(
                        div()
                            .px_1()
                            .rounded(px(RADIUS_SM))
                            .text_size(font_xs())
                            .text_color(c(TEXT_SECONDARY))
                            .child(format!("{vp_w}x{vp_h}")),
                    ),
            )
            .when_some(drop_banner, |this, (_, label)| {
                this.child(
                    div()
                        .absolute()
                        .inset_0()
                        .border_2()
                        .border_color(c(crate::ui::theme::PRIMARY_BG))
                        .bg(c_alpha(crate::ui::theme::PRIMARY_BG, 0x16))
                        .flex()
                        .items_end()
                        .justify_center()
                        .pb_8()
                        .child(
                            div()
                                .px_3()
                                .py_1p5()
                                .rounded(px(RADIUS_MD))
                                .bg(c_alpha(PANEL_BG, 0xEE))
                                .border_1()
                                .border_color(c(crate::ui::theme::PRIMARY_BG))
                                .shadow(shadow_hud())
                                .flex()
                                .items_center()
                                .gap_1p5()
                                .text_size(font_xs())
                                .font_weight(gpui::FontWeight::SEMIBOLD)
                                .text_color(c(TEXT))
                                .child(lucide_icon(
                                    Icon::Layers,
                                    13.0,
                                    crate::ui::theme::PRIMARY_BG,
                                ))
                                .child(label),
                        ),
                )
            })
    }
}

fn classify_viewport_drop(
    path: &str,
    engine: &EngineBridge,
) -> Option<(&'static str, &'static str)> {
    let lower = path.to_ascii_lowercase();
    // File extensions recognize external or not-yet-registered assets. For other paths, fall
    // back to the asset registry so only known scene/prefab/mesh types advertise a drop action.
    if lower.ends_with(".ixscene") {
        return Some(("scene", "Drop to Open Scene"));
    }
    if lower.ends_with(".ixprefab") {
        return Some(("prefab", "Drop to Place Prefab"));
    }
    if lower.ends_with(".ixmesh")
        || lower.ends_with(".fbx")
        || lower.ends_with(".gltf")
        || lower.ends_with(".glb")
        || lower.ends_with(".obj")
    {
        return Some(("mesh", "Drop to Place Mesh"));
    }
    if let Some((_, ty)) = engine.asset_handle_by_path(path) {
        return match ty.as_str() {
            "Scene" => Some(("scene", "Drop to Open Scene")),
            "Prefab" => Some(("prefab", "Drop to Place Prefab")),
            "StaticMesh" | "SkeletalMesh" => Some(("mesh", "Drop to Place Mesh")),
            _ => None,
        };
    }
    None
}

// Grid and transform snapping controls.
fn render_snap_popover_content(engine: &Rc<RefCell<EngineBridge>>) -> gpui::AnyElement {
    let (move_snap, rot_snap, scale_snap, snap_on) = {
        let eng = engine.borrow();
        (
            eng.get_snap_value(0),
            eng.get_snap_value(1),
            eng.get_snap_value(2),
            eng.snap_enabled,
        )
    };
    let eng_sw = engine.clone();
    let e_m = engine.clone();
    let e_r = engine.clone();
    let e_s = engine.clone();

    div()
        .p_2p5()
        .flex()
        .flex_col()
        .gap_2()
        .child(
            div()
                .flex()
                .items_center()
                .justify_between()
                .pb_1()
                .border_b_1()
                .border_color(c(BORDER_SUBTLE))
                .child(
                    div()
                        .flex()
                        .items_center()
                        .gap_1p5()
                        .text_size(font_xs())
                        .font_weight(gpui::FontWeight::SEMIBOLD)
                        .text_color(c(TEXT))
                        .child(lucide_icon(Icon::Magnet, 12.0, ACCENT_CAMERA))
                        .child("Grid & Transform Snap"),
                )
                .child(ui_switch("snap-pop-enable", snap_on, move |_, cx| {
                    eng_sw.borrow_mut().set_snap_enabled(!snap_on);
                    notify_editor_views(EditorViewKind::Viewport, cx);
                    notify_overlay_views(cx);
                })),
        )
        .child(snap_row(
            "Translate",
            0,
            move_snap,
            0.25,
            0.05,
            100.0,
            "m",
            &[0.1, 0.25, 0.5, 1.0, 2.0],
            e_m,
        ))
        .child(snap_row(
            "Rotate",
            1,
            rot_snap,
            5.0,
            1.0,
            180.0,
            "deg",
            &[5.0, 15.0, 30.0, 45.0, 90.0],
            e_r,
        ))
        .child(snap_row(
            "Scale",
            2,
            scale_snap,
            0.05,
            0.05,
            10.0,
            "x",
            &[0.1, 0.25, 0.5, 1.0],
            e_s,
        ))
        .into_any_element()
}

#[allow(clippy::too_many_arguments)]
fn snap_row(
    label: &'static str,
    op: i32,
    val: f32,
    step: f32,
    min_v: f32,
    max_v: f32,
    unit: &'static str,
    presets: &'static [f32],
    engine: Rc<RefCell<EngineBridge>>,
) -> gpui::AnyElement {
    let e_dec = engine.clone();
    div()
        .flex()
        .flex_col()
        .gap_1()
        .child(
            div()
                .flex()
                .items_center()
                .justify_between()
                .child(
                    div()
                        .text_size(font_xs())
                        .text_color(c(TEXT_SECONDARY))
                        .child(label),
                )
                .child(crate::ui::drag_number::ui_drag_number_with_steppers(
                    format!("snap-val-{op}"),
                    val,
                    step,
                    min_v,
                    max_v,
                    unit,
                    Some(58.0),
                    false,
                    {
                        let e_snap = e_dec.clone();
                        move |next, cx| {
                            e_snap.borrow().set_snap_value(op, next);
                            notify_overlay_views(cx);
                        }
                    },
                )),
        )
        .child(
            div()
                .flex()
                .items_center()
                .gap_1()
                .children(presets.iter().enumerate().map(|(i, &p)| {
                    let e_p = engine.clone();
                    let active = (val - p).abs() < 0.005;
                    segmented_pill(
                        ElementId::Name(format!("snap-pre-{op}-{i}").into()),
                        format_compact_float(p),
                        None,
                        active,
                    )
                    .on_click(move |_, _, cx| {
                        e_p.borrow().set_snap_value(op, p);
                        notify_overlay_views(cx);
                    })
                })),
        )
        .into_any_element()
}

// Graphics quality presets and individual scalability settings.
fn render_scalability_popover_content(
    engine: &Rc<RefCell<EngineBridge>>,
    overlay: &Rc<RefCell<OverlayState>>,
    trigger_bounds: &TriggerBoundsMap,
) -> gpui::AnyElement {
    let rs = engine.borrow().render_settings_json();
    let scalability = rs.get("scalability").unwrap_or(&serde_json::Value::Null);
    let overall = scalability
        .get("overall")
        .and_then(|v| v.as_i64())
        .unwrap_or(2) as i32;
    let shadow_scalability = scalability
        .get("shadows")
        .and_then(|v| v.as_i64())
        .unwrap_or(2) as i32;
    let gi_scalability = scalability
        .get("globalIllumination")
        .and_then(|v| v.as_i64())
        .unwrap_or(2) as i32;
    let ao_scalability = scalability
        .get("ambientOcclusion")
        .and_then(|v| v.as_i64())
        .unwrap_or(2) as i32;
    let reflection_scalability = scalability
        .get("reflections")
        .and_then(|v| v.as_i64())
        .unwrap_or(2) as i32;
    let resolution_scalability = scalability
        .get("resolutionScale")
        .and_then(|v| v.as_i64())
        .unwrap_or(2) as i32;
    let post_scalability = scalability
        .get("postProcessing")
        .and_then(|v| v.as_i64())
        .unwrap_or(2) as i32;
    let sample_method = rs.get("sampleMethod").and_then(|v| v.as_i64()).unwrap_or(2) as i32;
    let upscaling_mode = rs
        .get("upscalingMode")
        .and_then(|v| v.as_i64())
        .unwrap_or(0)
        .clamp(0, 3) as usize;
    let render_scale = rs
        .get("renderScale")
        .and_then(|v| v.as_f64())
        .unwrap_or(1.0) as f32;
    let ao_mode = rs
        .get("aoModeOverride")
        .and_then(|v| v.as_i64())
        .unwrap_or(-1) as i32;
    let ssr = rs
        .get("enableSSR")
        .and_then(|v| v.as_bool())
        .unwrap_or(true);
    let bloom = rs
        .get("enableBloom")
        .and_then(|v| v.as_bool())
        .unwrap_or(true);
    let eng_bloom = engine.clone();

    div()
        .p_2p5()
        .flex()
        .flex_col()
        .gap_1p5()
        .child(
            div()
                .flex()
                .items_center()
                .gap_1p5()
                .pb_1()
                .border_b_1()
                .border_color(c(BORDER_SUBTLE))
                .text_size(font_xs())
                .font_weight(gpui::FontWeight::SEMIBOLD)
                .text_color(c(TEXT))
                .child(lucide_icon(Icon::Sparkles, 12.0, ACCENT_CAMERA))
                .child("Quality & Scalability"),
        )
        .child(
            div()
                .flex()
                .items_center()
                .justify_between()
                .text_size(font_xs())
                .text_color(c(TEXT_SECONDARY))
                .child("Preset")
                .child(
                    div().flex().gap_1().children(
                        ["Low", "Med", "High", "Ultra"]
                            .iter()
                            .enumerate()
                            .map(|(i, lbl)| {
                                let eng = engine.clone();
                                segmented_pill(("vp-scal", i), *lbl, None, overall == i as i32)
                                    .on_click(move |_, _, cx| {
                                        eng.borrow().apply_scalability_preset(i as i32);
                                        notify_editor_views(EditorViewKind::SceneRenderer, cx);
                                        notify_overlay_views(cx);
                                    })
                            }),
                    ),
                ),
        )
        .child(render_scalability_level_row(
            engine,
            "Shadows",
            "shadows",
            shadow_scalability,
            overall,
        ))
        .child(render_scalability_level_row(
            engine,
            "Global Illumination",
            "globalIllumination",
            gi_scalability,
            overall,
        ))
        .child(render_scalability_ao_row(engine, ao_scalability, overall))
        .child(render_scalability_reflections_row(
            engine,
            reflection_scalability,
            overall,
            ssr,
        ))
        .child(render_scalability_level_row(
            engine,
            "Resolution Scale",
            "resolutionScale",
            resolution_scalability,
            overall,
        ))
        .child(
            div()
                .flex()
                .items_center()
                .justify_between()
                .text_size(font_xs())
                .text_color(c(TEXT_SECONDARY))
                .child("Render Scale")
                .child(crate::ui::drag_number::ui_drag_number_with_steppers(
                    "vp-render-scale",
                    (render_scale * 100.0).round(),
                    2.5,
                    25.0,
                    100.0,
                    "%",
                    Some(68.0),
                    false,
                    {
                        let eng = engine.clone();
                        move |percent, cx| {
                            eng.borrow().set_render_settings_json(
                                &serde_json::json!({ "renderScale": (percent / 100.0).clamp(0.25, 1.0) }),
                            );
                            notify_editor_views(EditorViewKind::SceneRenderer, cx);
                            notify_overlay_views(cx);
                        }
                    },
                )),
        )
        .child(
            div()
                .flex()
                .items_center()
                .justify_between()
                .text_size(font_xs())
                .text_color(c(TEXT_SECONDARY))
                .child("Upscaling Method")
                .child({
                    let options = ["Off", "TAAU", "FSR 1.0", "FSR 3"];
                    let selected = options[upscaling_mode];
                    let trigger_key = "vp-upscaling-method";
                    let eng = engine.clone();
                    let overlay = overlay.clone();
                    let trigger_bounds = trigger_bounds.clone();
                    ui_combo_box(
                        "vp-upscaling-method",
                        selected,
                        None,
                        false,
                        Some(128.0),
                        trigger_key,
                        trigger_bounds.clone(),
                    )
                    .on_click(move |ev: &gpui::ClickEvent, _, cx| {
                        let bounds = get_trigger_bounds(&trigger_bounds, trigger_key, ev.position());
                        let items: Vec<MenuItem> = options
                            .iter()
                            .enumerate()
                            .map(|(index, option)| {
                                let eng = eng.clone();
                                MenuItem::toggle(*option, index == upscaling_mode, move |_, cx| {
                                    eng.borrow().set_render_settings_json(
                                        &serde_json::json!({ "upscalingMode": index }),
                                    );
                                    notify_editor_views(EditorViewKind::SceneRenderer, cx);
                                    notify_overlay_views(cx);
                                })
                            })
                            .collect();
                        overlay.borrow_mut().open_anchored_menu(
                            bounds,
                            PopoverPlacement::BottomStart,
                            items,
                        );
                        notify_overlay_views(cx);
                    })
                }),
        )
        .child(render_scalability_level_row(
            engine,
            "Post Processing",
            "postProcessing",
            post_scalability,
            overall,
        ))
        .child(
            div()
                .flex()
                .items_center()
                .justify_between()
                .text_size(font_xs())
                .text_color(c(TEXT_SECONDARY))
                .child("AA")
                .child(
                    div().flex().gap_1().children(
                        ["Off", "MSAA", "FXAA", "TAA"]
                            .iter()
                            .enumerate()
                            .map(|(i, lbl)| {
                                let eng = engine.clone();
                                segmented_pill(("vp-aa", i), *lbl, None, sample_method == i as i32)
                                    .on_click(move |_, _, cx| {
                                        eng.borrow().set_render_settings_json(
                                            &serde_json::json!({ "sampleMethod": i }),
                                        );
                                        notify_editor_views(EditorViewKind::SceneRenderer, cx);
                                        notify_overlay_views(cx);
                                    })
                            }),
                    ),
                ),
        )
        .child(
            div()
                .flex()
                .items_center()
                .justify_between()
                .text_size(font_xs())
                .text_color(c(TEXT_SECONDARY))
                .child("AO")
                .child(
                    div().flex().gap_1().children(
                        [("Auto", -1), ("Off", 0), ("SSAO", 1), ("GTAO", 2)]
                            .iter()
                            .enumerate()
                            .map(|(i, (lbl, m))| {
                                let eng = engine.clone();
                                let mode = *m;
                                segmented_pill(("vp-ao", i), *lbl, None, ao_mode == mode).on_click(
                                    move |_, _, cx| {
                                        eng.borrow().set_render_settings_json(
                                            &serde_json::json!({ "aoModeOverride": mode }),
                                        );
                                        notify_editor_views(EditorViewKind::SceneRenderer, cx);
                                        notify_overlay_views(cx);
                                    },
                                )
                            }),
                    ),
                ),
        )

        .child(
            div()
                .flex()
                .items_center()
                .justify_between()
                .text_size(font_xs())
                .text_color(c(TEXT_SECONDARY))
                .child("Bloom")
                .child(ui_switch("vp-bloom-sw", bloom, move |_, cx| {
                    eng_bloom
                        .borrow()
                        .set_render_settings_json(&serde_json::json!({ "enableBloom": !bloom }));
                    notify_editor_views(EditorViewKind::SceneRenderer, cx);
                    notify_overlay_views(cx);
                })),
        )
        .into_any_element()
}

fn render_scalability_level_row(
    engine: &Rc<RefCell<EngineBridge>>,
    label: &'static str,
    key: &'static str,
    current: i32,
    overall: i32,
) -> gpui::AnyElement {
    div()
        .flex()
        .items_center()
        .justify_between()
        .text_size(font_xs())
        .text_color(c(TEXT_SECONDARY))
        .child(label)
        .child(
            div()
                .flex()
                .gap_1()
                .children(
                    ["Low", "Med", "High", "Ultra"]
                        .iter()
                        .enumerate()
                        .map(|(idx, name)| {
                            let eng = engine.clone();
                            segmented_pill(
                                format!("vp-scal-level-{key}-{idx}"),
                                *name,
                                None,
                                current == idx as i32,
                            )
                            .on_click(move |_, _, cx| {
                                let mut scalability = serde_json::Map::new();
                                scalability
                                    .insert("overall".to_string(), serde_json::json!(overall));
                                scalability.insert(key.to_string(), serde_json::json!(idx));
                                eng.borrow().set_render_settings_json(
                                    &serde_json::json!({ "scalability": scalability }),
                                );
                                notify_editor_views(EditorViewKind::SceneRenderer, cx);
                                notify_overlay_views(cx);
                            })
                        }),
                ),
        )
        .into_any_element()
}

fn render_scalability_reflections_row(
    engine: &Rc<RefCell<EngineBridge>>,
    current: i32,
    overall: i32,
    enabled: bool,
) -> gpui::AnyElement {
    let selected = if enabled {
        current.clamp(1, 3) as usize
    } else {
        0
    };
    div()
        .flex()
        .items_center()
        .justify_between()
        .text_size(font_xs())
        .text_color(c(TEXT_SECONDARY))
        .child("SSR Quality")
        .child(
            div()
                .flex()
                .gap_1()
                .children(["Off", "Low", "High", "Ultra"].iter().enumerate().map(
                    |(index, label)| {
                        let eng = engine.clone();
                        segmented_pill(("vp-ssr-quality", index), *label, None, selected == index)
                            .on_click(move |_, _, cx| {
                                let mut scalability = serde_json::Map::new();
                                scalability
                                    .insert("overall".to_string(), serde_json::json!(overall));
                                scalability
                                    .insert("reflections".to_string(), serde_json::json!(index));
                                eng.borrow().set_render_settings_json(
                                    &serde_json::json!({ "scalability": scalability }),
                                );
                                notify_editor_views(EditorViewKind::SceneRenderer, cx);
                                notify_overlay_views(cx);
                            })
                    },
                )),
        )
        .into_any_element()
}

fn render_scalability_ao_row(
    engine: &Rc<RefCell<EngineBridge>>,
    current: i32,
    overall: i32,
) -> gpui::AnyElement {
    div()
        .flex()
        .items_center()
        .justify_between()
        .text_size(font_xs())
        .text_color(c(TEXT_SECONDARY))
        .child("Ambient Occlusion")
        .child(
            div()
                .flex()
                .gap_1()
                .children(
                    ["None", "SSAO", "GTAO"]
                        .iter()
                        .enumerate()
                        .map(|(idx, name)| {
                            let eng = engine.clone();
                            segmented_pill(("vp-scal-ao", idx), *name, None, current == idx as i32)
                                .on_click(move |_, _, cx| {
                                    let mut scalability = serde_json::Map::new();
                                    scalability
                                        .insert("overall".to_string(), serde_json::json!(overall));
                                    scalability.insert(
                                        "ambientOcclusion".to_string(),
                                        serde_json::json!(idx),
                                    );
                                    eng.borrow().set_render_settings_json(
                                        &serde_json::json!({ "scalability": scalability }),
                                    );
                                    notify_editor_views(EditorViewKind::SceneRenderer, cx);
                                    notify_overlay_views(cx);
                                })
                        }),
                ),
        )
        .into_any_element()
}

// Scene camera navigation and projection settings.
fn render_camera_settings_popover_content(engine: &Rc<RefCell<EngineBridge>>) -> gpui::AnyElement {
    let cs = engine.borrow().camera_settings_json();
    let fov = cs.get("fov").and_then(|v| v.as_f64()).unwrap_or(60.0) as f32;
    let fly = cs.get("flySpeed").and_then(|v| v.as_f64()).unwrap_or(10.0) as f32;
    let mouse_sens = cs
        .get("mouseSensitivity")
        .and_then(|v| v.as_f64())
        .unwrap_or(0.002) as f32;
    let zoom_sens = cs
        .get("zoomSensitivity")
        .and_then(|v| v.as_f64())
        .unwrap_or(1.5) as f32;
    let inertia = cs
        .get("enableInertia")
        .and_then(|v| v.as_bool())
        .unwrap_or(true);
    let near_p = cs.get("nearPlane").and_then(|v| v.as_f64()).unwrap_or(0.1) as f32;
    let far_p = cs
        .get("farPlane")
        .and_then(|v| v.as_f64())
        .unwrap_or(1000.0) as f32;
    let e_reset = engine.clone();
    let e_in = engine.clone();

    div()
        .p_2p5()
        .flex()
        .flex_col()
        .gap_1p5()
        .child(
            div()
                .flex()
                .items_center()
                .justify_between()
                .pb_1()
                .border_b_1()
                .border_color(c(BORDER_SUBTLE))
                .child(
                    div()
                        .flex()
                        .items_center()
                        .gap_1p5()
                        .text_size(font_xs())
                        .font_weight(gpui::FontWeight::SEMIBOLD)
                        .text_color(c(TEXT))
                        .child(lucide_icon(Icon::Camera, 12.0, ACCENT_CAMERA))
                        .child("Camera Settings"),
                )
                .child(
                    ui_button(
                        "cam-reset-btn",
                        "Reset",
                        ButtonVariant::Ghost,
                        ButtonSize::Xs,
                        Some(Icon::RefreshCw),
                    )
                    .on_click(move |_, _, cx| {
                        e_reset.borrow().reset_camera();
                        notify_overlay_views(cx);
                    }),
                ),
        )
        .child(cam_step_row(
            "FOV",
            fov,
            5.0,
            20.0,
            120.0,
            "deg",
            engine.clone(),
            |val| serde_json::json!({ "fov": val }),
        ))
        .child(cam_step_row(
            "Fly Speed",
            fly,
            2.0,
            1.0,
            100.0,
            "m/s",
            engine.clone(),
            |val| serde_json::json!({ "flySpeed": val }),
        ))
        .child(cam_step_row(
            "Mouse Sens",
            mouse_sens * 1000.0,
            0.5,
            0.5,
            20.0,
            "",
            engine.clone(),
            |val| serde_json::json!({ "mouseSensitivity": val / 1000.0 }),
        ))
        .child(cam_step_row(
            "Zoom Speed",
            zoom_sens,
            0.25,
            0.2,
            10.0,
            "",
            engine.clone(),
            |val| serde_json::json!({ "zoomSensitivity": val }),
        ))
        .child(cam_step_row(
            "Near Clip",
            near_p,
            0.05,
            0.01,
            10.0,
            "",
            engine.clone(),
            |val| serde_json::json!({ "nearPlane": val }),
        ))
        .child(cam_step_row(
            "Far Clip",
            far_p,
            250.0,
            50.0,
            20000.0,
            "",
            engine.clone(),
            |val| serde_json::json!({ "farPlane": val }),
        ))
        .child(
            div()
                .flex()
                .items_center()
                .justify_between()
                .text_size(font_xs())
                .text_color(c(TEXT_SECONDARY))
                .child("Camera Inertia")
                .child(ui_switch("cam-inertia", inertia, move |_, cx| {
                    e_in.borrow().set_camera_settings_json(
                        &serde_json::json!({ "enableInertia": !inertia }),
                    );
                    notify_overlay_views(cx);
                })),
        )
        .into_any_element()
}

#[allow(dead_code)]
fn step_mini_btn(
    id: ElementId,
    label: &'static str,
    on_click: impl Fn(&gpui::ClickEvent, &mut Window, &mut App) + 'static,
) -> gpui::Stateful<gpui::Div> {
    crate::ui::controls::mini_button(id)
        .on_click(on_click)
        .child(label)
}

#[allow(clippy::too_many_arguments)]
fn cam_step_row<F>(
    label: &'static str,
    val: f32,
    step: f32,
    min_v: f32,
    max_v: f32,
    unit: &'static str,
    engine: Rc<RefCell<EngineBridge>>,
    build_json: F,
) -> gpui::AnyElement
where
    F: Fn(f32) -> serde_json::Value + Clone + 'static,
{
    let b_dec = build_json.clone();
    let b_inc = build_json;
    let e_dec = engine.clone();
    let e_inc = engine;
    let _ = (&e_dec, &b_dec, &e_inc, &b_inc);
    crate::ui::property_row::secondary_property_row(
        label,
        crate::ui::drag_number::ui_drag_number_with_steppers(
            format!("cam-val-{label}"),
            val,
            step,
            min_v,
            max_v,
            unit,
            Some(62.0),
            false,
            move |next, cx| {
                e_dec.borrow().set_camera_settings_json(&b_dec(next));
                notify_overlay_views(cx);
            },
        ),
        22.0,
    )
}

/// Converts GPUI modifier flags to SDL modifier bits.
pub fn gpui_mods_to_sdl(mods: &gpui::Modifiers) -> u16 {
    let mut mask = 0u16;
    if mods.shift {
        mask |= 0x0001; // SDL_KMOD_LSHIFT
    }
    if mods.control {
        mask |= 0x0040; // SDL_KMOD_LCTRL
    }
    if mods.alt {
        mask |= 0x0100; // SDL_KMOD_LALT
    }
    mask
}

/// Converts GPUI key names to the SDL3 key codes expected by the native input layer.
///
/// Character keys use their ASCII code, while special keys use SDL's
/// `SDLK_SCANCODE_MASK | scancode` encoding. Unsupported names return `None`
/// rather than injecting a potentially incorrect key.
pub fn gpui_key_to_sdl(key: &str) -> Option<i32> {
    let k = key.to_ascii_lowercase();
    if k.len() == 1 {
        let ch = k.as_bytes()[0];
        if ch.is_ascii_lowercase() || ch.is_ascii_digit() {
            return Some(ch as i32);
        }
    }
    match k.as_str() {
        "return" | "enter" => Some(0x0D),
        "escape" => Some(0x1B),
        "backspace" => Some(0x08),
        "tab" => Some(0x09),
        "space" | " " => Some(0x20),
        "delete" => Some(0x7F),
        "right" => Some(0x4000_004F_u32 as i32),
        "left" => Some(0x4000_0050_u32 as i32),
        "down" => Some(0x4000_0051_u32 as i32),
        "up" => Some(0x4000_0052_u32 as i32),
        "control" | "lctrl" => Some(0x4000_00E0_u32 as i32),
        "shift" | "lshift" => Some(0x4000_00E1_u32 as i32),
        "alt" | "lalt" => Some(0x4000_00E2_u32 as i32),
        "rctrl" => Some(0x4000_00E4_u32 as i32),
        "rshift" => Some(0x4000_00E5_u32 as i32),
        "ralt" => Some(0x4000_00E6_u32 as i32),
        _ => None,
    }
}

impl gpui::Render for ViewportPanel {
    fn render(&mut self, window: &mut Window, cx: &mut Context<Self>) -> impl IntoElement {
        self.render_with_surface(self.shared_surface, window, cx)
    }
}
