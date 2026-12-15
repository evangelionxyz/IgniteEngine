#![allow(dead_code)]

//! Scene renderer diagnostics, rendering options, and GI controls.

use std::cell::RefCell;
use std::rc::Rc;

use gpui::{
    AnyElement, Context, ElementId, EntityId, IntoElement, ParentElement, ScrollHandle, Styled,
    Window, div, prelude::*, px,
};

use crate::engine::EngineBridge;
use crate::ui::controls::{
    ButtonSize, ButtonVariant, collapsible_card, segmented_pill, ui_badge, ui_button, ui_switch,
};
use crate::ui::icons::Icon;
use crate::ui::overlay::{
    EditorViewKind, notify_editor_views, register_editor_view, unregister_editor_view,
};
use crate::ui::scrollbar::{AxisMode, scroll_area};
use crate::ui::theme::{
    ACCENT_WIDGET, BORDER_SUBTLE, FONT_UI, HEADER_BG, PANEL_BG, RADIUS_SM, STATUS_INFO,
    STATUS_SUCCESS, STATUS_WARNING, SURFACE, TEXT, TEXT_MUTED, TEXT_SECONDARY, c, font_xs,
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
                                .on_click(cx.listener(
                                    |this, _, _, cx| {
                                        this.tab = RendererTab::Settings;
                                        cx.notify();
                                    },
                                )),
                            )
                            .child(
                                segmented_pill(
                                    "sr-tab-stats",
                                    "Statistics",
                                    None,
                                    self.tab == RendererTab::Statistics,
                                )
                                .on_click(cx.listener(
                                    |this, _, _, cx| {
                                        this.tab = RendererTab::Statistics;
                                        cx.notify();
                                    },
                                )),
                            )
                            .child(
                                segmented_pill(
                                    "sr-tab-shaders",
                                    "Shaders",
                                    None,
                                    self.tab == RendererTab::Shaders,
                                )
                                .on_click(cx.listener(
                                    |this, _, _, cx| {
                                        this.tab = RendererTab::Shaders;
                                        cx.notify();
                                    },
                                )),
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

    fn render_settings_tab(&self, _cx: &mut Context<Self>) -> AnyElement {
        let rs = self.engine.borrow().render_settings_json();
        let overall = rs
            .get("scalability")
            .and_then(|s| s.get("overall"))
            .and_then(|v| v.as_i64())
            .unwrap_or(2) as i32;
        let sample_method = rs.get("sampleMethod").and_then(|v| v.as_i64()).unwrap_or(2) as i32;
        let ao_override = rs
            .get("aoModeOverride")
            .and_then(|v| v.as_i64())
            .unwrap_or(-1) as i32;
        let shadow_q = rs
            .get("shadowQuality")
            .and_then(|v| v.as_i64())
            .unwrap_or(2) as i32;
        let fill_mode = rs.get("fillMode").and_then(|v| v.as_i64()).unwrap_or(0) as i32;
        let render_scale = rs
            .get("renderScale")
            .and_then(|v| v.as_f64())
            .unwrap_or(1.0) as f32;

        let enable_ssr = rs
            .get("enableSSR")
            .and_then(|v| v.as_bool())
            .unwrap_or(true);
        let enable_bloom = rs
            .get("enableBloom")
            .and_then(|v| v.as_bool())
            .unwrap_or(true);
        let enable_depth = rs
            .get("enableDepthPrepass")
            .and_then(|v| v.as_bool())
            .unwrap_or(true);
        let enable_gpu_cull = rs
            .get("enableGPUCulling")
            .and_then(|v| v.as_bool())
            .unwrap_or(true);
        let enable_spec_aa = rs
            .get("enableSpecularAA")
            .and_then(|v| v.as_bool())
            .unwrap_or(true);
        let show_grid = rs
            .get("gridEnabled3D")
            .and_then(|v| v.as_bool())
            .unwrap_or(true);
        let show_bbox = rs
            .get("showBoundingBox")
            .and_then(|v| v.as_bool())
            .unwrap_or(false);
        let show_coll = rs
            .get("showPhysicsCollider")
            .and_then(|v| v.as_bool())
            .unwrap_or(false);
        let show_names = rs
            .get("showEntityNames")
            .and_then(|v| v.as_bool())
            .unwrap_or(false);
        let show_gi = rs
            .get("showGIProbes")
            .and_then(|v| v.as_bool())
            .unwrap_or(false);
        let show_nav = rs
            .get("showNavMesh")
            .and_then(|v| v.as_bool())
            .unwrap_or(false);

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
                    eng.borrow()
                        .set_render_settings_json(&serde_json::json!({ key: !val }));
                    notify_editor_views(EditorViewKind::SceneRenderer, cx);
                }))
        };

        div()
            .flex()
            .flex_col()
            .gap_2()
            .child(collapsible_card(
                "sr-card-scalability",
                "Graphics Scalability",
                Icon::Sparkles,
                ACCENT_WIDGET,
                false,
                false,
                |_, _| {},
                None,
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(
                        div().flex().items_center().gap_1().children(
                            ["Low", "Medium", "High", "Ultra"].iter().enumerate().map(
                                |(idx, lbl)| {
                                    let eng = self.engine.clone();
                                    segmented_pill(
                                        ("sr-scal", idx),
                                        *lbl,
                                        None,
                                        overall == idx as i32,
                                    )
                                    .on_click(
                                        move |_, _, cx| {
                                            eng.borrow().apply_scalability_preset(idx as i32);
                                            notify_editor_views(EditorViewKind::SceneRenderer, cx);
                                        },
                                    )
                                },
                            ),
                        ),
                    )
                    .child(
                        div()
                            .h(px(24.0))
                            .flex()
                            .items_center()
                            .justify_between()
                            .child(
                                div()
                                    .text_size(font_xs())
                                    .text_color(c(TEXT_SECONDARY))
                                    .child("Render Scale"),
                            )
                            .child(crate::ui::drag_number::ui_drag_number_with_steppers(
                                "sr-render-scale",
                                (render_scale * 100.0).round(),
                                10.0,
                                25.0,
                                100.0,
                                "%",
                                Some(52.0),
                                true,
                                {
                                    let eng = self.engine.clone();
                                    move |pct, cx| {
                                        let next = (pct / 100.0).clamp(0.25, 1.0);
                                        eng.borrow().set_render_settings_json(
                                            &serde_json::json!({ "renderScale": next }),
                                        );
                                        notify_editor_views(EditorViewKind::SceneRenderer, cx);
                                    }
                                },
                            )),
                    )
                    .into_any_element(),
            ))
            .child(collapsible_card(
                "sr-card-aa-ao",
                "Anti-Aliasing & Post Effects",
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
                                    .child("AA Method"),
                            )
                            .child(div().flex().gap_1().children(
                                ["None", "MSAA", "FXAA", "TAA"].iter().enumerate().map(
                                    |(idx, lbl)| {
                                        let eng = self.engine.clone();
                                        segmented_pill(
                                            ("sr-aa", idx),
                                            *lbl,
                                            None,
                                            sample_method == idx as i32,
                                        )
                                        .on_click(
                                            move |_, _, cx| {
                                                eng.borrow().set_render_settings_json(
                                                    &serde_json::json!({ "sampleMethod": idx }),
                                                );
                                                notify_editor_views(
                                                    EditorViewKind::SceneRenderer,
                                                    cx,
                                                );
                                            },
                                        )
                                    },
                                ),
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
                                    .child("AO Override"),
                            )
                            .child(
                                div().flex().gap_1().children(
                                    [("Auto", -1), ("Off", 0), ("SSAO", 1), ("GTAO", 2)]
                                        .iter()
                                        .enumerate()
                                        .map(|(idx, (lbl, mode))| {
                                            let eng = self.engine.clone();
                                            let m = *mode;
                                            segmented_pill(
                                                ("sr-ao", idx),
                                                *lbl,
                                                None,
                                                ao_override == m,
                                            )
                                            .on_click(
                                                move |_, _, cx| {
                                                    eng.borrow().set_render_settings_json(
                                                        &serde_json::json!({ "aoModeOverride": m }),
                                                    );
                                                    notify_editor_views(
                                                        EditorViewKind::SceneRenderer,
                                                        cx,
                                                    );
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
                            .child(
                                div()
                                    .text_size(font_xs())
                                    .text_color(c(TEXT_SECONDARY))
                                    .child("Shadow Quality"),
                            )
                            .child(div().flex().gap_1().children(
                                ["Low", "Med", "High", "Ultra"].iter().enumerate().map(
                                    |(idx, lbl)| {
                                        let eng = self.engine.clone();
                                        segmented_pill(
                                            ("sr-shd", idx),
                                            *lbl,
                                            None,
                                            shadow_q == idx as i32,
                                        )
                                        .on_click(
                                            move |_, _, cx| {
                                                eng.borrow().set_render_settings_json(
                                                    &serde_json::json!({ "shadowQuality": idx }),
                                                );
                                                notify_editor_views(
                                                    EditorViewKind::SceneRenderer,
                                                    cx,
                                                );
                                            },
                                        )
                                    },
                                ),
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
                                            eng.borrow().set_render_settings_json(
                                                &serde_json::json!({ "fillMode": idx }),
                                            );
                                            notify_editor_views(EditorViewKind::SceneRenderer, cx);
                                        },
                                    )
                                }),
                            )),
                    )
                    .child(make_toggle(
                        "sr-ssr",
                        "Screen-Space Reflections (SSR)",
                        "enableSSR",
                        enable_ssr,
                    ))
                    .child(make_toggle(
                        "sr-bloom",
                        "HDR Bloom",
                        "enableBloom",
                        enable_bloom,
                    ))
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
                    .into_any_element(),
            ))
            .into_any_element()
    }

    fn render_stats_tab(&self) -> AnyElement {
        let stats = self.engine.borrow().renderer_stats_json();
        let total_ms = stats
            .get("totalGpuMs")
            .and_then(|v| v.as_f64())
            .unwrap_or(0.0);
        let draws = stats.get("drawCalls").and_then(|v| v.as_u64()).unwrap_or(0);
        let sh_draws = stats
            .get("shadowDrawCalls")
            .and_then(|v| v.as_u64())
            .unwrap_or(0);
        let static_m = stats
            .get("staticMeshes")
            .and_then(|v| v.as_u64())
            .unwrap_or(0);
        let skel_m = stats
            .get("skeletalMeshes")
            .and_then(|v| v.as_u64())
            .unwrap_or(0);
        let indices = stats
            .get("indicesSubmitted")
            .and_then(|v| v.as_u64())
            .unwrap_or(0);
        let vb = stats
            .get("gpuVertexBufferBytes")
            .and_then(|v| v.as_u64())
            .unwrap_or(0);
        let ib = stats
            .get("gpuIndexBufferBytes")
            .and_then(|v| v.as_u64())
            .unwrap_or(0);
        let cb = stats
            .get("gpuConstantBufferBytes")
            .and_then(|v| v.as_u64())
            .unwrap_or(0);
        let total_mem_mb = (vb + ib + cb) as f64 / (1024.0 * 1024.0);

        let mut timings: Vec<(String, f64)> = stats
            .get("gpuTimings")
            .and_then(|v| v.as_array())
            .map(|arr| {
                arr.iter()
                    .filter_map(|e| {
                        Some((e.get("name")?.as_str()?.to_string(), e.get("ms")?.as_f64()?))
                    })
                    .collect()
            })
            .unwrap_or_default();
        timings.sort_by(|a, b| b.1.partial_cmp(&a.1).unwrap_or(std::cmp::Ordering::Equal));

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
                    .child(kv("Total Timed GPU", format!("{total_ms:.3} ms")))
                    .child(kv("Draw Calls (3D)", format!("{draws} (CSM: {sh_draws})")))
                    .child(kv(
                        "Meshes (Static / Skel)",
                        format!("{static_m} / {skel_m}"),
                    ))
                    .child(kv("Indices Submitted", format!("{indices}")))
                    .child(kv("GPU Buffers Total", format!("{total_mem_mb:.2} MB")))
                    .into_any_element(),
            ))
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
                        Some(STATUS_INFO),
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
