//! Reusable `ropey`-backed code document model and incremental syntax highlighters
//! for GPUI's native `TextSystem` / `StyledText`.
//!
//! Used by `CodeEditorPanel` for editing C# (`.cs`, primary focus) and Lua 5.4 (`.lua`)
//! scripts side-by-side with the 3D viewport.

use std::ops::Range;
use std::path::{Path, PathBuf};

use gpui::HighlightStyle;
use ropey::Rope;

use crate::ui::theme::{
    ACCENT_SCRIPT_CS, ACCENT_SCRIPT_LUA, CODE_WHITESPACE, SYNTAX_ATTRIBUTE, SYNTAX_COMMENT,
    SYNTAX_DIRECTIVE, SYNTAX_KEYWORD, SYNTAX_NUMBER, SYNTAX_STRING, SYNTAX_TYPE, TEXT_MUTED, c,
};

/// Language selected for syntax highlighting, tooling badges, and save hooks.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum CodeLanguage {
    CSharp,
    Lua,
    Markup,
    StyleSheet,
    PlainText,
}

impl CodeLanguage {
    /// Detects language from file extension.
    pub fn from_path(path: &Path) -> Self {
        match path
            .extension()
            .and_then(|e| e.to_str())
            .map(|s| s.to_ascii_lowercase())
            .as_deref()
        {
            Some("cs") => Self::CSharp,
            Some("lua") => Self::Lua,
            Some("rml" | "html" | "htm") => Self::Markup,
            Some("rcss" | "css") => Self::StyleSheet,
            _ => Self::PlainText,
        }
    }

    pub fn label(self) -> &'static str {
        match self {
            Self::CSharp => "C#",
            Self::Lua => "Lua 5.4",
            Self::Markup => "RML/HTML",
            Self::StyleSheet => "RCSS/CSS",
            Self::PlainText => "Text",
        }
    }

    pub fn accent(self) -> u32 {
        match self {
            Self::CSharp => ACCENT_SCRIPT_CS,
            Self::Lua => ACCENT_SCRIPT_LUA,
            Self::Markup => SYNTAX_ATTRIBUTE,
            Self::StyleSheet => SYNTAX_DIRECTIVE,
            Self::PlainText => TEXT_MUTED,
        }
    }

    /// Single-line comment prefix for `Ctrl+/`.
    pub fn line_comment_prefix(self) -> Option<&'static str> {
        match self {
            Self::CSharp => Some("//"),
            Self::Lua => Some("--"),
            Self::Markup => None,
            Self::StyleSheet => None,
            Self::PlainText => None,
        }
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
enum WordClass {
    Whitespace,
    Ident,
    Punct,
}

fn classify_word_char(ch: char) -> WordClass {
    if ch.is_whitespace() {
        WordClass::Whitespace
    } else if ch.is_alphanumeric() || ch == '_' {
        WordClass::Ident
    } else {
        WordClass::Punct
    }
}

#[derive(Clone)]
struct EditSnapshot {
    text: Rope,
    cursor: usize,
    anchor: Option<usize>,
}

const MAX_UNDO_STEPS: usize = 200;

/// In-memory code buffer backed by `ropey::Rope` with undo/redo, selection,
/// word navigation, smart editing, and find state.
pub struct CodeDocument {
    pub file_path: PathBuf,
    pub language: CodeLanguage,
    rope: Rope,
    pub cursor: usize,
    pub anchor: Option<usize>,
    /// Additional selection ranges accumulated via `Ctrl+D` / `Ctrl+Shift+L`.
    /// Primary selection remains `(anchor, cursor)`.
    pub extra_ranges: Vec<(usize, usize)>,
    desired_col: Option<usize>,
    pub dirty: bool,
    undo_stack: Vec<EditSnapshot>,
    redo_stack: Vec<EditSnapshot>,
    pub find_query: String,
    pub find_case_sensitive: bool,
    pub find_whole_word: bool,
    pub find_matches: Vec<(usize, usize)>,
    pub active_match: usize,
}

impl CodeDocument {
    /// Loads a code document from disk.
    pub fn from_file(path: PathBuf) -> std::io::Result<Self> {
        let raw = std::fs::read_to_string(&path)?;
        let normalized = raw.replace("\r\n", "\n");
        Ok(Self::from_text(path, &normalized))
    }

    /// Creates a document from in-memory text (also used in headless tests).
    pub fn from_text(file_path: PathBuf, text: &str) -> Self {
        let language = CodeLanguage::from_path(&file_path);
        Self {
            file_path,
            language,
            rope: Rope::from_str(text),
            cursor: 0,
            anchor: None,
            extra_ranges: Vec::new(),
            desired_col: None,
            dirty: false,
            undo_stack: Vec::new(),
            redo_stack: Vec::new(),
            find_query: String::new(),
            find_case_sensitive: false,
            find_whole_word: false,
            find_matches: Vec::new(),
            active_match: 0,
        }
    }

    /// Writes the rope contents back to `self.file_path` and clears `dirty`.
    pub fn save(&mut self) -> std::io::Result<()> {
        if let Some(parent) = self.file_path.parent() {
            let _ = std::fs::create_dir_all(parent);
        }
        std::fs::write(&self.file_path, self.rope.to_string())?;
        self.dirty = false;
        Ok(())
    }

    /// Reloads the file from disk, clearing undo history and dirty state.
    pub fn reload_from_disk(&mut self) -> std::io::Result<()> {
        let raw = std::fs::read_to_string(&self.file_path)?;
        self.rope = Rope::from_str(&raw.replace("\r\n", "\n"));
        self.cursor = self.cursor.min(self.rope.len_chars());
        self.anchor = None;
        self.extra_ranges.clear();
        self.desired_col = None;
        self.dirty = false;
        self.undo_stack.clear();
        self.redo_stack.clear();
        self.recompute_find_matches();
        Ok(())
    }

    pub fn display_name(&self) -> String {
        self.file_path
            .file_name()
            .map(|n| n.to_string_lossy().into_owned())
            .unwrap_or_else(|| self.file_path.to_string_lossy().into_owned())
    }

    pub fn len_chars(&self) -> usize {
        self.rope.len_chars()
    }

    pub fn line_count(&self) -> usize {
        self.rope.len_lines().max(1)
    }

    /// Returns `(start_char_idx, end_char_idx_excluding_newline)` for `line_idx`.
    pub fn line_char_range(&self, line_idx: usize) -> (usize, usize) {
        if line_idx >= self.rope.len_lines() {
            let end = self.rope.len_chars();
            return (end, end);
        }
        let start = self.rope.line_to_char(line_idx);
        let raw_len = self.rope.line(line_idx).len_chars();
        let line = self.rope.line(line_idx);
        let mut trim = 0usize;
        if raw_len > 0 && line.char(raw_len - 1) == '\n' {
            trim += 1;
        }
        if raw_len > trim && line.char(raw_len - trim - 1) == '\r' {
            trim += 1;
        }
        (start, start + raw_len.saturating_sub(trim))
    }

    /// Returns line text without trailing `\n` or `\r`.
    pub fn line_str(&self, line_idx: usize) -> String {
        if line_idx >= self.rope.len_lines() {
            return String::new();
        }
        let s = self.rope.line(line_idx).to_string();
        s.trim_end_matches(&['\r', '\n'][..]).to_string()
    }

    pub fn text(&self) -> String {
        self.rope.to_string()
    }

    /// Returns `(line_idx, char_col)` (0-based) for `self.cursor`.
    pub fn cursor_line_col(&self) -> (usize, usize) {
        let pos = self.cursor.min(self.rope.len_chars());
        let line = self.rope.char_to_line(pos);
        let line_start = self.rope.line_to_char(line);
        (line, pos.saturating_sub(line_start))
    }

    /// Returns the visual monospace column for `(line_idx, char_col)` expanding tabs.
    pub fn line_visual_col(&self, line_idx: usize, char_col: usize, tab_size: usize) -> usize {
        let tab_w = tab_size.max(1);
        let line = self.line_str(line_idx);
        let mut vis = 0usize;
        for ch in line.chars().take(char_col) {
            if ch == '\t' {
                vis += tab_w - (vis % tab_w);
            } else {
                vis += 1;
            }
        }
        vis
    }

    /// Computes the maximum visual column width across all lines in the document.
    pub fn max_visual_line_width(&self, tab_size: usize) -> usize {
        let tab_w = tab_size.max(1);
        let mut max_w = 0usize;
        let count = self.rope.len_lines();
        for i in 0..count {
            let line = self.rope.line(i);
            let mut vis = 0usize;
            for ch in line.chars() {
                if ch == '\n' || ch == '\r' {
                    break;
                }
                if ch == '\t' {
                    vis += tab_w - (vis % tab_w);
                } else {
                    vis += 1;
                }
            }
            if vis > max_w {
                max_w = vis;
            }
        }
        max_w
    }

    /// Places the cursor at `(line_idx, col)` clamped to valid document bounds.
    pub fn set_cursor_line_col(&mut self, line_idx: usize, col: usize, extend_selection: bool) {
        let line = line_idx.min(self.line_count().saturating_sub(1));
        let (line_start, line_end) = self.line_char_range(line);
        let line_len = line_end.saturating_sub(line_start);
        let next = line_start + col.min(line_len);
        self.desired_col = None;
        self.extra_ranges.clear();
        self.move_cursor_to(next, extend_selection);
    }

    fn move_cursor_to(&mut self, next: usize, extend_selection: bool) {
        let clamped = next.min(self.rope.len_chars());
        if extend_selection {
            if self.anchor.is_none() {
                self.anchor = Some(self.cursor);
            }
        } else {
            self.anchor = None;
        }
        self.cursor = clamped;
    }

    /// Clears secondary multi-selection ranges while keeping the primary cursor/selection.
    pub fn clear_extra_selections(&mut self) {
        self.extra_ranges.clear();
    }

    /// Returns all active non-empty selection ranges (primary + secondary) sorted by start offset.
    pub fn all_selection_ranges(&self) -> Vec<(usize, usize)> {
        let mut out: Vec<(usize, usize)> = self
            .extra_ranges
            .iter()
            .copied()
            .filter(|&(s, e)| e > s)
            .collect();
        if let Some(p) = self.selection_range() {
            out.push(p);
        }
        out.sort_unstable_by_key(|&(s, e)| (s, e));
        out.dedup();
        out
    }

    /// Returns all active caret positions (primary + every secondary cursor/selection end).
    pub fn all_cursor_positions(&self) -> Vec<usize> {
        let mut out: Vec<usize> = self.extra_ranges.iter().map(|&(_, e)| e).collect();
        out.push(self.cursor);
        out.sort_unstable();
        out.dedup();
        out
    }

    /// Returns true if any active cursor (primary or secondary) has a non-empty selection.
    pub fn has_any_selection(&self) -> bool {
        self.selection_range().is_some() || self.extra_ranges.iter().any(|&(s, e)| e > s)
    }

    /// Number of active cursors (primary + secondary).
    pub fn cursor_count(&self) -> usize {
        self.all_cursor_positions().len()
    }

    /// Number of selected occurrences (1 when only primary selection exists).
    pub fn occurrence_count(&self) -> usize {
        self.all_selection_ranges().len()
    }

    /// Applies a transformed list of `(is_primary, start, end)` cursors back to `self`,
    /// deduplicating colliding cursors.
    fn apply_multi_cursors(&mut self, mut items: Vec<(bool, usize, usize)>) {
        let max_len = self.rope.len_chars();
        for item in &mut items {
            item.1 = item.1.min(max_len);
            item.2 = item.2.min(max_len);
        }
        let primary = items
            .iter()
            .find(|i| i.0)
            .copied()
            .unwrap_or((true, self.cursor.min(max_len), self.cursor.min(max_len)));
        let (ps, pe) = (primary.1.min(primary.2), primary.1.max(primary.2));
        if ps == pe {
            self.anchor = None;
            self.cursor = pe;
        } else {
            self.anchor = Some(primary.1);
            self.cursor = primary.2;
        }
        let mut extras: Vec<(usize, usize)> = items
            .into_iter()
            .filter(|i| !i.0)
            .map(|(_, a, b)| (a.min(b), a.max(b)))
            .collect();
        extras.sort_unstable();
        extras.dedup();
        extras.retain(|&(s, e)| !(s == ps && e == pe));
        self.extra_ranges = extras;
    }

    fn collect_multi_cursors(&self) -> Vec<(bool, usize, usize)> {
        let mut items = Vec::with_capacity(self.extra_ranges.len() + 1);
        let (pa, pc) = match self.anchor {
            Some(a) if a != self.cursor => (a, self.cursor),
            _ => (self.cursor, self.cursor),
        };
        items.push((true, pa, pc));
        for &(s, e) in &self.extra_ranges {
            items.push((false, s, e));
        }
        items
    }

    /// Total number of characters across all active selection ranges.
    pub fn total_selected_chars(&self) -> usize {
        self.all_selection_ranges()
            .into_iter()
            .map(|(s, e)| e.saturating_sub(s))
            .sum()
    }

    pub fn selection_range(&self) -> Option<(usize, usize)> {
        let a = self.anchor?;
        if a == self.cursor {
            None
        } else {
            Some((a.min(self.cursor), a.max(self.cursor)))
        }
    }

