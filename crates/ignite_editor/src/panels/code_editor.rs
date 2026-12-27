//! Dedicated multi-tab C# (primary focus) and Lua 5.4 Code Editor panel.
//!
//! Powered by `ropey::Rope` (`ui::code_view::CodeDocument`) and GPUI's native
//! `TextSystem` + `StyledText` + `uniform_list`, designed to sit side-by-side
//! with `PanelId::Viewport` and integrate directly with Visual Studio `.slnx`,
//! async `dotnet build`, Lua hot-reload, and the unified Unsaved Assets tracker.

use std::cell::{Cell, RefCell};
use std::path::{Path, PathBuf};
use std::rc::Rc;

use gpui::{
    App, ClipboardItem, Context, ElementId, Entity, FocusHandle, Font, FontFeatures, FontStyle,
    FontWeight, IntoElement, KeyDownEvent, MouseButton, ParentElement, Render, ScrollDelta,
    ScrollEvent, ScrollStrategy, Styled, StyledText, TextRun, UniformListScrollHandle, Window,
    canvas, div, prelude::*, px, uniform_list,
};

use crate::engine::EngineBridge;
use crate::ui::code_view::{
    CodeDocument, CodeLanguage, build_display_line, compute_block_comment_states,
    extract_rml_colors_in_line, extract_rml_inline_style_colors,
};
use crate::ui::controls::{ButtonSize, ButtonVariant, ui_badge, ui_button};
use crate::ui::icons::{Icon, lucide_icon};
use crate::ui::overlay::{EditorViewKind, notify_editor_views};
use crate::ui::scrollbar::uniform_list_scrollbar;
use crate::ui::text_input::TextInput;
use crate::ui::theme::{
    ACCENT_CAMERA, ACCENT_SCRIPT_CS, BG, BORDER_SUBTLE, BTN_ACTIVE, BTN_HOVER, CODE_GUTTER_BG,
    CODE_INDENT_GUIDE, CODE_LINE_ACTIVE, CODE_SELECTION, FONT_MONO, FONT_UI, HEADER_BG, PANEL_BG,
    RADIUS_SM, STATUS_ERROR, STATUS_SUCCESS, SURFACE, SYNTAX_NUMBER, TEXT, TEXT_MUTED,
    TEXT_SECONDARY, c, c_alpha, font_xs,
};
use crate::ui::tooltip::TooltipExt;
use crate::ui::unsaved_assets::{UnsavedItem, UnsavedKind};

const LINE_H: f32 = 18.0;
const GUTTER_W: f32 = 46.0;
const CODE_PAD_LEFT: f32 = 10.0;
const CODE_PAD_RIGHT: f32 = 36.0;
const TAB_SIZE: usize = 4;
const PAGE_LINES: isize = 20;
const HSCROLL_H: f32 = 10.0;

/// Multi-tab code editor for `.cs` and `.lua` files inside `{project_directory}/Scripts`.
pub struct CodeEditorPanel {
    engine: Rc<RefCell<EngineBridge>>,
    pub tabs: Vec<CodeDocument>,
    pub active_tab: usize,
    scroll_handle: UniformListScrollHandle,
    focus_handle: FocusHandle,
    find_open: bool,
    find_replace_open: bool,
    goto_open: bool,
    find_input: Option<Entity<TextInput>>,
    replace_input: Option<Entity<TextInput>>,
    goto_input: Option<Entity<TextInput>>,
    pub auto_build_csharp: bool,
    pub show_whitespace: bool,
    pub is_building_csharp: bool,
    last_build_revision: u64,
    pub last_build_status: Option<(bool, String)>,
    code_area_origin_x: Rc<Cell<f32>>,
    viewport_code_w: Rc<Cell<f32>>,
    scroll_x: f32,
    tab_scroll_x: f32,
    tab_bar_w: Rc<Cell<f32>>,
    is_hscroll_dragging: bool,
    hscroll_drag_start_x: f32,
    hscroll_drag_start_scroll: f32,
    measured_char_w: f32,
    char_w_measured: bool,
    is_mouse_selecting: bool,
    on_open_ui_studio: Option<Rc<dyn Fn(&mut Window, &mut App)>>,
}

/// Snapshot of active in-memory RML/HTML + CSS/RCSS sources for `RmlUiStudioPanel`.
#[derive(Clone, Debug)]
pub struct UiStudioSources {
    pub rml: String,
    pub rcss: String,
    pub rml_path: PathBuf,
    pub rcss_path: Option<PathBuf>,
    pub base_dir: PathBuf,
    pub content_hash: u64,
}

impl CodeEditorPanel {
    /// Creates an empty Code Editor connected to the shared engine bridge.
    pub fn new(engine: Rc<RefCell<EngineBridge>>, cx: &mut Context<Self>) -> Self {
        Self {
            engine,
            tabs: Vec::new(),
            active_tab: 0,
            scroll_handle: UniformListScrollHandle::new(),
            focus_handle: cx.focus_handle(),
            find_open: false,
            find_replace_open: false,
            goto_open: false,
            find_input: None,
            replace_input: None,
            goto_input: None,
            auto_build_csharp: false,
            show_whitespace: true,
            is_building_csharp: false,
            last_build_revision: 0,
            last_build_status: None,
            code_area_origin_x: Rc::new(Cell::new(0.0)),
            viewport_code_w: Rc::new(Cell::new(600.0)),
            scroll_x: 0.0,
            tab_scroll_x: 0.0,
            tab_bar_w: Rc::new(Cell::new(400.0)),
            is_hscroll_dragging: false,
            hscroll_drag_start_x: 0.0,
            hscroll_drag_start_scroll: 0.0,
            measured_char_w: 6.6,
            char_w_measured: false,
            is_mouse_selecting: false,
            on_open_ui_studio: None,
        }
    }

    /// Registers a callback invoked when the user clicks `"Live Preview"` on an RML/HTML/RCSS tab.
    pub fn set_on_open_ui_studio(&mut self, cb: Rc<dyn Fn(&mut Window, &mut App)>) {
        self.on_open_ui_studio = Some(cb);
    }

    /// Opens `path` and moves the cursor + scroll view to `line_1based`.
    pub fn open_file_at_line(&mut self, path: PathBuf, line_1based: usize, cx: &mut Context<Self>) {
        self.open_file(path, cx);
        if let Some(doc) = self.tabs.get_mut(self.active_tab) {
            let idx = doc.goto_line(line_1based.max(1));
            self.scroll_handle.scroll_to_item(idx, ScrollStrategy::Center);
            self.ensure_cursor_horizontal_visible();
        }
        cx.notify();
    }

    /// Returns the active paired RML/HTML + CSS/RCSS sources (preferring unsaved open buffers).
    pub fn active_ui_studio_sources(&self) -> Option<UiStudioSources> {
        use std::hash::{Hash, Hasher};
        let doc = self.tabs.get(self.active_tab)?;
        let (rml_path, rml, rcss_path, rcss) = match doc.language {
            CodeLanguage::Markup => {
                let rml_text = doc.text();
                let rcss_p = crate::panels::rmlui_studio::resolve_paired_rcss_path(
                    &doc.file_path,
                    &rml_text,
                );
                let rcss_text = if let Some(ref rp) = rcss_p {
                    let norm = rp.to_string_lossy().replace('\\', "/").to_ascii_lowercase();
                    self.tabs
                        .iter()
                        .find(|t| {
                            t.file_path
                                .to_string_lossy()
                                .replace('\\', "/")
                                .to_ascii_lowercase()
                                == norm
                        })
                        .map(|t| t.text())
                        .or_else(|| std::fs::read_to_string(rp).ok())
                        .unwrap_or_default()
                } else {
                    String::new()
                };
                (doc.file_path.clone(), rml_text, rcss_p, rcss_text)
            }
            CodeLanguage::StyleSheet => {
                let rcss_text = doc.text();
                let parent = doc.file_path.parent()?;
                let rcss_name = doc
                    .file_path
                    .file_name()
                    .and_then(|n| n.to_str())
                    .unwrap_or("")
                    .to_ascii_lowercase();
                let open_markup = self.tabs.iter().find(|t| {
                    t.language == CodeLanguage::Markup
                        && (t.file_path.parent() == Some(parent)
                            || t.text().to_ascii_lowercase().contains(&rcss_name))
                });
                let (mp, mt) = if let Some(mtab) = open_markup {
                    (mtab.file_path.clone(), mtab.text())
                } else {
                    let rml_sib = doc.file_path.with_extension("rml");
                    let html_sib = doc.file_path.with_extension("html");
                    let chosen = if rml_sib.exists() {
                        Some(rml_sib)
                    } else if html_sib.exists() {
                        Some(html_sib)
                    } else {
                        std::fs::read_dir(parent).ok().and_then(|rd| {
                            rd.flatten()
                                .map(|e| e.path())
                                .find(|p| {
                                    let ext = p
                                        .extension()
                                        .and_then(|e| e.to_str())
                                        .unwrap_or("")
                                        .to_ascii_lowercase();
                                    (ext == "rml" || ext == "html" || ext == "htm")
                                        && std::fs::read_to_string(p)
                                            .ok()
                                            .is_some_and(|s| {
                                                s.to_ascii_lowercase().contains(&rcss_name)
                                            })
                                })
                        })
                    }?;
                    let txt = std::fs::read_to_string(&chosen).unwrap_or_default();
                    (chosen, txt)
                };
                (mp, mt, Some(doc.file_path.clone()), rcss_text)
            }
            _ => return None,
        };
        let base_dir = rml_path
            .parent()
            .map(Path::to_path_buf)
            .unwrap_or_else(|| PathBuf::from("."));
        let mut hasher = std::collections::hash_map::DefaultHasher::new();
        rml_path.hash(&mut hasher);
        rml.hash(&mut hasher);
        rcss_path.hash(&mut hasher);
        rcss.hash(&mut hasher);
        Some(UiStudioSources {
            rml,
            rcss,
            rml_path,
            rcss_path,
            base_dir,
            content_hash: hasher.finish(),
        })
    }

