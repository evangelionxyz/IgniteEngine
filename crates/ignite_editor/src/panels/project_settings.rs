#![allow(dead_code)]

//! Project settings modal and serialized settings controls.

use std::cell::RefCell;
use std::rc::Rc;

use gpui::{
    AnyElement, App, ElementId, MouseButton, ParentElement, ScrollHandle, Styled, Window, div,
    prelude::*, px,
};

use crate::engine::EngineBridge;
use crate::ui::controls::{
    ButtonSize, ButtonVariant, icon_button, segmented_pill, ui_badge, ui_button, ui_switch,
};
use crate::ui::icons::{Icon, lucide_icon};
use crate::ui::modal::ModalState;
use crate::ui::overlay::{EditorViewKind, OverlayState, notify_editor_views, notify_overlay_views};
use crate::ui::scrollbar::{AxisMode, scroll_area};
use crate::ui::theme::{
    ACCENT_PHYSICS, BORDER, BORDER_SUBTLE, BTN_BG, BTN_HOVER, FONT_UI, HEADER_BG, PANEL_BG,
    PRIMARY_BG, PRIMARY_FG, RADIUS_LG, RADIUS_SM, SURFACE, TEXT,
    TEXT_MUTED, TEXT_SECONDARY, c, font_md, font_xs, shadow_modal,
};

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
/// Section currently selected in the project settings modal.
pub enum ProjectSettingsTab {
    Physics,
    Navigation,
    Input,
    Server,
    Editor,
}

#[derive(Default)]
/// Current tab and transient edit state for project settings.
pub struct ProjectSettingsState {
    pub is_open: bool,
    pub tab: ProjectSettingsTab,
    pub scroll_handle: ScrollHandle,
}

impl Default for ProjectSettingsTab {
    fn default() -> Self {
        Self::Physics
    }
}