    pub fn selected_text(&self) -> String {
        if let Some((start, end)) = self.selection_range() {
            self.rope.slice(start..end).to_string()
        } else {
            String::new()
        }
    }

    pub fn select_all(&mut self) {
        self.extra_ranges.clear();
        self.anchor = Some(0);
        self.cursor = self.rope.len_chars();
        self.desired_col = None;
    }

    /// Selects the word (identifier or punctuation run) around `(line_idx, col)`.
    pub fn select_word_at(&mut self, line_idx: usize, col: usize) {
        self.extra_ranges.clear();
        let line = line_idx.min(self.line_count().saturating_sub(1));
        let (line_start, line_end) = self.line_char_range(line);
        let line_len = line_end.saturating_sub(line_start);
        if line_len == 0 {
            self.anchor = None;
            self.cursor = line_start;
            return;
        }
        let idx = col.min(line_len.saturating_sub(1));
        let cls = classify_word_char(self.rope.char(line_start + idx));
        let mut s = idx;
        while s > 0 && classify_word_char(self.rope.char(line_start + s - 1)) == cls {
            s -= 1;
        }
        let mut e = idx + 1;
        while e < line_len && classify_word_char(self.rope.char(line_start + e)) == cls {
            e += 1;
        }
        self.anchor = Some(line_start + s);
        self.cursor = line_start + e;
        self.desired_col = None;
    }

    /// VSCode `Ctrl+D`: if nothing is selected, selects the word under the cursor.
    /// Otherwise finds the next occurrence of the selected text (wrapping around)
    /// and adds it to the active multi-selection set. Returns the line to scroll to.
    pub fn select_next_occurrence(&mut self) -> Option<usize> {
        let Some((cur_s, cur_e)) = self.selection_range() else {
            let (line, col) = self.cursor_line_col();
            let line_text = self.line_str(line);
            let line_len = line_text.chars().count();
            if line_len == 0 {
                return None;
            }
            // Prefer the character at `col`, or `col - 1` if sitting at the end of a word.
            let probe = if col < line_len
                && classify_word_char(line_text.chars().nth(col).unwrap()) == WordClass::Ident
            {
                col
            } else if col > 0 {
                col - 1
            } else {
                0
            };
            self.select_word_at(line, probe);
            return Some(self.cursor_line_col().0);
        };

        let needle = self.rope.slice(cur_s..cur_e).to_string();
        if needle.is_empty() {
            return None;
        }
        let matches = find_all_occurrences(&self.rope.to_string(), &needle, true, false);
        if matches.len() <= 1 {
            return Some(self.rope.char_to_line(cur_s));
        }

        let mut selected = self.extra_ranges.clone();
        selected.push((cur_s, cur_e));

        // Search forward from `cur_e`, then wrap around from 0.
        let next_match = matches
            .iter()
            .copied()
            .find(|&(ms, me)| ms >= cur_e && !selected.contains(&(ms, me)))
            .or_else(|| {
                matches
                    .iter()
                    .copied()
                    .find(|&(ms, me)| !selected.contains(&(ms, me)))
            });

        if let Some((ns, ne)) = next_match {
            if !self.extra_ranges.contains(&(cur_s, cur_e)) {
                self.extra_ranges.push((cur_s, cur_e));
            }
            self.anchor = Some(ns);
            self.cursor = ne;
            self.desired_col = None;
            return Some(self.rope.char_to_line(ns));
        }
        None
    }

    /// VSCode `Ctrl+Shift+L`: selects all occurrences of the current selection (or word at cursor).
    pub fn select_all_occurrences(&mut self) -> usize {
        if self.selection_range().is_none() {
            let (line, col) = self.cursor_line_col();
            self.select_word_at(line, col);
        }
        let Some((cur_s, cur_e)) = self.selection_range() else {
            return 0;
        };
        let needle = self.rope.slice(cur_s..cur_e).to_string();
        if needle.is_empty() {
            return 0;
        }
        let matches = find_all_occurrences(&self.rope.to_string(), &needle, true, false);
        self.extra_ranges.clear();
        for (ms, me) in &matches {
            if (*ms, *me) != (cur_s, cur_e) {
                self.extra_ranges.push((*ms, *me));
            }
        }
        matches.len()
    }

    /// Selects the entire line `line_idx` (including its trailing newline if present).
    pub fn select_line(&mut self, line_idx: usize, extend: bool) {
        self.extra_ranges.clear();
        let line = line_idx.min(self.line_count().saturating_sub(1));
        let line_start = self.rope.line_to_char(line);
        let line_end_with_nl = (line_start + self.rope.line(line).len_chars()).min(self.rope.len_chars());
        if extend {
            if self.anchor.is_none() {
                let cur_line = self.cursor_line_col().0;
                self.anchor = Some(self.rope.line_to_char(cur_line));
            }
            self.cursor = line_end_with_nl;
        } else {
            self.anchor = Some(line_start);
            self.cursor = line_end_with_nl;
        }
        self.desired_col = None;
    }

    /// Computes the previous word boundary strictly before `pos` (VS Code / Zed semantics).
    pub fn prev_word_boundary(&self, pos: usize) -> usize {
        let mut i = pos.min(self.rope.len_chars());
        if i == 0 {
            return 0;
        }
        // Step back over a newline cleanly first.
        if self.rope.char(i - 1) == '\n' {
            i -= 1;
            if i > 0 && self.rope.char(i - 1) == '\r' {
                i -= 1;
            }
            return i;
        }
        // Skip horizontal whitespace.
        while i > 0 {
            let ch = self.rope.char(i - 1);
            if ch == '\n' || !ch.is_whitespace() {
                break;
            }
            i -= 1;
        }
        if i == 0 || self.rope.char(i - 1) == '\n' {
            return i;
        }
        // Skip contiguous run of the same class (Ident or Punct).
        let cls = classify_word_char(self.rope.char(i - 1));
        while i > 0 {
            let ch = self.rope.char(i - 1);
            if ch == '\n' || classify_word_char(ch) != cls {
                break;
            }
            i -= 1;
        }
        i
    }

    /// Computes the next word boundary strictly after `pos` (VS Code / Zed semantics).
    pub fn next_word_boundary(&self, pos: usize) -> usize {
        let len = self.rope.len_chars();
        let mut i = pos.min(len);
        if i >= len {
            return len;
        }
        // Step over newline cleanly first.
        if self.rope.char(i) == '\n' {
            return i + 1;
        }
        let first_cls = classify_word_char(self.rope.char(i));
        if first_cls != WordClass::Whitespace {
            // Advance across the current word/punctuation run.
            while i < len {
                let ch = self.rope.char(i);
                if ch == '\n' || classify_word_char(ch) != first_cls {
                    break;
                }
                i += 1;
            }
        }
        // Consume any trailing horizontal whitespace up to the start of the next word.
        while i < len {
            let ch = self.rope.char(i);
            if ch == '\n' || !ch.is_whitespace() {
                break;
            }
            i += 1;
        }
        i
    }

    pub fn move_word_left(&mut self, extend: bool) {
        if !self.extra_ranges.is_empty() {
            let mut items = self.collect_multi_cursors();
            for item in &mut items {
                let next = self.prev_word_boundary(item.2);
                if extend {
                    item.2 = next;
                } else {
                    item.1 = next;
                    item.2 = next;
                }
            }
            self.desired_col = None;
            self.apply_multi_cursors(items);
            return;
        }
        let next = self.prev_word_boundary(self.cursor);
        self.desired_col = None;
        self.move_cursor_to(next, extend);
    }

    pub fn move_word_right(&mut self, extend: bool) {
        if !self.extra_ranges.is_empty() {
            let mut items = self.collect_multi_cursors();
            for item in &mut items {
                let next = self.next_word_boundary(item.2);
                if extend {
                    item.2 = next;
                } else {
                    item.1 = next;
                    item.2 = next;
                }
            }
            self.desired_col = None;
            self.apply_multi_cursors(items);
            return;
        }
        let next = self.next_word_boundary(self.cursor);
        self.desired_col = None;
        self.move_cursor_to(next, extend);
    }

    pub fn delete_word_backward(&mut self) {
        if self.has_any_selection() {
            let _ = self.delete_selection();
            return;
        }
        if !self.extra_ranges.is_empty() {
            let mut items = self.collect_multi_cursors();
            items.sort_unstable_by_key(|i| i.2);
            self.push_undo();
            let mut delta: isize = 0;
            for item in &mut items {
                let cur = (item.2 as isize + delta).max(0) as usize;
                let start = self.prev_word_boundary(cur);
                if cur > start {
                    self.rope.remove(start..cur);
                    delta -= (cur - start) as isize;
                }
                item.1 = start;
                item.2 = start;
            }
            self.apply_multi_cursors(items);
            self.desired_col = None;
            self.dirty = true;
            self.recompute_find_matches();
            return;
        }
        if self.cursor == 0 {
            return;
        }
        let start = self.prev_word_boundary(self.cursor);
        if start == self.cursor {
            return;
        }
        self.push_undo();
        self.rope.remove(start..self.cursor);
        self.cursor = start;
        self.anchor = None;
        self.desired_col = None;
        self.dirty = true;
        self.recompute_find_matches();
    }

    pub fn delete_word_forward(&mut self) {
        if self.has_any_selection() {
            let _ = self.delete_selection();
            return;
        }
        if !self.extra_ranges.is_empty() {
            let mut items = self.collect_multi_cursors();
            items.sort_unstable_by_key(|i| i.2);
            self.push_undo();
            let mut delta: isize = 0;
            for item in &mut items {
                let cur = (item.2 as isize + delta).max(0) as usize;
                let end = self.next_word_boundary(cur);
                if end > cur {
                    self.rope.remove(cur..end);
                    delta -= (end - cur) as isize;
                }
                item.1 = cur;
                item.2 = cur;
            }
            self.apply_multi_cursors(items);
            self.desired_col = None;
            self.dirty = true;
            self.recompute_find_matches();
            return;
        }
        if self.cursor >= self.rope.len_chars() {
            return;
        }
        let end = self.next_word_boundary(self.cursor);
        if end == self.cursor {
            return;
        }
        self.push_undo();
        self.rope.remove(self.cursor..end);
        self.anchor = None;
        self.desired_col = None;
        self.dirty = true;
        self.recompute_find_matches();
    }

    fn push_undo(&mut self) {
        if self.undo_stack.len() >= MAX_UNDO_STEPS {
            self.undo_stack.remove(0);
        }
        self.undo_stack.push(EditSnapshot {
            text: self.rope.clone(),
            cursor: self.cursor,
            anchor: self.anchor,
        });
        self.redo_stack.clear();
    }

    fn remove_selection_inner(&mut self) -> bool {
        if let Some((start, end)) = self.selection_range() {
            self.rope.remove(start..end);
            self.cursor = start;
            self.anchor = None;
            true
        } else {
            false
        }
    }

    pub fn delete_selection(&mut self) -> bool {
        if !self.has_any_selection() {
            return false;
        }
        self.push_undo();
        if !self.extra_ranges.is_empty() {
            let mut items = self.collect_multi_cursors();
            items.sort_unstable_by_key(|i| (i.1.min(i.2), i.1.max(i.2)));
            let mut delta: isize = 0;
            for item in &mut items {
                let s = (item.1.min(item.2) as isize + delta).max(0) as usize;
                let e = (item.1.max(item.2) as isize + delta).max(0) as usize;
                let s = s.min(self.rope.len_chars());
                let e = e.min(self.rope.len_chars());
                if e > s {
                    self.rope.remove(s..e);
                    delta -= (e - s) as isize;
                }
                item.1 = s;
                item.2 = s;
            }
            self.apply_multi_cursors(items);
        } else {
            self.remove_selection_inner();
        }
        self.desired_col = None;
        self.dirty = true;
        self.recompute_find_matches();
        true
    }

    pub fn insert_str(&mut self, text: &str) {
        if text.is_empty() {
            return;
        }
        let norm = text.replace("\r\n", "\n");
        let norm_chars = norm.chars().count();
        self.push_undo();
        if !self.extra_ranges.is_empty() {
            let mut items = self.collect_multi_cursors();
            items.sort_unstable_by_key(|i| (i.1.min(i.2), i.1.max(i.2)));
            let mut delta: isize = 0;
            for item in &mut items {
                let rs = (item.1.min(item.2) as isize + delta).max(0) as usize;
                let re = (item.1.max(item.2) as isize + delta).max(0) as usize;
                let rs = rs.min(self.rope.len_chars());
                let re = re.min(self.rope.len_chars());
                if re > rs {
                    self.rope.remove(rs..re);
                }
                self.rope.insert(rs, &norm);
                let next_pos = rs + norm_chars;
                item.1 = next_pos;
                item.2 = next_pos;
                delta += norm_chars as isize - (re as isize - rs as isize);
            }
            self.apply_multi_cursors(items);
        } else {
            self.remove_selection_inner();
            let insert_at = self.cursor.min(self.rope.len_chars());
            self.rope.insert(insert_at, &norm);
            self.cursor = insert_at + norm_chars;
        }
        self.desired_col = None;
        self.dirty = true;
        self.recompute_find_matches();
    }

