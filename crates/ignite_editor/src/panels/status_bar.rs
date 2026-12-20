#![allow(dead_code)]

//! Workspace status bar elements and engine activity indicators.

use std::cell::RefCell;
use std::rc::Rc;

use gpui::{
    AnyElement, App, Context, IntoElement, ParentElement, Styled, Window, div, prelude::*, px,
};

use crate::engine::EngineBridge;
use crate::panels::inspector::InspectorTarget;
use crate::ui::controls::{ButtonSize, ButtonVariant, ui_badge, ui_button};
use crate::ui::icons::{Icon, lucide_icon};
use crate::ui::overlay::{EditorViewKind, notify_editor_views, notify_scene_views};
use crate::ui::theme::{
    BORDER_SUBTLE, FONT_UI, HEADER_BG, PRIMARY_BG, RADIUS_SM, STATUS_SUCCESS, STATUS_WARNING,
    SURFACE, TEXT_MUTED, TEXT_SECONDARY, c, font_xs,
};
use crate::ui::tooltip::TooltipExt;

/// Status bar state for project, scene, FPS, and bake information.
pub struct StatusBarPanel {
    engine: Rc<RefCell<EngineBridge>>,
    inspector_target: Rc<RefCell<InspectorTarget>>,
    pub entity_count: usize,
    pub fps: f32,
    pub vsync: bool,
    pub eng_status: serde_json::Value,
    pub gi_status: serde_json::Value,
}

impl StatusBarPanel {
    /// Creates a status bar panel connected to shared engine and overlay state.
    pub fn new(
        engine: Rc<RefCell<EngineBridge>>,
        inspector_target: Rc<RefCell<InspectorTarget>>,
        entity_count: usize,
    ) -> Self {
        let (eng_status, gi_status, fps, vsync) = {
            let eng = engine.borrow();
            let live_fps = eng.last_fps();
            (
                eng.engine_status_json(),
                eng.gi_status_json(),
                if live_fps > 0.1 { live_fps } else { eng.fps },
                eng.is_vsync(),
            )
        };
        Self {
            engine,
            inspector_target,
            entity_count,
            fps,
            vsync,
            eng_status,
            gi_status,
        }
    }

    /// Refreshes the displayed snapshot from current engine and project state.
    pub fn sync_snapshot(
        &mut self,
        entity_count: usize,
        fps: f32,
        vsync: bool,
        eng_status: serde_json::Value,
        gi_status: Option<serde_json::Value>,
        cx: &mut Context<Self>,
    ) {
        let mut changed = self.entity_count != entity_count
            || self.vsync != vsync
            || (self.fps - fps).abs() >= 0.4
            || self.eng_status != eng_status;
        self.entity_count = entity_count;
        self.fps = fps;
        self.vsync = vsync;
        self.eng_status = eng_status;
        if let Some(gi) = gi_status {
            if self.gi_status != gi {
                self.gi_status = gi;
                changed = true;
            }
        }
        if changed {
            cx.notify();
        }
    }
}

impl gpui::Render for StatusBarPanel {
    fn render(&mut self, window: &mut Window, cx: &mut Context<Self>) -> impl IntoElement {
        render_status_bar_from_snapshot(
            &self.engine,
            &self.inspector_target,
            self.entity_count,
            &self.gi_status,
            &self.eng_status,
            self.fps,
            self.vsync,
            window,
            cx,
        )
    }
}

/// Renders the editor's bottom status bar from a status panel snapshot.
// Collects engine status for the bottom editor bar.
pub fn render_status_bar(
    engine: &Rc<RefCell<EngineBridge>>,
    inspector_target: &Rc<RefCell<InspectorTarget>>,
    entity_count: usize,
    window: &mut Window,
    cx: &mut App,
) -> AnyElement {
    let (gi, eng_status, fps, vsync) = {
        let eng = engine.borrow();
        let live_fps = eng.last_fps();
        (
            eng.gi_status_json(),
            eng.engine_status_json(),
            if live_fps > 0.1 { live_fps } else { eng.fps },
            eng.is_vsync(),
        )
    };
    render_status_bar_from_snapshot(
        engine,
        inspector_target,
        entity_count,
        &gi,
        &eng_status,
        fps,
        vsync,
        window,
        cx,
    )
}

