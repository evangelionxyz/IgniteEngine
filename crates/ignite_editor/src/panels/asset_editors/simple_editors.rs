#![allow(dead_code)]

use std::cell::RefCell;
use std::rc::Rc;

use gpui::{AnyElement, App, ParentElement, ScrollHandle, Styled, div, prelude::*, px};
use serde_json::{Value, json};

use crate::engine::EngineBridge;
use crate::panels::asset_editors::helpers::{
    ae_card, ae_color_row, ae_float_step_row, ae_int_step_row, ae_kv_row, ae_pill_choice_row,
    ae_switch_row, apply_asset_patch, json_bool, json_f32, json_i64, json_str, json_u64, json_vec2,
    json_vec4,
};
use crate::ui::controls::{ButtonSize, ButtonVariant, ui_badge, ui_button};
use crate::ui::icons::{Icon, lucide_icon};
use crate::ui::overlay::OverlayState;
use crate::ui::scrollbar::{AxisMode, scroll_area};
use crate::ui::theme::{
    ACCENT_ENVIRONMENT, ACCENT_MATERIAL, ACCENT_SCRIPT_CS, BORDER_SUBTLE, PANEL_BG, RADIUS_MD,
    SURFACE, TEXT_MUTED, c, font_xs,
};

pub fn render_material_2d_editor(
    handle: u64,
    data: &Value,
    engine: &Rc<RefCell<EngineBridge>>,
    overlay: &Rc<RefCell<OverlayState>>,
    scroll_handle: &ScrollHandle,
) -> AnyElement {
    let mtype = json_i64(data, "material2DType", 0);
    let base_col = json_vec4(data, "baseColor", [1.0, 1.0, 1.0, 1.0]);
    let add_col = json_vec4(data, "additiveColor", [0.0, 0.0, 0.0, 0.0]);
    let tiling = json_vec2(data, "tilingFactor", [1.0, 1.0]);
    let flip_x = json_bool(data, "flipX", false);
    let flip_y = json_bool(data, "flipY", false);
    let tex_h = json_u64(data, "textureHandle", 0);

    let r_u8 = (base_col[0].clamp(0.0, 1.0) * 255.0) as u32;
    let g_u8 = (base_col[1].clamp(0.0, 1.0) * 255.0) as u32;
    let b_u8 = (base_col[2].clamp(0.0, 1.0) * 255.0) as u32;
    let swatch_hex = (r_u8 << 16) | (g_u8 << 8) | b_u8;

    scroll_area(
        "m2d-scroll",
        scroll_handle,
        AxisMode::Both,
        div()
            .p_3()
            .flex()
            .flex_col()
            .gap_2()
            .child(
                div()
                    .h(px(90.0))
                    .rounded(px(RADIUS_MD))
                    .bg(c(swatch_hex))
                    .border_1()
                    .border_color(c(BORDER_SUBTLE))
                    .flex()
                    .items_center()
                    .justify_center()
                    .child(ui_badge(if mtype == 0 { "Unlit 2D Preview" } else { "Lit 2D Preview" }, None)),
            )
            .child(ae_card(
                "m2d-props",
                "Material2D Properties",
                Icon::Image,
                ACCENT_MATERIAL,
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(ae_pill_choice_row(
                        "m2d-type",
                        "Shader Mode",
                        &[("Unlit", 0), ("Lit", 1)],
                        mtype,
                        {
                            let eng = engine.clone();
                            move |v, cx| apply_asset_patch(&eng, handle, json!({ "material2DType": v }), cx)
                        },
                    ))
                    .child(ae_color_row("m2d-base", "Base Color", base_col, overlay.clone(), true, {
                        let eng = engine.clone();
                        Rc::new(move |rgba, cx| apply_asset_patch(&eng, handle, json!({ "baseColor": rgba }), cx))
                    }))
                    .child(ae_color_row("m2d-add", "Additive Color", add_col, overlay.clone(), true, {
                        let eng = engine.clone();
                        Rc::new(move |rgba, cx| apply_asset_patch(&eng, handle, json!({ "additiveColor": rgba }), cx))
                    }))
                    .child(ae_float_step_row("m2d-tu", "Tiling X", tiling[0], 0.25, 0.05, 64.0, "", {
                        let eng = engine.clone();
                        Rc::new(move |v, cx| apply_asset_patch(&eng, handle, json!({ "tilingFactor": [v, tiling[1]] }), cx))
                    }))
                    .child(ae_float_step_row("m2d-tv", "Tiling Y", tiling[1], 0.25, 0.05, 64.0, "", {
                        let eng = engine.clone();
                        Rc::new(move |v, cx| apply_asset_patch(&eng, handle, json!({ "tilingFactor": [tiling[0], v] }), cx))
                    }))
                    .child(ae_switch_row("m2d-fx", "Flip X", flip_x, {
                        let eng = engine.clone();
                        move |_, cx| apply_asset_patch(&eng, handle, json!({ "flipX": !flip_x }), cx)
                    }))
                    .child(ae_switch_row("m2d-fy", "Flip Y", flip_y, {
                        let eng = engine.clone();
                        move |_, cx| apply_asset_patch(&eng, handle, json!({ "flipY": !flip_y }), cx)
                    }))
                    .child(crate::ui::asset_slot::ui_asset_slot(
                        format!("m2d-tex-{handle}"),
                        "Texture",
                        tex_h,
                        &["Texture"],
                        true,
                        engine,
                        overlay,
                        {
                            let eng = engine.clone();
                            move |new_h, cx| {
                                apply_asset_patch(&eng, handle, json!({ "textureHandle": new_h }), cx);
                            }
                        },
                    ))
                    .into_any_element(),
            )),
    )
}