    /// Inserts a typed character with IDE auto-close brackets/quotes, selection wrapping,
    /// and closing-delimiter skip-over.
    pub fn insert_char_smart(&mut self, text: &str) {
        if !self.extra_ranges.is_empty() || text.chars().count() != 1 {
            self.insert_str(text);
            return;
        }
        let ch = text.chars().next().unwrap();
        let closing = match ch {
            '(' => Some(')'),
            '{' => Some('}'),
            '[' => Some(']'),
            '"' => Some('"'),
            '\'' => Some('\''),
            _ => None,
        };

        // Skip over an existing closing delimiter when typing it right before it.
        if matches!(ch, ')' | '}' | ']' | '"' | '\'') && self.selection_range().is_none() {
            if self.cursor < self.rope.len_chars() && self.rope.char(self.cursor) == ch {
                self.cursor += 1;
                self.desired_col = None;
                return;
            }
        }

        if let Some(close_ch) = closing {
            if let Some((start, end)) = self.selection_range() {
                self.push_undo();
                let selected = self.rope.slice(start..end).to_string();
                let wrapped = format!("{ch}{selected}{close_ch}");
                self.rope.remove(start..end);
                self.rope.insert(start, &wrapped);
                self.anchor = Some(start + 1);
                self.cursor = start + 1 + selected.chars().count();
                self.desired_col = None;
                self.dirty = true;
                self.recompute_find_matches();
                return;
            }
            let next_allows_pair = if self.cursor >= self.rope.len_chars() {
                true
            } else {
                let next = self.rope.char(self.cursor);
                next.is_whitespace() || matches!(next, ')' | '}' | ']' | ',' | ';' | ':')
            };
            if next_allows_pair {
                self.push_undo();
                let pair = format!("{ch}{close_ch}");
                self.rope.insert(self.cursor, &pair);
                self.cursor += 1;
                self.desired_col = None;
                self.dirty = true;
                self.recompute_find_matches();
                return;
            }
        }

        self.insert_str(text);
    }

    /// Inserts a newline while preserving the current line's leading whitespace
    /// (plus one extra 4-space indent after `{` in C# or block openers in Lua).
    pub fn insert_newline_auto_indent(&mut self) {
        self.push_undo();
        self.remove_selection_inner();
        let (line_idx, col) = self.cursor_line_col();
        let line = self.line_str(line_idx);
        let mut indent: String = line
            .chars()
            .take_while(|ch| *ch == ' ' || *ch == '\t')
            .collect();
        let before: String = line.chars().take(col).collect();
        let after: String = line.chars().skip(col).collect();
        let trimmed = before.trim_end();
        let open_block = (self.language == CodeLanguage::CSharp && trimmed.ends_with('{'))
            || (self.language == CodeLanguage::Lua
                && (trimmed.ends_with("then")
                    || trimmed.ends_with("do")
                    || trimmed.ends_with("else")
                    || trimmed.ends_with("function()")));
        let insert_at = self.cursor.min(self.rope.len_chars());
        if open_block && after.trim_start().starts_with('}') {
            let inner = format!("\n{indent}    \n{indent}");
            self.rope.insert(insert_at, &inner);
            self.cursor = insert_at + 1 + indent.chars().count() + 4;
        } else {
            if open_block {
                indent.push_str("    ");
            }
            let insert = format!("\n{indent}");
            self.rope.insert(insert_at, &insert);
            self.cursor = insert_at + insert.chars().count();
        }
        self.desired_col = None;
        self.dirty = true;
        self.recompute_find_matches();
    }

    pub fn backspace(&mut self) {
        if self.has_any_selection() {
            let _ = self.delete_selection();
            return;
        }
        if !self.extra_ranges.is_empty() {
            let mut items = self.collect_multi_cursors();
            items.sort_unstable_by_key(|i| i.2);
            self.push_undo();
            let mut delta: isize = 0;
            for item in &mut items {
                let cur = (item.2 as isize + delta).max(0) as usize;
                if cur > 0 {
                    self.rope.remove((cur - 1)..cur);
                    delta -= 1;
                    item.1 = cur - 1;
                    item.2 = cur - 1;
                } else {
                    item.1 = 0;
                    item.2 = 0;
                }
            }
            self.apply_multi_cursors(items);
            self.desired_col = None;
            self.dirty = true;
            self.recompute_find_matches();
            return;
        }
        if self.cursor == 0 {
            return;
        }
        // Delete both halves of an empty auto-closed pair `()`, `{}`, `[]`, `""`, `''`.
        let prev = self.rope.char(self.cursor - 1);
        let remove_pair = self.cursor < self.rope.len_chars()
            && matches!(
                (prev, self.rope.char(self.cursor)),
                ('(', ')') | ('{', '}') | ('[', ']') | ('"', '"') | ('\'', '\'')
            );
        self.push_undo();
        let remove_start = self.cursor - 1;
        let remove_end = if remove_pair {
            self.cursor + 1
        } else {
            self.cursor
        };
        self.rope.remove(remove_start..remove_end);
        self.cursor = remove_start;
        self.desired_col = None;
        self.dirty = true;
        self.recompute_find_matches();
    }

    pub fn delete_forward(&mut self) {
        if self.has_any_selection() {
            let _ = self.delete_selection();
            return;
        }
        if !self.extra_ranges.is_empty() {
            let mut items = self.collect_multi_cursors();
            items.sort_unstable_by_key(|i| i.2);
            self.push_undo();
            let mut delta: isize = 0;
            for item in &mut items {
                let cur = (item.2 as isize + delta).max(0) as usize;
                if cur < self.rope.len_chars() {
                    self.rope.remove(cur..(cur + 1));
                    delta -= 1;
                }
                item.1 = cur;
                item.2 = cur;
            }
            self.apply_multi_cursors(items);
            self.desired_col = None;
            self.dirty = true;
            self.recompute_find_matches();
            return;
        }
        if self.cursor >= self.rope.len_chars() {
            return;
        }
        self.push_undo();
        self.rope.remove(self.cursor..(self.cursor + 1));
        self.desired_col = None;
        self.dirty = true;
        self.recompute_find_matches();
    }

    fn selected_line_span(&self) -> (usize, usize) {
        if let Some((s, e)) = self.selection_range() {
            let l0 = self.rope.char_to_line(s);
            let mut l1 = self.rope.char_to_line(e);
            if e > s && self.rope.line_to_char(l1) == e {
                l1 = l1.saturating_sub(1);
            }
            (l0, l1)
        } else {
            let l = self.cursor_line_col().0;
            (l, l)
        }
    }

    /// Toggles line comments (`// ` in C#, `-- ` in Lua) across the active/selected lines.
    pub fn toggle_line_comment(&mut self) {
        let Some(prefix) = self.language.line_comment_prefix() else {
            return;
        };
        let (start_line, end_line) = self.selected_line_span();
        let mut all_commented = true;
        let mut any_non_empty = false;
        for line_idx in start_line..=end_line {
            let text = self.line_str(line_idx);
            let trimmed = text.trim_start();
            if !trimmed.is_empty() {
                any_non_empty = true;
                if !trimmed.starts_with(prefix) {
                    all_commented = false;
                    break;
                }
            }
        }
        if !any_non_empty {
            return;
        }
        let prefix_with_space = format!("{prefix} ");
        self.push_undo();
        for line_idx in (start_line..=end_line).rev() {
            let line_start = self.rope.line_to_char(line_idx);
            let text = self.line_str(line_idx);
            let indent_chars = text.chars().take_while(|c| *c == ' ' || *c == '\t').count();
            let rest: String = text.chars().skip(indent_chars).collect();
            if rest.is_empty() {
                continue;
            }
            let edit_pos = line_start + indent_chars;
            if all_commented {
                let remove_n = if rest.starts_with(&prefix_with_space) {
                    prefix_with_space.chars().count()
                } else if rest.starts_with(prefix) {
                    prefix.chars().count()
                } else {
                    0
                };
                if remove_n > 0 {
                    self.rope.remove(edit_pos..(edit_pos + remove_n));
                    if self.cursor > edit_pos {
                        self.cursor = self.cursor.saturating_sub(remove_n);
                    }
                    if let Some(a) = self.anchor.as_mut() {
                        if *a > edit_pos {
                            *a = a.saturating_sub(remove_n);
                        }
                    }
                }
            } else {
                let insert_n = prefix_with_space.chars().count();
                self.rope.insert(edit_pos, &prefix_with_space);
                if self.cursor >= edit_pos {
                    self.cursor += insert_n;
                }
                if let Some(a) = self.anchor.as_mut() {
                    if *a >= edit_pos {
                        *a += insert_n;
                    }
                }
            }
        }
        self.desired_col = None;
        self.dirty = true;
        self.recompute_find_matches();
    }

    /// Moves the active line or selected line range up (`delta < 0`) or down (`delta > 0`).
    pub fn move_lines_vertical(&mut self, delta: isize) {
        let (start_line, end_line) = self.selected_line_span();
        let count = self.line_count();
        if (delta < 0 && start_line == 0) || (delta > 0 && end_line + 1 >= count) {
            return;
        }
        let mut lines: Vec<String> = (0..count).map(|i| self.line_str(i)).collect();
        let had_trailing_nl = self.rope.len_chars() > 0
            && self.rope.char(self.rope.len_chars() - 1) == '\n';
        let (_, cur_col) = self.cursor_line_col();
        let cur_line = self.cursor_line_col().0;

        let new_line_idx = if delta < 0 {
            let prev = lines.remove(start_line - 1);
            lines.insert(end_line, prev);
            cur_line - 1
        } else {
            let next = lines.remove(end_line + 1);
            lines.insert(start_line, next);
            cur_line + 1
        };

        self.push_undo();
        let mut joined = lines.join("\n");
        if had_trailing_nl && !joined.ends_with('\n') {
            joined.push('\n');
        }
        self.rope = Rope::from_str(&joined);
        let new_line_start = self.rope.line_to_char(new_line_idx);
        let new_line_len = self.line_str(new_line_idx).chars().count();
        if self.selection_range().is_some() {
            let new_start = if delta < 0 {
                start_line - 1
            } else {
                start_line + 1
            };
            let new_end = if delta < 0 {
                end_line - 1
            } else {
                end_line + 1
            };
            self.anchor = Some(self.rope.line_to_char(new_start));
            let (_, e) = self.line_char_range(new_end);
            self.cursor = e;
        } else {
            self.anchor = None;
            self.cursor = new_line_start + cur_col.min(new_line_len);
        }
        self.desired_col = None;
        self.dirty = true;
        self.recompute_find_matches();
    }

    /// Duplicates the current line or selected line block above (`up = true`,
    /// `Alt+Shift+Up`) or below (`up = false`, `Alt+Shift+Down`) like VSCode.
    pub fn duplicate_lines_vertical(&mut self, up: bool) {
        let (start_line, end_line) = self.selected_line_span();
        let block: String = (start_line..=end_line)
            .map(|i| self.line_str(i))
            .collect::<Vec<_>>()
            .join("\n");
        self.push_undo();
        if up {
            let start_pos = self.rope.line_to_char(start_line);
            let insert = format!("{block}\n");
            self.rope.insert(start_pos, &insert);
            // Keep cursor/selection on the upper duplicate (VSCode behavior).
        } else {
            let (_, end_pos) = self.line_char_range(end_line);
            let insert = format!("\n{block}");
            self.rope.insert(end_pos, &insert);
            let added = insert.chars().count();
            self.cursor += added;
            if let Some(a) = self.anchor.as_mut() {
                *a += added;
            }
        }
        self.desired_col = None;
        self.dirty = true;
        self.recompute_find_matches();
    }

    /// Duplicates the current line or selected line block immediately below.
    pub fn duplicate_line(&mut self) {
        self.duplicate_lines_vertical(false);
    }

    /// VSCode `Ctrl+Enter`: inserts a blank indented line below the current line.
    pub fn insert_line_below(&mut self) {
        let cur_line = self.cursor_line_col().0;
        let text = self.line_str(cur_line);
        let indent: String = text.chars().take_while(|c| *c == ' ' || *c == '\t').collect();
        let (_, end_pos) = self.line_char_range(cur_line);
        let insert = format!("\n{indent}");
        self.push_undo();
        self.rope.insert(end_pos, &insert);
        self.anchor = None;
        self.extra_ranges.clear();
        self.cursor = end_pos + insert.chars().count();
        self.desired_col = None;
        self.dirty = true;
        self.recompute_find_matches();
    }

    /// VSCode `Ctrl+Shift+Enter`: inserts a blank indented line above the current line.
    pub fn insert_line_above(&mut self) {
        let cur_line = self.cursor_line_col().0;
        let text = self.line_str(cur_line);
        let indent: String = text.chars().take_while(|c| *c == ' ' || *c == '\t').collect();
        let start_pos = self.rope.line_to_char(cur_line);
        let insert = format!("{indent}\n");
        self.push_undo();
        self.rope.insert(start_pos, &insert);
        self.anchor = None;
        self.extra_ranges.clear();
        self.cursor = start_pos + indent.chars().count();
        self.desired_col = None;
        self.dirty = true;
        self.recompute_find_matches();
    }