/// Renders project settings and routes edits through the engine bridge.
// Project settings dialog with tabs and a scrollable settings body.
pub fn render_project_settings_modal(
    engine: &Rc<RefCell<EngineBridge>>,
    overlay: &Rc<RefCell<OverlayState>>,
    state: &Rc<RefCell<ProjectSettingsState>>,
    _window: &mut Window,
    _cx: &mut App,
) -> Option<AnyElement> {
    let (is_open, tab, scroll_handle) = {
        let st = state.borrow();
        (st.is_open, st.tab, st.scroll_handle.clone())
    };
    if !is_open {
        return None;
    }

    let settings = engine.borrow().project_settings_json();
    let proj_name = settings
        .get("name")
        .and_then(|v| v.as_str())
        .unwrap_or("Project");

    let st_close = state.clone();
    let st_bg = state.clone();
    let eng_save = engine.clone();
    let st_t0 = state.clone();
    let st_tn = state.clone();
    let st_ti = state.clone();
    let st_t1 = state.clone();
    let st_t2 = state.clone();

    let body: AnyElement = match tab {
        ProjectSettingsTab::Physics => render_physics_tab(engine, overlay, &settings),
        ProjectSettingsTab::Navigation => render_navigation_tab(engine, &settings),
        ProjectSettingsTab::Input => render_input_tab(&settings),
        ProjectSettingsTab::Server => render_server_tab(engine, &settings),
        ProjectSettingsTab::Editor => render_editor_tab(engine, &settings),
    };

    Some(
        div()
            .id("project-settings-backdrop")
            .occlude()
            .absolute()
            .inset_0()
            .bg(gpui::rgba(0x00000088))
            .flex()
            .items_center()
            .justify_center()
            .on_mouse_down(MouseButton::Left, move |_, _, cx| {
                let _ = crate::ui::drag_number::commit_global_numeric_edit(cx);
                cx.stop_propagation();
                st_bg.borrow_mut().is_open = false;
                notify_editor_views(EditorViewKind::Workspace, cx);
                notify_overlay_views(cx);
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
            .child(
                div()
                    .id("project-settings-modal")
                    .occlude()
                    .w(px(720.0))
                    .h(px(520.0))
                    .rounded(px(RADIUS_LG))
                    .bg(c(PANEL_BG))
                    .border_1()
                    .border_color(c(BORDER))
                    .shadow(shadow_modal())
                    .font_family(FONT_UI)
                    .flex()
                    .flex_col()
                    .overflow_hidden()
                    .on_mouse_down(MouseButton::Left, |_, _, cx| cx.stop_propagation())
                    // Header
                    .child(
                        div()
                            .h(px(36.0))
                            .px_3()
                            .bg(c(HEADER_BG))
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
                                    .child(lucide_icon(Icon::Settings, 14.0, ACCENT_PHYSICS))
                                    .child(
                                        div()
                                            .text_size(font_md())
                                            .font_weight(gpui::FontWeight::SEMIBOLD)
                                            .text_color(c(TEXT))
                                            .child(format!("Project Settings — {proj_name}")),
                                    ),
                            )
                            .child(
                                div()
                                    .flex()
                                    .items_center()
                                    .gap_1p5()
                                    .child(
                                        ui_button(
                                            "ps-save-btn",
                                            "Save Project",
                                            ButtonVariant::Primary,
                                            ButtonSize::Xs,
                                            Some(Icon::Save),
                                        )
                                        .on_click(
                                            move |_, _, cx| {
                                                eng_save.borrow().project_save();
                                                notify_editor_views(EditorViewKind::Workspace, cx);
                                                notify_overlay_views(cx);
                                            },
                                        ),
                                    )
                                    .child(icon_button("ps-close", Icon::X, false, 22.0).on_click(
                                        move |_, _, cx| {
                                            st_close.borrow_mut().is_open = false;
                                            notify_editor_views(EditorViewKind::Workspace, cx);
                                            notify_overlay_views(cx);
                                        },
                                    )),
                            ),
                    )
                    // Tab bar
                    .child(
                        div()
                            .h(px(30.0))
                            .px_3()
                            .bg(c(SURFACE))
                            .border_b_1()
                            .border_color(c(BORDER_SUBTLE))
                            .flex()
                            .items_center()
                            .gap_1p5()
                            .child(
                                segmented_pill(
                                    "ps-tab-phys",
                                    "Physics & Layers",
                                    Some(Icon::Shield),
                                    tab == ProjectSettingsTab::Physics,
                                )
                                .on_click(move |_, _, cx| {
                                    st_t0.borrow_mut().tab = ProjectSettingsTab::Physics;
                                    notify_editor_views(EditorViewKind::Workspace, cx);
                                    notify_overlay_views(cx);
                                }),
                            )
                            .child(
                                segmented_pill(
                                    "ps-tab-nav",
                                    "Navigation",
                                    Some(Icon::Compass),
                                    tab == ProjectSettingsTab::Navigation,
                                )
                                .on_click(move |_, _, cx| {
                                    st_tn.borrow_mut().tab = ProjectSettingsTab::Navigation;
                                    notify_editor_views(EditorViewKind::Workspace, cx);
                                    notify_overlay_views(cx);
                                }),
                            )
                            .child(
                                segmented_pill(
                                    "ps-tab-input",
                                    "Input",
                                    Some(Icon::SlidersHorizontal),
                                    tab == ProjectSettingsTab::Input,
                                )
                                .on_click(move |_, _, cx| {
                                    st_ti.borrow_mut().tab = ProjectSettingsTab::Input;
                                    notify_editor_views(EditorViewKind::Workspace, cx);
                                    notify_overlay_views(cx);
                                }),
                            )
                            .child(
                                segmented_pill(
                                    "ps-tab-srv",
                                    "Network Server",
                                    Some(Icon::Radio),
                                    tab == ProjectSettingsTab::Server,
                                )
                                .on_click(move |_, _, cx| {
                                    st_t1.borrow_mut().tab = ProjectSettingsTab::Server;
                                    notify_editor_views(EditorViewKind::Workspace, cx);
                                    notify_overlay_views(cx);
                                }),
                            )
                            .child(
                                segmented_pill(
                                    "ps-tab-ed",
                                    "Editor & Undo",
                                    Some(Icon::SlidersHorizontal),
                                    tab == ProjectSettingsTab::Editor,
                                )
                                .on_click(move |_, _, cx| {
                                    st_t2.borrow_mut().tab = ProjectSettingsTab::Editor;
                                    notify_editor_views(EditorViewKind::Workspace, cx);
                                    notify_overlay_views(cx);
                                }),
                            ),
                    )
                    // Body
                    .child(scroll_area(
                        "ps-body-scroll",
                        &scroll_handle,
                        AxisMode::Both,
                        div().p_3().child(body),
                    )),
            )
            .into_any_element(),
    )
}

// Gravity, physics layers and collision settings.
fn render_physics_tab(
    engine: &Rc<RefCell<EngineBridge>>,
    overlay: &Rc<RefCell<OverlayState>>,
    settings: &serde_json::Value,
) -> AnyElement {
    let phys = settings.get("physics").cloned().unwrap_or_default();
    let gravity = phys
        .get("gravity")
        .and_then(|v| v.as_array())
        .map(|a| {
            [
                a.first().and_then(|x| x.as_f64()).unwrap_or(0.0) as f32,
                a.get(1).and_then(|x| x.as_f64()).unwrap_or(-9.81) as f32,
                a.get(2).and_then(|x| x.as_f64()).unwrap_or(0.0) as f32,
            ]
        })
        .unwrap_or([0.0, -9.81, 0.0]);
    let layer_count = phys
        .get("layerCount")
        .and_then(|v| v.as_u64())
        .unwrap_or(16) as usize;
    let layer_names: Vec<String> = phys
        .get("layerNames")
        .and_then(|v| v.as_array())
        .map(|a| {
            a.iter()
                .map(|x| x.as_str().unwrap_or("Layer").to_string())
                .collect()
        })
        .unwrap_or_default();
    let mut masks: Vec<u32> = phys
        .get("collisionMasks")
        .and_then(|v| v.as_array())
        .map(|a| {
            a.iter()
                .map(|x| x.as_u64().unwrap_or(0xFFFF_FFFF) as u32)
                .collect()
        })
        .unwrap_or_else(|| vec![0xFFFF_FFFF; 32]);
    masks.resize(32, 0xFFFF_FFFF);

    let shown_layers = layer_count.clamp(1, 16);
    let e_dec_l = engine.clone();

    div()
        .flex()
        .flex_col()
        .gap_3()
        // Gravity & Layer slots
        .child(
            div()
                .p_2()
                .rounded(px(RADIUS_SM))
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
                        .text_size(font_xs())
                        .text_color(c(TEXT_SECONDARY))
                        .child("Gravity:")
                        .children(["X", "Y", "Z"].iter().enumerate().map(|(axis, lbl)| {
                            let val = gravity[axis];
                            let e0 = engine.clone();
                            div()
                                .flex()
                                .items_center()
                                .gap_1()
                                .child(div().text_color(c(TEXT_MUTED)).child(*lbl))
                                .child(crate::ui::drag_number::ui_drag_number_with_steppers(
                                    format!("ps-grav-{axis}"),
                                    val,
                                    1.0,
                                    -100.0,
                                    100.0,
                                    "",
                                    Some(50.0),
                                    false,
                                    move |next, cx| {
                                        let mut next_g = gravity;
                                        next_g[axis] = next;
                                        e0.borrow().set_project_settings_json(
                                            &serde_json::json!({ "physics": { "gravity": next_g } }),
                                        );
                                        notify_editor_views(EditorViewKind::Workspace, cx);
                                    notify_overlay_views(cx);
                                    },
                                ))
                        })),
                )
                .child(
                    div()
                        .flex()
                        .items_center()
                        .gap_1p5()
                        .text_size(font_xs())
                        .text_color(c(TEXT_SECONDARY))
                        .child("Layers (/32):")
                        .child(crate::ui::drag_number::ui_drag_number_with_steppers(
                            "ps-layer-cnt",
                            layer_count as f32,
                            1.0,
                            1.0,
                            32.0,
                            "",
                            Some(38.0),
                            true,
                            move |next, cx| {
                                e_dec_l.borrow().set_project_settings_json(
                                    &serde_json::json!({ "physics": { "layerCount": (next.round() as u32).clamp(1, 32) } }),
                                );
                                notify_editor_views(EditorViewKind::Workspace, cx);
                                    notify_overlay_views(cx);
                            },
                        )),
                ),
        )
        // Layer Names
        .child(
            div()
                .flex()
                .flex_col()
                .gap_1()
                .child(div().text_size(font_xs()).font_weight(gpui::FontWeight::SEMIBOLD).text_color(c(TEXT)).child("Layer Names (click to rename)"))
                .child(
                    div()
                        .flex()
                        .flex_wrap()
                        .gap_1()
                        .children((0..shown_layers).map(|i| {
                            let name = layer_names.get(i).cloned().unwrap_or_else(|| format!("Layer {i}"));
                            let mut all_names = layer_names.clone();
                            all_names.resize(32, "Layer".to_string());
                            let ov = overlay.clone();
                            let eng = engine.clone();
                            let cur = name.clone();
                            div()
                                .id(("ps-lname", i))
                                .h(px(22.0))
                                .px_2()
                                .rounded(px(RADIUS_SM))
                                .bg(c(BTN_BG))
                                .border_1()
                                .border_color(c(BORDER_SUBTLE))
                                .hover(|s| s.bg(c(BTN_HOVER)))
                                .flex()
                                .items_center()
                                .gap_1()
                                .cursor_pointer()
                                .text_size(font_xs())
                                .on_click(move |_, _, cx| {
                                    let eng_m = eng.clone();
                                    let names_m = all_names.clone();
                                    let modal = ModalState::prompt(
                                        &format!("Rename Layer {i}"),
                                        "Enter physics layer name:",
                                        "Layer name",
                                        cur.clone(),
                                        "Apply",
                                        move |val, _, cx| {
                                            let trimmed = val.trim();
                                            if !trimmed.is_empty() {
                                                let mut updated = names_m.clone();
                                                updated[i] = trimmed.to_string();
                                                eng_m.borrow().set_project_settings_json(
                                                    &serde_json::json!({ "physics": { "layerNames": updated } }),
                                                );
                                                notify_editor_views(EditorViewKind::Workspace, cx);
                                                notify_overlay_views(cx);
                                            }
                                        },
                                        cx,
                                    );
                                    ov.borrow_mut().open_modal(modal);
                                    notify_editor_views(EditorViewKind::Workspace, cx);
                                    notify_overlay_views(cx);
                                })
                                .child(div().text_color(c(TEXT_MUTED)).child(format!("{i}:")))
                                .child(div().text_color(c(TEXT)).child(name))
                        })),
                ),
        )
        // Collision Matrix
        .child(
            div()
                .flex()
                .flex_col()
                .gap_1()
                .child(div().text_size(font_xs()).font_weight(gpui::FontWeight::SEMIBOLD).text_color(c(TEXT)).child("Collision Matrix"))
                .children((0..shown_layers).map(|r| {
                    let row_lbl = layer_names.get(r).cloned().unwrap_or_else(|| format!("L{r}"));
                    div()
                        .h(px(20.0))
                        .flex()
                        .items_center()
                        .gap_1()
                        .child(
                            div()
                                .w(px(90.0))
                                .text_size(font_xs())
                                .text_color(c(TEXT_SECONDARY))
                                .truncate()
                                .child(format!("{r}: {row_lbl}")),
                        )
                        .children((0..=r).map(|col| {
                            let active = (masks[r] & (1u32 << col)) != 0;
                            let mut next_masks = masks.clone();
                            if active {
                                next_masks[r] &= !(1u32 << col);
                                next_masks[col] &= !(1u32 << r);
                            } else {
                                next_masks[r] |= 1u32 << col;
                                next_masks[col] |= 1u32 << r;
                            }
                            let eng = engine.clone();
                            div()
                                .id(ElementId::Name(format!("ps-cm-{r}-{col}").into()))
                                .w(px(18.0))
                                .h(px(18.0))
                                .rounded(px(3.0))
                                .bg(c(if active { PRIMARY_BG } else { BTN_BG }))
                                .border_1()
                                .border_color(c(BORDER_SUBTLE))
                                .hover(|s| s.border_color(c(TEXT_SECONDARY)))
                                .flex()
                                .items_center()
                                .justify_center()
                                .cursor_pointer()
                                .on_click(move |_, _, cx| {
                                    eng.borrow().set_project_settings_json(
                                        &serde_json::json!({ "physics": { "collisionMasks": next_masks } }),
                                    );
                                    notify_editor_views(EditorViewKind::Workspace, cx);
                                    notify_overlay_views(cx);
                                })
                                .when(active, |d| d.child(lucide_icon(Icon::Check, 10.0, PRIMARY_FG)))
                        }))
                })),
        )
        .into_any_element()
}

