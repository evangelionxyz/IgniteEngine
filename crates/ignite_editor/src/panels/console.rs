use std::cell::RefCell;
use std::rc::Rc;

use gpui::{Context, IntoElement, ParentElement, Styled, Window, div, prelude::*, px};

use crate::engine::EngineBridge;
use crate::theme::{
    BORDER, BTN_BG, BTN_HOVER, HEADER_BG, PANEL_BG, PANEL_HEADER_H, TEXT, TEXT_MUTED,
    TEXT_SECONDARY, c, font_xs,
};

pub struct ConsolePanel {
    engine: Rc<RefCell<EngineBridge>>,
}

impl ConsolePanel {
    pub fn new(engine: Rc<RefCell<EngineBridge>>) -> Self {
        Self { engine }
    }

    pub fn render_panel(&mut self, _window: &mut Window, cx: &mut Context<Self>) -> impl IntoElement {
        let entries: Vec<(i32, String)> = {
            let eng = self.engine.borrow();
            eng.logs
                .iter()
                .rev()
                .take(120)
                .map(|l| (l.level, l.message.clone()))
                .collect()
        };

        div()
            .flex()
            .flex_col()
            .size_full()
            .bg(c(PANEL_BG))
            .child(
                div()
                    .flex()
                    .items_center()
                    .justify_between()
                    .h(px(PANEL_HEADER_H))
                    .px_2p5()
                    .bg(c(HEADER_BG))
                    .border_b_1()
                    .border_color(c(BORDER))
                    .child(
                        div()
                            .text_size(font_xs())
                            .text_color(c(TEXT_MUTED))
                            .child(format!("{} messages", entries.len())),
                    )
                    .child(
                        div()
                            .id("clear-console-btn")
                            .px_1p5()
                            .py_0p5()
                            .text_size(font_xs())
                            .cursor_pointer()
                            .bg(c(BTN_BG))
                            .border_1()
                            .border_color(c(BORDER))
                            .text_color(c(TEXT_SECONDARY))
                            .hover(|s| s.bg(c(BTN_HOVER)).text_color(c(TEXT)))
                            .on_click(cx.listener(|this, _, _, cx| {
                                this.engine.borrow_mut().logs.clear();
                                cx.notify();
                            }))
                            .child("Clear"),
                    ),
            )
            .child(
                div()
                    .id("console-scroll")
                    .flex_1()
                    .min_h_0()
                    .overflow_y_scroll()
                    .p_2()
                    .flex()
                    .flex_col()
                    .gap_0p5()
                    .children(entries.into_iter().rev().map(|(level, msg)| {
                        let (tag, color) = match level {
                            3 | 4 => ("[ERR]", 0xf87171),
                            2 => ("[WRN]", 0xe4e4e7),
                            0 => ("[TRC]", 0x71717a),
                            _ => ("[INF]", 0xa1a1aa),
                        };
                        div()
                            .flex()
                            .gap_1p5()
                            .text_size(font_xs())
                            .child(div().text_color(c(color)).child(tag))
                            .child(div().text_color(c(TEXT_SECONDARY)).child(msg))
                    })),
            )
    }
}