    /// Deletes the current line or selected line block.
    pub fn delete_lines(&mut self) {
        let (start_line, end_line) = self.selected_line_span();
        let count = self.line_count();
        self.push_undo();
        let (rm_start, rm_end) = if end_line + 1 < count {
            // Middle or first line(s): remove the line content plus its own trailing newline,
            // preserving the previous line's newline so adjacent lines never merge.
            let s = self.rope.line_to_char(start_line);
            let e = (self.rope.line_to_char(end_line) + self.rope.line(end_line).len_chars())
                .min(self.rope.len_chars());
            (s, e)
        } else if start_line > 0 {
            // Last line(s): remove the preceding newline through EOF.
            let s = self.line_char_range(start_line - 1).1;
            let e = self.rope.len_chars();
            (s, e)
        } else {
            (0, self.rope.len_chars())
        };
        if rm_end > rm_start {
            self.rope.remove(rm_start..rm_end);
        }
        self.anchor = None;
        self.extra_ranges.clear();
        self.cursor = self
            .rope
            .line_to_char(start_line.min(self.line_count().saturating_sub(1)))
            .min(self.rope.len_chars());
        self.desired_col = None;
        self.dirty = true;
        self.recompute_find_matches();
    }

    pub fn indent_selection_or_tab(&mut self, dedent: bool) {
        if !dedent && self.selection_range().is_none() {
            self.insert_str("    ");
            return;
        }
        let (start_line, end_line) = self.selected_line_span();
        self.push_undo();
        for line_idx in (start_line..=end_line).rev() {
            let line_start = self.rope.line_to_char(line_idx);
            if dedent {
                let text = self.line_str(line_idx);
                let remove_n = if text.starts_with("    ") {
                    4
                } else if text.starts_with('\t') {
                    1
                } else {
                    text.chars().take_while(|c| *c == ' ').take(4).count()
                };
                if remove_n > 0 {
                    self.rope.remove(line_start..(line_start + remove_n));
                    if self.cursor > line_start {
                        self.cursor = self.cursor.saturating_sub(remove_n);
                    }
                    if let Some(a) = self.anchor.as_mut() {
                        if *a > line_start {
                            *a = a.saturating_sub(remove_n);
                        }
                    }
                }
            } else {
                self.rope.insert(line_start, "    ");
                if self.cursor >= line_start {
                    self.cursor += 4;
                }
                if let Some(a) = self.anchor.as_mut() {
                    if *a >= line_start {
                        *a += 4;
                    }
                }
            }
        }
        self.desired_col = None;
        self.dirty = true;
        self.recompute_find_matches();
    }

    pub fn move_horizontal(&mut self, delta: isize, extend: bool) {
        if !self.extra_ranges.is_empty() {
            let mut items = self.collect_multi_cursors();
            let max_len = self.rope.len_chars();
            for item in &mut items {
                if !extend && item.1 != item.2 {
                    let pos = if delta < 0 {
                        item.1.min(item.2)
                    } else {
                        item.1.max(item.2)
                    };
                    item.1 = pos;
                    item.2 = pos;
                } else {
                    let next = if delta < 0 {
                        item.2.saturating_sub(delta.unsigned_abs())
                    } else {
                        item.2.saturating_add(delta as usize).min(max_len)
                    };
                    if extend {
                        item.2 = next;
                    } else {
                        item.1 = next;
                        item.2 = next;
                    }
                }
            }
            self.desired_col = None;
            self.apply_multi_cursors(items);
            return;
        }
        // When collapsing a selection with Left/Right (without Shift), jump to the
        // selection start/end like standard editors.
        if !extend {
            if let Some((s, e)) = self.selection_range() {
                self.anchor = None;
                self.cursor = if delta < 0 { s } else { e };
                self.desired_col = None;
                return;
            }
        }
        let next = if delta < 0 {
            self.cursor.saturating_sub(delta.unsigned_abs())
        } else {
            self.cursor.saturating_add(delta as usize)
        };
        self.desired_col = None;
        self.move_cursor_to(next, extend);
    }

    pub fn move_vertical(&mut self, delta: isize, extend: bool) {
        if !self.extra_ranges.is_empty() {
            let mut items = self.collect_multi_cursors();
            let max_line = self.line_count().saturating_sub(1);
            for item in &mut items {
                let pos = item.2.min(self.rope.len_chars());
                let line = self.rope.char_to_line(pos);
                let col = pos.saturating_sub(self.rope.line_to_char(line));
                let target_line = if delta < 0 {
                    line.saturating_sub(delta.unsigned_abs())
                } else {
                    (line + delta as usize).min(max_line)
                };
                let (ls, le) = self.line_char_range(target_line);
                let next = ls + col.min(le.saturating_sub(ls));
                if extend {
                    item.2 = next;
                } else {
                    item.1 = next;
                    item.2 = next;
                }
            }
            self.desired_col = None;
            self.apply_multi_cursors(items);
            return;
        }
        let (line, col) = self.cursor_line_col();
        let target_col = self.desired_col.unwrap_or(col);
        let target_line = if delta < 0 {
            line.saturating_sub(delta.unsigned_abs())
        } else {
            (line + delta as usize).min(self.line_count().saturating_sub(1))
        };
        let (line_start, line_end) = self.line_char_range(target_line);
        let next = line_start + target_col.min(line_end.saturating_sub(line_start));
        self.move_cursor_to(next, extend);
        self.desired_col = Some(target_col);
    }

    pub fn move_page(&mut self, delta_lines: isize, extend: bool) {
        self.move_vertical(delta_lines, extend);
    }

    /// Smart Home: toggles between first non-whitespace char on the line and column 0.
    pub fn move_home(&mut self, extend: bool) {
        if !self.extra_ranges.is_empty() {
            let mut items = self.collect_multi_cursors();
            for item in &mut items {
                let pos = item.2.min(self.rope.len_chars());
                let line = self.rope.char_to_line(pos);
                let ls = self.rope.line_to_char(line);
                let col = pos.saturating_sub(ls);
                let text = self.line_str(line);
                let first_non_ws = text.chars().take_while(|c| *c == ' ' || *c == '\t').count();
                let target_col = if col == first_non_ws || first_non_ws == 0 {
                    0
                } else {
                    first_non_ws
                };
                let next = ls + target_col;
                if extend {
                    item.2 = next;
                } else {
                    item.1 = next;
                    item.2 = next;
                }
            }
            self.desired_col = None;
            self.apply_multi_cursors(items);
            return;
        }
        let (line, col) = self.cursor_line_col();
        let text = self.line_str(line);
        let first_non_ws = text.chars().take_while(|c| *c == ' ' || *c == '\t').count();
        let target_col = if col == first_non_ws || first_non_ws == 0 {
            0
        } else {
            first_non_ws
        };
        self.set_cursor_line_col(line, target_col, extend);
    }

    pub fn move_end(&mut self, extend: bool) {
        if !self.extra_ranges.is_empty() {
            let mut items = self.collect_multi_cursors();
            for item in &mut items {
                let pos = item.2.min(self.rope.len_chars());
                let line = self.rope.char_to_line(pos);
                let (_, le) = self.line_char_range(line);
                if extend {
                    item.2 = le;
                } else {
                    item.1 = le;
                    item.2 = le;
                }
            }
            self.desired_col = None;
            self.apply_multi_cursors(items);
            return;
        }
        let line = self.cursor_line_col().0;
        let len = self.line_str(line).chars().count();
        self.set_cursor_line_col(line, len, extend);
    }

    pub fn move_doc_start(&mut self, extend: bool) {
        self.desired_col = None;
        self.move_cursor_to(0, extend);
    }

    pub fn move_doc_end(&mut self, extend: bool) {
        self.desired_col = None;
        self.move_cursor_to(self.rope.len_chars(), extend);
    }

    pub fn undo(&mut self) -> bool {
        let Some(prev) = self.undo_stack.pop() else {
            return false;
        };
        self.redo_stack.push(EditSnapshot {
            text: self.rope.clone(),
            cursor: self.cursor,
            anchor: self.anchor,
        });
        self.rope = prev.text;
        self.cursor = prev.cursor.min(self.rope.len_chars());
        self.anchor = prev.anchor.map(|a| a.min(self.rope.len_chars()));
        self.extra_ranges.clear();
        self.desired_col = None;
        self.dirty = true;
        self.recompute_find_matches();
        true
    }

    pub fn redo(&mut self) -> bool {
        let Some(next) = self.redo_stack.pop() else {
            return false;
        };
        self.undo_stack.push(EditSnapshot {
            text: self.rope.clone(),
            cursor: self.cursor,
            anchor: self.anchor,
        });
        self.rope = next.text;
        self.cursor = next.cursor.min(self.rope.len_chars());
        self.anchor = next.anchor.map(|a| a.min(self.rope.len_chars()));
        self.extra_ranges.clear();
        self.desired_col = None;
        self.dirty = true;
        self.recompute_find_matches();
        true
    }

    /// Updates find query and caches all matching `(start_char, end_char)` spans.
    pub fn update_find(&mut self, query: String) {
        self.find_query = query;
        self.active_match = 0;
        self.recompute_find_matches();
    }

    pub fn toggle_find_case_sensitive(&mut self) {
        self.find_case_sensitive = !self.find_case_sensitive;
        self.recompute_find_matches();
    }

    pub fn toggle_find_whole_word(&mut self) {
        self.find_whole_word = !self.find_whole_word;
        self.recompute_find_matches();
    }

    pub fn recompute_find_matches(&mut self) {
        self.find_matches.clear();
        if self.find_query.is_empty() {
            return;
        }
        self.find_matches = find_all_occurrences(
            &self.rope.to_string(),
            &self.find_query,
            self.find_case_sensitive,
            self.find_whole_word,
        );
        if !self.find_matches.is_empty() {
            self.active_match %= self.find_matches.len();
        } else {
            self.active_match = 0;
        }
    }

    /// Replaces the currently active find match with `replacement` and jumps to the next match.
    pub fn replace_current_match(&mut self, replacement: &str) -> Option<usize> {
        if self.find_matches.is_empty() {
            return None;
        }
        let idx = self.active_match.min(self.find_matches.len() - 1);
        let (ms, me) = self.find_matches[idx];
        self.push_undo();
        self.rope.remove(ms..me);
        self.rope.insert(ms, replacement);
        let rep_len = replacement.chars().count();
        self.cursor = ms + rep_len;
        self.anchor = None;
        self.extra_ranges.clear();
        self.desired_col = None;
        self.dirty = true;
        self.recompute_find_matches();
        if self.find_matches.is_empty() {
            return Some(self.rope.char_to_line(self.cursor.min(self.rope.len_chars())));
        }
        self.active_match = idx % self.find_matches.len();
        let (ns, ne) = self.find_matches[self.active_match];
        self.anchor = Some(ns);
        self.cursor = ne;
        Some(self.rope.char_to_line(ns))
    }

    /// Replaces every find match with `replacement` in a single undo step.
    pub fn replace_all_matches(&mut self, replacement: &str) -> usize {
        if self.find_matches.is_empty() {
            return 0;
        }
        let count = self.find_matches.len();
        let matches = self.find_matches.clone();
        self.push_undo();
        for (ms, me) in matches.into_iter().rev() {
            self.rope.remove(ms..me);
            self.rope.insert(ms, replacement);
        }
        self.cursor = self.cursor.min(self.rope.len_chars());
        self.anchor = None;
        self.extra_ranges.clear();
        self.desired_col = None;
        self.dirty = true;
        self.recompute_find_matches();
        count
    }

    /// Jumps to a 1-based line number (VSCode `Ctrl+G`) and returns the 0-based line index.
    pub fn goto_line(&mut self, line_1_based: usize) -> usize {
        let target = line_1_based.saturating_sub(1).min(self.line_count().saturating_sub(1));
        self.set_cursor_line_col(target, 0, false);
        target
    }

    /// Adds a vertical cursor on the line above (`-1`) or below (`+1`) the extreme cursor
    /// at the current/desired column (`Ctrl+Alt+Up/Down`). Returns the new cursor's line index.
    pub fn add_cursor_vertical(&mut self, delta_line: isize) -> usize {
        if delta_line == 0 {
            return self.cursor_line_col().0;
        }
        let max_line = self.line_count().saturating_sub(1);
        let (cur_line, cur_col) = self.cursor_line_col();
        let target_col = self.desired_col.unwrap_or(cur_col);

        let mut extreme_line = cur_line;
        for &(s, e) in &self.extra_ranges {
            let ls = self.rope.char_to_line(s.min(self.rope.len_chars()));
            let le = self.rope.char_to_line(e.min(self.rope.len_chars()));
            if delta_line < 0 {
                extreme_line = extreme_line.min(ls).min(le);
            } else {
                extreme_line = extreme_line.max(ls).max(le);
            }
        }

        let next_line = (extreme_line as isize + delta_line).clamp(0, max_line as isize) as usize;
        if next_line == extreme_line {
            return cur_line;
        }

        let (ls, le) = self.line_char_range(next_line);
        let line_len = le.saturating_sub(ls);
        let new_pos = ls + target_col.min(line_len);

        let prev_entry = match self.anchor {
            Some(a) if a != self.cursor => (a.min(self.cursor), a.max(self.cursor)),
            _ => (self.cursor, self.cursor),
        };
        if !self.extra_ranges.contains(&prev_entry) {
            self.extra_ranges.push(prev_entry);
        }
        self.extra_ranges.retain(|&r| r != (new_pos, new_pos));
        self.extra_ranges.sort_unstable();
        self.extra_ranges.dedup();

        self.anchor = None;
        self.cursor = new_pos;
        self.desired_col = Some(target_col);
        next_line
    }

