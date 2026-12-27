#![allow(dead_code)]

//! Widget canvas editor state and rendering.

use std::cell::RefCell;
use std::rc::Rc;

use gpui::{
    AnyElement, ElementId, InteractiveElement, ParentElement, ScrollHandle, Styled, Window, div,
    prelude::*, px,
};
use serde_json::{Value, json};

use crate::engine::EngineBridge;
use crate::panels::asset_editors::AssetEditorPart;
use crate::panels::asset_editors::helpers::{
    ae_card, ae_float_step_row, ae_int_step_row, ae_kv_row, ae_pill_choice_row, ae_switch_row,
    apply_asset_patch, json_bool, json_f32, json_i64, json_str, json_u64, json_vec2,
};
use crate::panels::asset_editors::preview_3d::{AssetPreviewState, render_asset_preview_3d};
use crate::ui::controls::{ButtonSize, ButtonVariant, ui_badge, ui_button};
use crate::ui::icons::Icon;
use crate::ui::scrollbar::{AxisMode, scroll_area};
use crate::ui::theme::{
    ACCENT_PREFAB, ACCENT_WIDGET, BG, FONT_MONO, PANEL_BG, RADIUS_MD, RADIUS_SM, SURFACE, TEXT,
    TEXT_MUTED, TEXT_SECONDARY, c, font_xs,
};

#[derive(Default)]
/// Transient selection and layout state for the widget canvas editor.
pub struct WidgetUiState {
    pub right_tab: usize,
    pub selected_child: usize,
}

// Widget document hierarchy rows.
fn render_dom_nodes(nodes: &[Value], depth: usize) -> Vec<AnyElement> {
    let mut out = Vec::new();
    for (i, n) in nodes.iter().enumerate() {
        let tag = json_str(n, "tag", "div");
        let id_str = json_str(n, "id", "");
        let classes = json_str(n, "classes", "");
        let visible = json_bool(n, "visible", true);
        let label = if id_str.is_empty() {
            if classes.is_empty() {
                format!("<{tag}>")
            } else {
                format!("<{tag}.{classes}>")
            }
        } else {
            format!("<{tag}#{id_str}>")
        };
        out.push(
            div()
                .id(ElementId::Name(format!("wdg-dom-{depth}-{i}").into()))
                .h(px(20.0))
                .pl(px(6.0 + depth as f32 * 10.0))
                .pr_2()
                .flex()
                .items_center()
                .justify_between()
                .child(
                    div()
                        .text_size(font_xs())
                        .font_family(FONT_MONO)
                        .text_color(c(if visible { TEXT_SECONDARY } else { TEXT_MUTED }))
                        .child(label),
                )
                .child(ui_badge(if visible { "vis" } else { "hidden" }, None))
                .into_any_element(),
        );
        if let Some(children) = n.get("children").and_then(|c| c.as_array()) {
            out.extend(render_dom_nodes(children, depth + 1));
        }
    }
    out
}

