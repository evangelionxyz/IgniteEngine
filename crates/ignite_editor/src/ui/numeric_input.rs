#![allow(dead_code)]

//! Numeric text input parsing, validation, and reusable input widgets.

use std::rc::Rc;

use gpui::{
    AnyElement, App, Context, ElementId, FocusHandle, Focusable, IntoElement, KeyDownEvent,
    MouseButton, MouseDownEvent, ParentElement, Styled, Window, div, prelude::*, px,
};

use crate::ui::theme::{
    ACCENT_CAMERA, BORDER, BORDER_STRONG, FONT_MONO, FONT_UI, INPUT_BG, INPUT_HOVER, PRIMARY_BG,
    RADIUS_SM, RADIUS_XS, TEXT, TEXT_DISABLED, TEXT_SECONDARY, c, c_alpha, font_xs,
};

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
/// Lifecycle phase of an inline numeric edit.
pub enum EditPhase {
    Begin,
    Change,
    Commit,
}

#[derive(Clone, Copy, Debug)]
/// Inclusive value limits used by a numeric editor.
pub struct NumericRange {
    pub min: f32,
    pub max: f32,
}

/// Pointer and callback state for an active numeric scrub.
pub struct NumericScrubState {
    pub start_x: f32,
    pub start_val: f32,
    pub step: f32,
    pub range: Option<NumericRange>,
    pub integer_mode: bool,
    pub apply: Rc<dyn Fn(f32, EditPhase, &mut App)>,
}

/// Interactive numeric box: drag horizontally to scrub, or click without dragging to type an exact value.
pub struct InlineNumericEditor {
    pub target_key: String,
    pub text: String,
    pub cursor: usize,
    pub selected_all: bool,
    pub selection_anchor: Option<usize>,
    pub focus_handle: FocusHandle,
    pub integer_mode: bool,
    pub range: Option<NumericRange>,
    pub on_commit: Rc<dyn Fn(f32, &mut App)>,
}

impl InlineNumericEditor {
    /// Creates an inline editor and focuses it for immediate typing or scrubbing.
    pub fn new(
        target_key: String,
        initial: f32,
        integer_mode: bool,
        range: Option<NumericRange>,
        on_commit: Rc<dyn Fn(f32, &mut App)>,
        window: &mut Window,
        cx: &mut Context<Self>,
    ) -> Self {
        let text = if integer_mode {
            format!("{}", initial.round() as i64)
        } else {
            format_compact_float(initial)
        };
        let cursor = text.len();
        let focus_handle = cx.focus_handle();
        window.focus(&focus_handle, cx);
        Self {
            target_key,
            text,
            cursor,
            selected_all: true,
            selection_anchor: Some(0),
            focus_handle,
            integer_mode,
            range,
            on_commit,
        }
    }

    fn selected_range(&self) -> Option<std::ops::Range<usize>> {
        if self.selected_all && !self.text.is_empty() {
            return Some(0..self.text.len());
        }
        let anchor = self.selection_anchor?;
        if anchor == self.cursor {
            return None;
        }
        let start = anchor.min(self.cursor).min(self.text.len());
        let end = anchor.max(self.cursor).min(self.text.len());
        Some(start..end)
    }

    fn delete_selection(&mut self) -> bool {
        if let Some(r) = self.selected_range() {
            self.text.replace_range(r.clone(), "");
            self.cursor = r.start;
            self.selected_all = false;
            self.selection_anchor = None;
            true
        } else {
            false
        }
    }

    fn move_cursor(&mut self, next: usize, extend: bool) {
        if extend {
            if self.selected_all {
                self.selection_anchor = Some(0);
                self.selected_all = false;
            } else if self.selection_anchor.is_none() {
                self.selection_anchor = Some(self.cursor);
            }
        } else {
            self.selected_all = false;
            self.selection_anchor = None;
        }
        self.cursor = next.min(self.text.len());
    }