    /// Jumps cursor to the matching bracket (`Ctrl+Shift+\`) and returns its line index.
    pub fn jump_to_matching_bracket(&mut self) -> Option<usize> {
        let (_, m) = self.cursor_bracket_pair()?;
        self.extra_ranges.clear();
        self.move_cursor_to(m, false);
        self.desired_col = None;
        Some(self.rope.char_to_line(m))
    }

    pub fn jump_to_match(&mut self, previous: bool) -> Option<usize> {
        if self.find_matches.is_empty() {
            return None;
        }
        if previous {
            self.active_match = if self.active_match == 0 {
                self.find_matches.len() - 1
            } else {
                self.active_match - 1
            };
        } else {
            self.active_match = (self.active_match + 1) % self.find_matches.len();
        }
        let (s, e) = self.find_matches[self.active_match];
        self.anchor = Some(s);
        self.cursor = e;
        self.desired_col = None;
        Some(self.rope.char_to_line(s))
    }

    /// Returns `(probe_bracket_idx, matching_bracket_idx)` for the bracket adjacent to `self.cursor`.
    pub fn cursor_bracket_pair(&self) -> Option<(usize, usize)> {
        let len = self.rope.len_chars();
        if len == 0 {
            return None;
        }
        let probe = if self.cursor < len && is_bracket(self.rope.char(self.cursor)) {
            self.cursor
        } else if self.cursor > 0 && is_bracket(self.rope.char(self.cursor - 1)) {
            self.cursor - 1
        } else {
            return None;
        };
        let ch = self.rope.char(probe);
        let (target, dir): (char, isize) = match ch {
            '{' => ('}', 1),
            '(' => (')', 1),
            '[' => (']', 1),
            '}' => ('{', -1),
            ')' => ('(', -1),
            ']' => ('[', -1),
            _ => return None,
        };
        let mut depth = 0i32;
        let mut i = probe as isize;
        while i >= 0 && (i as usize) < len {
            let cur = self.rope.char(i as usize);
            if cur == ch {
                depth += 1;
            } else if cur == target {
                depth -= 1;
                if depth == 0 {
                    return Some((probe, i as usize));
                }
            }
            i += dir;
        }
        None
    }

    /// Finds the matching delimiter character index adjacent to `self.cursor`, if any.
    pub fn matching_bracket_char_idx(&self) -> Option<usize> {
        self.cursor_bracket_pair().map(|(_, m)| m)
    }
}

fn is_bracket(ch: char) -> bool {
    matches!(ch, '{' | '}' | '(' | ')' | '[' | ']')
}

fn is_word_char(ch: char) -> bool {
    ch.is_alphanumeric() || ch == '_'
}

/// Finds all `(start_char, end_char)` occurrences of `query` in `source` respecting
/// case sensitivity and whole-word boundaries.
fn find_all_occurrences(
    source: &str,
    query: &str,
    case_sensitive: bool,
    whole_word: bool,
) -> Vec<(usize, usize)> {
    if query.is_empty() {
        return Vec::new();
    }
    let haystack = if case_sensitive {
        source.to_string()
    } else {
        source.to_ascii_lowercase()
    };
    let needle = if case_sensitive {
        query.to_string()
    } else {
        query.to_ascii_lowercase()
    };
    let needle_chars = needle.chars().count();
    let src_chars: Vec<char> = if whole_word {
        source.chars().collect()
    } else {
        Vec::new()
    };

    let mut out = Vec::new();
    let mut search_from = 0usize;
    while let Some(rel) = haystack[search_from..].find(&needle) {
        let byte_pos = search_from + rel;
        let char_start = haystack[..byte_pos].chars().count();
        let char_end = char_start + needle_chars;
        let word_ok = if whole_word {
            let left_ok = char_start == 0 || !is_word_char(src_chars[char_start - 1]);
            let right_ok = char_end >= src_chars.len() || !is_word_char(src_chars[char_end]);
            left_ok && right_ok
        } else {
            true
        };
        if word_ok {
            out.push((char_start, char_end));
        }
        search_from = byte_pos + needle.len().max(1);
    }
    out
}

fn style_color(hex: u32) -> HighlightStyle {
    HighlightStyle {
        color: Some(c(hex).into()),
        ..Default::default()
    }
}

/// Output of projecting a raw source line into display text + UTF-8-safe highlight
/// ranges + bidirectional char-to-visual column tables (handles whitespace dots & tabs).
pub struct DisplayCodeLine {
    pub text: String,
    pub highlights: Vec<(Range<usize>, HighlightStyle)>,
    /// Length = `raw_char_count + 1`; maps raw char column -> visual monospace column.
    pub char_to_visual_col: Vec<usize>,
    /// Length = `visual_col_count + 1`; maps visual monospace column -> raw char column.
    pub visual_to_char_col: Vec<usize>,
}

/// Computes whether each line starts inside a multi-line block comment (`/* ... */` or `--[[ ... ]]`).
pub fn compute_block_comment_states(language: CodeLanguage, lines: &[String]) -> Vec<bool> {
    let mut states = Vec::with_capacity(lines.len());
    let mut in_comment = false;
    for line in lines {
        states.push(in_comment);
        match language {
            CodeLanguage::CSharp => {
                let bytes = line.as_bytes();
                let mut i = 0;
                while i < bytes.len() {
                    if in_comment {
                        if bytes[i] == b'*' && i + 1 < bytes.len() && bytes[i + 1] == b'/' {
                            in_comment = false;
                            i += 2;
                            continue;
                        }
                        i += 1;
                    } else {
                        if bytes[i] == b'/' && i + 1 < bytes.len() && bytes[i + 1] == b'/' {
                            break;
                        }
                        if bytes[i] == b'/' && i + 1 < bytes.len() && bytes[i + 1] == b'*' {
                            in_comment = true;
                            i += 2;
                            continue;
                        }
                        if bytes[i] == b'"' || bytes[i] == b'\'' {
                            let q = bytes[i];
                            i += 1;
                            while i < bytes.len() {
                                if bytes[i] == b'\\' && i + 1 < bytes.len() {
                                    i += 2;
                                    continue;
                                }
                                if bytes[i] == q {
                                    i += 1;
                                    break;
                                }
                                i += 1;
                            }
                            continue;
                        }
                        i += 1;
                    }
                }
            }
            CodeLanguage::Lua => {
                let bytes = line.as_bytes();
                let mut i = 0;
                while i < bytes.len() {
                    if in_comment {
                        if bytes[i] == b']' && i + 1 < bytes.len() && bytes[i + 1] == b']' {
                            in_comment = false;
                            i += 2;
                            continue;
                        }
                        i += 1;
                    } else {
                        if i + 3 < bytes.len()
                            && &bytes[i..i + 4] == b"--[["
                        {
                            in_comment = true;
                            i += 4;
                            continue;
                        }
                        if bytes[i] == b'-' && i + 1 < bytes.len() && bytes[i + 1] == b'-' {
                            break;
                        }
                        if bytes[i] == b'"' || bytes[i] == b'\'' {
                            let q = bytes[i];
                            i += 1;
                            while i < bytes.len() {
                                if bytes[i] == b'\\' && i + 1 < bytes.len() {
                                    i += 2;
                                    continue;
                                }
                                if bytes[i] == q {
                                    i += 1;
                                    break;
                                }
                                i += 1;
                            }
                            continue;
                        }
                        i += 1;
                    }
                }
            }
            CodeLanguage::Markup => {
                let bytes = line.as_bytes();
                let mut i = 0;
                while i < bytes.len() {
                    if in_comment {
                        if i + 2 < bytes.len() && &bytes[i..i + 3] == b"-->" {
                            in_comment = false;
                            i += 3;
                        } else {
                            i += 1;
                        }
                    } else if i + 3 < bytes.len() && &bytes[i..i + 4] == b"<!--" {
                        in_comment = true;
                        i += 4;
                    } else {
                        i += 1;
                    }
                }
            }
            CodeLanguage::StyleSheet => {
                let bytes = line.as_bytes();
                let mut i = 0;
                while i < bytes.len() {
                    if in_comment {
                        if i + 1 < bytes.len() && bytes[i] == b'*' && bytes[i + 1] == b'/' {
                            in_comment = false;
                            i += 2;
                        } else {
                            i += 1;
                        }
                    } else if i + 1 < bytes.len() && bytes[i] == b'/' && bytes[i + 1] == b'*' {
                        in_comment = true;
                        i += 2;
                    } else {
                        i += 1;
                    }
                }
            }
            CodeLanguage::PlainText => {}
        }
    }
    states
}

fn highlight_markup_line_state(
    line: &str,
    starts_in_block_comment: bool,
) -> Vec<(Range<usize>, HighlightStyle)> {
    let mut out = Vec::new();
    let bytes = line.as_bytes();
    let mut i = 0usize;
    let mut in_comment = starts_in_block_comment;
    while i < bytes.len() {
        if in_comment {
            let start = i;
            if let Some(rel) = line[i..].find("-->") {
                i += rel + 3;
                in_comment = false;
            } else {
                i = bytes.len();
            }
            out.push((start..i, style_color(SYNTAX_COMMENT)));
            continue;
        }
        if i + 3 < bytes.len() && &bytes[i..i + 4] == b"<!--" {
            let start = i;
            i += 4;
            if let Some(rel) = line[i..].find("-->") {
                i += rel + 3;
            } else {
                i = bytes.len();
                in_comment = true;
            }
            out.push((start..i, style_color(SYNTAX_COMMENT)));
            continue;
        }
        if bytes[i] == b'"' || bytes[i] == b'\'' {
            let q = bytes[i];
            let start = i;
            i += 1;
            while i < bytes.len() && bytes[i] != q {
                i += 1;
            }
            if i < bytes.len() {
                i += 1;
            }
            out.push((start..i, style_color(SYNTAX_STRING)));
            continue;
        }
        if bytes[i] == b'<' {
            let start = i;
            i += 1;
            if i < bytes.len() && (bytes[i] == b'/' || bytes[i] == b'!') {
                i += 1;
            }
            while i < bytes.len()
                && (bytes[i].is_ascii_alphanumeric() || bytes[i] == b'-' || bytes[i] == b'_')
            {
                i += 1;
            }
            out.push((start..i, style_color(SYNTAX_KEYWORD)));
            continue;
        }
        if bytes[i] == b'>' || (i + 1 < bytes.len() && &bytes[i..i + 2] == b"/>") {
            let len = if bytes[i] == b'/' { 2 } else { 1 };
            out.push((i..i + len, style_color(SYNTAX_KEYWORD)));
            i += len;
            continue;
        }
        i += 1;
    }
    out
}

fn highlight_stylesheet_line_state(
    line: &str,
    starts_in_block_comment: bool,
) -> Vec<(Range<usize>, HighlightStyle)> {
    let mut out = Vec::new();
    let bytes = line.as_bytes();
    let mut i = 0usize;
    let mut in_comment = starts_in_block_comment;
    while i < bytes.len() {
        if in_comment {
            let start = i;
            if let Some(rel) = line[i..].find("*/") {
                i += rel + 2;
                in_comment = false;
            } else {
                i = bytes.len();
            }
            out.push((start..i, style_color(SYNTAX_COMMENT)));
            continue;
        }
        if i + 1 < bytes.len() && bytes[i] == b'/' && bytes[i + 1] == b'*' {
            let start = i;
            i += 2;
            if let Some(rel) = line[i..].find("*/") {
                i += rel + 2;
            } else {
                i = bytes.len();
                in_comment = true;
            }
            out.push((start..i, style_color(SYNTAX_COMMENT)));
            continue;
        }
        if bytes[i] == b'"' || bytes[i] == b'\'' {
            let q = bytes[i];
            let start = i;
            i += 1;
            while i < bytes.len() && bytes[i] != q {
                i += 1;
            }
            if i < bytes.len() {
                i += 1;
            }
            out.push((start..i, style_color(SYNTAX_STRING)));
            continue;
        }
        if bytes[i] == b'#' || bytes[i] == b'.' || bytes[i] == b'@' {
            let start = i;
            i += 1;
            while i < bytes.len()
                && (bytes[i].is_ascii_alphanumeric() || bytes[i] == b'-' || bytes[i] == b'_')
            {
                i += 1;
            }
            let col = if bytes[start] == b'@' {
                SYNTAX_DIRECTIVE
            } else if bytes[start] == b'#' {
                SYNTAX_NUMBER
            } else {
                SYNTAX_TYPE
            };
            out.push((start..i, style_color(col)));
            continue;
        }
        if bytes[i].is_ascii_digit() {
            let start = i;
            while i < bytes.len()
                && (bytes[i].is_ascii_alphanumeric() || bytes[i] == b'.' || bytes[i] == b'%')
            {
                i += 1;
            }
            out.push((start..i, style_color(SYNTAX_NUMBER)));
            continue;
        }
        if bytes[i].is_ascii_alphabetic() || bytes[i] == b'-' {
            let start = i;
            while i < bytes.len()
                && (bytes[i].is_ascii_alphanumeric() || bytes[i] == b'-' || bytes[i] == b'_')
            {
                i += 1;
            }
            let mut look = i;
            while look < bytes.len() && bytes[look].is_ascii_whitespace() {
                look += 1;
            }
            if look < bytes.len() && bytes[look] == b':' {
                out.push((start..i, style_color(SYNTAX_ATTRIBUTE)));
            }
            continue;
        }
        i += 1;
    }
    out
}