pub fn render_texture_editor(
    handle: u64,
    data: &Value,
    engine: &Rc<RefCell<EngineBridge>>,
    scroll_handle: &ScrollHandle,
) -> AnyElement {
    let w = json_i64(data, "width", 0);
    let h = json_i64(data, "height", 0);
    let mips = json_i64(data, "mipLevels", 1);
    let gpu_bytes = json_u64(data, "gpuBytes", 0);
    let src = json_str(data, "sourcePath", "");
    let flip = json_bool(data, "flip", false);
    let linear = json_bool(data, "linearFilter", true);
    let addr_u = json_i64(data, "addressU", 2);
    let addr_v = json_i64(data, "addressV", 2);
    let eng_re = engine.clone();

    scroll_area(
        "tex-scroll",
        scroll_handle,
        AxisMode::Both,
        div()
            .p_3()
            .flex()
            .flex_col()
            .gap_2()
            .child(
                div()
                    .p_3()
                    .rounded(px(RADIUS_MD))
                    .bg(c(SURFACE))
                    .border_1()
                    .border_color(c(BORDER_SUBTLE))
                    .flex()
                    .items_center()
                    .justify_between()
                    .child(
                        div()
                            .flex()
                            .items_center()
                            .gap_2()
                            .child(lucide_icon(Icon::Image, 22.0, ACCENT_MATERIAL))
                            .child(
                                div()
                                    .flex()
                                    .flex_col()
                                    .text_size(font_xs())
                                    .child(format!("{w} x {h} px  ({mips} mips)"))
                                    .child(div().text_color(c(TEXT_MUTED)).child(format!("GPU: {:.1} KB", gpu_bytes as f64 / 1024.0))),
                            ),
                    )
                    .child(
                        ui_button(
                            "tex-reimport",
                            "ReImport Texture",
                            ButtonVariant::Primary,
                            ButtonSize::Xs,
                            Some(Icon::RefreshCw),
                        )
                        .on_click(move |_, _, cx| {
                            eng_re.borrow().asset_editor_action(handle, "reimport_texture", &json!({}));
                            cx.refresh_windows();
                        }),
                    ),
            )
            .child(ae_card(
                "tex-meta-card",
                "Texture Import Settings",
                Icon::Settings,
                ACCENT_MATERIAL,
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(ae_kv_row("Source", src))
                    .child(ae_switch_row("tex-flip", "Flip Vertically on Import", flip, {
                        let eng = engine.clone();
                        move |_, cx| apply_asset_patch(&eng, handle, json!({ "flip": !flip }), cx)
                    }))
                    .child(ae_switch_row("tex-lin", "Bilinear / Trilinear Filter", linear, {
                        let eng = engine.clone();
                        move |_, cx| apply_asset_patch(&eng, handle, json!({ "linearFilter": !linear }), cx)
                    }))
                    .child(ae_pill_choice_row(
                        "tex-addru",
                        "Wrap Mode U",
                        &[("Repeat", 0), ("Mirror", 1), ("Clamp", 2)],
                        addr_u,
                        {
                            let eng = engine.clone();
                            move |v, cx| apply_asset_patch(&eng, handle, json!({ "addressU": v }), cx)
                        },
                    ))
                    .child(ae_pill_choice_row(
                        "tex-addrv",
                        "Wrap Mode V",
                        &[("Repeat", 0), ("Mirror", 1), ("Clamp", 2)],
                        addr_v,
                        {
                            let eng = engine.clone();
                            move |v, cx| apply_asset_patch(&eng, handle, json!({ "addressV": v }), cx)
                        },
                    ))
                    .into_any_element(),
            )),
    )
}

