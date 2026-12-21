#![allow(dead_code)]

//! Workspace status bar elements and engine activity indicators.

use std::cell::RefCell;
use std::rc::Rc;

use gpui::{
    AnyElement, App, Context, IntoElement, ParentElement, Styled, Window, div, prelude::*, px,
};

use crate::engine::{EngineBridge, fixed_c_buf_to_string};
use crate::panels::inspector::InspectorTarget;
use crate::ui::controls::{ButtonSize, ButtonVariant, ui_badge, ui_button};
use crate::ui::icons::{Icon, lucide_icon};
use crate::ui::overlay::{
    EditorViewKind, OverlayState, notify_editor_views, notify_overlay_views, notify_scene_views,
};
use crate::ui::popover::{
    AnchoredPopoverState, PopoverPlacement, TriggerBoundsMap, get_trigger_bounds,
    new_trigger_bounds_map, track_trigger_bounds,
};
use crate::ui::theme::{
    BORDER_SUBTLE, FONT_UI, HEADER_BG, PRIMARY_BG, RADIUS_SM, STATUS_SUCCESS, STATUS_WARNING,
    SURFACE, TEXT_MUTED, TEXT_SECONDARY, c, font_xs,
};
use crate::ui::tooltip::TooltipExt;
use crate::ui::unsaved_assets::{UnsavedItem, UnsavedKind, render_unsaved_popover_content};
use ignite_engine_sys::{IgniteEngineStatus, IgniteGIStatus};

/// Status bar state for project, scene, FPS, unsaved items, and bake information.
pub struct StatusBarPanel {
    engine: Rc<RefCell<EngineBridge>>,
    inspector_target: Rc<RefCell<InspectorTarget>>,
    overlay: Rc<RefCell<OverlayState>>,
    trigger_bounds: TriggerBoundsMap,
    pub entity_count: usize,
    pub fps: f32,
    pub vsync: bool,
    pub eng_status: IgniteEngineStatus,
    pub gi_status: IgniteGIStatus,
    pub unsaved_items: Vec<UnsavedItem>,
}

impl StatusBarPanel {
    /// Creates a status bar panel connected to shared engine and overlay state.
    pub fn new(
        engine: Rc<RefCell<EngineBridge>>,
        inspector_target: Rc<RefCell<InspectorTarget>>,
        entity_count: usize,
    ) -> Self {
        let (eng_status, gi_status, fps, vsync, unsaved_items) = {
            let eng = engine.borrow();
            let live_fps = eng.last_fps();
            (
                eng.engine_status(),
                eng.gi_status(),
                if live_fps > 0.1 { live_fps } else { eng.fps },
                eng.is_vsync(),
                eng.dirty_assets_list(),
            )
        };
        Self {
            engine,
            inspector_target,
            overlay: Rc::new(RefCell::new(OverlayState::default())),
            trigger_bounds: new_trigger_bounds_map(),
            entity_count,
            fps,
            vsync,
            eng_status,
            gi_status,
            unsaved_items,
        }
    }

    /// Connects the status bar to the workspace overlay for the Unsaved Assets popover.
    pub fn set_overlay(&mut self, overlay: Rc<RefCell<OverlayState>>) {
        self.overlay = overlay;
    }

