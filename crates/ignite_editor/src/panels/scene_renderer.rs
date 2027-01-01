#![allow(dead_code)]

//! Scene renderer diagnostics, rendering options, and GI controls.

use std::cell::RefCell;
use std::rc::Rc;

use gpui::{
    AnyElement, Context, ElementId, EntityId, IntoElement, ParentElement, ScrollHandle, Styled,
    Window, div, prelude::*, px,
};

use crate::engine::{EngineBridge, fixed_c_buf_to_string};
use crate::ui::controls::{
    ButtonSize, ButtonVariant, collapsible_card, segmented_pill, ui_badge, ui_button, ui_switch,
};
use crate::ui::icons::Icon;
use crate::ui::overlay::{
    EditorViewKind, notify_editor_views, register_editor_view, unregister_editor_view,
};
use crate::ui::scrollbar::{AxisMode, scroll_area};
use crate::ui::theme::{
    BORDER_SUBTLE, FONT_UI, PANEL_BG, RADIUS_SM, STATUS_INFO, STATUS_SUCCESS, STATUS_WARNING,
    SURFACE, TEXT, TEXT_MUTED, TEXT_SECONDARY, c, font_xs,
};

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
enum RendererTab {
    Settings,
    Statistics,
    Shaders,
}

/// Scene renderer settings and diagnostic panel.
pub struct SceneRendererPanel {
    entity_id: Option<EntityId>,
    engine: Rc<RefCell<EngineBridge>>,
    scroll_handle: ScrollHandle,
    tab: RendererTab,
}

impl SceneRendererPanel {
    /// Creates a renderer panel backed by the shared engine bridge.
    pub fn new(engine: Rc<RefCell<EngineBridge>>) -> Self {
        Self {
            entity_id: None,
            engine,
            scroll_handle: ScrollHandle::new(),
            tab: RendererTab::Settings,
        }
    }

    /// Reports whether the renderer diagnostics tab is selected.
    pub fn is_stats_tab(&self) -> bool {
        self.tab == RendererTab::Statistics
    }

    /// Renders renderer settings, GI controls, or GPU diagnostics.
    // Renderer header, tab selector and active tab content.
    pub fn render_panel(
        &mut self,
        _window: &mut Window,
        cx: &mut Context<Self>,
    ) -> impl IntoElement {
        if self.entity_id.is_none() {
            let id = cx.entity_id();
            self.entity_id = Some(id);
            register_editor_view(EditorViewKind::SceneRenderer, id);
        }
        div()
            .id("scene-renderer-panel")
            .size_full()
            .flex()
            .flex_col()
            .bg(c(PANEL_BG))
            .font_family(FONT_UI)
            // Header + Tab Switcher
            .child(
                crate::ui::panel_layout::panel_header().gap_2().child(
                    div()
                        .flex()
                        .items_center()
                        .gap_1()
                        .child(
                            segmented_pill(
                                "sr-tab-settings",
                                "Settings",
                                None,
                                self.tab == RendererTab::Settings,
                            )
                            .on_click(cx.listener(|this, _, _, cx| {
                                this.tab = RendererTab::Settings;
                                cx.notify();
                            })),
                        )
                        .child(
                            segmented_pill(
                                "sr-tab-stats",
                                "Statistics",
                                None,
                                self.tab == RendererTab::Statistics,
                            )
                            .on_click(cx.listener(|this, _, _, cx| {
                                this.tab = RendererTab::Statistics;
                                cx.notify();
                            })),
                        )
                        .child(
                            segmented_pill(
                                "sr-tab-shaders",
                                "Shaders",
                                None,
                                self.tab == RendererTab::Shaders,
                            )
                            .on_click(cx.listener(|this, _, _, cx| {
                                this.tab = RendererTab::Shaders;
                                cx.notify();
                            })),
                        ),
                ),
            )
            // Scrollable body
            .child(scroll_area(
                "sr-scroll-body",
                &self.scroll_handle,
                AxisMode::Both,
                div()
                    .min_w(px(260.0))
                    .p_2()
                    .flex()
                    .flex_col()
                    .gap_2()
                    .child(match self.tab {
                        RendererTab::Settings => self.render_settings_tab(cx),
                        RendererTab::Statistics => self.render_stats_tab(),
                        RendererTab::Shaders => self.render_shaders_tab(cx),
                    }),
            ))
    }

