#![allow(dead_code)]

//! Material asset property editing controls.

use std::cell::RefCell;
use std::rc::Rc;

use gpui::{AnyElement, App, ParentElement, ScrollHandle, Styled, Window, div, prelude::*};
use serde_json::{Value, json};

use crate::engine::EngineBridge;
use crate::panels::asset_editors::AssetEditorPart;
use crate::panels::asset_editors::helpers::{
    ae_card, ae_color_row, ae_float_step_row, ae_kv_row, ae_pill_choice_row, apply_asset_patch,
    json_f32, json_i64, json_str, json_u64, json_vec2, json_vec4,
};
use crate::panels::asset_editors::preview_3d::{AssetPreviewState, render_asset_preview_3d};
use crate::ui::context_menu::MenuItem;
use crate::ui::controls::{ButtonSize, ButtonVariant, ui_button};
use crate::ui::icons::Icon;
use crate::ui::overlay::OverlayState;
use crate::ui::popover::{PopoverPlacement, TriggerBoundsMap, get_trigger_bounds, ui_combo_box};
use crate::ui::scrollbar::{AxisMode, scroll_area};
use crate::ui::theme::{ACCENT_MATERIAL, PANEL_BG, c};

/// Renders editable properties for a material asset.
// Material preview and editable shader parameters.
pub fn render_material_editor(
    handle: u64,
    data: &Value,
    engine: &Rc<RefCell<EngineBridge>>,
    overlay: &Rc<RefCell<OverlayState>>,
    preview_state: &Rc<RefCell<AssetPreviewState>>,
    scroll_handle: &ScrollHandle,
    trigger_bounds: &TriggerBoundsMap,
    window: &Window,
    part: AssetEditorPart,
) -> AnyElement {
    let mesh_type = json_i64(data, "previewMeshType", 0);
    let mat_type = json_i64(data, "materialType", 0);
    let cull_mode = json_i64(data, "cullMode", 0);
    let mat_name = json_str(data, "materialName", "Material");

    let base_col = json_vec4(data, "baseColor", [1.0, 1.0, 1.0, 1.0]);
    let emissive_col = json_vec4(data, "emissiveColor", [0.0, 0.0, 0.0, 1.0]);
    let coat_col = json_vec4(data, "coatColor", [1.0, 1.0, 1.0, 1.0]);
    let sss_col = json_vec4(data, "subsurfaceColor", [1.0, 1.0, 1.0, 1.0]);
    let fuzz_col = json_vec4(data, "fuzzColor", [1.0, 1.0, 1.0, 1.0]);
    let tiling = json_vec2(data, "tiling", [1.0, 1.0]);

    let metallic = json_f32(data, "metallic", 0.0);
    let roughness = json_f32(data, "roughness", 0.5);
    let occlusion = json_f32(data, "occlusionStrength", 0.0);
    let metallic_ch = json_i64(data, "metallicChannel", 2);
    let roughness_ch = json_i64(data, "roughnessChannel", 1);

    let base_weight = json_f32(data, "baseWeight", 1.0);
    let spec_weight = json_f32(data, "specularWeight", 1.0);
    let spec_ior = json_f32(data, "specularIOR", 1.5);
    let spec_aniso = json_f32(data, "specularAnisotropy", 0.0);
    let coat_weight = json_f32(data, "coatWeight", 0.0);
    let coat_rough = json_f32(data, "coatRoughness", 0.0);
    let coat_ior = json_f32(data, "coatIOR", 1.6);
    let sss_weight = json_f32(data, "subsurfaceWeight", 0.0);
    let sss_scale = json_f32(data, "subsurfaceScale", 1.0);
    let trans_weight = json_f32(data, "transmissionWeight", 0.0);
    let trans_depth = json_f32(data, "transmissionDepth", 0.0);
    let fuzz_weight = json_f32(data, "fuzzWeight", 0.0);
    let fuzz_rough = json_f32(data, "fuzzRoughness", 0.5);
    let emission_lum = json_f32(data, "emissionLuminance", 1.0);
    let alpha_cutoff = json_f32(data, "alphaCutoff", 0.5);
    let normal_scale = json_f32(data, "normalScale", 1.0);

    let mesh_labels = ["UV Sphere", "Cube", "Cylinder", "Torus", "Plane"];
    let cur_mesh_label = mesh_labels
        .get(mesh_type.clamp(0, 4) as usize)
        .copied()
        .unwrap_or("UV Sphere");

    let e_mesh = engine.clone();
    let ov_mesh = overlay.clone();
    let tb_mesh = trigger_bounds.clone();
    let e_sh = engine.clone();

    let patch_f = |key: &'static str| {
        let eng = engine.clone();
        Rc::new(move |val: f32, cx: &mut App| {
            apply_asset_patch(&eng, handle, json!({ key: val }), cx);
        }) as Rc<dyn Fn(f32, &mut App)>
    };
    let patch_c = |key: &'static str| {
        let eng = engine.clone();
        Rc::new(move |rgba: [f32; 4], cx: &mut App| {
            apply_asset_patch(&eng, handle, json!({ key: rgba }), cx);
        }) as Rc<dyn Fn([f32; 4], &mut App)>
    };

    let tex_slots = [
        ("Albedo Map", "baseColorTexture"),
        ("Normal Map", "normalTexture"),
        ("Metallic Map", "metallicTexture"),
        ("Roughness Map", "roughnessTexture"),
        ("AO Map", "occlusionTexture"),
        ("Emissive Map", "emissiveTexture"),
    ];

    // Material property cards grouped by surface, shading and textures.
    let props_body = div()
        .p_2()
        .flex()
        .flex_col()
        .gap_2()
        // Surface rendering and blending options.
        .child(ae_card(
            "mat-surf-card",
            "Surface & Blend",
            Icon::Sparkles,
            ACCENT_MATERIAL,
            div()
                .flex()
                .flex_col()
                .gap_1p5()
                .child(ae_kv_row("Material Name", mat_name))
                .child(ae_pill_choice_row(
                    "mat-blend",
                    "Blend Mode",
                    &[("Opaque", 0), ("Transparent", 1), ("Masked", 2)],
                    mat_type,
                    {
                        let eng = engine.clone();
                        move |v, cx| {
                            apply_asset_patch(&eng, handle, json!({ "materialType": v }), cx)
                        }
                    },
                ))
                .child(ae_pill_choice_row(
                    "mat-cull",
                    "Cull Mode",
                    &[("None", 0), ("Front", 1), ("Back", 2)],
                    cull_mode,
                    {
                        let eng = engine.clone();
                        move |v, cx| apply_asset_patch(&eng, handle, json!({ "cullMode": v }), cx)
                    },
                ))
                .child(ae_float_step_row(
                    "mat-alpha",
                    "Alpha Cutoff",
                    alpha_cutoff,
                    0.05,
                    0.0,
                    1.0,
                    "",
                    patch_f("alphaCutoff"),
                ))
                .child(ae_float_step_row(
                    "mat-tu",
                    "Tiling U",
                    tiling[0],
                    0.25,
                    0.05,
                    64.0,
                    "",
                    {
                        let eng = engine.clone();
                        Rc::new(move |v, cx| {
                            apply_asset_patch(&eng, handle, json!({ "tiling": [v, tiling[1]] }), cx)
                        })
                    },
                ))
                .child(ae_float_step_row(
                    "mat-tv",
                    "Tiling V",
                    tiling[1],
                    0.25,
                    0.05,
                    64.0,
                    "",
                    {
                        let eng = engine.clone();
                        Rc::new(move |v, cx| {
                            apply_asset_patch(&eng, handle, json!({ "tiling": [tiling[0], v] }), cx)
                        })
                    },
                ))
                .into_any_element(),
        ))
        // Base color and emissive material parameters.
        .child(ae_card(
            "mat-pbr-card",
            "OpenPBR Base & Emission",
            Icon::Layers,
            ACCENT_MATERIAL,
            div()
                .flex()
                .flex_col()
                .gap_1p5()
                .child(ae_color_row(
                    "mat-base-col",
                    "Base Color",
                    base_col,
                    overlay.clone(),
                    true,
                    patch_c("baseColor"),
                ))
                .child(ae_float_step_row(
                    "mat-bw",
                    "Base Weight",
                    base_weight,
                    0.05,
                    0.0,
                    1.0,
                    "",
                    patch_f("baseWeight"),
                ))
                .child(ae_float_step_row(
                    "mat-met",
                    "Metallic",
                    metallic,
                    0.05,
                    0.0,
                    1.0,
                    "",
                    patch_f("metallic"),
                ))
                .child(ae_float_step_row(
                    "mat-rgh",
                    "Roughness",
                    roughness,
                    0.05,
                    0.0,
                    1.0,
                    "",
                    patch_f("roughness"),
                ))
                .child(ae_float_step_row(
                    "mat-occ",
                    "Occlusion Strength",
                    occlusion,
                    0.05,
                    0.0,
                    1.0,
                    "",
                    patch_f("occlusionStrength"),
                ))
                .child(ae_float_step_row(
                    "mat-nrm",
                    "Normal Scale",
                    normal_scale,
                    0.1,
                    0.0,
                    4.0,
                    "",
                    patch_f("normalScale"),
                ))
                .child(ae_color_row(
                    "mat-em-col",
                    "Emissive Color",
                    emissive_col,
                    overlay.clone(),
                    false,
                    patch_c("emissiveColor"),
                ))
                .child(ae_float_step_row(
                    "mat-em-lum",
                    "Emission Luminance",
                    emission_lum,
                    0.5,
                    0.0,
                    50.0,
                    "nits",
                    patch_f("emissionLuminance"),
                ))
                .into_any_element(),
        ))
        // Advanced surface response parameters.
        .child(ae_card(
            "mat-spec-card",
            "Specular, Coat, Subsurface & Fuzz",
            Icon::Sun,
            ACCENT_MATERIAL,
            div()
                .flex()
                .flex_col()
                .gap_1p5()
                .child(ae_float_step_row(
                    "mat-sw",
                    "Specular Weight",
                    spec_weight,
                    0.05,
                    0.0,
                    2.0,
                    "",
                    patch_f("specularWeight"),
                ))
                .child(ae_float_step_row(
                    "mat-ior",
                    "Specular IOR",
                    spec_ior,
                    0.05,
                    1.0,
                    3.0,
                    "",
                    patch_f("specularIOR"),
                ))
                .child(ae_float_step_row(
                    "mat-aniso",
                    "Anisotropy",
                    spec_aniso,
                    0.05,
                    0.0,
                    1.0,
                    "",
                    patch_f("specularAnisotropy"),
                ))
                .child(ae_float_step_row(
                    "mat-cw",
                    "Coat Weight",
                    coat_weight,
                    0.05,
                    0.0,
                    1.0,
                    "",
                    patch_f("coatWeight"),
                ))
                .child(ae_float_step_row(
                    "mat-cr",
                    "Coat Roughness",
                    coat_rough,
                    0.05,
                    0.0,
                    1.0,
                    "",
                    patch_f("coatRoughness"),
                ))
                .child(ae_float_step_row(
                    "mat-cior",
                    "Coat IOR",
                    coat_ior,
                    0.05,
                    1.0,
                    3.0,
                    "",
                    patch_f("coatIOR"),
                ))
                .child(ae_color_row(
                    "mat-ccol",
                    "Coat Color",
                    coat_col,
                    overlay.clone(),
                    false,
                    patch_c("coatColor"),
                ))
                .child(ae_float_step_row(
                    "mat-ssw",
                    "Subsurface Weight",
                    sss_weight,
                    0.05,
                    0.0,
                    1.0,
                    "",
                    patch_f("subsurfaceWeight"),
                ))
                .child(ae_float_step_row(
                    "mat-sss",
                    "Subsurface Scale",
                    sss_scale,
                    0.1,
                    0.0,
                    10.0,
                    "",
                    patch_f("subsurfaceScale"),
                ))
                .child(ae_color_row(
                    "mat-scol",
                    "Subsurface Color",
                    sss_col,
                    overlay.clone(),
                    false,
                    patch_c("subsurfaceColor"),
                ))
                .child(ae_float_step_row(
                    "mat-tw",
                    "Transmission Weight",
                    trans_weight,
                    0.05,
                    0.0,
                    1.0,
                    "",
                    patch_f("transmissionWeight"),
                ))
                .child(ae_float_step_row(
                    "mat-td",
                    "Transmission Depth",
                    trans_depth,
                    0.1,
                    0.0,
                    10.0,
                    "",
                    patch_f("transmissionDepth"),
                ))
                .child(ae_float_step_row(
                    "mat-fw",
                    "Fuzz Weight",
                    fuzz_weight,
                    0.05,
                    0.0,
                    1.0,
                    "",
                    patch_f("fuzzWeight"),
                ))
                .child(ae_float_step_row(
                    "mat-fr",
                    "Fuzz Roughness",
                    fuzz_rough,
                    0.05,
                    0.0,
                    1.0,
                    "",
                    patch_f("fuzzRoughness"),
                ))
                .child(ae_color_row(
                    "mat-fcol",
                    "Fuzz Color",
                    fuzz_col,
                    overlay.clone(),
                    false,
                    patch_c("fuzzColor"),
                ))
                .into_any_element(),
        ))
        // Texture assignments and packed channel settings.
        .child(ae_card(
            "mat-tex-card",
            "Textures & Channel Packing",
            Icon::Image,
            ACCENT_MATERIAL,
            div()
                .flex()
                .flex_col()
                .gap_1p5()
                .child(ae_pill_choice_row(
                    "mat-met-ch",
                    "Metallic Channel",
                    &[("R", 0), ("G", 1), ("B", 2), ("A", 3)],
                    metallic_ch,
                    {
                        let eng = engine.clone();
                        move |v, cx| {
                            apply_asset_patch(&eng, handle, json!({ "metallicChannel": v }), cx)
                        }
                    },
                ))
                .child(ae_pill_choice_row(
                    "mat-rgh-ch",
                    "Roughness Channel",
                    &[("R", 0), ("G", 1), ("B", 2), ("A", 3)],
                    roughness_ch,
                    {
                        let eng = engine.clone();
                        move |v, cx| {
                            apply_asset_patch(&eng, handle, json!({ "roughnessChannel": v }), cx)
                        }
                    },
                ))
                .children(tex_slots.into_iter().map(|(lbl, key)| {
                    let h_val = json_u64(data, key, 0);
                    let eng_set = engine.clone();
                    crate::ui::asset_slot::ui_asset_slot(
                        format!("mat-{handle}-{key}"),
                        lbl,
                        h_val,
                        &["Texture"],
                        true,
                        engine,
                        overlay,
                        move |new_h, cx| {
                            apply_asset_patch(&eng_set, handle, json!({ key: new_h }), cx);
                        },
                    )
                }))
                .into_any_element(),
        ));

    if part == AssetEditorPart::Inspector {
        return div()
            .size_full()
            .bg(c(PANEL_BG))
            .child(scroll_area(
                "mat-props-scroll",
                scroll_handle,
                AxisMode::Both,
                props_body,
            ))
            .into_any_element();
    }

    div()
        .size_full()
        .p_2()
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
                        "mat-preview-mesh",
                        cur_mesh_label,
                        Some(Icon::Box),
                        false,
                        None,
                        format!("mat-mesh-{handle}"),
                        tb_mesh.clone(),
                    )
                    .on_click(move |ev: &gpui::ClickEvent, _, cx| {
                        let bounds = get_trigger_bounds(
                            &tb_mesh,
                            &format!("mat-mesh-{handle}"),
                            ev.position(),
                        );
                        let items: Vec<MenuItem> = mesh_labels
                            .iter()
                            .enumerate()
                            .map(|(idx, &lbl)| {
                                let eng = e_mesh.clone();
                                MenuItem::toggle(lbl, mesh_type == idx as i64, move |_, cx| {
                                    apply_asset_patch(
                                        &eng,
                                        handle,
                                        json!({ "previewMeshType": idx }),
                                        cx,
                                    );
                                })
                            })
                            .collect();
                        ov_mesh.borrow_mut().open_anchored_menu(
                            bounds,
                            PopoverPlacement::BottomStart,
                            items,
                        );
                        cx.refresh_windows();
                    }),
                )
                .child(
                    ui_button(
                        "mat-reload-shaders",
                        "Reload Shaders",
                        ButtonVariant::Secondary,
                        ButtonSize::Xs,
                        Some(Icon::RefreshCw),
                    )
                    .on_click(move |_, _, cx| {
                        e_sh.borrow()
                            .asset_editor_action(handle, "reload_shaders", &json!({}));
                        cx.refresh_windows();
                    }),
                ),
        )
        .child(div().flex_1().min_h_0().child(render_asset_preview_3d(
            "mat-prev",
            handle,
            engine,
            preview_state,
            window,
        )))
        .into_any_element()
}
