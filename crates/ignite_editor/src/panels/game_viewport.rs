#![allow(dead_code)]

//! Runtime game-view panel backed by the engine's primary camera surface.

use std::cell::{Cell, RefCell};
use std::rc::Rc;
use std::time::{Duration, Instant};

use gpui::{
    AnyElement, Bounds, Context, FocusHandle, IntoElement, MouseButton, MouseDownEvent,
    MouseMoveEvent, MouseUpEvent, ObjectFit, ParentElement, Pixels, Point, ScrollEvent, Styled,
    Window, WindowsSharedSurface, div, prelude::*, px, surface,
};

use crate::engine::EngineBridge;
use crate::ui::context_menu::MenuItem;
use crate::ui::controls::segmented_pill;
use crate::ui::icons::Icon;
use crate::ui::mouse_capture::{self, CursorCaptureState};
use crate::ui::overlay::OverlayState;
use crate::ui::popover::{
    PopoverPlacement, TriggerBoundsMap, get_trigger_bounds, new_trigger_bounds_map, ui_combo_box,
};
use crate::ui::theme::{
    ACCENT_CAMERA, BG, FONT_UI, PANEL_BG, TEXT_MUTED, TEXT_SECONDARY, c, font_xs,
};

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
/// Common fixed or native-aspect display formats for the game viewport.
pub enum AspectPreset {
    Free,
    Ratio16x9,
    Ratio16x10,
    Ratio4x3,
    Ratio21x9,
    Ratio1x1,
}

impl AspectPreset {
    /// All aspect choices offered by the game viewport.
    pub const ALL: [AspectPreset; 6] = [
        AspectPreset::Free,
        AspectPreset::Ratio16x9,
        AspectPreset::Ratio16x10,
        AspectPreset::Ratio4x3,
        AspectPreset::Ratio21x9,
        AspectPreset::Ratio1x1,
    ];

    /// Returns the visible label for this aspect preset.
    pub fn label(self) -> &'static str {
        match self {
            AspectPreset::Free => "Free",
            AspectPreset::Ratio16x9 => "16:9",
            AspectPreset::Ratio16x10 => "16:10",
            AspectPreset::Ratio4x3 => "4:3",
            AspectPreset::Ratio21x9 => "21:9",
            AspectPreset::Ratio1x1 => "1:1",
        }
    }

    /// Returns the width-to-height ratio, or `None` for the native aspect.
    pub fn ratio(self) -> Option<f32> {
        match self {
            AspectPreset::Free => None,
            AspectPreset::Ratio16x9 => Some(16.0 / 9.0),
            AspectPreset::Ratio16x10 => Some(16.0 / 10.0),
            AspectPreset::Ratio4x3 => Some(4.0 / 3.0),
            AspectPreset::Ratio21x9 => Some(21.0 / 9.0),
            AspectPreset::Ratio1x1 => Some(1.0),
        }
    }
}

/// Displays the running game's primary-camera output in the editor.
pub struct GameViewportPanel {
    engine: Rc<RefCell<EngineBridge>>,
    overlay: Rc<RefCell<OverlayState>>,
    trigger_bounds: TriggerBoundsMap,
    pub focus_handle: FocusHandle,
    pub aspect: AspectPreset,
    pub last_size: Rc<RefCell<(f32, f32)>>,
    surface_bounds: Rc<RefCell<Bounds<Pixels>>>,
    pending_camera_resize: Rc<RefCell<Option<(u32, u32)>>>,
    applied_camera_size: Rc<Cell<(u32, u32)>>,
    pending_texture_resize: Rc<RefCell<Option<((u32, u32), Instant)>>>,
    applied_size: Rc<RefCell<(u32, u32)>>,
    last_surface_size: Rc<Cell<(u32, u32)>>,
    was_resizing: Cell<bool>,
    shared_surface: Option<WindowsSharedSurface>,
    on_focus_game: Option<Rc<dyn Fn(&mut Window, &mut gpui::App)>>,
    pub is_gameplay_focused: bool,
    capture: RefCell<CursorCaptureState>,
    is_cursor_captured: Cell<bool>,
    last_hwnd: Cell<isize>,
    last_scale_factor: Cell<f32>,
}

