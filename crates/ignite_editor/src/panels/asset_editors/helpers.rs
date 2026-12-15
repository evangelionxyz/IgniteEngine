#![allow(dead_code)]

//! Shared JSON accessors and formatting helpers for asset editors.

use std::cell::RefCell;
use std::rc::Rc;

use gpui::{
    AnyElement, ElementId, MouseButton, ParentElement, Pixels, Point, Styled, div, prelude::*, px,
};

use crate::engine::EngineBridge;
use crate::ui::controls::{collapsible_card, color_swatch, segmented_pill, ui_switch};
use crate::ui::icons::Icon;
use crate::ui::overlay::OverlayState;
use crate::ui::theme::{
    BTN_BG, BTN_HOVER, RADIUS_SM, TEXT, TEXT_MUTED, TEXT_SECONDARY, c, font_xs,
};

/// Applies a JSON patch to an asset editor and refreshes the displayed state.
pub fn apply_asset_patch(
    engine: &Rc<RefCell<EngineBridge>>,
    handle: u64,
    patch: serde_json::Value,
    cx: &mut gpui::App,
) {
    engine.borrow().asset_editor_set_state_json(handle, &patch);
    cx.refresh_windows();
}

/// Builds a collapsible asset-editor card using the shared editor styling.
pub fn ae_card(
    id: &'static str,
    title: &'static str,
    icon: Icon,
    accent: u32,
    body: AnyElement,
) -> AnyElement {
    div()
        .flex_shrink_0()
        .child(collapsible_card(
            id,
            title,
            icon,
            accent,
            false,
            false,
            |_, _| {},
            None,
            body,
        ))
        .into_any_element()
}

/// Renders a label/value row for asset metadata.
pub fn ae_kv_row(label: impl Into<String>, val: impl Into<String>) -> AnyElement {
    div()
        .h(px(20.0))
        .flex()
        .items_center()
        .justify_between()
        .gap_2()
        .text_size(font_xs())
        .child(div().text_color(c(TEXT_MUTED)).child(label.into()))
        .child(
            div()
                .text_color(c(TEXT_SECONDARY))
                .truncate()
                .child(val.into()),
        )
        .into_any_element()
}

/// Renders a labeled switch row for a boolean asset property.
pub fn ae_switch_row(
    id: impl Into<ElementId>,
    label: impl Into<String>,
    checked: bool,
    on_toggle: impl Fn(&mut gpui::Window, &mut gpui::App) + 'static,
) -> AnyElement {
    div()
        .h(px(22.0))
        .flex()
        .items_center()
        .justify_between()
        .gap_2()
        .text_size(font_xs())
        .text_color(c(TEXT_SECONDARY))
        .child(label.into())
        .child(ui_switch(id, checked, on_toggle))
        .into_any_element()
}

/// Renders a labeled RGBA color field and its picker action.
pub fn ae_color_row(
    id: impl Into<ElementId>,
    label: &'static str,
    rgba: [f32; 4],
    overlay: Rc<RefCell<OverlayState>>,
    with_alpha: bool,
    on_apply: Rc<dyn Fn([f32; 4], &mut gpui::App)>,
) -> AnyElement {
    div()
        .h(px(24.0))
        .flex()
        .items_center()
        .justify_between()
        .gap_2()
        .text_size(font_xs())
        .text_color(c(TEXT_SECONDARY))
        .child(label)
        .child(color_swatch(id, rgba, move |pos: Point<Pixels>, _, cx| {
            let apply = on_apply.clone();
            overlay
                .borrow_mut()
                .open_color_picker(pos, rgba, with_alpha, apply, cx);
            cx.refresh_windows();
        }))
        .into_any_element()
}

#[allow(clippy::too_many_arguments)]
/// Renders a labeled float control with step-based editing.
pub fn ae_float_step_row(
    id_prefix: &'static str,
    label: &'static str,
    val: f32,
    step: f32,
    min_v: f32,
    max_v: f32,
    unit: &'static str,
    on_set: Rc<dyn Fn(f32, &mut gpui::App)>,
) -> AnyElement {
    div()
        .h(px(22.0))
        .flex()
        .items_center()
        .justify_between()
        .gap_2()
        .child(
            div()
                .text_size(font_xs())
                .text_color(c(TEXT_SECONDARY))
                .child(label),
        )
        .child(crate::ui::drag_number::ui_drag_number(
            id_prefix,
            val,
            step,
            min_v,
            max_v,
            unit,
            Some(88.0),
            false,
            move |next, cx| on_set(next, cx),
        ))
        .into_any_element()
}