// Navigation bake filter defaults and included physics layers.
fn render_input_tab(settings: &serde_json::Value) -> AnyElement {
    let default_contexts = settings
        .get("defaultInputContexts")
        .and_then(|v| v.as_array())
        .cloned()
        .unwrap_or_default();
    let mut rows = div().flex().flex_col().gap_1p5();
    if default_contexts.is_empty() {
        rows = rows.child(
            div()
                .text_size(font_xs())
                .text_color(c(TEXT_MUTED))
                .child("No default Enhanced Input mapping contexts configured. Push contexts at runtime via EnhancedInput.PushContext or author .ixinputctx assets."),
        );
    } else {
        for ctx in default_contexts {
            let label = ctx.as_str().unwrap_or("(context)").to_string();
            rows = rows.child(
                div()
                    .px_2()
                    .py_1()
                    .border_1()
                    .border_color(c(BORDER_SUBTLE))
                    .rounded(px(4.0))
                    .text_size(font_xs())
                    .text_color(c(TEXT))
                    .child(label),
            );
        }
    }
    div()
        .flex()
        .flex_col()
        .gap_2()
        .child(
            div()
                .text_size(font_md())
                .font_weight(gpui::FontWeight::SEMIBOLD)
                .text_color(c(TEXT))
                .child("Enhanced Input Default Startup Contexts"),
        )
        .child(rows)
        .into_any_element()
}