impl GameViewportPanel {
    /// Creates a game viewport connected to the engine bridge.
    pub fn new(engine: Rc<RefCell<EngineBridge>>, cx: &mut Context<Self>) -> Self {
        Self {
            engine,
            overlay: Rc::new(RefCell::new(OverlayState::default())),
            trigger_bounds: new_trigger_bounds_map(),
            focus_handle: cx.focus_handle(),
            aspect: AspectPreset::Free,
            last_size: Rc::new(RefCell::new((640.0, 360.0))),
            surface_bounds: Rc::new(RefCell::new(Bounds::default())),
            pending_camera_resize: Rc::new(RefCell::new(None)),
            applied_camera_size: Rc::new(Cell::new((0, 0))),
            pending_texture_resize: Rc::new(RefCell::new(None)),
            applied_size: Rc::new(RefCell::new((0, 0))),
            last_surface_size: Rc::new(Cell::new((0, 0))),
            was_resizing: Cell::new(false),
            shared_surface: None,
            on_focus_game: None,
            is_gameplay_focused: false,
            capture: RefCell::new(CursorCaptureState::default()),
            is_cursor_captured: Cell::new(false),
            last_hwnd: Cell::new(0),
            last_scale_factor: Cell::new(1.0),
        }
    }

    /// Computes the Game Viewport surface rectangle in physical Win32 screen coordinates.
    pub fn game_viewport_screen_rect(&self) -> Option<mouse_capture::ScreenRect> {
        let b = *self.surface_bounds.borrow();
        mouse_capture::client_bounds_to_screen_rect(
            self.last_hwnd.get(),
            f32::from(b.origin.x),
            f32::from(b.origin.y),
            f32::from(b.size.width),
            f32::from(b.size.height),
            self.last_scale_factor.get(),
        )
    }

    /// Releases any active OS cursor clip/hide capture.
    pub fn release_capture(&self) {
        self.capture.borrow_mut().end();
        self.is_cursor_captured.set(false);
    }

    /// Polls cursor confinement & relative mouse deltas during focused Play mode:
    /// - Locked/Disabled cursor mode (`2`/`3`): hides cursor, confines inside Game Viewport, warps to center for delta look.
    /// - Normal/Hidden cursor mode (`0`/`1`): keeps cursor VISIBLE while strictly confined inside Game Viewport for UI clicks.
    /// - Shift+F1 / Stop / unfocused: releases OS clip and restores cursor visibility.
    pub fn poll_game_capture(&self, window_focused: bool, gameplay_focused: bool) {
        let (scene_playing, effective_mode) = {
            let eng = self.engine.borrow();
            (
                eng.scene_state() != crate::engine::SceneState::Edit,
                eng.input_get_cursor_mode(),
            )
        };

        if window_focused && gameplay_focused && scene_playing {
            let rect_opt = self.game_viewport_screen_rect();
            let wants_locked_hidden = effective_mode == 2 || effective_mode == 3;

            let mut cap = self.capture.borrow_mut();
            if wants_locked_hidden {
                let just_locked = if let Some(rect) = rect_opt {
                    cap.lock_and_hide(rect, None)
                } else if !cap.is_active() {
                    if let Some((sx, sy)) = mouse_capture::get_cursor_pos() {
                        cap.begin(sx, sy);
                        true
                    } else {
                        false
                    }
                } else {
                    false
                };
                if !just_locked {
                    if let Some((dx, dy)) = cap.poll_delta() {
                        self.engine.borrow().game_viewport_inject_mouse_delta(dx, dy);
                    }
                }
                self.is_cursor_captured.set(cap.is_locked_hidden());
            } else {
                if let Some(rect) = rect_opt {
                    cap.confine_visible(rect);
                } else {
                    cap.end();
                }
                self.is_cursor_captured.set(false);
            }
        } else {
            self.capture.borrow_mut().end();
            self.is_cursor_captured.set(false);
        }
    }

    /// Registers a callback invoked when the user clicks the Game Viewport surface to focus gameplay.
    pub fn set_on_focus_game(&mut self, cb: Rc<dyn Fn(&mut Window, &mut gpui::App)>) {
        self.on_focus_game = Some(cb);
    }