pub fn render_terrain_data_editor(
    handle: u64,
    data: &Value,
    engine: &Rc<RefCell<EngineBridge>>,
    scroll_handle: &ScrollHandle,
) -> AnyElement {
    let res = json_i64(data, "resolution", 64);
    let world_size = json_f32(data, "worldSize", 100.0);
    let max_h = json_f32(data, "maxHeight", 50.0);
    let layers = json_u64(data, "layerCount", 0);
    let foliage = json_u64(data, "foliageCount", 0);
    let min_s = json_f32(data, "minSampleHeight", 0.0);
    let max_s = json_f32(data, "maxSampleHeight", 0.0);

    let e_flat = engine.clone();
    let e_noise = engine.clone();

    scroll_area(
        "td-scroll",
        scroll_handle,
        AxisMode::Both,
        div()
            .p_3()
            .flex()
            .flex_col()
            .gap_2()
            .child(ae_card(
                "td-props",
                "TerrainData Parameters",
                Icon::Map,
                ACCENT_ENVIRONMENT,
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(ae_int_step_row("td-res", "Heightmap Resolution", res, 32, 32, 513, {
                        let eng = engine.clone();
                        Rc::new(move |v, cx| apply_asset_patch(&eng, handle, json!({ "resolution": v }), cx))
                    }))
                    .child(ae_float_step_row("td-ws", "World Size", world_size, 10.0, 10.0, 4000.0, "m", {
                        let eng = engine.clone();
                        Rc::new(move |v, cx| apply_asset_patch(&eng, handle, json!({ "worldSize": v }), cx))
                    }))
                    .child(ae_float_step_row("td-mh", "Max Height", max_h, 5.0, 1.0, 1000.0, "m", {
                        let eng = engine.clone();
                        Rc::new(move |v, cx| apply_asset_patch(&eng, handle, json!({ "maxHeight": v }), cx))
                    }))
                    .child(ae_kv_row("Height Sample Range", format!("{min_s:.2} m .. {max_s:.2} m")))
                    .child(ae_kv_row("Paint Layers / Foliage", format!("{layers} layers / {foliage} types")))
                    .into_any_element(),
            ))
            .child(ae_card(
                "td-gen",
                "Heightmap Generation",
                Icon::Sparkles,
                ACCENT_ENVIRONMENT,
                div()
                    .flex()
                    .items_center()
                    .gap_2()
                    .child(
                        ui_button(
                            "td-flat-btn",
                            "Rebuild Flat",
                            ButtonVariant::Secondary,
                            ButtonSize::Sm,
                            Some(Icon::Square),
                        )
                        .on_click(move |_, _, cx| {
                            e_flat.borrow().asset_editor_action(handle, "rebuild_flat_terrain", &json!({}));
                            cx.refresh_windows();
                        }),
                    )
                    .child(
                        ui_button(
                            "td-noise-btn",
                            "Generate Noise Hills",
                            ButtonVariant::Primary,
                            ButtonSize::Sm,
                            Some(Icon::Sparkles),
                        )
                        .on_click(move |_, _, cx| {
                            e_noise.borrow().asset_editor_action(
                                handle,
                                "generate_terrain_noise",
                                &json!({ "frequency": 0.06, "amplitude": max_h * 0.45, "seed": 42 }),
                            );
                            cx.refresh_windows();
                        }),
                    )
                    .into_any_element(),
            )),
    )
}

