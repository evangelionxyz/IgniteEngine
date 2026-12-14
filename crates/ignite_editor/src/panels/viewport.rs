#![allow(dead_code)]

use std::cell::RefCell;
use std::rc::Rc;
use std::time::{Duration, Instant};

use gpui::{
    Bounds, Context, InteractiveElement, IntoElement, KeyDownEvent, KeyUpEvent, MouseButton,
    MouseDownEvent, MouseMoveEvent, MouseUpEvent, ParentElement, Pixels, Point, ScrollEvent,
    Styled, Window, WindowsSharedSurface, div, prelude::*, px, surface,
};

use crate::engine::EngineBridge;
use crate::panels::inspector::InspectorTarget;
use crate::ui::context_menu::MenuItem;
use crate::ui::controls::{icon_button, segmented_pill};
use crate::ui::icons::Icon;
use crate::ui::overlay::OverlayState;
use crate::ui::theme::{
    BG, BORDER_SUBTLE, FONT_UI, PANEL_BG, RADIUS_MD, RADIUS_SM, TEXT, TEXT_MUTED, TEXT_SECONDARY,
    c, c_alpha, font_xs, shadow_hud,
};

pub struct ViewportPanel {
    engine: Rc<RefCell<EngineBridge>>,
    inspector_target: Rc<RefCell<InspectorTarget>>,
    overlay: Rc<RefCell<OverlayState>>,
    last_bounds: Rc<RefCell<Bounds<Pixels>>>,
    pending_resize: Rc<RefCell<Option<((u32, u32), Instant)>>>,
    applied_size: Rc<RefCell<(u32, u32)>>,
    last_scroll_delta: Rc<RefCell<(f32, f32)>>,
    right_down_pos: Rc<RefCell<Option<Point<Pixels>>>>,
    pub is_dragging_splitter: bool,
}

impl ViewportPanel {
    pub fn new(
        engine: Rc<RefCell<EngineBridge>>,
        inspector_target: Rc<RefCell<InspectorTarget>>,
        _cx: &mut Context<Self>,
    ) -> Self {
        Self {
            engine,
            inspector_target,
            overlay: Rc::new(RefCell::new(OverlayState::default())),
            last_bounds: Rc::new(RefCell::new(Bounds::default())),
            pending_resize: Rc::new(RefCell::new(None)),
            applied_size: Rc::new(RefCell::new((0, 0))),
            last_scroll_delta: Rc::new(RefCell::new((0.0, 0.0))),
            right_down_pos: Rc::new(RefCell::new(None)),
            is_dragging_splitter: false,
        }
    }

    pub fn set_overlay(&mut self, overlay: Rc<RefCell<OverlayState>>) {
        self.overlay = overlay;
    }

    pub fn take_ready_resize(
        &self,
        now: Instant,
        is_dragging_splitter: bool,
    ) -> Option<(u32, u32)> {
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
        (
            (f32::from(pos.x - bounds.origin.x)).max(0.0),
            (f32::from(pos.y - bounds.origin.y)).max(0.0),
        )
    }