    /// Updates visual indicator for active gameplay input focus.
    pub fn set_gameplay_focused(&mut self, focused: bool) {
        self.is_gameplay_focused = focused;
    }

    /// Replaces the shared render surface presented by the viewport.
    pub fn set_shared_surface(&mut self, surface: Option<WindowsSharedSurface>) {
        self.shared_surface = surface;
    }

    /// Connects the viewport to the workspace's shared overlay state.
    pub fn set_overlay(&mut self, overlay: Rc<RefCell<OverlayState>>) {
        self.overlay = overlay;
    }

    fn local_coords(bounds: &Bounds<Pixels>, pos: Point<Pixels>, scale_factor: f32) -> (f32, f32) {
        let lx = (f32::from(pos.x) - f32::from(bounds.origin.x))
            .clamp(0.0, f32::from(bounds.size.width).max(1.0));
        let ly = (f32::from(pos.y) - f32::from(bounds.origin.y))
            .clamp(0.0, f32::from(bounds.size.height).max(1.0));
        (lx * scale_factor, ly * scale_factor)
    }

    /// Returns a live camera-projection resize immediately (even while dragging).
    pub fn take_camera_resize(&self) -> Option<(u32, u32)> {
        let target = self.pending_camera_resize.borrow_mut().take()?;
        if target != self.applied_camera_size.get() {
            self.applied_camera_size.set(target);
            return Some(target);
        }
        None
    }

    /// Defers GPU texture reallocation until mouse-up (or brief settle for non-drag discrete resizes).
    pub fn take_texture_resize(
        &self,
        now: Instant,
        is_actively_resizing: bool,
    ) -> Option<(u32, u32)> {
        let prev = self.was_resizing.replace(is_actively_resizing);
        if is_actively_resizing {
            return None;
        }
        let pending = *self.pending_texture_resize.borrow();
        let (target_size, changed_at) = pending?;
        if !prev && now.duration_since(changed_at) < Duration::from_millis(32) {
            return None;
        }
        *self.pending_texture_resize.borrow_mut() = None;
        if target_size != self.last_surface_size.get() {
            *self.applied_size.borrow_mut() = target_size;
            return Some(target_size);
        }
        None
    }