    // Scene rendering, lighting and quality controls (flat C struct, zero JSON).
    fn render_settings_tab(&self, _cx: &mut Context<Self>) -> AnyElement {
        let rs = self.engine.borrow().render_settings();
        let fill_mode = rs.fillMode;
        let enable_bloom = rs.enableBloom != 0;
        let enable_depth = rs.enableDepthPrepass != 0;
        let enable_gpu_cull = rs.enableGPUCulling != 0;
        let enable_spec_aa = rs.enableSpecularAA != 0;
        let show_grid = rs.gridEnabled3D != 0;
        let show_bbox = rs.showBoundingBox != 0;
        let show_coll = rs.showPhysicsCollider != 0;
        let show_names = rs.showEntityNames != 0;
        let show_gi = rs.showGIProbes != 0;
        let show_nav = rs.showNavMesh != 0;
        let ai_flags = self.engine.borrow().ai_debug_flags();
        let gi_backend = rs.giBackend;
        let scgi = self.engine.borrow().scgi_settings();
        let vgeom = self.engine.borrow().vgeom_settings();
        let render_mode = self.engine.borrow().render_mode();
        let debug_shadow = self.engine.borrow().debug_shadow_mode();

        let eng_s = self.engine.clone();
        let make_toggle = |id: &'static str, lbl: &'static str, key: &'static str, val: bool| {
            let eng = eng_s.clone();
            div()
                .h(px(22.0))
                .flex()
                .items_center()
                .justify_between()
                .text_size(font_xs())
                .text_color(c(TEXT_SECONDARY))
                .child(lbl)
                .child(ui_switch(id, val, move |_, cx| {
                    let mut next = eng.borrow().render_settings();
                    let b = if val { 0 } else { 1 };
                    match key {
                        "enableBloom" => next.enableBloom = b,
                        "enableDepthPrepass" => next.enableDepthPrepass = b,
                        "enableGPUCulling" => next.enableGPUCulling = b,
                        "enableSpecularAA" => next.enableSpecularAA = b,
                        "gridEnabled3D" => next.gridEnabled3D = b,
                        "showBoundingBox" => next.showBoundingBox = b,
                        "showPhysicsCollider" => next.showPhysicsCollider = b,
                        "showEntityNames" => next.showEntityNames = b,
                        "showGIProbes" => next.showGIProbes = b,
                        "showNavMesh" => next.showNavMesh = b,
                        _ => {}
                    }
                    eng.borrow().set_render_settings(&next);
                    notify_editor_views(EditorViewKind::SceneRenderer, cx);
                    notify_editor_views(EditorViewKind::Viewport, cx);
                }))
        };

        let eng_ai = self.engine.clone();
        let make_ai_toggle = |id: &'static str,
                              lbl: &'static str,
                              val: bool,
                              mutate: fn(&mut ignite_engine_sys::IgniteAIDebugFlags, bool)| {
            let eng = eng_ai.clone();
            div()
                .h(px(22.0))
                .flex()
                .items_center()
                .justify_between()
                .text_size(font_xs())
                .text_color(c(TEXT_SECONDARY))
                .child(lbl)
                .child(ui_switch(id, val, move |_, cx| {
                    let mut f = eng.borrow().ai_debug_flags();
                    mutate(&mut f, !val);
                    eng.borrow().set_ai_debug_flags(&f);
                    notify_editor_views(EditorViewKind::SceneRenderer, cx);
                    notify_editor_views(EditorViewKind::Viewport, cx);
                }))
        };

        let eng_scgi = self.engine.clone();
        let make_scgi_toggle = |id: &'static str,
                                lbl: &'static str,
                                val: bool,
                                mutate: fn(&mut ignite_engine_sys::IgniteSCGISettings, u8)| {
            let eng = eng_scgi.clone();
            div()
                .h(px(22.0))
                .flex()
                .items_center()
                .justify_between()
                .text_size(font_xs())
                .text_color(c(TEXT_SECONDARY))
                .child(lbl)
                .child(ui_switch(id, val, move |_, cx| {
                    let mut s = eng.borrow().scgi_settings();
                    mutate(&mut s, if val { 0 } else { 1 });
                    eng.borrow().set_scgi_settings(&s);
                    notify_editor_views(EditorViewKind::SceneRenderer, cx);
                    notify_editor_views(EditorViewKind::Viewport, cx);
                }))
        };

        let scgi_badge = if scgi.activeBackendIsRT != 0 {
            ui_badge("HW RayQuery", None)
        } else if scgi.rayQueryCapable != 0 {
            ui_badge("HLBVH (RT Capable)", None)
        } else {
            ui_badge("Compute HLBVH", None)
        };

        let eng_vg = self.engine.clone();
        let make_vgeom_toggle = |id: &'static str,
                                 lbl: &'static str,
                                 val: bool,
                                 mutate: fn(&mut ignite_engine_sys::IgniteVGeomSettings, u8)| {
            let eng = eng_vg.clone();
            div()
                .h(px(22.0))
                .flex()
                .items_center()
                .justify_between()
                .text_size(font_xs())
                .text_color(c(TEXT_SECONDARY))
                .child(lbl)
                .child(ui_switch(id, val, move |_, cx| {
                    let mut s = eng.borrow().vgeom_settings();
                    mutate(&mut s, if val { 0 } else { 1 });
                    eng.borrow().set_vgeom_settings(&s);
                    notify_editor_views(EditorViewKind::SceneRenderer, cx);
                    notify_editor_views(EditorViewKind::Viewport, cx);
                }))
        };

