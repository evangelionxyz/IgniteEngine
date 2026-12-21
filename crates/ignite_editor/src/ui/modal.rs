#![allow(dead_code)]

//! Shared modal dialog shell and action layout.

use std::rc::Rc;

use gpui::{
    AnimationExt, AnyElement, App, Entity, IntoElement, MouseButton, ParentElement, Styled, Window,
    div, prelude::*, px,
};

use crate::ui::icons::{Icon, lucide_icon};
use crate::ui::text_input::TextInput;
use crate::ui::theme::{
    BACKDROP_DIM, BORDER, BTN_BG, BTN_HOVER, DANGER_BG, DANGER_HOVER, DANGER_TEXT, FONT_UI,
    HEADER_BG, POPOVER_BG, PRIMARY_BG, PRIMARY_FG, PRIMARY_HOVER, RADIUS_LG, RADIUS_SM, TEXT,
    TEXT_MUTED, TEXT_SECONDARY, c, ca, font_md, font_sm, shadow_modal,
};

/// Content and callbacks for a confirmation, text-prompt, or 3-button unsaved-changes modal.
pub struct ModalState {
    pub title: String,
    pub message: String,
    pub confirm_label: String,
    pub cancel_label: String,
    pub secondary_label: Option<String>,
    pub secondary_destructive: bool,
    pub destructive: bool,
    pub input: Option<Entity<TextInput>>,
    pub custom_body: Option<Rc<dyn Fn(&mut Window, &mut App) -> AnyElement>>,
    pub on_confirm: Rc<dyn Fn(Option<String>, &mut Window, &mut App)>,
    pub on_secondary: Option<Rc<dyn Fn(&mut Window, &mut App)>>,
}

impl ModalState {
    /// Builds a confirmation modal with explicit confirm and cancel callbacks.
    pub fn confirm(
        title: impl Into<String>,
        message: impl Into<String>,
        confirm_label: impl Into<String>,
        destructive: bool,
        on_confirm: impl Fn(&mut Window, &mut App) + 'static,
    ) -> Self {
        Self {
            title: title.into(),
            message: message.into(),
            confirm_label: confirm_label.into(),
            cancel_label: "Cancel".to_string(),
            secondary_label: None,
            secondary_destructive: false,
            destructive,
            input: None,
            custom_body: None,
            on_confirm: Rc::new(move |_, window, cx| on_confirm(window, cx)),
            on_secondary: None,
        }
    }

    /// Builds a 3-button unsaved-changes confirmation modal (`Cancel`, `Don't Save`, `Save All`).
    pub fn unsaved_changes(
        title: impl Into<String>,
        message: impl Into<String>,
        items: Vec<crate::ui::unsaved_assets::UnsavedItem>,
        on_save_all: impl Fn(&mut Window, &mut App) + 'static,
        on_discard_all: impl Fn(&mut Window, &mut App) + 'static,
    ) -> Self {
        Self {
            title: title.into(),
            message: message.into(),
            confirm_label: "Save All & Continue".to_string(),
            cancel_label: "Cancel".to_string(),
            secondary_label: Some("Don't Save".to_string()),
            secondary_destructive: true,
            destructive: false,
            input: None,
            custom_body: Some(Rc::new(move |_, _| {
                crate::ui::unsaved_assets::render_unsaved_modal_list(&items)
            })),
            on_confirm: Rc::new(move |_, window, cx| on_save_all(window, cx)),
            on_secondary: Some(Rc::new(move |window, cx| on_discard_all(window, cx))),
        }
    }

    /// Builds a prompt modal whose submit callback receives the entered text.
    pub fn prompt(
        title: impl Into<String>,
        message: impl Into<String>,
        placeholder: impl Into<String>,
        initial: impl Into<String>,
        confirm_label: impl Into<String>,
        on_confirm: impl Fn(String, &mut Window, &mut App) + 'static,
        cx: &mut App,
    ) -> Self {
        let initial_str = initial.into();
        let placeholder_str = placeholder.into();
        let input = cx.new(|cx| {
            let mut ti = TextInput::new(placeholder_str, cx).with_value(initial_str);
            ti.select_all();
            ti
        });
        Self {
            title: title.into(),
            message: message.into(),
            confirm_label: confirm_label.into(),
            cancel_label: "Cancel".to_string(),
            secondary_label: None,
            secondary_destructive: false,
            destructive: false,
            input: Some(input),
            custom_body: None,
            on_confirm: Rc::new(move |val, window, cx| {
                on_confirm(val.unwrap_or_default(), window, cx);
            }),
            on_secondary: None,
        }
    }
}

