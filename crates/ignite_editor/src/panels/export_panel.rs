//! Dedicated Game Export / Packaging stage panel (`PanelId::Export`).
//!
//! Displays target platform, build profile, output directory, startup scene,
//! cook checklist, live progress bar, and live log streamed from native
//! `GamePackager::PackageProject` via C FFI.

use std::cell::RefCell;
use std::rc::Rc;
use std::time::Duration;

use gpui::{
    App, Context, Entity, IntoElement, ParentElement, Render, Styled, Window, div, prelude::*, px,
};

use crate::engine::EngineBridge;
use crate::ui::controls::{
    ButtonSize, ButtonVariant, progress_bar, segmented_pill, ui_badge, ui_button, ui_switch,
};
use crate::ui::icons::{Icon, lucide_icon};
use crate::ui::text_input::TextInput;
use crate::ui::theme::{
    BORDER, BORDER_SUBTLE, FONT_UI, HEADER_BG, PANEL_BG, RADIUS_MD, RADIUS_SM, STATUS_ERROR,
    STATUS_WARNING, SURFACE, TEXT, TEXT_MUTED, TEXT_SECONDARY, c, font_md, font_sm, font_xs,
};

/// Target platform for standalone game export.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum ExportTargetPlatform {
    Windows,
    Android,
}

/// Build configuration profile for packaged game output.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum ExportBuildProfile {
    Debug,
    Release,
    Shipping,
}

/// Interactive panel for configuring and triggering standalone game exports.
pub struct ExportPanel {
    engine: Rc<RefCell<EngineBridge>>,
    pub platform: ExportTargetPlatform,
    pub profile: ExportBuildProfile,
    pub pack_assets: bool,
    pub include_dedicated_server: bool,
    pub include_debug_symbols: bool,
    pub build_script_assembly: bool,
    pub is_exporting: bool,
    pub export_progress: f32,
    pub export_status: String,
    pub last_output_executable: String,
    pub last_output_dir: String,
    pub broken_ref_count: u32,
    output_dir_input: Option<Entity<TextInput>>,
    pub export_log: Vec<String>,
}