    /// Returns focus handles so `EditorWorkspace` suppresses viewport shortcuts while typing.
    pub fn focus_handles(&self, cx: &App) -> Vec<FocusHandle> {
        let mut handles = vec![self.focus_handle.clone()];
        if let Some(inp) = &self.find_input {
            handles.push(inp.read(cx).focus_handle.clone());
        }
        if let Some(inp) = &self.replace_input {
            handles.push(inp.read(cx).focus_handle.clone());
        }
        if let Some(inp) = &self.goto_input {
            handles.push(inp.read(cx).focus_handle.clone());
        }
        handles
    }

    /// Returns `(path, 1-based line)` for the active tab.
    pub fn active_file_and_line(&self) -> Option<(PathBuf, i32)> {
        let doc = self.tabs.get(self.active_tab)?;
        let (line, _) = doc.cursor_line_col();
        Some((doc.file_path.clone(), line as i32 + 1))
    }

    /// Opens `path` in a tab (focusing an existing tab if already open).
    pub fn open_file(&mut self, path: PathBuf, cx: &mut Context<Self>) {
        let norm_target = path.to_string_lossy().replace('\\', "/").to_ascii_lowercase();
        if let Some(idx) = self.tabs.iter().position(|t| {
            t.file_path
                .to_string_lossy()
                .replace('\\', "/")
                .to_ascii_lowercase()
                == norm_target
        }) {
            self.active_tab = idx;
            cx.notify();
            return;
        }
        let doc = match CodeDocument::from_file(path.clone()) {
            Ok(d) => d,
            Err(err) => {
                log::warn!("Failed to open script '{}': {err}", path.display());
                CodeDocument::from_text(path, "")
            }
        };
        self.tabs.push(doc);
        self.active_tab = self.tabs.len() - 1;
        cx.notify();
    }

    /// Saves the active tab and triggers Lua reload or optional async C# auto-build.
    pub fn save_active(&mut self, cx: &mut Context<Self>) -> bool {
        self.save_tab(self.active_tab, cx)
    }

    /// Saves tab `idx` to disk and invokes post-save scripting hooks.
    pub fn save_tab(&mut self, idx: usize, cx: &mut Context<Self>) -> bool {
        let Some(doc) = self.tabs.get_mut(idx) else {
            return false;
        };
        if let Err(err) = doc.save() {
            log::error!("Failed to save '{}': {err}", doc.file_path.display());
            return false;
        }
        let saved_path = doc.file_path.to_string_lossy().into_owned();
        let lang = doc.language;
        match lang {
            CodeLanguage::Lua => {
                self.engine.borrow().script_reload_lua_file(&saved_path);
                notify_editor_views(EditorViewKind::Inspector, cx);
            }
            CodeLanguage::CSharp if self.auto_build_csharp => {
                self.start_async_csharp_build(cx);
            }
            CodeLanguage::Markup | CodeLanguage::StyleSheet => {
                self.engine.borrow().trigger_ui_hot_reload();
                notify_editor_views(EditorViewKind::Viewport, cx);
            }
            _ => {}
        }
        cx.notify();
        true
    }

    /// Saves all dirty open code tabs (called from workspace unsaved exit/save flow).
    pub fn save_all_dirty(&mut self) {
        let count = self.tabs.len();
        for idx in 0..count {
            if self.tabs[idx].dirty {
                if let Err(err) = self.tabs[idx].save() {
                    log::error!(
                        "Failed to save '{}': {err}",
                        self.tabs[idx].file_path.display()
                    );
                } else if self.tabs[idx].language == CodeLanguage::Lua {
                    let p = self.tabs[idx].file_path.to_string_lossy().into_owned();
                    self.engine.borrow().script_reload_lua_file(&p);
                }
            }
        }
    }

    /// Saves the tab matching `path` to disk and invokes post-save hooks.
    pub fn save_tab_by_path(&mut self, path: &str, cx: &mut Context<Self>) {
        let target = path.replace('\\', "/").to_ascii_lowercase();
        let idx_opt = self.tabs.iter().position(|d| {
            d.file_path
                .to_string_lossy()
                .replace('\\', "/")
                .to_ascii_lowercase()
                == target
        });
        if let Some(idx) = idx_opt {
            self.save_tab(idx, cx);
        }
    }

    /// Discards unsaved edits in the tab matching `path`.
    pub fn discard_tab_by_path(&mut self, path: &str) {
        let target = path.replace('\\', "/").to_ascii_lowercase();
        for doc in &mut self.tabs {
            let cur = doc
                .file_path
                .to_string_lossy()
                .replace('\\', "/")
                .to_ascii_lowercase();
            if cur == target {
                let _ = doc.reload_from_disk();
            }
        }
    }

    /// Exposes dirty code editor tabs as `UnsavedItem` entries for the Status Bar & exit modal.
    pub fn dirty_unsaved_items(&self) -> Vec<UnsavedItem> {
        self.tabs
            .iter()
            .filter(|t| t.dirty)
            .map(|t| UnsavedItem {
                handle: 0,
                name: t.display_name(),
                asset_type: match t.language {
                    CodeLanguage::CSharp => "CSharpScript".to_string(),
                    CodeLanguage::Lua => "LuaScript".to_string(),
                    CodeLanguage::Markup => "RmlDocument".to_string(),
                    CodeLanguage::StyleSheet => "RmlStyleSheet".to_string(),
                    CodeLanguage::PlainText => "Text".to_string(),
                },
                path: t.file_path.to_string_lossy().into_owned(),
                kind: UnsavedKind::CodeEditor,
            })
            .collect()
    }

    fn close_tab(&mut self, idx: usize, cx: &mut Context<Self>) {
        if idx >= self.tabs.len() {
            return;
        }
        self.tabs.remove(idx);
        if self.active_tab >= self.tabs.len() {
            self.active_tab = self.tabs.len().saturating_sub(1);
        }
        cx.notify();
    }

    /// Starts an asynchronous C# solution build on `AssetWorker` without blocking the UI.
    pub fn start_async_csharp_build(&mut self, cx: &mut Context<Self>) {
        if self.is_building_csharp {
            return;
        }
        for doc in &mut self.tabs {
            if doc.dirty && doc.language == CodeLanguage::CSharp {
                let _ = doc.save();
            }
        }
        if self.engine.borrow().script_build_solution_async(false) {
            self.is_building_csharp = true;
            self.last_build_status = Some((true, "Building C# solution...".to_string()));
        } else {
            self.last_build_status = Some((false, "Could not start C# build (check project).".to_string()));
        }
        cx.notify();
    }

    /// Polls the native async C# build status; invoked from `EditorWorkspace::tick_frame`.
    pub fn poll_build_status(&mut self, cx: &mut Context<Self>) {
        let (state, rev, summary) = self.engine.borrow().script_build_status();
        if state == 1 {
            if !self.is_building_csharp {
                self.is_building_csharp = true;
                cx.notify();
            }
            return;
        }
        if rev != self.last_build_revision && (state == 2 || state == 3) {
            self.last_build_revision = rev;
            self.is_building_csharp = false;
            let ok = state == 2;
            let msg = if summary.is_empty() {
                let log = self.engine.borrow().script_last_build_log();
                summarize_build_log(&log, ok)
            } else {
                summary
            };
            self.last_build_status = Some((ok, msg));
            notify_editor_views(EditorViewKind::Inspector, cx);
            cx.notify();
        }
    }

    fn ensure_find_input(&mut self, cx: &mut Context<Self>) -> Entity<TextInput> {
        if let Some(ent) = &self.find_input {
            return ent.clone();
        }
        let owner = cx.entity().downgrade();
        let owner_submit = cx.entity().downgrade();
        let ent = cx.new(|cx| {
            TextInput::new("Find in file...", cx)
                .with_leading_icon(Icon::Search)
                .with_clearable(true)
                .with_compact(true)
                .on_change(move |value, _, cx| {
                    let _ = owner.update(cx, |this, cx| {
                        if let Some(doc) = this.tabs.get_mut(this.active_tab) {
                            doc.update_find(value.to_string());
                        }
                        cx.notify();
                    });
                })
                .on_submit(move |_, _, cx| {
                    let _ = owner_submit.update(cx, |this, cx| {
                        if let Some(doc) = this.tabs.get_mut(this.active_tab) {
                            if let Some(line) = doc.jump_to_match(false) {
                                this.scroll_handle
                                    .scroll_to_item(line, ScrollStrategy::Center);
                                this.ensure_cursor_horizontal_visible();
                            }
                        }
                        cx.notify();
                    });
                })
        });
        self.find_input = Some(ent.clone());
        ent
    }

    fn ensure_replace_input(&mut self, cx: &mut Context<Self>) -> Entity<TextInput> {
        if let Some(ent) = &self.replace_input {
            return ent.clone();
        }
        let owner_submit = cx.entity().downgrade();
        let ent = cx.new(|cx| {
            TextInput::new("Replace with...", cx)
                .with_clearable(true)
                .with_compact(true)
                .on_submit(move |val, _, cx| {
                    let rep = val.to_string();
                    let _ = owner_submit.update(cx, |this, cx| {
                        if let Some(doc) = this.tabs.get_mut(this.active_tab) {
                            if let Some(line) = doc.replace_current_match(&rep) {
                                this.scroll_handle
                                    .scroll_to_item(line, ScrollStrategy::Center);
                                this.ensure_cursor_horizontal_visible();
                            }
                        }
                        cx.notify();
                    });
                })
        });
        self.replace_input = Some(ent.clone());
        ent
    }