        let vgeom_badge = if vgeom.swRasterCapable != 0 {
            ui_badge("HW + SW", None)
        } else {
            ui_badge("HW Only", None)
        };

        div()
            .flex()
            .flex_col()
            .gap_2()
            // Debug view modes and GI backend selection.
            .child(collapsible_card(
                "sr-card-debug-view",
                "Debug View & GI",
                Icon::Layers,
                STATUS_WARNING,
                false,
                false,
                |_, _| {},
                None,
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(
                        div()
                            .flex()
                            .items_center()
                            .justify_between()
                            .child(
                                div()
                                    .text_size(font_xs())
                                    .text_color(c(TEXT_SECONDARY))
                                    .child("GI Backend"),
                            )
                            .child(div().flex().gap_1().children(
                                ["Off", "Probes", "SCGI"].iter().enumerate().map(|(idx, lbl)| {
                                    let eng = self.engine.clone();
                                    segmented_pill(
                                        ("sr-gi-backend", idx),
                                        *lbl,
                                        None,
                                        gi_backend == idx as i32,
                                    )
                                    .on_click(
                                        move |_, _, cx| {
                                            let mut next = eng.borrow().render_settings();
                                            next.giBackend = idx as i32;
                                            eng.borrow().set_render_settings(&next);
                                            notify_editor_views(EditorViewKind::SceneRenderer, cx);
                                            notify_editor_views(EditorViewKind::Viewport, cx);
                                        },
                                    )
                                }),
                            )),
                    )
                    .child(
                        div()
                            .text_size(font_xs())
                            .text_color(c(TEXT_SECONDARY))
                            .child("Debug View"),
                    )
                    .child(
                        div().flex().flex_wrap().gap_1().children(
                            [
                                ("Lit", 0),
                                ("GI Diff", 9),
                                ("SCGI Patches", 13),
                                ("SCGI Irrad", 14),
                                ("SCGI Cascades", 15),
                                ("SCGI RayHits", 16),
                                ("SCGI Diff", 17),
                                ("VG Clusters", 18),
                                ("VG Tris", 19),
                                ("VG LOD", 20),
                                ("VG Groups", 21),
                                ("VG Path", 22),
                                ("VG Overdraw", 23),
                                ("Normals", 2),
                                ("AO", 11),
                            ]
                            .iter()
                            .enumerate()
                            .map(|(idx, &(lbl, mode_id))| {
                                let eng = self.engine.clone();
                                segmented_pill(
                                    ("sr-dbg-mode", idx),
                                    lbl,
                                    None,
                                    debug_shadow == 0 && render_mode == mode_id,
                                )
                                .on_click(move |_, _, cx| {
                                    let e = eng.borrow();
                                    e.set_debug_shadow_mode(0);
                                    e.set_render_mode(mode_id);
                                    notify_editor_views(EditorViewKind::SceneRenderer, cx);
                                    notify_editor_views(EditorViewKind::Viewport, cx);
                                })
                            }),
                        ),
                    )
                    .child(
                        div()
                            .flex()
                            .items_center()
                            .justify_between()
                            .child(
                                div()
                                    .text_size(font_xs())
                                    .text_color(c(TEXT_SECONDARY))
                                    .child("Shadow Debug"),
                            )
                            .child(div().flex().gap_1().children(
                                ["Off", "Cascades", "Mask"].iter().enumerate().map(|(idx, lbl)| {
                                    let eng = self.engine.clone();
                                    segmented_pill(
                                        ("sr-dbg-shadow", idx),
                                        *lbl,
                                        None,
                                        debug_shadow == idx as i32,
                                    )
                                    .on_click(move |_, _, cx| {
                                        let e = eng.borrow();
                                        if idx != 0 {
                                            e.set_render_mode(0);
                                        }
                                        e.set_debug_shadow_mode(idx as i32);
                                        notify_editor_views(EditorViewKind::SceneRenderer, cx);
                                        notify_editor_views(EditorViewKind::Viewport, cx);
                                    })
                                }),
                            )),
                    )
                    .into_any_element(),
            ))
            // 5D World-Space Patch SCGI controls (bounces, stability, cell size, backend, toggles).
            .child(collapsible_card(
                "sr-card-scgi-controls",
                "SCGI Controls (5D Patch)",
                Icon::Sun,
                STATUS_SUCCESS,
                false,
                false,
                |_, _| {},
                None,
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(
                        div()
                            .flex()
                            .items_center()
                            .justify_between()
                            .child(
                                div()
                                    .text_size(font_xs())
                                    .text_color(c(TEXT_SECONDARY))
                                    .child("Active Tracer"),
                            )
                            .child(scgi_badge),
                    )
                    .child(
                        div()
                            .flex()
                            .items_center()
                            .justify_between()
                            .child(
                                div()
                                    .text_size(font_xs())
                                    .text_color(c(TEXT_SECONDARY))
                                    .child("Ray Tracer"),
                            )
                            .child(div().flex().gap_1().children(
                                [("Auto", 0), ("RT", 1), ("HLBVH", 2)]
                                    .iter()
                                    .enumerate()
                                    .map(|(idx, &(lbl, val))| {
                                        let eng = self.engine.clone();
                                        segmented_pill(
                                            ("sr-scgi-tracer", idx),
                                            lbl,
                                            None,
                                            scgi.traceBackend == val,
                                        )
                                        .on_click(move |_, _, cx| {
                                            let mut s = eng.borrow().scgi_settings();
                                            s.traceBackend = val;
                                            eng.borrow().set_scgi_settings(&s);
                                            notify_editor_views(EditorViewKind::SceneRenderer, cx);
                                        })
                                    }),
                            )),
                    )
                    .child(
                        div()
                            .flex()
                            .items_center()
                            .justify_between()
                            .child(
                                div()
                                    .text_size(font_xs())
                                    .text_color(c(TEXT_SECONDARY))
                                    .child("Bounces"),
                            )
                            .child(div().flex().gap_1().children(
                                [("0", 0), ("1", 1), ("2", 2), ("3", 3), ("4", 4)]
                                    .iter()
                                    .enumerate()
                                    .map(|(idx, &(lbl, b))| {
                                        let eng = self.engine.clone();
                                        segmented_pill(
                                            ("sr-scgi-bounce", idx),
                                            lbl,
                                            None,
                                            scgi.bounceCount == b,
                                        )
                                        .on_click(move |_, _, cx| {
                                            let mut s = eng.borrow().scgi_settings();
                                            s.bounceCount = b;
                                            eng.borrow().set_scgi_settings(&s);
                                            notify_editor_views(EditorViewKind::SceneRenderer, cx);
                                        })
                                    }),
                            )),
                    )
                    .child(
                        div()
                            .flex()
                            .items_center()
                            .justify_between()
                            .child(
                                div()
                                    .text_size(font_xs())
                                    .text_color(c(TEXT_SECONDARY))
                                    .child("Intensity"),
                            )
                            .child(div().flex().gap_1().children(
                                [("0.5", 0.5_f32), ("1.0", 1.0), ("1.5", 1.5), ("2.0", 2.0)]
                                    .iter()
                                    .enumerate()
                                    .map(|(idx, &(lbl, v))| {
                                        let eng = self.engine.clone();
                                        segmented_pill(
                                            ("sr-scgi-int", idx),
                                            lbl,
                                            None,
                                            (scgi.intensity - v).abs() < 0.15,
                                        )
                                        .on_click(move |_, _, cx| {
                                            let mut s = eng.borrow().scgi_settings();
                                            s.intensity = v;
                                            eng.borrow().set_scgi_settings(&s);
                                            notify_editor_views(EditorViewKind::SceneRenderer, cx);
                                        })
                                    }),
                            )),
                    )
                    .child(
                        div()
                            .flex()
                            .items_center()
                            .justify_between()
                            .child(
                                div()
                                    .text_size(font_xs())
                                    .text_color(c(TEXT_SECONDARY))
                                    .child("Stability"),
                            )
                            .child(div().flex().gap_1().children(
                                [("0.85", 0.85_f32), ("0.92", 0.92), ("0.96", 0.96)]
                                    .iter()
                                    .enumerate()
                                    .map(|(idx, &(lbl, v))| {
                                        let eng = self.engine.clone();
                                        segmented_pill(
                                            ("sr-scgi-stab", idx),
                                            lbl,
                                            None,
                                            (scgi.temporalStability - v).abs() < 0.025,
                                        )
                                        .on_click(move |_, _, cx| {
                                            let mut s = eng.borrow().scgi_settings();
                                            s.temporalStability = v;
                                            eng.borrow().set_scgi_settings(&s);
                                            notify_editor_views(EditorViewKind::SceneRenderer, cx);
                                        })
                                    }),
                            )),
                    )
                    .child(
                        div()
                            .flex()
                            .items_center()
                            .justify_between()
                            .child(
                                div()
                                    .text_size(font_xs())
                                    .text_color(c(TEXT_SECONDARY))
                                    .child("Rays / Patch"),
                            )
                            .child(div().flex().gap_1().children(
                                [("2", 2_u32), ("4", 4), ("8", 8), ("16", 16)]
                                    .iter()
                                    .enumerate()
                                    .map(|(idx, &(lbl, r))| {
                                        let eng = self.engine.clone();
                                        segmented_pill(
                                            ("sr-scgi-rays", idx),
                                            lbl,
                                            None,
                                            scgi.raysPerPatch == r,
                                        )
                                        .on_click(move |_, _, cx| {
                                            let mut s = eng.borrow().scgi_settings();
                                            s.raysPerPatch = r;
                                            eng.borrow().set_scgi_settings(&s);
                                            notify_editor_views(EditorViewKind::SceneRenderer, cx);
                                        })
                                    }),
                            )),
                    )
                    .child(
                        div()
                            .flex()
                            .items_center()
                            .justify_between()
                            .child(
                                div()
                                    .text_size(font_xs())
                                    .text_color(c(TEXT_SECONDARY))
                                    .child("Base Cell Size"),
                            )
                            .child(div().flex().gap_1().children(
                                [("0.15m", 0.15_f32), ("0.25m", 0.25), ("0.50m", 0.50)]
                                    .iter()
                                    .enumerate()
                                    .map(|(idx, &(lbl, v))| {
                                        let eng = self.engine.clone();
                                        segmented_pill(
                                            ("sr-scgi-cell", idx),
                                            lbl,
                                            None,
                                            (scgi.baseCellSize - v).abs() < 0.04,
                                        )
                                        .on_click(move |_, _, cx| {
                                            let mut s = eng.borrow().scgi_settings();
                                            s.baseCellSize = v;
                                            eng.borrow().set_scgi_settings(&s);
                                            notify_editor_views(EditorViewKind::SceneRenderer, cx);
                                        })
                                    }),
                            )),
                    )
                    .child(make_scgi_toggle(
                        "sr-scgi-ris",
                        "Local Light RIS",
                        scgi.enableRIS != 0,
                        |s, b| s.enableRIS = b,
                    ))
                    .child(make_scgi_toggle(
                        "sr-scgi-mis",
                        "Emissive Triangle MIS",
                        scgi.enableEmissiveMIS != 0,
                        |s, b| s.enableEmissiveMIS = b,
                    ))
                    .child(make_scgi_toggle(
                        "sr-scgi-balloc",
                        "Bounce Patch Alloc",
                        scgi.bouncePatchAlloc != 0,
                        |s, b| s.bouncePatchAlloc = b,
                    ))
                    .child(make_scgi_toggle(
                        "sr-scgi-sfilt",
                        "3x3x3 Spatial Filter",
                        scgi.spatialFilter != 0,
                        |s, b| s.spatialFilter = b,
                    ))
                    .child(make_scgi_toggle(
                        "sr-scgi-warp",
                        "IGN Patch Warping",
                        scgi.patchWarping != 0,
                        |s, b| s.patchWarping = b,
                    ))
                    .child(make_scgi_toggle(
                        "sr-scgi-halfres",
                        "Half-Res Resolve",
                        scgi.resolveHalfRes != 0,
                        |s, b| s.resolveHalfRes = b,
                    ))
                    .into_any_element(),
            ))
            // Virtualized Geometry (Cluster DAG + Dual HW/SW Visibility Buffer) controls.
            .child(collapsible_card(
                "sr-card-vgeom",
                "Virtualized Geometry",
                Icon::Layers,
                TEXT_SECONDARY,
                false,
                false,
                |_, _| {},
                None,
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(
                        div()
                            .flex()
                            .items_center()
                            .justify_between()
                            .child(
                                div()
                                    .text_size(font_xs())
                                    .text_color(c(TEXT_SECONDARY))
                                    .child("Raster Capability"),
                            )
                            .child(vgeom_badge),
                    )
                    .child(make_vgeom_toggle(
                        "sr-vgeom-enable",
                        "Enable Virtualized Geometry",
                        vgeom.enabled != 0,
                        |s, b| s.enabled = b,
                    ))
                    .child(make_vgeom_toggle(
                        "sr-vgeom-sw",
                        "SW Micro-Poly Raster",
                        vgeom.enableSWRaster != 0,
                        |s, b| s.enableSWRaster = b,
                    ))
                    .child(make_vgeom_toggle(
                        "sr-vgeom-cone",
                        "Normal Cone Cull",
                        vgeom.enableConeCull != 0,
                        |s, b| s.enableConeCull = b,
                    ))
                    .child(make_vgeom_toggle(
                        "sr-vgeom-hiz",
                        "Hi-Z Occlusion Cull",
                        vgeom.enableHiZ != 0,
                        |s, b| s.enableHiZ = b,
                    ))
                    .child(make_vgeom_toggle(
                        "sr-vgeom-twopass",
                        "Two-Pass Hi-Z",
                        vgeom.twoPassHiZ != 0,
                        |s, b| s.twoPassHiZ = b,
                    ))
                    .child(
                        div()
                            .flex()
                            .items_center()
                            .justify_between()
                            .child(
                                div()
                                    .text_size(font_xs())
                                    .text_color(c(TEXT_SECONDARY))
                                    .child("Error Threshold"),
                            )
                            .child(div().flex().gap_1().children(
                                [("0.5px", 0.5f32), ("1.0px", 1.0), ("2.0px", 2.0), ("4.0px", 4.0)]
                                    .iter()
                                    .enumerate()
                                    .map(|(idx, &(lbl, val))| {
                                        let eng = self.engine.clone();
                                        segmented_pill(
                                            ("sr-vgeom-err", idx),
                                            lbl,
                                            None,
                                            (vgeom.errorThresholdPx - val).abs() < 0.15,
                                        )
                                        .on_click(move |_, _, cx| {
                                            let mut s = eng.borrow().vgeom_settings();
                                            s.errorThresholdPx = val;
                                            eng.borrow().set_vgeom_settings(&s);
                                            notify_editor_views(EditorViewKind::SceneRenderer, cx);
                                        })
                                    }),
                            )),
                    )
                    .child(
                        div()
                            .flex()
                            .items_center()
                            .justify_between()
                            .child(
                                div()
                                    .text_size(font_xs())
                                    .text_color(c(TEXT_SECONDARY))
                                    .child("SW Max Rect"),
                            )
                            .child(div().flex().gap_1().children(
                                [
                                    ("Off", 0.0f32),
                                    ("16", 16.0),
                                    ("32", 32.0),
                                    ("48", 48.0),
                                    ("64", 64.0),
                                ]
                                .iter()
                                .enumerate()
                                .map(|(idx, &(lbl, val))| {
                                    let eng = self.engine.clone();
                                    segmented_pill(
                                        ("sr-vgeom-swmax", idx),
                                        lbl,
                                        None,
                                        (vgeom.swMaxRectPx - val).abs() < 1.0,
                                    )
                                    .on_click(move |_, _, cx| {
                                        let mut s = eng.borrow().vgeom_settings();
                                        s.swMaxRectPx = val;
                                        eng.borrow().set_vgeom_settings(&s);
                                        notify_editor_views(EditorViewKind::SceneRenderer, cx);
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
                            .text_color(c(TEXT_MUTED))
                            .child(format!(
                                "Pool: {} clusters / {} verts",
                                vgeom.poolClusters, vgeom.poolVertices
                            ))
                            .child(format!("Frame: {} cand", vgeom.candidateClusters)),
                    )
                    .into_any_element(),
            ))
            // Scene rendering features and quality switches.
            .child(collapsible_card(
                "sr-card-render-properties",
                "Render Properties",
                Icon::SlidersHorizontal,
                STATUS_INFO,
                false,
                false,
                |_, _| {},
                None,
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(
                        div()
                            .flex()
                            .items_center()
                            .justify_between()
                            .child(
                                div()
                                    .text_size(font_xs())
                                    .text_color(c(TEXT_SECONDARY))
                                    .child("Fill Mode"),
                            )
                            .child(div().flex().gap_1().children(
                                ["Solid", "Wireframe"].iter().enumerate().map(|(idx, lbl)| {
                                    let eng = self.engine.clone();
                                    segmented_pill(
                                        ("sr-fill", idx),
                                        *lbl,
                                        None,
                                        fill_mode == idx as i32,
                                    )
                                    .on_click(
                                        move |_, _, cx| {
                                            let mut next = rs;
                                            next.fillMode = idx as i32;
                                            eng.borrow().set_render_settings(&next);
                                            notify_editor_views(EditorViewKind::SceneRenderer, cx);
                                        },
                                    )
                                }),
                            )),
                    )
                    .child(make_toggle(
                        "sr-bloom",
                        "Allow HDR Bloom (Quality Cap)",
                        "enableBloom",
                        enable_bloom,
                    ))
                    .child(
                        div()
                            .text_size(font_xs())
                            .text_color(c(TEXT_MUTED))
                            .child("Artistic Bloom, Vignette, DOF, and Tone Mapping are configured per-scene on the Primary Camera."),
                    )
                    .child(make_toggle(
                        "sr-prepass",
                        "Depth/Normal Prepass",
                        "enableDepthPrepass",
                        enable_depth,
                    ))
                    .child(make_toggle(
                        "sr-gpucull",
                        "GPU Hi-Z Culling",
                        "enableGPUCulling",
                        enable_gpu_cull,
                    ))
                    .child(make_toggle(
                        "sr-specaa",
                        "Specular Anti-Aliasing",
                        "enableSpecularAA",
                        enable_spec_aa,
                    ))
                    .into_any_element(),
            ))
            // Debug overlays drawn over the scene viewport.
            .child(collapsible_card(
                "sr-card-debug",
                "Viewport Overlays",
                Icon::Eye,
                STATUS_SUCCESS,
                false,
                false,
                |_, _| {},
                None,
                div()
                    .flex()
                    .flex_col()
                    .gap_1()
                    .child(make_toggle(
                        "sr-grid3d",
                        "3D World Grid",
                        "gridEnabled3D",
                        show_grid,
                    ))
                    .child(make_toggle(
                        "sr-bbox",
                        "Entity Bounding Boxes",
                        "showBoundingBox",
                        show_bbox,
                    ))
                    .child(make_toggle(
                        "sr-coll",
                        "Physics Colliders",
                        "showPhysicsCollider",
                        show_coll,
                    ))
                    .child(make_toggle(
                        "sr-names",
                        "Entity Labels",
                        "showEntityNames",
                        show_names,
                    ))
                    .child(make_toggle(
                        "sr-giprobes",
                        "Show GI Probes",
                        "showGIProbes",
                        show_gi,
                    ))
                    .child(make_toggle(
                        "sr-navmesh",
                        "Show NavMesh",
                        "showNavMesh",
                        show_nav,
                    ))
                    .child(make_ai_toggle(
                        "sr-ai-crowd",
                        "Crowd Velocity Vectors",
                        ai_flags.showCrowdVelocities != 0,
                        |f, v| f.showCrowdVelocities = u8::from(v),
                    ))
                    .child(make_ai_toggle(
                        "sr-ai-bt",
                        "Active BT Node Labels",
                        ai_flags.showBTLabels != 0,
                        |f, v| f.showBTLabels = u8::from(v),
                    ))
                    .child(make_ai_toggle(
                        "sr-ai-perc",
                        "Perception Cones",
                        ai_flags.showPerceptionCones != 0,
                        |f, v| f.showPerceptionCones = u8::from(v),
                    ))
                    .child(make_ai_toggle(
                        "sr-ai-ik",
                        "IK Targets",
                        ai_flags.showIKTargets != 0,
                        |f, v| f.showIKTargets = u8::from(v),
                    ))
                    .child(make_ai_toggle(
                        "sr-ai-rag",
                        "Ragdoll Colliders",
                        ai_flags.showRagdollColliders != 0,
                        |f, v| f.showRagdollColliders = u8::from(v),
                    ))
                    .child(make_ai_toggle(
                        "sr-ai-skel",
                        "Show Skeletons",
                        ai_flags.showSkeletons != 0,
                        |f, v| f.showSkeletons = u8::from(v),
                    ))
                    .into_any_element(),
            ))
            .into_any_element()
    }

    // Renderer performance statistics and CPU/GPU timings (flat C struct, zero JSON).
    fn render_stats_tab(&self) -> AnyElement {
        let stats = self.engine.borrow().renderer_stats();
        let total_cpu_ms = stats.totalCpuMs;
        let total_ms = stats.totalGpuMs;
        let draws = stats.drawCalls as u64;
        let sh_draws = stats.shadowDrawCalls as u64;
        let vis_static = stats.visibleStaticMeshes as u64;
        let total_static = stats.totalStaticMeshes as u64;
        let skel_m = stats.skeletalMeshes as u64;
        let vgeom_candidates = stats.vgeomCandidateClusters as u64;
        let indices = stats.indicesSubmitted;
        let vb = stats.gpuVertexBufferBytes;
        let ib = stats.gpuIndexBufferBytes;
        let cb = stats.gpuConstantBufferBytes;
        let total_mem_mb = (vb + ib + cb) as f64 / (1024.0 * 1024.0);
        let vgeom_mem_mb = stats.vgeomPoolBytes as f64 / (1024.0 * 1024.0);

        let count = (stats.timingCount as usize).min(stats.timings.len());
        let mut timings: Vec<(String, f64)> = stats.timings[..count]
            .iter()
            .map(|t| (fixed_c_buf_to_string(&t.name), t.ms))
            .collect();
        timings.sort_by(|a, b| b.1.partial_cmp(&a.1).unwrap_or(std::cmp::Ordering::Equal));

        let cpu_count = (stats.cpuTimingCount as usize).min(stats.cpuTimings.len());
        let mut cpu_timings: Vec<(String, f64)> = stats.cpuTimings[..cpu_count]
            .iter()
            .map(|t| (fixed_c_buf_to_string(&t.name), t.ms))
            .collect();
        cpu_timings.sort_by(|a, b| b.1.partial_cmp(&a.1).unwrap_or(std::cmp::Ordering::Equal));

        let kv = |k: &'static str, val: String| {
            div()
                .h(px(20.0))
                .flex()
                .items_center()
                .justify_between()
                .text_size(font_xs())
                .child(div().text_color(c(TEXT_SECONDARY)).child(k))
                .child(div().text_color(c(TEXT)).child(val))
                .into_any_element()
        };

        div()
            .flex()
            .flex_col()
            .gap_2()
            // Frame statistics and renderer buffer information.
            .child(collapsible_card(
                "sr-stats-frame",
                "Frame Counters & Buffers",
                Icon::Activity,
                STATUS_INFO,
                false,
                false,
                |_, _| {},
                None,
                div()
                    .flex()
                    .flex_col()
                    .gap_1()
                    .child(kv("Total Frame CPU", format!("{total_cpu_ms:.3} ms")))
                    .child(kv("Total Timed GPU", format!("{total_ms:.3} ms")))
                    .child(kv("Draw Calls (3D)", format!("{draws} (CSM: {sh_draws})")))
                    .child(kv(
                        "Static Meshes (Vis / Total)",
                        format!("{vis_static} / {total_static}"),
                    ))
                    .child(kv("Skeletal Meshes", format!("{skel_m}")))
                    .child(kv("VGeom Candidates", format!("{vgeom_candidates}")))
                    .child(kv("Indices Submitted", format!("{indices}")))
                    .child(kv("GPU Buffers Total", format!("{total_mem_mb:.2} MB")))
                    .child(kv("VGeom Pool VRAM", format!("{vgeom_mem_mb:.2} MB")))
                    .into_any_element(),
            ))
            // CPU duration breakdown by stage.
            .child(collapsible_card(
                "sr-stats-cpu-passes",
                "CPU Timings",
                Icon::Activity,
                STATUS_SUCCESS,
                false,
                false,
                |_, _| {},
                None,
                div()
                    .flex()
                    .flex_col()
                    .gap_1()
                    .when(cpu_timings.is_empty(), |this| {
                        this.child(
                            div()
                                .text_size(font_xs())
                                .text_color(c(TEXT_MUTED))
                                .child("No CPU timings available yet."),
                        )
                    })
                    .children(cpu_timings.into_iter().map(|(name, ms)| {
                        div()
                            .h(px(20.0))
                            .flex()
                            .items_center()
                            .justify_between()
                            .text_size(font_xs())
                            .child(div().text_color(c(TEXT_SECONDARY)).child(name))
                            .child(div().text_color(c(TEXT)).child(format!("{ms:.3} ms")))
                    }))
                    .into_any_element(),
            ))
            // GPU duration breakdown by render pass.
            .child(collapsible_card(
                "sr-stats-passes",
                "GPU Pass Timings",
                Icon::Zap,
                STATUS_WARNING,
                false,
                false,
                |_, _| {},
                None,
                div()
                    .flex()
                    .flex_col()
                    .gap_1()
                    .when(timings.is_empty(), |this| {
                        this.child(
                            div()
                                .text_size(font_xs())
                                .text_color(c(TEXT_MUTED))
                                .child("No GPU timestamps available yet."),
                        )
                    })
                    .children(timings.into_iter().map(|(name, ms)| {
                        div()
                            .h(px(20.0))
                            .flex()
                            .items_center()
                            .justify_between()
                            .text_size(font_xs())
                            .child(div().text_color(c(TEXT_SECONDARY)).child(name))
                            .child(div().text_color(c(TEXT)).child(format!("{ms:.3} ms")))
                    }))
                    .into_any_element(),
            ))
            .into_any_element()
    }

    // Shader information and reload controls.
    fn render_shaders_tab(&self, cx: &mut Context<Self>) -> AnyElement {
        let shaders = self.engine.borrow().shader_list_json();
        div()
            .flex()
            .flex_col()
            .gap_2()
            .child(
                div()
                    .flex()
                    .items_center()
                    .justify_between()
                    .child(ui_badge(
                        format!("{} Cached Shaders", shaders.len()),
                        None,
                    ))
                    .child(
                        ui_button(
                            "sr-recomp-all",
                            "Recompile All",
                            ButtonVariant::Secondary,
                            ButtonSize::Xs,
                            Some(Icon::RefreshCw),
                        )
                        .on_click(cx.listener(|this, _, _, cx| {
                            this.engine.borrow().recompile_all_shaders();
                            cx.notify();
                        })),
                    ),
            )
            .children(shaders.into_iter().enumerate().map(|(i, s)| {
                let name = s
                    .get("name")
                    .and_then(|v| v.as_str())
                    .unwrap_or("Shader")
                    .to_string();
                let valid = s.get("valid").and_then(|v| v.as_bool()).unwrap_or(false);
                let name_recomp = name.clone();
                div()
                    .id(ElementId::Name(format!("sr-shd-row-{i}").into()))
                    .h(px(26.0))
                    .px_2()
                    .rounded(px(RADIUS_SM))
                    .bg(c(SURFACE))
                    .border_1()
                    .border_color(c(BORDER_SUBTLE))
                    .flex()
                    .items_center()
                    .justify_between()
                    .gap_2()
                    .child(
                        div()
                            .flex()
                            .items_center()
                            .gap_1p5()
                            .overflow_hidden()
                            .child(div().w(px(6.0)).h(px(6.0)).rounded(px(3.0)).bg(c(if valid {
                                STATUS_SUCCESS
                            } else {
                                STATUS_WARNING
                            })))
                            .child(
                                div()
                                    .text_size(font_xs())
                                    .text_color(c(TEXT))
                                    .truncate()
                                    .child(name),
                            ),
                    )
                    .child(
                        ui_button(
                            ElementId::Name(format!("sr-recomp-{i}").into()),
                            "Recompile",
                            ButtonVariant::Ghost,
                            ButtonSize::Xs,
                            Some(Icon::RefreshCw),
                        )
                        .on_click(cx.listener(move |this, _, _, cx| {
                            this.engine.borrow().recompile_shader(&name_recomp);
                            cx.notify();
                        })),
                    )
            }))
            .into_any_element()
    }
}

impl Drop for SceneRendererPanel {
    fn drop(&mut self) {
        if let Some(id) = self.entity_id {
            unregister_editor_view(EditorViewKind::SceneRenderer, id);
        }
    }
}

impl gpui::Render for SceneRendererPanel {
    fn render(&mut self, window: &mut Window, cx: &mut Context<Self>) -> impl IntoElement {
        self.render_panel(window, cx)
    }
}
