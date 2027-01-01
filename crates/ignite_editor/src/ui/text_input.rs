#![allow(dead_code)]

//! Styled text input with editor-specific focus and validation behavior.

use std::cell::Cell;
use std::ops::Range;
use std::rc::Rc;
use std::time::Duration;

use gpui::{
    AnyElement, App, ClipboardItem, Context, FocusHandle, Focusable, IntoElement, KeyDownEvent,
    MouseButton, MouseDownEvent, ParentElement, Styled, WeakEntity, Window, div, prelude::*, px,
};

use crate::ui::icons::{Icon, lucide_icon};
use crate::ui::theme::{
    ACCENT_CAMERA, BORDER, BORDER_STRONG, BTN_HOVER, FONT_UI, INPUT_BG, INPUT_HOVER, PRIMARY_BG,
    RADIUS_SM, TEXT, TEXT_DISABLED, TEXT_MUTED, TEXT_SECONDARY, c, c_alpha, font_sm, font_xs,
};

/// Text input with selection, clipboard, and optional numeric-only editing.
pub struct TextInput {
    pub value: String,
    pub placeholder: String,
    pub focus_handle: FocusHandle,
    pub cursor: usize, // byte index on char boundary
    pub selection_anchor: Option<usize>,
    pub leading_icon: Option<Icon>,
    pub clearable: bool,
    pub monospace: bool,
    pub compact: bool,
    pub select_all_on_focus: bool,
    pub numeric_filter: Option<bool>,
    on_change: Option<Rc<dyn Fn(&str, &mut Window, &mut App)>>,
    on_change_with_context: Option<Rc<dyn Fn(&str, &mut Window, &mut Context<Self>)>>,
    on_submit: Option<Rc<dyn Fn(&str, &mut Window, &mut App)>>,
    on_cancel: Option<Rc<dyn Fn(&mut Window, &mut App)>>,
}

impl TextInput {
    /// Creates an empty input with the supplied placeholder.
    pub fn new(placeholder: impl Into<String>, cx: &mut Context<Self>) -> Self {
        Self {
            value: String::new(),
            placeholder: placeholder.into(),
            focus_handle: cx.focus_handle(),
            cursor: 0,
            selection_anchor: None,
            leading_icon: None,
            clearable: false,
            monospace: false,
            compact: false,
            select_all_on_focus: false,
            numeric_filter: None,
            on_change: None,
            on_change_with_context: None,
            on_submit: None,
            on_cancel: None,
        }
    }

    /// Sets the initial value and places the cursor at its end.
    pub fn with_value(mut self, value: impl Into<String>) -> Self {
        self.value = value.into();
        self.cursor = self.value.len();
        self
    }

    /// Adds a leading icon to the input.
    pub fn with_leading_icon(mut self, icon: Icon) -> Self {
        self.leading_icon = Some(icon);
        self
    }

    /// Enables or disables the inline clear control.
    pub fn with_clearable(mut self, clearable: bool) -> Self {
        self.clearable = clearable;
        self
    }

    /// Selects a monospace font for the input text.
    pub fn with_monospace(mut self, mono: bool) -> Self {
        self.monospace = mono;
        self
    }

    /// Selects the compact-height presentation.
    pub fn with_compact(mut self, compact: bool) -> Self {
        self.compact = compact;
        self
    }

    /// Restricts accepted characters to signed integer or decimal input.
    pub fn with_numeric_filter(mut self, integer_mode: bool) -> Self {
        self.numeric_filter = Some(integer_mode);
        self
    }

    fn allows_char(&self, c: char) -> bool {
        match self.numeric_filter {
            None => !c.is_control(),
            Some(integer_mode) => {
                c.is_ascii_digit() || c == '-' || c == '+' || (!integer_mode && c == '.')
            }
        }
    }

    /// Registers a callback for edits to the text value.
    pub fn on_change(mut self, cb: impl Fn(&str, &mut Window, &mut App) + 'static) -> Self {
        self.on_change = Some(Rc::new(cb));
        self
    }

    /// Registers an edit callback with access to this input's entity context.
    pub fn on_change_with_context(
        mut self,
        cb: impl Fn(&str, &mut Window, &mut Context<Self>) + 'static,
    ) -> Self {
        self.on_change_with_context = Some(Rc::new(cb));
        self
    }