fn render_navigation_tab(
    engine: &Rc<RefCell<EngineBridge>>,
    settings: &serde_json::Value,
) -> AnyElement {
    let phys = settings.get("physics").cloned().unwrap_or_default();
    let nav = settings.get("navigation").cloned().unwrap_or_default();

    let layer_count = phys
        .get("layerCount")
        .and_then(|v| v.as_u64())
        .unwrap_or(16) as usize;
    let layer_names: Vec<String> = phys
        .get("layerNames")
        .and_then(|v| v.as_array())
        .map(|a| {
            a.iter()
                .map(|x| x.as_str().unwrap_or("Layer").to_string())
                .collect()
        })
        .unwrap_or_default();
    let shown_layers = layer_count.clamp(1, 32);

    let default_mask = nav
        .get("defaultLayerMask")
        .and_then(|v| v.as_u64())
        .unwrap_or(0xFFFF_FFFF) as u32;
    let static_only = nav
        .get("staticOnly")
        .and_then(|v| v.as_bool())
        .unwrap_or(true);
    let skip_sensors = nav
        .get("skipSensors")
        .and_then(|v| v.as_bool())
        .unwrap_or(true);
    let include_without_rb = nav
        .get("includeWithoutRigidbody")
        .and_then(|v| v.as_bool())
        .unwrap_or(true);

    let switch_row = |id: &'static str, lbl: &'static str, key: &'static str, val: bool| {
        let eng = engine.clone();
        div()
            .h(px(26.0))
            .flex()
            .items_center()
            .justify_between()
            .text_size(font_xs())
            .text_color(c(TEXT_SECONDARY))
            .child(lbl)
            .child(ui_switch(id, val, move |_, cx| {
                eng.borrow().set_project_settings_json(
                    &serde_json::json!({ "navigation": { key: !val } }),
                );
                notify_editor_views(EditorViewKind::Workspace, cx);
                notify_overlay_views(cx);
            }))
    };

    let eng_all = engine.clone();
    let eng_none = engine.clone();

    div()
        .flex()
        .flex_col()
        .gap_3()
        .child(
            div()
                .p_2()
                .rounded(px(RADIUS_SM))
                .bg(c(SURFACE))
                .border_1()
                .border_color(c(BORDER_SUBTLE))
                .flex()
                .flex_col()
                .gap_1()
                .child(
                    div()
                        .text_size(font_xs())
                        .font_weight(gpui::FontWeight::SEMIBOLD)
                        .text_color(c(TEXT))
                        .child("Default Bake Filters"),
                )
                .child(switch_row("ps-nav-static", "Static Only", "staticOnly", static_only))
                .child(switch_row("ps-nav-sensors", "Skip Sensors", "skipSensors", skip_sensors))
                .child(switch_row(
                    "ps-nav-no-rb",
                    "Include Without Rigidbody",
                    "includeWithoutRigidbody",
                    include_without_rb,
                )),
        )
        .child(
            div()
                .flex()
                .flex_col()
                .gap_1p5()
                .child(
                    div()
                        .flex()
                        .items_center()
                        .justify_between()
                        .child(
                            div()
                                .text_size(font_xs())
                                .font_weight(gpui::FontWeight::SEMIBOLD)
                                .text_color(c(TEXT))
                                .child("Default Included Physics Layers"),
                        )
                        .child(
                            div()
                                .flex()
                                .items_center()
                                .gap_1()
                                .child(
                                    ui_button("ps-nav-all", "All", ButtonVariant::Ghost, ButtonSize::Xs, None)
                                        .on_click(move |_, _, cx| {
                                            eng_all.borrow().set_project_settings_json(
                                                &serde_json::json!({ "navigation": { "defaultLayerMask": 0xFFFF_FFFFu32 } }),
                                            );
                                            notify_editor_views(EditorViewKind::Workspace, cx);
                                            notify_overlay_views(cx);
                                        }),
                                )
                                .child(
                                    ui_button("ps-nav-none", "None", ButtonVariant::Ghost, ButtonSize::Xs, None)
                                        .on_click(move |_, _, cx| {
                                            eng_none.borrow().set_project_settings_json(
                                                &serde_json::json!({ "navigation": { "defaultLayerMask": 0u32 } }),
                                            );
                                            notify_editor_views(EditorViewKind::Workspace, cx);
                                            notify_overlay_views(cx);
                                        }),
                                ),
                        ),
                )
                .child(
                    div()
                        .text_size(font_xs())
                        .text_color(c(TEXT_MUTED))
                        .child("Selected layers contribute geometry during NavMesh baking. Individual NavMesh components can override this mask in the Inspector."),
                )
                .child(
                    div()
                        .flex()
                        .flex_wrap()
                        .gap_1()
                        .children((0..shown_layers).map(|i| {
                            let name = layer_names
                                .get(i)
                                .cloned()
                                .unwrap_or_else(|| format!("Layer {i}"));
                            let active = (default_mask & (1u32 << i)) != 0;
                            let next_mask = if active {
                                default_mask & !(1u32 << i)
                            } else {
                                default_mask | (1u32 << i)
                            };
                            let eng = engine.clone();
                            div()
                                .id(("ps-nav-layer", i))
                                .h(px(22.0))
                                .px_2()
                                .rounded(px(RADIUS_SM))
                                .bg(c(if active { PRIMARY_BG } else { BTN_BG }))
                                .border_1()
                                .border_color(c(BORDER_SUBTLE))
                                .hover(|s| s.border_color(c(TEXT_SECONDARY)))
                                .flex()
                                .items_center()
                                .gap_1()
                                .cursor_pointer()
                                .text_size(font_xs())
                                .on_click(move |_, _, cx| {
                                    eng.borrow().set_project_settings_json(
                                        &serde_json::json!({ "navigation": { "defaultLayerMask": next_mask } }),
                                    );
                                    notify_editor_views(EditorViewKind::Workspace, cx);
                                    notify_overlay_views(cx);
                                })
                                .when(active, |d| d.child(lucide_icon(Icon::Check, 10.0, PRIMARY_FG)))
                                .child(
                                    div()
                                        .text_color(c(if active { PRIMARY_FG } else { TEXT_MUTED }))
                                        .child(format!("{i}:")),
                                )
                                .child(
                                    div()
                                        .text_color(c(if active { PRIMARY_FG } else { TEXT }))
                                        .child(name),
                                )
                        })),
                ),
        )
        .into_any_element()
}