pub fn render_scriptable_object_editor(
    handle: u64,
    data: &Value,
    engine: &Rc<RefCell<EngineBridge>>,
    overlay: &Rc<RefCell<OverlayState>>,
    scroll_handle: &ScrollHandle,
) -> AnyElement {
    let class_name = json_str(data, "className", "ScriptableObject");
    let fields = data
        .get("fields")
        .and_then(|v| v.as_array())
        .cloned()
        .unwrap_or_default();

    scroll_area(
        "so-scroll",
        scroll_handle,
        AxisMode::Both,
        div()
            .p_3()
            .flex()
            .flex_col()
            .gap_2()
            .child(
                div()
                    .p_2()
                    .rounded(px(RADIUS_MD))
                    .bg(c(PANEL_BG))
                    .border_1()
                    .border_color(c(BORDER_SUBTLE))
                    .flex()
                    .items_center()
                    .justify_between()
                    .child(
                        div()
                            .flex()
                            .items_center()
                            .gap_1p5()
                            .text_size(font_xs())
                            .child(lucide_icon(Icon::Code, 14.0, ACCENT_SCRIPT_CS))
                            .child(class_name),
                    )
                    .child(ui_badge(format!("{} Fields", fields.len()), Some(ACCENT_SCRIPT_CS))),
            )
            .child(ae_card(
                "so-fields-card",
                "Reflected Properties",
                Icon::SlidersHorizontal,
                ACCENT_SCRIPT_CS,
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .when(fields.is_empty(), |d| {
                        d.child(
                            div()
                                .text_size(font_xs())
                                .text_color(c(TEXT_MUTED))
                                .child("No serialized C# fields found."),
                        )
                    })
                    .children(fields.into_iter().enumerate().map(|(i, f)| {
                        let fname = json_str(&f, "name", "Field");
                        let ftype = json_str(&f, "fieldType", "Unknown");
                        let val = f.get("value").cloned().unwrap_or(Value::Null);
                        let eng = engine.clone();
                        match ftype.as_str() {
                            "Bool" => {
                                let b = val.as_bool().unwrap_or(false);
                                ae_switch_row(
                                    gpui::ElementId::Name(format!("so-b-{i}").into()),
                                    format!("{fname} ({ftype})"),
                                    b,
                                    move |_, cx| {
                                        apply_asset_patch(
                                            &eng,
                                            handle,
                                            json!({ "fields": [{ "name": fname, "value": !b }] }),
                                            cx,
                                        );
                                    },
                                )
                            }
                            "Float" | "Double" => {
                                let fv = val.as_f64().unwrap_or(0.0) as f32;
                                ae_float_step_row(
                                    Box::leak(format!("so-f-{i}").into_boxed_str()),
                                    Box::leak(fname.into_boxed_str()),
                                    fv,
                                    0.1,
                                    -10000.0,
                                    10000.0,
                                    "",
                                    Rc::new(move |next, cx: &mut App| {
                                        apply_asset_patch(
                                            &eng,
                                            handle,
                                            json!({ "fields": [{ "name": json_str(&f, "name", ""), "value": next }] }),
                                            cx,
                                        );
                                    }),
                                )
                            }
                            "Int" | "Byte" | "SByte" | "Short" | "UShort" | "UInt" | "Long" | "ULong" | "Enum" => {
                                let iv = val.as_i64().unwrap_or(0);
                                ae_int_step_row(
                                    Box::leak(format!("so-i-{i}").into_boxed_str()),
                                    Box::leak(fname.into_boxed_str()),
                                    iv,
                                    1,
                                    -100000,
                                    100000,
                                    Rc::new(move |next, cx: &mut App| {
                                        apply_asset_patch(
                                            &eng,
                                            handle,
                                            json!({ "fields": [{ "name": json_str(&f, "name", ""), "value": next }] }),
                                            cx,
                                        );
                                    }),
                                )
                            }
                            "Color" => {
                                let col = json_vec4(&f, "value", [1.0, 1.0, 1.0, 1.0]);
                                ae_color_row(
                                    gpui::ElementId::Name(format!("so-c-{i}").into()),
                                    Box::leak(fname.into_boxed_str()),
                                    col,
                                    overlay.clone(),
                                    true,
                                    Rc::new(move |rgba, cx| {
                                        apply_asset_patch(
                                            &eng,
                                            handle,
                                            json!({ "fields": [{ "name": json_str(&f, "name", ""), "value": rgba }] }),
                                            cx,
                                        );
                                    }),
                                )
                            }
                            _ => ae_kv_row(format!("{fname} [{ftype}]"), format!("{val}")),
                        }
                    }))
                    .into_any_element(),
            )),
    )
}
