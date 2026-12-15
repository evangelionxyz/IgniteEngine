#![allow(dead_code)]

use std::collections::HashSet;
use std::rc::Rc;

use gpui::{
    AnyElement, App, Bounds, Entity, IntoElement, MouseButton, MouseDownEvent, MouseMoveEvent,
    MouseUpEvent, ParentElement, Pixels, Point, Styled, UniformListScrollHandle, Window, canvas,
    div, prelude::*, px, uniform_list,
};

use crate::ui::icons::{Icon, lucide_icon};
use crate::ui::scrollbar::uniform_list_scrollbar;
use crate::ui::text_input::TextInput;
use crate::ui::theme::{
    ACCENT_CAMERA, BTN_BG, BTN_HOVER, DROP_LINE, FONT_UI, PANEL_BG, PRIMARY_BG, PRIMARY_FG,
    RADIUS_SM, RADIUS_XS, ROW_H, TEXT, TEXT_DISABLED, TEXT_MUTED, TEXT_SECONDARY, c, c_alpha,
    font_sm, font_xs,
};

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum DropPosition {
    Above,
    Inside,
    Below,
}

/// Computes the 3-zone hierarchy drop position from cursor Y offset within a row.
/// Top 25% -> Above, Middle 50% -> Inside, Bottom 25% -> Below.
pub fn compute_drop_position(local_y: f32, row_h: f32) -> DropPosition {
    let h = row_h.max(1.0);
    let frac = (local_y / h).clamp(0.0, 1.0);
    if frac < 0.25 {
        DropPosition::Above
    } else if frac > 0.75 {
        DropPosition::Below
    } else {
        DropPosition::Inside
    }
}

#[derive(Clone, Debug)]
pub struct TreeRow {
    pub id: u64,
    pub label: String,
    pub icon: Icon,
    pub icon_color: u32,
    pub badge: Option<String>,
    pub depth: usize,
    pub has_children: bool,
    pub is_collapsed: bool,
    pub is_dimmed: bool,
    pub is_visible: Option<bool>,
    pub accent_label: Option<u32>,
}

pub struct TreeState {
    pub collapsed: HashSet<u64>,
    pub selected: HashSet<u64>,
    pub primary_selected: Option<u64>,
    pub anchor_selected: Option<u64>,
    pub renaming_id: Option<u64>,
    pub rename_input: Option<Entity<TextInput>>,
    pub dragging_ids: Option<Vec<u64>>,
    pub drag_start_pos: Option<Point<Pixels>>,
    pub drop_target: Option<(u64, DropPosition)>,
    pub scroll_handle: UniformListScrollHandle,
}

impl Default for TreeState {
    fn default() -> Self {
        Self {
            collapsed: HashSet::new(),
            selected: HashSet::new(),
            primary_selected: None,
            anchor_selected: None,
            renaming_id: None,
            rename_input: None,
            dragging_ids: None,
            drag_start_pos: None,
            drop_target: None,
            scroll_handle: UniformListScrollHandle::new(),
        }
    }
}

impl TreeState {
    pub fn set_single_selection(&mut self, id: Option<u64>) {
        self.selected.clear();
        if let Some(uid) = id {
            self.selected.insert(uid);
        }
        self.primary_selected = id;
        self.anchor_selected = id;
    }

    pub fn toggle_selection(&mut self, id: u64) {
        if self.selected.contains(&id) {
            self.selected.remove(&id);
            if self.primary_selected == Some(id) {
                self.primary_selected = self.selected.iter().next().copied();
            }
        } else {
            self.selected.insert(id);
            self.primary_selected = Some(id);
            self.anchor_selected = Some(id);
        }
    }

    pub fn range_select(&mut self, rows: &[TreeRow], target_id: u64) {
        let Some(anchor) = self.anchor_selected else {
            self.set_single_selection(Some(target_id));
            return;
        };
        let a_idx = rows.iter().position(|r| r.id == anchor);
        let b_idx = rows.iter().position(|r| r.id == target_id);
        if let (Some(a), Some(b)) = (a_idx, b_idx) {
            self.selected.clear();
            let (lo, hi) = if a <= b { (a, b) } else { (b, a) };
            for r in &rows[lo..=hi] {
                self.selected.insert(r.id);
            }
            self.primary_selected = Some(target_id);
        } else {
            self.set_single_selection(Some(target_id));
        }
    }
}

