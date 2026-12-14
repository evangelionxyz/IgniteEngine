use std::cell::RefCell;
use std::rc::Rc;

use gpui::{
    Bounds, Context, FocusHandle, Focusable, InteractiveElement, IntoElement, KeyDownEvent,
    KeyUpEvent, MouseButton, MouseDownEvent, MouseMoveEvent, MouseUpEvent, ObjectFit,
    ParentElement, Pixels, Point, ScrollDelta, ScrollEvent, Styled, Window, canvas, div,
    prelude::*, px, surface,
};

use crate::engine::EngineBridge;
use crate::theme::{
    BG, BORDER, BTN_BG, BTN_HOVER, HUD_GLASS, PRIMARY_BG, PRIMARY_FG, TEXT, TEXT_MUTED,
    TEXT_SECONDARY, c, ca, font_sm, font_xs,
};

pub struct ViewportPanel {
    engine: Rc<RefCell<EngineBridge>>,
    focus_handle: FocusHandle,
    viewport_bounds: Bounds<Pixels>,
    scale_factor: f32,
    lmb_down_pos: Option<Point<Pixels>>,
}

impl ViewportPanel {
    pub fn new(engine: Rc<RefCell<EngineBridge>>, cx: &mut Context<Self>) -> Self {
        Self {
            engine,
            focus_handle: cx.focus_handle(),
            viewport_bounds: Bounds::default(),
            scale_factor: 1.0,
            lmb_down_pos: None,
        }
    }

    fn local_px(&self, pos: Point<Pixels>) -> (f32, f32) {
        let x = (f32::from(pos.x - self.viewport_bounds.origin.x) * self.scale_factor).max(0.0);
        let y = (f32::from(pos.y - self.viewport_bounds.origin.y) * self.scale_factor).max(0.0);
        (x, y)
    }

    fn on_mouse_down(&mut self, ev: &MouseDownEvent, window: &mut Window, cx: &mut Context<Self>) {
        window.focus(&self.focus_handle, cx);
        let (x, y) = self.local_px(ev.position);
        let sdl_btn = gpui_button_to_sdl(ev.button);
        if ev.button == MouseButton::Left {
            self.lmb_down_pos = Some(ev.position);
        }
        if sdl_btn != 0 {
            self.engine.borrow().inject_mouse_button(sdl_btn, true, x, y);
        }
    }

    fn on_mouse_up(&mut self, ev: &MouseUpEvent, _window: &mut Window, cx: &mut Context<Self>) {
        let (x, y) = self.local_px(ev.position);
        let sdl_btn = gpui_button_to_sdl(ev.button);
        if sdl_btn != 0 {
            self.engine
                .borrow()
                .inject_mouse_button(sdl_btn, false, x, y);
        }
        if ev.button == MouseButton::Left {
            if let Some(down_pos) = self.lmb_down_pos.take() {
                let dx = f32::from(ev.position.x - down_pos.x);
                let dy = f32::from(ev.position.y - down_pos.y);
                if (dx * dx + dy * dy) < 16.0 {
                    self.engine
                        .borrow_mut()
                        .pick_entity(x, y, ev.click_count >= 2, ev.modifiers.shift);
                    cx.notify();
                }
            }
        }
    }

    fn on_mouse_move(&mut self, ev: &MouseMoveEvent, _window: &mut Window, _cx: &mut Context<Self>) {
        let (x, y) = self.local_px(ev.position);
        self.engine.borrow().inject_mouse_move(x, y);
    }

    fn on_scroll(&mut self, ev: &ScrollEvent, _window: &mut Window, _cx: &mut Context<Self>) {
        let (dx, dy) = match ev.delta {
            ScrollDelta::Lines(p) => (p.x, p.y),
            ScrollDelta::Pixels(p) => (f32::from(p.x) / 32.0, f32::from(p.y) / 32.0),
        };
        self.engine.borrow().inject_mouse_scroll(dx, dy);
    }

    fn on_key_down(&mut self, ev: &KeyDownEvent, _window: &mut Window, _cx: &mut Context<Self>) {
        if let Some(sdl_key) = gpui_key_to_sdl(&ev.keystroke.key) {
            let mods = gpui_mods_to_sdl(&ev.keystroke.modifiers);
            self.engine
                .borrow()
                .inject_key(sdl_key, true, mods, ev.is_held);
        }
    }

    fn on_key_up(&mut self, ev: &KeyUpEvent, _window: &mut Window, _cx: &mut Context<Self>) {
        if let Some(sdl_key) = gpui_key_to_sdl(&ev.keystroke.key) {
            let mods = gpui_mods_to_sdl(&ev.keystroke.modifiers);
            self.engine.borrow().inject_key(sdl_key, false, mods, false);
        }
    }
}

