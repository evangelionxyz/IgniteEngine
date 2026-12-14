#![allow(dead_code)]

use std::cell::RefCell;
use std::rc::Rc;
use std::time::{Duration, Instant};

use gpui::{
    Bounds, Context, ElementId, InteractiveElement, IntoElement, KeyDownEvent, KeyUpEvent,
    MouseButton, MouseDownEvent, MouseMoveEvent, MouseUpEvent, ParentElement, Pixels, Point,
    ScrollEvent, Styled, Window, WindowsSharedSurface, div, prelude::*, px, surface,
};

use crate::engine::EngineBridge;
use crate::panels::inspector::InspectorTarget;
use crate::ui::context_menu::MenuItem;
use crate::ui::controls::{
    ButtonSize, ButtonVariant, icon_button, segmented_pill, ui_button, ui_switch,
};
use crate::ui::icons::{Icon, lucide_icon};
use crate::ui::numeric_input::format_compact_float;
use crate::ui::overlay::OverlayState;
use crate::ui::theme::{
    ACCENT_CAMERA, BG, BORDER, BORDER_SUBTLE, BTN_BG, BTN_HOVER, FONT_UI, PANEL_BG, POPOVER_BG,
    RADIUS_MD, RADIUS_SM, SURFACE, TEXT, TEXT_MUTED, TEXT_SECONDARY, c, c_alpha, font_xs,
    shadow_hud, shadow_popover,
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
    pub show_camera_settings: bool,
    pub show_scalability: bool,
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
            show_camera_settings: false,
            show_scalability: false,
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
        let (nav_mode, gizmo_op, gizmo_mode, snap_enabled, _fps, engine_vp_w, engine_vp_h) = {
            let eng = self.engine.borrow();
            (
                eng.nav_mode,
                eng.gizmo_op,
                eng.gizmo_mode,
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
        let eng_space = self.engine.clone();
        let eng_snap = self.engine.clone();
        let eng_focus = self.engine.clone();
        let eng_reset = self.engine.clone();
        let eng_inertia = self.engine.clone();
        let cam_settings = if self.show_camera_settings {
            Some(self.engine.borrow().camera_settings_json())
        } else {
            None
        };
        let scal_settings = if self.show_scalability {
            Some(self.engine.borrow().render_settings_json())
        } else {
            None
        };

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
                cx.listener(|this, ev: &MouseUpEvent, window, cx| {
                    let bounds = *this.last_bounds.borrow();
                    let (lx, ly) = Self::local_coords(&bounds, ev.position);
                    let sf = window.scale_factor();
                    if let Some(asset_path) = this
                        .overlay
                        .borrow()
                        .drag_ghost
                        .as_ref()
                        .and_then(|g| g.asset_path.clone())
                    {
                        this.overlay.borrow_mut().drag_ghost = None;
                        if let Some(id) =
                            this.engine.borrow_mut().drop_asset_in_viewport(&asset_path, lx * sf, ly * sf)
                        {
                            *this.inspector_target.borrow_mut() = InspectorTarget::Entity(id);
                        }
                        cx.refresh_windows();
                    }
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
                        segmented_pill(
                            "hud-space",
                            if gizmo_mode == 1 { "Local" } else { "World" },
                            Some(Icon::Globe),
                            gizmo_mode == 1,
                        )
                        .on_click(cx.listener(move |_, _, _, cx| {
                            eng_space.borrow_mut().set_gizmo_mode(if gizmo_mode == 1 { 0 } else { 1 });
                            cx.notify();
                        })),
                    )
                    .child(
                        segmented_pill("hud-snap", "Snap", Some(Icon::Magnet), snap_enabled)
                            .on_click(cx.listener(move |_, _, _, cx| {
                                eng_snap.borrow_mut().set_snap_enabled(!snap_enabled);
                                cx.notify();
                            })),
                    ),
            )
            // Top-right floating HUD (View Presets + Focus + Camera Settings)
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
                        ui_button(
                            "hud-view-presets",
                            "View",
                            ButtonVariant::Ghost,
                            ButtonSize::Xs,
                            Some(Icon::Eye),
                        )
                        .on_click(cx.listener(|this, ev: &gpui::ClickEvent, _, cx| {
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
                                        cx.refresh_windows();
                                    })
                                })
                                .collect();
                            this.overlay.borrow_mut().open_context_menu(ev.position(), items);
                            cx.notify();
                        })),
                    )
                    .child(
                        icon_button("hud-focus", Icon::Crosshair, false, 20.0).on_click(
                            cx.listener(move |_, _, _, cx| {
                                if !eng_focus.borrow().focus_selected_entity() {
                                    eng_focus.borrow().focus_on_position([0.0, 0.0, 0.0]);
                                }
                                cx.notify();
                            }),
                        ),
                    )
                    .child(
                        icon_button("hud-cam-cfg", Icon::Settings, self.show_camera_settings, 20.0)
                            .on_click(cx.listener(|this, _, _, cx| {
                                this.show_camera_settings = !this.show_camera_settings;
                                if this.show_camera_settings {
                                    this.show_scalability = false;
                                }
                                cx.notify();
                            })),
                    )
                    .child(
                        segmented_pill("hud-scal-btn", "Quality", Some(Icon::Sparkles), self.show_scalability)
                            .on_click(cx.listener(|this, _, _, cx| {
                                this.show_scalability = !this.show_scalability;
                                if this.show_scalability {
                                    this.show_camera_settings = false;
                                }
                                cx.notify();
                            })),
                    ),
            )
            // Floating Scalability Popover
            .when_some(scal_settings, |this, rs| {
                let overall = rs
                    .get("scalability")
                    .and_then(|s| s.get("overall"))
                    .and_then(|v| v.as_i64())
                    .unwrap_or(2) as i32;
                let sample_method = rs.get("sampleMethod").and_then(|v| v.as_i64()).unwrap_or(2) as i32;
                let ao_mode = rs.get("aoModeOverride").and_then(|v| v.as_i64()).unwrap_or(-1) as i32;
                let ssr = rs.get("enableSSR").and_then(|v| v.as_bool()).unwrap_or(true);
                let bloom = rs.get("enableBloom").and_then(|v| v.as_bool()).unwrap_or(true);
                let eng_ssr = self.engine.clone();
                let eng_bloom = self.engine.clone();

                this.child(
                    div()
                        .id("scalability-popover")
                        .absolute()
                        .top(px(40.0))
                        .right_2()
                        .w(px(248.0))
                        .p_2p5()
                        .rounded(px(RADIUS_MD))
                        .bg(c(POPOVER_BG))
                        .border_1()
                        .border_color(c(BORDER))
                        .shadow(shadow_popover())
                        .flex()
                        .flex_col()
                        .gap_1p5()
                        .on_mouse_down(MouseButton::Left, |_, _, cx| cx.stop_propagation())
                        .on_mouse_down(MouseButton::Right, |_, _, cx| cx.stop_propagation())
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
                                .child(div().flex().gap_1().children(
                                    ["Low", "Med", "High", "Ultra"].iter().enumerate().map(|(i, lbl)| {
                                        let eng = self.engine.clone();
                                        segmented_pill(("vp-scal", i), *lbl, None, overall == i as i32)
                                            .on_click(move |_, _, cx| {
                                                eng.borrow().apply_scalability_preset(i as i32);
                                                cx.refresh_windows();
                                            })
                                    }),
                                )),
                        )
                        .child(
                            div()
                                .flex()
                                .items_center()
                                .justify_between()
                                .text_size(font_xs())
                                .text_color(c(TEXT_SECONDARY))
                                .child("AA")
                                .child(div().flex().gap_1().children(
                                    ["Off", "MSAA", "FXAA", "TAA"].iter().enumerate().map(|(i, lbl)| {
                                        let eng = self.engine.clone();
                                        segmented_pill(("vp-aa", i), *lbl, None, sample_method == i as i32)
                                            .on_click(move |_, _, cx| {
                                                eng.borrow().set_render_settings_json(&serde_json::json!({ "sampleMethod": i }));
                                                cx.refresh_windows();
                                            })
                                    }),
                                )),
                        )
                        .child(
                            div()
                                .flex()
                                .items_center()
                                .justify_between()
                                .text_size(font_xs())
                                .text_color(c(TEXT_SECONDARY))
                                .child("AO")
                                .child(div().flex().gap_1().children(
                                    [("Auto", -1), ("Off", 0), ("SSAO", 1), ("GTAO", 2)].iter().enumerate().map(|(i, (lbl, m))| {
                                        let eng = self.engine.clone();
                                        let mode = *m;
                                        segmented_pill(("vp-ao", i), *lbl, None, ao_mode == mode)
                                            .on_click(move |_, _, cx| {
                                                eng.borrow().set_render_settings_json(&serde_json::json!({ "aoModeOverride": mode }));
                                                cx.refresh_windows();
                                            })
                                    }),
                                )),
                        )
                        .child(
                            div()
                                .flex()
                                .items_center()
                                .justify_between()
                                .text_size(font_xs())
                                .text_color(c(TEXT_SECONDARY))
                                .child("Screen-Space Reflections")
                                .child(ui_switch("vp-ssr-sw", ssr, move |_, cx| {
                                    eng_ssr.borrow().set_render_settings_json(&serde_json::json!({ "enableSSR": !ssr }));
                                    cx.refresh_windows();
                                })),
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
                                    eng_bloom.borrow().set_render_settings_json(&serde_json::json!({ "enableBloom": !bloom }));
                                    cx.refresh_windows();
                                })),
                        ),
                )
            })
            // Floating Camera Settings Popover
            .when_some(cam_settings, |this, cs| {
                let fov = cs.get("fov").and_then(|v| v.as_f64()).unwrap_or(60.0) as f32;
                let fly = cs.get("flySpeed").and_then(|v| v.as_f64()).unwrap_or(10.0) as f32;
                let mouse_sens = cs.get("mouseSensitivity").and_then(|v| v.as_f64()).unwrap_or(0.002) as f32;
                let zoom_sens = cs.get("zoomSensitivity").and_then(|v| v.as_f64()).unwrap_or(1.5) as f32;
                let inertia = cs.get("enableInertia").and_then(|v| v.as_bool()).unwrap_or(true);
                let near_p = cs.get("nearPlane").and_then(|v| v.as_f64()).unwrap_or(0.1) as f32;
                let far_p = cs.get("farPlane").and_then(|v| v.as_f64()).unwrap_or(1000.0) as f32;
                let e_reset = eng_reset.clone();

                this.child(
                    div()
                        .id("cam-settings-popover")
                        .absolute()
                        .top(px(40.0))
                        .right_2()
                        .w(px(236.0))
                        .p_2p5()
                        .rounded(px(RADIUS_MD))
                        .bg(c(POPOVER_BG))
                        .border_1()
                        .border_color(c(BORDER))
                        .shadow(shadow_popover())
                        .flex()
                        .flex_col()
                        .gap_1p5()
                        .on_mouse_down(MouseButton::Left, |_, _, cx| cx.stop_propagation())
                        .on_mouse_down(MouseButton::Right, |_, _, cx| cx.stop_propagation())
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
                                    ui_button("cam-reset-btn", "Reset", ButtonVariant::Ghost, ButtonSize::Xs, Some(Icon::RefreshCw))
                                        .on_click(move |_, _, cx| {
                                            e_reset.borrow().reset_camera();
                                            cx.refresh_windows();
                                        }),
                                ),
                        )
                        .child(cam_step_row("FOV", fov, 5.0, 20.0, 120.0, "deg", cx, |val| {
                            serde_json::json!({ "fov": val })
                        }))
                        .child(cam_step_row("Fly Speed", fly, 2.0, 1.0, 100.0, "m/s", cx, |val| {
                            serde_json::json!({ "flySpeed": val })
                        }))
                        .child(cam_step_row("Mouse Sens", mouse_sens * 1000.0, 0.5, 0.5, 20.0, "", cx, |val| {
                            serde_json::json!({ "mouseSensitivity": val / 1000.0 })
                        }))
                        .child(cam_step_row("Zoom Speed", zoom_sens, 0.25, 0.2, 10.0, "", cx, |val| {
                            serde_json::json!({ "zoomSensitivity": val })
                        }))
                        .child(cam_step_row("Near Clip", near_p, 0.05, 0.01, 10.0, "", cx, |val| {
                            serde_json::json!({ "nearPlane": val })
                        }))
                        .child(cam_step_row("Far Clip", far_p, 250.0, 50.0, 20000.0, "", cx, |val| {
                            serde_json::json!({ "farPlane": val })
                        }))
                        .child(
                            div()
                                .flex()
                                .items_center()
                                .justify_between()
                                .text_size(font_xs())
                                .text_color(c(TEXT_SECONDARY))
                                .child("Camera Inertia")
                                .child({
                                    let eng_sw = eng_inertia.clone();
                                    ui_switch("cam-inertia", inertia, move |_, cx| {
                                        eng_sw.borrow().set_camera_settings_json(&serde_json::json!({ "enableInertia": !inertia }));
                                        cx.refresh_windows();
                                    })
                                }),
                        ),
                )
            })
            // Bottom Left - Viewport Resolution
            .child(
                div()
                    .absolute()
                    .bottom_2()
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
    }
}

