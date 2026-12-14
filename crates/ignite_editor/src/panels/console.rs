#![allow(dead_code)]

use std::cell::RefCell;
use std::rc::Rc;

use gpui::{
    AnyElement, App, ClipboardItem, Context, Entity, FocusHandle, IntoElement, MouseButton,
    MouseDownEvent, ParentElement, Styled, Window, div, prelude::*, px,
};

use crate::engine::{EngineBridge, LogEntry};
use crate::ui::context_menu::MenuItem;
use crate::ui::controls::{ButtonSize, ButtonVariant, icon_button, ui_button};
use crate::ui::icons::{Icon, lucide_icon};
use crate::ui::overlay::OverlayState;
use crate::ui::text_input::TextInput;
use crate::ui::theme::{
    BORDER, BORDER_SUBTLE, BTN_BG, BTN_HOVER, FONT_MONO, FONT_UI, HEADER_BG, PANEL_BG, RADIUS_SM,
    RADIUS_XS, STATUS_ERROR, STATUS_INFO, STATUS_SUCCESS, STATUS_WARNING, SURFACE, TEXT,
    TEXT_MUTED, TEXT_SECONDARY, c, c_alpha, font_sm, font_xs,
};

pub struct ConsolePanel {
    engine: Rc<RefCell<EngineBridge>>,
    overlay: Rc<RefCell<OverlayState>>,
    search_input: Option<Entity<TextInput>>,
    show_trace: bool,
    show_info: bool,
    show_warn: bool,
    show_error: bool,
    auto_scroll: bool,
}

impl ConsolePanel {
    pub fn new(engine: Rc<RefCell<EngineBridge>>) -> Self {
        Self {
            engine,
            overlay: Rc::new(RefCell::new(OverlayState::default())),
            search_input: None,
            show_trace: true,
            show_info: true,
            show_warn: true,
            show_error: true,
            auto_scroll: true,
        }
    }

    pub fn set_overlay(&mut self, overlay: Rc<RefCell<OverlayState>>) {
        self.overlay = overlay;
    }

    pub fn focus_handles(&self, cx: &App) -> Vec<FocusHandle> {
        self.search_input
            .as_ref()
            .map(|e| vec![e.read(cx).focus_handle.clone()])
            .unwrap_or_default()
    }

    fn ensure_search(&mut self, cx: &mut Context<Self>) -> Entity<TextInput> {
        if let Some(ent) = &self.search_input {
            return ent.clone();
        }
        let ent = cx.new(|cx| {
            TextInput::new("Filter logs...", cx)
                .with_leading_icon(Icon::Search)
                .with_clearable(true)
                .with_compact(true)
        });
        self.search_input = Some(ent.clone());
        ent
    }

