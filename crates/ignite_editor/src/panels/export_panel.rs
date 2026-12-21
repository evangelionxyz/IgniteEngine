//! Dedicated Game Export / Packaging stage panel (`PanelId::Export`).
//!
//! Displays target platform, build profile, output directory, startup scene,
//! cook checklist, project readiness badges, and an export log.

use std::cell::RefCell;
use std::rc::Rc;

use gpui::{
    App, Context, Entity, IntoElement, ParentElement, Render, Styled, Window, div, prelude::*, px,
};

use crate::engine::EngineBridge;
use crate::ui::controls::{
    ButtonSize, ButtonVariant, segmented_pill, ui_badge, ui_button, ui_switch,
};
use crate::ui::icons::{Icon, lucide_icon};
use crate::ui::text_input::TextInput;
use crate::ui::theme::{
    BORDER, BORDER_SUBTLE, FONT_UI, HEADER_BG, PANEL_BG, RADIUS_MD, RADIUS_SM, STATUS_ERROR,
    STATUS_INFO, STATUS_SUCCESS, STATUS_WARNING, SURFACE, TEXT, TEXT_MUTED, TEXT_SECONDARY, c,
    font_md, font_sm, font_xs,
};

/// Build configuration profile for packaged game output.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum ExportBuildProfile {
    Debug,
    Release,
}

/// Interactive panel for configuring and triggering standalone game exports.
pub struct ExportPanel {
    engine: Rc<RefCell<EngineBridge>>,
    pub profile: ExportBuildProfile,
    pub pack_assets: bool,
    pub include_debug_symbols: bool,
    pub copy_runtime_dlls: bool,
    pub is_exporting: bool,
    output_dir_input: Option<Entity<TextInput>>,
    pub export_log: Vec<String>,
}

impl ExportPanel {
    /// Creates an Export panel connected to the shared engine bridge.
    pub fn new(engine: Rc<RefCell<EngineBridge>>) -> Self {
        Self {
            engine,
            profile: ExportBuildProfile::Release,
            pack_assets: true,
            include_debug_symbols: false,
            copy_runtime_dlls: true,
            is_exporting: false,
            output_dir_input: None,
            export_log: vec!["Ready to export standalone Windows x64 build.".to_string()],
        }
    }

    fn ensure_output_input(&mut self, cx: &mut Context<Self>) -> Entity<TextInput> {
        if let Some(ent) = &self.output_dir_input {
            return ent.clone();
        }
        let default_out = self
            .engine
            .borrow()
            .project_directory()
            .map(|d| format!("{d}/Build/Windows"))
            .unwrap_or_else(|| "./Build/Windows".to_string());
        let ent = cx.new(|cx| {
            TextInput::new("Output directory", cx)
                .with_value(default_out)
                .with_compact(true)
        });
        self.output_dir_input = Some(ent.clone());
        ent
    }

    /// Validates export readiness and runs export verification asynchronously.
    pub fn run_export(&mut self, cx: &mut Context<Self>) {
        if self.is_exporting {
            return;
        }
        let (proj_open, name, asset_count, saved) = {
            let eng = self.engine.borrow();
            if !eng.project_is_open() {
                self.export_log
                    .push("[Error] Cannot export: no project is currently open.".to_string());
                cx.notify();
                return;
            }
            let name = eng.project_name().unwrap_or_else(|| "Game".to_string());
            let asset_count = eng.asset_registry_entries().len();
            let saved = eng.project_save();
            (true, name, asset_count, saved)
        };
        if !proj_open {
            return;
        }
        let out_dir = self
            .output_dir_input
            .as_ref()
            .map(|e| e.read(cx).value.clone())
            .unwrap_or_else(|| "./Build/Windows".to_string());
        let profile_lbl = match self.profile {
            ExportBuildProfile::Debug => "Debug",
            ExportBuildProfile::Release => "Release",
        };
        let pack_assets = self.pack_assets;
        let include_debug_symbols = self.include_debug_symbols;
        let copy_runtime_dlls = self.copy_runtime_dlls;
        self.is_exporting = true;
        self.export_log.push(format!(
            "[Info] Preparing '{name}' ({profile_lbl}, Windows x64) -> {out_dir}"
        ));
        cx.notify();

        let out_dir_bg = out_dir.clone();
        let bg_task = cx.background_executor().spawn(async move {
            let dir_ok = std::fs::create_dir_all(&out_dir_bg).is_ok();
            dir_ok
        });
        cx.spawn(async move |this, cx| {
            let dir_ok = bg_task.await;
            let _ = this.update(cx, |this, cx| {
                this.is_exporting = false;
                this.export_log.push(format!(
                    "[Info] Save project: {} | Output dir: {} | Assets indexed: {} | Pack: {} | Symbols: {} | Runtime DLLs: {}",
                    if saved { "ok" } else { "skipped (no native save)" },
                    if dir_ok { "ready" } else { "create failed" },
                    asset_count,
                    pack_assets,
                    include_debug_symbols,
                    copy_runtime_dlls
                ));
                if dir_ok {
                    this.export_log
                        .push("[Info] Export configuration verified.".to_string());
                } else {
                    this.export_log
                        .push("[Error] Could not create output directory.".to_string());
                }
                cx.notify();
            });
        })
        .detach();
    }
}

