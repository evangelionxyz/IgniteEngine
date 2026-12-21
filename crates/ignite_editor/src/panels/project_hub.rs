//! Project Hub sidebar panel for strict-validated project creation and Recent Projects.
//!
//! Docked on the Left Sidebar Rail (auto-opened when no project is active) so users can
//! create a new project inside its own validated directory (`^[A-Za-z][A-Za-z0-9_]{1,63}$`)
//! or jump straight into recent `.ixproj` files.

use std::path::{Path, PathBuf};
use std::rc::Rc;

use gpui::{
    App, Context, ElementId, Entity, FocusHandle, InteractiveElement, IntoElement, ParentElement,
    PathPromptOptions, Styled, Window, div, prelude::*, px,
};

use crate::recent_projects::{RecentProjectsStore, validate_project_name};
use crate::ui::controls::{ButtonSize, ButtonVariant, icon_button, ui_button};
use crate::ui::icons::{Icon, lucide_icon};
use crate::ui::text_input::TextInput;
use crate::ui::theme::{
    BORDER, BORDER_SUBTLE, FONT_UI, HEADER_BG, PANEL_BG, RADIUS_MD, RADIUS_SM, STATUS_ERROR,
    STATUS_SUCCESS, STATUS_WARNING, SURFACE, TEXT, TEXT_MUTED, TEXT_SECONDARY, c, font_xs,
};
use crate::ui::tooltip::TooltipExt;

/// Callback invoked when the user clicks "Create Project" with a valid `(name, parent_dir)`.
pub type CreateProjectCallback = Rc<dyn Fn(String, String, &mut Window, &mut App)>;
/// Callback invoked when the user opens a recent `.ixproj` file.
pub type OpenProjectCallback = Rc<dyn Fn(String, &mut Window, &mut App)>;
/// Callback invoked when the user clicks "Open Existing (.ixproj)...".
pub type OpenDialogCallback = Rc<dyn Fn(&mut Window, &mut App)>;

/// Sidebar panel hosting New Project creation and Recent Projects.
pub struct ProjectHubPanel {
    name_input: Option<Entity<TextInput>>,
    location_input: Option<Entity<TextInput>>,
    search_input: Option<Entity<TextInput>>,
    pub project_name: String,
    pub project_location: String,
    search_query: String,
    pub recents: RecentProjectsStore,
    pub status_error: Option<String>,
    on_create_project: Option<CreateProjectCallback>,
    on_open_project: Option<OpenProjectCallback>,
    on_open_existing_dialog: Option<OpenDialogCallback>,
}

impl Default for ProjectHubPanel {
    fn default() -> Self {
        Self::new()
    }
}

impl ProjectHubPanel {
    /// Creates a Project Hub panel backed by the persisted `RecentProjects.json` store.
    pub fn new() -> Self {
        let default_loc = std::env::current_dir()
            .unwrap_or_else(|_| PathBuf::from("C:/"))
            .to_string_lossy()
            .into_owned();
        Self {
            name_input: None,
            location_input: None,
            search_input: None,
            project_name: String::new(),
            project_location: default_loc,
            search_query: String::new(),
            recents: RecentProjectsStore::load(),
            status_error: None,
            on_create_project: None,
            on_open_project: None,
            on_open_existing_dialog: None,
        }
    }

    /// Creates a Project Hub panel with an explicit in-memory recent-projects store (for tests).
    pub fn with_recents(recents: RecentProjectsStore) -> Self {
        Self {
            recents,
            ..Self::new()
        }
    }

    /// Connects workspace callbacks for project creation and opening.
    pub fn set_callbacks(
        &mut self,
        on_create: CreateProjectCallback,
        on_open: OpenProjectCallback,
        on_open_dialog: OpenDialogCallback,
    ) {
        self.on_create_project = Some(on_create);
        self.on_open_project = Some(on_open);
        self.on_open_existing_dialog = Some(on_open_dialog);
    }

    /// Records a newly opened/created project and saves `RecentProjects.json`.
    pub fn record_recent_project(&mut self, name: &str, ixproj_path: &str, cx: &mut Context<Self>) {
        self.recents.record_opened(name, ixproj_path);
        self.recents.save();
        self.status_error = None;
        cx.notify();
    }