impl Focusable for ViewportPanel {
    fn focus_handle(&self, _cx: &gpui::App) -> FocusHandle {
        self.focus_handle.clone()
    }
}

impl ViewportPanel {
    pub fn render_with_surface(
        &mut self,
        shared_surface: Option<gpui::WindowsSharedSurface>,
        _window: &mut Window,
        cx: &mut Context<Self>,
    ) -> impl IntoElement {
        let (fps, vw, vh, nav_mode, gizmo_op, snap_enabled, initialized) = {
            let eng = self.engine.borrow();
            (
                eng.fps,
                eng.viewport_width,
                eng.viewport_height,
                eng.nav_mode,
                eng.gizmo_op,
                eng.snap_enabled,
                eng.is_initialized(),
            )
        };

        let bounds_tracker = canvas(
            |_bounds, _window, _cx| {},
            {
                let view = cx.entity().downgrade();
                move |bounds, _, window, cx| {
                    let scale = window.scale_factor();
                    let w = (f32::from(bounds.size.width) * scale).round().max(1.0) as u32;
                    let h = (f32::from(bounds.size.height) * scale).round().max(1.0) as u32;
                    let _ = view.update(cx, |this, _| {
                        this.viewport_bounds = bounds;
                        this.scale_factor = scale;
                        this.engine.borrow_mut().resize(w, h);
                    });
                }
            },
        )
        .absolute()
        .size_full();

        let hud_btn = |label: &'static str, active: bool| {
            div()
                .h(px(18.0))
                .px_1p5()
                .flex()
                .items_center()
                .text_size(font_xs())
                .cursor_pointer()
                .bg(c(if active { PRIMARY_BG } else { BTN_BG }))
                .text_color(c(if active { PRIMARY_FG } else { TEXT_SECONDARY }))
                .hover(|s| {
                    if active {
                        s
                    } else {
                        s.bg(c(BTN_HOVER)).text_color(c(TEXT))
                    }
                })
                .child(label)
        };