/// Computes syntax highlight byte ranges for one line (single-line convenience wrapper).
pub fn highlight_line(language: CodeLanguage, line: &str) -> Vec<(Range<usize>, HighlightStyle)> {
    highlight_line_with_state(language, line, false)
}

/// Computes syntax highlight byte ranges respecting multi-line block comment entry state.
pub fn highlight_line_with_state(
    language: CodeLanguage,
    line: &str,
    starts_in_block_comment: bool,
) -> Vec<(Range<usize>, HighlightStyle)> {
    match language {
        CodeLanguage::CSharp => highlight_csharp_line_state(line, starts_in_block_comment),
        CodeLanguage::Lua => highlight_lua_line_state(line, starts_in_block_comment),
        CodeLanguage::Markup => highlight_markup_line_state(line, starts_in_block_comment),
        CodeLanguage::StyleSheet => highlight_stylesheet_line_state(line, starts_in_block_comment),
        CodeLanguage::PlainText => Vec::new(),
    }
}

/// Transforms a raw line into a display string (with optional `·` space dots and `→` tab arrows)
/// and remaps syntax + whitespace highlight ranges onto valid sorted non-overlapping UTF-8 spans.
pub fn build_display_line(
    language: CodeLanguage,
    raw_line: &str,
    starts_in_block_comment: bool,
    show_whitespace: bool,
    tab_size: usize,
) -> DisplayCodeLine {
    let tab_w = tab_size.max(1);
    if raw_line.is_empty() {
        return DisplayCodeLine {
            text: " ".to_string(),
            highlights: Vec::new(),
            char_to_visual_col: vec![0],
            visual_to_char_col: vec![0],
        };
    }

    let raw_highlights = highlight_line_with_state(language, raw_line, starts_in_block_comment);
    let mut text = String::with_capacity(raw_line.len() + 16);
    let mut orig_byte_to_disp = vec![0usize; raw_line.len() + 1];
    let mut ws_ranges: Vec<(Range<usize>, HighlightStyle)> = Vec::new();
    let mut char_to_visual_col = Vec::with_capacity(raw_line.chars().count() + 1);
    let mut visual_to_char_col = Vec::with_capacity(raw_line.len() + 1);
    let mut vis_col = 0usize;

    let ws_style = style_color(CODE_WHITESPACE);
    for (char_idx, (orig_byte, ch)) in raw_line.char_indices().enumerate() {
        let disp_start = text.len();
        orig_byte_to_disp[orig_byte] = disp_start;
        char_to_visual_col.push(vis_col);
        match ch {
            ' ' => {
                if show_whitespace {
                    text.push('·');
                    ws_ranges.push((disp_start..text.len(), ws_style));
                } else {
                    text.push(' ');
                }
                visual_to_char_col.push(char_idx);
                vis_col += 1;
            }
            '\t' => {
                let width = tab_w - (vis_col % tab_w);
                if show_whitespace {
                    text.push('→');
                    ws_ranges.push((disp_start..text.len(), ws_style));
                    for _ in 1..width {
                        text.push(' ');
                    }
                } else {
                    for _ in 0..width {
                        text.push(' ');
                    }
                }
                for _ in 0..width {
                    visual_to_char_col.push(char_idx);
                }
                vis_col += width;
            }
            other => {
                text.push(other);
                let disp_end = text.len();
                for b in 1..other.len_utf8() {
                    orig_byte_to_disp[orig_byte + b] = disp_end;
                }
                visual_to_char_col.push(char_idx);
                vis_col += 1;
            }
        }
    }
    orig_byte_to_disp[raw_line.len()] = text.len();
    let total_chars = char_to_visual_col.len();
    char_to_visual_col.push(vis_col);
    visual_to_char_col.push(total_chars);

    // Remap syntax ranges onto display byte offsets.
    let mut mapped_syntax: Vec<(Range<usize>, HighlightStyle)> = raw_highlights
        .into_iter()
        .filter_map(|(r, st)| {
            let s = orig_byte_to_disp[r.start.min(raw_line.len())];
            let e = orig_byte_to_disp[r.end.min(raw_line.len())];
            (s < e).then_some((s..e, st))
        })
        .collect();

    // Merge syntax and whitespace dot ranges into strictly sorted non-overlapping spans.
    // Whitespace dots take precedence so leading/inner spaces remain subtly tinted even inside comments/strings.
    let mut highlights: Vec<(Range<usize>, HighlightStyle)> =
        Vec::with_capacity(mapped_syntax.len() + ws_ranges.len());
    mapped_syntax.sort_by_key(|(r, _)| (r.start, r.end));
    let mut ws_idx = 0usize;
    for (syn_r, syn_st) in mapped_syntax {
        let mut cur = syn_r.start;
        while ws_idx < ws_ranges.len() && ws_ranges[ws_idx].0.end <= cur {
            highlights.push(ws_ranges[ws_idx].clone());
            ws_idx += 1;
        }
        while ws_idx < ws_ranges.len() && ws_ranges[ws_idx].0.start < syn_r.end {
            let (ws_r, ws_st) = &ws_ranges[ws_idx];
            if ws_r.start > cur {
                highlights.push((cur..ws_r.start, syn_st));
            }
            highlights.push((ws_r.clone(), *ws_st));
            cur = ws_r.end;
            ws_idx += 1;
        }
        if cur < syn_r.end {
            highlights.push((cur..syn_r.end, syn_st));
        }
    }
    while ws_idx < ws_ranges.len() {
        highlights.push(ws_ranges[ws_idx].clone());
        ws_idx += 1;
    }

    // Clamp & ensure monotonic non-overlapping invariant for GPUI StyledText.
    let mut clean = Vec::with_capacity(highlights.len());
    let mut last_end = 0usize;
    for (r, st) in highlights {
        let s = r.start.max(last_end);
        let e = r.end.min(text.len());
        if s < e && text.is_char_boundary(s) && text.is_char_boundary(e) {
            clean.push((s..e, st));
            last_end = e;
        }
    }

    DisplayCodeLine {
        text,
        highlights: clean,
        char_to_visual_col,
        visual_to_char_col,
    }
}

const CSHARP_KEYWORDS: &[&str] = &[
    "abstract", "as", "async", "await", "base", "bool", "break", "byte", "case", "catch", "char",
    "checked", "class", "const", "continue", "decimal", "default", "delegate", "do", "double",
    "else", "enum", "event", "explicit", "extern", "false", "finally", "fixed", "float", "for",
    "foreach", "get", "goto", "if", "implicit", "in", "int", "interface", "internal", "is", "lock",
    "long", "namespace", "new", "null", "object", "operator", "out", "override", "params",
    "partial", "private", "protected", "public", "readonly", "record", "ref", "return", "sbyte",
    "sealed", "set", "short", "sizeof", "stackalloc", "static", "string", "struct", "switch",
    "this", "throw", "true", "try", "typeof", "uint", "ulong", "unchecked", "unsafe", "ushort",
    "using", "var", "virtual", "void", "volatile", "where", "while",
];

const CSHARP_TYPES: &[&str] = &[
    "Entity",
    "Transform",
    "Vector2",
    "Vector3",
    "Vector4",
    "Quaternion",
    "Color",
    "Rigidbody",
    "Collider",
    "Camera",
    "AudioSource",
    "Input",
    "Time",
    "Debug",
    "Mathf",
    "Scene",
    "AssetHandle",
    "SerializeField",
    "UISlider",
    "Header",
    "Tooltip",
    "Range",
    "List",
    "Dictionary",
    "String",
    "Action",
    "Func",
    "Task",
];

const LUA_KEYWORDS: &[&str] = &[
    "and", "break", "do", "else", "elseif", "end", "false", "for", "function", "goto", "if", "in",
    "local", "nil", "not", "or", "repeat", "return", "then", "true", "until", "while",
];

const LUA_BUILTINS: &[&str] = &[
    "Ignite", "math", "string", "table", "pairs", "ipairs", "print", "tostring", "tonumber",
    "type", "require", "assert", "error", "pcall", "xpcall", "setmetatable", "getmetatable",
    "self", "script",
];

/// Fast single-line C# lexer returning GPUI `HighlightStyle` byte ranges.
pub fn highlight_csharp_line(line: &str) -> Vec<(Range<usize>, HighlightStyle)> {
    highlight_csharp_line_state(line, false)
}

fn highlight_csharp_line_state(
    line: &str,
    starts_in_block_comment: bool,
) -> Vec<(Range<usize>, HighlightStyle)> {
    let mut out = Vec::new();
    let bytes = line.as_bytes();
    let len = bytes.len();
    let mut i = 0usize;

    if starts_in_block_comment {
        if let Some(rel_end) = line.find("*/") {
            let end = rel_end + 2;
            out.push((0..end, style_color(SYNTAX_COMMENT)));
            i = end;
        } else {
            out.push((0..len, style_color(SYNTAX_COMMENT)));
            return out;
        }
    } else {
        let trimmed_start = line.len() - line.trim_start().len();
        if line[trimmed_start..].starts_with('#') {
            out.push((trimmed_start..len, style_color(SYNTAX_DIRECTIVE)));
            return out;
        }
    }

    while i < len {
        let b = bytes[i];
        // Line comment (`//` or XML doc `///`)
        if b == b'/' && i + 1 < len && bytes[i + 1] == b'/' {
            out.push((i..len, style_color(SYNTAX_COMMENT)));
            break;
        }
        // Block comment (`/* ... */`)
        if b == b'/' && i + 1 < len && bytes[i + 1] == b'*' {
            let start = i;
            if let Some(rel_end) = line[i + 2..].find("*/") {
                let end = i + 2 + rel_end + 2;
                out.push((start..end, style_color(SYNTAX_COMMENT)));
                i = end;
                continue;
            } else {
                out.push((start..len, style_color(SYNTAX_COMMENT)));
                break;
            }
        }
        // Verbatim / interpolated / regular string literal
        if b == b'"'
            || (b == b'$' && i + 1 < len && bytes[i + 1] == b'"')
            || (b == b'@' && i + 1 < len && bytes[i + 1] == b'"')
        {
            let start = i;
            if b != b'"' {
                i += 1;
            }
            i += 1;
            while i < len {
                if bytes[i] == b'\\' && i + 1 < len {
                    i += 2;
                    continue;
                }
                if bytes[i] == b'"' {
                    i += 1;
                    break;
                }
                i += 1;
            }
            out.push((start..i, style_color(SYNTAX_STRING)));
            continue;
        }
        // Char literal
        if b == b'\'' {
            let start = i;
            i += 1;
            while i < len {
                if bytes[i] == b'\\' && i + 1 < len {
                    i += 2;
                    continue;
                }
                if bytes[i] == b'\'' {
                    i += 1;
                    break;
                }
                i += 1;
            }
            out.push((start..i, style_color(SYNTAX_STRING)));
            continue;
        }
        // Attribute `[SerializeField]` / `[UISlider(...)]`
        if b == b'[' {
            let before = line[..i].trim();
            if before.is_empty() || before.ends_with(']') {
                if let Some(rel_end) = line[i..].find(']') {
                    let end = i + rel_end + 1;
                    out.push((i..end, style_color(SYNTAX_ATTRIBUTE)));
                    i = end;
                    continue;
                }
            }
        }
        // Numbers
        if b.is_ascii_digit() {
            let start = i;
            while i < len
                && (bytes[i].is_ascii_alphanumeric() || bytes[i] == b'.' || bytes[i] == b'_')
            {
                i += 1;
            }
            out.push((start..i, style_color(SYNTAX_NUMBER)));
            continue;
        }
        // Identifiers / keywords / types
        if b.is_ascii_alphabetic() || b == b'_' {
            let start = i;
            while i < len && (bytes[i].is_ascii_alphanumeric() || bytes[i] == b'_') {
                i += 1;
            }
            let word = &line[start..i];
            if CSHARP_KEYWORDS.contains(&word) {
                out.push((start..i, style_color(SYNTAX_KEYWORD)));
            } else if CSHARP_TYPES.contains(&word) {
                out.push((start..i, style_color(SYNTAX_TYPE)));
            }
            continue;
        }
        i += 1;
    }
    out
}

/// Fast single-line Lua 5.4 lexer returning GPUI `HighlightStyle` byte ranges.
pub fn highlight_lua_line(line: &str) -> Vec<(Range<usize>, HighlightStyle)> {
    highlight_lua_line_state(line, false)
}