impl ExportPanel {
    /// Creates an Export panel connected to the shared engine bridge.
    pub fn new(engine: Rc<RefCell<EngineBridge>>) -> Self {
        Self {
            engine,
            platform: ExportTargetPlatform::Windows,
            profile: ExportBuildProfile::Release,
            pack_assets: true,
            include_dedicated_server: false,
            include_debug_symbols: false,
            build_script_assembly: true,
            is_exporting: false,
            export_progress: 0.0,
            export_status: "Ready".to_string(),
            last_output_executable: String::new(),
            last_output_dir: String::new(),
            broken_ref_count: 0,
            output_dir_input: None,
            export_log: vec!["Ready to export standalone build.".to_string()],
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
            .map(|d| format!("{d}/build/windows"))
            .unwrap_or_else(|| "./build/windows".to_string());
        let ent = cx.new(|cx| {
            TextInput::new("Output directory", cx)
                .with_value(default_out)
                .with_compact(true)
        });
        self.output_dir_input = Some(ent.clone());
        ent
    }

    /// Triggers native `GamePackager::PackageProject` via C FFI and polls live progress.
    pub fn run_export(&mut self, cx: &mut Context<Self>) {
        if self.is_exporting {
            return;
        }
        let out_dir = self
            .output_dir_input
            .as_ref()
            .map(|e| e.read(cx).value.clone())
            .unwrap_or_else(|| "./build/windows".to_string());
        let platform_id = match self.platform {
            ExportTargetPlatform::Windows => 0,
            ExportTargetPlatform::Android => 1,
        };
        let cfg_id = match self.profile {
            ExportBuildProfile::Debug => 0,
            ExportBuildProfile::Release => 1,
            ExportBuildProfile::Shipping => 2,
        };

        let started = {
            let eng = self.engine.borrow();
            if !eng.project_is_open() {
                self.export_log
                    .push("[Error] Cannot export: no project is currently open.".to_string());
                cx.notify();
                return;
            }
            let _ = eng.project_save();
            let exe_name = eng.project_name().unwrap_or_else(|| "IgniteGame".to_string());
            eng.export_start(
                platform_id,
                cfg_id,
                self.pack_assets,
                self.include_dedicated_server,
                self.include_debug_symbols,
                self.build_script_assembly,
                &out_dir,
                &exe_name,
            )
        };

        if !started {
            let log_text = self.engine.borrow().export_get_log();
            if !log_text.is_empty() {
                self.export_log = log_text.lines().map(|l| l.to_string()).collect();
            } else {
                self.export_log
                    .push("[Error] Native export failed to start.".to_string());
            }
            cx.notify();
            return;
        }

        self.is_exporting = true;
        self.export_progress = 0.02;
        self.export_status = "Starting export...".to_string();
        self.last_output_dir = out_dir;
        self.last_output_executable.clear();
        cx.notify();

        let engine_ref = self.engine.clone();
        cx.spawn(async move |this, cx| {
            loop {
                cx.background_executor()
                    .timer(Duration::from_millis(120))
                    .await;
                let (state, progress, _files, _bytes, broken, status, _err, out_exe, _out_pack) =
                    engine_ref.borrow().export_poll_progress();
                let log_text = engine_ref.borrow().export_get_log();

                let keep_polling = this
                    .update(cx, |this, cx| {
                        this.export_progress = progress.clamp(0.0, 1.0);
                        if !status.is_empty() {
                            this.export_status = status;
                        }
                        this.broken_ref_count = broken;
                        if !log_text.is_empty() {
                            this.export_log = log_text.lines().map(|l| l.to_string()).collect();
                        }
                        if !out_exe.is_empty() {
                            this.last_output_executable = out_exe;
                        }
                        if state != 1 {
                            this.is_exporting = false;
                            cx.notify();
                            return false;
                        }
                        cx.notify();
                        true
                    })
                    .unwrap_or(false);

                if !keep_polling {
                    break;
                }
            }
        })
        .detach();
    }

    pub fn cancel_export(&mut self, cx: &mut Context<Self>) {
        if !self.is_exporting {
            return;
        }
        self.engine.borrow().export_cancel();
        self.export_status = "Cancelling...".to_string();
        cx.notify();
    }

    fn open_output_folder(&self) {
        let dir = if !self.last_output_dir.is_empty() {
            self.last_output_dir.clone()
        } else {
            return;
        };
        #[cfg(target_os = "windows")]
        let _ = std::process::Command::new("explorer").arg(&dir).spawn();
        #[cfg(not(target_os = "windows"))]
        let _ = std::process::Command::new("xdg-open").arg(&dir).spawn();
    }

    fn launch_build(&self) {
        if self.last_output_executable.is_empty() {
            return;
        }
        let _ = std::process::Command::new(&self.last_output_executable).spawn();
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
        let platform = self.platform;
        let profile = self.profile;
        let pack_assets = self.pack_assets;
        let include_server = self.include_dedicated_server;
        let debug_syms = self.include_debug_symbols;
        let build_scripts = self.build_script_assembly;
        let is_exporting = self.is_exporting;
        let has_exe = !self.last_output_executable.is_empty();
        let has_dir = !self.last_output_dir.is_empty();

        let self_w1 = cx.entity().downgrade();
        let self_w2 = cx.entity().downgrade();
        let self_w3 = cx.entity().downgrade();
        let self_w4 = cx.entity().downgrade();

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
                        if proj_open {
                            None
                        } else {
                            Some(STATUS_WARNING)
                        },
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
                            .child(export_kv_row("Startup Scene", &default_scene))
                            .child(export_kv_row("Indexed Assets", &asset_count.to_string()))
                            .child(
                                div()
                                    .flex()
                                    .items_center()
                                    .justify_between()
                                    .text_size(font_xs())
                                    .child(div().text_color(c(TEXT_MUTED)).child("Target Platform"))
                                    .child(
                                        div()
                                            .flex()
                                            .gap_1()
                                            .child(
                                                segmented_pill(
                                                    "exp-plat-win",
                                                    "Windows x64",
                                                    None,
                                                    platform == ExportTargetPlatform::Windows,
                                                )
                                                .on_click(cx.listener(|this, _, _, cx| {
                                                    this.platform = ExportTargetPlatform::Windows;
                                                    cx.notify();
                                                })),
                                            )
                                            .child(
                                                segmented_pill(
                                                    "exp-plat-android",
                                                    "Android",
                                                    None,
                                                    platform == ExportTargetPlatform::Android,
                                                )
                                                .on_click(cx.listener(|this, _, _, cx| {
                                                    this.platform = ExportTargetPlatform::Android;
                                                    cx.notify();
                                                })),
                                            ),
                                    ),
                            )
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
                                            )
                                            .child(
                                                segmented_pill(
                                                    "exp-prof-shipping",
                                                    "Shipping",
                                                    None,
                                                    profile == ExportBuildProfile::Shipping,
                                                )
                                                .on_click(cx.listener(|this, _, _, cx| {
                                                    this.profile = ExportBuildProfile::Shipping;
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
                                "Cook & Pack Assets into game.ignpak",
                                pack_assets,
                                move |_, cx| {
                                    let _ = self_w1.update(cx, |this, cx| {
                                        this.pack_assets = !this.pack_assets;
                                        cx.notify();
                                    });
                                },
                            ))
                            .child(toggle_option(
                                "exp-server",
                                "Include Dedicated Server Binary",
                                include_server,
                                move |_, cx| {
                                    let _ = self_w2.update(cx, |this, cx| {
                                        this.include_dedicated_server =
                                            !this.include_dedicated_server;
                                        cx.notify();
                                    });
                                },
                            ))
                            .child(toggle_option(
                                "exp-syms",
                                "Include Debug Symbols (.pdb)",
                                debug_syms,
                                move |_, cx| {
                                    let _ = self_w3.update(cx, |this, cx| {
                                        this.include_debug_symbols = !this.include_debug_symbols;
                                        cx.notify();
                                    });
                                },
                            ))
                            .child(toggle_option(
                                "exp-scripts",
                                "Build C# Script Assembly",
                                build_scripts,
                                move |_, cx| {
                                    let _ = self_w4.update(cx, |this, cx| {
                                        this.build_script_assembly = !this.build_script_assembly;
                                        cx.notify();
                                    });
                                },
                            ))
                            .child(
                                div()
                                    .pt_1()
                                    .flex()
                                    .flex_col()
                                    .gap_1()
                                    .child(progress_bar(self.export_progress, 6.0, TEXT))
                                    .child(
                                        div()
                                            .flex()
                                            .items_center()
                                            .justify_between()
                                            .text_size(font_xs())
                                            .child(
                                                div()
                                                    .text_color(c(TEXT_MUTED))
                                                    .child(self.export_status.clone()),
                                            )
                                            .child(
                                                div().flex().items_center().gap_1p5().when(
                                                    self.broken_ref_count > 0,
                                                    |d| {
                                                        d.child(ui_badge(
                                                            format!(
                                                                "{} Broken Refs",
                                                                self.broken_ref_count
                                                            ),
                                                            Some(STATUS_WARNING),
                                                        ))
                                                    },
                                                )
                                                .when(has_dir, |d| {
                                                    d.child(
                                                        ui_button(
                                                            "exp-open-dir-btn",
                                                            "Open Output",
                                                            ButtonVariant::Secondary,
                                                            ButtonSize::Sm,
                                                            None,
                                                        )
                                                        .on_click(cx.listener(|this, _, _, _| {
                                                            this.open_output_folder();
                                                        })),
                                                    )
                                                })
                                                .when(has_exe, |d| {
                                                    d.child(
                                                        ui_button(
                                                            "exp-launch-btn",
                                                            "Launch Build",
                                                            ButtonVariant::Secondary,
                                                            ButtonSize::Sm,
                                                            None,
                                                        )
                                                        .on_click(cx.listener(|this, _, _, _| {
                                                            this.launch_build();
                                                        })),
                                                    )
                                                })
                                                .when(is_exporting, |d| {
                                                    d.child(
                                                        ui_button(
                                                            "exp-cancel-btn",
                                                            "Cancel",
                                                            ButtonVariant::Secondary,
                                                            ButtonSize::Sm,
                                                            None,
                                                        )
                                                        .on_click(cx.listener(|this, _, _, cx| {
                                                            this.cancel_export(cx);
                                                        })),
                                                    )
                                                })
                                                .child(
                                                    ui_button(
                                                        "exp-run-btn",
                                                        if is_exporting {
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
                                            TEXT_SECONDARY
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