    /// Opens the Go-To-Line bar (`Ctrl+G`), pre-filled and selected with the current 1-based line.
    pub fn open_goto_bar(&mut self, window: &mut Window, cx: &mut Context<Self>) {
        self.find_open = false;
        self.find_replace_open = false;
        self.goto_open = true;
        let inp = self.ensure_goto_input(cx);
        let cur_line_1 = self
            .tabs
            .get(self.active_tab)
            .map(|d| (d.cursor_line_col().0 + 1).to_string())
            .unwrap_or_default();
        inp.update(cx, |ti, cx| {
            ti.set_value(cur_line_1);
            ti.select_all();
            cx.notify();
        });
        let fh = inp.read(cx).focus_handle.clone();
        window.focus(&fh, cx);
        cx.notify();
    }

    /// Parses `"line"` or `"line:col"` (1-based) and jumps the active document cursor there.
    fn submit_goto_line(&mut self, raw: &str, window: &mut Window, cx: &mut Context<Self>) {
        let trimmed = raw.trim();
        let (line_str, col_opt) = match trimmed.split_once(':') {
            Some((l, c)) => (l.trim(), c.trim().parse::<usize>().ok()),
            None => (trimmed, None),
        };
        if let Ok(line_num) = line_str.parse::<usize>() {
            let idx = this_active_tab(self.active_tab, self.tabs.len());
            if let Some(doc) = self.tabs.get_mut(idx) {
                let line_idx = doc.goto_line(line_num);
                if let Some(col_1) = col_opt {
                    doc.set_cursor_line_col(line_idx, col_1.saturating_sub(1), false);
                }
                self.scroll_handle
                    .scroll_to_item(line_idx, ScrollStrategy::Center);
                self.ensure_cursor_horizontal_visible();
            }
            self.goto_open = false;
            window.focus(&self.focus_handle, cx);
            cx.notify();
        }
    }

    fn ensure_goto_input(&mut self, cx: &mut Context<Self>) -> Entity<TextInput> {
        if let Some(ent) = &self.goto_input {
            return ent.clone();
        }
        let owner_submit = cx.entity().downgrade();
        let owner_cancel = cx.entity().downgrade();
        let ent = cx.new(|cx| {
            TextInput::new("Line or line:col...", cx)
                .with_compact(true)
                .on_submit(move |val, window, cx| {
                    let val_owned = val.to_string();
                    let _ = owner_submit.update(cx, |this, cx| {
                        this.submit_goto_line(&val_owned, window, cx);
                    });
                })
                .on_cancel(move |window, cx| {
                    let _ = owner_cancel.update(cx, |this, cx| {
                        this.goto_open = false;
                        window.focus(&this.focus_handle, cx);
                        cx.notify();
                    });
                })
        });
        self.goto_input = Some(ent.clone());
        ent
    }

    /// Computes horizontal content width in pixels from the widest line in the active tab.
    fn active_content_width(&self) -> f32 {
        let Some(doc) = self.tabs.get(self.active_tab) else {
            return 0.0;
        };
        let max_vis = doc.max_visual_line_width(TAB_SIZE);
        CODE_PAD_LEFT + max_vis as f32 * self.measured_char_w + CODE_PAD_RIGHT
    }

    /// Clamps `scroll_x` to `[0, max(0, content_w - viewport_w)]`.
    fn clamp_scroll_x(&mut self, content_w: f32) {
        let view_w = self.viewport_code_w.get().max(1.0);
        let max_scroll = (content_w - view_w).max(0.0);
        self.scroll_x = self.scroll_x.clamp(0.0, max_scroll);
    }

    /// Adjusts `scroll_x` so the active cursor column remains comfortably inside the viewport.
    fn ensure_cursor_horizontal_visible(&mut self) {
        let Some(doc) = self.tabs.get(self.active_tab) else {
            return;
        };
        let (line, col) = doc.cursor_line_col();
        let vis_col = doc.line_visual_col(line, col, TAB_SIZE);
        let char_w = self.measured_char_w;
        let caret_x = CODE_PAD_LEFT + vis_col as f32 * char_w;
        let view_w = self.viewport_code_w.get().max(1.0);
        let margin = (char_w * 4.0).min(view_w * 0.25);

        if caret_x < self.scroll_x + CODE_PAD_LEFT {
            self.scroll_x = (caret_x - margin).max(0.0);
        } else if caret_x + margin > self.scroll_x + view_w {
            self.scroll_x = (caret_x + margin - view_w).max(0.0);
        }
        let content_w = self.active_content_width();
        self.clamp_scroll_x(content_w);
    }

    /// Scrolls both vertically (`uniform_list`) and horizontally to keep the cursor in view.
    fn ensure_cursor_visible(&mut self, strategy: ScrollStrategy) {
        if let Some(doc) = self.tabs.get(self.active_tab) {
            let line = doc.cursor_line_col().0;
            self.scroll_handle.scroll_to_item(line, strategy);
        }
        self.ensure_cursor_horizontal_visible();
    }

    fn open_find_bar(&mut self, with_replace: bool, window: &mut Window, cx: &mut Context<Self>) {
        self.goto_open = false;
        self.find_open = true;
        if with_replace {
            self.find_replace_open = true;
        }
        let selected = self
            .tabs
            .get(self.active_tab)
            .map(|d| d.selected_text())
            .unwrap_or_default();
        let inp = self.ensure_find_input(cx);
        if !selected.is_empty() && !selected.contains('\n') {
            inp.update(cx, |ti, cx| {
                ti.set_value(selected.clone());
                cx.notify();
            });
            if let Some(doc) = self.tabs.get_mut(self.active_tab) {
                doc.update_find(selected);
            }
        }
        let focus_target = if with_replace && !inp.read(cx).value.is_empty() {
            let rep = self.ensure_replace_input(cx);
            rep.read(cx).focus_handle.clone()
        } else {
            inp.read(cx).focus_handle.clone()
        };
        window.focus(&focus_target, cx);
        cx.notify();
    }

    fn ensure_char_width_measured(&mut self, window: &Window) {
        if self.char_w_measured {
            return;
        }
        let font = Font {
            family: FONT_MONO.into(),
            features: FontFeatures::default(),
            fallbacks: None,
            weight: FontWeight::NORMAL,
            style: FontStyle::Normal,
        };
        let sample = "MMMMMMMMMM";
        let run = TextRun {
            len: sample.len(),
            font,
            color: c(TEXT).into(),
            background_color: None,
            underline: None,
            strikethrough: None,
        };
        let shaped = window
            .text_system()
            .shape_line(sample.into(), font_xs(), &[run], None);
        let w = f32::from(shaped.width) / 10.0;
        if w > 2.0 && w < 24.0 {
            self.measured_char_w = w;
            self.char_w_measured = true;
        }
    }