fn highlight_lua_line_state(
    line: &str,
    starts_in_block_comment: bool,
) -> Vec<(Range<usize>, HighlightStyle)> {
    let mut out = Vec::new();
    let bytes = line.as_bytes();
    let len = bytes.len();
    let mut i = 0usize;

    if starts_in_block_comment {
        if let Some(rel_end) = line.find("]]") {
            let end = rel_end + 2;
            out.push((0..end, style_color(SYNTAX_COMMENT)));
            i = end;
        } else {
            out.push((0..len, style_color(SYNTAX_COMMENT)));
            return out;
        }
    }

    while i < len {
        let b = bytes[i];
        // Block comment (`--[[ ... ]]`)
        if i + 3 < len && &bytes[i..i + 4] == b"--[[" {
            let start = i;
            if let Some(rel_end) = line[i + 4..].find("]]") {
                let end = i + 4 + rel_end + 2;
                out.push((start..end, style_color(SYNTAX_COMMENT)));
                i = end;
                continue;
            } else {
                out.push((start..len, style_color(SYNTAX_COMMENT)));
                break;
            }
        }
        // Line comment (`--`)
        if b == b'-' && i + 1 < len && bytes[i + 1] == b'-' {
            out.push((i..len, style_color(SYNTAX_COMMENT)));
            break;
        }
        // Strings (`'...'`, `"..."`)
        if b == b'"' || b == b'\'' {
            let quote = b;
            let start = i;
            i += 1;
            while i < len {
                if bytes[i] == b'\\' && i + 1 < len {
                    i += 2;
                    continue;
                }
                if bytes[i] == quote {
                    i += 1;
                    break;
                }
                i += 1;
            }
            out.push((start..i, style_color(SYNTAX_STRING)));
            continue;
        }
        // Numbers
        if b.is_ascii_digit() {
            let start = i;
            while i < len
                && (bytes[i].is_ascii_alphanumeric() || bytes[i] == b'.' || bytes[i] == b'_')
            {
                i += 1;
            }
            out.push((start..i, style_color(SYNTAX_NUMBER)));
            continue;
        }
        // Identifiers / keywords / builtins
        if b.is_ascii_alphabetic() || b == b'_' {
            let start = i;
            while i < len && (bytes[i].is_ascii_alphanumeric() || bytes[i] == b'_') {
                i += 1;
            }
            let word = &line[start..i];
            if LUA_KEYWORDS.contains(&word) {
                out.push((start..i, style_color(SYNTAX_KEYWORD)));
            } else if LUA_BUILTINS.contains(&word) {
                out.push((start..i, style_color(SYNTAX_TYPE)));
            }
            continue;
        }
        i += 1;
    }
    out
}

/// Parsed RML/RCSS color literal span within a single line (character offsets).
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct ParsedColorSpan {
    pub start_char: usize,
    pub end_char: usize,
    pub r: u8,
    pub g: u8,
    pub b: u8,
    pub a: u8,
}

impl ParsedColorSpan {
    pub fn to_rgba_u32(self) -> u32 {
        ((self.r as u32) << 24) | ((self.g as u32) << 16) | ((self.b as u32) << 8) | (self.a as u32)
    }
}

fn hex_nibble(b: u8) -> Option<u8> {
    match b {
        b'0'..=b'9' => Some(b - b'0'),
        b'a'..=b'f' => Some(b - b'a' + 10),
        b'A'..=b'F' => Some(b - b'A' + 10),
        _ => None,
    }
}

fn parse_hex_color(hex: &str) -> Option<(u8, u8, u8, u8)> {
    let b = hex.as_bytes();
    match b.len() {
        3 => {
            let r = hex_nibble(b[0])?;
            let g = hex_nibble(b[1])?;
            let bl = hex_nibble(b[2])?;
            Some((r * 17, g * 17, bl * 17, 255))
        }
        4 => {
            let r = hex_nibble(b[0])?;
            let g = hex_nibble(b[1])?;
            let bl = hex_nibble(b[2])?;
            let a = hex_nibble(b[3])?;
            Some((r * 17, g * 17, bl * 17, a * 17))
        }
        6 => {
            let r = (hex_nibble(b[0])? << 4) | hex_nibble(b[1])?;
            let g = (hex_nibble(b[2])? << 4) | hex_nibble(b[3])?;
            let bl = (hex_nibble(b[4])? << 4) | hex_nibble(b[5])?;
            Some((r, g, bl, 255))
        }
        8 => {
            let r = (hex_nibble(b[0])? << 4) | hex_nibble(b[1])?;
            let g = (hex_nibble(b[2])? << 4) | hex_nibble(b[3])?;
            let bl = (hex_nibble(b[4])? << 4) | hex_nibble(b[5])?;
            let a = (hex_nibble(b[6])? << 4) | hex_nibble(b[7])?;
            Some((r, g, bl, a))
        }
        _ => None,
    }
}

fn parse_channel_u8(tok: &str) -> Option<u8> {
    let s = tok.trim();
    if let Some(pct) = s.strip_suffix('%') {
        let v = pct.trim().parse::<f32>().ok()?;
        Some((v.clamp(0.0, 100.0) * 2.55).round() as u8)
    } else {
        let v = s.parse::<f32>().ok()?;
        Some(v.clamp(0.0, 255.0).round() as u8)
    }
}

fn parse_alpha_u8(tok: &str) -> Option<u8> {
    let s = tok.trim();
    if let Some(pct) = s.strip_suffix('%') {
        let v = pct.trim().parse::<f32>().ok()?;
        Some((v.clamp(0.0, 100.0) * 2.55).round() as u8)
    } else {
        let v = s.parse::<f32>().ok()?;
        if s.contains('.') || (v >= 0.0 && v <= 1.0) {
            // RmlUi supports both float 0.0..1.0 and int 0..255 (note: literal "1" treated as opaque).
            Some((v.clamp(0.0, 1.0) * 255.0).round() as u8)
        } else {
            Some(v.clamp(0.0, 255.0).round() as u8)
        }
    }
}

fn hsl_to_rgb(h_deg: f32, s_frac: f32, l_frac: f32) -> (u8, u8, u8) {
    let h = h_deg.rem_euclid(360.0) / 60.0;
    let s = s_frac.clamp(0.0, 1.0);
    let l = l_frac.clamp(0.0, 1.0);
    let c = (1.0 - (2.0 * l - 1.0).abs()) * s;
    let x = c * (1.0 - (h.rem_euclid(2.0) - 1.0).abs());
    let (r1, g1, b1) = match h as i32 {
        0 => (c, x, 0.0),
        1 => (x, c, 0.0),
        2 => (0.0, c, x),
        3 => (0.0, x, c),
        4 => (x, 0.0, c),
        _ => (c, 0.0, x),
    };
    let m = l - c * 0.5;
    (
        ((r1 + m).clamp(0.0, 1.0) * 255.0).round() as u8,
        ((g1 + m).clamp(0.0, 1.0) * 255.0).round() as u8,
        ((b1 + m).clamp(0.0, 1.0) * 255.0).round() as u8,
    )
}

fn parse_pct_or_unit(tok: &str) -> Option<f32> {
    let s = tok.trim();
    if let Some(pct) = s.strip_suffix('%') {
        Some((pct.trim().parse::<f32>().ok()? / 100.0).clamp(0.0, 1.0))
    } else {
        let v = s.parse::<f32>().ok()?;
        Some(if v > 1.0 { (v / 100.0).clamp(0.0, 1.0) } else { v.clamp(0.0, 1.0) })
    }
}

fn parse_color_function(name_lower: &str, args_raw: &str) -> Option<(u8, u8, u8, u8)> {
    let parts: Vec<&str> = args_raw.split(',').map(|s| s.trim()).collect();
    match name_lower {
        "rgb" if parts.len() == 3 => {
            Some((parse_channel_u8(parts[0])?, parse_channel_u8(parts[1])?, parse_channel_u8(parts[2])?, 255))
        }
        "rgba" if parts.len() == 2 => {
            // RmlUi supports rgba(#hex, alpha)
            let hex = parts[0].strip_prefix('#')?;
            let (r, g, b, _) = parse_hex_color(hex)?;
            let a = parse_alpha_u8(parts[1])?;
            Some((r, g, b, a))
        }
        "rgba" if parts.len() == 4 => {
            Some((
                parse_channel_u8(parts[0])?,
                parse_channel_u8(parts[1])?,
                parse_channel_u8(parts[2])?,
                parse_alpha_u8(parts[3])?,
            ))
        }
        "hsl" if parts.len() == 3 => {
            let h = parts[0].trim_end_matches("deg").trim().parse::<f32>().ok()?;
            let s = parse_pct_or_unit(parts[1])?;
            let l = parse_pct_or_unit(parts[2])?;
            let (r, g, b) = hsl_to_rgb(h, s, l);
            Some((r, g, b, 255))
        }
        "hsla" if parts.len() == 4 => {
            let h = parts[0].trim_end_matches("deg").trim().parse::<f32>().ok()?;
            let s = parse_pct_or_unit(parts[1])?;
            let l = parse_pct_or_unit(parts[2])?;
            let a = parse_alpha_u8(parts[3])?;
            let (r, g, b) = hsl_to_rgb(h, s, l);
            Some((r, g, b, a))
        }
        _ => None,
    }
}

fn byte_to_char_idx(s: &str, byte_idx: usize) -> usize {
    s[..byte_idx.min(s.len())].chars().count()
}

/// Extracts all RmlUi/CSS color literals (`#hex`, `rgb(...)`, `rgba(...)`, `hsl(...)`, `hsla(...)`)
/// from a single line of text, returning char-based ranges and decoded RGBA values.
pub fn extract_rml_colors_in_line(line: &str) -> Vec<ParsedColorSpan> {
    let mut out = Vec::new();
    let bytes = line.as_bytes();
    let n = bytes.len();
    let mut i = 0usize;

    while i < n {
        // Hex color literal: #RGB, #RGBA, #RRGGBB, #RRGGBBAA
        if bytes[i] == b'#' {
            let prev_ident = i > 0 && (bytes[i - 1].is_ascii_alphanumeric() || bytes[i - 1] == b'_');
            if !prev_ident {
                let mut j = i + 1;
                while j < n && bytes[j].is_ascii_hexdigit() {
                    j += 1;
                }
                let next_ident = j < n && (bytes[j].is_ascii_alphanumeric() || bytes[j] == b'_');
                let hex_len = j - (i + 1);
                if !next_ident && matches!(hex_len, 3 | 4 | 6 | 8) {
                    if let Some((r, g, b, a)) = parse_hex_color(&line[i + 1..j]) {
                        out.push(ParsedColorSpan {
                            start_char: byte_to_char_idx(line, i),
                            end_char: byte_to_char_idx(line, j),
                            r,
                            g,
                            b,
                            a,
                        });
                        i = j;
                        continue;
                    }
                }
            }
            i += 1;
            continue;
        }

        // Function colors: rgb(...), rgba(...), hsl(...), hsla(...)
        if bytes[i].is_ascii_alphabetic() {
            let prev_ident = i > 0 && (bytes[i - 1].is_ascii_alphanumeric() || bytes[i - 1] == b'_' || bytes[i - 1] == b'-');
            let mut j = i;
            while j < n && bytes[j].is_ascii_alphabetic() {
                j += 1;
            }
            if !prev_ident && j < n && bytes[j] == b'(' {
                let name_lower = line[i..j].to_ascii_lowercase();
                if matches!(name_lower.as_str(), "rgb" | "rgba" | "hsl" | "hsla") {
                    if let Some(rel_close) = line[j + 1..].find(')') {
                        let close = j + 1 + rel_close;
                        let args = &line[j + 1..close];
                        if let Some((r, g, b, a)) = parse_color_function(&name_lower, args) {
                            out.push(ParsedColorSpan {
                                start_char: byte_to_char_idx(line, i),
                                end_char: byte_to_char_idx(line, close + 1),
                                r,
                                g,
                                b,
                                a,
                            });
                            i = close + 1;
                            continue;
                        }
                    }
                }
            }
            i = j;
            continue;
        }

        i += 1;
    }

    out
}