fn cam_step_row<F>(
    label: &'static str,
    val: f32,
    step: f32,
    min_v: f32,
    max_v: f32,
    unit: &'static str,
    cx: &mut Context<ViewportPanel>,
    build_json: F,
) -> gpui::AnyElement
where
    F: Fn(f32) -> serde_json::Value + Clone + 'static,
{
    let b_dec = build_json.clone();
    let b_inc = build_json;
    div()
        .h(px(22.0))
        .flex()
        .items_center()
        .justify_between()
        .gap_2()
        .child(
            div()
                .text_size(font_xs())
                .text_color(c(TEXT_SECONDARY))
                .child(label),
        )
        .child(
            div()
                .flex()
                .items_center()
                .gap_1()
                .child(
                    div()
                        .id(ElementId::Name(format!("cam-dec-{label}").into()))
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
                        .on_click(cx.listener(move |this, _, _, cx| {
                            let next = (val - step).clamp(min_v, max_v);
                            this.engine.borrow().set_camera_settings_json(&b_dec(next));
                            cx.notify();
                        }))
                        .child("-"),
                )
                .child(
                    div()
                        .w(px(58.0))
                        .h(px(18.0))
                        .rounded(px(RADIUS_SM))
                        .bg(c(SURFACE))
                        .flex()
                        .items_center()
                        .justify_center()
                        .text_size(font_xs())
                        .text_color(c(TEXT))
                        .child(if unit.is_empty() {
                            format_compact_float(val)
                        } else {
                            format!("{} {unit}", format_compact_float(val))
                        }),
                )
                .child(
                    div()
                        .id(ElementId::Name(format!("cam-inc-{label}").into()))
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
                        .on_click(cx.listener(move |this, _, _, cx| {
                            let next = (val + step).clamp(min_v, max_v);
                            this.engine.borrow().set_camera_settings_json(&b_inc(next));
                            cx.notify();
                        }))
                        .child("+"),
                ),
        )
        .into_any_element()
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