        div()
            .id("ignite-viewport")
            .track_focus(&self.focus_handle)
            .relative()
            .flex_1()
            .size_full()
            .bg(c(BG))
            .overflow_hidden()
            .on_mouse_down(MouseButton::Left, cx.listener(Self::on_mouse_down))
            .on_mouse_down(MouseButton::Right, cx.listener(Self::on_mouse_down))
            .on_mouse_down(MouseButton::Middle, cx.listener(Self::on_mouse_down))
            .on_mouse_up(MouseButton::Left, cx.listener(Self::on_mouse_up))
            .on_mouse_up(MouseButton::Right, cx.listener(Self::on_mouse_up))
            .on_mouse_up(MouseButton::Middle, cx.listener(Self::on_mouse_up))
            .on_mouse_move(cx.listener(Self::on_mouse_move))
            .on_scroll(cx.listener(Self::on_scroll))
            .on_key_down(cx.listener(Self::on_key_down))
            .on_key_up(cx.listener(Self::on_key_up))
            .child(bounds_tracker)
            .when_some(shared_surface, |this, surf| {
                this.child(
                    surface(surf)
                        .object_fit(ObjectFit::Fill)
                        .absolute()
                        .size_full(),
                )
            })
            .when(shared_surface.is_none(), |this| {
                this.child(
                    div()
                        .size_full()
                        .flex()
                        .items_center()
                        .justify_center()
                        .text_size(font_sm())
                        .text_color(c(TEXT_MUTED))
                        .child(if initialized {
                            "Waiting for shared GPU surface frame..."
                        } else {
                            "Engine initialization failed. Check console/resources."
                        }),
                )
            })
            // Compact monochrome HUD overlay composited over the 3D viewport
            .child(
                div()
                    .absolute()
                    .top(px(6.0))
                    .left(px(6.0))
                    .right(px(6.0))
                    .flex()
                    .items_center()
                    .justify_between()
                    .child(
                        div()
                            .flex()
                            .items_center()
                            .gap_0p5()
                            .p_0p5()
                            .bg(ca(HUD_GLASS))
                            .border_1()
                            .border_color(c(BORDER))
                            .child(
                                hud_btn("Orbit", nav_mode == 0)
                                    .id("nav-orbit")
                                    .on_click(cx.listener(|this, _, _, cx| {
                                        this.engine.borrow_mut().set_navigation_mode(0);
                                        cx.notify();
                                    })),
                            )
                            .child(
                                hud_btn("Fly", nav_mode == 1)
                                    .id("nav-fly")
                                    .on_click(cx.listener(|this, _, _, cx| {
                                        this.engine.borrow_mut().set_navigation_mode(1);
                                        cx.notify();
                                    })),
                            )
                            .child(
                                hud_btn("2D", nav_mode == 2)
                                    .id("nav-2d")
                                    .on_click(cx.listener(|this, _, _, cx| {
                                        this.engine.borrow_mut().set_navigation_mode(2);
                                        cx.notify();
                                    })),
                            )
                            .child(div().w(px(1.0)).h(px(14.0)).mx_0p5().bg(c(BORDER)))
                            .child(
                                hud_btn("Select", gizmo_op == 0)
                                    .id("gizmo-none")
                                    .on_click(cx.listener(|this, _, _, cx| {
                                        this.engine.borrow_mut().set_gizmo_operation(0);
                                        cx.notify();
                                    })),
                            )
                            .child(
                                hud_btn("Move", gizmo_op == 1)
                                    .id("gizmo-move")
                                    .on_click(cx.listener(|this, _, _, cx| {
                                        this.engine.borrow_mut().set_gizmo_operation(1);
                                        cx.notify();
                                    })),
                            )
                            .child(
                                hud_btn("Rotate", gizmo_op == 2)
                                    .id("gizmo-rot")
                                    .on_click(cx.listener(|this, _, _, cx| {
                                        this.engine.borrow_mut().set_gizmo_operation(2);
                                        cx.notify();
                                    })),
                            )
                            .child(
                                hud_btn("Scale", gizmo_op == 3)
                                    .id("gizmo-scale")
                                    .on_click(cx.listener(|this, _, _, cx| {
                                        this.engine.borrow_mut().set_gizmo_operation(3);
                                        cx.notify();
                                    })),
                            )
                            .child(div().w(px(1.0)).h(px(14.0)).mx_0p5().bg(c(BORDER)))
                            .child(
                                hud_btn("Snap", snap_enabled)
                                    .id("gizmo-snap")
                                    .on_click(cx.listener(|this, _, _, cx| {
                                        let next = !this.engine.borrow().snap_enabled;
                                        this.engine.borrow_mut().set_snap_enabled(next);
                                        cx.notify();
                                    })),
                            ),
                    )
                    .child(
                        div()
                            .h(px(20.0))
                            .px_2()
                            .flex()
                            .items_center()
                            .bg(ca(HUD_GLASS))
                            .border_1()
                            .border_color(c(BORDER))
                            .text_size(font_xs())
                            .text_color(c(TEXT_MUTED))
                            .child(format!("{vw}x{vh} | {fps:.0} FPS")),
                    ),
            )
    }
}

fn gpui_button_to_sdl(button: MouseButton) -> i32 {
    match button {
        MouseButton::Left => 1,
        MouseButton::Middle => 2,
        MouseButton::Right => 3,
        _ => 0,
    }
}

fn gpui_mods_to_sdl(mods: &gpui::Modifiers) -> u16 {
    let mut mask = 0u16;
    if mods.shift {
        mask |= 0x0001;
    }
    if mods.control {
        mask |= 0x0040;
    }
    if mods.alt {
        mask |= 0x0100;
    }
    mask
}

fn gpui_key_to_sdl(key: &str) -> Option<i32> {
    if key.len() == 1 {
        let ch = key.chars().next()?;
        let lower = ch.to_ascii_lowercase();
        if lower.is_ascii_alphanumeric() {
            return Some(lower as i32);
        }
    }
    Some(match key {
        "space" => ' ' as i32,
        "enter" => '\r' as i32,
        "escape" => 0x1B,
        "backspace" => 0x08,
        "tab" => '\t' as i32,
        "delete" => 0x7F,
        "up" => 0x4000_0052,
        "down" => 0x4000_0051,
        "right" => 0x4000_004F,
        "left" => 0x4000_0050,
        "shift" => 0x4000_00E1,
        "control" => 0x4000_00E0,
        "alt" => 0x4000_00E2,
        "f1" => 0x4000_003A,
        "f2" => 0x4000_003B,
        "f3" => 0x4000_003C,
        "f4" => 0x4000_003D,
        "f5" => 0x4000_003E,
        "f6" => 0x4000_003F,
        "f7" => 0x4000_0040,
        "f8" => 0x4000_0041,
        "f9" => 0x4000_0042,
        "f10" => 0x4000_0043,
        "f11" => 0x4000_0044,
        "f12" => 0x4000_0045,
        _ => return None,
    })
}
