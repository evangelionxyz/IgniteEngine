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
    FontWeight, IntoElement, KeyDownEvent, MouseButton, ParentElement, Render, ScrollStrategy,
    Styled, StyledText, TextRun, UniformListScrollHandle, Window, canvas, div, prelude::*, px,
    uniform_list,
};

use crate::engine::EngineBridge;
use crate::ui::code_view::{
    CodeDocument, CodeLanguage, build_display_line, compute_block_comment_states,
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
const TAB_SIZE: usize = 4;
const PAGE_LINES: isize = 20;

/// Multi-tab code editor for `.cs` and `.lua` files inside `{project_directory}/Scripts`.
pub struct CodeEditorPanel {
    engine: Rc<RefCell<EngineBridge>>,
    pub tabs: Vec<CodeDocument>,
    pub active_tab: usize,
    scroll_handle: UniformListScrollHandle,
    focus_handle: FocusHandle,
    find_open: bool,
    find_input: Option<Entity<TextInput>>,
    pub auto_build_csharp: bool,
    pub show_whitespace: bool,
    pub is_building_csharp: bool,
    last_build_revision: u64,
    pub last_build_status: Option<(bool, String)>,
    code_area_origin_x: Rc<Cell<f32>>,
    measured_char_w: f32,
    char_w_measured: bool,
    is_mouse_selecting: bool,
    on_split_viewport: Option<Rc<dyn Fn(&mut Window, &mut App)>>,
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
            find_input: None,
            auto_build_csharp: false,
            show_whitespace: true,
            is_building_csharp: false,
            last_build_revision: 0,
            last_build_status: None,
            code_area_origin_x: Rc::new(Cell::new(0.0)),
            measured_char_w: 6.6,
            char_w_measured: false,
            is_mouse_selecting: false,
            on_split_viewport: None,
        }
    }

    /// Installs the callback invoked when clicking "Split w/ Viewport".
    pub fn set_on_split_viewport(&mut self, cb: Rc<dyn Fn(&mut Window, &mut App)>) {
        self.on_split_viewport = Some(cb);
    }

    /// Returns focus handles so `EditorWorkspace` suppresses viewport shortcuts while typing.
    pub fn focus_handles(&self, cx: &App) -> Vec<FocusHandle> {
        let mut handles = vec![self.focus_handle.clone()];
        if let Some(inp) = &self.find_input {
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
        });
        self.find_input = Some(ent.clone());
        ent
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

        if key == "escape" && self.find_open {
            self.find_open = false;
            window.focus(&self.focus_handle, cx);
            cx.stop_propagation();
            cx.notify();
            return;
        }
        if key == "enter" && self.find_open {
            if let Some(doc) = self.tabs.get_mut(self.active_tab) {
                if let Some(line) = doc.jump_to_match(mods.shift) {
                    self.scroll_handle
                        .scroll_to_item(line, ScrollStrategy::Center);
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
            self.find_open = !self.find_open;
            if self.find_open {
                let inp = self.ensure_find_input(cx);
                let fh = inp.read(cx).focus_handle.clone();
                window.focus(&fh, cx);
            }
            cx.notify();
            return;
        }

        let Some(doc) = self.tabs.get_mut(self.active_tab) else {
            return;
        };

        let mut scroll_to_cursor = false;

        // Alt+Up / Alt+Down move lines; Alt+Shift+Down duplicates lines.
        if mods.alt && !mods.control {
            match key {
                "up" => {
                    doc.move_lines_vertical(-1);
                    scroll_to_cursor = true;
                }
                "down" if mods.shift => {
                    doc.duplicate_line();
                    scroll_to_cursor = true;
                }
                "down" => {
                    doc.move_lines_vertical(1);
                    scroll_to_cursor = true;
                }
                _ => return,
            }
            if scroll_to_cursor {
                let line = doc.cursor_line_col().0;
                self.scroll_handle
                    .scroll_to_item(line, ScrollStrategy::Nearest);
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
                    let line = doc.cursor_line_col().0;
                    self.scroll_handle
                        .scroll_to_item(line, ScrollStrategy::Nearest);
                    cx.stop_propagation();
                    cx.notify();
                    return;
                }
                "z" if mods.shift => {
                    doc.redo();
                    cx.stop_propagation();
                    cx.notify();
                    return;
                }
                "z" => {
                    doc.undo();
                    cx.stop_propagation();
                    cx.notify();
                    return;
                }
                "y" => {
                    doc.redo();
                    cx.stop_propagation();
                    cx.notify();
                    return;
                }
                "d" if mods.shift => {
                    doc.duplicate_line();
                    scroll_to_cursor = true;
                }
                "k" if mods.shift => {
                    doc.delete_lines();
                    scroll_to_cursor = true;
                }
                "/" => {
                    doc.toggle_line_comment();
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
                let line = doc.cursor_line_col().0;
                self.scroll_handle
                    .scroll_to_item(line, ScrollStrategy::Nearest);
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
            "delete" => doc.delete_forward(),
            "tab" => doc.indent_selection_or_tab(mods.shift),
            "left" => doc.move_horizontal(-1, mods.shift),
            "right" => doc.move_horizontal(1, mods.shift),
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
            "home" => doc.move_home(mods.shift),
            "end" => doc.move_end(mods.shift),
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
            let line = doc.cursor_line_col().0;
            self.scroll_handle
                .scroll_to_item(line, ScrollStrategy::Nearest);
        }
        cx.stop_propagation();
        cx.notify();
    }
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

        // Tab strip
        let tab_bar = div()
            .h(px(28.0))
            .px_2()
            .bg(c(HEADER_BG))
            .border_b_1()
            .border_color(c(BORDER_SUBTLE))
            .flex()
            .items_center()
            .gap_1()
            .overflow_x_hidden()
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
            }));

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
                        .child("Double-click a .cs or .lua file in Scripts/ to edit side-by-side with the viewport."),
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
            sel_range,
            sel_len,
            bracket_pair,
            find_matches,
        ) = {
            let doc = &self.tabs[active_idx];
            let (cl, cc) = doc.cursor_line_col();
            let sr = doc.selection_range();
            let sl = sr.map_or(0, |(s, e)| e.saturating_sub(s));
            (
                doc.language,
                doc.line_count(),
                cl,
                cc,
                doc.dirty,
                doc.find_matches.len(),
                doc.active_match,
                sr,
                sl,
                doc.cursor_bracket_pair(),
                Rc::new(doc.find_matches.clone()),
            )
        };

        let eng_vs = self.engine.clone();
        let vs_file_line = self.active_file_and_line();
        let split_cb = self.on_split_viewport.clone();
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

        toolbar_right = toolbar_right
            .child(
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
            )
            .when_some(split_cb, |d, cb| {
                d.child(
                    ui_button(
                        "ce-split-vp",
                        "Split Viewport",
                        ButtonVariant::Ghost,
                        ButtonSize::Xs,
                        Some(Icon::Box),
                    )
                    .on_click(move |_, win, cx| cb(win, cx))
                    .with_tooltip("ce-split-vp-tip", "Dock side-by-side with 3D Viewport"),
                )
            });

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

        // Optional inline Find bar (Ctrl+F)
        let find_bar = if self.find_open {
            let find_ent = self.ensure_find_input(cx);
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
                    .child(div().w(px(220.0)).child(find_ent))
                    .child(
                        div()
                            .text_size(font_xs())
                            .text_color(c(TEXT_MUTED))
                            .child(if find_count == 0 {
                                "0 matches".to_string()
                            } else {
                                format!("{}/{}", active_match + 1, find_count)
                            }),
                    )
                    .child(
                        ui_button("ce-find-prev", "Prev", ButtonVariant::Ghost, ButtonSize::Xs, None)
                            .on_click(cx.listener(|this, _, _, cx| {
                                if let Some(doc) = this.tabs.get_mut(this.active_tab) {
                                    if let Some(line) = doc.jump_to_match(true) {
                                        this.scroll_handle
                                            .scroll_to_item(line, ScrollStrategy::Center);
                                    }
                                }
                                cx.notify();
                            })),
                    )
                    .child(
                        ui_button("ce-find-next", "Next", ButtonVariant::Ghost, ButtonSize::Xs, None)
                            .on_click(cx.listener(|this, _, _, cx| {
                                if let Some(doc) = this.tabs.get_mut(this.active_tab) {
                                    if let Some(line) = doc.jump_to_match(false) {
                                        this.scroll_handle
                                            .scroll_to_item(line, ScrollStrategy::Center);
                                    }
                                }
                                cx.notify();
                            })),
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

        let code_area = div()
            .relative()
            .flex_1()
            .min_h_0()
            .w_full()
            .bg(c(BG))
            .on_mouse_up(MouseButton::Left, cx.listener(|this, _, _, _| {
                this.is_mouse_selecting = false;
            }))
            .child(
                canvas(
                    |_, _, _| {},
                    move |bounds, _, _, _| {
                        origin_x_track.set(f32::from(bounds.origin.x));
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

                            // Selection span projected onto this line's visual columns.
                            let sel_box = sel_range.and_then(|(s, e)| {
                                if e <= line_start_char || s > line_end_char {
                                    return None;
                                }
                                let ls = s.saturating_sub(line_start_char).min(line_char_len);
                                let le = e.saturating_sub(line_start_char).min(line_char_len);
                                let vs = c2v.get(ls).copied().unwrap_or(ls);
                                let mut ve = c2v.get(le).copied().unwrap_or(le);
                                // Show narrow highlight past EOL for multi-line selections.
                                if e > line_end_char && ve == vs {
                                    ve += 1;
                                } else if e > line_end_char {
                                    ve += 1;
                                }
                                (ve > vs).then_some((vs, ve))
                            });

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

                            let mut code_cell = div()
                                .relative()
                                .flex_1()
                                .h_full()
                                .pl(px(CODE_PAD_LEFT))
                                .flex()
                                .items_center()
                                .font_family(FONT_MONO)
                                .text_size(font_xs())
                                .text_color(c(TEXT_SECONDARY))
                                .whitespace_nowrap()
                                .on_mouse_down(MouseButton::Left, move |ev, window, cx| {
                                    window.focus(&fc, cx);
                                    let rel_x = (f32::from(ev.position.x)
                                        - ox_down.get()
                                        - GUTTER_W
                                        - CODE_PAD_LEFT)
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
                                        - CODE_PAD_LEFT)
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
                                        cx.notify();
                                    });
                                });

                            // Selection background
                            if let Some((vs, ve)) = sel_box {
                                code_cell = code_cell.child(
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
                                code_cell = code_cell.child(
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
                                code_cell = code_cell.child(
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
                                code_cell = code_cell.child(
                                    div()
                                        .absolute()
                                        .left(px(CODE_PAD_LEFT + gv as f32 * char_w))
                                        .top(px(0.0))
                                        .w(px(1.0))
                                        .h(px(LINE_H))
                                        .bg(c(CODE_INDENT_GUIDE)),
                                );
                            }

                            code_cell = code_cell.child(styled);

                            if is_active_line {
                                let caret_vis = c2v.get(cur_col).copied().unwrap_or(cur_col);
                                code_cell = code_cell.child(
                                    div()
                                        .absolute()
                                        .left(px(CODE_PAD_LEFT + caret_vis as f32 * char_w))
                                        .top(px(2.0))
                                        .w(px(1.5))
                                        .h(px(LINE_H - 4.0))
                                        .bg(c(ACCENT_CAMERA)),
                                );
                            }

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
                                        .justify_end()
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
            });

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
                    .child(format!("Ln {}, Col {}", cur_line + 1, cur_col + 1))
                    .when(sel_len > 0, |d| {
                        d.child(
                            div()
                                .text_color(c(TEXT_SECONDARY))
                                .child(format!("({sel_len} selected)")),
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
            .child(code_area)
            .child(footer)
            .into_any_element()
    }
}

/// Helper used by `workspace.rs` and `content_browser.rs` to check if a path is an editable script.
pub fn is_script_path(path: &Path) -> bool {
    matches!(
        CodeLanguage::from_path(path),
        CodeLanguage::CSharp | CodeLanguage::Lua
    )
}
