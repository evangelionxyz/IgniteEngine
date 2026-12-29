// Copyright (c) 2026 Evangelion Manuhutu

//! Monochrome editors for Enhanced Input assets (`InputAction` and `InputMappingContext`).

use std::cell::RefCell;
use std::rc::Rc;

use gpui::{AnyElement, ParentElement, ScrollHandle, Styled, div, prelude::*, px};
use serde_json::{Value, json};

use crate::engine::EngineBridge;
use crate::panels::asset_editors::helpers::{
    ae_card, ae_kv_row, ae_pill_choice_row, apply_asset_patch, json_bool, json_str,
};
use crate::ui::controls::{ButtonSize, ButtonVariant, segmented_pill, ui_button};
use crate::ui::icons::Icon;
use crate::ui::theme::{BORDER_SUBTLE, SURFACE, TEXT_MUTED, TEXT_SECONDARY, c, font_xs};

pub fn render_input_action_editor(
    handle: u64,
    data: &Value,
    engine: &Rc<RefCell<EngineBridge>>,
    _scroll: &ScrollHandle,
) -> AnyElement {
    let name = json_str(data, "name", "Action");
    let value_type = data.get("valueType").and_then(|v| v.as_i64()).unwrap_or(0);
    let consume = json_bool(data, "consumeInput", true);
    let eng_vt = engine.clone();
    let eng_cs = engine.clone();

    div()
        .p_3()
        .flex()
        .flex_col()
        .gap_2()
        .child(ae_card(
            "ia-card",
            "Input Action",
            Icon::SlidersHorizontal,
            TEXT_SECONDARY,
            div()
                .flex()
                .flex_col()
                .gap_1p5()
                .child(ae_kv_row("Name", name))
                .child(ae_pill_choice_row(
                    "ia-value-type",
                    "Value Type",
                    &[("Digital", 0), ("Axis 1D", 1), ("Axis 2D", 2)],
                    value_type,
                    move |v, cx| {
                        apply_asset_patch(&eng_vt, handle, json!({ "valueType": v }), cx);
                    },
                ))
                .child(ae_pill_choice_row(
                    "ia-consume",
                    "Consume Input",
                    &[("Yes", 1), ("No", 0)],
                    if consume { 1 } else { 0 },
                    move |v, cx| {
                        apply_asset_patch(&eng_cs, handle, json!({ "consumeInput": v == 1 }), cx);
                    },
                ))
                .into_any_element(),
        ))
        .into_any_element()
}

pub fn render_input_mapping_context_editor(
    handle: u64,
    data: &Value,
    engine: &Rc<RefCell<EngineBridge>>,
    _scroll: &ScrollHandle,
) -> AnyElement {
    let name = json_str(data, "name", "Context");
    let bindings = data
        .get("bindings")
        .and_then(|v| v.as_array())
        .cloned()
        .unwrap_or_default();

    let eng_add = engine.clone();
    let bindings_add = bindings.clone();

    let mut list = div().flex().flex_col().gap_1p5();
    for (idx, b) in bindings.iter().enumerate() {
        let act_name = b
            .get("actionName")
            .and_then(|v| v.as_str())
            .unwrap_or("(unnamed)")
            .to_string();
        let src_type = b.get("sourceType").and_then(|v| v.as_i64()).unwrap_or(0);
        let src_code = b.get("sourceCode").and_then(|v| v.as_u64()).unwrap_or(0);
        let eng_del = engine.clone();
        let bindings_del = bindings.clone();

        let src_opts: &[(&str, i64)] = &[
            ("Key", 0),
            ("Mouse", 1),
            ("MX", 2),
            ("MY", 3),
            ("Wheel", 4),
            ("PadBtn", 5),
            ("PadAxis", 6),
        ];

        let mut src_pills = div().flex().flex_wrap().gap_1();
        for &(lbl, val) in src_opts {
            let eng_st = engine.clone();
            let bindings_st = bindings.clone();
            src_pills = src_pills.child(
                segmented_pill(
                    format!("imc-src-{idx}-{val}"),
                    lbl,
                    None,
                    src_type == val,
                )
                .on_click(move |_, _, cx| {
                    let mut next = bindings_st.clone();
                    if let Some(obj) = next.get_mut(idx).and_then(|x| x.as_object_mut()) {
                        obj.insert("sourceType".to_string(), json!(val));
                        apply_asset_patch(&eng_st, handle, json!({ "bindings": next }), cx);
                    }
                }),
            );
        }

        list = list.child(
            div()
                .p_2()
                .bg(c(SURFACE))
                .border_1()
                .border_color(c(BORDER_SUBTLE))
                .rounded(px(4.0))
                .flex()
                .flex_col()
                .gap_1()
                .child(
                    div()
                        .flex()
                        .items_center()
                        .justify_between()
                        .child(ae_kv_row("Action", act_name))
                        .child(
                            ui_button(
                                format!("imc-del-{idx}"),
                                "Remove",
                                ButtonVariant::Ghost,
                                ButtonSize::Xs,
                                None,
                            )
                            .on_click(move |_, _, cx| {
                                let mut next = bindings_del.clone();
                                if idx < next.len() {
                                    next.remove(idx);
                                    apply_asset_patch(
                                        &eng_del,
                                        handle,
                                        json!({ "bindings": next }),
                                        cx,
                                    );
                                }
                            }),
                        ),
                )
                .child(src_pills)
                .child(
                    div()
                        .pt(px(2.0))
                        .border_t_1()
                        .border_color(c(BORDER_SUBTLE))
                        .text_size(font_xs())
                        .text_color(c(TEXT_MUTED))
                        .child(format!("Source Code: {src_code}")),
                ),
        );
    }

    div()
        .p_3()
        .flex()
        .flex_col()
        .gap_2()
        .child(ae_card(
            "imc-card",
            "Input Mapping Context",
            Icon::SlidersHorizontal,
            TEXT_SECONDARY,
            div()
                .flex()
                .flex_col()
                .gap_2()
                .child(ae_kv_row("Name", name))
                .child(
                    ui_button(
                        format!("imc-add-{handle}"),
                        "+ Add Binding",
                        ButtonVariant::Secondary,
                        ButtonSize::Xs,
                        None,
                    )
                    .on_click(move |_, _, cx| {
                        let mut next = bindings_add.clone();
                        next.push(json!({
                            "actionHandle": 0,
                            "actionName": "NewAction",
                            "sourceType": 0,
                            "sourceCode": 32,
                            "modifiers": [],
                            "triggers": []
                        }));
                        apply_asset_patch(&eng_add, handle, json!({ "bindings": next }), cx);
                    }),
                )
                .child(list)
                .into_any_element(),
        ))
        .into_any_element()
}
