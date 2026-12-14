use std::cell::RefCell;
use std::collections::HashSet;
use std::rc::Rc;

use gpui::{Context, IntoElement, ParentElement, Styled, Window, div, prelude::*, px};

use crate::engine::{EngineBridge, HierarchyNodeJson, count_entities_in_tree};
use crate::panels::inspector::InspectorTarget;
use crate::theme::{
    BORDER, BTN_BG, BTN_HOVER, DANGER_BG, DANGER_HOVER, DANGER_TEXT, HEADER_BG, PANEL_BG,
    PANEL_HEADER_H, PRIMARY_BG, PRIMARY_FG, ROW_H, TEXT, TEXT_DISABLED, TEXT_MUTED,
    TEXT_SECONDARY, c, font_sm, font_xs,
};

pub struct HierarchyPanel {
    engine: Rc<RefCell<EngineBridge>>,
    inspector_target: Rc<RefCell<InspectorTarget>>,
    collapsed: HashSet<u64>,
}

impl HierarchyPanel {
    pub fn new(
        engine: Rc<RefCell<EngineBridge>>,
        inspector_target: Rc<RefCell<InspectorTarget>>,
    ) -> Self {
        Self {
            engine,
            inspector_target,
            collapsed: HashSet::new(),
        }
    }

    pub fn render_panel(
        &mut self,
        hierarchy: &[HierarchyNodeJson],
        selected_uuid: Option<u64>,
        _window: &mut Window,
        cx: &mut Context<Self>,
    ) -> impl IntoElement {
        let total = count_entities_in_tree(hierarchy);

        let mut flat_rows: Vec<(u64, String, bool, usize, bool, bool)> = Vec::new();
        self.flatten_tree(hierarchy, 0, &mut flat_rows);

        let header_btn = |id: &'static str, label: &'static str, danger: bool| {
            div()
                .id(id)
                .h(px(18.0))
                .px_1p5()
                .flex()
                .items_center()
                .text_size(font_xs())
                .cursor_pointer()
                .bg(c(if danger { DANGER_BG } else { BTN_BG }))
                .border_1()
                .border_color(c(BORDER))
                .text_color(c(if danger { DANGER_TEXT } else { TEXT_SECONDARY }))
                .hover(move |s| {
                    s.bg(c(if danger { DANGER_HOVER } else { BTN_HOVER }))
                        .text_color(c(TEXT))
                })
                .child(label)
        };

        div()
            .flex()
            .flex_col()
            .size_full()
            .bg(c(PANEL_BG))
            .child(
                div()
                    .flex()
                    .items_center()
                    .justify_between()
                    .h(px(PANEL_HEADER_H))
                    .px_2p5()
                    .bg(c(HEADER_BG))
                    .border_b_1()
                    .border_color(c(BORDER))
                    .child(
                        div()
                            .flex()
                            .items_center()
                            .gap_1p5()
                            .child(
                                div()
                                    .text_size(font_sm())
                                    .font_weight(gpui::FontWeight::SEMIBOLD)
                                    .text_color(c(TEXT))
                                    .child("Hierarchy"),
                            )
                            .child(
                                div()
                                    .text_size(font_xs())
                                    .text_color(c(TEXT_MUTED))
                                    .child(format!("({total})")),
                            ),
                    )
                    .child(
                        div()
                            .flex()
                            .items_center()
                            .gap_1()
                            .child(
                                header_btn("hierarchy-add-entity", "+ Entity", false).on_click(
                                    cx.listener(move |this, _, _, cx| {
                                        let parent = selected_uuid.unwrap_or(0);
                                        if let Some(new_id) =
                                            this.engine.borrow_mut().create_entity("Entity", parent)
                                        {
                                            *this.inspector_target.borrow_mut() =
                                                InspectorTarget::Entity(new_id);
                                        }
                                        cx.notify();
                                    }),
                                ),
                            )
                            .when_some(selected_uuid, |this, uuid| {
                                this.child(
                                    header_btn("hierarchy-dup-entity", "Dup", false).on_click(
                                        cx.listener(move |this, _, _, cx| {
                                            if let Some(new_id) =
                                                this.engine.borrow_mut().duplicate_entity(uuid)
                                            {
                                                *this.inspector_target.borrow_mut() =
                                                    InspectorTarget::Entity(new_id);
                                            }
                                            cx.notify();
                                        }),
                                    ),
                                )
                                .child(
                                    header_btn("hierarchy-del-entity", "Del", true).on_click(
                                        cx.listener(move |this, _, _, cx| {
                                            if this.engine.borrow_mut().delete_entity(uuid) {
                                                *this.inspector_target.borrow_mut() =
                                                    InspectorTarget::None;
                                            }
                                            cx.notify();
                                        }),
                                    ),
                                )
                            }),
                    ),
            )
            .child(
                div()
                    .id("hierarchy-scroll")
                    .flex_1()
                    .min_h_0()
                    .overflow_y_scroll()
                    .p_1()
                    .flex()
                    .flex_col()
                    .gap_0p5()
                    .when(flat_rows.is_empty(), |this| {
                        this.child(
                            div()
                                .p_2()
                                .text_size(font_xs())
                                .text_color(c(TEXT_MUTED))
                                .child("No entities in active scene."),
                        )
                    })
                    .children(flat_rows.into_iter().enumerate().map(
                        |(idx, (uuid, name, is_active, depth, has_children, is_collapsed))| {
                            let is_selected = selected_uuid == Some(uuid);
                            let indent = px(4.0 + (depth as f32) * 12.0);
                            let label = if name.is_empty() {
                                format!("Entity {uuid}")
                            } else {
                                name
                            };

                            div()
                                .id(("hierarchy-row", idx))
                                .h(px(ROW_H))
                                .pl(indent)
                                .pr_1p5()
                                .flex()
                                .items_center()
                                .gap_1()
                                .text_size(font_sm())
                                .cursor_pointer()
                                .bg(c(if is_selected { PRIMARY_BG } else { PANEL_BG }))
                                .text_color(c(if is_selected {
                                    PRIMARY_FG
                                } else if is_active {
                                    TEXT_SECONDARY
                                } else {
                                    TEXT_DISABLED
                                }))
                                .hover(|s| {
                                    if is_selected {
                                        s
                                    } else {
                                        s.bg(c(BTN_BG)).text_color(c(TEXT))
                                    }
                                })
                                .on_click(cx.listener(move |this, _, _, cx| {
                                    this.engine.borrow_mut().select_entity(Some(uuid));
                                    *this.inspector_target.borrow_mut() =
                                        InspectorTarget::Entity(uuid);
                                    cx.notify();
                                }))
                                .child(if has_children {
                                    div()
                                        .id(("hierarchy-toggle", idx))
                                        .w(px(14.0))
                                        .h(px(14.0))
                                        .flex()
                                        .items_center()
                                        .justify_center()
                                        .text_size(font_xs())
                                        .on_click(cx.listener(move |this, _, _, cx| {
                                            if !this.collapsed.remove(&uuid) {
                                                this.collapsed.insert(uuid);
                                            }
                                            cx.notify();
                                        }))
                                        .child(if is_collapsed { ">" } else { "v" })
                                        .into_any_element()
                                } else {
                                    div().w(px(14.0)).into_any_element()
                                })
                                .child(div().flex_1().truncate().child(label))
                        },
                    )),
            )
    }

    fn flatten_tree(
        &self,
        nodes: &[HierarchyNodeJson],
        depth: usize,
        out: &mut Vec<(u64, String, bool, usize, bool, bool)>,
    ) {
        for node in nodes {
            let has_children = !node.children.is_empty();
            let is_collapsed = self.collapsed.contains(&node.raw_id);
            out.push((
                node.raw_id,
                node.name.clone(),
                node.is_active,
                depth,
                has_children,
                is_collapsed,
            ));
            if has_children && !is_collapsed {
                self.flatten_tree(&node.children, depth + 1, out);
            }
        }
    }
}