    /// Sets the draft project name (also useful in headless tests).
    pub fn set_project_name(&mut self, name: impl Into<String>, cx: &mut Context<Self>) {
        let val = name.into();
        self.project_name = val.clone();
        self.status_error = None;
        if let Some(inp) = self.name_input.clone() {
            inp.update(cx, |ti, cx| {
                ti.set_value(val);
                cx.notify();
            });
        }
        cx.notify();
    }

    /// Sets the parent directory for new project creation.
    pub fn set_project_location(&mut self, loc: impl Into<String>, cx: &mut Context<Self>) {
        let val = loc.into();
        self.project_location = val.clone();
        self.status_error = None;
        if let Some(inp) = self.location_input.clone() {
            inp.update(cx, |ti, cx| {
                ti.set_value(val);
                cx.notify();
            });
        }
        cx.notify();
    }

    /// Validates the current draft project name and target directory state.
    pub fn validation_state(&self) -> Result<PathBuf, String> {
        validate_project_name(&self.project_name)?;
        let parent = self.project_location.trim();
        if parent.is_empty() {
            return Err("Choose a parent directory for the project.".to_string());
        }
        let target_dir = Path::new(parent).join(&self.project_name);
        if target_dir.exists() {
            return Err(format!(
                "Directory '{}' already exists. Choose a unique project name.",
                target_dir.display()
            ));
        }
        Ok(target_dir)
    }

    /// Returns all active `TextInput` focus handles so workspace shortcuts pause while typing.
    pub fn focus_handles(&self, cx: &App) -> Vec<FocusHandle> {
        let mut out = Vec::new();
        for inp in [&self.name_input, &self.location_input, &self.search_input] {
            if let Some(e) = inp {
                out.push(e.read(cx).focus_handle.clone());
            }
        }
        out
    }

    fn ensure_inputs(&mut self, cx: &mut Context<Self>) {
        if self.name_input.is_none() {
            let weak = cx.entity().downgrade();
            let initial = self.project_name.clone();
            self.name_input = Some(cx.new(|cx| {
                TextInput::new("MyGame", cx)
                    .with_value(initial)
                    .with_compact(true)
                    .on_change_with_context(move |val, _, cx| {
                        let s = val.to_string();
                        let _ = weak.update(cx, |this, cx| {
                            this.project_name = s;
                            this.status_error = None;
                            cx.notify();
                        });
                    })
            }));
        }
        if self.location_input.is_none() {
            let weak = cx.entity().downgrade();
            let initial = self.project_location.clone();
            self.location_input = Some(cx.new(|cx| {
                TextInput::new("D:\\Projects", cx)
                    .with_value(initial)
                    .with_compact(true)
                    .on_change_with_context(move |val, _, cx| {
                        let s = val.to_string();
                        let _ = weak.update(cx, |this, cx| {
                            this.project_location = s;
                            this.status_error = None;
                            cx.notify();
                        });
                    })
            }));
        }
        if self.search_input.is_none() {
            let weak = cx.entity().downgrade();
            self.search_input = Some(cx.new(|cx| {
                TextInput::new("Filter recent projects...", cx)
                    .with_leading_icon(Icon::Search)
                    .with_clearable(true)
                    .with_compact(true)
                    .on_change_with_context(move |val, _, cx| {
                        let s = val.trim().to_ascii_lowercase();
                        let _ = weak.update(cx, |this, cx| {
                            this.search_query = s;
                            cx.notify();
                        });
                    })
            }));
        }
    }
}

