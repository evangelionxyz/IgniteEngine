#![allow(dead_code)]

//! Lightweight editors for texture, scriptable-object, and terrain assets.

use std::cell::RefCell;
use std::rc::Rc;
use std::sync::Arc;

use gpui::{
    AnyElement, App, ObjectFit, ParentElement, RenderImage, ScrollHandle, Styled, div, img,
    prelude::*, px,
};
use serde_json::{Value, json};

use crate::engine::EngineBridge;
use crate::panels::asset_editors::AssetEditorPart;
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
    ACCENT_ENVIRONMENT, ACCENT_MATERIAL, ACCENT_SCRIPT_CS, ACCENT_SCRIPT_LUA, BG, BORDER_SUBTLE,
    FONT_MONO, PANEL_BG, RADIUS_MD, SURFACE, TEXT_MUTED, TEXT_SECONDARY, c, font_xs,
};

/// Renders the editable properties of a 2D material asset.
// 2D material preview and property controls.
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
                    .child(ui_badge(
                        if mtype == 0 {
                            "Unlit 2D Preview"
                        } else {
                            "Lit 2D Preview"
                        },
                        None,
                    )),
            )
            // 2D material color and rendering properties.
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
                            move |v, cx| {
                                apply_asset_patch(&eng, handle, json!({ "material2DType": v }), cx)
                            }
                        },
                    ))
                    .child(ae_color_row(
                        "m2d-base",
                        "Base Color",
                        base_col,
                        overlay.clone(),
                        true,
                        {
                            let eng = engine.clone();
                            Rc::new(move |rgba, cx| {
                                apply_asset_patch(&eng, handle, json!({ "baseColor": rgba }), cx)
                            })
                        },
                    ))
                    .child(ae_color_row(
                        "m2d-add",
                        "Additive Color",
                        add_col,
                        overlay.clone(),
                        true,
                        {
                            let eng = engine.clone();
                            Rc::new(move |rgba, cx| {
                                apply_asset_patch(
                                    &eng,
                                    handle,
                                    json!({ "additiveColor": rgba }),
                                    cx,
                                )
                            })
                        },
                    ))
                    .child(ae_float_step_row(
                        "m2d-tu",
                        "Tiling X",
                        tiling[0],
                        0.25,
                        0.05,
                        64.0,
                        "",
                        {
                            let eng = engine.clone();
                            Rc::new(move |v, cx| {
                                apply_asset_patch(
                                    &eng,
                                    handle,
                                    json!({ "tilingFactor": [v, tiling[1]] }),
                                    cx,
                                )
                            })
                        },
                    ))
                    .child(ae_float_step_row(
                        "m2d-tv",
                        "Tiling Y",
                        tiling[1],
                        0.25,
                        0.05,
                        64.0,
                        "",
                        {
                            let eng = engine.clone();
                            Rc::new(move |v, cx| {
                                apply_asset_patch(
                                    &eng,
                                    handle,
                                    json!({ "tilingFactor": [tiling[0], v] }),
                                    cx,
                                )
                            })
                        },
                    ))
                    .child(ae_switch_row("m2d-fx", "Flip X", flip_x, {
                        let eng = engine.clone();
                        move |_, cx| {
                            apply_asset_patch(&eng, handle, json!({ "flipX": !flip_x }), cx)
                        }
                    }))
                    .child(ae_switch_row("m2d-fy", "Flip Y", flip_y, {
                        let eng = engine.clone();
                        move |_, cx| {
                            apply_asset_patch(&eng, handle, json!({ "flipY": !flip_y }), cx)
                        }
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
                                apply_asset_patch(
                                    &eng,
                                    handle,
                                    json!({ "textureHandle": new_h }),
                                    cx,
                                );
                            }
                        },
                    ))
                    .into_any_element(),
            )),
    )
}