    fn handle_key_down(&mut self, ev: &KeyDownEvent, window: &mut Window, cx: &mut Context<Self>) {
        let key = ev.keystroke.key.as_str();
        let mods = &ev.keystroke.modifiers;

        if key == "escape" {
            if self.goto_open {
                self.goto_open = false;
                window.focus(&self.focus_handle, cx);
                cx.stop_propagation();
                cx.notify();
                return;
            }
            if self.find_open {
                self.find_open = false;
                self.find_replace_open = false;
                window.focus(&self.focus_handle, cx);
                cx.stop_propagation();
                cx.notify();
                return;
            }
            if let Some(doc) = self.tabs.get_mut(self.active_tab) {
                if !doc.extra_ranges.is_empty() {
                    doc.clear_extra_selections();
                    cx.stop_propagation();
                    cx.notify();
                    return;
                }
            }
        }
        if key == "enter" && self.find_open && !self.goto_open && !mods.control {
            if let Some(doc) = self.tabs.get_mut(self.active_tab) {
                if let Some(line) = doc.jump_to_match(mods.shift) {
                    self.scroll_handle
                        .scroll_to_item(line, ScrollStrategy::Center);
                    self.ensure_cursor_horizontal_visible();
                }
            }
            cx.stop_propagation();
            cx.notify();
            return;
        }
        if key.eq_ignore_ascii_case("f3") {
            if let Some(doc) = self.tabs.get_mut(self.active_tab) {
                if let Some(line) = doc.jump_to_match(mods.shift) {
                    self.scroll_handle
                        .scroll_to_item(line, ScrollStrategy::Center);
                    self.ensure_cursor_horizontal_visible();
                }
            }
            cx.stop_propagation();
            cx.notify();
            return;
        }
        if mods.control && key.eq_ignore_ascii_case("s") {
            cx.stop_propagation();
            self.save_active(cx);
            return;
        }
        if mods.control && key.eq_ignore_ascii_case("f") {
            cx.stop_propagation();
            self.open_find_bar(false, window, cx);
            return;
        }
        if mods.control && key.eq_ignore_ascii_case("h") {
            cx.stop_propagation();
            self.open_find_bar(true, window, cx);
            return;
        }
        if mods.control && !mods.alt && !mods.shift && key.eq_ignore_ascii_case("g") {
            cx.stop_propagation();
            self.open_goto_bar(window, cx);
            return;
        }

        let Some(doc) = self.tabs.get_mut(self.active_tab) else {
            return;
        };

        let mut scroll_to_cursor = false;

        // Ctrl+Alt+Up / Ctrl+Alt+Down add vertical multi-cursors at the current column.
        if mods.control && mods.alt && (key == "up" || key == "down") {
            let line = doc.add_cursor_vertical(if key == "up" { -1 } else { 1 });
            self.scroll_handle
                .scroll_to_item(line, ScrollStrategy::Nearest);
            self.ensure_cursor_horizontal_visible();
            cx.stop_propagation();
            cx.notify();
            return;
        }

        // Alt+Up / Alt+Down move lines; Alt+Shift+Up/Down duplicate lines above/below (VSCode).
        if mods.alt && !mods.control {
            match key {
                "up" if mods.shift => {
                    doc.duplicate_lines_vertical(true);
                    scroll_to_cursor = true;
                }
                "down" if mods.shift => {
                    doc.duplicate_lines_vertical(false);
                    scroll_to_cursor = true;
                }
                "up" => {
                    doc.move_lines_vertical(-1);
                    scroll_to_cursor = true;
                }
                "down" => {
                    doc.move_lines_vertical(1);
                    scroll_to_cursor = true;
                }
                _ => return,
            }
            if scroll_to_cursor {
                self.ensure_cursor_visible(ScrollStrategy::Nearest);
            }
            cx.stop_propagation();
            cx.notify();
            return;
        }

        if mods.control {
            match key.to_ascii_lowercase().as_str() {
                "a" => {
                    doc.select_all();
                    cx.stop_propagation();
                    cx.notify();
                    return;
                }
                "c" => {
                    let sel = doc.selected_text();
                    if !sel.is_empty() {
                        cx.write_to_clipboard(ClipboardItem::new_string(sel));
                    }
                    cx.stop_propagation();
                    return;
                }
                "x" => {
                    let sel = doc.selected_text();
                    if !sel.is_empty() {
                        cx.write_to_clipboard(ClipboardItem::new_string(sel));
                        doc.delete_selection();
                    }
                    self.ensure_cursor_visible(ScrollStrategy::Nearest);
                    cx.stop_propagation();
                    cx.notify();
                    return;
                }
                "v" => {
                    if let Some(item) = cx.read_from_clipboard() {
                        if let Some(text) = item.text() {
                            doc.insert_str(&text);
                        }
                    }
                    self.ensure_cursor_visible(ScrollStrategy::Nearest);
                    cx.stop_propagation();
                    cx.notify();
                    return;
                }
                "z" if mods.shift => {
                    doc.redo();
                    self.ensure_cursor_visible(ScrollStrategy::Nearest);
                    cx.stop_propagation();
                    cx.notify();
                    return;
                }
                "z" => {
                    doc.undo();
                    self.ensure_cursor_visible(ScrollStrategy::Nearest);
                    cx.stop_propagation();
                    cx.notify();
                    return;
                }
                "y" => {
                    doc.redo();
                    self.ensure_cursor_visible(ScrollStrategy::Nearest);
                    cx.stop_propagation();
                    cx.notify();
                    return;
                }
                // VSCode Ctrl+D: select word / next matching occurrence.
                "d" if !mods.shift => {
                    if let Some(line) = doc.select_next_occurrence() {
                        self.scroll_handle
                            .scroll_to_item(line, ScrollStrategy::Nearest);
                        self.ensure_cursor_horizontal_visible();
                    }
                    cx.stop_propagation();
                    cx.notify();
                    return;
                }
                "d" if mods.shift => {
                    doc.duplicate_line();
                    scroll_to_cursor = true;
                }
                // VSCode Ctrl+Shift+L: select all occurrences of current word/selection.
                "l" if mods.shift => {
                    doc.select_all_occurrences();
                    cx.stop_propagation();
                    cx.notify();
                    return;
                }
                "k" if mods.shift => {
                    doc.delete_lines();
                    scroll_to_cursor = true;
                }
                "enter" if mods.shift => {
                    doc.insert_line_above();
                    scroll_to_cursor = true;
                }
                "enter" => {
                    doc.insert_line_below();
                    scroll_to_cursor = true;
                }
                "/" => {
                    doc.toggle_line_comment();
                }
                "]" => {
                    doc.indent_selection_or_tab(false);
                }
                "[" => {
                    doc.indent_selection_or_tab(true);
                }
                "\\" if mods.shift => {
                    if let Some(line) = doc.jump_to_matching_bracket() {
                        self.scroll_handle
                            .scroll_to_item(line, ScrollStrategy::Center);
                        self.ensure_cursor_horizontal_visible();
                    }
                    cx.stop_propagation();
                    cx.notify();
                    return;
                }
                "left" => {
                    doc.move_word_left(mods.shift);
                    scroll_to_cursor = true;
                }
                "right" => {
                    doc.move_word_right(mods.shift);
                    scroll_to_cursor = true;
                }
                "backspace" => {
                    doc.delete_word_backward();
                    scroll_to_cursor = true;
                }
                "delete" => {
                    doc.delete_word_forward();
                    scroll_to_cursor = true;
                }
                "home" => {
                    doc.move_doc_start(mods.shift);
                    scroll_to_cursor = true;
                }
                "end" => {
                    doc.move_doc_end(mods.shift);
                    scroll_to_cursor = true;
                }
                _ => return,
            }
            if scroll_to_cursor {
                self.ensure_cursor_visible(ScrollStrategy::Nearest);
            }
            cx.stop_propagation();
            cx.notify();
            return;
        }

        match key {
            "enter" => {
                doc.insert_newline_auto_indent();
                scroll_to_cursor = true;
            }
            "backspace" => {
                doc.backspace();
                scroll_to_cursor = true;
            }
            "delete" if mods.shift => {
                doc.delete_lines();
                scroll_to_cursor = true;
            }
            "delete" => {
                doc.delete_forward();
                scroll_to_cursor = true;
            }
            "tab" => {
                doc.indent_selection_or_tab(mods.shift);
                scroll_to_cursor = true;
            }
            "left" => {
                doc.move_horizontal(-1, mods.shift);
                scroll_to_cursor = true;
            }
            "right" => {
                doc.move_horizontal(1, mods.shift);
                scroll_to_cursor = true;
            }
            "up" => {
                doc.move_vertical(-1, mods.shift);
                scroll_to_cursor = true;
            }
            "down" => {
                doc.move_vertical(1, mods.shift);
                scroll_to_cursor = true;
            }
            "pageup" => {
                doc.move_page(-PAGE_LINES, mods.shift);
                scroll_to_cursor = true;
            }
            "pagedown" => {
                doc.move_page(PAGE_LINES, mods.shift);
                scroll_to_cursor = true;
            }
            "home" => {
                doc.move_home(mods.shift);
                scroll_to_cursor = true;
            }
            "end" => {
                doc.move_end(mods.shift);
                scroll_to_cursor = true;
            }
            _ => {
                if let Some(ch) = ev.keystroke.key_char.as_deref() {
                    if !ch.is_empty() && !ch.chars().any(|c| c.is_control()) {
                        doc.insert_char_smart(ch);
                        scroll_to_cursor = true;
                    } else {
                        return;
                    }
                } else if key == "space" {
                    doc.insert_str(" ");
                    scroll_to_cursor = true;
                } else {
                    return;
                }
            }
        }

        if scroll_to_cursor {
            self.ensure_cursor_visible(ScrollStrategy::Nearest);
        }
        cx.stop_propagation();
        cx.notify();
    }
}

fn this_active_tab(active: usize, len: usize) -> usize {
    active.min(len.saturating_sub(1))
}

fn summarize_build_log(log: &str, ok: bool) -> String {
    if ok {
        return "C# build succeeded".to_string();
    }
    log.lines()
        .find(|l| l.contains("error "))
        .or_else(|| log.lines().find(|l| !l.trim().is_empty()))
        .map(|l| l.trim().chars().take(120).collect())
        .unwrap_or_else(|| "C# build failed (see Console)".to_string())
}

