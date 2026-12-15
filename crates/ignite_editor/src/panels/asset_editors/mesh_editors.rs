#![allow(dead_code)]

use std::cell::RefCell;
use std::rc::Rc;

use gpui::{AnyElement, ParentElement, ScrollHandle, Styled, Window, div, prelude::*, px};
use serde_json::{Value, json};

use crate::engine::EngineBridge;
use crate::panels::asset_editors::helpers::{
    ae_card, ae_float_step_row, ae_int_step_row, ae_kv_row, ae_switch_row, apply_asset_patch,
    json_bool, json_f32, json_i64, json_u64,
};
use crate::panels::asset_editors::preview_3d::{AssetPreviewState, render_asset_preview_3d};
use crate::ui::context_menu::MenuItem;
use crate::ui::controls::{ButtonSize, ButtonVariant, segmented_pill, ui_button};
use crate::ui::icons::Icon;
use crate::ui::overlay::OverlayState;
use crate::ui::popover::{
    PopoverPlacement, TriggerBoundsMap, get_trigger_bounds, ui_combo_box,
};
use crate::ui::scrollbar::{AxisMode, scroll_area};
use crate::ui::theme::{
    ACCENT_MATERIAL, ACCENT_MESH, BORDER_SUBTLE, PANEL_BG, SURFACE, TEXT_MUTED, TEXT_SECONDARY, c,
    font_xs,
};