/// Renders a texture asset preview and its sampling/import settings.
// Texture preview and import settings.
pub fn render_texture_editor(
    handle: u64,
    data: &Value,
    engine: &Rc<RefCell<EngineBridge>>,
    scroll_handle: &ScrollHandle,
    part: AssetEditorPart,
    preview_image: Option<Arc<RenderImage>>,
    on_reimport: Rc<dyn Fn(&mut App)>,
) -> AnyElement {
    let w = json_i64(data, "width", 0);
    let h = json_i64(data, "height", 0);
    let channels = json_i64(data, "channels", 4);
    let mips = json_i64(data, "mipLevels", 1).max(1);
    let array_size = json_i64(data, "arraySize", 1).max(1);
    let sample_count = json_i64(data, "sampleCount", 1).max(1);
    let sample_quality = json_i64(data, "sampleQuality", 0).max(0);
    let format_name = json_str(data, "formatName", "RGBA8_UNORM");
    let import_fmt_name = json_str(data, "importFormatName", "RGBA8_UNORM");
    let import_fmt_idx = if import_fmt_name == "RGBA32_SFLOAT" {
        1
    } else {
        0
    };
    let gpu_bytes = json_u64(data, "gpuBytes", 0);
    let src = json_str(data, "sourcePath", "");
    let flip = json_bool(data, "flip", false);
    let linear = json_bool(data, "linearFilter", true);
    let keep_cpu = json_bool(data, "keepCpuData", false);
    let keep_init = json_bool(data, "keepInitialState", true);
    let addr_u = json_i64(data, "addressU", 2);
    let addr_v = json_i64(data, "addressV", 2);
    let addr_w = json_i64(data, "addressW", 2);

    if part == AssetEditorPart::Canvas {
        let eng_re = engine.clone();
        let reimp_cb = on_reimport.clone();
        return div()
            .size_full()
            .bg(c(BG))
            .flex()
            .flex_col()
            .child(
                div()
                    .h(px(30.0))
                    .px_3()
                    .bg(c(PANEL_BG))
                    .border_b_1()
                    .border_color(c(BORDER_SUBTLE))
                    .flex()
                    .items_center()
                    .justify_between()
                    .child(
                        div()
                            .flex()
                            .items_center()
                            .gap_2()
                            .text_size(font_xs())
                            .text_color(c(TEXT_SECONDARY))
                            .child(ui_badge(format!("{w} x {h}"), Some(ACCENT_MATERIAL)))
                            .child(format!("{channels} ch"))
                            .child(format!("{mips} mips"))
                            .child(format_name)
                            .child(format!("{:.1} KB GPU", gpu_bytes as f64 / 1024.0)),
                    )
                    .child(
                        ui_button(
                            "tex-canvas-reimport",
                            "ReImport",
                            ButtonVariant::Primary,
                            ButtonSize::Xs,
                            Some(Icon::RefreshCw),
                        )
                        .on_click(move |_, _, cx| {
                            eng_re.borrow().asset_editor_action(
                                handle,
                                "reimport_texture",
                                &json!({}),
                            );
                            reimp_cb(cx);
                            cx.refresh_windows();
                        }),
                    ),
            )
            .child(
                div()
                    .flex_1()
                    .min_h_0()
                    .p_4()
                    .flex()
                    .items_center()
                    .justify_center()
                    .child(
                        div()
                            .size_full()
                            .rounded(px(RADIUS_MD))
                            .bg(c(SURFACE))
                            .border_1()
                            .border_color(c(BORDER_SUBTLE))
                            .flex()
                            .items_center()
                            .justify_center()
                            .overflow_hidden()
                            .p_3()
                            .when_some(preview_image, |d, rimg| {
                                d.child(
                                    img(rimg)
                                        .max_w_full()
                                        .max_h_full()
                                        .object_fit(ObjectFit::Contain),
                                )
                            })
                            .when_some(
                                if w <= 0 || h <= 0 {
                                    Some("No texture data loaded")
                                } else {
                                    None
                                },
                                |d, msg| {
                                    d.child(
                                        div()
                                            .flex()
                                            .flex_col()
                                            .items_center()
                                            .gap_2()
                                            .text_size(font_xs())
                                            .text_color(c(TEXT_MUTED))
                                            .child(lucide_icon(Icon::Image, 36.0, ACCENT_MATERIAL))
                                            .child(msg),
                                    )
                                },
                            ),
                    ),
            )
            .into_any_element();
    }

    let wrap_opts: &[(&str, i64)] = &[("Repeat", 0), ("Mirror", 1), ("Clamp", 2), ("Border", 3)];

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
                                    .child(format!("{w} x {h} px ({channels} ch)"))
                                    .child(div().text_color(c(TEXT_MUTED)).child(format!(
                                        "{format_name}  |  {:.1} KB GPU",
                                        gpu_bytes as f64 / 1024.0
                                    ))),
                            ),
                    ),
            )
            // Source dimensions and texture format information.
            .child(ae_card(
                "tex-info-card",
                "Texture Info",
                Icon::Info,
                ACCENT_MATERIAL,
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(ae_kv_row("Source", src))
                    .child(ae_kv_row("Dimensions", format!("{w} x {h}")))
                    .child(ae_kv_row("Channels", format!("{channels}")))
                    .child(ae_kv_row("GPU Format", format_name))
                    .into_any_element(),
            ))
            // Import options that affect the generated texture.
            .child(ae_card(
                "tex-meta-card",
                "Texture Import Settings",
                Icon::Settings,
                ACCENT_MATERIAL,
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(ae_int_step_row(
                        "tex-mips",
                        "Mip Levels",
                        mips,
                        1,
                        1,
                        16,
                        Rc::new({
                            let eng = engine.clone();
                            move |v, cx| {
                                apply_asset_patch(&eng, handle, json!({ "mipLevels": v }), cx)
                            }
                        }),
                    ))
                    .child(ae_int_step_row(
                        "tex-arr",
                        "Array Size",
                        array_size,
                        1,
                        1,
                        64,
                        Rc::new({
                            let eng = engine.clone();
                            move |v, cx| {
                                apply_asset_patch(&eng, handle, json!({ "arraySize": v }), cx)
                            }
                        }),
                    ))
                    .child(ae_int_step_row(
                        "tex-sc",
                        "Sample Count",
                        sample_count,
                        1,
                        1,
                        16,
                        Rc::new({
                            let eng = engine.clone();
                            move |v, cx| {
                                apply_asset_patch(&eng, handle, json!({ "sampleCount": v }), cx)
                            }
                        }),
                    ))
                    .child(ae_int_step_row(
                        "tex-sq",
                        "Sample Quality",
                        sample_quality,
                        1,
                        0,
                        16,
                        Rc::new({
                            let eng = engine.clone();
                            move |v, cx| {
                                apply_asset_patch(&eng, handle, json!({ "sampleQuality": v }), cx)
                            }
                        }),
                    ))
                    .child(ae_pill_choice_row(
                        "tex-fmt",
                        "Import Format",
                        &[("RGBA8_UNORM", 0), ("RGBA32_SFLOAT", 1)],
                        import_fmt_idx,
                        {
                            let eng = engine.clone();
                            move |v, cx| {
                                let name = if v == 1 {
                                    "RGBA32_SFLOAT"
                                } else {
                                    "RGBA8_UNORM"
                                };
                                apply_asset_patch(
                                    &eng,
                                    handle,
                                    json!({ "importFormatName": name }),
                                    cx,
                                );
                            }
                        },
                    ))
                    .child(ae_pill_choice_row(
                        "tex-addru",
                        "Wrap U",
                        wrap_opts,
                        addr_u,
                        {
                            let eng = engine.clone();
                            move |v, cx| {
                                apply_asset_patch(&eng, handle, json!({ "addressU": v }), cx)
                            }
                        },
                    ))
                    .child(ae_pill_choice_row(
                        "tex-addrv",
                        "Wrap V",
                        wrap_opts,
                        addr_v,
                        {
                            let eng = engine.clone();
                            move |v, cx| {
                                apply_asset_patch(&eng, handle, json!({ "addressV": v }), cx)
                            }
                        },
                    ))
                    .child(ae_pill_choice_row(
                        "tex-addrw",
                        "Wrap W",
                        wrap_opts,
                        addr_w,
                        {
                            let eng = engine.clone();
                            move |v, cx| {
                                apply_asset_patch(&eng, handle, json!({ "addressW": v }), cx)
                            }
                        },
                    ))
                    .child(ae_switch_row("tex-lin", "Linear Filtering", linear, {
                        let eng = engine.clone();
                        move |_, cx| {
                            apply_asset_patch(&eng, handle, json!({ "linearFilter": !linear }), cx)
                        }
                    }))
                    .child(ae_switch_row("tex-flip", "Flip Vertically", flip, {
                        let eng = engine.clone();
                        move |_, cx| apply_asset_patch(&eng, handle, json!({ "flip": !flip }), cx)
                    }))
                    .child(ae_switch_row("tex-cpu", "Keep CPU Data", keep_cpu, {
                        let eng = engine.clone();
                        move |_, cx| {
                            apply_asset_patch(&eng, handle, json!({ "keepCpuData": !keep_cpu }), cx)
                        }
                    }))
                    .child(ae_switch_row(
                        "tex-init",
                        "Keep Initial State",
                        keep_init,
                        {
                            let eng = engine.clone();
                            move |_, cx| {
                                apply_asset_patch(
                                    &eng,
                                    handle,
                                    json!({ "keepInitialState": !keep_init }),
                                    cx,
                                )
                            }
                        },
                    ))
                    .into_any_element(),
            )),
    )
}