impl gpui::Render for ProjectHubPanel {
    fn render(&mut self, _window: &mut Window, cx: &mut Context<Self>) -> impl IntoElement {
        self.ensure_inputs(cx);
        let name_ent = self.name_input.clone().unwrap();
        let loc_ent = self.location_input.clone().unwrap();
        let search_ent = self.search_input.clone().unwrap();

        let validation = self.validation_state();
        let is_valid = validation.is_ok();
        let preview_path = match &validation {
            Ok(dir) => format!(
                "{}/{}.ixproj",
                dir.to_string_lossy().replace('\\', "/"),
                self.project_name
            ),
            Err(_) => {
                if !self.project_name.is_empty() && !self.project_location.trim().is_empty() {
                    format!(
                        "{}/{}/{}.ixproj",
                        self.project_location.trim().replace('\\', "/"),
                        self.project_name,
                        self.project_name
                    )
                } else {
                    "Select name and location".to_string()
                }
            }
        };
        let validation_msg = validation.as_ref().err().cloned();

        let query = self.search_query.clone();
        let filtered_recents: Vec<_> = self
            .recents
            .entries
            .iter()
            .filter(|e| {
                query.is_empty()
                    || e.name.to_ascii_lowercase().contains(&query)
                    || e.ixproj_path.to_ascii_lowercase().contains(&query)
            })
            .cloned()
            .collect();

        let on_create = self.on_create_project.clone();
        let on_open_dlg = self.on_open_existing_dialog.clone();
        let draft_name = self.project_name.clone();
        let draft_loc = self.project_location.clone();
        let cur_status_err = self.status_error.clone();

        div()
            .id("project-hub-panel")
            .size_full()
            .bg(c(PANEL_BG))
            .font_family(FONT_UI)
            .flex()
            .flex_col()
            .overflow_hidden()
            .child(
                div()
                    .id("project-hub-scroll")
                    .flex_1()
                    .min_h_0()
                    .overflow_y_scroll()
                    .p_2()
                    .flex()
                    .flex_col()
                    .gap_2p5()
                    // ---- Create New Project Card ----
                    .child(
                        div()
                            .rounded(px(RADIUS_MD))
                            .bg(c(SURFACE))
                            .border_1()
                            .border_color(c(BORDER_SUBTLE))
                            .overflow_hidden()
                            .flex()
                            .flex_col()
                            .child(
                                div()
                                    .h(px(26.0))
                                    .px_2()
                                    .bg(c(HEADER_BG))
                                    .border_b_1()
                                    .border_color(c(BORDER_SUBTLE))
                                    .flex()
                                    .items_center()
                                    .gap_1p5()
                                    .text_size(font_xs())
                                    .font_weight(gpui::FontWeight::SEMIBOLD)
                                    .text_color(c(TEXT))
                                    .child(lucide_icon(Icon::FolderPlus, 12.0, STATUS_SUCCESS))
                                    .child("Create New Project"),
                            )
                            .child(
                                div()
                                    .p_2()
                                    .flex()
                                    .flex_col()
                                    .gap_1p5()
                                    .child(
                                        div()
                                            .flex()
                                            .flex_col()
                                            .gap_0p5()
                                            .child(
                                                div()
                                                    .text_size(font_xs())
                                                    .text_color(c(TEXT_SECONDARY))
                                                    .child("Project Name (C# Namespace Safe)"),
                                            )
                                            .child(name_ent),
                                    )
                                    .child(
                                        div()
                                            .flex()
                                            .flex_col()
                                            .gap_0p5()
                                            .child(
                                                div()
                                                    .text_size(font_xs())
                                                    .text_color(c(TEXT_SECONDARY))
                                                    .child("Location"),
                                            )
                                            .child(
                                                div()
                                                    .flex()
                                                    .items_center()
                                                    .gap_1()
                                                    .child(div().flex_1().min_w_0().child(loc_ent))
                                                    .child(
                                                        ui_button(
                                                            "ph-browse-loc",
                                                            "...",
                                                            ButtonVariant::Secondary,
                                                            ButtonSize::Xs,
                                                            Some(Icon::FolderOpen),
                                                        )
                                                        .on_click(cx.listener(|this, _, _, cx| {
                                                            let start_dir = PathBuf::from(
                                                                this.project_location.trim(),
                                                            );
                                                            let rx = cx.prompt_for_paths(
                                                                PathPromptOptions {
                                                                    files: false,
                                                                    directories: true,
                                                                    multiple: false,
                                                                    prompt: Some(
                                                                        "Select Parent Folder"
                                                                            .into(),
                                                                    ),
                                                                    starting_directory: start_dir
                                                                        .is_dir()
                                                                        .then_some(start_dir),
                                                                    ..Default::default()
                                                                },
                                                            );
                                                            cx.spawn(async move |weak, cx| {
                                                                if let Ok(Ok(Some(paths))) =
                                                                    rx.await
                                                                {
                                                                    if let Some(dir) =
                                                                        paths.into_iter().next()
                                                                    {
                                                                        let dir_str = dir
                                                                            .to_string_lossy()
                                                                            .into_owned();
                                                                        let _ = weak.update(
                                                                            cx,
                                                                            |panel, cx| {
                                                                                panel.set_project_location(
                                                                                    dir_str, cx,
                                                                                );
                                                                            },
                                                                        );
                                                                    }
                                                                }
                                                            })
                                                            .detach();
                                                        }))
                                                        .with_tooltip(
                                                            "ph-browse-tip",
                                                            "Choose Parent Directory",
                                                        ),
                                                    ),
                                            ),
                                    )
                                    .child(
                                        div()
                                            .px_1p5()
                                            .py_1()
                                            .rounded(px(RADIUS_SM))
                                            .bg(c(PANEL_BG))
                                            .border_1()
                                            .border_color(c(BORDER))
                                            .text_size(px(10.0))
                                            .text_color(c(TEXT_MUTED))
                                            .truncate()
                                            .child(preview_path),
                                    )
                                    .when_some(validation_msg, |col, msg| {
                                        col.child(
                                            div()
                                                .flex()
                                                .items_start()
                                                .gap_1()
                                                .text_size(px(10.0))
                                                .text_color(c(STATUS_ERROR))
                                                .child(lucide_icon(
                                                    Icon::CircleAlert,
                                                    11.0,
                                                    STATUS_ERROR,
                                                ))
                                                .child(div().flex_1().child(msg)),
                                        )
                                    })
                                    .when(is_valid, |col| {
                                        col.child(
                                            div()
                                                .flex()
                                                .items_center()
                                                .gap_1()
                                                .text_size(px(10.0))
                                                .text_color(c(STATUS_SUCCESS))
                                                .child(lucide_icon(
                                                    Icon::Check,
                                                    11.0,
                                                    STATUS_SUCCESS,
                                                ))
                                                .child("Valid project name & folder path"),
                                        )
                                    })
                                    .when_some(cur_status_err, |col, err| {
                                        col.child(
                                            div()
                                                .text_size(px(10.0))
                                                .text_color(c(STATUS_ERROR))
                                                .child(err),
                                        )
                                    })
                                    .child(
                                        div()
                                            .pt_0p5()
                                            .flex()
                                            .items_center()
                                            .justify_between()
                                            .gap_1()
                                            .child(
                                                ui_button(
                                                    "ph-open-existing",
                                                    "Open...",
                                                    ButtonVariant::Secondary,
                                                    ButtonSize::Xs,
                                                    Some(Icon::FolderOpen),
                                                )
                                                .on_click(move |_, win, cx| {
                                                    if let Some(cb) = &on_open_dlg {
                                                        cb(win, cx);
                                                    }
                                                }),
                                            )
                                            .child(
                                                ui_button(
                                                    "ph-create-btn",
                                                    "Create Project",
                                                    ButtonVariant::Primary,
                                                    ButtonSize::Xs,
                                                    Some(Icon::Plus),
                                                )
                                                .when(is_valid, |btn| {
                                                    btn.on_click(move |_, win, cx| {
                                                        if let Some(cb) = &on_create {
                                                            cb(
                                                                draft_name.clone(),
                                                                draft_loc.trim().to_string(),
                                                                win,
                                                                cx,
                                                            );
                                                        }
                                                    })
                                                })
                                                .when(!is_valid, |btn| btn.opacity(0.45)),
                                            ),
                                    ),
                            ),
                    )
                    // ---- Recent Projects Section ----
                    .child(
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
                                            .font_weight(gpui::FontWeight::SEMIBOLD)
                                            .text_color(c(TEXT_SECONDARY))
                                            .child(format!(
                                                "Recent Projects ({})",
                                                self.recents.entries.len()
                                            )),
                                    ),
                            )
                            .child(search_ent)
                            .when(filtered_recents.is_empty(), |col| {
                                col.child(
                                    div()
                                        .p_2()
                                        .rounded(px(RADIUS_SM))
                                        .bg(c(SURFACE))
                                        .border_1()
                                        .border_color(c(BORDER_SUBTLE))
                                        .text_size(font_xs())
                                        .text_color(c(TEXT_MUTED))
                                        .child("No recent projects yet."),
                                )
                            })
                            .children(filtered_recents.into_iter().enumerate().map(
                                |(idx, entry)| {
                                    let exists = Path::new(&entry.ixproj_path).exists();
                                    let open_cb = self.on_open_project.clone();
                                    let open_path = entry.ixproj_path.clone();
                                    let pin_path = entry.ixproj_path.clone();
                                    let exp_path = entry.ixproj_path.clone();
                                    let rem_path = entry.ixproj_path.clone();
                                    let is_pinned = entry.pinned;

                                    div()
                                        .id(ElementId::Name(format!("ph-recent-{idx}").into()))
                                        .p_1p5()
                                        .rounded(px(RADIUS_SM))
                                        .bg(c(SURFACE))
                                        .border_1()
                                        .border_color(c(BORDER_SUBTLE))
                                        .flex()
                                        .flex_col()
                                        .gap_1()
                                        .child(
                                            div()
                                                .flex()
                                                .items_center()
                                                .justify_between()
                                                .gap_1()
                                                .child(
                                                    div()
                                                        .id(ElementId::Name(
                                                            format!("ph-open-{idx}").into(),
                                                        ))
                                                        .flex_1()
                                                        .min_w_0()
                                                        .flex()
                                                        .items_center()
                                                        .gap_1()
                                                        .cursor_pointer()
                                                        .on_click(move |_, win, cx| {
                                                            if let Some(cb) = &open_cb {
                                                                cb(open_path.clone(), win, cx);
                                                            }
                                                        })
                                                        .child(lucide_icon(
                                                            if is_pinned {
                                                                Icon::Pin
                                                            } else {
                                                                Icon::Box
                                                            },
                                                            12.0,
                                                            if exists {
                                                                TEXT
                                                            } else {
                                                                STATUS_WARNING
                                                            },
                                                        ))
                                                        .child(
                                                            div()
                                                                .text_size(font_xs())
                                                                .font_weight(
                                                                    gpui::FontWeight::MEDIUM,
                                                                )
                                                                .text_color(c(if exists {
                                                                    TEXT
                                                                } else {
                                                                    TEXT_MUTED
                                                                }))
                                                                .truncate()
                                                                .child(entry.name.clone()),
                                                        ),
                                                )
                                                .child(
                                                    div()
                                                        .flex()
                                                        .items_center()
                                                        .gap_0p5()
                                                        .child(
                                                            icon_button(
                                                                ElementId::Name(
                                                                    format!("ph-pin-{idx}").into(),
                                                                ),
                                                                if is_pinned {
                                                                    Icon::PinOff
                                                                } else {
                                                                    Icon::Pin
                                                                },
                                                                is_pinned,
                                                                18.0,
                                                            )
                                                            .on_click(cx.listener(
                                                                move |this, _, _, cx| {
                                                                    this.recents
                                                                        .toggle_pin(&pin_path);
                                                                    this.recents.save();
                                                                    cx.notify();
                                                                },
                                                            ))
                                                            .with_tooltip(
                                                                format!("ph-pin-tip-{idx}"),
                                                                if is_pinned {
                                                                    "Unpin"
                                                                } else {
                                                                    "Pin to Top"
                                                                },
                                                            ),
                                                        )
                                                        .child(
                                                            icon_button(
                                                                ElementId::Name(
                                                                    format!("ph-exp-{idx}").into(),
                                                                ),
                                                                Icon::ExternalLink,
                                                                false,
                                                                18.0,
                                                            )
                                                            .on_click(move |_, _, _| {
                                                                let arg = format!(
                                                                    "/select,{}",
                                                                    exp_path
                                                                );
                                                                let _ = std::process::Command::new(
                                                                    "explorer",
                                                                )
                                                                .arg(arg)
                                                                .spawn();
                                                            })
                                                            .with_tooltip(
                                                                format!("ph-exp-tip-{idx}"),
                                                                "Reveal in Explorer",
                                                            ),
                                                        )
                                                        .child(
                                                            icon_button(
                                                                ElementId::Name(
                                                                    format!("ph-rem-{idx}").into(),
                                                                ),
                                                                Icon::X,
                                                                false,
                                                                18.0,
                                                            )
                                                            .on_click(cx.listener(
                                                                move |this, _, _, cx| {
                                                                    this.recents.remove(&rem_path);
                                                                    this.recents.save();
                                                                    cx.notify();
                                                                },
                                                            ))
                                                            .with_tooltip(
                                                                format!("ph-rem-tip-{idx}"),
                                                                "Remove from Recents",
                                                            ),
                                                        ),
                                                ),
                                        )
                                        .child(
                                            div()
                                                .text_size(px(10.0))
                                                .text_color(c(if exists {
                                                    TEXT_MUTED
                                                } else {
                                                    STATUS_WARNING
                                                }))
                                                .truncate()
                                                .child(if exists {
                                                    entry.ixproj_path.clone()
                                                } else {
                                                    format!("Missing: {}", entry.ixproj_path)
                                                }),
                                        )
                                },
                            )),
                    ),
            )
    }
}