// Server configuration fields.
fn render_server_tab(
    engine: &Rc<RefCell<EngineBridge>>,
    settings: &serde_json::Value,
) -> AnyElement {
    let srv = settings.get("server").cloned().unwrap_or_default();
    let port = srv.get("port").and_then(|v| v.as_i64()).unwrap_or(8192);
    let tick = srv.get("tickRate").and_then(|v| v.as_i64()).unwrap_or(60);
    let snap = srv
        .get("snapshotRate")
        .and_then(|v| v.as_i64())
        .unwrap_or(20);
    let max_c = srv.get("maxClients").and_then(|v| v.as_i64()).unwrap_or(32);
    let auto_start = srv
        .get("autoStart")
        .and_then(|v| v.as_bool())
        .unwrap_or(false);

    let int_row = |id: &'static str,
                   lbl: &'static str,
                   key: &'static str,
                   val: i64,
                   step: i64,
                   min: i64,
                   max: i64| {
        let e0 = engine.clone();
        div()
            .h(px(26.0))
            .flex()
            .items_center()
            .justify_between()
            .text_size(font_xs())
            .child(div().text_color(c(TEXT_SECONDARY)).child(lbl))
            .child(crate::ui::drag_number::ui_drag_number_with_steppers(
                id,
                val as f32,
                step as f32,
                min as f32,
                max as f32,
                "",
                Some(64.0),
                true,
                move |next, cx| {
                    let v = (next.round() as i64).clamp(min, max);
                    e0.borrow()
                        .set_project_settings_json(&serde_json::json!({ "server": { key: v } }));
                    notify_editor_views(EditorViewKind::Workspace, cx);
                    notify_overlay_views(cx);
                },
            ))
    };

    let e_auto = engine.clone();
    div()
        .flex()
        .flex_col()
        .gap_2()
        .child(int_row(
            "ps-srv-port",
            "Listen Port",
            "port",
            port,
            1,
            1024,
            65535,
        ))
        .child(int_row(
            "ps-srv-tick",
            "Tick Rate (Hz)",
            "tickRate",
            tick,
            10,
            10,
            240,
        ))
        .child(int_row(
            "ps-srv-snap",
            "Snapshot Rate (Hz)",
            "snapshotRate",
            snap,
            5,
            5,
            120,
        ))
        .child(int_row(
            "ps-srv-maxc",
            "Max Clients",
            "maxClients",
            max_c,
            4,
            1,
            256,
        ))
        .child(
            div()
                .h(px(26.0))
                .flex()
                .items_center()
                .justify_between()
                .text_size(font_xs())
                .text_color(c(TEXT_SECONDARY))
                .child("Auto-Start Server on Play")
                .child(ui_switch("ps-srv-auto", auto_start, move |_, cx| {
                    e_auto.borrow().set_project_settings_json(
                        &serde_json::json!({ "server": { "autoStart": !auto_start } }),
                    );
                    notify_editor_views(EditorViewKind::Workspace, cx);
                    notify_overlay_views(cx);
                })),
        )
        .into_any_element()
}