    /// Debounces an edit callback and applies the settled value to an owning view.
    ///
    /// The input entity can render each keystroke independently while its owner
    /// only rebuilds expensive filtered content after the delay expires.
    pub fn on_debounced_change<T: 'static>(
        self,
        owner: WeakEntity<T>,
        generation: Rc<Cell<u64>>,
        delay: Duration,
        on_change: impl Fn(&mut T, String, &mut Context<T>) + 'static,
    ) -> Self {
        let on_change = Rc::new(on_change);
        self.on_change_with_context(move |value, _, input_cx| {
            let next_generation = generation.get().wrapping_add(1);
            generation.set(next_generation);
            let value = value.to_string();
            let generation = generation.clone();
            let owner = owner.clone();
            let on_change = on_change.clone();
            input_cx
                .spawn(async move |_, cx| {
                    cx.background_executor().timer(delay).await;
                    if generation.get() == next_generation {
                        let _ = owner.update(cx, |owner, cx| on_change(owner, value, cx));
                    }
                })
                .detach();
        })
    }

    /// Registers a callback invoked when the user submits the input.
    pub fn on_submit(mut self, cb: impl Fn(&str, &mut Window, &mut App) + 'static) -> Self {
        self.on_submit = Some(Rc::new(cb));
        self
    }

    /// Replaces the callback invoked when the user submits the input.
    pub fn set_on_submit_callback(&mut self, cb: impl Fn(&str, &mut Window, &mut App) + 'static) {
        self.on_submit = Some(Rc::new(cb));
    }

    /// Registers a callback invoked when the user cancels the input.
    pub fn on_cancel(mut self, cb: impl Fn(&mut Window, &mut App) + 'static) -> Self {
        self.on_cancel = Some(Rc::new(cb));
        self
    }

    /// Replaces the callback invoked when the user cancels the input.
    pub fn set_on_cancel_callback(&mut self, cb: impl Fn(&mut Window, &mut App) + 'static) {
        self.on_cancel = Some(Rc::new(cb));
    }

    /// Replaces the text and resets the cursor and selection.
    pub fn set_value(&mut self, value: impl Into<String>) {
        let next = value.into();
        if self.value != next {
            self.value = next;
            self.cursor = self.value.len();
            self.selection_anchor = None;
        }
    }

    /// Selects the entire current value.
    pub fn select_all(&mut self) {
        if !self.value.is_empty() {
            self.selection_anchor = Some(0);
            self.cursor = self.value.len();
        }
    }

    fn selected_range(&self) -> Option<Range<usize>> {
        let anchor = self.selection_anchor?;
        if anchor == self.cursor {
            return None;
        }
        let start = anchor.min(self.cursor).min(self.value.len());
        let end = anchor.max(self.cursor).min(self.value.len());
        Some(start..end)
    }

    fn delete_selection(&mut self) -> bool {
        if let Some(range) = self.selected_range() {
            self.value.replace_range(range.clone(), "");
            self.cursor = range.start;
            self.selection_anchor = None;
            true
        } else {
            false
        }
    }

    fn insert_str(&mut self, s: &str, window: &mut Window, cx: &mut Context<Self>) {
        self.delete_selection();
        let idx = self.cursor.min(self.value.len());
        self.value.insert_str(idx, s);
        self.cursor = idx + s.len();
        self.selection_anchor = None;
        self.emit_change(window, cx);
    }

    fn emit_change(&self, window: &mut Window, cx: &mut Context<Self>) {
        let val = self.value.clone();
        if let Some(cb) = &self.on_change {
            cb(&val, window, cx);
        }
        if let Some(cb) = &self.on_change_with_context {
            cb(&val, window, cx);
        }
    }

    fn prev_char_boundary(&self, idx: usize) -> usize {
        prev_char_boundary_str(&self.value, idx)
    }

    fn next_char_boundary(&self, idx: usize) -> usize {
        next_char_boundary_str(&self.value, idx)
    }

    fn prev_word_boundary(&self, idx: usize) -> usize {
        prev_word_boundary(&self.value, idx)
    }

    fn next_word_boundary(&self, idx: usize) -> usize {
        next_word_boundary(&self.value, idx)
    }

    fn move_cursor(&mut self, next: usize, extend: bool) {
        if extend {
            if self.selection_anchor.is_none() {
                self.selection_anchor = Some(self.cursor);
            }
        } else {
            self.selection_anchor = None;
        }
        self.cursor = next.min(self.value.len());
    }

    /// Handles keyboard editing and submit/cancel shortcuts.
    pub fn handle_key_down(
        &mut self,
        ev: &KeyDownEvent,
        window: &mut Window,
        cx: &mut Context<Self>,
    ) {
        let mods = &ev.keystroke.modifiers;
        let key = ev.keystroke.key.as_str();
        cx.stop_propagation();

        if mods.control {
            match key {
                "a" => {
                    self.select_all();
                    cx.notify();
                    return;
                }
                "c" => {
                    let text = self
                        .selected_range()
                        .map(|r| self.value[r].to_string())
                        .unwrap_or_else(|| self.value.clone());
                    cx.write_to_clipboard(ClipboardItem::new_string(text));
                    return;
                }
                "x" => {
                    if let Some(r) = self.selected_range() {
                        let cut = self.value[r].to_string();
                        cx.write_to_clipboard(ClipboardItem::new_string(cut));
                        self.delete_selection();
                        self.emit_change(window, cx);
                        cx.notify();
                    }
                    return;
                }
                "v" => {
                    if let Some(item) = cx.read_from_clipboard() {
                        if let Some(text) = item.text() {
                            let clean: String = text
                                .chars()
                                .filter(|c| *c != '\r' && *c != '\n' && self.allows_char(*c))
                                .collect();
                            if !clean.is_empty() {
                                self.insert_str(&clean, window, cx);
                                cx.notify();
                            }
                        }
                    }
                    return;
                }
                "left" => {
                    let next = self.prev_word_boundary(self.cursor);
                    self.move_cursor(next, mods.shift);
                    cx.notify();
                    return;
                }
                "right" => {
                    let next = self.next_word_boundary(self.cursor);
                    self.move_cursor(next, mods.shift);
                    cx.notify();
                    return;
                }
                "backspace" => {
                    if !self.delete_selection() && self.cursor > 0 {
                        let prev = self.prev_word_boundary(self.cursor);
                        self.value.replace_range(prev..self.cursor, "");
                        self.cursor = prev;
                    }
                    self.emit_change(window, cx);
                    cx.notify();
                    return;
                }
                "delete" => {
                    if !self.delete_selection() && self.cursor < self.value.len() {
                        let next = self.next_word_boundary(self.cursor);
                        self.value.replace_range(self.cursor..next, "");
                    }
                    self.emit_change(window, cx);
                    cx.notify();
                    return;
                }
                _ => {}
            }
        }

        match key {
            "enter" => {
                let had_submit = self.on_submit.is_some();
                if let Some(cb) = &self.on_submit {
                    let val = self.value.clone();
                    cb(&val, window, cx);
                }
                if had_submit {
                    self.selection_anchor = None;
                    window.blur(cx);
                }
                cx.notify();
            }
            "escape" => {
                let had_cancel = self.on_cancel.is_some();
                if let Some(cb) = &self.on_cancel {
                    cb(window, cx);
                }
                if had_cancel {
                    self.selection_anchor = None;
                    window.blur(cx);
                }
                cx.notify();
            }
            "backspace" => {
                if !self.delete_selection() && self.cursor > 0 {
                    let prev = self.prev_char_boundary(self.cursor);
                    self.value.replace_range(prev..self.cursor, "");
                    self.cursor = prev;
                }
                self.emit_change(window, cx);
                cx.notify();
            }
            "delete" => {
                if !self.delete_selection() && self.cursor < self.value.len() {
                    let next = self.next_char_boundary(self.cursor);
                    self.value.replace_range(self.cursor..next, "");
                }
                self.emit_change(window, cx);
                cx.notify();
            }
            "left" => {
                let next = self.prev_char_boundary(self.cursor);
                self.move_cursor(next, mods.shift);
                cx.notify();
            }
            "right" => {
                let next = self.next_char_boundary(self.cursor);
                self.move_cursor(next, mods.shift);
                cx.notify();
            }
            "home" => {
                self.move_cursor(0, mods.shift);
                cx.notify();
            }
            "end" => {
                self.move_cursor(self.value.len(), mods.shift);
                cx.notify();
            }
            _ => {
                if !mods.control && !mods.alt {
                    if let Some(ch) = &ev.keystroke.key_char {
                        if !ch.is_empty() && ch.chars().all(|c| self.allows_char(c)) {
                            self.insert_str(ch, window, cx);
                            cx.notify();
                        }
                    }
                }
            }
        }
    }

    /// Renders the input field and its optional icon and clear control.
    pub fn render_input(&mut self, window: &mut Window, cx: &mut Context<Self>) -> AnyElement {
        let focused = self.focus_handle.is_focused(window);
        let h = if self.compact { 22.0 } else { 26.0 };
        let show_clear = self.clearable && !self.value.is_empty();
        let is_empty = self.value.is_empty();

        let content_el: AnyElement = if is_empty && !focused {
            div()
                .flex_1()
                .min_w_0()
                .truncate()
                .text_color(c(TEXT_DISABLED))
                .child(self.placeholder.clone())
                .into_any_element()
        } else if !focused {
            div()
                .flex_1()
                .min_w_0()
                .truncate()
                .text_color(c(TEXT))
                .child(self.value.clone())
                .into_any_element()
        } else if let Some(sel) = self.selected_range() {
            let before = self.value[..sel.start].to_string();
            let mid = self.value[sel.start..sel.end].to_string();
            let after = self.value[sel.end..].to_string();
            div()
                .flex_1()
                .min_w_0()
                .flex()
                .items_center()
                .overflow_hidden()
                .when(!before.is_empty(), |d| d.child(before))
                .child(
                    div()
                        .bg(c_alpha(ACCENT_CAMERA, 0x55))
                        .text_color(c(TEXT))
                        .child(mid),
                )
                .when(!after.is_empty(), |d| d.child(after))
                .into_any_element()
        } else {
            let cur = self.cursor.min(self.value.len());
            let before = self.value[..cur].to_string();
            let after = self.value[cur..].to_string();
            div()
                .flex_1()
                .min_w_0()
                .flex()
                .items_center()
                .overflow_hidden()
                .when(!before.is_empty(), |d| d.child(before))
                .child(div().w(px(1.5)).h(px(13.0)).bg(c(PRIMARY_BG)))
                .when(!after.is_empty(), |d| d.child(after))
                .into_any_element()
        };

        div()
            .id(&self.focus_handle)
            .track_focus(&self.focus_handle)
            .h(px(h))
            .w_full()
            .px_2()
            .rounded(px(RADIUS_SM))
            .bg(c(if focused { INPUT_HOVER } else { INPUT_BG }))
            .border_1()
            .border_color(c(if focused { ACCENT_CAMERA } else { BORDER }))
            .hover(|s| {
                if focused {
                    s
                } else {
                    s.border_color(c(BORDER_STRONG))
                }
            })
            .flex()
            .items_center()
            .gap_1p5()
            .cursor_text()
            .when(!self.monospace, |d| d.font_family(FONT_UI))
            .when(self.monospace, |d| {
                d.font_family(crate::ui::theme::FONT_MONO)
            })
            .text_size(if self.compact { font_xs() } else { font_sm() })
            .text_color(c(TEXT))
            .on_mouse_down(
                MouseButton::Left,
                cx.listener(|this, ev: &MouseDownEvent, window, cx| {
                    cx.stop_propagation();
                    let was_focused = this.focus_handle.is_focused(window);
                    window.focus(&this.focus_handle, cx);
                    if !was_focused && this.select_all_on_focus {
                        this.select_all();
                    } else if ev.click_count >= 2 {
                        this.select_all();
                    } else {
                        this.cursor = this.value.len();
                        this.selection_anchor = None;
                    }
                    cx.notify();
                }),
            )
            .on_key_down(cx.listener(Self::handle_key_down))
            .when_some(self.leading_icon, |d, ico| {
                d.child(lucide_icon(ico, 12.0, TEXT_MUTED))
            })
            .child(content_el)
            .when(show_clear, |d| {
                d.child(
                    div()
                        .id("clear-input-btn")
                        .w(px(16.0))
                        .h(px(16.0))
                        .rounded(px(RADIUS_SM))
                        .flex()
                        .items_center()
                        .justify_center()
                        .cursor_pointer()
                        .hover(|s| s.bg(c(BTN_HOVER)))
                        .on_mouse_down(MouseButton::Left, |_, _, cx| cx.stop_propagation())
                        .on_click(cx.listener(|this, _, window, cx| {
                            this.value.clear();
                            this.cursor = 0;
                            this.selection_anchor = None;
                            this.emit_change(window, cx);
                            cx.notify();
                        }))
                        .child(lucide_icon(Icon::X, 11.0, TEXT_SECONDARY)),
                )
            })
            .into_any_element()
    }
}

