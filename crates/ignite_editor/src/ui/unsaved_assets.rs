//! Unified unsaved-asset tracking model and reusable popover / modal list widgets.

use std::rc::Rc;

use gpui::{AnyElement, App, ElementId, InteractiveElement, ParentElement, Styled, Window, div, prelude::*, px};

use crate::ui::asset_slot::asset_type_visual;
use crate::ui::controls::{ButtonSize, ButtonVariant, ui_button};
use crate::ui::icons::{Icon, lucide_icon};
use crate::ui::theme::{
    BORDER_SUBTLE, FONT_UI, HEADER_BG, RADIUS_SM, STATUS_WARNING, SURFACE, TEXT, TEXT_MUTED,
    TEXT_SECONDARY, c, c_alpha, font_xs,
};
use crate::ui::tooltip::TooltipExt;

/// Category of an unsaved change tracked by the editor.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
pub enum UnsavedKind {
    Scene,
    Project,
    Asset,
    HostedEditor,
    CodeEditor,
}

impl UnsavedKind {
    /// Parses the JSON `kind` field produced by C++ `Ignite_Assets_GetDirtyListJson`.
    pub fn from_json(s: &str) -> Self {
        match s {
            "scene" => UnsavedKind::Scene,
            "project" => UnsavedKind::Project,
            "editor" => UnsavedKind::HostedEditor,
            "code" => UnsavedKind::CodeEditor,
            _ => UnsavedKind::Asset,
        }
    }

    /// Short display badge label for the unsaved item kind.
    pub fn label(self) -> &'static str {
        match self {
            UnsavedKind::Scene => "Scene",
            UnsavedKind::Project => "Project",
            UnsavedKind::Asset => "Asset",
            UnsavedKind::HostedEditor => "Editor",
            UnsavedKind::CodeEditor => "Script",
        }
    }
}

/// One unsaved scene, project, asset, or open editor buffer.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct UnsavedItem {
    pub handle: u64,
    pub name: String,
    pub asset_type: String,
    pub path: String,
    pub kind: UnsavedKind,
}