    fn open_viewport_context_menu(&self, pos: Point<Pixels>, cx: &mut Context<Self>) {
        let eng_focus = self.engine.clone();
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
                cx.refresh_windows();
            })
            .with_icon(Icon::Plus, None),
            MenuItem::Separator,
            MenuItem::action("Focus Origin", move |_, cx| {
                eng_focus.borrow().focus_on_position([0.0, 0.0, 0.0]);
                cx.refresh_windows();
            })
            .with_icon(Icon::Crosshair, None),
            MenuItem::action("Reset Camera", move |_, cx| {
                eng_reset.borrow().reset_camera();
                cx.refresh_windows();
            })
            .with_icon(Icon::RefreshCw, None),
            MenuItem::Separator,
            MenuItem::submenu(
                "Gizmo Mode",
                vec![
                    MenuItem::action("Select", move |_, cx| {
                        eng_g_none.borrow_mut().set_gizmo_operation(-1);
                        cx.refresh_windows();
                    })
                    .with_shortcut("Esc"),
                    MenuItem::action("Translate", move |_, cx| {
                        eng_g_t.borrow_mut().set_gizmo_operation(0);
                        cx.refresh_windows();
                    })
                    .with_shortcut("T"),
                    MenuItem::action("Rotate", move |_, cx| {
                        eng_g_r.borrow_mut().set_gizmo_operation(1);
                        cx.refresh_windows();
                    })
                    .with_shortcut("R"),
                    MenuItem::action("Scale", move |_, cx| {
                        eng_g_e.borrow_mut().set_gizmo_operation(2);
                        cx.refresh_windows();
                    })
                    .with_shortcut("E"),
                    MenuItem::action("2D Bounds", move |_, cx| {
                        eng_g_q.borrow_mut().set_gizmo_operation(3);
                        cx.refresh_windows();
                    })
                    .with_shortcut("Q"),
                    MenuItem::action("3D Bounds", move |_, cx| {
                        eng_g_b.borrow_mut().set_gizmo_operation(4);
                        cx.refresh_windows();
                    })
                    .with_shortcut("B"),
                ],
            )
            .with_icon(Icon::Move, None),
            MenuItem::action("Toggle Snap Grid", move |_, cx| {
                let cur = eng_snap.borrow().snap_enabled;
                eng_snap.borrow_mut().set_snap_enabled(!cur);
                cx.refresh_windows();
            })
            .with_icon(Icon::Magnet, None),
        ];

        self.overlay.borrow_mut().open_context_menu(pos, items);
        cx.notify();
    }

    pub fn render_with_surface(
        &mut self,
        shared_surface: Option<WindowsSharedSurface>,
        window: &mut Window,
        cx: &mut Context<Self>,
    ) -> impl IntoElement {
        let last_bounds = self.last_bounds.clone();
        let pending_resize = self.pending_resize.clone();
        let applied_size = self.applied_size.clone();
        let (nav_mode, gizmo_op, snap_enabled, fps, engine_vp_w, engine_vp_h) = {
            let eng = self.engine.borrow();
            (
                eng.nav_mode,
                eng.gizmo_op,
                eng.snap_enabled,
                eng.fps,
                eng.viewport_width,
                eng.viewport_height,
            )
        };

        let eng_orbit = self.engine.clone();
        let eng_fly = self.engine.clone();
        let eng_2d = self.engine.clone();
        let eng_sel = self.engine.clone();
        let eng_move = self.engine.clone();
        let eng_rot = self.engine.clone();
        let eng_scale = self.engine.clone();
        let eng_b2d = self.engine.clone();
        let eng_b3d = self.engine.clone();
        let eng_snap = self.engine.clone();
        let eng_focus = self.engine.clone();
        let eng_reset = self.engine.clone();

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
                    if !ev.modifiers.alt && !this.engine.borrow().is_gizmo_being_used() {
                        let bounds = *this.last_bounds.borrow();
                        let (lx, ly) = Self::local_coords(&bounds, ev.position);
                        let sf = window.scale_factor();
                        let picked = this.engine.borrow_mut().pick_entity(
                            lx * sf,
                            ly * sf,
                            ev.click_count >= 2,
                            ev.modifiers.shift || ev.modifiers.control,
                        );
                        *this.inspector_target.borrow_mut() = if picked != 0 {
                            InspectorTarget::Entity(picked)
                        } else {
                            InspectorTarget::None
                        };
                    }
                    let bounds = *this.last_bounds.borrow();
                    let (lx, ly) = Self::local_coords(&bounds, ev.position);
                    let sf = window.scale_factor();
                    this.engine
                        .borrow()
                        .inject_mouse_move(lx * sf, ly * sf);
                    this.engine
                        .borrow()
                        .inject_mouse_button(1, true, lx * sf, ly * sf);
                    cx.notify();
                }),
            )
            .on_mouse_up(
                MouseButton::Left,
                cx.listener(|this, ev: &MouseUpEvent, window, _cx| {
                    let bounds = *this.last_bounds.borrow();
                    let (lx, ly) = Self::local_coords(&bounds, ev.position);
                    let sf = window.scale_factor();
                    this.engine.borrow().inject_mouse_move(lx * sf, ly * sf);
                    this.engine
                        .borrow()
                        .inject_mouse_button(1, false, lx * sf, ly * sf);
                }),
            )
            .on_mouse_down(
                MouseButton::Middle,
                cx.listener(|this, ev: &MouseDownEvent, window, _cx| {
                    let bounds = *this.last_bounds.borrow();
                    let (lx, ly) = Self::local_coords(&bounds, ev.position);
                    let sf = window.scale_factor();
                    this.engine.borrow().inject_mouse_move(lx * sf, ly * sf);
                    this.engine
                        .borrow()
                        .inject_mouse_button(2, true, lx * sf, ly * sf);
                }),
            )
            .on_mouse_up(
                MouseButton::Middle,
                cx.listener(|this, ev: &MouseUpEvent, window, _cx| {
                    let bounds = *this.last_bounds.borrow();
                    let (lx, ly) = Self::local_coords(&bounds, ev.position);
                    let sf = window.scale_factor();
                    this.engine.borrow().inject_mouse_move(lx * sf, ly * sf);
                    this.engine
                        .borrow()
                        .inject_mouse_button(2, false, lx * sf, ly * sf);
                }),
            )
            .on_mouse_down(
                MouseButton::Right,
                cx.listener(|this, ev: &MouseDownEvent, window, _cx| {
                    *this.right_down_pos.borrow_mut() = Some(ev.position);
                    let bounds = *this.last_bounds.borrow();
                    let (lx, ly) = Self::local_coords(&bounds, ev.position);
                    let sf = window.scale_factor();
                    this.engine.borrow().inject_mouse_move(lx * sf, ly * sf);
                    this.engine
                        .borrow()
                        .inject_mouse_button(3, true, lx * sf, ly * sf);
                }),
            )
            .on_mouse_up(
                MouseButton::Right,
                cx.listener(|this, ev: &MouseUpEvent, window, cx| {
                    let bounds = *this.last_bounds.borrow();
                    let (lx, ly) = Self::local_coords(&bounds, ev.position);
                    let sf = window.scale_factor();
                    this.engine.borrow().inject_mouse_move(lx * sf, ly * sf);
                    this.engine
                        .borrow()
                        .inject_mouse_button(3, false, lx * sf, ly * sf);
                    let down_pos = this.right_down_pos.borrow_mut().take();
                    if let Some(p0) = down_pos {
                        let dx = f32::from(ev.position.x - p0.x);
                        let dy = f32::from(ev.position.y - p0.y);
                        if (dx * dx + dy * dy) <= 16.0 {
                            this.open_viewport_context_menu(ev.position, cx);
                        }
                    }
                }),
            )
            .on_mouse_move(cx.listener(|this, ev: &MouseMoveEvent, window, _cx| {
                let bounds = *this.last_bounds.borrow();
                let (lx, ly) = Self::local_coords(&bounds, ev.position);
                let sf = window.scale_factor();
                this.engine.borrow().inject_mouse_move(lx * sf, ly * sf);
            }))
            .on_scroll(cx.listener(|this, ev: &ScrollEvent, window, _cx| {
                let delta = ev.delta.pixel_delta(px(32.0));
                let dx = (f32::from(delta.x) / 32.0).clamp(-3.0, 3.0);
                let dy = (f32::from(delta.y) / 32.0).clamp(-3.0, 3.0);
                *this.last_scroll_delta.borrow_mut() = (dx, dy);
                let sf = window.scale_factor();
                let bounds = *this.last_bounds.borrow();
                let (lx, ly) = Self::local_coords(&bounds, ev.position);
                this.engine.borrow().inject_mouse_move(lx * sf, ly * sf);
                this.engine.borrow().inject_mouse_scroll(dx, dy);
            }))
            .on_key_down(cx.listener(|this, ev: &KeyDownEvent, _, _cx| {
                if let Some(code) = gpui_key_to_sdl(&ev.keystroke.key) {
                    this.engine.borrow().inject_key(code, true, 0, false);
                }
            }))
            .on_key_up(cx.listener(|this, ev: &KeyUpEvent, _, _cx| {
                if let Some(code) = gpui_key_to_sdl(&ev.keystroke.key) {
                    this.engine.borrow().inject_key(code, false, 0, false);
                }
            }))
            .child(shared_surface_view)
            .child(
                gpui::canvas(
                    move |bounds, _, _| bounds,
                    move |bounds, _, _, _| {
                        *last_bounds.borrow_mut() = bounds;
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
                    .on_mouse_down(MouseButton::Left, |_, _, cx| cx.stop_propagation())
                    .on_mouse_down(MouseButton::Right, |_, _, cx| cx.stop_propagation())
                    .child(
                        segmented_pill("hud-orbit", "Orbit", None, nav_mode == 0).on_click(
                            cx.listener(move |_, _, _, cx| {
                                eng_orbit.borrow_mut().set_navigation_mode(0);
                                cx.notify();
                            }),
                        ),
                    )
                    .child(
                        segmented_pill("hud-fly", "Fly", None, nav_mode == 1).on_click(
                            cx.listener(move |_, _, _, cx| {
                                eng_fly.borrow_mut().set_navigation_mode(1);
                                cx.notify();
                            }),
                        ),
                    )
                    .child(
                        segmented_pill("hud-2d", "2D", None, nav_mode == 2).on_click(
                            cx.listener(move |_, _, _, cx| {
                                eng_2d.borrow_mut().set_navigation_mode(2);
                                cx.notify();
                            }),
                        ),
                    )
                    .child(div().w(px(1.0)).h(px(14.0)).mx_0p5().bg(c(BORDER_SUBTLE)))
                    .child(
                        segmented_pill("hud-sel", "Sel", Some(Icon::Scan), gizmo_op < 0)
                            .on_click(cx.listener(move |_, _, _, cx| {
                                eng_sel.borrow_mut().set_gizmo_operation(-1);
                                cx.notify();
                            })),
                    )
                    .child(
                        segmented_pill("hud-move", "Move", Some(Icon::Move), gizmo_op == 0)
                            .on_click(cx.listener(move |_, _, _, cx| {
                                eng_move.borrow_mut().set_gizmo_operation(0);
                                cx.notify();
                            })),
                    )
                    .child(
                        segmented_pill("hud-rot", "Rot", Some(Icon::RotateCw), gizmo_op == 1)
                            .on_click(cx.listener(move |_, _, _, cx| {
                                eng_rot.borrow_mut().set_gizmo_operation(1);
                                cx.notify();
                            })),
                    )
                    .child(
                        segmented_pill(
                            "hud-scale",
                            "Scale",
                            Some(Icon::Maximize2),
                            gizmo_op == 2,
                        )
                        .on_click(cx.listener(move |_, _, _, cx| {
                            eng_scale.borrow_mut().set_gizmo_operation(2);
                            cx.notify();
                        })),
                    )
                    .child(
                        segmented_pill("hud-b2d", "2D B", None, gizmo_op == 3).on_click(
                            cx.listener(move |_, _, _, cx| {
                                eng_b2d.borrow_mut().set_gizmo_operation(3);
                                cx.notify();
                            }),
                        ),
                    )
                    .child(
                        segmented_pill("hud-b3d", "3D B", None, gizmo_op == 4).on_click(
                            cx.listener(move |_, _, _, cx| {
                                eng_b3d.borrow_mut().set_gizmo_operation(4);
                                cx.notify();
                            }),
                        ),
                    )
                    .child(div().w(px(1.0)).h(px(14.0)).mx_0p5().bg(c(BORDER_SUBTLE)))
                    .child(
                        segmented_pill("hud-snap", "Snap", Some(Icon::Magnet), snap_enabled)
                            .on_click(cx.listener(move |_, _, _, cx| {
                                eng_snap.borrow_mut().set_snap_enabled(!snap_enabled);
                                cx.notify();
                            })),
                    ),
            )
            // Top-right camera + stats glass pill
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
                    .gap_1p5()
                    .on_mouse_down(MouseButton::Left, |_, _, cx| cx.stop_propagation())
                    .child(
                        icon_button("hud-focus", Icon::Crosshair, false, 20.0).on_click(
                            cx.listener(move |_, _, _, cx| {
                                eng_focus.borrow().focus_on_position([0.0, 0.0, 0.0]);
                                cx.notify();
                            }),
                        ),
                    )
                    .child(
                        icon_button("hud-cam-reset", Icon::RefreshCw, false, 20.0).on_click(
                            cx.listener(move |_, _, _, cx| {
                                eng_reset.borrow().reset_camera();
                                cx.notify();
                            }),
                        ),
                    )
                    .child(div().w(px(1.0)).h(px(14.0)).bg(c(BORDER_SUBTLE)))
                    .child(
                        div()
                            .px_1()
                            .rounded(px(RADIUS_SM))
                            .text_size(font_xs())
                            .text_color(c(TEXT_SECONDARY))
                            .child(format!("{vp_w}x{vp_h}")),
                    )
                    .child(
                        div()
                            .px_1()
                            .text_size(font_xs())
                            .text_color(c(TEXT))
                            .child(format!("{fps:.0} FPS")),
                    ),
            )
    }
}