pub struct TreeCallbacks {
    pub on_select: Rc<dyn Fn(u64, bool, bool, &mut Window, &mut App)>,
    pub on_toggle_collapse: Rc<dyn Fn(u64, &mut Window, &mut App)>,
    pub on_toggle_visibility: Option<Rc<dyn Fn(u64, &mut Window, &mut App)>>,
    pub on_activate: Rc<dyn Fn(u64, &mut Window, &mut App)>,
    pub on_context_menu: Rc<dyn Fn(Option<u64>, Point<Pixels>, &mut Window, &mut App)>,
    pub on_drop: Option<Rc<dyn Fn(Vec<u64>, u64, DropPosition, &mut Window, &mut App)>>,
    pub on_drop_root: Option<Rc<dyn Fn(Vec<u64>, &mut Window, &mut App)>>,
    pub on_rename_commit: Option<Rc<dyn Fn(u64, String, &mut Window, &mut App)>>,
    pub on_rename_cancel: Option<Rc<dyn Fn(&mut Window, &mut App)>>,
}

pub fn render_tree_view(
    id: impl Into<gpui::ElementId>,
    rows: Vec<TreeRow>,
    state: &Rc<std::cell::RefCell<TreeState>>,
    empty_label: &'static str,
    callbacks: TreeCallbacks,
    _window: &mut Window,
    _cx: &mut App,
) -> AnyElement {
    let row_count = rows.len();
    let scroll_handle = state.borrow().scroll_handle.clone();

    if row_count == 0 {
        let on_ctx_empty = callbacks.on_context_menu.clone();
        return div()
            .id(id)
            .size_full()
            .p_3()
            .font_family(FONT_UI)
            .text_size(font_xs())
            .text_color(c(TEXT_MUTED))
            .on_mouse_down(MouseButton::Right, move |ev, window, cx| {
                cx.stop_propagation();
                on_ctx_empty(None, ev.position, window, cx);
            })
            .child(empty_label)
            .into_any_element();
    }

    let rows_rc = Rc::new(rows);
    let ordered_ids: Rc<Vec<u64>> = Rc::new(rows_rc.iter().map(|r| r.id).collect());
    let state_for_list = state.clone();
    let rows_for_list = rows_rc.clone();
    let ordered_for_list = ordered_ids.clone();
    let cbs = Rc::new(callbacks);
    let cbs_list = cbs.clone();

    let list_el = uniform_list(id, row_count, move |range, window, cx| {
        let mut out = Vec::with_capacity(range.len());
        let st = state_for_list.borrow();
        let renaming_id = st.renaming_id;
        let rename_ent = st.rename_input.clone();
        let drop_target = st.drop_target;
        let selected = st.selected.clone();
        let primary = st.primary_selected;
        let is_dragging = st.dragging_ids.is_some();
        drop(st);

        for idx in range {
            let row = &rows_for_list[idx];
            let uid = row.id;
            let is_selected = selected.contains(&uid) || primary == Some(uid);
            let is_primary = primary == Some(uid);
            let is_renaming = renaming_id == Some(uid);
            let indent = px(6.0 + (row.depth as f32) * 14.0);
            let row_drop = drop_target.and_then(|(tid, pos)| if tid == uid { Some(pos) } else { None });

            let label_color = if is_selected {
                PRIMARY_FG
            } else if row.is_dimmed {
                TEXT_DISABLED
            } else if let Some(acc) = row.accent_label {
                acc
            } else {
                TEXT_SECONDARY
            };

            let icon_color = if is_selected {
                PRIMARY_FG
            } else if row.is_dimmed {
                TEXT_DISABLED
            } else {
                row.icon_color
            };

            let rename_el = if is_renaming {
                rename_ent
                    .as_ref()
                    .map(|e| e.update(cx, |ti, cx| ti.render_input(window, cx)))
            } else {
                None
            };

            let row_bounds_ref: Rc<std::cell::RefCell<Bounds<Pixels>>> =
                Rc::new(std::cell::RefCell::new(Bounds::default()));
            let bounds_for_canvas = row_bounds_ref.clone();
            let bounds_for_move = row_bounds_ref.clone();

            let state_down = state_for_list.clone();
            let state_move = state_for_list.clone();
            let state_hover = state_for_list.clone();
            let state_right = state_for_list.clone();
            let state_up = state_for_list.clone();
            let ordered_for_move = ordered_for_list.clone();
            let cb_select_left = cbs_list.on_select.clone();
            let cb_select_right = cbs_list.on_select.clone();
            let cb_toggle = cbs_list.on_toggle_collapse.clone();
            let cb_toggle_vis = cbs_list.on_toggle_visibility.clone();
            let cb_activate = cbs_list.on_activate.clone();
            let cb_ctx = cbs_list.on_context_menu.clone();
            let cb_drop_down = cbs_list.on_drop.clone();
            let cb_drop_up = cbs_list.on_drop.clone();

            let mut item = div()
                .id(("tree-row", idx))
                .relative()
                .w_full()
                .h(px(ROW_H))
                .pl(px(4.0))
                .pr_2()
                .rounded(px(RADIUS_SM))
                .flex()
                .items_center()
                .gap_1()
                .font_family(FONT_UI)
                .text_size(font_sm())
                .cursor_pointer()
                .bg(c(if is_selected {
                    PRIMARY_BG
                } else if row_drop == Some(DropPosition::Inside) {
                    BTN_HOVER
                } else {
                    PANEL_BG
                }))
                .when(row_drop == Some(DropPosition::Inside), |d| {
                    d.border_1().border_color(c(DROP_LINE))
                })
                .text_color(c(label_color))
                .when(!is_selected, |d| {
                    d.hover(|s| s.bg(c(BTN_BG)).text_color(c(TEXT)))
                })
                .on_mouse_down(MouseButton::Left, move |ev: &MouseDownEvent, window, cx| {
                    cx.stop_propagation();
                    let mut st = state_down.borrow_mut();
                    st.drag_start_pos = Some(ev.position);
                    drop(st);
                    let _ = &cb_drop_down;
                    if ev.click_count >= 2 {
                        cb_activate(uid, window, cx);
                    }
                })
                .on_mouse_down(MouseButton::Right, move |ev: &MouseDownEvent, window, cx| {
                    cx.stop_propagation();
                    if !state_right.borrow().selected.contains(&uid) {
                        cb_select_right(uid, false, false, window, cx);
                    }
                    cb_ctx(Some(uid), ev.position, window, cx);
                })
                .on_hover(move |hovered, _, cx| {
                    if !*hovered {
                        let mut st = state_hover.borrow_mut();
                        if st.dragging_ids.is_some()
                            && st.drop_target.is_some_and(|(tid, _)| tid == uid)
                        {
                            st.drop_target = None;
                            cx.refresh_windows();
                        }
                    }
                })
                .on_mouse_move(move |ev: &MouseMoveEvent, _, cx| {
                    let mut st = state_move.borrow_mut();
                    if let Some(start) = st.drag_start_pos {
                        let dx = f32::from(ev.position.x - start.x);
                        let dy = f32::from(ev.position.y - start.y);
                        if st.dragging_ids.is_none() && (dx * dx + dy * dy) > 25.0 {
                            let list: Vec<u64> = if st.selected.contains(&uid) {
                                ordered_for_move
                                    .iter()
                                    .copied()
                                    .filter(|id| st.selected.contains(id))
                                    .collect()
                            } else {
                                vec![uid]
                            };
                            st.dragging_ids = Some(if list.is_empty() { vec![uid] } else { list });
                        }
                    }
                    if st.dragging_ids.is_some() {
                        let b = *bounds_for_move.borrow();
                        let local_y = f32::from(ev.position.y - b.origin.y);
                        let pos = compute_drop_position(local_y, ROW_H);
                        if st.drop_target != Some((uid, pos)) {
                            st.drop_target = Some((uid, pos));
                            cx.refresh_windows();
                        }
                    }
                })
                .on_mouse_up(MouseButton::Left, move |ev: &MouseUpEvent, window, cx| {
                    let mut st = state_up.borrow_mut();
                    let start_pos = st.drag_start_pos.take();
                    let dragged = st.dragging_ids.take();
                    let target = st.drop_target.take();
                    drop(st);
                    if let (Some(src), Some((dst, pos)), Some(drop_fn)) =
                        (dragged.as_ref(), target, &cb_drop_up)
                    {
                        cx.stop_propagation();
                        if !src.contains(&dst) {
                            drop_fn(src.clone(), dst, pos, window, cx);
                        } else {
                            cx.refresh_windows();
                        }
                    } else if dragged.is_none() {
                        let was_click = start_pos.is_some_and(|p0| {
                            let dx = f32::from(ev.position.x - p0.x);
                            let dy = f32::from(ev.position.y - p0.y);
                            (dx * dx + dy * dy) <= 25.0
                        });
                        if was_click && ev.click_count < 2 {
                            cb_select_left(uid, ev.modifiers.control, ev.modifiers.shift, window, cx);
                        }
                    }
                })
                // Track row bounds for accurate 3-zone drop calculation
                .child(
                    canvas(
                        |_, _, _| {},
                        move |bounds, _, _, _| {
                            *bounds_for_canvas.borrow_mut() = bounds;
                        },
                    )
                    .absolute()
                    .size_full(),
                )
                // Optional subtle semantic left bar on primary selection
                .when(is_primary && !is_selected, |d| {
                    d.child(
                        div()
                            .absolute()
                            .left_0()
                            .top(px(3.0))
                            .bottom(px(3.0))
                            .w(px(2.5))
                            .rounded(px(RADIUS_XS))
                            .bg(c(ACCENT_CAMERA)),
                    )
                })
                // Optional left-side visibility eye toggle
                .when_some(row.is_visible, |d, visible| {
                    let cb_vis = cb_toggle_vis.clone();
                    let eye_col = if is_selected {
                        PRIMARY_FG
                    } else if visible {
                        TEXT_SECONDARY
                    } else {
                        TEXT_DISABLED
                    };
                    d.child(
                        div()
                            .id(("tree-vis", idx))
                            .w(px(18.0))
                            .h(px(18.0))
                            .rounded(px(RADIUS_XS))
                            .flex_shrink_0()
                            .flex()
                            .items_center()
                            .justify_center()
                            .hover(|s| {
                                s.bg(if is_selected {
                                    c_alpha(PRIMARY_FG, 0x22)
                                } else {
                                    c(BTN_HOVER).into()
                                })
                            })
                            .on_mouse_down(MouseButton::Left, |_, _, cx| cx.stop_propagation())
                            .on_click(move |_, window, cx| {
                                if let Some(cb) = &cb_vis {
                                    cb(uid, window, cx);
                                }
                            })
                            .child(lucide_icon(
                                if visible { Icon::Eye } else { Icon::EyeOff },
                                12.0,
                                eye_col,
                            )),
                    )
                })
                // Depth indent spacer (placed after fixed left-side eye toggle)
                .child(div().w(indent).flex_shrink_0())
                // Expand/collapse chevron
                .child(if row.has_children {
                    div()
                        .id(("tree-chevron", idx))
                        .w(px(14.0))
                        .h(px(14.0))
                        .rounded(px(RADIUS_XS))
                        .flex()
                        .items_center()
                        .justify_center()
                        .on_mouse_down(MouseButton::Left, |_, _, cx| cx.stop_propagation())
                        .on_click(move |_, window, cx| cb_toggle(uid, window, cx))
                        .child(lucide_icon(
                            if row.is_collapsed {
                                Icon::ChevronRight
                            } else {
                                Icon::ChevronDown
                            },
                            11.0,
                            if is_selected { PRIMARY_FG } else { TEXT_MUTED },
                        ))
                        .into_any_element()
                } else {
                    div().w(px(14.0)).flex_shrink_0().into_any_element()
                })
                // Semantic icon
                .child(lucide_icon(row.icon, 13.0, icon_color))
                // Label or inline rename input
                .child(if let Some(el) = rename_el {
                    div().flex_1().min_w_0().child(el).into_any_element()
                } else {
                    div().flex_1().min_w_0().truncate().child(row.label.clone()).into_any_element()
                })
                // Optional badge
                .when_some(row.badge.clone(), |d, badge| {
                    d.child(
                        div()
                            .px_1()
                            .rounded(px(RADIUS_XS))
                            .bg(if is_selected {
                                c_alpha(PRIMARY_FG, 0x22)
                            } else {
                                c(BTN_BG).into()
                            })
                            .text_size(font_xs())
                            .text_color(c(if is_selected { PRIMARY_FG } else { TEXT_MUTED }))
                            .child(badge),
                    )
                });

            if is_dragging && row_drop == Some(DropPosition::Above) {
                item = item.child(
                    div()
                        .absolute()
                        .top_0()
                        .left(px(4.0))
                        .right(px(4.0))
                        .h(px(2.0))
                        .rounded(px(RADIUS_XS))
                        .bg(c(DROP_LINE)),
                );
            } else if is_dragging && row_drop == Some(DropPosition::Below) {
                item = item.child(
                    div()
                        .absolute()
                        .bottom_0()
                        .left(px(4.0))
                        .right(px(4.0))
                        .h(px(2.0))
                        .rounded(px(RADIUS_XS))
                        .bg(c(DROP_LINE)),
                );
            }

            let _ = window;
            out.push(item.into_any_element());
        }
        out
    })
    .track_scroll(&scroll_handle)
    .size_full();

    let on_ctx_bg = cbs.on_context_menu.clone();
    let on_drop_root_bg = cbs.on_drop_root.clone();
    let state_clear_drag = state.clone();
    let root_drop_active = {
        let st = state.borrow();
        st.dragging_ids.is_some() && st.drop_target.is_none() && cbs.on_drop_root.is_some()
    };
    let v_scrollbar = uniform_list_scrollbar("tree-sb", &scroll_handle);
    div()
        .relative()
        .size_full()
        .py_1()
        .on_mouse_down(MouseButton::Right, move |ev, window, cx| {
            on_ctx_bg(None, ev.position, window, cx);
        })
        .on_mouse_up(MouseButton::Left, move |_, window, cx| {
            let mut st = state_clear_drag.borrow_mut();
            st.drag_start_pos = None;
            let dragged = st.dragging_ids.take();
            st.drop_target = None;
            drop(st);
            if let (Some(ids), Some(cb_root)) = (dragged, &on_drop_root_bg) {
                cb_root(ids, window, cx);
            } else {
                cx.refresh_windows();
            }
        })
        .child(list_el)
        .when(root_drop_active, |d| {
            d.child(
                div()
                    .absolute()
                    .bottom_1()
                    .left_2()
                    .right_2()
                    .h(px(22.0))
                    .rounded(px(RADIUS_SM))
                    .border_1()
                    .border_color(c(DROP_LINE))
                    .bg(c_alpha(DROP_LINE, 0x22))
                    .flex()
                    .items_center()
                    .justify_center()
                    .text_size(font_xs())
                    .text_color(c(PRIMARY_FG))
                    .child("Drop to move to Scene Root"),
            )
        })
        .when_some(v_scrollbar, |d, sb| d.child(sb))
        .into_any_element()
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn tree_drop_position_three_zones() {
        assert_eq!(compute_drop_position(0.0, 22.0), DropPosition::Above);
        assert_eq!(compute_drop_position(5.0, 22.0), DropPosition::Above);
        assert_eq!(compute_drop_position(11.0, 22.0), DropPosition::Inside);
        assert_eq!(compute_drop_position(16.0, 22.0), DropPosition::Inside);
        assert_eq!(compute_drop_position(17.0, 22.0), DropPosition::Below);
        assert_eq!(compute_drop_position(22.0, 22.0), DropPosition::Below);
    }
}
