#![allow(dead_code)]

use std::cell::RefCell;
use std::rc::Rc;

use gpui::{
    AnyElement, App, ClipboardItem, Context, Entity, FocusHandle, IntoElement, MouseButton,
    MouseDownEvent, ParentElement, Styled, UniformListScrollHandle, Window, div, prelude::*, px,
    uniform_list,
};

use crate::engine::{EngineBridge, LogEntry};
use crate::ui::context_menu::MenuItem;
use crate::ui::controls::{ButtonSize, ButtonVariant, icon_button, ui_button};
use crate::ui::icons::Icon;
use crate::ui::overlay::OverlayState;
use crate::ui::scrollbar::uniform_list_scrollbar;
use crate::ui::text_input::TextInput;
use crate::ui::theme::{
    BORDER, BORDER_SUBTLE, BTN_BG, BTN_HOVER, FONT_MONO, FONT_UI, HEADER_BG, PANEL_BG, RADIUS_SM,
    RADIUS_XS, STATUS_ERROR, STATUS_INFO, STATUS_SUCCESS, STATUS_WARNING, SURFACE, TEXT_MUTED,
    TEXT_SECONDARY, c, c_alpha, font_xs,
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
    collapse_duplicates: bool,
    scroll_handle: UniformListScrollHandle,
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
            collapse_duplicates: false,
            scroll_handle: UniformListScrollHandle::new(),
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
            Vec<(LogEntry, usize)>,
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
            let mut out: Vec<(LogEntry, usize)> = Vec::new();
            let mut seen_idx: std::collections::HashMap<(i32, String), usize> =
                std::collections::HashMap::new();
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
                if self.collapse_duplicates {
                    let key = (entry.level, entry.message.clone());
                    if let Some(&idx) = seen_idx.get(&key) {
                        out[idx].1 += 1;
                    } else {
                        seen_idx.insert(key, out.len());
                        out.push((entry.clone(), 1));
                    }
                } else {
                    out.push((entry.clone(), 1));
                }
            }
            (out, count_trace, count_info, count_warn, count_error)
        };

        let all_copy_text: String = filtered
            .iter()
            .map(|(e, count)| {
                let lbl = match e.level {
                    0 => "TRC",
                    1 => "DBG",
                    3 => "WARN",
                    4 => "ERR",
                    5 => "CRIT",
                    _ => "INFO",
                };
                if *count > 1 {
                    format!("[{lbl} x{count}] {}", e.message)
                } else {
                    format!("[{lbl}] {}", e.message)
                }
            })
            .collect::<Vec<_>>()
            .join("\n");

        let rows_rc = Rc::new(filtered);
        let row_count = rows_rc.len();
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
                                icon_button("con-collapse", Icon::Layers, self.collapse_duplicates, 22.0)
                                    .on_click(cx.listener(|this, _, _, cx| {
                                        this.collapse_duplicates = !this.collapse_duplicates;
                                        cx.notify();
                                    })),
                            )
                            .child(
                                icon_button("con-autoscroll", Icon::ArrowUp, self.auto_scroll, 22.0)
                                    .on_click(cx.listener(|this, _, _, cx| {
                                        this.auto_scroll = !this.auto_scroll;
                                        cx.notify();
                                    })),
                            )
                            .child({
                                let copy_txt = all_copy_text.clone();
                                ui_button("console-copy-all", "Copy", ButtonVariant::Ghost, ButtonSize::Xs, Some(Icon::Copy))
                                    .on_click(move |_, _, cx| {
                                        cx.write_to_clipboard(ClipboardItem::new_string(copy_txt.clone()));
                                    })
                            })
                            .child(
                                ui_button("console-clear", "Clear", ButtonVariant::Secondary, ButtonSize::Xs, Some(Icon::Trash2))
                                    .on_click(cx.listener(|this, _, _, cx| {
                                        this.engine.borrow_mut().logs.clear();
                                        cx.notify();
                                    })),
                            ),
                    ),
            )
            // Virtualized log body
            .child(div().relative().flex_1().min_h_0().p_1().child(if row_count == 0 {
                div()
                    .size_full()
                    .flex()
                    .items_center()
                    .justify_center()
                    .text_size(font_xs())
                    .text_color(c(TEXT_MUTED))
                    .child("No matching console messages.")
                    .into_any_element()
            } else {
                div()
                    .relative()
                    .size_full()
                    .child(
                        uniform_list("console-ulist", row_count, move |range, _, _| {
                            range
                                .map(|vis_idx| {
                                    let idx = row_count - 1 - vis_idx;
                                    let (entry, dup_count) = &rows_rc[idx];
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
                                    render_log_row(
                                        vis_idx,
                                        short_lvl,
                                        &entry.message,
                                        *dup_count,
                                        badge_hex,
                                        msg_col,
                                        full_line,
                                        ov_ctx,
                                        eng_ctx,
                                    )
                                })
                                .collect()
                        })
                        .size_full()
                        .track_scroll(&self.scroll_handle),
                    )
                    .when_some(uniform_list_scrollbar("con-sb", &self.scroll_handle), |d, sb| {
                        d.child(sb)
                    })
                    .into_any_element()
            }))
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
    dup_count: usize,
    badge_hex: u32,
    msg_col: u32,
    full_line: String,
    overlay: Rc<RefCell<OverlayState>>,
    engine: Rc<RefCell<EngineBridge>>,
) -> AnyElement {
    let msg_owned = message.to_string();

    div()
        .id(("con-row", idx))
        .h(px(20.0))
        .px_1p5()
        .rounded(px(RADIUS_XS))
        .flex()
        .items_center()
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
                .px_1()
                .rounded(px(RADIUS_XS))
                .bg(c_alpha(badge_hex, 0x20))
                .font_family(FONT_MONO)
                .text_size(font_xs())
                .text_color(c(badge_hex))
                .flex_shrink_0()
                .child(level.to_string()),
        )
        .when(dup_count > 1, |d| {
            d.child(
                div()
                    .px_1()
                    .rounded(px(RADIUS_XS))
                    .bg(c(BTN_BG))
                    .font_family(FONT_MONO)
                    .text_size(font_xs())
                    .text_color(c(TEXT_MUTED))
                    .flex_shrink_0()
                    .child(format!("x{dup_count}")),
            )
        })
        .child(
            div()
                .flex_1()
                .min_w_0()
                .font_family(FONT_MONO)
                .text_size(font_xs())
                .text_color(c(msg_col))
                .truncate()
                .child(message.to_string()),
        )
        .into_any_element()
}