pub fn gpui_key_to_sdl(key: &str) -> Option<i32> {
    let k = key.to_ascii_lowercase();
    match k.as_str() {
        "a" => Some(4),
        "b" => Some(5),
        "c" => Some(6),
        "d" => Some(7),
        "e" => Some(8),
        "f" => Some(9),
        "g" => Some(10),
        "h" => Some(11),
        "i" => Some(12),
        "j" => Some(13),
        "k" => Some(14),
        "l" => Some(15),
        "m" => Some(16),
        "n" => Some(17),
        "o" => Some(18),
        "p" => Some(19),
        "q" => Some(20),
        "r" => Some(21),
        "s" => Some(22),
        "t" => Some(23),
        "u" => Some(24),
        "v" => Some(25),
        "w" => Some(26),
        "x" => Some(27),
        "y" => Some(28),
        "z" => Some(29),
        "1" => Some(30),
        "2" => Some(31),
        "3" => Some(32),
        "4" => Some(33),
        "5" => Some(34),
        "6" => Some(35),
        "7" => Some(36),
        "8" => Some(37),
        "9" => Some(38),
        "0" => Some(39),
        "return" | "enter" => Some(40),
        "escape" => Some(41),
        "backspace" => Some(42),
        "tab" => Some(43),
        "space" => Some(44),
        "delete" => Some(76),
        "right" => Some(79),
        "left" => Some(80),
        "down" => Some(81),
        "up" => Some(82),
        "shift" | "lshift" => Some(225),
        "control" | "lctrl" => Some(224),
        "alt" | "lalt" => Some(226),
        _ => None,
    }
}
