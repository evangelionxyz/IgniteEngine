#![allow(dead_code)]

use std::cell::RefCell;
use std::rc::Rc;

use gpui::{AnyElement, App, ParentElement, Styled, Window, div, prelude::*, px};

use crate::engine::EngineBridge;
use crate::panels::inspector::InspectorTarget;
use crate::ui::controls::{ButtonSize, ButtonVariant, ui_badge, ui_button};
use crate::ui::icons::{Icon, lucide_icon};
use crate::ui::theme::{
    BORDER_SUBTLE, FONT_UI, HEADER_BG, PRIMARY_BG, RADIUS_SM, STATUS_SUCCESS, STATUS_WARNING,
    SURFACE, TEXT_MUTED, TEXT_SECONDARY, c, font_xs,
};

pub fn render_status_bar(
    engine: &Rc<RefCell<EngineBridge>>,
    inspector_target: &Rc<RefCell<InspectorTarget>>,
    entity_count: usize,
    _window: &mut Window,
    _cx: &mut App,
) -> AnyElement {
    let (gi, fps, vsync) = {
        let eng = engine.borrow();
        let live_fps = eng.last_fps();
        (
            eng.gi_status_json(),
            if live_fps > 0.1 { live_fps } else { eng.fps },
            eng.is_vsync(),
        )
    };

    let is_baking = gi.get("isBaking").and_then(|v| v.as_bool()).unwrap_or(false);
    let has_vol = gi.get("hasVolume").and_then(|v| v.as_bool()).unwrap_or(false);
    let out_of_date = gi.get("outOfDate").and_then(|v| v.as_bool()).unwrap_or(false);
    let progress = gi.get("progress").and_then(|v| v.as_f64()).unwrap_or(0.0) as f32;
    let completed = gi.get("completedProbes").and_then(|v| v.as_u64()).unwrap_or(0);
    let total = gi.get("totalProbes").and_then(|v| v.as_u64()).unwrap_or(0);

    let spawn_btn = |id: &'static str, lbl: &'static str, preset: &'static str, ico: Icon| {
        let eng = engine.clone();
        let tgt = inspector_target.clone();
        ui_button(id, lbl, ButtonVariant::Ghost, ButtonSize::Xs, Some(ico)).on_click(
            move |_, _, cx| {
                if let Some(uid) = eng.borrow_mut().create_entity_preset(preset, 0) {
                    *tgt.borrow_mut() = InspectorTarget::Entity(uid);
                }
                cx.refresh_windows();
            },
        )
    };

    let eng_bake = engine.clone();
    let eng_cancel = engine.clone();

    div()
        .id("status-bar")
        .h(px(24.0))
        .w_full()
        .px_2()
        .bg(c(HEADER_BG))
        .border_t_1()
        .border_color(c(BORDER_SUBTLE))
        .font_family(FONT_UI)
        .flex()
        .items_center()
        .justify_between()
        .gap_2()
        // Left: quick spawn bar
        .child(
            div()
                .flex()
                .items_center()
                .gap_1()
                .child(div().text_size(font_xs()).text_color(c(TEXT_MUTED)).child("Quick Add:"))
                .child(spawn_btn("sb-cube", "Cube", "Cube", Icon::Box))
                .child(spawn_btn("sb-light", "Light", "PointLight", Icon::Lightbulb))
                .child(spawn_btn("sb-cam", "Camera", "Camera", Icon::Camera))
                .child(spawn_btn("sb-folder", "Folder", "Folder", Icon::FolderPlus)),
        )
        // Center: GI status / progress
        .child(
            div()
                .flex()
                .items_center()
                .gap_1p5()
                .when(is_baking, |this| {
                    this.child(
                        div()
                            .w(px(120.0))
                            .h(px(10.0))
                            .rounded(px(5.0))
                            .bg(c(SURFACE))
                            .overflow_hidden()
                            .child(
                                div()
                                    .h_full()
                                    .w(px((progress.clamp(0.0, 1.0) * 120.0).max(4.0)))
                                    .bg(c(PRIMARY_BG)),
                            ),
                    )
                    .child(
                        div()
                            .text_size(font_xs())
                            .text_color(c(TEXT_SECONDARY))
                            .child(format!("GI {completed}/{total} ({:.0}%)", progress * 100.0)),
                    )
                    .child(
                        ui_button("sb-gi-cancel", "Cancel", ButtonVariant::Destructive, ButtonSize::Xs, Some(Icon::X))
                            .on_click(move |_, _, cx| {
                                eng_cancel.borrow().cancel_gi_bake();
                                cx.refresh_windows();
                            }),
                    )
                })
                .when(!is_baking && has_vol && out_of_date, |this| {
                    this.child(ui_badge("GI Out of Date", Some(STATUS_WARNING)))
                        .child(
                            ui_button("sb-gi-bake", "Bake GI", ButtonVariant::Secondary, ButtonSize::Xs, Some(Icon::Sun))
                                .on_click(move |_, _, cx| {
                                    eng_bake.borrow().start_gi_bake();
                                    cx.refresh_windows();
                                }),
                        )
                })
                .when(!is_baking && has_vol && !out_of_date, |this| {
                    this.child(ui_badge("GI Up to Date", Some(STATUS_SUCCESS)))
                }),
        )
        // Right: Entity count, VSync & FPS
        .child(
            div()
                .flex()
                .items_center()
                .gap_2()
                .text_size(font_xs())
                .text_color(c(TEXT_SECONDARY))
                .child(format!("{entity_count} entities"))
                .child(div().text_color(c(TEXT_MUTED)).child("•"))
                .child(if vsync { "VSync: ON" } else { "VSync: OFF" })
                .child(div().text_color(c(TEXT_MUTED)).child("•"))
                .child(
                    div()
                        .px_1p5()
                        .rounded(px(RADIUS_SM))
                        .bg(c(SURFACE))
                        .flex()
                        .items_center()
                        .gap_1()
                        .child(lucide_icon(Icon::Activity, 10.0, STATUS_SUCCESS))
                        .child(format!("{fps:.0} FPS")),
                ),
        )
        .into_any_element()
}