/// Renders the active modal and its dismissible backdrop.
pub fn render_modal(
    modal: &ModalState,
    on_close: Rc<dyn Fn(&mut Window, &mut App)>,
    window: &mut Window,
    cx: &mut App,
) -> AnyElement {
    let close_backdrop = on_close.clone();
    let close_x = on_close.clone();
    let close_cancel = on_close.clone();
    let close_ok = on_close.clone();
    let on_confirm = modal.on_confirm.clone();
    let input_entity = modal.input.clone();

    if let Some(input) = &input_entity {
        let focus_handle = input.read(cx).focus_handle.clone();
        if !focus_handle.is_focused(window) {
            window.defer(cx, move |window, cx| {
                if !focus_handle.is_focused(window) {
                    window.focus(&focus_handle, cx);
                }
            });
        }

        let close_on_submit = close_ok.clone();
        let confirm_on_submit = on_confirm.clone();
        let close_on_cancel = close_cancel.clone();
        input.update(cx, |input, _| {
            input.set_on_submit_callback(move |value, window, cx| {
                close_on_submit(window, cx);
                confirm_on_submit(Some(value.to_owned()), window, cx);
            });
            input.set_on_cancel_callback(move |window, cx| close_on_cancel(window, cx));
        });
    }

    let input_el = modal.input.clone();
    let custom_body_el = modal.custom_body.as_ref().map(|f| f(window, cx));
    let secondary_btn = modal.secondary_label.clone().zip(modal.on_secondary.clone());
    let secondary_destructive = modal.secondary_destructive;
    let close_sec = on_close.clone();

    let confirm_bg = if modal.destructive {
        DANGER_BG
    } else {
        PRIMARY_BG
    };
    let confirm_hover = if modal.destructive {
        DANGER_HOVER
    } else {
        PRIMARY_HOVER
    };
    let confirm_fg = if modal.destructive {
        DANGER_TEXT
    } else {
        PRIMARY_FG
    };

    div()
        .id("modal-backdrop")
        .occlude()
        .absolute()
        .inset_0()
        .bg(ca(BACKDROP_DIM))
        .flex()
        .items_center()
        .justify_center()
        .on_mouse_down(MouseButton::Left, move |_, window, cx| {
            let _ = crate::ui::drag_number::commit_global_numeric_edit(cx);
            cx.stop_propagation();
            close_backdrop(window, cx);
        })
        .on_mouse_down(MouseButton::Right, |_, _, cx| cx.stop_propagation())
        .on_mouse_down(MouseButton::Middle, |_, _, cx| cx.stop_propagation())
        .on_mouse_up(MouseButton::Left, |_, window, cx| {
            let _ = crate::ui::drag_number::handle_global_numeric_mouse_up(window, cx);
            let _ = crate::ui::scrollbar::handle_global_scrollbar_mouse_up(cx);
            cx.stop_propagation();
        })
        .on_mouse_up(MouseButton::Right, |_, _, cx| cx.stop_propagation())
        .on_mouse_up(MouseButton::Middle, |_, _, cx| cx.stop_propagation())
        .on_mouse_move(|ev, _, cx| {
            let _ = crate::ui::drag_number::handle_global_numeric_mouse_move(ev, cx);
            let _ = crate::ui::scrollbar::handle_global_scrollbar_mouse_move(ev.position, cx);
            cx.stop_propagation();
        })
        .on_scroll(|_, _, cx| cx.stop_propagation())
        .with_animation(
            "modal-backdrop-enter",
            crate::ui::motion::backdrop_fade_animation(),
            |backdrop, progress| backdrop.opacity(progress.clamp(0.0, 1.0)),
        )
        .child(
            div()
                .id("modal-dialog")
                .occlude()
                .w(px(380.0))
                .rounded(px(RADIUS_LG))
                .bg(c(POPOVER_BG))
                .border_1()
                .border_color(c(BORDER))
                .shadow(shadow_modal())
                .flex()
                .flex_col()
                .overflow_hidden()
                .font_family(FONT_UI)
                .relative()
                .on_mouse_down(MouseButton::Left, |_, _, cx| cx.stop_propagation())
                .with_animation(
                    "modal-dialog-enter",
                    crate::ui::motion::popup_entrance_animation(),
                    |dialog, progress| {
                        dialog
                            .opacity(progress.clamp(0.0, 1.0))
                            .top(px(10.0 * (1.0 - progress)))
                    },
                )
                .child(
                    div()
                        .h(px(36.0))
                        .px_3p5()
                        .bg(c(HEADER_BG))
                        .border_b_1()
                        .border_color(c(BORDER))
                        .flex()
                        .items_center()
                        .justify_between()
                        .child(
                            div()
                                .text_size(font_md())
                                .font_weight(gpui::FontWeight::SEMIBOLD)
                                .text_color(c(TEXT))
                                .child(modal.title.clone()),
                        )
                        .child(
                            div()
                                .id("modal-close-x")
                                .w(px(22.0))
                                .h(px(22.0))
                                .rounded(px(RADIUS_SM))
                                .flex()
                                .items_center()
                                .justify_center()
                                .cursor_pointer()
                                .hover(|s| s.bg(c(BTN_HOVER)))
                                .on_click(move |_, window, cx| close_x(window, cx))
                                .child(lucide_icon(Icon::X, 13.0, TEXT_MUTED)),
                        ),
                )
                .child(
                    div()
                        .p_4()
                        .flex()
                        .flex_col()
                        .gap_3()
                        .when(!modal.message.is_empty(), |d| {
                            d.child(
                                div()
                                    .text_size(font_sm())
                                    .text_color(c(TEXT_SECONDARY))
                                    .child(modal.message.clone()),
                            )
                        })
                        .when_some(custom_body_el, |d, el| d.child(el))
                        .when_some(input_el, |d, el| d.child(el)),
                )
                .child(
                    div()
                        .px_4()
                        .py_2p5()
                        .bg(c(HEADER_BG))
                        .border_t_1()
                        .border_color(c(BORDER))
                        .flex()
                        .items_center()
                        .justify_end()
                        .gap_2()
                        .child(
                            div()
                                .id("modal-cancel-btn")
                                .h(px(26.0))
                                .px_3()
                                .rounded(px(RADIUS_SM))
                                .bg(c(BTN_BG))
                                .border_1()
                                .border_color(c(BORDER))
                                .flex()
                                .items_center()
                                .text_size(font_sm())
                                .text_color(c(TEXT_SECONDARY))
                                .cursor_pointer()
                                .hover(|s| s.bg(c(BTN_HOVER)).text_color(c(TEXT)))
                                .on_click(move |_, window, cx| close_cancel(window, cx))
                                .child(modal.cancel_label.clone()),
                        )
                        .when_some(secondary_btn, |row, (sec_label, on_sec)| {
                            let sec_bg = if secondary_destructive { DANGER_BG } else { BTN_BG };
                            let sec_hover = if secondary_destructive { DANGER_HOVER } else { BTN_HOVER };
                            let sec_fg = if secondary_destructive { DANGER_TEXT } else { TEXT_SECONDARY };
                            row.child(
                                div()
                                    .id("modal-secondary-btn")
                                    .h(px(26.0))
                                    .px_3()
                                    .rounded(px(RADIUS_SM))
                                    .bg(c(sec_bg))
                                    .flex()
                                    .items_center()
                                    .text_size(font_sm())
                                    .text_color(c(sec_fg))
                                    .cursor_pointer()
                                    .hover(move |s| s.bg(c(sec_hover)))
                                    .on_click(move |_, window, cx| {
                                        close_sec(window, cx);
                                        on_sec(window, cx);
                                    })
                                    .child(sec_label),
                            )
                        })
                        .child(
                            div()
                                .id("modal-confirm-btn")
                                .h(px(26.0))
                                .px_3()
                                .rounded(px(RADIUS_SM))
                                .bg(c(confirm_bg))
                                .flex()
                                .items_center()
                                .text_size(font_sm())
                                .font_weight(gpui::FontWeight::MEDIUM)
                                .text_color(c(confirm_fg))
                                .cursor_pointer()
                                .hover(move |s| s.bg(c(confirm_hover)))
                                .on_click(move |_, window, cx| {
                                    let val =
                                        input_entity.as_ref().map(|e| e.read(cx).value.clone());
                                    close_ok(window, cx);
                                    on_confirm(val, window, cx);
                                })
                                .child(modal.confirm_label.clone()),
                        ),
                ),
        )
        .into_any_element()
}