/// Renders the widget canvas and its selected-widget properties.
// Widget preview canvas and document properties.
pub fn render_widget_editor(
    handle: u64,
    data: &Value,
    engine: &Rc<RefCell<EngineBridge>>,
    overlay: &Rc<RefCell<crate::ui::overlay::OverlayState>>,
    preview_state: &Rc<RefCell<AssetPreviewState>>,
    ui_state: &Rc<RefCell<WidgetUiState>>,
    on_open_script: Option<&Rc<dyn Fn(std::path::PathBuf, &mut Window, &mut gpui::App)>>,
    on_open_ui_studio: Option<&Rc<dyn Fn(std::path::PathBuf, &mut Window, &mut gpui::App)>>,
    scroll_handle: &ScrollHandle,
    window: &Window,
    part: AssetEditorPart,
) -> AnyElement {
    let enabled = json_bool(data, "enabled", true);
    let blocks = json_bool(data, "blocksWidgetsBelow", false);
    let interactive = json_bool(data, "widgetInteractive", true);
    let debugger_on = json_bool(data, "widgetDebugger", false);
    let rml_path = json_str(data, "rmlPath", "");
    let rml_source = json_str(data, "rmlSource", "");
    let rcss = json_str(data, "rcss", "");
    let scale_mode = json_i64(data, "scaleMode", 0);
    let ref_res = json_vec2(data, "refResolution", [1920.0, 1080.0]);
    let match_wh = json_f32(data, "matchWidthOrHeight", 0.5);
    let min_ui_scale = json_f32(data, "minUiScale", 0.85);
    let max_ui_scale = json_f32(data, "maxUiScale", 2.0);
    let children: Vec<Value> = data
        .get("childWidgets")
        .and_then(|v| v.as_array())
        .cloned()
        .unwrap_or_default();
    let dom_tree: Vec<Value> = data
        .get("domTree")
        .and_then(|v| v.as_array())
        .cloned()
        .unwrap_or_default();

    let tab = ui_state.borrow().right_tab;
    let st_tabs = ui_state.clone();
    let eng_dbg = engine.clone();
    let rml_path_edit = rml_path.clone();
    let open_rml_cb = on_open_script.cloned();
    let open_rcss_cb = on_open_script.cloned();
    let open_studio_cb = on_open_ui_studio.cloned();
    let rcss_candidate = if !rml_path.is_empty() {
        let p = std::path::PathBuf::from(&rml_path);
        let rcss_p = p.with_extension("rcss");
        if rcss_p.exists() {
            Some(rcss_p)
        } else {
            let css_p = p.with_extension("css");
            css_p.exists().then_some(css_p)
        }
    } else {
        None
    };

    // Widget preview canvas beside the document properties.
    let preview_pane = div()
        .flex_1()
        .min_w_0()
        .h_full()
        .flex()
        .flex_col()
        .bg(c(BG))
        .child(
            crate::ui::panel_layout::canvas_header()
                .child(
                    div()
                        .flex()
                        .items_center()
                        .gap_1p5()
                        .child(ui_badge("RmlUi", Some(ACCENT_WIDGET)))
                        .child(
                            div()
                                .text_size(font_xs())
                                .text_color(c(TEXT_SECONDARY))
                                .truncate()
                                .child(if rml_path.is_empty() {
                                    "Inline RML Document".to_string()
                                } else {
                                    rml_path
                                }),
                        ),
                )
                .child(
                    div()
                        .flex()
                        .items_center()
                        .gap_1()
                        .when_some(
                            open_studio_cb.filter(|_| !rml_path_edit.is_empty()),
                            |row, cb| {
                                let p = std::path::PathBuf::from(rml_path_edit.clone());
                                row.child(
                                    ui_button(
                                        "wdg-open-studio",
                                        "Open in UI Studio",
                                        ButtonVariant::Primary,
                                        ButtonSize::Xs,
                                        Some(Icon::LayoutGrid),
                                    )
                                    .on_click(move |_, win, cx| {
                                        cb(p.clone(), win, cx);
                                    }),
                                )
                            },
                        )
                        .when_some(
                            open_rml_cb.filter(|_| !rml_path_edit.is_empty()),
                            |row, cb| {
                                let p = std::path::PathBuf::from(rml_path_edit.clone());
                                row.child(
                                    ui_button(
                                        "wdg-edit-rml",
                                        "Edit RML/HTML",
                                        ButtonVariant::Secondary,
                                        ButtonSize::Xs,
                                        Some(Icon::FileCode),
                                    )
                                    .on_click(move |_, win, cx| {
                                        cb(p.clone(), win, cx);
                                    }),
                                )
                            },
                        )
                        .when_some(open_rcss_cb.zip(rcss_candidate), |row, (cb, p)| {
                            row.child(
                                ui_button(
                                    "wdg-edit-rcss",
                                    "Edit CSS/RCSS",
                                    ButtonVariant::Secondary,
                                    ButtonSize::Xs,
                                    Some(Icon::FileCode),
                                )
                                .on_click(move |_, win, cx| {
                                    cb(p.clone(), win, cx);
                                }),
                            )
                        })
                        .child(
                            ui_button(
                                "wdg-dbg",
                                if debugger_on {
                                    "Debugger: On"
                                } else {
                                    "RmlUi Debugger"
                                },
                                if debugger_on {
                                    ButtonVariant::Primary
                                } else {
                                    ButtonVariant::Secondary
                                },
                                ButtonSize::Xs,
                                None,
                            )
                            .on_click(move |_, _, cx| {
                                eng_dbg.borrow().asset_editor_action(
                                    handle,
                                    "toggle_rml_debugger",
                                    &json!({}),
                                );
                                cx.refresh_windows();
                            }),
                        ),
                ),
        )
        .child(
            div()
                .flex_1()
                .min_h_0()
                .p_2()
                .child(render_asset_preview_3d(
                    "wdg-prev",
                    handle,
                    engine,
                    preview_state,
                    window,
                )),
        );

    let right_body: AnyElement = match tab {
        // Properties for the widget document.
        0 => ae_card(
            "wdg-props",
            "Widget Settings",
            Icon::Layers,
            ACCENT_WIDGET,
            div()
                .flex()
                .flex_col()
                .gap_1p5()
                .child(ae_switch_row("wdg-en", "Enabled", enabled, {
                    let eng = engine.clone();
                    move |_, cx| apply_asset_patch(&eng, handle, json!({ "enabled": !enabled }), cx)
                }))
                .child(ae_switch_row("wdg-blk", "Blocks Widgets Below", blocks, {
                    let eng = engine.clone();
                    move |_, cx| {
                        apply_asset_patch(
                            &eng,
                            handle,
                            json!({ "blocksWidgetsBelow": !blocks }),
                            cx,
                        )
                    }
                }))
                .child(ae_switch_row(
                    "wdg-int",
                    "Interactive Preview",
                    interactive,
                    {
                        let eng = engine.clone();
                        move |_, cx| {
                            apply_asset_patch(
                                &eng,
                                handle,
                                json!({ "widgetInteractive": !interactive }),
                                cx,
                            )
                        }
                    },
                ))
                .child(ae_pill_choice_row(
                    "wdg-scale",
                    "Scale Mode",
                    &[("Constant", 0), ("Scale Ref", 1), ("Scale DP", 2)],
                    scale_mode,
                    {
                        let eng = engine.clone();
                        move |v, cx| apply_asset_patch(&eng, handle, json!({ "scaleMode": v }), cx)
                    },
                ))
                .when(scale_mode != 0, |col| {
                    let eng_m = engine.clone();
                    let eng_min = engine.clone();
                    let eng_max = engine.clone();
                    col.child(ae_float_step_row(
                        "wdg-match-wh",
                        "Match W/H",
                        match_wh,
                        0.05,
                        0.0,
                        1.0,
                        "",
                        Rc::new(move |v, cx| {
                            apply_asset_patch(&eng_m, handle, json!({ "matchWidthOrHeight": v }), cx);
                        }),
                    ))
                    .child(ae_float_step_row(
                        "wdg-min-scale",
                        "Min Scale",
                        min_ui_scale,
                        0.05,
                        0.25,
                        4.0,
                        "x",
                        Rc::new(move |v, cx| {
                            apply_asset_patch(&eng_min, handle, json!({ "minUiScale": v }), cx);
                        }),
                    ))
                    .child(ae_float_step_row(
                        "wdg-max-scale",
                        "Max Scale",
                        max_ui_scale,
                        0.05,
                        0.25,
                        4.0,
                        "x",
                        Rc::new(move |v, cx| {
                            apply_asset_patch(&eng_max, handle, json!({ "maxUiScale": v }), cx);
                        }),
                    ))
                })
                .child(ae_int_step_row(
                    "wdg-rw",
                    "Ref Width",
                    ref_res[0].round() as i64,
                    16,
                    320,
                    3840,
                    {
                        let eng = engine.clone();
                        Rc::new(move |v, cx| {
                            apply_asset_patch(
                                &eng,
                                handle,
                                json!({ "refResolution": [v, ref_res[1]] }),
                                cx,
                            );
                        })
                    },
                ))
                .child(ae_int_step_row(
                    "wdg-rh",
                    "Ref Height",
                    ref_res[1].round() as i64,
                    16,
                    240,
                    2160,
                    {
                        let eng = engine.clone();
                        Rc::new(move |v, cx| {
                            apply_asset_patch(
                                &eng,
                                handle,
                                json!({ "refResolution": [ref_res[0], v] }),
                                cx,
                            );
                        })
                    },
                ))
                .into_any_element(),
        ),
        1 => {
            let mut dom_rows = render_dom_nodes(&dom_tree, 0);
            if dom_rows.is_empty() {
                dom_rows.push(
                    div()
                        .text_size(font_xs())
                        .text_color(c(TEXT_MUTED))
                        .child("No parsed DOM elements.")
                        .into_any_element(),
                );
            }
            let mut child_rows = div().flex().flex_col().gap_1();
            for (idx, c_item) in children.iter().enumerate() {
                let ch_h = json_u64(c_item, "handle", 0);
                let ch_en = json_bool(c_item, "enabled", true);
                let eng_c = engine.clone();
                let ch_all = children.clone();
                let eng_h = engine.clone();
                let ch_all_h = children.clone();
                child_rows = child_rows
                    .child(ae_switch_row(
                        ElementId::Name(format!("wdg-ch-{idx}").into()),
                        format!("Child Layer {idx}"),
                        ch_en,
                        move |_, cx| {
                            let mut next = ch_all.clone();
                            if let Some(obj) = next.get_mut(idx).and_then(|x| x.as_object_mut()) {
                                obj.insert("enabled".to_string(), json!(!ch_en));
                                apply_asset_patch(
                                    &eng_c,
                                    handle,
                                    json!({ "childWidgets": next }),
                                    cx,
                                );
                            }
                        },
                    ))
                    .child(crate::ui::asset_slot::ui_asset_slot(
                        format!("wdg-{handle}-ch-{idx}"),
                        "Widget",
                        ch_h,
                        &["Widget"],
                        true,
                        engine,
                        overlay,
                        move |new_h, cx| {
                            let mut next = ch_all_h.clone();
                            if let Some(obj) = next.get_mut(idx).and_then(|x| x.as_object_mut()) {
                                obj.insert("handle".to_string(), json!(new_h));
                                apply_asset_patch(
                                    &eng_h,
                                    handle,
                                    json!({ "childWidgets": next }),
                                    cx,
                                );
                            }
                        },
                    ));
            }
            div()
                .flex()
                .flex_col()
                .gap_2()
                // Document node hierarchy for the widget.
                .child(ae_card(
                    "wdg-dom",
                    "DOM Tree",
                    Icon::Layers,
                    ACCENT_PREFAB,
                    div()
                        .flex()
                        .flex_col()
                        .children(dom_rows)
                        .into_any_element(),
                ))
                // Nested widget layers in the document.
                .child(ae_card(
                    "wdg-children",
                    "Child Widget Layers",
                    Icon::Layers,
                    ACCENT_WIDGET,
                    div()
                        .flex()
                        .flex_col()
                        .gap_1()
                        .child(ae_kv_row("Child Count", format!("{}", children.len())))
                        .child(child_rows)
                        .into_any_element(),
                ))
                .into_any_element()
        }
        _ => div()
            .flex()
            .flex_col()
            .gap_2()
            // Document markup source editor.
            .child(ae_card(
                "wdg-rml-src",
                "RML Markup",
                Icon::FileCode,
                ACCENT_PREFAB,
                div()
                    .p_2()
                    .rounded(px(RADIUS_MD))
                    .bg(c(SURFACE))
                    .font_family(FONT_MONO)
                    .text_size(font_xs())
                    .text_color(c(TEXT))
                    .child(if rml_source.is_empty() {
                        "<rml> (loaded from external file) </rml>".to_string()
                    } else {
                        rml_source
                    })
                    .into_any_element(),
            ))
            // Widget stylesheet source editor.
            .child(ae_card(
                "wdg-rcss-src",
                "RCSS Stylesheet",
                Icon::FileCode,
                ACCENT_WIDGET,
                div()
                    .p_2()
                    .rounded(px(RADIUS_SM))
                    .bg(c(SURFACE))
                    .font_family(FONT_MONO)
                    .text_size(font_xs())
                    .text_color(c(TEXT_SECONDARY))
                    .child(if rcss.is_empty() {
                        "/* Empty RCSS */".to_string()
                    } else {
                        rcss
                    })
                    .into_any_element(),
            ))
            .into_any_element(),
    };

    let right_col = div().size_full().bg(c(PANEL_BG)).child(scroll_area(
        "wdg-scroll",
        scroll_handle,
        AxisMode::Both,
        crate::ui::panel_layout::asset_property_stack()
            .child(ae_pill_choice_row(
                "wdg-tabs",
                "View",
                &[("Settings", 0), ("DOM & Layers", 1), ("RML/RCSS", 2)],
                tab as i64,
                move |v, cx| {
                    st_tabs.borrow_mut().right_tab = v.max(0) as usize;
                    cx.refresh_windows();
                },
            ))
            .child(right_body),
    ));

    match part {
        AssetEditorPart::Canvas => preview_pane.into_any_element(),
        AssetEditorPart::Inspector => right_col.into_any_element(),
    }
}