impl Render for CodeEditorPanel {
    fn render(&mut self, window: &mut Window, cx: &mut Context<Self>) -> impl IntoElement {
        self.ensure_char_width_measured(window);
        let char_w = self.measured_char_w;
        let has_tabs = !self.tabs.is_empty();
        let active_idx = self.active_tab.min(self.tabs.len().saturating_sub(1));

        // Horizontally scrollable tab strip (scrolls without holding Shift)
        let est_total_tabs_w: f32 = self
            .tabs
            .iter()
            .map(|doc| {
                let name_len = doc.display_name().chars().count() + if doc.dirty { 2 } else { 0 };
                (name_len as f32 * 7.2 + 52.0).max(80.0)
            })
            .sum::<f32>()
            + (self.tabs.len().saturating_sub(1) as f32 * 4.0)
            + 16.0;
        let max_tab_scroll = (est_total_tabs_w - self.tab_bar_w.get().max(1.0)).max(0.0);
        self.tab_scroll_x = self.tab_scroll_x.clamp(0.0, max_tab_scroll);
        let tab_scroll_x = self.tab_scroll_x;
        let tab_bar_w_track = self.tab_bar_w.clone();

        let tab_bar = div()
            .id("code-tab-bar")
            .relative()
            .h(px(28.0))
            .w_full()
            .bg(c(HEADER_BG))
            .border_b_1()
            .border_color(c(BORDER_SUBTLE))
            .overflow_hidden()
            .on_scroll(cx.listener(move |this, ev: &ScrollEvent, _, cx| {
                let delta = ev.delta.pixel_delta(px(24.0));
                let dx = f32::from(delta.x);
                let dy = f32::from(delta.y);
                let step = if dx.abs() > dy.abs() { -dx } else { -dy };
                let max_s = (est_total_tabs_w - this.tab_bar_w.get().max(1.0)).max(0.0);
                let next = (this.tab_scroll_x + step).clamp(0.0, max_s);
                if (next - this.tab_scroll_x).abs() > 0.1 {
                    this.tab_scroll_x = next;
                    cx.stop_propagation();
                    cx.notify();
                }
            }))
            .child(
                div()
                    .h_full()
                    .px_2()
                    .ml(px(-tab_scroll_x))
                    .flex()
                    .flex_row()
                    .items_center()
                    .gap_1()
                    .children(self.tabs.iter().enumerate().map(|(idx, doc)| {
                let is_active = idx == active_idx;
                let title = if doc.dirty {
                    format!("{} *", doc.display_name())
                } else {
                    doc.display_name()
                };
                let lang_accent = doc.language.accent();
                div()
                    .id(ElementId::Name(format!("code-tab-{idx}").into()))
                    .flex_shrink_0()
                    .h(px(22.0))
                    .px_2()
                    .rounded(px(RADIUS_SM))
                    .flex()
                    .items_center()
                    .gap_1p5()
                    .cursor_pointer()
                    .bg(c(if is_active { BTN_ACTIVE } else { HEADER_BG }))
                    .hover(|s| s.bg(c(BTN_HOVER)))
                    .on_click(cx.listener(move |this, _, window, cx| {
                        this.active_tab = idx;
                        window.focus(&this.focus_handle, cx);
                        cx.notify();
                    }))
                    .child(lucide_icon(Icon::Code, 11.0, lang_accent))
                    .child(
                        div()
                            .whitespace_nowrap()
                            .text_size(font_xs())
                            .text_color(c(if is_active { TEXT } else { TEXT_SECONDARY }))
                            .child(title),
                    )
                    .child(
                        div()
                            .id(ElementId::Name(format!("code-tab-close-{idx}").into()))
                            .p_0p5()
                            .rounded(px(2.0))
                            .hover(|s| s.bg(c(SURFACE)))
                            .on_click(cx.listener(move |this, _, _, cx| {
                                cx.stop_propagation();
                                this.close_tab(idx, cx);
                            }))
                            .child(lucide_icon(Icon::X, 10.0, TEXT_MUTED)),
                    )
            })),
            )
            .child(
                canvas(
                    move |bounds, _, _| {
                        tab_bar_w_track.set(f32::from(bounds.size.width).max(1.0));
                    },
                    |_, _, _, _| {},
                )
                .absolute()
                .inset_0(),
            );

        if !has_tabs {
            let eng_vs = self.engine.clone();
            let has_slnx = self.engine.borrow().project_solution_path().is_some();
            return div()
                .id("code-editor-empty")
                .size_full()
                .bg(c(BG))
                .font_family(FONT_UI)
                .flex()
                .flex_col()
                .items_center()
                .justify_center()
                .gap_3()
                .child(lucide_icon(Icon::Code, 28.0, ACCENT_SCRIPT_CS))
                .child(
                    div()
                        .text_size(font_xs())
                        .text_color(c(TEXT_MUTED))
                        .child("Double-click a .cs or .lua file in Scripts/ to edit it here."),
                )
                .when(has_slnx, |d| {
                    d.child(
                        ui_button(
                            "ce-empty-open-vs",
                            "Open Solution in Visual Studio (.slnx)",
                            ButtonVariant::Secondary,
                            ButtonSize::Xs,
                            Some(Icon::ExternalLink),
                        )
                        .on_click(move |_, _, _| {
                            eng_vs.borrow().script_open_in_visual_studio(None, 0);
                        }),
                    )
                })
                .into_any_element();
        }

        let (
            lang,
            line_count,
            cur_line,
            cur_col,
            dirty,
            find_count,
            active_match,
            find_case_sensitive,
            find_whole_word,
            all_sels,
            all_carets,
            sel_len,
            cursor_count,
            bracket_pair,
            find_matches,
            max_vis_cols,
        ) = {
            let doc = &self.tabs[active_idx];
            let (cl, cc) = doc.cursor_line_col();
            let all_s = doc.all_selection_ranges();
            let all_c = doc.all_cursor_positions();
            let cc_total = all_c.len();
            let sl = doc.total_selected_chars();
            (
                doc.language,
                doc.line_count(),
                cl,
                cc,
                doc.dirty,
                doc.find_matches.len(),
                doc.active_match,
                doc.find_case_sensitive,
                doc.find_whole_word,
                Rc::new(all_s),
                Rc::new(all_c),
                sl,
                cc_total,
                doc.cursor_bracket_pair(),
                Rc::new(doc.find_matches.clone()),
                doc.max_visual_line_width(TAB_SIZE),
            )
        };

        let content_w = CODE_PAD_LEFT + max_vis_cols as f32 * char_w + CODE_PAD_RIGHT;
        self.clamp_scroll_x(content_w);
        let scroll_x = self.scroll_x;
        let view_w = self.viewport_code_w.get().max(1.0);
        let max_scroll_x = (content_w - view_w).max(0.0);

        let eng_vs = self.engine.clone();
        let vs_file_line = self.active_file_and_line();
        let show_ws = self.show_whitespace;
        let is_building = self.is_building_csharp;

        // Action toolbar
        let mut toolbar_right = div()
            .flex()
            .items_center()
            .gap_1p5()
            .child(
                ui_button(
                    "ce-ws-toggle",
                    if show_ws { "Dots: On" } else { "Dots: Off" },
                    if show_ws {
                        ButtonVariant::Secondary
                    } else {
                        ButtonVariant::Ghost
                    },
                    ButtonSize::Xs,
                    None,
                )
                .on_click(cx.listener(|this, _, _, cx| {
                    this.show_whitespace = !this.show_whitespace;
                    cx.notify();
                }))
                .with_tooltip("ce-ws-tip", "Toggle Whitespace Dots & Tab Arrows"),
            )
            .child(
                ui_button(
                    "ce-save",
                    if dirty { "Save *" } else { "Save" },
                    if dirty {
                        ButtonVariant::Primary
                    } else {
                        ButtonVariant::Secondary
                    },
                    ButtonSize::Xs,
                    Some(Icon::Save),
                )
                .on_click(cx.listener(|this, _, _, cx| {
                    this.save_active(cx);
                }))
                .with_tooltip("ce-save-tip", "Save Script (Ctrl+S)"),
            );

        if lang == CodeLanguage::Markup || lang == CodeLanguage::StyleSheet {
            let open_studio_cb = self.on_open_ui_studio.clone();
            toolbar_right = toolbar_right.child(
                ui_button(
                    "ce-open-ui-studio",
                    "Live Preview",
                    ButtonVariant::Primary,
                    ButtonSize::Xs,
                    Some(Icon::LayoutGrid),
                )
                .on_click(move |_, win, cx| {
                    if let Some(cb) = &open_studio_cb {
                        cb(win, cx);
                    }
                })
                .with_tooltip("ce-ui-studio-tip", "Open side-by-side RmlUi Live Preview Studio"),
            );
            if lang == CodeLanguage::StyleSheet {
                toolbar_right = toolbar_right.child(
                    ui_button(
                        "ce-px-to-dp",
                        "px → dp",
                        ButtonVariant::Secondary,
                        ButtonSize::Xs,
                        None,
                    )
                    .on_click(cx.listener(|this, _, _, cx| {
                        if let Some(doc) = this.tabs.get_mut(this.active_tab) {
                            let converted =
                                crate::panels::rmlui_studio::convert_css_px_to_dp(&doc.text(), true);
                            doc.select_all();
                            doc.insert_str(&converted);
                        }
                        cx.notify();
                    }))
                    .with_tooltip("ce-px-dp-tip", "Convert numeric px lengths to dp (keeps 1px borders)"),
                );
            }
        }

        if lang == CodeLanguage::CSharp {
            toolbar_right = toolbar_right
                .child(
                    ui_button(
                        "ce-build-cs",
                        if is_building {
                            "Building C#..."
                        } else {
                            "Build C#"
                        },
                        ButtonVariant::Secondary,
                        ButtonSize::Xs,
                        Some(Icon::Play),
                    )
                    .when(is_building, |b| b.opacity(0.6))
                    .on_click(cx.listener(|this, _, _, cx| {
                        this.start_async_csharp_build(cx);
                    }))
                    .with_tooltip("ce-build-cs-tip", "Compile project .slnx asynchronously on worker thread"),
                )
                .child(
                    ui_button(
                        "ce-autobuild",
                        if self.auto_build_csharp {
                            "Auto-Build: On"
                        } else {
                            "Auto-Build: Off"
                        },
                        if self.auto_build_csharp {
                            ButtonVariant::Secondary
                        } else {
                            ButtonVariant::Ghost
                        },
                        ButtonSize::Xs,
                        None,
                    )
                    .on_click(cx.listener(|this, _, _, cx| {
                        this.auto_build_csharp = !this.auto_build_csharp;
                        cx.notify();
                    })),
                );
        }

        toolbar_right = toolbar_right.child(
            ui_button(
                "ce-open-vs",
                "Visual Studio",
                ButtonVariant::Secondary,
                ButtonSize::Xs,
                Some(Icon::ExternalLink),
            )
            .on_click(move |_, _, _| {
                if let Some((path, line)) = &vs_file_line {
                    let p = path.to_string_lossy();
                    eng_vs.borrow().script_open_in_visual_studio(Some(&p), *line);
                } else {
                    eng_vs.borrow().script_open_in_visual_studio(None, 0);
                }
            })
            .with_tooltip(
                "ce-open-vs-tip",
                "Open .slnx in Visual Studio at current cursor line",
            ),
        );

        let toolbar = div()
            .h(px(30.0))
            .px_2()
            .bg(c(PANEL_BG))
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
                    .gap_2()
                    .child(ui_badge(lang.label(), Some(lang.accent())))
                    .child(
                        div()
                            .text_size(font_xs())
                            .text_color(c(TEXT_MUTED))
                            .child(format!("{line_count} lines")),
                    ),
            )
            .child(toolbar_right);

        // Optional build diagnostic banner
        let build_banner = self.last_build_status.as_ref().map(|(ok, msg)| {
            let color = if *ok { STATUS_SUCCESS } else { STATUS_ERROR };
            div()
                .px_3()
                .py_1()
                .bg(c_alpha(color, 0x1e))
                .border_b_1()
                .border_color(c_alpha(color, 0x55))
                .flex()
                .items_center()
                .justify_between()
                .gap_2()
                .child(
                    div()
                        .text_size(font_xs())
                        .text_color(c(color))
                        .truncate()
                        .child(msg.clone()),
                )
                .child(
                    div()
                        .id("ce-dismiss-build")
                        .cursor_pointer()
                        .on_click(cx.listener(|this, _, _, cx| {
                            this.last_build_status = None;
                            cx.notify();
                        }))
                        .child(lucide_icon(Icon::X, 11.0, color)),
                )
        });