/// Extracts RmlUi/CSS color literals ONLY inside inline `style="..."` or `style='...'` attributes
/// on a markup (`.rml`/`.html`) line, returning full-line character offsets.
pub fn extract_rml_inline_style_colors(line: &str) -> Vec<ParsedColorSpan> {
    let mut out = Vec::new();
    let lower = line.to_ascii_lowercase();
    let bytes = lower.as_bytes();
    let n = bytes.len();
    let mut search = 0usize;

    while let Some(rel) = lower[search..].find("style") {
        let start = search + rel;
        let end_kw = start + 5;
        let prev_ok = start == 0
            || !(bytes[start - 1].is_ascii_alphanumeric()
                || bytes[start - 1] == b'_'
                || bytes[start - 1] == b'-');
        if !prev_ok {
            search = end_kw;
            continue;
        }
        let mut p = end_kw;
        while p < n && bytes[p].is_ascii_whitespace() {
            p += 1;
        }
        if p >= n || bytes[p] != b'=' {
            search = end_kw;
            continue;
        }
        p += 1;
        while p < n && bytes[p].is_ascii_whitespace() {
            p += 1;
        }
        if p >= n || (bytes[p] != b'"' && bytes[p] != b'\'') {
            search = p;
            continue;
        }
        let quote = bytes[p] as char;
        let val_start = p + 1;
        let Some(rel_close) = line[val_start..].find(quote) else {
            break;
        };
        let val_end = val_start + rel_close;
        let val_slice = &line[val_start..val_end];
        let base_char = byte_to_char_idx(line, val_start);
        for mut span in extract_rml_colors_in_line(val_slice) {
            span.start_char += base_char;
            span.end_char += base_char;
            out.push(span);
        }
        search = val_end + 1;
    }

    out
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn code_document_edit_undo_redo_and_auto_indent() {
        let mut doc = CodeDocument::from_text(
            PathBuf::from("Player.cs"),
            "public class Player {\n}",
        );
        assert_eq!(doc.language, CodeLanguage::CSharp);
        doc.set_cursor_line_col(0, 21, false);
        doc.insert_newline_auto_indent();
        assert_eq!(doc.line_str(1), "    ");
        assert!(doc.dirty);

        doc.insert_str("int hp = 100;");
        assert!(doc.text().contains("    int hp = 100;"));
        assert!(doc.undo());
        assert!(!doc.text().contains("int hp"));
        assert!(doc.redo());
        assert!(doc.text().contains("int hp = 100;"));
    }

    #[test]
    fn code_document_find_and_bracket_match() {
        let mut doc = CodeDocument::from_text(
            PathBuf::from("Test.lua"),
            "local speed = 5\nlocal max_speed = speed * 2",
        );
        doc.update_find("speed".to_string());
        assert_eq!(doc.find_matches.len(), 3);
        let first_line = doc.jump_to_match(false);
        assert!(first_line.is_some());

        let cs = CodeDocument::from_text(PathBuf::from("A.cs"), "void Foo() { return; }");
        assert_eq!(cs.matching_bracket_char_idx(), None);
        let mut cs2 = cs;
        cs2.cursor = 11; // '{'
        assert_eq!(cs2.cursor_bracket_pair(), Some((11, 21)));
    }

    #[test]
    fn code_document_word_navigation_selection_and_deletion() {
        let mut doc = CodeDocument::from_text(
            PathBuf::from("Move.cs"),
            "public void Move(Vector3 dir)\n{\n    speed += 1;\n}",
        );
        doc.move_word_right(true);
        assert_eq!(doc.selected_text(), "public ");
        doc.move_word_right(true);
        assert_eq!(doc.selected_text(), "public void ");
        doc.move_word_left(true);
        assert_eq!(doc.selected_text(), "public ");
        doc.move_word_right(false);
        assert_eq!(doc.selected_text(), "");
        doc.delete_word_backward();
        assert!(doc.text().starts_with("public Move"));
        doc.delete_word_forward();
        assert!(doc.text().starts_with("public ("));
    }

    #[test]
    fn code_document_line_ops_comment_and_smart_pairs() {
        let mut cs = CodeDocument::from_text(PathBuf::from("Ops.cs"), "    int a = 1;\n    int b = 2;");
        cs.select_all();
        cs.toggle_line_comment();
        assert_eq!(cs.line_str(0), "    // int a = 1;");
        assert_eq!(cs.line_str(1), "    // int b = 2;");
        cs.toggle_line_comment();
        assert_eq!(cs.line_str(0), "    int a = 1;");

        let mut lua = CodeDocument::from_text(PathBuf::from("Ops.lua"), "local x = 1\nlocal y = 2");
        lua.set_cursor_line_col(1, 0, false);
        lua.move_lines_vertical(-1);
        assert_eq!(lua.line_str(0), "local y = 2");
        assert_eq!(lua.line_str(1), "local x = 1");

        lua.set_cursor_line_col(0, 0, false);
        lua.duplicate_line();
        assert_eq!(lua.line_count(), 3);
        assert_eq!(lua.line_str(1), "local y = 2");

        lua.set_cursor_line_col(0, 6, false); // on 'y'
        lua.select_word_at(0, 6);
        assert_eq!(lua.selected_text(), "y");

        // Smart home toggles between indent column and 0.
        cs.set_cursor_line_col(0, 10, false);
        cs.move_home(false);
        assert_eq!(cs.cursor_line_col(), (0, 4));
        cs.move_home(false);
        assert_eq!(cs.cursor_line_col(), (0, 0));

        // Smart bracket pair + backspace cleanup.
        let mut p = CodeDocument::from_text(PathBuf::from("Pair.cs"), "");
        p.insert_char_smart("(");
        assert_eq!(p.text(), "()");
        assert_eq!(p.cursor, 1);
        p.backspace();
        assert_eq!(p.text(), "");
    }

    #[test]
    fn build_display_line_renders_whitespace_dots_and_valid_utf8_highlights() {
        let disp = build_display_line(
            CodeLanguage::CSharp,
            "\tpublic int x = 1; // hi",
            false,
            true,
            4,
        );
        assert!(disp.text.starts_with("→   public·int·x·=·1;·//·hi"));
        assert_eq!(disp.char_to_visual_col[0], 0);
        assert_eq!(disp.char_to_visual_col[1], 4);
        assert_eq!(disp.visual_to_char_col[4], 1);
        let mut prev_end = 0usize;
        for (r, _) in &disp.highlights {
            assert!(r.start >= prev_end);
            assert!(r.start < r.end);
            assert!(disp.text.is_char_boundary(r.start));
            assert!(disp.text.is_char_boundary(r.end));
            prev_end = r.end;
        }
    }

    #[test]
    fn code_document_vscode_duplicate_occurrences_replace_and_goto() {
        // Alt+Shift+Up / Alt+Shift+Down duplicate lines above/below.
        let mut doc = CodeDocument::from_text(PathBuf::from("Dup.cs"), "int a = 1;\nint b = 2;");
        doc.set_cursor_line_col(1, 4, false);
        doc.duplicate_lines_vertical(true);
        assert_eq!(doc.line_count(), 3);
        assert_eq!(doc.line_str(1), "int b = 2;");
        assert_eq!(doc.line_str(2), "int b = 2;");
        assert_eq!(doc.cursor_line_col().0, 1);

        doc.duplicate_lines_vertical(false);
        assert_eq!(doc.line_count(), 4);
        assert_eq!(doc.cursor_line_col().0, 2);

        // Ctrl+D selects word then next occurrence and edits all simultaneously across multiple keystrokes.
        let mut occ = CodeDocument::from_text(
            PathBuf::from("Occ.cs"),
            "var foo = 1;\nvar bar = foo + foo;",
        );
        occ.set_cursor_line_col(0, 5, false); // inside "foo"
        assert!(occ.select_next_occurrence().is_some());
        assert_eq!(occ.selected_text(), "foo");
        assert_eq!(occ.occurrence_count(), 1);
        assert!(occ.select_next_occurrence().is_some());
        assert_eq!(occ.occurrence_count(), 2);
        assert_eq!(occ.cursor_count(), 2);
        occ.insert_char_smart("b");
        occ.insert_char_smart("a");
        occ.insert_char_smart("x");
        occ.backspace();
        occ.insert_char_smart("z");
        assert_eq!(occ.cursor_count(), 2);
        assert_eq!(occ.text(), "var baz = 1;\nvar bar = baz + foo;");

        // Arrow navigation keeps all cursors moving together.
        occ.move_horizontal(-1, false);
        occ.delete_forward();
        occ.insert_char_smart("r");
        assert_eq!(occ.text(), "var bar = 1;\nvar bar = bar + foo;");
        assert_eq!(occ.cursor_count(), 2);

        // Ctrl+Shift+L selects all occurrences.
        let mut all = CodeDocument::from_text(PathBuf::from("All.lua"), "x = x + x");
        all.set_cursor_line_col(0, 0, false);
        assert_eq!(all.select_all_occurrences(), 3);
        assert_eq!(all.occurrence_count(), 3);
        assert_eq!(all.cursor_count(), 3);

        // Whole-word & case-sensitive find + replace.
        let mut rep = CodeDocument::from_text(
            PathBuf::from("Rep.cs"),
            "int speed = 1; int Speed = 2; int maxSpeed = 3;",
        );
        rep.find_case_sensitive = true;
        rep.find_whole_word = true;
        rep.update_find("speed".to_string());
        assert_eq!(rep.find_matches.len(), 1);
        assert_eq!(rep.replace_all_matches("vel"), 1);
        assert_eq!(rep.text(), "int vel = 1; int Speed = 2; int maxSpeed = 3;");

        // Go to line + line_above/below + max_visual_line_width.
        let mut nav = CodeDocument::from_text(PathBuf::from("Nav.cs"), "a\n\tbc\n    def");
        assert_eq!(nav.goto_line(2), 1);
        assert_eq!(nav.line_visual_col(1, 2, 4), 5);
        assert_eq!(nav.max_visual_line_width(4), 7);
        nav.insert_line_above();
        assert_eq!(nav.line_count(), 4);
        nav.insert_line_below();
        assert_eq!(nav.line_count(), 5);

        // delete_lines (Shift+Delete / Ctrl+Shift+K) removes middle line without merging neighbors.
        let mut del = CodeDocument::from_text(
            PathBuf::from("Del.lua"),
            "    time = time + delta_time\n\n    transform.rotation = {}",
        );
        del.set_cursor_line_col(1, 0, false);
        del.delete_lines();
        assert_eq!(
            del.text(),
            "    time = time + delta_time\n    transform.rotation = {}"
        );
        assert_eq!(del.cursor_line_col(), (1, 0));

        // Deleting last line removes its preceding newline cleanly.
        del.set_cursor_line_col(1, 0, false);
        del.delete_lines();
        assert_eq!(del.text(), "    time = time + delta_time");
    }

    #[test]
    fn syntax_highlighters_detect_csharp_and_lua_tokens() {
        let cs_attr = highlight_csharp_line("[SerializeField]");
        assert_eq!(cs_attr.len(), 1);
        assert_eq!(cs_attr[0].1.color, Some(c(SYNTAX_ATTRIBUTE).into()));

        let cs_line = highlight_csharp_line("public Vector3 speed = 1.5f; // move");
        assert!(cs_line.iter().any(|(_, s)| s.color == Some(c(SYNTAX_KEYWORD).into())));
        assert!(cs_line.iter().any(|(_, s)| s.color == Some(c(SYNTAX_TYPE).into())));
        assert!(cs_line.iter().any(|(_, s)| s.color == Some(c(SYNTAX_NUMBER).into())));
        assert!(cs_line.iter().any(|(_, s)| s.color == Some(c(SYNTAX_COMMENT).into())));

        let lua_line = highlight_lua_line("local msg = \"hi\" -- comment");
        assert!(lua_line.iter().any(|(_, s)| s.color == Some(c(SYNTAX_KEYWORD).into())));
        assert!(lua_line.iter().any(|(_, s)| s.color == Some(c(SYNTAX_STRING).into())));
        assert!(lua_line.iter().any(|(_, s)| s.color == Some(c(SYNTAX_COMMENT).into())));

        let cs_block = compute_block_comment_states(
            CodeLanguage::CSharp,
            &["/* start".into(), "still comment".into(), "end */ int x;".into(), "int y;".into()],
        );
        assert_eq!(cs_block, vec![false, true, true, false]);
    }

    #[test]
    fn add_cursor_vertical_creates_and_edits_multi_cursors() {
        let mut doc = CodeDocument::from_text(
            PathBuf::from("hud.rcss"),
            "alpha = 1\nbeta  = 2\ngamma = 3",
        );
        doc.set_cursor_line_col(0, 0, false);
        assert_eq!(doc.add_cursor_vertical(1), 1);
        assert_eq!(doc.add_cursor_vertical(1), 2);
        assert_eq!(doc.all_cursor_positions().len(), 3);
        doc.insert_str("x_");
        assert_eq!(doc.text(), "x_alpha = 1\nx_beta  = 2\nx_gamma = 3");

        // Upward multi-cursor from bottom line.
        doc.clear_extra_selections();
        doc.set_cursor_line_col(2, 2, false);
        assert_eq!(doc.add_cursor_vertical(-1), 1);
        assert_eq!(doc.all_cursor_positions().len(), 2);
    }

    #[test]
    fn extracts_rml_and_rcss_color_spans_accurately() {
        let css = "color: #f0a; bg: #112233cc; b1: rgb(10, 20, 30); b2: rgba(255, 0, 128, 128); b3: rgba(12, 34, 56, 0.5); b4: rgba(#ff8800, 0.5); b5: hsl(120, 100%, 50%); b6: hsla(240, 100%, 50%, 0.5);";
        let spans = extract_rml_colors_in_line(css);
        assert_eq!(spans.len(), 8);
        assert_eq!((spans[0].r, spans[0].g, spans[0].b, spans[0].a), (255, 0, 170, 255));
        assert_eq!((spans[1].r, spans[1].g, spans[1].b, spans[1].a), (0x11, 0x22, 0x33, 0xcc));
        assert_eq!((spans[2].r, spans[2].g, spans[2].b, spans[2].a), (10, 20, 30, 255));
        assert_eq!((spans[3].r, spans[3].g, spans[3].b, spans[3].a), (255, 0, 128, 128));
        assert_eq!((spans[4].r, spans[4].g, spans[4].b, spans[4].a), (12, 34, 56, 128));
        assert_eq!((spans[5].r, spans[5].g, spans[5].b, spans[5].a), (255, 136, 0, 128));
        assert_eq!((spans[6].r, spans[6].g, spans[6].b, spans[6].a), (0, 255, 0, 255));
        assert_eq!((spans[7].r, spans[7].g, spans[7].b, spans[7].a), (0, 0, 255, 128));

        // Inline style extractor ignores non-style attributes like id="#abc" or data-style.
        let rml = r##"<div id="box" data-style="color:#00ff00;" style="color:#ff0000; background-color: rgba(0, 0, 255, 0.5);">hi</div>"##;
        let inline = extract_rml_inline_style_colors(rml);
        assert_eq!(inline.len(), 2);
        assert_eq!((inline[0].r, inline[0].g, inline[0].b), (255, 0, 0));
        let chars: Vec<char> = rml.chars().collect();
        let tok: String = chars[inline[0].start_char..inline[0].end_char].iter().collect();
        assert_eq!(tok, "#ff0000");
        assert_eq!((inline[1].r, inline[1].g, inline[1].b, inline[1].a), (0, 0, 255, 128));
    }
}