// Editor preferences and undo settings.
fn render_editor_tab(
    engine: &Rc<RefCell<EngineBridge>>,
    settings: &serde_json::Value,
) -> AnyElement {
    let ed = settings.get("editor").cloned().unwrap_or_default();
    let limit = ed
        .get("undoHistoryLimit")
        .and_then(|v| v.as_i64())
        .unwrap_or(200);
    let rec_sel = ed
        .get("recordSelectionUndo")
        .and_then(|v| v.as_bool())
        .unwrap_or(true);
    let telemetry = engine.borrow().undo_history_json();
    let undo_cnt = telemetry
        .get("undoCount")
        .and_then(|v| v.as_u64())
        .unwrap_or(0);
    let redo_cnt = telemetry
        .get("redoCount")
        .and_then(|v| v.as_u64())
        .unwrap_or(0);
    let mem_kb = telemetry
        .get("memoryBytes")
        .and_then(|v| v.as_u64())
        .unwrap_or(0) as f64
        / 1024.0;
    let undo_stack: Vec<String> = telemetry
        .get("undoStack")
        .and_then(|v| v.as_array())
        .map(|a| {
            a.iter()
                .filter_map(|x| x.as_str().map(|s| s.to_string()))
                .collect()
        })
        .unwrap_or_default();

    let e0 = engine.clone();
    let e_sel = engine.clone();
    div()
        .flex()
        .flex_col()
        .gap_2()
        .child(
            div()
                .h(px(26.0))
                .flex()
                .items_center()
                .justify_between()
                .text_size(font_xs())
                .child(
                    div()
                        .text_color(c(TEXT_SECONDARY))
                        .child("Undo History Limit"),
                )
                .child(crate::ui::drag_number::ui_drag_number_with_steppers(
                    "ps-undo-lim",
                    limit as f32,
                    25.0,
                    25.0,
                    2000.0,
                    "",
                    Some(56.0),
                    true,
                    move |next, cx| {
                        let v = (next.round() as i64).clamp(25, 2000);
                        e0.borrow().set_project_settings_json(
                            &serde_json::json!({ "editor": { "undoHistoryLimit": v } }),
                        );
                        notify_editor_views(EditorViewKind::Workspace, cx);
                        notify_overlay_views(cx);
                    },
                )),
        )
        .child(
            div()
                .h(px(26.0))
                .flex()
                .items_center()
                .justify_between()
                .text_size(font_xs())
                .text_color(c(TEXT_SECONDARY))
                .child("Record Entity Selection in Undo Stack")
                .child(ui_switch("ps-rec-sel", rec_sel, move |_, cx| {
                    e_sel.borrow().set_project_settings_json(
                        &serde_json::json!({ "editor": { "recordSelectionUndo": !rec_sel } }),
                    );
                    notify_editor_views(EditorViewKind::Workspace, cx);
                    notify_overlay_views(cx);
                })),
        )
        .child(
            div()
                .p_2()
                .rounded(px(RADIUS_SM))
                .bg(c(SURFACE))
                .border_1()
                .border_color(c(BORDER_SUBTLE))
                .flex()
                .flex_col()
                .gap_1()
                .child(
                    div()
                        .flex()
                        .items_center()
                        .gap_2()
                        .child(ui_badge(format!("Undo: {undo_cnt}"), None))
                        .child(ui_badge(format!("Redo: {redo_cnt}"), None))
                        .child(
                            div()
                                .text_size(font_xs())
                                .text_color(c(TEXT_MUTED))
                                .child(format!("Memory: {mem_kb:.1} KB")),
                        ),
                )
                .children(
                    undo_stack
                        .iter()
                        .rev()
                        .take(10)
                        .enumerate()
                        .map(|(i, cmd)| {
                            div()
                                .id(ElementId::Name(format!("ps-undo-{i}").into()))
                                .text_size(font_xs())
                                .text_color(c(TEXT_SECONDARY))
                                .child(format!("• {cmd}"))
                        }),
                ),
        )
        .into_any_element()
}

fn small_step(
    id: impl Into<ElementId>,
    lbl: &'static str,
    on_click: impl Fn(&mut Window, &mut App) + 'static,
) -> gpui::Stateful<gpui::Div> {
    crate::ui::controls::mini_button(id)
        .on_click(move |_, win, cx| on_click(win, cx))
        .child(lbl)
}
