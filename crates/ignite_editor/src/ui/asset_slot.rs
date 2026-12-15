#![allow(dead_code)]

//! Shared asset-slot rendering and typed asset drag-and-drop handling.

use std::cell::RefCell;
use std::rc::Rc;

use gpui::{
    AnyElement, App, ElementId, InteractiveElement, MouseButton, ParentElement, SharedString,
    Styled, div, prelude::*, px,
};

use crate::engine::EngineBridge;
use crate::ui::controls::{ButtonSize, ButtonVariant, ui_button};
use crate::ui::icons::Icon;
use crate::ui::overlay::{
    EditorViewKind, OverlayState, notify_editor_views, notify_overlay_views,
};
use crate::ui::theme::{
    ACCENT_PREFAB, BORDER, BORDER_STRONG, RADIUS_SM, SURFACE, TEXT, TEXT_MUTED, TEXT_SECONDARY, c,
    font_xs,
};
use crate::ui::tooltip::TooltipExt;

/// Tests whether a dragged asset type is accepted by a slot's allowed types.
pub fn drag_matches_types(
    path: &str,
    allowed_types: &[&str],
    engine: &Rc<RefCell<EngineBridge>>,
) -> Option<u64> {
    let (h, typ) = engine.borrow().asset_handle_by_path(path)?;
    if allowed_types.is_empty() || allowed_types.iter().any(|t| t.eq_ignore_ascii_case(&typ)) {
        Some(h)
    } else {
        None
    }
}

/// Reusable Asset Slot widget supporting:
/// - Showing resolved asset name / filename (or `None`)
/// - Drag-and-drop assignment from Content Browser (`OverlayState::drag_ghost`)
/// - Reveal button (`FolderOpen`) to navigate and select the asset inside Content Browser
/// - Optional Clear button (`allow_clear`) to reset handle to `0`
#[allow(clippy::too_many_arguments)]
/// Renders an asset slot that accepts supported drag-and-drop assets.
pub fn ui_asset_slot(
    id: impl Into<SharedString>,
    label: impl Into<String>,
    current_handle: u64,
    allowed_types: &'static [&'static str],
    allow_clear: bool,
    engine: &Rc<RefCell<EngineBridge>>,
    overlay: &Rc<RefCell<OverlayState>>,
    on_assign: impl Fn(u64, &mut App) + 'static,
) -> AnyElement {
    let key: SharedString = id.into();
    let label_str: String = label.into();
    let assign_cb: Rc<dyn Fn(u64, &mut App)> = Rc::new(on_assign);

    let drag_path = overlay
        .borrow()
        .drag_ghost
        .as_ref()
        .and_then(|g| g.asset_path.clone());
    let can_accept = drag_path
        .as_deref()
        .and_then(|p| drag_matches_types(p, allowed_types, engine))
        .is_some();

    let display_name = if current_handle == 0 {
        if can_accept {
            "Drop to Assign".to_string()
        } else {
            "None (Drop Asset)".to_string()
        }
    } else {
        engine.borrow().asset_display_name(current_handle)
    };

    let ov_drop = overlay.clone();
    let eng_drop = engine.clone();
    let assign_drop = assign_cb.clone();
    let ov_rev = overlay.clone();
    let assign_clr = assign_cb;

    let drop_pill = div()
        .id(ElementId::Name(format!("aslot-drop-{key}").into()))
        .flex_1()
        .min_w_0()
        .h(px(20.0))
        .px_1p5()
        .rounded(px(RADIUS_SM))
        .bg(c(SURFACE))
        .border_1()
        .border_color(c(if can_accept { ACCENT_PREFAB } else { BORDER }))
        .hover(move |s| {
            s.border_color(c(if can_accept {
                ACCENT_PREFAB
            } else {
                BORDER_STRONG
            }))
        })
        .flex()
        .items_center()
        .overflow_hidden()
        .on_mouse_up(MouseButton::Left, move |_, _, cx| {
            let candidate = {
                let ov = ov_drop.borrow();
                ov.drag_ghost
                    .as_ref()
                    .and_then(|g| g.asset_path.clone())
            };
            let Some(path) = candidate else {
                return;
            };
            if let Some(new_h) = drag_matches_types(&path, allowed_types, &eng_drop) {
                ov_drop.borrow_mut().drag_ghost = None;
                cx.stop_propagation();
                (assign_drop)(new_h, cx);
                notify_overlay_views(cx);
                notify_editor_views(EditorViewKind::Inspector, cx);
            }
        })
        .with_tooltip(
            format!("tip-aslot-drop-{key}"),
            "Drag and drop an asset from Content Browser to assign",
        )
        .child(
            div()
                .flex_1()
                .min_w_0()
                .truncate()
                .text_size(font_xs())
                .text_color(c(if current_handle == 0 {
                    if can_accept { ACCENT_PREFAB } else { TEXT_MUTED }
                } else {
                    TEXT
                }))
                .child(display_name),
        );

    div()
        .min_h(px(22.0))
        .flex()
        .items_center()
        .justify_between()
        .gap_1p5()
        .when(!label_str.is_empty(), |d| {
            d.child(
                div()
                    .max_w(px(110.0))
                    .flex_shrink_0()
                    .truncate()
                    .text_size(font_xs())
                    .text_color(c(TEXT_SECONDARY))
                    .child(label_str),
            )
        })
        .child(
            div()
                .flex_1()
                .min_w_0()
                .flex()
                .items_center()
                .gap_1()
                .child(drop_pill)
                .when(current_handle != 0, |d| {
                    d.child(
                        ui_button(
                            ElementId::Name(format!("aslot-rev-{key}").into()),
                            "",
                            ButtonVariant::Ghost,
                            ButtonSize::Xs,
                            Some(Icon::FolderOpen),
                        )
                        .on_mouse_down(MouseButton::Left, |_, _, cx| cx.stop_propagation())
                        .on_click(move |_, _, cx| {
                            ov_rev.borrow_mut().pending_reveal_asset = Some(current_handle);
                            notify_editor_views(EditorViewKind::Workspace, cx);
                        })
                        .with_tooltip(
                            format!("tip-aslot-rev-{key}"),
                            "Reveal asset in Content Browser",
                        ),
                    )
                })
                .when(allow_clear && current_handle != 0, |d| {
                    d.child(
                        ui_button(
                            ElementId::Name(format!("aslot-clr-{key}").into()),
                            "",
                            ButtonVariant::Ghost,
                            ButtonSize::Xs,
                            Some(Icon::X),
                        )
                        .on_mouse_down(MouseButton::Left, |_, _, cx| cx.stop_propagation())
                        .on_click(move |_, _, cx| {
                            (assign_clr)(0, cx);
                            notify_editor_views(EditorViewKind::Inspector, cx);
                        })
                        .with_tooltip(
                            format!("tip-aslot-clr-{key}"),
                            "Clear assigned asset",
                        ),
                    )
                }),
        )
        .into_any_element()
}