    /// Renders the game surface with aspect-ratio and camera controls.
    pub fn render_panel(
        &mut self,
        shared_surface: Option<WindowsSharedSurface>,
        window: &mut Window,
        cx: &mut Context<Self>,
    ) -> impl IntoElement {
        let (has_cam, use_cam, cam_name, cam_fov, _scene_state) = {
            let eng = self.engine.borrow();
            let info = eng.primary_camera_info_json();
            let has_cam = info
                .get("hasPrimaryCamera")
                .and_then(|v| v.as_bool())
                .unwrap_or(false);
            let name = info
                .get("name")
                .and_then(|v| v.as_str())
                .unwrap_or("None")
                .to_string();
            let fov = info.get("fov").and_then(|v| v.as_f64()).unwrap_or(60.0) as f32;
            (
                has_cam,
                eng.get_use_primary_camera(),
                name,
                fov,
                eng.scene_state(),
            )
        };

        let last_size_ref = self.last_size.clone();
        let surface_bounds_ref = self.surface_bounds.clone();
        let pending_camera_resize = self.pending_camera_resize.clone();
        let applied_camera_size = self.applied_camera_size.clone();
        let pending_texture_resize = self.pending_texture_resize.clone();
        let applied_size = self.applied_size.clone();
        let scale_factor = window.scale_factor();
        self.last_scale_factor.set(scale_factor);
        #[cfg(target_os = "windows")]
        {
            use raw_window_handle::{HasWindowHandle, RawWindowHandle};
            if let Ok(handle) = window.window_handle() {
                if let RawWindowHandle::Win32(win32) = handle.as_raw() {
                    self.last_hwnd.set(win32.hwnd.get());
                }
            }
        }
        self.engine.borrow().set_game_viewport_dpi_scale(scale_factor);

        let (avail_w, avail_h) = *self.last_size.borrow();
        let (target_w, target_h) = match self.aspect.ratio() {
            None => (avail_w.max(32.0), avail_h.max(32.0)),
            Some(r) => {
                let w = avail_w.max(32.0);
                let h = avail_h.max(32.0);
                if (w / h) > r {
                    ((h * r).max(32.0), h)
                } else {
                    (w, (w / r).max(32.0))
                }
            }
        };

        let surf_w_h = shared_surface
            .map(|s| (s.width.max(1), s.height.max(1)))
            .unwrap_or((0, 0));
        self.last_surface_size.set(surf_w_h);

        let surf_el: AnyElement = if !has_cam {
            div()
                .size_full()
                .flex()
                .items_center()
                .justify_center()
                .text_size(font_xs())
                .text_color(c(TEXT_MUTED))
                .child("No Primary Camera in Scene")
                .into_any_element()
        } else if !use_cam {
            div()
                .size_full()
                .flex()
                .items_center()
                .justify_center()
                .text_size(font_xs())
                .text_color(c(TEXT_MUTED))
                .child("Game Camera Preview Paused")
                .into_any_element()
        } else if let Some(shared) = shared_surface {
            if self.aspect == AspectPreset::Free {
                surface(shared)
                    .object_fit(ObjectFit::Fill)
                    .size_full()
                    .into_any_element()
            } else {
                div()
                    .w(px(target_w))
                    .h(px(target_h))
                    .overflow_hidden()
                    .child(surface(shared).object_fit(ObjectFit::Fill).size_full())
                    .into_any_element()
            }
        } else {
            div()
                .size_full()
                .flex()
                .items_center()
                .justify_center()
                .text_size(font_xs())
                .text_color(c(TEXT_MUTED))
                .child("Preparing Game Camera Render Target...")
                .into_any_element()
        };

        let camera_label = if has_cam {
            format!("{cam_name} ({cam_fov:.0}°)")
        } else {
            "No Primary Camera".to_string()
        };

        let aspect_for_resize = self.aspect;
        let view_ent = cx.entity().clone();
        let tb_aspect = self.trigger_bounds.clone();
        let gameplay_focused = self.is_gameplay_focused;

        div()
            .id("game-viewport-panel")
            .track_focus(&self.focus_handle)
            .p_0()
            .m_0()
            .size_full()
            .flex()
            .flex_col()
            .bg(c(BG))
            .font_family(FONT_UI)
            .when(gameplay_focused, |d| {
                d.border_1().border_color(c(ACCENT_CAMERA))
            })
            // Compact toolbar directly flush above the surface
            .child(
                div()
                    .h(px(28.0))
                    .px_2()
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
                            .child(
                                div()
                                    .text_size(font_xs())
                                    .text_color(c(TEXT_SECONDARY))
                                    .truncate()
                                    .child(camera_label),
                            ),
                    )
                    .child(
                        div()
                            .flex()
                            .items_center()
                            .gap_1p5()
                            .child(
                                ui_combo_box(
                                    "game-aspect-combo",
                                    format!("Aspect: {}", self.aspect.label()),
                                    Some(Icon::Maximize2),
                                    false,
                                    None,
                                    "gv-aspect",
                                    tb_aspect,
                                )
                                .on_click(cx.listener(
                                    move |this, ev: &gpui::ClickEvent, _, cx| {
                                        let bounds = get_trigger_bounds(
                                            &this.trigger_bounds,
                                            "gv-aspect",
                                            ev.position(),
                                        );
                                        let items: Vec<MenuItem> = AspectPreset::ALL
                                            .iter()
                                            .map(|preset| {
                                                let p = *preset;
                                                let v = view_ent.clone();
                                                MenuItem::toggle(
                                                    p.label(),
                                                    this.aspect == p,
                                                    move |_, cx| {
                                                        v.update(cx, |gv, cx| {
                                                            gv.aspect = p;
                                                            cx.notify();
                                                        });
                                                    },
                                                )
                                            })
                                            .collect();
                                        this.overlay.borrow_mut().open_anchored_menu(
                                            bounds,
                                            PopoverPlacement::BottomEnd,
                                            items,
                                        );
                                        crate::ui::overlay::notify_overlay_views(cx);
                                        cx.notify();
                                    },
                                )),
                            )
                            .child(
                                segmented_pill(
                                    "game-use-cam",
                                    if use_cam {
                                        "Camera Preview: ON"
                                    } else {
                                        "Camera Preview: OFF"
                                    },
                                    Some(Icon::Camera),
                                    use_cam,
                                )
                                .on_click(cx.listener(
                                    move |this, _, _, cx| {
                                        this.engine.borrow().set_use_primary_camera(!use_cam);
                                        cx.notify();
                                    },
                                )),
                            ),
                    ),
            )
            // Full-bleed viewport frame (captures focus & forwards pointer events to gameplay/RmlUI)
            .child(
                div()
                    .id("game-viewport-surface-host")
                    .relative()
                    .flex_1()
                    .min_h_0()
                    .w_full()
                    .p_0()
                    .m_0()
                    .bg(c(PANEL_BG))
                    .flex()
                    .items_center()
                    .justify_center()
                    .overflow_hidden()
                    .on_mouse_down(
                        MouseButton::Left,
                        cx.listener(|this, ev: &MouseDownEvent, window, cx| {
                            cx.stop_propagation();
                            window.focus(&this.focus_handle, cx);
                            let b = *this.surface_bounds.borrow();
                            let (px_x, px_y) = Self::local_coords(&b, ev.position, window.scale_factor());
                            let scene_playing =
                                this.engine.borrow().scene_state() != crate::engine::SceneState::Edit;
                            let over_ui = !this.is_cursor_captured.get()
                                && this.engine.borrow().game_viewport_is_mouse_over_ui(px_x, px_y);
                            if !this.is_gameplay_focused && (scene_playing || !over_ui) {
                                if let Some(cb) = &this.on_focus_game {
                                    cb(window, cx);
                                }
                            }
                            if !this.is_cursor_captured.get() {
                                this.engine.borrow().game_viewport_inject_mouse_move(px_x, px_y, true);
                            }
                            let _ = this.engine.borrow().game_viewport_inject_mouse_button(1, true, px_x, px_y);
                            cx.notify();
                        }),
                    )
                    .on_mouse_up(
                        MouseButton::Left,
                        cx.listener(|this, ev: &MouseUpEvent, window, cx| {
                            let b = *this.surface_bounds.borrow();
                            let (px_x, px_y) = Self::local_coords(&b, ev.position, window.scale_factor());
                            let _ = this.engine.borrow().game_viewport_inject_mouse_button(1, false, px_x, px_y);
                            cx.notify();
                        }),
                    )
                    .on_mouse_down(
                        MouseButton::Right,
                        cx.listener(|this, ev: &MouseDownEvent, window, cx| {
                            cx.stop_propagation();
                            window.focus(&this.focus_handle, cx);
                            if !this.is_gameplay_focused {
                                if let Some(cb) = &this.on_focus_game {
                                    cb(window, cx);
                                }
                            }
                            let b = *this.surface_bounds.borrow();
                            let (px_x, px_y) = Self::local_coords(&b, ev.position, window.scale_factor());
                            if !this.is_cursor_captured.get() {
                                this.engine.borrow().game_viewport_inject_mouse_move(px_x, px_y, true);
                            }
                            let _ = this.engine.borrow().game_viewport_inject_mouse_button(3, true, px_x, px_y);
                            cx.notify();
                        }),
                    )
                    .on_mouse_up(
                        MouseButton::Right,
                        cx.listener(|this, ev: &MouseUpEvent, window, cx| {
                            let b = *this.surface_bounds.borrow();
                            let (px_x, px_y) = Self::local_coords(&b, ev.position, window.scale_factor());
                            let _ = this.engine.borrow().game_viewport_inject_mouse_button(3, false, px_x, px_y);
                            cx.notify();
                        }),
                    )
                    .on_mouse_down(
                        MouseButton::Middle,
                        cx.listener(|this, ev: &MouseDownEvent, window, cx| {
                            cx.stop_propagation();
                            window.focus(&this.focus_handle, cx);
                            if !this.is_gameplay_focused {
                                if let Some(cb) = &this.on_focus_game {
                                    cb(window, cx);
                                }
                            }
                            let b = *this.surface_bounds.borrow();
                            let (px_x, px_y) = Self::local_coords(&b, ev.position, window.scale_factor());
                            if !this.is_cursor_captured.get() {
                                this.engine.borrow().game_viewport_inject_mouse_move(px_x, px_y, true);
                            }
                            let _ = this.engine.borrow().game_viewport_inject_mouse_button(2, true, px_x, px_y);
                            cx.notify();
                        }),
                    )
                    .on_mouse_up(
                        MouseButton::Middle,
                        cx.listener(|this, ev: &MouseUpEvent, window, cx| {
                            let b = *this.surface_bounds.borrow();
                            let (px_x, px_y) = Self::local_coords(&b, ev.position, window.scale_factor());
                            let _ = this.engine.borrow().game_viewport_inject_mouse_button(2, false, px_x, px_y);
                            cx.notify();
                        }),
                    )
                    .on_mouse_move(cx.listener(|this, ev: &MouseMoveEvent, window, _| {
                        if this.is_cursor_captured.get() {
                            return;
                        }
                        let b = *this.surface_bounds.borrow();
                        let (px_x, px_y) = Self::local_coords(&b, ev.position, window.scale_factor());
                        let inside = ev.position.x >= b.origin.x
                            && ev.position.x <= b.origin.x + b.size.width
                            && ev.position.y >= b.origin.y
                            && ev.position.y <= b.origin.y + b.size.height;
                        this.engine.borrow().game_viewport_inject_mouse_move(px_x, px_y, inside);
                    }))
                    .on_scroll(cx.listener(|this, ev: &ScrollEvent, _, _| {
                        let delta = ev.delta.pixel_delta(px(20.0));
                        let _ = this
                            .engine
                            .borrow()
                            .game_viewport_inject_mouse_wheel(f32::from(delta.x) * 0.05, f32::from(delta.y) * 0.05);
                    }))
                    .child(surf_el)
                    .child(
                        gpui::canvas(
                            move |bounds, _, _| bounds,
                            move |bounds, _, _, _| {
                                let w = f32::from(bounds.size.width).max(32.0);
                                let h = f32::from(bounds.size.height).max(32.0);
                                *last_size_ref.borrow_mut() = (w, h);

                                let (tw, th) = match aspect_for_resize.ratio() {
                                    None => (w, h),
                                    Some(r) => {
                                        if (w / h) > r {
                                            ((h * r).max(32.0), h)
                                        } else {
                                            (w, (w / r).max(32.0))
                                        }
                                    }
                                };
                                let ox = f32::from(bounds.origin.x) + (w - tw) * 0.5;
                                let oy = f32::from(bounds.origin.y) + (h - th) * 0.5;
                                *surface_bounds_ref.borrow_mut() = Bounds::new(
                                    gpui::point(px(ox), px(oy)),
                                    gpui::size(px(tw), px(th)),
                                );

                                let phys_w = (tw * scale_factor).round().max(32.0) as u32;
                                let phys_h = (th * scale_factor).round().max(32.0) as u32;
                                let target = (phys_w, phys_h);
                                if target != applied_camera_size.get() {
                                    *pending_camera_resize.borrow_mut() = Some(target);
                                }
                                if target != surf_w_h {
                                    let mut pending = pending_texture_resize.borrow_mut();
                                    let needs_update = pending
                                        .as_ref()
                                        .map(|(sz, _)| *sz != target)
                                        .unwrap_or(true);
                                    if needs_update {
                                        *pending = Some((target, Instant::now()));
                                    }
                                } else {
                                    *pending_texture_resize.borrow_mut() = None;
                                    *applied_size.borrow_mut() = target;
                                }
                            },
                        )
                        .absolute()
                        .inset_0(),
                    ),
            )
    }
}

impl gpui::Render for GameViewportPanel {
    fn render(&mut self, window: &mut Window, cx: &mut Context<Self>) -> impl IntoElement {
        self.render_panel(self.shared_surface, window, cx)
    }
}
