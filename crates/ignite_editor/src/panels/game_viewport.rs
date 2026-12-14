#![allow(dead_code)]

use std::cell::RefCell;
use std::rc::Rc;

use gpui::{
    AnyElement, Context, IntoElement, ParentElement, Styled, Window, WindowsSharedSurface, div,
    prelude::*, px, surface,
};

use crate::engine::{EngineBridge,};
use crate::ui::controls::{segmented_pill,};
use crate::ui::icons::{Icon,};
use crate::ui::theme::{
    BG, BORDER_SUBTLE, FONT_UI, HEADER_BG, PANEL_BG, RADIUS_SM,
    SURFACE, TEXT_MUTED, c, font_xs,
};

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum AspectPreset {
    Free,
    Ratio16x9,
    Ratio16x10,
    Ratio4x3,
    Ratio21x9,
    Ratio1x1,
}

impl AspectPreset {
    pub const ALL: [AspectPreset; 6] = [
        AspectPreset::Free,
        AspectPreset::Ratio16x9,
        AspectPreset::Ratio16x10,
        AspectPreset::Ratio4x3,
        AspectPreset::Ratio21x9,
        AspectPreset::Ratio1x1,
    ];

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

pub struct GameViewportPanel {
    engine: Rc<RefCell<EngineBridge>>,
    pub aspect: AspectPreset,
    pub last_size: Rc<RefCell<(f32, f32)>>,
}

impl GameViewportPanel {
    pub fn new(engine: Rc<RefCell<EngineBridge>>) -> Self {
        Self {
            engine,
            aspect: AspectPreset::Ratio16x9,
            last_size: Rc::new(RefCell::new((1280.0, 720.0))),
        }
    }

    pub fn render_panel(
        &mut self,
        shared_surface: Option<WindowsSharedSurface>,
        _window: &mut Window,
        cx: &mut Context<Self>,
    ) -> impl IntoElement {
        let (has_cam, use_cam, cam_name, cam_fov, scene_state) = {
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
        let (avail_w, avail_h) = *self.last_size.borrow();
        let (target_w, target_h) = match self.aspect.ratio() {
            None => (avail_w.max(64.0), avail_h.max(64.0)),
            Some(r) => {
                let w = avail_w.max(64.0);
                let h = avail_h.max(64.0);
                if (w / h) > r {
                    ((h * r).max(64.0), h)
                } else {
                    (w, (w / r).max(64.0))
                }
            }
        };

        let surf_el: AnyElement = if let Some(shared) = shared_surface {
            div()
                .w(px(target_w))
                .h(px(target_h))
                .rounded(px(RADIUS_SM))
                .overflow_hidden()
                .border_1()
                .border_color(c(BORDER_SUBTLE))
                .child(surface(shared).size_full())
                .into_any_element()
        } else {
            div()
                .text_size(font_xs())
                .text_color(c(TEXT_MUTED))
                .child("Waiting for render target...")
                .into_any_element()
        };

        let camera_label = if has_cam {
            format!("{cam_name} ({cam_fov:.0}°)")
        } else {
            "No Primary Camera".to_string()
        };

        div()
            .id("game-viewport-panel")
            .p_0()
            .size_full()
            .flex()
            .flex_col()
            .bg(c(BG))
            .font_family(FONT_UI)
            // Compact toolbar
            .child(
                div()
                    .h(px(30.0))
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
                            .child(camera_label)
                    )
                    // Aspect Ratio Presets
                    .child(
                        div()
                            .flex()
                            .items_center()
                            .gap_0p5()
                            .p(px(2.0))
                            .rounded(px(RADIUS_SM))
                            .bg(c(SURFACE))
                            .border_1()
                            .border_color(c(BORDER_SUBTLE))
                            .children(AspectPreset::ALL.iter().enumerate().map(|(i, preset)| {
                                let p = *preset;
                                segmented_pill(
                                    ("game-aspect", i),
                                    p.label(),
                                    None,
                                    self.aspect == p,
                                )
                                .on_click(cx.listener(
                                    move |this, _, _, cx| {
                                        this.aspect = p;
                                        cx.notify();
                                    },
                                ))
                            })),
                    )
                    // Primary camera toggle & quick play/stop
                    .child(
                        div()
                            .flex()
                            .items_center()
                            .gap_1()
                            .child(
                                segmented_pill(
                                    "game-use-cam",
                                    if use_cam { "Camera Preview: ON" } else { "Camera Preview: OFF" },
                                    Some(Icon::Camera),
                                    use_cam,
                                )
                                .on_click(cx.listener(move |this, _, _, cx| {
                                    this.engine.borrow().set_use_primary_camera(!use_cam);
                                    cx.notify();
                                })),
                            )
                    ),
            )
            // Letterboxed viewport frame
            .child(
                div()
                    .relative()
                    .flex_1()
                    .min_h_0()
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
                                let w = f32::from(bounds.size.width) - 16.0;
                                let h = f32::from(bounds.size.height) - 16.0;
                                *last_size_ref.borrow_mut() = (w.max(64.0), h.max(64.0));
                            },
                        )
                        .absolute()
                        .inset_0(),
                    ),
            )
    }
}