    /// Refreshes the displayed snapshot from current engine and project state.
    pub fn sync_snapshot(
        &mut self,
        entity_count: usize,
        fps: f32,
        vsync: bool,
        eng_status: IgniteEngineStatus,
        gi_status: Option<IgniteGIStatus>,
        cx: &mut Context<Self>,
    ) {
        let unsaved = self.engine.borrow().dirty_assets_list();
        let mut changed = self.entity_count != entity_count
            || self.vsync != vsync
            || (self.fps - fps).abs() >= 0.4
            || self.eng_status != eng_status
            || self.unsaved_items != unsaved;
        self.entity_count = entity_count;
        self.fps = fps;
        self.vsync = vsync;
        self.eng_status = eng_status;
        self.unsaved_items = unsaved;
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

    /// Toggles the spring-animated Unsaved Assets popover above the status bar.
    pub fn toggle_unsaved_popover(&self, fallback: gpui::Point<gpui::Pixels>, cx: &mut App) {
        let already_open = self
            .overlay
            .borrow()
            .anchored_popover
            .as_ref()
            .is_some_and(|p| p.tag == "sb-unsaved");
        if already_open {
            self.overlay.borrow_mut().close_anchored_popover();
            notify_overlay_views(cx);
            return;
        }
        let bounds = get_trigger_bounds(&self.trigger_bounds, "sb-unsaved-btn", fallback);
        let items = self.unsaved_items.clone();
        let eng = self.engine.clone();
        let ov = self.overlay.clone();
        self.overlay
            .borrow_mut()
            .open_anchored_popover(AnchoredPopoverState {
                tag: "sb-unsaved".to_string(),
                trigger: bounds,
                placement: PopoverPlacement::TopEnd,
                width: 310.0,
                est_height: 280.0,
                gap: 6.0,
                renderer: Rc::new(move |_, _| {
                    let e_s1 = eng.clone();
                    let e_d1 = eng.clone();
                    let e_sa = eng.clone();
                    let e_da = eng.clone();
                    let ov_sa = ov.clone();
                    let ov_da = ov.clone();
                    render_unsaved_popover_content(
                        items.clone(),
                        Rc::new(move |item, _, cx| {
                            let (handles, s_scn, s_prj) = match item.kind {
                                UnsavedKind::Scene => (vec![], true, false),
                                UnsavedKind::Project => (vec![], false, true),
                                _ => (vec![item.handle], false, false),
                            };
                            e_s1.borrow().save_dirty_assets(&handles, s_scn, s_prj);
                            notify_scene_views(cx);
                            notify_overlay_views(cx);
                        }),
                        Rc::new(move |item, _, cx| {
                            let (handles, d_scn, d_prj) = match item.kind {
                                UnsavedKind::Scene => (vec![], true, false),
                                UnsavedKind::Project => (vec![], false, true),
                                _ => (vec![item.handle], false, false),
                            };
                            e_d1.borrow().discard_dirty_assets(&handles, d_scn, d_prj);
                            notify_scene_views(cx);
                            notify_overlay_views(cx);
                        }),
                        Rc::new(move |_, cx| {
                            let list = e_sa.borrow().dirty_assets_list();
                            let handles: Vec<u64> = list
                                .iter()
                                .filter(|i| matches!(i.kind, UnsavedKind::Asset | UnsavedKind::HostedEditor))
                                .map(|i| i.handle)
                                .collect();
                            e_sa.borrow().save_dirty_assets(&handles, true, true);
                            ov_sa.borrow_mut().close_anchored_popover();
                            notify_scene_views(cx);
                            notify_overlay_views(cx);
                        }),
                        Rc::new(move |_, cx| {
                            let list = e_da.borrow().dirty_assets_list();
                            let handles: Vec<u64> = list
                                .iter()
                                .filter(|i| matches!(i.kind, UnsavedKind::Asset | UnsavedKind::HostedEditor))
                                .map(|i| i.handle)
                                .collect();
                            e_da.borrow().discard_dirty_assets(&handles, true, true);
                            ov_da.borrow_mut().close_anchored_popover();
                            notify_scene_views(cx);
                            notify_overlay_views(cx);
                        }),
                    )
                }),
            });
        notify_overlay_views(cx);
    }
}

impl gpui::Render for StatusBarPanel {
    fn render(&mut self, window: &mut Window, cx: &mut Context<Self>) -> impl IntoElement {
        render_status_bar_from_snapshot(
            &self.engine,
            &self.inspector_target,
            Some((&self.overlay, &self.trigger_bounds, &self.unsaved_items)),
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
            eng.gi_status(),
            eng.engine_status(),
            if live_fps > 0.1 { live_fps } else { eng.fps },
            eng.is_vsync(),
        )
    };
    render_status_bar_from_snapshot(
        engine,
        inspector_target,
        None,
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
#[allow(clippy::too_many_arguments)]
fn render_status_bar_from_snapshot(
    engine: &Rc<RefCell<EngineBridge>>,
    inspector_target: &Rc<RefCell<InspectorTarget>>,
    unsaved_ctx: Option<(&Rc<RefCell<OverlayState>>, &TriggerBoundsMap, &[UnsavedItem])>,
    entity_count: usize,
    gi: &IgniteGIStatus,
    eng_status: &IgniteEngineStatus,
    fps: f32,
    vsync: bool,
    _window: &mut Window,
    _cx: &mut App,
) -> AnyElement {
    let raw_status = fixed_c_buf_to_string(&eng_status.status);
    let status_text = if raw_status.is_empty() {
        "Ready".to_string()
    } else {
        raw_status
    };
    let is_loading = eng_status.isLoading != 0;
    let worker_busy = eng_status.workerBusy != 0;
    let load_progress = eng_status.progress;
    let load_completed = eng_status.completed as u64;
    let load_total = eng_status.total as u64;
    let show_load_bar = is_loading || worker_busy || load_total > 0;

    let is_baking = gi.isBaking != 0;
    let has_vol = gi.hasVolume != 0;
    let out_of_date = gi.outOfDate != 0;
    let progress = gi.progress;
    let completed = gi.completedProbes as u64;
    let total = gi.totalProbes as u64;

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
        // Right: Unsaved Assets button, Entity count, VSync & FPS
        .child(
            div()
                .flex()
                .items_center()
                .gap_2()
                .text_size(font_xs())
                .text_color(c(TEXT_SECONDARY))
                .when_some(unsaved_ctx, |row, (ov, tb, items)| {
                    let count = items.len();
                    let ov_click = ov.clone();
                    let tb_click = tb.clone();
                    let eng_click = engine.clone();
                    let items_owned = items.to_vec();
                    let label = if count == 0 {
                        "All Saved".to_string()
                    } else {
                        format!("{count} Unsaved")
                    };
                    row.child(
                        div()
                            .id("sb-unsaved-btn")
                            .relative()
                            .h(px(18.0))
                            .px_1p5()
                            .rounded(px(RADIUS_SM))
                            .bg(if count > 0 {
                                crate::ui::theme::c_alpha(STATUS_WARNING, 0x26)
                            } else {
                                c(SURFACE)
                            })
                            .border_1()
                            .border_color(if count > 0 {
                                c(STATUS_WARNING)
                            } else {
                                c(BORDER_SUBTLE)
                            })
                            .cursor_pointer()
                            .flex()
                            .items_center()
                            .gap_1()
                            .child(track_trigger_bounds("sb-unsaved-btn", tb.clone()))
                            .child(
                                div()
                                    .w(px(6.0))
                                    .h(px(6.0))
                                    .rounded(px(3.0))
                                    .bg(c(if count > 0 { STATUS_WARNING } else { STATUS_SUCCESS })),
                            )
                            .child(
                                div()
                                    .text_size(font_xs())
                                    .text_color(c(if count > 0 {
                                        crate::ui::theme::TEXT
                                    } else {
                                        TEXT_MUTED
                                    }))
                                    .child(label),
                            )
                            .on_click(move |ev, _, cx| {
                                let already_open = ov_click
                                    .borrow()
                                    .anchored_popover
                                    .as_ref()
                                    .is_some_and(|p| p.tag == "sb-unsaved");
                                if already_open {
                                    ov_click.borrow_mut().close_anchored_popover();
                                    notify_overlay_views(cx);
                                    return;
                                }
                                let bounds = get_trigger_bounds(
                                    &tb_click,
                                    "sb-unsaved-btn",
                                    ev.position(),
                                );
                                let list = items_owned.clone();
                                let eng_pop = eng_click.clone();
                                let ov_pop = ov_click.clone();
                                ov_click.borrow_mut().open_anchored_popover(AnchoredPopoverState {
                                    tag: "sb-unsaved".to_string(),
                                    trigger: bounds,
                                    placement: PopoverPlacement::TopEnd,
                                    width: 310.0,
                                    est_height: 280.0,
                                    gap: 6.0,
                                    renderer: Rc::new(move |_, _| {
                                        let e_s1 = eng_pop.clone();
                                        let e_d1 = eng_pop.clone();
                                        let e_sa = eng_pop.clone();
                                        let e_da = eng_pop.clone();
                                        let ov_sa = ov_pop.clone();
                                        let ov_da = ov_pop.clone();
                                        render_unsaved_popover_content(
                                            list.clone(),
                                            Rc::new(move |item, _, cx| {
                                                let (handles, s_scn, s_prj) = match item.kind {
                                                    UnsavedKind::Scene => (vec![], true, false),
                                                    UnsavedKind::Project => (vec![], false, true),
                                                    _ => (vec![item.handle], false, false),
                                                };
                                                e_s1.borrow().save_dirty_assets(&handles, s_scn, s_prj);
                                                notify_scene_views(cx);
                                                notify_overlay_views(cx);
                                            }),
                                            Rc::new(move |item, _, cx| {
                                                let (handles, d_scn, d_prj) = match item.kind {
                                                    UnsavedKind::Scene => (vec![], true, false),
                                                    UnsavedKind::Project => (vec![], false, true),
                                                    _ => (vec![item.handle], false, false),
                                                };
                                                e_d1.borrow().discard_dirty_assets(&handles, d_scn, d_prj);
                                                notify_scene_views(cx);
                                                notify_overlay_views(cx);
                                            }),
                                            Rc::new(move |_, cx| {
                                                let cur = e_sa.borrow().dirty_assets_list();
                                                let handles: Vec<u64> = cur
                                                    .iter()
                                                    .filter(|i| matches!(i.kind, UnsavedKind::Asset | UnsavedKind::HostedEditor))
                                                    .map(|i| i.handle)
                                                    .collect();
                                                e_sa.borrow().save_dirty_assets(&handles, true, true);
                                                ov_sa.borrow_mut().close_anchored_popover();
                                                notify_scene_views(cx);
                                                notify_overlay_views(cx);
                                            }),
                                            Rc::new(move |_, cx| {
                                                let cur = e_da.borrow().dirty_assets_list();
                                                let handles: Vec<u64> = cur
                                                    .iter()
                                                    .filter(|i| matches!(i.kind, UnsavedKind::Asset | UnsavedKind::HostedEditor))
                                                    .map(|i| i.handle)
                                                    .collect();
                                                e_da.borrow().discard_dirty_assets(&handles, true, true);
                                                ov_da.borrow_mut().close_anchored_popover();
                                                notify_scene_views(cx);
                                                notify_overlay_views(cx);
                                            }),
                                        )
                                    }),
                                });
                                notify_overlay_views(cx);
                            })
                            .with_tooltip("sb-unsaved-tip", "View and manage unsaved scenes & assets"),
                    )
                    .child(div().text_color(c(TEXT_MUTED)).child("•"))
                })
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