        // Optional inline Find & Replace bar (Ctrl+F / Ctrl+H)
        let find_bar = if self.find_open {
            let find_ent = self.ensure_find_input(cx);
            let show_replace = self.find_replace_open;
            let replace_row = if show_replace {
                let rep_ent = self.ensure_replace_input(cx);
                let rep_ent_one = rep_ent.clone();
                let rep_ent_all = rep_ent.clone();
                Some(
                    div()
                        .h(px(28.0))
                        .px_2()
                        .bg(c(SURFACE))
                        .border_b_1()
                        .border_color(c(BORDER_SUBTLE))
                        .flex()
                        .items_center()
                        .gap_1p5()
                        .child(div().w(px(220.0)).child(rep_ent))
                        .child(
                            ui_button(
                                "ce-rep-one",
                                "Replace",
                                ButtonVariant::Secondary,
                                ButtonSize::Xs,
                                None,
                            )
                            .on_click(cx.listener(move |this, _, _, cx| {
                                let rep = rep_ent_one.read(cx).value.clone();
                                if let Some(doc) = this.tabs.get_mut(this.active_tab) {
                                    if let Some(line) = doc.replace_current_match(&rep) {
                                        this.scroll_handle
                                            .scroll_to_item(line, ScrollStrategy::Center);
                                        this.ensure_cursor_horizontal_visible();
                                    }
                                }
                                cx.notify();
                            })),
                        )
                        .child(
                            ui_button(
                                "ce-rep-all",
                                "All",
                                ButtonVariant::Ghost,
                                ButtonSize::Xs,
                                None,
                            )
                            .on_click(cx.listener(move |this, _, _, cx| {
                                let rep = rep_ent_all.read(cx).value.clone();
                                if let Some(doc) = this.tabs.get_mut(this.active_tab) {
                                    doc.replace_all_matches(&rep);
                                }
                                cx.notify();
                            })),
                        ),
                )
            } else {
                None
            };
            Some(
                div()
                    .flex()
                    .flex_col()
                    .child(
                        div()
                            .h(px(30.0))
                            .px_2()
                            .bg(c(SURFACE))
                            .border_b_1()
                            .border_color(c(BORDER_SUBTLE))
                            .flex()
                            .items_center()
                            .gap_1p5()
                            .child(div().w(px(220.0)).child(find_ent))
                            .child(
                                ui_button(
                                    "ce-find-case",
                                    "Aa",
                                    if find_case_sensitive {
                                        ButtonVariant::Secondary
                                    } else {
                                        ButtonVariant::Ghost
                                    },
                                    ButtonSize::Xs,
                                    None,
                                )
                                .on_click(cx.listener(|this, _, _, cx| {
                                    if let Some(doc) = this.tabs.get_mut(this.active_tab) {
                                        doc.toggle_find_case_sensitive();
                                    }
                                    cx.notify();
                                }))
                                .with_tooltip("ce-find-case-tip", "Match Case"),
                            )
                            .child(
                                ui_button(
                                    "ce-find-word",
                                    "ab",
                                    if find_whole_word {
                                        ButtonVariant::Secondary
                                    } else {
                                        ButtonVariant::Ghost
                                    },
                                    ButtonSize::Xs,
                                    None,
                                )
                                .on_click(cx.listener(|this, _, _, cx| {
                                    if let Some(doc) = this.tabs.get_mut(this.active_tab) {
                                        doc.toggle_find_whole_word();
                                    }
                                    cx.notify();
                                }))
                                .with_tooltip("ce-find-word-tip", "Match Whole Word"),
                            )
                            .child(
                                div()
                                    .text_size(font_xs())
                                    .text_color(c(TEXT_MUTED))
                                    .px_1()
                                    .child(if find_count == 0 {
                                        "0 matches".to_string()
                                    } else {
                                        format!("{}/{}", active_match + 1, find_count)
                                    }),
                            )
                            .child(
                                ui_button(
                                    "ce-find-prev",
                                    "Prev",
                                    ButtonVariant::Ghost,
                                    ButtonSize::Xs,
                                    None,
                                )
                                .on_click(cx.listener(|this, _, _, cx| {
                                    if let Some(doc) = this.tabs.get_mut(this.active_tab) {
                                        if let Some(line) = doc.jump_to_match(true) {
                                            this.scroll_handle
                                                .scroll_to_item(line, ScrollStrategy::Center);
                                            this.ensure_cursor_horizontal_visible();
                                        }
                                    }
                                    cx.notify();
                                }))
                                .with_tooltip("ce-find-prev-tip", "Previous Match (Shift+F3)"),
                            )
                            .child(
                                ui_button(
                                    "ce-find-next",
                                    "Next",
                                    ButtonVariant::Ghost,
                                    ButtonSize::Xs,
                                    None,
                                )
                                .on_click(cx.listener(|this, _, _, cx| {
                                    if let Some(doc) = this.tabs.get_mut(this.active_tab) {
                                        if let Some(line) = doc.jump_to_match(false) {
                                            this.scroll_handle
                                                .scroll_to_item(line, ScrollStrategy::Center);
                                            this.ensure_cursor_horizontal_visible();
                                        }
                                    }
                                    cx.notify();
                                }))
                                .with_tooltip("ce-find-next-tip", "Next Match (F3)"),
                            )
                            .child(
                                ui_button(
                                    "ce-toggle-rep",
                                    if show_replace { "Hide Rep" } else { "Replace" },
                                    ButtonVariant::Ghost,
                                    ButtonSize::Xs,
                                    None,
                                )
                                .on_click(cx.listener(|this, _, _, cx| {
                                    this.find_replace_open = !this.find_replace_open;
                                    cx.notify();
                                }))
                                .with_tooltip("ce-rep-tip", "Toggle Replace (Ctrl+H)"),
                            )
                            .child(
                                div()
                                    .id("ce-find-close")
                                    .ml_auto()
                                    .p_1()
                                    .cursor_pointer()
                                    .rounded(px(2.0))
                                    .hover(|s| s.bg(c(BTN_HOVER)))
                                    .on_click(cx.listener(|this, _, window, cx| {
                                        this.find_open = false;
                                        this.find_replace_open = false;
                                        window.focus(&this.focus_handle, cx);
                                        cx.notify();
                                    }))
                                    .child(lucide_icon(Icon::X, 11.0, TEXT_MUTED)),
                            ),
                    )
                    .when_some(replace_row, |d, r| d.child(r)),
            )
        } else {
            None
        };

        // Optional Go to Line bar (Ctrl+G)
        let goto_bar = if self.goto_open {
            let goto_ent = self.ensure_goto_input(cx);
            let goto_ent_btn = goto_ent.clone();
            Some(
                div()
                    .h(px(30.0))
                    .px_2()
                    .bg(c(SURFACE))
                    .border_b_1()
                    .border_color(c(BORDER_SUBTLE))
                    .flex()
                    .items_center()
                    .gap_2()
                    .child(
                        div()
                            .text_size(font_xs())
                            .text_color(c(TEXT_SECONDARY))
                            .child(format!("Go to line (1-{line_count}):")),
                    )
                    .child(div().w(px(120.0)).child(goto_ent))
                    .child(
                        ui_button("ce-goto-go", "Go", ButtonVariant::Secondary, ButtonSize::Xs, None)
                            .on_click(cx.listener(move |this, _, window, cx| {
                                let raw = goto_ent_btn.read(cx).value.clone();
                                this.submit_goto_line(&raw, window, cx);
                            })),
                    )
                    .child(
                        div()
                            .id("ce-goto-close")
                            .ml_auto()
                            .p_1()
                            .cursor_pointer()
                            .on_click(cx.listener(|this, _, window, cx| {
                                this.goto_open = false;
                                window.focus(&this.focus_handle, cx);
                                cx.notify();
                            }))
                            .child(lucide_icon(Icon::X, 11.0, TEXT_MUTED)),
                    ),
            )
        } else {
            None
        };

        // Precompute line snapshots, char ranges, and multi-line block comment entry states.
        let (lines_snapshot, line_ranges): (Vec<String>, Vec<(usize, usize)>) = {
            let doc = &self.tabs[active_idx];
            let mut texts = Vec::with_capacity(line_count);
            let mut ranges = Vec::with_capacity(line_count);
            for i in 0..line_count {
                texts.push(doc.line_str(i));
                ranges.push(doc.line_char_range(i));
            }
            (texts, ranges)
        };
        let block_states = Rc::new(compute_block_comment_states(lang, &lines_snapshot));
        let lines_rc = Rc::new(lines_snapshot);
        let ranges_rc = Rc::new(line_ranges);
        let focus_click = self.focus_handle.clone();
        let ws_click = cx.entity().downgrade();
        let origin_x_track = self.code_area_origin_x.clone();
        let origin_x_read = self.code_area_origin_x.clone();
        let view_w_track = self.viewport_code_w.clone();