    pub fn render_panel(&mut self, window: &mut Window, cx: &mut Context<Self>) -> impl IntoElement {
        let search_ent = self.ensure_search(cx);
        let search_query = search_ent.read(cx).value.trim().to_ascii_lowercase();
        let search_el = search_ent.update(cx, |ti, cx| ti.render_input(window, cx));

        let (filtered, count_trace, count_info, count_warn, count_error): (
            Vec<LogEntry>,
            usize,
            usize,
            usize,
            usize,
        ) = {
            let eng = self.engine.borrow();
            let mut count_trace = 0usize;
            let mut count_info = 0usize;
            let mut count_warn = 0usize;
            let mut count_error = 0usize;
            let mut out = Vec::new();
            for entry in &eng.logs {
                match entry.level {
                    0 | 1 => count_trace += 1,
                    3 => count_warn += 1,
                    4 | 5 => count_error += 1,
                    _ => count_info += 1,
                }
                let level_ok = match entry.level {
                    0 | 1 => self.show_trace,
                    3 => self.show_warn,
                    4 | 5 => self.show_error,
                    _ => self.show_info,
                };
                if !level_ok {
                    continue;
                }
                if !search_query.is_empty()
                    && !entry.message.to_ascii_lowercase().contains(&search_query)
                {
                    continue;
                }
                out.push(entry.clone());
            }
            (out, count_trace, count_info, count_warn, count_error)
        };

        let eng_clear = self.engine.clone();
        let ov_base = self.overlay.clone();

        div()
            .size_full()
            .flex()
            .flex_col()
            .bg(c(PANEL_BG))
            .font_family(FONT_UI)
            // Toolbar header
            .child(
                div()
                    .h(px(30.0))
                    .px_2()
                    .flex()
                    .items_center()
                    .justify_between()
                    .gap_2()
                    .bg(c(HEADER_BG))
                    .border_b_1()
                    .border_color(c(BORDER_SUBTLE))
                    .child(
                        div()
                            .flex()
                            .items_center()
                            .gap_1p5()
                            .child(lucide_icon(Icon::Terminal, 13.0, TEXT_SECONDARY))
                            .child(
                                div()
                                    .text_size(font_sm())
                                    .font_weight(gpui::FontWeight::SEMIBOLD)
                                    .text_color(c(TEXT))
                                    .child("Console"),
                            )
                            .child(div().w(px(160.0)).child(search_el)),
                    )
                    .child(
                        div()
                            .flex()
                            .items_center()
                            .gap_1()
                            .child(level_pill("con-trc", "TRC", count_trace, self.show_trace, TEXT_MUTED).on_click(
                                cx.listener(|this, _, _, cx| {
                                    this.show_trace = !this.show_trace;
                                    cx.notify();
                                }),
                            ))
                            .child(level_pill("con-inf", "INF", count_info, self.show_info, STATUS_INFO).on_click(
                                cx.listener(|this, _, _, cx| {
                                    this.show_info = !this.show_info;
                                    cx.notify();
                                }),
                            ))
                            .child(level_pill("con-wrn", "WRN", count_warn, self.show_warn, STATUS_WARNING).on_click(
                                cx.listener(|this, _, _, cx| {
                                    this.show_warn = !this.show_warn;
                                    cx.notify();
                                }),
                            ))
                            .child(level_pill("con-err", "ERR", count_error, self.show_error, STATUS_ERROR).on_click(
                                cx.listener(|this, _, _, cx| {
                                    this.show_error = !this.show_error;
                                    cx.notify();
                                }),
                            ))
                            .child(div().w(px(1.0)).h(px(14.0)).mx_0p5().bg(c(BORDER_SUBTLE)))
                            .child(
                                icon_button("con-autoscroll", Icon::ArrowUp, self.auto_scroll, 22.0)
                                    .on_click(cx.listener(|this, _, _, cx| {
                                        this.auto_scroll = !this.auto_scroll;
                                        cx.notify();
                                    })),
                            )
                            .child(
                                ui_button("console-clear", "Clear", ButtonVariant::Secondary, ButtonSize::Xs, Some(Icon::Trash2))
                                    .on_click(cx.listener(|this, _, _, cx| {
                                        this.engine.borrow_mut().logs.clear();
                                        cx.notify();
                                    })),
                            ),
                    ),
            )
            // Log body
            .child(
                div()
                    .id("console-scroll")
                    .flex_1()
                    .min_h_0()
                    .overflow_y_scroll()
                    .p_1()
                    .flex()
                    .flex_col()
                    .gap(px(2.0))
                    .when(filtered.is_empty(), |d| {
                        d.child(
                            div()
                                .p_3()
                                .flex()
                                .items_center()
                                .justify_center()
                                .text_size(font_xs())
                                .text_color(c(TEXT_MUTED))
                                .child("No matching console messages."),
                        )
                    })
                    .children(filtered.iter().rev().enumerate().map(|(idx, entry)| {
                        let (short_lvl, badge_hex, msg_col) = match entry.level {
                            0 => ("TRC", TEXT_MUTED, TEXT_MUTED),
                            1 => ("DBG", TEXT_MUTED, TEXT_MUTED),
                            3 => ("WARN", STATUS_WARNING, STATUS_WARNING),
                            4 => ("ERR", STATUS_ERROR, STATUS_ERROR),
                            5 => ("CRIT", STATUS_ERROR, STATUS_ERROR),
                            _ => ("INFO", STATUS_SUCCESS, TEXT_SECONDARY),
                        };
                        let full_line = format!("[{short_lvl}] {}", entry.message);
                        let ov_ctx = ov_base.clone();
                        let eng_ctx = eng_clear.clone();
                        render_log_row(idx, short_lvl, &entry.message, badge_hex, msg_col, full_line, ov_ctx, eng_ctx)
                    })),
            )
    }
}