impl Render for ExportPanel {
    fn render(&mut self, _window: &mut Window, cx: &mut Context<Self>) -> impl IntoElement {
        let (proj_open, proj_name, asset_count, default_scene) = {
            let eng = self.engine.borrow();
            let settings = eng.project_settings_json();
            let def_scene = settings
                .get("defaultScenePath")
                .or_else(|| settings.get("defaultScene"))
                .and_then(|v| v.as_str())
                .unwrap_or("(Not set)")
                .to_string();
            (
                eng.project_is_open(),
                eng.project_name().unwrap_or_else(|| "None".to_string()),
                eng.asset_registry_entries().len(),
                def_scene,
            )
        };
        let out_input = self.ensure_output_input(cx);
        let profile = self.profile;
        let pack_assets = self.pack_assets;
        let debug_syms = self.include_debug_symbols;
        let copy_dlls = self.copy_runtime_dlls;
        let self_w1 = cx.entity().downgrade();
        let self_w2 = cx.entity().downgrade();
        let self_w3 = cx.entity().downgrade();

        div()
            .id("export-panel")
            .size_full()
            .bg(c(PANEL_BG))
            .font_family(FONT_UI)
            .flex()
            .flex_col()
            .child(
                div()
                    .h(px(36.0))
                    .px_3()
                    .bg(c(HEADER_BG))
                    .border_b_1()
                    .border_color(c(BORDER))
                    .flex()
                    .items_center()
                    .justify_between()
                    .child(
                        div()
                            .flex()
                            .items_center()
                            .gap_2()
                            .child(lucide_icon(Icon::Package, 14.0, TEXT))
                            .child(
                                div()
                                    .text_size(font_md())
                                    .font_weight(gpui::FontWeight::SEMIBOLD)
                                    .text_color(c(TEXT))
                                    .child("Game Export & Packaging"),
                            ),
                    )
                    .child(ui_badge(
                        if proj_open {
                            format!("Project: {proj_name}")
                        } else {
                            "No Project Open".to_string()
                        },
                        Some(if proj_open {
                            STATUS_SUCCESS
                        } else {
                            STATUS_WARNING
                        }),
                    )),
            )
            .child(
                div()
                    .flex_1()
                    .min_h_0()
                    .p_4()
                    .flex()
                    .flex_col()
                    .gap_3()
                    .child(
                        div()
                            .p_3()
                            .rounded(px(RADIUS_MD))
                            .bg(c(SURFACE))
                            .border_1()
                            .border_color(c(BORDER_SUBTLE))
                            .flex()
                            .flex_col()
                            .gap_2()
                            .child(
                                div()
                                    .text_size(font_sm())
                                    .font_weight(gpui::FontWeight::SEMIBOLD)
                                    .text_color(c(TEXT))
                                    .child("Build Target"),
                            )
                            .child(export_kv_row("Platform", "Windows x64 (Vulkan / NRI)"))
                            .child(export_kv_row("Startup Scene", &default_scene))
                            .child(export_kv_row("Indexed Assets", &asset_count.to_string()))
                            .child(
                                div()
                                    .flex()
                                    .items_center()
                                    .justify_between()
                                    .text_size(font_xs())
                                    .child(div().text_color(c(TEXT_MUTED)).child("Build Profile"))
                                    .child(
                                        div()
                                            .flex()
                                            .gap_1()
                                            .child(
                                                segmented_pill(
                                                    "exp-prof-debug",
                                                    "Debug",
                                                    None,
                                                    profile == ExportBuildProfile::Debug,
                                                )
                                                .on_click(cx.listener(|this, _, _, cx| {
                                                    this.profile = ExportBuildProfile::Debug;
                                                    cx.notify();
                                                })),
                                            )
                                            .child(
                                                segmented_pill(
                                                    "exp-prof-release",
                                                    "Release",
                                                    None,
                                                    profile == ExportBuildProfile::Release,
                                                )
                                                .on_click(cx.listener(|this, _, _, cx| {
                                                    this.profile = ExportBuildProfile::Release;
                                                    cx.notify();
                                                })),
                                            ),
                                    ),
                            )
                            .child(
                                div()
                                    .flex()
                                    .items_center()
                                    .gap_2()
                                    .text_size(font_xs())
                                    .child(
                                        div()
                                            .w(px(110.0))
                                            .text_color(c(TEXT_MUTED))
                                            .child("Output Directory"),
                                    )
                                    .child(div().flex_1().child(out_input)),
                            ),
                    )
                    .child(
                        div()
                            .p_3()
                            .rounded(px(RADIUS_MD))
                            .bg(c(SURFACE))
                            .border_1()
                            .border_color(c(BORDER_SUBTLE))
                            .flex()
                            .flex_col()
                            .gap_2()
                            .child(
                                div()
                                    .text_size(font_sm())
                                    .font_weight(gpui::FontWeight::SEMIBOLD)
                                    .text_color(c(TEXT))
                                    .child("Asset Cook Checklist"),
                            )
                            .child(toggle_option(
                                "exp-pack",
                                "Pack Assets into Archive",
                                pack_assets,
                                move |_, cx| {
                                    let _ = self_w1.update(cx, |this, cx| {
                                        this.pack_assets = !this.pack_assets;
                                        cx.notify();
                                    });
                                },
                            ))
                            .child(toggle_option(
                                "exp-syms",
                                "Include Debug Symbols (.pdb)",
                                debug_syms,
                                move |_, cx| {
                                    let _ = self_w2.update(cx, |this, cx| {
                                        this.include_debug_symbols = !this.include_debug_symbols;
                                        cx.notify();
                                    });
                                },
                            ))
                            .child(toggle_option(
                                "exp-dlls",
                                "Copy Runtime DLLs & Shaders",
                                copy_dlls,
                                move |_, cx| {
                                    let _ = self_w3.update(cx, |this, cx| {
                                        this.copy_runtime_dlls = !this.copy_runtime_dlls;
                                        cx.notify();
                                    });
                                },
                            ))
                            .child(
                                div().pt_1().flex().justify_end().child(
                                    ui_button(
                                        "exp-run-btn",
                                        if self.is_exporting {
                                            "Exporting..."
                                        } else {
                                            "Export Game"
                                        },
                                        ButtonVariant::Primary,
                                        ButtonSize::Sm,
                                        Some(Icon::Package),
                                    )
                                    .on_click(cx.listener(|this, _, _, cx| {
                                        this.run_export(cx);
                                    })),
                                ),
                            ),
                    )
                    .child(
                        div()
                            .flex_1()
                            .min_h_0()
                            .p_2p5()
                            .rounded(px(RADIUS_MD))
                            .bg(c(SURFACE))
                            .border_1()
                            .border_color(c(BORDER_SUBTLE))
                            .flex()
                            .flex_col()
                            .gap_1()
                            .child(
                                div()
                                    .text_size(font_xs())
                                    .font_weight(gpui::FontWeight::SEMIBOLD)
                                    .text_color(c(TEXT_SECONDARY))
                                    .child("Export Log"),
                            )
                            .child(
                                div()
                                    .id("exp-log-list")
                                    .flex_1()
                                    .overflow_y_scroll()
                                    .flex()
                                    .flex_col()
                                    .gap_0p5()
                                    .children(self.export_log.iter().map(|line| {
                                        let col = if line.starts_with("[Error]") {
                                            STATUS_ERROR
                                        } else if line.starts_with("[Warn]") {
                                            STATUS_WARNING
                                        } else {
                                            STATUS_INFO
                                        };
                                        div()
                                            .px_1p5()
                                            .py(px(2.0))
                                            .rounded(px(RADIUS_SM))
                                            .text_size(font_xs())
                                            .text_color(c(col))
                                            .child(line.clone())
                                    })),
                            ),
                    ),
            )
    }
}

fn export_kv_row(label: &str, value: &str) -> gpui::Div {
    div()
        .h(px(20.0))
        .flex()
        .items_center()
        .justify_between()
        .text_size(font_xs())
        .child(div().text_color(c(TEXT_MUTED)).child(label.to_string()))
        .child(
            div()
                .text_color(c(TEXT_SECONDARY))
                .truncate()
                .child(value.to_string()),
        )
}

fn toggle_option(
    id: &'static str,
    label: &'static str,
    checked: bool,
    on_toggle: impl Fn(&mut Window, &mut App) + 'static,
) -> gpui::Div {
    div()
        .h(px(22.0))
        .flex()
        .items_center()
        .justify_between()
        .text_size(font_xs())
        .text_color(c(TEXT_SECONDARY))
        .child(label)
        .child(ui_switch(id, checked, on_toggle))
}