impl Focusable for TextInput {
    fn focus_handle(&self, _cx: &App) -> FocusHandle {
        self.focus_handle.clone()
    }
}

impl gpui::Render for TextInput {
    fn render(&mut self, window: &mut Window, cx: &mut Context<Self>) -> impl IntoElement {
        self.render_input(window, cx)
    }
}

#[derive(Clone, Copy, PartialEq, Eq)]
enum WordClass {
    Whitespace,
    Word,
    Punct,
}

fn classify_word_char(ch: char) -> WordClass {
    if ch.is_whitespace() {
        WordClass::Whitespace
    } else if ch.is_alphanumeric() || ch == '_' {
        WordClass::Word
    } else {
        WordClass::Punct
    }
}

/// Steps one UTF-8 character boundary backward from `idx` within `s`.
pub fn prev_char_boundary_str(s: &str, idx: usize) -> usize {
    if idx == 0 {
        return 0;
    }
    let mut p = idx.saturating_sub(1).min(s.len());
    while p > 0 && !s.is_char_boundary(p) {
        p -= 1;
    }
    p
}

/// Steps one UTF-8 character boundary forward from `idx` within `s`.
pub fn next_char_boundary_str(s: &str, idx: usize) -> usize {
    if idx >= s.len() {
        return s.len();
    }
    let mut p = idx + 1;
    while p < s.len() && !s.is_char_boundary(p) {
        p += 1;
    }
    p
}