/// Renders a labeled integer control with step-based editing.
pub fn ae_int_step_row(
    id_prefix: &'static str,
    label: &'static str,
    val: i64,
    step: i64,
    min_v: i64,
    max_v: i64,
    on_set: Rc<dyn Fn(i64, &mut gpui::App)>,
) -> AnyElement {
    div()
        .h(px(22.0))
        .flex()
        .items_center()
        .justify_between()
        .gap_2()
        .child(
            div()
                .text_size(font_xs())
                .text_color(c(TEXT_SECONDARY))
                .child(label),
        )
        .child(crate::ui::drag_number::ui_drag_number_with_steppers(
            id_prefix,
            val as f32,
            step.max(1) as f32,
            min_v as f32,
            max_v as f32,
            "",
            Some(56.0),
            true,
            move |next, cx| on_set((next.round() as i64).clamp(min_v, max_v), cx),
        ))
        .into_any_element()
}

/// Renders a row of mutually exclusive pill choices.
pub fn ae_pill_choice_row<F>(
    id_prefix: &'static str,
    label: &'static str,
    options: &[(&'static str, i64)],
    current: i64,
    on_pick: F,
) -> AnyElement
where
    F: Fn(i64, &mut gpui::App) + Clone + 'static,
{
    div()
        .min_h(px(22.0))
        .flex()
        .items_center()
        .justify_between()
        .gap_2()
        .child(
            div()
                .text_size(font_xs())
                .text_color(c(TEXT_SECONDARY))
                .child(label),
        )
        .child(div().flex().flex_wrap().items_center().gap_1().children(
            options.iter().enumerate().map(|(i, &(lbl, val))| {
                let cb = on_pick.clone();
                segmented_pill(
                    ElementId::Name(format!("{id_prefix}-{i}").into()),
                    lbl,
                    None,
                    current == val,
                )
                .on_click(move |_, _, cx| cb(val, cx))
            }),
        ))
        .into_any_element()
}

fn mini_btn(
    id: ElementId,
    label: &'static str,
    on_click: impl Fn(&mut gpui::App) + 'static,
) -> gpui::Stateful<gpui::Div> {
    div()
        .id(id)
        .w(px(18.0))
        .h(px(18.0))
        .rounded(px(RADIUS_SM))
        .bg(c(BTN_BG))
        .hover(|s| s.bg(c(BTN_HOVER)))
        .flex()
        .items_center()
        .justify_center()
        .text_size(font_xs())
        .text_color(c(TEXT))
        .cursor_pointer()
        .on_mouse_down(MouseButton::Left, |_, _, cx| cx.stop_propagation())
        .on_click(move |_, _, cx| on_click(cx))
        .child(label)
}

/// Reads a JSON number as `f32`, returning `default` when absent or invalid.
pub fn json_f32(v: &serde_json::Value, key: &str, default: f32) -> f32 {
    v.get(key)
        .and_then(|x| x.as_f64())
        .map(|x| x as f32)
        .unwrap_or(default)
}

/// Reads a JSON integer as `i64`, returning `default` when absent or invalid.
pub fn json_i64(v: &serde_json::Value, key: &str, default: i64) -> i64 {
    v.get(key).and_then(|x| x.as_i64()).unwrap_or(default)
}

/// Reads a JSON integer as `u64`, returning `default` when absent or invalid.
pub fn json_u64(v: &serde_json::Value, key: &str, default: u64) -> u64 {
    v.get(key).and_then(|x| x.as_u64()).unwrap_or(default)
}

/// Reads a JSON boolean, returning `default` when absent or invalid.
pub fn json_bool(v: &serde_json::Value, key: &str, default: bool) -> bool {
    v.get(key).and_then(|x| x.as_bool()).unwrap_or(default)
}

/// Reads a JSON string, returning `default` when absent or invalid.
pub fn json_str(v: &serde_json::Value, key: &str, default: &str) -> String {
    v.get(key)
        .and_then(|x| x.as_str())
        .unwrap_or(default)
        .to_string()
}

/// Reads a four-element JSON number array as an RGBA vector.
pub fn json_vec4(v: &serde_json::Value, key: &str, default: [f32; 4]) -> [f32; 4] {
    v.get(key)
        .and_then(|x| x.as_array())
        .map(|a| {
            [
                a.first()
                    .and_then(|x| x.as_f64())
                    .unwrap_or(default[0] as f64) as f32,
                a.get(1)
                    .and_then(|x| x.as_f64())
                    .unwrap_or(default[1] as f64) as f32,
                a.get(2)
                    .and_then(|x| x.as_f64())
                    .unwrap_or(default[2] as f64) as f32,
                a.get(3)
                    .and_then(|x| x.as_f64())
                    .unwrap_or(default[3] as f64) as f32,
            ]
        })
        .unwrap_or(default)
}

/// Reads a two-element JSON number array as a vector.
pub fn json_vec2(v: &serde_json::Value, key: &str, default: [f32; 2]) -> [f32; 2] {
    v.get(key)
        .and_then(|x| x.as_array())
        .map(|a| {
            [
                a.first()
                    .and_then(|x| x.as_f64())
                    .unwrap_or(default[0] as f64) as f32,
                a.get(1)
                    .and_then(|x| x.as_f64())
                    .unwrap_or(default[1] as f64) as f32,
            ]
        })
        .unwrap_or(default)
}