/// Renders the editable fields of a terrain-data asset.
// Terrain data properties and preview controls.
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
        crate::ui::panel_layout::asset_property_stack()
            // Terrain dimensions and height data settings.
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
            // Controls for generating terrain height data.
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

/// Renders serialized fields for a scriptable-object asset.
// Scriptable object property fields.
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
            // Editable fields exposed by the scriptable object.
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

/// Launches a file or solution with the OS default handler (non-blocking).
fn open_with_default_app(path: &str) {
    if path.is_empty() {
        return;
    }
    #[cfg(target_os = "windows")]
    {
        let _ = std::process::Command::new("cmd")
            .args(["/C", "start", "", path])
            .spawn();
    }
    #[cfg(not(target_os = "windows"))]
    {
        let _ = std::process::Command::new("xdg-open").arg(path).spawn();
    }
}

/// Renders a script asset preview/inspector for C# (`.cs`) and Lua (`.lua`) assets.
///
/// In `AssetEditorPart::Inspector`, NEVER renders raw source code — only metadata and
/// exposed serialized fields with their default values.
pub fn render_script_asset_editor(
    handle: u64,
    data: &Value,
    asset_type: &str,
    part: AssetEditorPart,
    scroll_handle: &ScrollHandle,
) -> AnyElement {
    let is_csharp = asset_type == "CSharpScript";
    let lang_label = if is_csharp { "C#" } else { "Lua 5.4" };
    let lang_accent = if is_csharp {
        ACCENT_SCRIPT_CS
    } else {
        ACCENT_SCRIPT_LUA
    };

    let rel_path = json_str(data, "filepath", "");
    let abs_path = json_str(data, "absolutePath", &rel_path);
    let solution_path = json_str(data, "solutionPath", "");
    let class_name = json_str(data, "className", "");
    let line_count = json_u64(data, "lineCount", 0);

    // Inspector mode: metadata + exposed serialized fields ONLY (no source code).
    if part == AssetEditorPart::Inspector {
        let exposed = data
            .get("exposedFields")
            .and_then(|v| v.as_array())
            .cloned()
            .unwrap_or_default();
        let open_file_path = abs_path.clone();
        let open_slnx_path = solution_path.clone();

        let mut meta = div()
            .flex()
            .flex_col()
            .gap_1()
            .child(ae_kv_row("Language", lang_label))
            .child(ae_kv_row("Lines", format!("{line_count}")));
        if !class_name.is_empty() {
            meta = meta.child(ae_kv_row("Class", class_name));
        }
        if !rel_path.is_empty() {
            meta = meta.child(ae_kv_row("Path", rel_path));
        }

        let fields_body: AnyElement = if exposed.is_empty() {
            div()
                .text_size(font_xs())
                .text_color(c(TEXT_MUTED))
                .child(if is_csharp {
                    "No exposed fields found. Mark fields with [SerializeField] or public and rebuild C#."
                } else {
                    "No exposed fields declared. Add decorated fields to the Lua script table."
                })
                .into_any_element()
        } else {
            div()
                .flex()
                .flex_col()
                .gap_1()
                .children(exposed.iter().map(|f| {
                    let fname = json_str(f, "name", "field");
                    let ftype = json_str(f, "type", "Any");
                    let def_val = f
                        .get("defaultValue")
                        .map(format_script_default_value)
                        .unwrap_or_else(|| "—".to_string());
                    div()
                        .px_2()
                        .py_1()
                        .rounded(px(RADIUS_MD))
                        .bg(c(SURFACE))
                        .border_1()
                        .border_color(c(BORDER_SUBTLE))
                        .flex()
                        .items_center()
                        .justify_between()
                        .gap_2()
                        .child(
                            div()
                                .flex()
                                .items_center()
                                .gap_1p5()
                                .min_w_0()
                                .child(
                                    div()
                                        .text_size(font_xs())
                                        .text_color(c(TEXT_SECONDARY))
                                        .truncate()
                                        .child(fname),
                                )
                                .child(ui_badge(ftype, Some(lang_accent))),
                        )
                        .child(
                            div()
                                .text_size(font_xs())
                                .font_family(FONT_MONO)
                                .text_color(c(TEXT_MUTED))
                                .child(def_val),
                        )
                }))
                .into_any_element()
        };

        let mut actions = div().flex().items_center().gap_1p5().child(
            ui_button(
                gpui::ElementId::Name(format!("script-insp-open-{handle}").into()),
                "Open File",
                ButtonVariant::Secondary,
                ButtonSize::Xs,
                Some(Icon::ExternalLink),
            )
            .on_click(move |_, _, _| open_with_default_app(&open_file_path)),
        );
        if is_csharp && !solution_path.is_empty() {
            actions = actions.child(
                ui_button(
                    gpui::ElementId::Name(format!("script-insp-slnx-{handle}").into()),
                    "Open .slnx",
                    ButtonVariant::Primary,
                    ButtonSize::Xs,
                    Some(Icon::Code),
                )
                .on_click(move |_, _, _| open_with_default_app(&open_slnx_path)),
            );
        }

        return scroll_area(
            gpui::ElementId::Name(format!("script-insp-scroll-{handle}").into()),
            scroll_handle,
            AxisMode::Vertical,
            div()
                .p_2()
                .flex()
                .flex_col()
                .gap_2()
                .child(ae_card(
                    "script-insp-meta",
                    "Script Asset",
                    Icon::Code,
                    lang_accent,
                    meta.into_any_element(),
                ))
                .child(ae_card(
                    "script-insp-fields",
                    "Exposed Serialized Fields",
                    Icon::SlidersHorizontal,
                    lang_accent,
                    fields_body,
                ))
                .child(actions),
        );
    }

    let source = json_str(data, "source", "");

    let lines: Vec<String> = if source.is_empty() {
        Vec::new()
    } else {
        source
            .split('\n')
            .map(|l| l.strip_suffix('\r').unwrap_or(l).to_string())
            .collect()
    };
    let display_lines = if line_count > 0 {
        line_count as usize
    } else {
        lines.len()
    };

    let open_file_path = abs_path.clone();
    let open_slnx_path = solution_path.clone();

    let mut header_actions = div().flex().items_center().gap_1p5().child(
        ui_button(
            gpui::ElementId::Name(format!("script-open-file-{handle}").into()),
            "Open File",
            ButtonVariant::Secondary,
            ButtonSize::Xs,
            Some(Icon::ExternalLink),
        )
        .on_click(move |_, _, _| {
            open_with_default_app(&open_file_path);
        }),
    );

    if is_csharp && !solution_path.is_empty() {
        header_actions = header_actions.child(
            ui_button(
                gpui::ElementId::Name(format!("script-open-slnx-{handle}").into()),
                "Open Solution (.slnx)",
                ButtonVariant::Primary,
                ButtonSize::Xs,
                Some(Icon::Code),
            )
            .on_click(move |_, _, _| {
                open_with_default_app(&open_slnx_path);
            }),
        );
    }

    let code_body = if lines.is_empty() {
        div()
            .p_4()
            .text_size(font_xs())
            .font_family(FONT_MONO)
            .text_color(c(TEXT_MUTED))
            .child("(empty file)")
            .into_any_element()
    } else {
        div()
            .p_2()
            .flex()
            .flex_col()
            .gap_0p5()
            .children(lines.into_iter().enumerate().map(|(idx, line)| {
                div()
                    .flex()
                    .items_start()
                    .gap_3()
                    .px_1()
                    .child(
                        div()
                            .w(px(40.0))
                            .flex_shrink_0()
                            .text_right()
                            .text_size(font_xs())
                            .font_family(FONT_MONO)
                            .text_color(c(TEXT_MUTED))
                            .child(format!("{}", idx + 1)),
                    )
                    .child(
                        div()
                            .flex_1()
                            .whitespace_nowrap()
                            .text_size(font_xs())
                            .font_family(FONT_MONO)
                            .text_color(c(TEXT_SECONDARY))
                            .child(if line.is_empty() {
                                " ".to_string()
                            } else {
                                line
                            }),
                    )
            }))
            .into_any_element()
    };

    div()
        .size_full()
        .bg(c(BG))
        .flex()
        .flex_col()
        .min_h_0()
        .child(
            div()
                .px_3()
                .py_1p5()
                .bg(c(PANEL_BG))
                .border_b_1()
                .border_color(c(BORDER_SUBTLE))
                .flex()
                .items_center()
                .justify_between()
                .gap_2()
                .child(
                    div()
                        .flex()
                        .items_center()
                        .gap_2()
                        .min_w_0()
                        .child(lucide_icon(Icon::Code, 13.0, lang_accent))
                        .child(ui_badge(lang_label, Some(lang_accent)))
                        .child(
                            div()
                                .text_size(font_xs())
                                .text_color(c(TEXT_MUTED))
                                .child(format!("{display_lines} lines")),
                        ),
                )
                .child(header_actions),
        )
        .child(div().flex_1().min_h_0().child(scroll_area(
            gpui::ElementId::Name(format!("script-view-scroll-{handle}").into()),
            scroll_handle,
            AxisMode::Both,
            code_body,
        )))
        .into_any_element()
}

fn format_script_default_value(v: &Value) -> String {
    match v {
        Value::Null => "null".to_string(),
        Value::Bool(b) => b.to_string(),
        Value::Number(n) => n.to_string(),
        Value::String(s) => format!("\"{s}\""),
        Value::Array(arr) => {
            let parts: Vec<String> = arr.iter().map(format_script_default_value).collect();
            format!("({})", parts.join(", "))
        }
        other => other.to_string(),
    }
}