        // Interactive bottom horizontal scrollbar (shown when widest line exceeds viewport).
        let h_scrollbar = if max_scroll_x > 1.0 {
            let track_w = (view_w - 4.0).max(20.0);
            let thumb_w = ((view_w / content_w) * track_w).clamp(28.0, track_w);
            let travel = (track_w - thumb_w).max(0.0);
            let thumb_left = if max_scroll_x > 0.0 {
                (scroll_x / max_scroll_x) * travel
            } else {
                0.0
            };
            let ox_hs = origin_x_read.clone();
            Some(
                div()
                    .id("code-ed-hsb")
                    .absolute()
                    .left(px(GUTTER_W))
                    .right(px(0.0))
                    .bottom(px(0.0))
                    .h(px(HSCROLL_H))
                    .bg(c_alpha(HEADER_BG, 0xdd))
                    .border_t_1()
                    .border_color(c(BORDER_SUBTLE))
                    .on_mouse_down(MouseButton::Left, cx.listener(move |this, ev: &gpui::MouseDownEvent, _, cx| {
                        let local_x = f32::from(ev.position.x) - ox_hs.get() - GUTTER_W;
                        if local_x >= thumb_left && local_x <= thumb_left + thumb_w {
                            this.is_hscroll_dragging = true;
                            this.hscroll_drag_start_x = f32::from(ev.position.x);
                            this.hscroll_drag_start_scroll = this.scroll_x;
                        } else if travel > 0.0 {
                            let target_frac = ((local_x - thumb_w * 0.5) / travel).clamp(0.0, 1.0);
                            this.scroll_x = target_frac * max_scroll_x;
                            this.is_hscroll_dragging = true;
                            this.hscroll_drag_start_x = f32::from(ev.position.x);
                            this.hscroll_drag_start_scroll = this.scroll_x;
                            cx.notify();
                        }
                        cx.stop_propagation();
                    }))
                    .on_mouse_move(cx.listener(move |this, ev: &gpui::MouseMoveEvent, _, cx| {
                        if !this.is_hscroll_dragging || ev.pressed_button != Some(MouseButton::Left) {
                            if this.is_hscroll_dragging {
                                this.is_hscroll_dragging = false;
                            }
                            return;
                        }
                        if travel > 0.0 {
                            let dx = f32::from(ev.position.x) - this.hscroll_drag_start_x;
                            let next = this.hscroll_drag_start_scroll + (dx / travel) * max_scroll_x;
                            this.scroll_x = next.clamp(0.0, max_scroll_x);
                            cx.notify();
                        }
                    }))
                    .on_mouse_up(MouseButton::Left, cx.listener(|this, _, _, _| {
                        this.is_hscroll_dragging = false;
                    }))
                    .child(
                        div()
                            .absolute()
                            .left(px(2.0 + thumb_left))
                            .top(px(2.0))
                            .w(px(thumb_w))
                            .h(px(HSCROLL_H - 4.0))
                            .rounded(px(3.0))
                            .bg(c_alpha(TEXT_MUTED, 0x88))
                            .hover(|s| s.bg(c_alpha(TEXT, 0xaa))),
                    ),
            )
        } else {
            None
        };

        let code_area = div()
            .relative()
            .flex_1()
            .min_h_0()
            .w_full()
            .bg(c(BG))
            .on_scroll(cx.listener(move |this, ev: &ScrollEvent, _, cx| {
                let (dx_raw, dy_raw) = match ev.delta {
                    ScrollDelta::Pixels(p) => (f32::from(p.x), f32::from(p.y)),
                    ScrollDelta::Lines(l) => (l.x * char_w * 4.0, l.y * char_w * 4.0),
                };
                let horiz = if ev.modifiers.shift && dx_raw.abs() < 0.01 {
                    -dy_raw
                } else {
                    -dx_raw
                };
                if horiz.abs() > 0.01 {
                    let cw = this.active_content_width();
                    this.scroll_x += horiz;
                    this.clamp_scroll_x(cw);
                    cx.notify();
                }
            }))
            .on_mouse_up(MouseButton::Left, cx.listener(|this, _, _, _| {
                this.is_mouse_selecting = false;
                this.is_hscroll_dragging = false;
            }))
            .child(
                canvas(
                    |_, _, _| {},
                    move |bounds, _, _, _| {
                        origin_x_track.set(f32::from(bounds.origin.x));
                        let w = (f32::from(bounds.size.width) - GUTTER_W).max(40.0);
                        view_w_track.set(w);
                    },
                )
                .absolute()
                .size_full(),
            )
            .child(
                uniform_list("code-editor-lines", line_count, move |range, _, _| {
                    range
                        .map(|line_idx| {
                            let raw_line = &lines_rc[line_idx];
                            let (line_start_char, line_end_char) = ranges_rc[line_idx];
                            let line_char_len = line_end_char.saturating_sub(line_start_char);
                            let in_block = block_states.get(line_idx).copied().unwrap_or(false);
                            let is_active_line = line_idx == cur_line;

                            let disp =
                                build_display_line(lang, raw_line, in_block, show_ws, TAB_SIZE);
                            let styled = if disp.highlights.is_empty() {
                                StyledText::new(disp.text.clone())
                            } else {
                                StyledText::new(disp.text.clone()).with_highlights(disp.highlights)
                            };

                            let c2v = Rc::new(disp.char_to_visual_col);
                            let v2c = Rc::new(disp.visual_to_char_col);

                            // All active selection spans (primary + Ctrl+D multi-selections).
                            let mut sel_boxes = Vec::new();
                            for &(s, e) in all_sels.iter() {
                                if e <= line_start_char || s > line_end_char {
                                    continue;
                                }
                                let ls = s.saturating_sub(line_start_char).min(line_char_len);
                                let le = e.saturating_sub(line_start_char).min(line_char_len);
                                let vs = c2v.get(ls).copied().unwrap_or(ls);
                                let mut ve = c2v.get(le).copied().unwrap_or(le);
                                if e > line_end_char {
                                    ve += 1;
                                }
                                if ve > vs {
                                    sel_boxes.push((vs, ve));
                                }
                            }

                            // Find match spans on this line.
                            let mut line_find_boxes = Vec::new();
                            for (mi, &(ms, me)) in find_matches.iter().enumerate() {
                                if me <= line_start_char || ms >= line_end_char {
                                    continue;
                                }
                                let ls = ms.saturating_sub(line_start_char).min(line_char_len);
                                let le = me.saturating_sub(line_start_char).min(line_char_len);
                                let vs = c2v.get(ls).copied().unwrap_or(ls);
                                let ve = c2v.get(le).copied().unwrap_or(le);
                                if ve > vs {
                                    line_find_boxes.push((vs, ve, mi == active_match));
                                }
                            }

                            // Matching bracket highlight boxes on this line.
                            let mut line_bracket_cols = Vec::new();
                            if let Some((b0, b1)) = bracket_pair {
                                for b in [b0, b1] {
                                    if b >= line_start_char && b < line_end_char {
                                        let lc = b - line_start_char;
                                        line_bracket_cols.push(c2v.get(lc).copied().unwrap_or(lc));
                                    }
                                }
                            }

                            // Indent guides every TAB_SIZE columns inside leading whitespace.
                            let mut indent_guide_cols = Vec::new();
                            let lead_ws_chars = raw_line
                                .chars()
                                .take_while(|ch| *ch == ' ' || *ch == '\t')
                                .count();
                            let lead_vis = c2v.get(lead_ws_chars).copied().unwrap_or(0);
                            let mut g = TAB_SIZE;
                            while g < lead_vis {
                                indent_guide_cols.push(g);
                                g += TAB_SIZE;
                            }

                            let fc = focus_click.clone();
                            let wsc_down = ws_click.clone();
                            let wsc_move = ws_click.clone();
                            let wsc_gutter = ws_click.clone();
                            let fc_gutter = focus_click.clone();
                            let ox_down = origin_x_read.clone();
                            let ox_move = origin_x_read.clone();
                            let v2c_down = v2c.clone();
                            let v2c_move = v2c;

                            // Inner horizontally-scrolled content strip (clips under the fixed gutter).
                            let mut code_inner = div()
                                .relative()
                                .h_full()
                                .ml(px(-scroll_x))
                                .pl(px(CODE_PAD_LEFT))
                                .flex()
                                .items_center()
                                .font_family(FONT_MONO)
                                .text_size(font_xs())
                                .text_color(c(TEXT_SECONDARY))
                                .whitespace_nowrap();

                            // Selection backgrounds
                            for (vs, ve) in sel_boxes {
                                code_inner = code_inner.child(
                                    div()
                                        .absolute()
                                        .left(px(CODE_PAD_LEFT + vs as f32 * char_w))
                                        .top(px(0.0))
                                        .w(px(((ve - vs) as f32 * char_w).max(4.0)))
                                        .h(px(LINE_H))
                                        .bg(c_alpha(CODE_SELECTION, 0x66)),
                                );
                            }

                            // Find match backgrounds
                            for (vs, ve, is_cur) in line_find_boxes {
                                code_inner = code_inner.child(
                                    div()
                                        .absolute()
                                        .left(px(CODE_PAD_LEFT + vs as f32 * char_w))
                                        .top(px(1.0))
                                        .w(px((ve - vs) as f32 * char_w))
                                        .h(px(LINE_H - 2.0))
                                        .rounded(px(2.0))
                                        .bg(c_alpha(
                                            SYNTAX_NUMBER,
                                            if is_cur { 0x66 } else { 0x2c },
                                        )),
                                );
                            }

                            // Matching bracket highlight boxes
                            for bv in line_bracket_cols {
                                code_inner = code_inner.child(
                                    div()
                                        .absolute()
                                        .left(px(CODE_PAD_LEFT + bv as f32 * char_w))
                                        .top(px(1.0))
                                        .w(px(char_w.max(6.0)))
                                        .h(px(LINE_H - 2.0))
                                        .rounded(px(2.0))
                                        .bg(c_alpha(ACCENT_CAMERA, 0x26))
                                        .border_1()
                                        .border_color(c_alpha(ACCENT_CAMERA, 0x80)),
                                );
                            }

                            // Vertical indent guides
                            for gv in indent_guide_cols {
                                code_inner = code_inner.child(
                                    div()
                                        .absolute()
                                        .left(px(CODE_PAD_LEFT + gv as f32 * char_w))
                                        .top(px(0.0))
                                        .w(px(1.0))
                                        .h(px(LINE_H))
                                        .bg(c(CODE_INDENT_GUIDE)),
                                );
                            }

                            code_inner = code_inner.child(styled);

                            // Color swatches:
                            // - .rcss/.css: rendered on the left side of the line-number gutter.
                            // - .rml/.html: rendered directly ON TOP of each inline style="..." color span.
                            let gutter_swatches = if lang == CodeLanguage::StyleSheet {
                                extract_rml_colors_in_line(raw_line)
                            } else {
                                Vec::new()
                            };
                            if lang == CodeLanguage::Markup {
                                for sw in extract_rml_inline_style_colors(raw_line) {
                                    let vs = c2v.get(sw.start_char).copied().unwrap_or(sw.start_char);
                                    let ve = c2v.get(sw.end_char).copied().unwrap_or(sw.end_char);
                                    let span_w = ((ve.saturating_sub(vs)) as f32 * char_w).max(8.0);
                                    let rgba_val = gpui::rgba(sw.to_rgba_u32());
                                    code_inner = code_inner.child(
                                        div()
                                            .absolute()
                                            .left(px(CODE_PAD_LEFT + vs as f32 * char_w))
                                            .bottom(px(1.0))
                                            .w(px(span_w))
                                            .h(px(2.5))
                                            .rounded(px(1.0))
                                            .bg(rgba_val),
                                    );
                                    code_inner = code_inner.child(
                                        div()
                                            .absolute()
                                            .left(px(CODE_PAD_LEFT + vs as f32 * char_w))
                                            .top(px(0.5))
                                            .w(px(6.5))
                                            .h(px(6.5))
                                            .rounded(px(1.5))
                                            .border_1()
                                            .border_color(c_alpha(TEXT, 0x66))
                                            .bg(rgba_val),
                                    );
                                }
                            }

                            // Render a caret for every active cursor (primary + secondary collapsed or selected).
                            let mut caret_cols: Vec<usize> = Vec::new();
                            for &pos in all_carets.iter() {
                                if pos >= line_start_char && pos <= line_end_char {
                                    let lc = pos - line_start_char;
                                    let cv = c2v.get(lc).copied().unwrap_or(lc);
                                    if !caret_cols.contains(&cv) {
                                        caret_cols.push(cv);
                                    }
                                }
                            }
                            if is_active_line {
                                let pcv = c2v.get(cur_col).copied().unwrap_or(cur_col);
                                if !caret_cols.contains(&pcv) {
                                    caret_cols.push(pcv);
                                }
                            }
                            for caret_vis in caret_cols {
                                code_inner = code_inner.child(
                                    div()
                                        .absolute()
                                        .left(px(CODE_PAD_LEFT + caret_vis as f32 * char_w))
                                        .top(px(2.0))
                                        .w(px(1.5))
                                        .h(px(LINE_H - 4.0))
                                        .bg(c(ACCENT_CAMERA)),
                                );
                            }

                            let code_cell = div()
                                .relative()
                                .flex_1()
                                .min_w_0()
                                .h_full()
                                .overflow_hidden()
                                .flex()
                                .items_center()
                                .on_mouse_down(MouseButton::Left, move |ev, window, cx| {
                                    window.focus(&fc, cx);
                                    let rel_x = (f32::from(ev.position.x)
                                        - ox_down.get()
                                        - GUTTER_W
                                        - CODE_PAD_LEFT
                                        + scroll_x)
                                        .max(0.0);
                                    let vis_col = (rel_x / char_w).round() as usize;
                                    let max_vis = v2c_down.len().saturating_sub(1);
                                    let char_col = v2c_down[vis_col.min(max_vis)];
                                    let _ = wsc_down.update(cx, |this, cx| {
                                        if let Some(doc) = this.tabs.get_mut(this.active_tab) {
                                            if ev.click_count >= 3 {
                                                doc.select_line(line_idx, false);
                                                this.is_mouse_selecting = false;
                                            } else if ev.click_count == 2 {
                                                doc.select_word_at(line_idx, char_col);
                                                this.is_mouse_selecting = false;
                                            } else {
                                                doc.set_cursor_line_col(
                                                    line_idx,
                                                    char_col,
                                                    ev.modifiers.shift,
                                                );
                                                this.is_mouse_selecting = true;
                                            }
                                        }
                                        cx.notify();
                                    });
                                })
                                .on_mouse_move(move |ev, _, cx| {
                                    if ev.pressed_button != Some(MouseButton::Left) {
                                        return;
                                    }
                                    let rel_x = (f32::from(ev.position.x)
                                        - ox_move.get()
                                        - GUTTER_W
                                        - CODE_PAD_LEFT
                                        + scroll_x)
                                        .max(0.0);
                                    let vis_col = (rel_x / char_w).round() as usize;
                                    let max_vis = v2c_move.len().saturating_sub(1);
                                    let char_col = v2c_move[vis_col.min(max_vis)];
                                    let _ = wsc_move.update(cx, |this, cx| {
                                        if !this.is_mouse_selecting {
                                            return;
                                        }
                                        if let Some(doc) = this.tabs.get_mut(this.active_tab) {
                                            doc.set_cursor_line_col(line_idx, char_col, true);
                                        }
                                        this.ensure_cursor_horizontal_visible();
                                        cx.notify();
                                    });
                                })
                                .child(code_inner);

                            div()
                                .id(ElementId::Name(format!("code-ln-{line_idx}").into()))
                                .h(px(LINE_H))
                                .w_full()
                                .flex()
                                .items_center()
                                .bg(c(if is_active_line {
                                    CODE_LINE_ACTIVE
                                } else {
                                    BG
                                }))
                                .child(
                                    div()
                                        .w(px(GUTTER_W))
                                        .h_full()
                                        .pr_2()
                                        .flex_shrink_0()
                                        .bg(c(CODE_GUTTER_BG))
                                        .border_r_1()
                                        .border_color(c(BORDER_SUBTLE))
                                        .flex()
                                        .items_center()
                                        .justify_between()
                                        .pl_1()
                                        .cursor_pointer()
                                        .text_size(font_xs())
                                        .font_family(FONT_MONO)
                                        .text_color(c(if is_active_line {
                                            TEXT
                                        } else {
                                            TEXT_MUTED
                                        }))
                                        .on_mouse_down(MouseButton::Left, move |ev, window, cx| {
                                            window.focus(&fc_gutter, cx);
                                            let _ = wsc_gutter.update(cx, |this, cx| {
                                                if let Some(doc) = this.tabs.get_mut(this.active_tab)
                                                {
                                                    doc.select_line(line_idx, ev.modifiers.shift);
                                                }
                                                cx.notify();
                                            });
                                        })
                                        .child(
                                            div()
                                                .flex()
                                                .items_center()
                                                .gap_0p5()
                                                .children(gutter_swatches.into_iter().take(2).map(|sw| {
                                                    div()
                                                        .w(px(8.0))
                                                        .h(px(8.0))
                                                        .rounded(px(2.0))
                                                        .border_1()
                                                        .border_color(c_alpha(TEXT, 0x55))
                                                        .bg(gpui::rgba(sw.to_rgba_u32()))
                                                })),
                                        )
                                        .child(format!("{}", line_idx + 1)),
                                )
                                .child(code_cell)
                        })
                        .collect()
                })
                .size_full()
                .track_scroll(&self.scroll_handle),
            )
            .when_some(uniform_list_scrollbar("code-ed-sb", &self.scroll_handle), |d, sb| {
                d.child(sb)
            })
            .when_some(h_scrollbar, |d, hsb| d.child(hsb));