    /// Parses the current text and clamps valid input to the configured range.
    pub fn parse_and_clamp(&self) -> Option<f32> {
        let trimmed = self.text.trim();
        let mut v: f32 = if self.integer_mode {
            trimmed.parse::<i64>().ok().map(|i| i as f32)?
        } else {
            trimmed.parse::<f32>().ok()?
        };
        if let Some(r) = self.range {
            v = v.clamp(r.min, r.max);
        }
        Some(v)
    }

    /// Handles keyboard input for committing, cancelling, or adjusting the value.
    pub fn handle_key_down(
        &mut self,
        ev: &KeyDownEvent,
        cx: &mut Context<Self>,
        on_done: impl FnOnce(bool, &mut Context<Self>),
    ) {
        let mods = &ev.keystroke.modifiers;
        let key = ev.keystroke.key.as_str();
        cx.stop_propagation();

        match key {
            "enter" => {
                if let Some(v) = self.parse_and_clamp() {
                    (self.on_commit)(v, cx);
                }
                on_done(true, cx);
            }
            "escape" => {
                on_done(false, cx);
            }
            "backspace" => {
                if !self.delete_selection() && self.cursor > 0 {
                    let prev = if mods.control {
                        crate::ui::text_input::prev_word_boundary(&self.text, self.cursor)
                    } else {
                        crate::ui::text_input::prev_char_boundary_str(&self.text, self.cursor)
                    };
                    self.text.replace_range(prev..self.cursor, "");
                    self.cursor = prev;
                }
                cx.notify();
            }
            "delete" => {
                if !self.delete_selection() && self.cursor < self.text.len() {
                    let next = if mods.control {
                        crate::ui::text_input::next_word_boundary(&self.text, self.cursor)
                    } else {
                        crate::ui::text_input::next_char_boundary_str(&self.text, self.cursor)
                    };
                    self.text.replace_range(self.cursor..next, "");
                }
                cx.notify();
            }
            "left" => {
                let next = if mods.control {
                    crate::ui::text_input::prev_word_boundary(&self.text, self.cursor)
                } else {
                    crate::ui::text_input::prev_char_boundary_str(&self.text, self.cursor)
                };
                self.move_cursor(next, mods.shift);
                cx.notify();
            }
            "right" => {
                let next = if mods.control {
                    crate::ui::text_input::next_word_boundary(&self.text, self.cursor)
                } else {
                    crate::ui::text_input::next_char_boundary_str(&self.text, self.cursor)
                };
                self.move_cursor(next, mods.shift);
                cx.notify();
            }
            "home" => {
                self.move_cursor(0, mods.shift);
                cx.notify();
            }
            "end" => {
                self.move_cursor(self.text.len(), mods.shift);
                cx.notify();
            }
            "a" if mods.control => {
                self.selected_all = true;
                self.selection_anchor = Some(0);
                self.cursor = self.text.len();
                cx.notify();
            }
            _ => {
                if !mods.control && !mods.alt {
                    if let Some(ch_str) = &ev.keystroke.key_char {
                        let valid = ch_str.chars().all(|ch| {
                            ch.is_ascii_digit()
                                || ch == '-'
                                || ch == '+'
                                || (!self.integer_mode && ch == '.')
                        });
                        if !ch_str.is_empty() && valid {
                            self.delete_selection();
                            self.text.insert_str(self.cursor, ch_str);
                            self.cursor += ch_str.len();
                            cx.notify();
                        }
                    }
                }
            }
        }
    }
}

impl Focusable for InlineNumericEditor {
    fn focus_handle(&self, _cx: &App) -> FocusHandle {
        self.focus_handle.clone()
    }
}

/// Formats a float compactly for editor labels and controls.
pub fn format_compact_float(v: f32) -> String {
    let clean = if v.abs() < 1e-5 { 0.0 } else { v };
    let s = format!("{clean:.3}");
    let trimmed = s.trim_end_matches('0').trim_end_matches('.');
    if trimmed.is_empty() || trimmed == "-0" {
        "0".to_string()
    } else {
        trimmed.to_string()
    }
}