/// Renders the body of the Status Bar's spring-animated Unsaved Assets popover.
pub fn render_unsaved_popover_content(
    items: Vec<UnsavedItem>,
    on_save_one: Rc<dyn Fn(UnsavedItem, &mut Window, &mut App)>,
    on_discard_one: Rc<dyn Fn(UnsavedItem, &mut Window, &mut App)>,
    on_save_all: Rc<dyn Fn(&mut Window, &mut App)>,
    on_discard_all: Rc<dyn Fn(&mut Window, &mut App)>,
) -> AnyElement {
    let count = items.len();
    div()
        .w_full()
        .font_family(FONT_UI)
        .flex()
        .flex_col()
        .child(
            div()
                .h(px(30.0))
                .px_2p5()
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
                        .gap_1p5()
                        .text_size(font_xs())
                        .font_weight(gpui::FontWeight::SEMIBOLD)
                        .text_color(c(TEXT))
                        .child(lucide_icon(
                            if count > 0 { Icon::CircleAlert } else { Icon::Check },
                            12.0,
                            if count > 0 {
                                STATUS_WARNING
                            } else {
                                crate::ui::theme::STATUS_SUCCESS
                            },
                        ))
                        .child(if count == 0 {
                            "All Changes Saved".to_string()
                        } else {
                            format!("{count} Unsaved Item{}", if count == 1 { "" } else { "s" })
                        }),
                ),
        )
        .child(if count == 0 {
            div()
                .p_3()
                .text_size(font_xs())
                .text_color(c(TEXT_MUTED))
                .child("No unsaved scenes, projects, or assets.")
                .into_any_element()
        } else {
            div()
                .id("unsaved-pop-scroll")
                .max_h(px(230.0))
                .overflow_y_scroll()
                .p_1p5()
                .flex()
                .flex_col()
                .gap_1()
                .children(items.into_iter().enumerate().map(|(idx, item)| {
                    let (ico, accent, _) = asset_type_visual(&item.asset_type);
                    let item_save = item.clone();
                    let item_disc = item.clone();
                    let cb_save = on_save_one.clone();
                    let cb_disc = on_discard_one.clone();
                    div()
                        .id(ElementId::Name(format!("unsaved-row-{idx}").into()))
                        .w_full()
                        .px_1p5()
                        .py_1()
                        .rounded(px(RADIUS_SM))
                        .bg(c(SURFACE))
                        .border_1()
                        .border_color(c(BORDER_SUBTLE))
                        .flex()
                        .items_center()
                        .justify_between()
                        .gap_1p5()
                        .child(
                            div()
                                .flex_1()
                                .min_w_0()
                                .flex()
                                .items_center()
                                .gap_1p5()
                                .child(lucide_icon(ico, 13.0, accent))
                                .child(
                                    div()
                                        .flex_1()
                                        .min_w_0()
                                        .flex()
                                        .flex_col()
                                        .child(
                                            div()
                                                .text_size(font_xs())
                                                .text_color(c(TEXT))
                                                .truncate()
                                                .child(item.name.clone()),
                                        )
                                        .child(
                                            div()
                                                .text_size(px(10.0))
                                                .text_color(c(TEXT_MUTED))
                                                .truncate()
                                                .child(if item.path.is_empty() {
                                                    item.kind.label().to_string()
                                                } else {
                                                    item.path.clone()
                                                }),
                                        ),
                                ),
                        )
                        .child(
                            div()
                                .flex()
                                .items_center()
                                .gap_0p5()
                                .child(
                                    ui_button(
                                        ElementId::Name(format!("unsaved-save-{idx}").into()),
                                        "",
                                        ButtonVariant::Ghost,
                                        ButtonSize::Xs,
                                        Some(Icon::Save),
                                    )
                                    .on_click(move |_, win, cx| cb_save(item_save.clone(), win, cx))
                                    .with_tooltip(format!("unsaved-tip-s-{idx}"), "Save item"),
                                )
                                .child(
                                    ui_button(
                                        ElementId::Name(format!("unsaved-disc-{idx}").into()),
                                        "",
                                        ButtonVariant::Ghost,
                                        ButtonSize::Xs,
                                        Some(Icon::X),
                                    )
                                    .on_click(move |_, win, cx| cb_disc(item_disc.clone(), win, cx))
                                    .with_tooltip(format!("unsaved-tip-d-{idx}"), "Discard dirty flag"),
                                ),
                        )
                }))
                .into_any_element()
        })
        .when(count > 0, |col| {
            col.child(
                div()
                    .p_2()
                    .bg(c(HEADER_BG))
                    .border_t_1()
                    .border_color(c(BORDER_SUBTLE))
                    .flex()
                    .items_center()
                    .justify_end()
                    .gap_1p5()
                    .child(
                        ui_button(
                            "unsaved-discard-all",
                            "Discard All",
                            ButtonVariant::Ghost,
                            ButtonSize::Xs,
                            Some(Icon::X),
                        )
                        .on_click(move |_, win, cx| on_discard_all(win, cx)),
                    )
                    .child(
                        ui_button(
                            "unsaved-save-all",
                            "Save All",
                            ButtonVariant::Primary,
                            ButtonSize::Xs,
                            Some(Icon::Save),
                        )
                        .on_click(move |_, win, cx| on_save_all(win, cx)),
                    ),
            )
        })
        .into_any_element()
}

/// Renders a compact scrollable checklist of unsaved items inside confirmation modals.
pub fn render_unsaved_modal_list(items: &[UnsavedItem]) -> AnyElement {
    div()
        .id("unsaved-modal-list")
        .max_h(px(160.0))
        .overflow_y_scroll()
        .p_1p5()
        .rounded(px(RADIUS_SM))
        .bg(c_alpha(SURFACE, 0xCC))
        .border_1()
        .border_color(c(BORDER_SUBTLE))
        .flex()
        .flex_col()
        .gap_1()
        .children(items.iter().map(|item| {
            let (ico, accent, _) = asset_type_visual(&item.asset_type);
            div()
                .flex()
                .items_center()
                .gap_1p5()
                .px_1()
                .py_0p5()
                .child(lucide_icon(ico, 12.0, accent))
                .child(
                    div()
                        .flex_1()
                        .min_w_0()
                        .text_size(font_xs())
                        .text_color(c(TEXT))
                        .truncate()
                        .child(item.name.clone()),
                )
                .child(
                    div()
                        .text_size(px(10.0))
                        .text_color(c(TEXT_SECONDARY))
                        .child(item.kind.label()),
                )
        }))
        .into_any_element()
}