/// Computes the previous word boundary strictly before `idx` (matching `code_view.rs` semantics).
pub fn prev_word_boundary(s: &str, idx: usize) -> usize {
    let mut i = idx.min(s.len());
    while i > 0 && !s.is_char_boundary(i) {
        i -= 1;
    }
    if i == 0 {
        return 0;
    }
    // Skip whitespace before cursor.
    while i > 0 {
        let prev = prev_char_boundary_str(s, i);
        let ch = s[prev..i].chars().next().unwrap_or(' ');
        if !ch.is_whitespace() {
            break;
        }
        i = prev;
    }
    if i == 0 {
        return 0;
    }
    let prev = prev_char_boundary_str(s, i);
    let cls = classify_word_char(s[prev..i].chars().next().unwrap_or(' '));
    while i > 0 {
        let p = prev_char_boundary_str(s, i);
        let ch = s[p..i].chars().next().unwrap_or(' ');
        if classify_word_char(ch) != cls {
            break;
        }
        i = p;
    }
    i
}

/// Computes the next word boundary strictly after `idx` (matching `code_view.rs` semantics).
pub fn next_word_boundary(s: &str, idx: usize) -> usize {
    let len = s.len();
    let mut i = idx.min(len);
    while i < len && !s.is_char_boundary(i) {
        i += 1;
    }
    if i >= len {
        return len;
    }
    let next = next_char_boundary_str(s, i);
    let first_cls = classify_word_char(s[i..next].chars().next().unwrap_or(' '));
    if first_cls != WordClass::Whitespace {
        while i < len {
            let n = next_char_boundary_str(s, i);
            let ch = s[i..n].chars().next().unwrap_or(' ');
            if classify_word_char(ch) != first_cls {
                break;
            }
            i = n;
        }
    }
    while i < len {
        let n = next_char_boundary_str(s, i);
        let ch = s[i..n].chars().next().unwrap_or(' ');
        if !ch.is_whitespace() {
            break;
        }
        i = n;
    }
    i
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn word_boundaries_handle_spaces_paths_and_utf8() {
        let s = "hello world_two/foo.cs";
        assert_eq!(next_word_boundary(s, 0), 6); // after "hello "
        assert_eq!(next_word_boundary(s, 6), 15); // after "world_two"
        assert_eq!(next_word_boundary(s, 15), 16); // after "/"
        assert_eq!(next_word_boundary(s, 16), 19); // after "foo"
        assert_eq!(next_word_boundary(s, 19), 20); // after "."
        assert_eq!(next_word_boundary(s, 20), s.len());

        assert_eq!(prev_word_boundary(s, s.len()), 20); // start of "cs"
        assert_eq!(prev_word_boundary(s, 20), 19); // start of "."
        assert_eq!(prev_word_boundary(s, 19), 16); // start of "foo"
        assert_eq!(prev_word_boundary(s, 16), 15); // start of "/"
        assert_eq!(prev_word_boundary(s, 15), 6); // start of "world_two"
        assert_eq!(prev_word_boundary(s, 6), 0); // start of "hello"

        let u = "café bar";
        let end = u.len();
        assert_eq!(prev_word_boundary(u, end), 6);
        assert_eq!(prev_word_boundary(u, 6), 0);
        assert_eq!(next_word_boundary(u, 0), 6);
        assert_eq!(next_word_boundary(u, 6), end);
    }
}