/// Renders a colored axis label with a caller-provided reset action.
pub fn render_axis_tag(
    label: &'static str,
    bg_hex: u32,
    on_reset: impl Fn(&mut Window, &mut App) + 'static,
) -> AnyElement {
    div()
        .id(ElementId::Name(format!("axis-tag-{label}").into()))
        .w(px(18.0))
        .h(px(22.0))
        .rounded_l(px(RADIUS_XS))
        .bg(c(bg_hex))
        .flex()
        .items_center()
        .justify_center()
        .font_family(FONT_UI)
        .text_size(font_xs())
        .font_weight(gpui::FontWeight::BOLD)
        .text_color(c(TEXT))
        .cursor_pointer()
        .on_mouse_down(MouseButton::Left, |_, _, cx| cx.stop_propagation())
        .on_click(move |_, window, cx| on_reset(window, cx))
        .child(label)
        .into_any_element()
}

/// Renders a numeric input box with optional focus and interaction callbacks.
pub fn render_numeric_box(
    id: impl Into<gpui::ElementId>,
    display_val: String,
    is_editing: bool,
    editing_text: Option<(&str, usize, bool)>,
    on_start_scrub_or_edit: impl Fn(&MouseDownEvent, &mut Window, &mut App) + 'static,
    on_key_down: Option<Rc<dyn Fn(&KeyDownEvent, &mut Window, &mut App)>>,
    focus_handle: Option<FocusHandle>,
) -> AnyElement {
    let mut box_el = div()
        .id(id)
        .flex_1()
        .min_w_0()
        .h(px(22.0))
        .px_1p5()
        .rounded(px(RADIUS_SM))
        .bg(c(if is_editing { INPUT_HOVER } else { INPUT_BG }))
        .border_1()
        .border_color(c(if is_editing { ACCENT_CAMERA } else { BORDER }))
        .hover(|s| {
            if is_editing {
                s
            } else {
                s.border_color(c(BORDER_STRONG)).bg(c(INPUT_HOVER))
            }
        })
        .flex()
        .items_center()
        .font_family(FONT_MONO)
        .text_size(font_xs())
        .text_color(c(TEXT))
        .cursor_ew_resize()
        .on_mouse_down(MouseButton::Left, move |ev, window, cx| {
            on_start_scrub_or_edit(ev, window, cx);
        });

    if let Some(fh) = focus_handle {
        box_el = box_el.track_focus(&fh);
    }
    if let Some(kd) = on_key_down {
        box_el = box_el.on_key_down(move |ev, window, cx| {
            kd(ev, window, cx);
        });
    }

    if is_editing {
        if let Some((txt, cursor, sel_all)) = editing_text {
            if sel_all {
                box_el = box_el.child(
                    div()
                        .bg(c_alpha(ACCENT_CAMERA, 0x55))
                        .text_color(c(TEXT))
                        .child(txt.to_string()),
                );
            } else {
                let c_idx = cursor.min(txt.len());
                let before = txt[..c_idx].to_string();
                let after = txt[c_idx..].to_string();
                box_el = box_el.child(
                    div()
                        .flex()
                        .items_center()
                        .overflow_hidden()
                        .when(!before.is_empty(), |d| d.child(before))
                        .child(div().w(px(1.5)).h(px(12.0)).bg(c(PRIMARY_BG)))
                        .when(!after.is_empty(), |d| d.child(after)),
                );
            }
        }
    } else {
        box_el = box_el.child(
            div()
                .w_full()
                .truncate()
                .text_color(c(if display_val.is_empty() {
                    TEXT_DISABLED
                } else {
                    TEXT_SECONDARY
                }))
                .child(display_val),
        );
    }

    box_el.into_any_element()
}