pub fn render_static_mesh_editor(
    handle: u64,
    data: &Value,
    engine: &Rc<RefCell<EngineBridge>>,
    overlay: &Rc<RefCell<OverlayState>>,
    preview_state: &Rc<RefCell<AssetPreviewState>>,
    scroll_handle: &ScrollHandle,
    trigger_bounds: &TriggerBoundsMap,
    window: &Window,
) -> AnyElement {
    let wireframe = json_bool(data, "wireframe", false);
    let forced_lod = json_i64(data, "forcedLod", -1);
    let lod_count = json_u64(data, "lodCount", 1);
    let total_verts = json_u64(data, "totalVertices", 0);
    let total_tris = json_u64(data, "totalTriangles", 0);

    let last_lod = json_u64(data, "lastPreviewLod", 0);
    let last_screen = json_f32(data, "lastPreviewScreenSize", 1.0);
    let last_tris = json_u64(data, "lastPreviewTris", total_tris);
    let last_verts = json_u64(data, "lastPreviewVerts", total_verts);

    let lod_settings = data.get("lodSettings").cloned().unwrap_or_default();
    let auto_gen = json_bool(&lod_settings, "autoGenerate", true);
    let target_lods = json_i64(&lod_settings, "lodCount", 4);
    let lod_bias = json_f32(&lod_settings, "lodBias", 0.0);

    let lod_rows = data
        .get("lods")
        .and_then(|v| v.as_array())
        .cloned()
        .unwrap_or_default();
    let submeshes = data
        .get("submeshes")
        .and_then(|v| v.as_array())
        .cloned()
        .unwrap_or_default();

    let e_wf = engine.clone();
    let e_lod = engine.clone();
    let ov_lod = overlay.clone();
    let tb_lod = trigger_bounds.clone();
    let e_gen = engine.clone();
    let e_clr = engine.clone();

    let lod_label = if forced_lod < 0 {
        "Forced LOD: Auto".to_string()
    } else {
        format!("Forced LOD: {forced_lod}")
    };

    let props_body = div()
        .p_2()
        .flex()
        .flex_col()
        .gap_2()
        .child(ae_card(
            "sm-stats-card",
            "Mesh & Live LOD Metrics",
            Icon::Box,
            ACCENT_MESH,
            div()
                .flex()
                .flex_col()
                .gap_1()
                .child(ae_kv_row("Total Vertices", format!("{total_verts}")))
                .child(ae_kv_row("Base Triangles", format!("{total_tris}")))
                .child(ae_kv_row("LOD Levels", format!("{lod_count}")))
                .child(ae_kv_row(
                    "Active Preview LOD",
                    format!("LOD {last_lod} (screen {last_screen:.2}, {last_tris} tris / {last_verts} verts)"),
                ))
                .into_any_element(),
        ))
        .child(ae_card(
            "sm-lod-cfg",
            "LOD Generation (meshoptimizer)",
            Icon::Layers,
            ACCENT_MESH,
            div()
                .flex()
                .flex_col()
                .gap_1p5()
                .child(ae_switch_row("sm-auto-lod", "Auto Generate LODs", auto_gen, {
                    let eng = engine.clone();
                    let mut next = lod_settings.clone();
                    next["autoGenerate"] = json!(!auto_gen);
                    move |_, cx| apply_asset_patch(&eng, handle, json!({ "lodSettings": next }), cx)
                }))
                .child(ae_int_step_row(
                    "sm-lod-cnt",
                    "Target LOD Count",
                    target_lods,
                    1,
                    1,
                    6,
                    {
                        let eng = engine.clone();
                        let base = lod_settings.clone();
                        Rc::new(move |val, cx| {
                            let mut next = base.clone();
                            next["lodCount"] = json!(val);
                            apply_asset_patch(&eng, handle, json!({ "lodSettings": next }), cx);
                        })
                    },
                ))
                .child(ae_float_step_row(
                    "sm-lod-bias",
                    "LOD Bias",
                    lod_bias,
                    0.25,
                    -2.0,
                    2.0,
                    "",
                    {
                        let eng = engine.clone();
                        let base = lod_settings.clone();
                        Rc::new(move |val, cx| {
                            let mut next = base.clone();
                            next["lodBias"] = json!(val);
                            apply_asset_patch(&eng, handle, json!({ "lodSettings": next }), cx);
                        })
                    },
                ))
                .child(
                    div()
                        .flex()
                        .items_center()
                        .gap_1p5()
                        .child(
                            ui_button(
                                "sm-gen-lods",
                                "Generate LODs",
                                ButtonVariant::Primary,
                                ButtonSize::Xs,
                                Some(Icon::Sparkles),
                            )
                            .on_click(move |_, _, cx| {
                                e_gen
                                    .borrow()
                                    .asset_editor_action(handle, "generate_lods", &json!({}));
                                cx.refresh_windows();
                            }),
                        )
                        .child(
                            ui_button(
                                "sm-clr-lods",
                                "Clear LODs",
                                ButtonVariant::Secondary,
                                ButtonSize::Xs,
                                Some(Icon::Trash2),
                            )
                            .on_click(move |_, _, cx| {
                                e_clr
                                    .borrow()
                                    .asset_editor_action(handle, "clear_lods", &json!({}));
                                cx.refresh_windows();
                            }),
                        ),
                )
                .into_any_element(),
        ))
        .child(ae_card(
            "sm-lod-tbl",
            "LOD Table",
            Icon::Grid2x2,
            ACCENT_MESH,
            div()
                .flex()
                .flex_col()
                .gap_1()
                .children(lod_rows.iter().enumerate().map(|(i, row)| {
                    let l = json_u64(row, "lod", i as u64);
                    let ss = json_f32(row, "screenSize", 1.0);
                    let ratio = json_f32(row, "targetRatio", 1.0);
                    let tris = json_u64(row, "triangles", 0);
                    let verts = json_u64(row, "vertices", 0);
                    div()
                        .h(px(22.0))
                        .px_1p5()
                        .rounded(px(4.0))
                        .bg(c(SURFACE))
                        .flex()
                        .items_center()
                        .justify_between()
                        .text_size(font_xs())
                        .child(div().text_color(c(ACCENT_MESH)).child(format!("LOD {l}")))
                        .child(div().text_color(c(TEXT_SECONDARY)).child(format!("Scr {ss:.2}")))
                        .child(div().text_color(c(TEXT_SECONDARY)).child(format!("{}%", (ratio * 100.0).round())))
                        .child(div().text_color(c(TEXT_MUTED)).child(format!("{tris} tris / {verts} v")))
                }))
                .into_any_element(),
        ))
        .child(ae_card(
            "sm-submeshes",
            "Submesh Material Slots",
            Icon::Sparkles,
            ACCENT_MATERIAL,
            div()
                .flex()
                .flex_col()
                .gap_1()
                .children(submeshes.iter().map(|s| {
                    let idx = json_u64(s, "index", 0);
                    let name = s.get("name").and_then(|v| v.as_str()).unwrap_or("Submesh");
                    let mat_h = json_u64(s, "materialHandle", 0);
                    let eng_m = engine.clone();
                    crate::ui::asset_slot::ui_asset_slot(
                        format!("sm-{handle}-submat-{idx}"),
                        format!("[{idx}] {name}"),
                        mat_h,
                        &["Material"],
                        true,
                        engine,
                        overlay,
                        move |new_h, cx| {
                            apply_asset_patch(
                                &eng_m,
                                handle,
                                json!({ "submeshMaterials": [{ "index": idx, "materialHandle": new_h }] }),
                                cx,
                            );
                        },
                    )
                }))
                .into_any_element(),
        ));

    div()
        .size_full()
        .flex()
        .flex_row()
        .child(
            div()
                .w(px(340.0))
                .h_full()
                .p_2()
                .border_r_1()
                .border_color(c(BORDER_SUBTLE))
                .flex()
                .flex_col()
                .gap_2()
                .child(
                    div()
                        .flex()
                        .items_center()
                        .justify_between()
                        .gap_1p5()
                        .child(
                            ui_combo_box(
                                "sm-forced-lod",
                                lod_label,
                                Some(Icon::Layers),
                                false,
                                None,
                                format!("sm-lod-{handle}"),
                                tb_lod.clone(),
                            )
                            .on_click(move |ev: &gpui::ClickEvent, _, cx| {
                                let bounds =
                                    get_trigger_bounds(&tb_lod, &format!("sm-lod-{handle}"), ev.position());
                                let mut items = vec![{
                                    let eng = e_lod.clone();
                                    MenuItem::toggle("Auto", forced_lod < 0, move |_, cx| {
                                        apply_asset_patch(&eng, handle, json!({ "forcedLod": -1 }), cx);
                                    })
                                }];
                                for idx in 0..(lod_count.min(6) as i64) {
                                    let eng = e_lod.clone();
                                    items.push(MenuItem::toggle(
                                        format!("LOD {idx}"),
                                        forced_lod == idx,
                                        move |_, cx| {
                                            apply_asset_patch(
                                                &eng,
                                                handle,
                                                json!({ "forcedLod": idx }),
                                                cx,
                                            );
                                        },
                                    ));
                                }
                                ov_lod.borrow_mut().open_anchored_menu(
                                    bounds,
                                    PopoverPlacement::BottomStart,
                                    items,
                                );
                                cx.refresh_windows();
                            }),
                        )
                        .child(
                            segmented_pill("sm-wf", "Wireframe", Some(Icon::Grid2x2), wireframe)
                                .on_click(move |_, _, cx| {
                                    apply_asset_patch(
                                        &e_wf,
                                        handle,
                                        json!({ "wireframe": !wireframe }),
                                        cx,
                                    );
                                }),
                        ),
                )
                .child(
                    div().flex_1().min_h_0().child(render_asset_preview_3d(
                        "sm-prev",
                        handle,
                        engine,
                        preview_state,
                        window,
                    )),
                ),
        )
        .child(
            div()
                .flex_1()
                .min_w_0()
                .h_full()
                .bg(c(PANEL_BG))
                .child(scroll_area(
                    "sm-props-scroll",
                    scroll_handle,
                    AxisMode::Both,
                    props_body,
                )),
        )
        .into_any_element()
}