        // Compact bottom status footer
        let footer = div()
            .h(px(22.0))
            .px_2p5()
            .bg(c(HEADER_BG))
            .border_t_1()
            .border_color(c(BORDER_SUBTLE))
            .flex()
            .items_center()
            .justify_between()
            .text_size(font_xs())
            .text_color(c(TEXT_MUTED))
            .child(
                div()
                    .flex()
                    .items_center()
                    .gap_3()
                    .child(
                        div()
                            .id("ce-footer-goto")
                            .cursor_pointer()
                            .px_1()
                            .rounded(px(2.0))
                            .hover(|s| s.bg(c(BTN_HOVER)).text_color(c(TEXT)))
                            .on_click(cx.listener(|this, _, window, cx| {
                                this.open_goto_bar(window, cx);
                            }))
                            .child(format!("Ln {}, Col {}", cur_line + 1, cur_col + 1))
                            .with_tooltip("ce-footer-goto-tip", "Go to Line (Ctrl+G)"),
                    )
                    .when(cursor_count > 1 || sel_len > 0, |d| {
                        d.child(
                            div()
                                .text_color(c(TEXT_SECONDARY))
                                .child(if cursor_count > 1 && sel_len > 0 {
                                    format!("({cursor_count} cursors, {sel_len} chars)")
                                } else if cursor_count > 1 {
                                    format!("({cursor_count} cursors)")
                                } else {
                                    format!("({sel_len} selected)")
                                }),
                        )
                    }),
            )
            .child(
                div()
                    .flex()
                    .items_center()
                    .gap_3()
                    .child(if show_ws {
                        "Whitespace: Dots"
                    } else {
                        "Whitespace: Off"
                    })
                    .child("Spaces: 4")
                    .child("UTF-8")
                    .child("LF")
                    .child(
                        div()
                            .text_color(c(lang.accent()))
                            .child(lang.label()),
                    ),
            );

        div()
            .id("code-editor-panel")
            .track_focus(&self.focus_handle)
            .size_full()
            .flex()
            .flex_col()
            .bg(c(BG))
            .font_family(FONT_UI)
            .on_key_down(cx.listener(|this, ev, window, cx| {
                this.handle_key_down(ev, window, cx);
            }))
            .child(tab_bar)
            .child(toolbar)
            .when_some(build_banner, |d, b| d.child(b))
            .when_some(find_bar, |d, f| d.child(f))
            .when_some(goto_bar, |d, g| d.child(g))
            .child(code_area)
            .child(footer)
            .into_any_element()
    }
}

/// Helper used by `workspace.rs` and `content_browser.rs` to check if a path is an editable script or UI markup/style file.
pub fn is_script_path(path: &Path) -> bool {
    matches!(
        CodeLanguage::from_path(path),
        CodeLanguage::CSharp | CodeLanguage::Lua | CodeLanguage::Markup | CodeLanguage::StyleSheet
    )
}