fn level_pill(
    id: &'static str,
    label: &'static str,
    count: usize,
    active: bool,
    accent: u32,
) -> gpui::Stateful<gpui::Div> {
    div()
        .id(id)
        .h(px(20.0))
        .px_1p5()
        .rounded(px(RADIUS_SM))
        .flex()
        .items_center()
        .gap_1()
        .cursor_pointer()
        .bg(if active { c_alpha(accent, 0x22) } else { c(BTN_BG).into() })
        .border_1()
        .border_color(if active { c_alpha(accent, 0x66) } else { c(BORDER).into() })
        .hover(|s| s.bg(c(BTN_HOVER)))
        .text_size(font_xs())
        .text_color(c(if active { accent } else { TEXT_MUTED }))
        .child(label)
        .child(div().text_color(c(TEXT_MUTED)).child(format!("{count}")))
}

#[allow(clippy::too_many_arguments)]
fn render_log_row(
    idx: usize,
    level: &'static str,
    message: &str,
    badge_hex: u32,
    msg_col: u32,
    full_line: String,
    overlay: Rc<RefCell<OverlayState>>,
    engine: Rc<RefCell<EngineBridge>>,
) -> AnyElement {
    let msg_owned = message.to_string();

    div()
        .id(("con-row", idx))
        .px_1p5()
        .py(px(2.0))
        .rounded(px(RADIUS_XS))
        .flex()
        .items_start()
        .gap_1p5()
        .hover(|s| s.bg(c(SURFACE)))
        .on_mouse_down(MouseButton::Right, move |ev: &MouseDownEvent, _, cx| {
            cx.stop_propagation();
            let line_copy = full_line.clone();
            let msg_copy = msg_owned.clone();
            let eng = engine.clone();
            let items = vec![
                MenuItem::action("Copy Message", move |_, cx| {
                    cx.write_to_clipboard(ClipboardItem::new_string(msg_copy.clone()));
                })
                .with_icon(Icon::Copy, None),
                MenuItem::action("Copy Full Line", move |_, cx| {
                    cx.write_to_clipboard(ClipboardItem::new_string(line_copy.clone()));
                })
                .with_icon(Icon::File, None),
                MenuItem::Separator,
                MenuItem::action("Clear Console", move |_, cx| {
                    eng.borrow_mut().logs.clear();
                    cx.refresh_windows();
                })
                .with_icon(Icon::Trash2, None),
            ];
            overlay.borrow_mut().open_context_menu(ev.position, items);
            cx.refresh_windows();
        })
        .child(
            div()
                .mt(px(1.0))
                .px_1()
                .rounded(px(RADIUS_XS))
                .bg(c_alpha(badge_hex, 0x20))
                .font_family(FONT_MONO)
                .text_size(font_xs())
                .text_color(c(badge_hex))
                .flex_shrink_0()
                .child(level.to_string()),
        )
        .child(
            div()
                .flex_1()
                .min_w_0()
                .font_family(FONT_MONO)
                .text_size(font_xs())
                .text_color(c(msg_col))
                .child(message.to_string()),
        )
        .into_any_element()
}
