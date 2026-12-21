#![allow(dead_code)]

//! Runtime game-view panel backed by the engine's primary camera surface.

use std::cell::{Cell, RefCell};
use std::rc::Rc;
use std::time::{Duration, Instant};

use gpui::{
    AnyElement, Context, IntoElement, ObjectFit, ParentElement, Styled, Window,
    WindowsSharedSurface, div, prelude::*, px, surface,
};

use crate::engine::EngineBridge;
use crate::ui::context_menu::MenuItem;
use crate::ui::controls::segmented_pill;
use crate::ui::icons::Icon;
use crate::ui::overlay::OverlayState;
use crate::ui::popover::{
    PopoverPlacement, TriggerBoundsMap, get_trigger_bounds, new_trigger_bounds_map, ui_combo_box,
};
use crate::ui::theme::{
    BG, BORDER_SUBTLE, FONT_UI, HEADER_BG, PANEL_BG, TEXT_MUTED, TEXT_SECONDARY, c, font_xs,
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
    pub aspect: AspectPreset,
    pub last_size: Rc<RefCell<(f32, f32)>>,
    pending_camera_resize: Rc<RefCell<Option<(u32, u32)>>>,
    applied_camera_size: Rc<Cell<(u32, u32)>>,
    pending_texture_resize: Rc<RefCell<Option<((u32, u32), Instant)>>>,
    applied_size: Rc<RefCell<(u32, u32)>>,
    last_surface_size: Rc<Cell<(u32, u32)>>,
    was_resizing: Cell<bool>,
    shared_surface: Option<WindowsSharedSurface>,
}

impl GameViewportPanel {
    /// Creates a game viewport connected to the engine bridge.
    pub fn new(engine: Rc<RefCell<EngineBridge>>) -> Self {
        Self {
            engine,
            overlay: Rc::new(RefCell::new(OverlayState::default())),
            trigger_bounds: new_trigger_bounds_map(),
            aspect: AspectPreset::Free,
            last_size: Rc::new(RefCell::new((640.0, 360.0))),
            pending_camera_resize: Rc::new(RefCell::new(None)),
            applied_camera_size: Rc::new(Cell::new((0, 0))),
            pending_texture_resize: Rc::new(RefCell::new(None)),
            applied_size: Rc::new(RefCell::new((0, 0))),
            last_surface_size: Rc::new(Cell::new((0, 0))),
            was_resizing: Cell::new(false),
            shared_surface: None,
        }
    }

    /// Replaces the shared render surface presented by the viewport.
    pub fn set_shared_surface(&mut self, surface: Option<WindowsSharedSurface>) {
        self.shared_surface = surface;
    }

    /// Connects the viewport to the workspace's shared overlay state.
    pub fn set_overlay(&mut self, overlay: Rc<RefCell<OverlayState>>) {
        self.overlay = overlay;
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
    // Game camera toolbar and the rendered game surface.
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
        let pending_camera_resize = self.pending_camera_resize.clone();
        let applied_camera_size = self.applied_camera_size.clone();
        let pending_texture_resize = self.pending_texture_resize.clone();
        let applied_size = self.applied_size.clone();
        let scale_factor = window.scale_factor();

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

        div()
            .id("game-viewport-panel")
            .p_0()
            .m_0()
            .size_full()
            .flex()
            .flex_col()
            .bg(c(BG))
            .font_family(FONT_UI)
            // Compact toolbar directly flush above the surface (no gap/padding below)
            .child(
                div()
                    .h(px(28.0))
                    .px_2()
                    .bg(c(HEADER_BG))
                    .border_b_1()
                    .border_color(c(BORDER_SUBTLE))
                    .flex()
                    .items_center()
                    .justify_between()
                    .gap_2()
                    .child(
                        div()
                            .text_size(font_xs())
                            .text_color(c(TEXT_SECONDARY))
                            .truncate()
                            .child(camera_label),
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
            // Full-bleed viewport frame (zero padding or margin around surface)
            .child(
                div()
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