// Quick spawn actions, engine progress and viewport statistics.
fn render_status_bar_from_snapshot(
    engine: &Rc<RefCell<EngineBridge>>,
    inspector_target: &Rc<RefCell<InspectorTarget>>,
    entity_count: usize,
    gi: &serde_json::Value,
    eng_status: &serde_json::Value,
    fps: f32,
    vsync: bool,
    _window: &mut Window,
    _cx: &mut App,
) -> AnyElement {
    let status_text = eng_status
        .get("status")
        .and_then(|v| v.as_str())
        .unwrap_or("Ready")
        .to_string();
    let is_loading = eng_status
        .get("isLoading")
        .and_then(|v| v.as_bool())
        .unwrap_or(false);
    let worker_busy = eng_status
        .get("workerBusy")
        .and_then(|v| v.as_bool())
        .unwrap_or(false);
    let load_progress = eng_status
        .get("progress")
        .and_then(|v| v.as_f64())
        .unwrap_or(0.0) as f32;
    let load_completed = eng_status
        .get("completed")
        .and_then(|v| v.as_u64())
        .unwrap_or(0);
    let load_total = eng_status
        .get("total")
        .and_then(|v| v.as_u64())
        .unwrap_or(0);
    let show_load_bar = is_loading || worker_busy || load_total > 0;

    let is_baking = gi
        .get("isBaking")
        .and_then(|v| v.as_bool())
        .unwrap_or(false);
    let has_vol = gi
        .get("hasVolume")
        .and_then(|v| v.as_bool())
        .unwrap_or(false);
    let out_of_date = gi
        .get("outOfDate")
        .and_then(|v| v.as_bool())
        .unwrap_or(false);
    let progress = gi.get("progress").and_then(|v| v.as_f64()).unwrap_or(0.0) as f32;
    let completed = gi
        .get("completedProbes")
        .and_then(|v| v.as_u64())
        .unwrap_or(0);
    let total = gi.get("totalProbes").and_then(|v| v.as_u64()).unwrap_or(0);

    let spawn_btn = |id: &'static str,
                     lbl: &'static str,
                     preset: &'static str,
                     tip: &'static str,
                     ico: Icon| {
        let eng = engine.clone();
        let tgt = inspector_target.clone();
        ui_button(id, lbl, ButtonVariant::Ghost, ButtonSize::Xs, Some(ico))
            .on_click(move |_, _, cx| {
                if let Some(uid) = eng.borrow_mut().create_entity_preset(preset, 0) {
                    *tgt.borrow_mut() = InspectorTarget::Entity(uid);
                }
                notify_scene_views(cx);
            })
            .with_tooltip(id, tip)
    };

    let eng_bake = engine.clone();
    let eng_cancel = engine.clone();

    div()
        .id("status-bar")
        .h(px(24.0))
        .w_full()
        .px_2()
        .bg(c(HEADER_BG))
        .border_t_1()
        .border_color(c(BORDER_SUBTLE))
        .font_family(FONT_UI)
        .flex()
        .items_center()
        .justify_between()
        .gap_2()
        // Left: quick spawn bar
        .child(
            div()
                .flex()
                .items_center()
                .gap_1()
                .child(
                    div()
                        .text_size(font_xs())
                        .text_color(c(TEXT_MUTED))
                        .child("Quick Add:"),
                )
                .child(spawn_btn(
                    "sb-cube",
                    "Cube",
                    "Cube",
                    "Spawn a Cube entity",
                    Icon::Box,
                ))
                .child(spawn_btn(
                    "sb-light",
                    "Light",
                    "PointLight",
                    "Spawn a Point Light",
                    Icon::Lightbulb,
                ))
                .child(spawn_btn(
                    "sb-cam",
                    "Camera",
                    "Camera",
                    "Spawn a Camera entity",
                    Icon::Camera,
                ))
                .child(spawn_btn(
                    "sb-folder",
                    "Folder",
                    "Folder",
                    "Create a new scene Folder",
                    Icon::FolderPlus,
                )),
        )
        // Center: Engine status / Asset load progress + GI status / progress
        .child(
            div()
                .flex()
                .items_center()
                .gap_2()
                .when(show_load_bar, |this| {
                    let frac = if is_loading && load_total > 0 {
                        load_progress.clamp(0.0, 1.0)
                    } else if worker_busy {
                        0.45
                    } else {
                        1.0
                    };
                    let lbl = if is_loading && load_total > 0 {
                        format!("{status_text} ({load_completed}/{load_total})")
                    } else {
                        status_text.clone()
                    };
                    this.child(
                        div()
                            .flex()
                            .items_center()
                            .gap_1p5()
                            .child(
                                div()
                                    .w(px(108.0))
                                    .h(px(8.0))
                                    .rounded(px(4.0))
                                    .bg(c(SURFACE))
                                    .border_1()
                                    .border_color(c(BORDER_SUBTLE))
                                    .overflow_hidden()
                                    .child(
                                        div()
                                            .h_full()
                                            .w(px((frac * 108.0).max(8.0)))
                                            .rounded(px(4.0))
                                            .bg(c(STATUS_WARNING)),
                                    ),
                            )
                            .child(
                                div()
                                    .text_size(font_xs())
                                    .text_color(c(TEXT_SECONDARY))
                                    .max_w(px(220.0))
                                    .truncate()
                                    .child(lbl),
                            ),
                    )
                })
                .when(!show_load_bar, |this| {
                    this.child(
                        div()
                            .flex()
                            .items_center()
                            .gap_1()
                            .text_size(font_xs())
                            .text_color(c(TEXT_MUTED))
                            .child(
                                div()
                                    .w(px(6.0))
                                    .h(px(6.0))
                                    .rounded(px(3.0))
                                    .bg(c(STATUS_SUCCESS)),
                            )
                            .child(status_text.clone()),
                    )
                })
                .when(is_baking, |this| {
                    this.child(
                        div()
                            .w(px(120.0))
                            .h(px(10.0))
                            .rounded(px(5.0))
                            .bg(c(SURFACE))
                            .overflow_hidden()
                            .child(
                                div()
                                    .h_full()
                                    .w(px((progress.clamp(0.0, 1.0) * 120.0).max(4.0)))
                                    .bg(c(PRIMARY_BG)),
                            ),
                    )
                    .child(
                        div()
                            .text_size(font_xs())
                            .text_color(c(TEXT_SECONDARY))
                            .child(format!("GI {completed}/{total} ({:.0}%)", progress * 100.0)),
                    )
                    .child(
                        ui_button(
                            "sb-gi-cancel",
                            "Cancel",
                            ButtonVariant::Destructive,
                            ButtonSize::Xs,
                            Some(Icon::X),
                        )
                        .on_click(move |_, _, cx| {
                            eng_cancel.borrow().cancel_gi_bake();
                            notify_editor_views(EditorViewKind::Workspace, cx);
                        }),
                    )
                })
                .when(!is_baking && has_vol && out_of_date, |this| {
                    this.child(ui_badge("GI Out of Date", Some(STATUS_WARNING)))
                        .child(
                            ui_button(
                                "sb-gi-bake",
                                "Bake GI",
                                ButtonVariant::Secondary,
                                ButtonSize::Xs,
                                Some(Icon::Sun),
                            )
                            .on_click(move |_, _, cx| {
                                eng_bake.borrow().start_gi_bake();
                                notify_editor_views(EditorViewKind::Workspace, cx);
                            })
                            .with_tooltip("sb-gi-bake", "Bake Global Illumination Light Probes"),
                        )
                })
                .when(!is_baking && has_vol && !out_of_date, |this| {
                    this.child(ui_badge("GI Up to Date", Some(STATUS_SUCCESS)))
                }),
        )
        // Right: Entity count, VSync & FPS
        .child(
            div()
                .flex()
                .items_center()
                .gap_2()
                .text_size(font_xs())
                .text_color(c(TEXT_SECONDARY))
                .child(format!("{entity_count} entities"))
                .child(div().text_color(c(TEXT_MUTED)).child("•"))
                .child(if vsync { "VSync: ON" } else { "VSync: OFF" })
                .child(div().text_color(c(TEXT_MUTED)).child("•"))
                .child(
                    div()
                        .px_1p5()
                        .rounded(px(RADIUS_SM))
                        .bg(c(SURFACE))
                        .flex()
                        .items_center()
                        .gap_1()
                        .child(lucide_icon(Icon::Activity, 10.0, STATUS_SUCCESS))
                        .child(format!("{fps:.0} FPS")),
                ),
        )
        .into_any_element()
}
