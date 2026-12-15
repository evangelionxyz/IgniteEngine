#![allow(dead_code)]

//! Reusable hierarchical tree view rows and expansion state.

use std::collections::{HashMap, HashSet};
use std::rc::Rc;

use gpui::{
    AnyElement, App, Bounds, Entity, IntoElement, MouseButton, MouseDownEvent, MouseMoveEvent,
    MouseUpEvent, ParentElement, Pixels, Point, Styled, UniformListScrollHandle, Window, canvas,
    div, prelude::*, px, uniform_list,
};

use crate::ui::icons::{Icon, lucide_icon};
use crate::ui::overlay::{EditorViewKind, notify_editor_views};
use crate::ui::scrollbar::uniform_list_scrollbar;
use crate::ui::text_input::TextInput;
use crate::ui::theme::{
    ACCENT_CAMERA, BTN_BG, BTN_HOVER, DROP_LINE, FONT_UI, PANEL_BG, PRIMARY_BG, PRIMARY_FG,
    RADIUS_SM, RADIUS_XS, ROW_H, TEXT, TEXT_DISABLED, TEXT_MUTED, TEXT_SECONDARY, c, c_alpha,
    font_sm, font_xs,
};

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
/// Drop location within a tree row.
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
/// Display and hierarchy metadata for one row in a tree view.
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

/// Mutable interaction state shared by rows in one tree view.
pub struct TreeState {
    pub collapsed: HashSet<u64>,
    pub selected: HashSet<u64>,
    pub primary_selected: Option<u64>,
    pub anchor_selected: Option<u64>,
    pub renaming_id: Option<u64>,
    pub rename_input: Option<Entity<TextInput>>,
    pub dragging_ids: Option<Vec<u64>>,
    pub drag_start_pos: Option<Point<Pixels>>,
    pub drag_anchor_uid: Option<u64>,
    pub drop_target: Option<(u64, DropPosition)>,
    pub row_bounds: HashMap<u64, Bounds<Pixels>>,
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
            drag_anchor_uid: None,
            drop_target: None,
            row_bounds: HashMap::new(),
            scroll_handle: UniformListScrollHandle::new(),
        }
    }
}

impl TreeState {
    /// Replaces the selection with one optional item and resets the range anchor.
    pub fn set_single_selection(&mut self, id: Option<u64>) {
        self.selected.clear();
        if let Some(uid) = id {
            self.selected.insert(uid);
        }
        self.primary_selected = id;
        self.anchor_selected = id;
    }

    /// Toggles one item in the selection and updates the primary selection.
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

    /// Selects the inclusive row range between the anchor and target identifiers.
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

/// Callbacks supplied by the owner for tree selection, editing, and drag/drop.
pub struct TreeCallbacks {
    pub on_select: Rc<dyn Fn(u64, bool, bool, &mut Window, &mut App)>,
    pub on_toggle_collapse: Rc<dyn Fn(u64, &mut Window, &mut App)>,
    pub on_toggle_visibility: Option<Rc<dyn Fn(u64, &mut Window, &mut App)>>,
    pub on_activate: Rc<dyn Fn(u64, &mut Window, &mut App)>,
    pub on_context_menu: Rc<dyn Fn(Option<u64>, Point<Pixels>, &mut Window, &mut App)>,
    pub drop_inside_label: &'static str,
    pub drop_root_label: &'static str,
    pub on_drop: Option<Rc<dyn Fn(Vec<u64>, u64, DropPosition, &mut Window, &mut App)>>,
    pub on_drop_root: Option<Rc<dyn Fn(Vec<u64>, &mut Window, &mut App)>>,
    pub on_rename_commit: Option<Rc<dyn Fn(u64, String, &mut Window, &mut App)>>,
    pub on_rename_cancel: Option<Rc<dyn Fn(&mut Window, &mut App)>>,
}

/// Renders a virtualized tree view and routes row interactions to its owner.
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
    let row_depths: Rc<Vec<usize>> = Rc::new(rows_rc.iter().map(|r| r.depth).collect());
    {
        let keep: HashSet<u64> = ordered_ids.iter().copied().collect();
        state
            .borrow_mut()
            .row_bounds
            .retain(|k, _| keep.contains(k));
    }
    let state_for_list = state.clone();
    let rows_for_list = rows_rc.clone();
    let ordered_for_list = ordered_ids.clone();
    let depths_for_list = row_depths.clone();
    let cbs = Rc::new(callbacks);
    let cbs_list = cbs.clone();

    let list_el = uniform_list(id, row_count, move |range, window, _cx| {
        let mut out = Vec::with_capacity(range.len());
        let st = state_for_list.borrow();
        let renaming_id = st.renaming_id;
        let rename_ent = st.rename_input.clone();
        let drop_target = st.drop_target;
        let selected = st.selected.clone();
        let primary = st.primary_selected;
        let dragging_set: HashSet<u64> = st
            .dragging_ids
            .as_ref()
            .map(|v| v.iter().copied().collect())
            .unwrap_or_default();
        let blocked_set = if dragging_set.is_empty() {
            HashSet::new()
        } else {
            collect_drag_and_descendants(&ordered_for_list, &depths_for_list, &dragging_set)
        };
        let is_dragging = !dragging_set.is_empty() && cbs_list.on_drop.is_some();
        drop(st);

        for idx in range {
            let row = &rows_for_list[idx];
            let uid = row.id;
            let is_selected = selected.contains(&uid) || primary == Some(uid);
            let is_primary = primary == Some(uid);
            let is_renaming = renaming_id == Some(uid);
            let is_drag_source = is_dragging && dragging_set.contains(&uid);
            let can_receive_drop = is_dragging && !blocked_set.contains(&uid);
            let indent = px(6.0 + (row.depth as f32) * 14.0);
            let row_drop = if can_receive_drop {
                drop_target.and_then(|(tid, pos)| if tid == uid { Some(pos) } else { None })
            } else {
                None
            };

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
                rename_ent.clone()
            } else {
                None
            };

            let state_paint = state_for_list.clone();
            let state_down = state_for_list.clone();
            let state_right = state_for_list.clone();
            let cb_select_right = cbs_list.on_select.clone();
            let cb_toggle = cbs_list.on_toggle_collapse.clone();
            let cb_toggle_vis = cbs_list.on_toggle_visibility.clone();
            let cb_activate = cbs_list.on_activate.clone();
            let cb_ctx = cbs_list.on_context_menu.clone();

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
                .when(is_drag_source, |d| d.opacity(0.42))
                .bg(if row_drop == Some(DropPosition::Inside) {
                    c_alpha(DROP_LINE, 0x38)
                } else if is_selected {
                    c(PRIMARY_BG)
                } else {
                    c(PANEL_BG)
                })
                .when(row_drop == Some(DropPosition::Inside), |d| {
                    d.border_2().border_color(c(DROP_LINE))
                })
                .when(
                    matches!(row_drop, Some(DropPosition::Above | DropPosition::Below)),
                    |d| d.bg(c_alpha(DROP_LINE, 0x16)),
                )
                .text_color(c(label_color))
                .when(
                    !is_selected && row_drop != Some(DropPosition::Inside),
                    |d| d.hover(|s| s.bg(c(BTN_BG)).text_color(c(TEXT))),
                )
                .on_mouse_down(MouseButton::Left, move |ev: &MouseDownEvent, window, cx| {
                    cx.stop_propagation();
                    if !is_renaming {
                        let mut st = state_down.borrow_mut();
                        st.drag_start_pos = Some(ev.position);
                        st.drag_anchor_uid = Some(uid);
                    }
                    if ev.click_count >= 2 {
                        cb_activate(uid, window, cx);
                    }
                })
                .on_mouse_down(
                    MouseButton::Right,
                    move |ev: &MouseDownEvent, window, cx| {
                        cx.stop_propagation();
                        if !state_right.borrow().selected.contains(&uid) {
                            cb_select_right(uid, false, false, window, cx);
                        }
                        cb_ctx(Some(uid), ev.position, window, cx);
                    },
                )
                // Track persistent row bounds inside TreeState for consistent gapless hit-testing
                .child(
                    canvas(
                        |_, _, _| {},
                        move |bounds, _, _, _| {
                            state_paint.borrow_mut().row_bounds.insert(uid, bounds);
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
                    div()
                        .flex_1()
                        .min_w_0()
                        .truncate()
                        .child(row.label.clone())
                        .into_any_element()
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

            let dot_left = px(4.0 + (row.depth as f32) * 14.0);
            if row_drop == Some(DropPosition::Inside) {
                item = item.child(
                    div()
                        .px_1p5()
                        .py_0p5()
                        .rounded(px(RADIUS_XS))
                        .bg(c(DROP_LINE))
                        .text_size(font_xs())
                        .text_color(c(PRIMARY_FG))
                        .child(cbs_list.drop_inside_label),
                );
            } else if row_drop == Some(DropPosition::Above) {
                item = item.child(
                    div()
                        .absolute()
                        .top(px(-1.0))
                        .left(dot_left)
                        .right(px(4.0))
                        .h(px(2.5))
                        .rounded(px(RADIUS_XS))
                        .bg(c(DROP_LINE))
                        .child(
                            div()
                                .absolute()
                                .left(px(-3.5))
                                .top(px(-2.25))
                                .w(px(7.0))
                                .h(px(7.0))
                                .rounded(px(99.0))
                                .bg(c(DROP_LINE))
                                .border_1()
                                .border_color(c(PRIMARY_FG)),
                        ),
                );
            } else if row_drop == Some(DropPosition::Below) {
                item = item.child(
                    div()
                        .absolute()
                        .bottom(px(-1.0))
                        .left(dot_left)
                        .right(px(4.0))
                        .h(px(2.5))
                        .rounded(px(RADIUS_XS))
                        .bg(c(DROP_LINE))
                        .child(
                            div()
                                .absolute()
                                .left(px(-3.5))
                                .top(px(-2.25))
                                .w(px(7.0))
                                .h(px(7.0))
                                .rounded(px(99.0))
                                .bg(c(DROP_LINE))
                                .border_1()
                                .border_color(c(PRIMARY_FG)),
                        ),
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
    let state_move_bg = state.clone();
    let state_up_bg = state.clone();
    let ordered_move_bg = ordered_ids.clone();
    let ordered_up_bg = ordered_ids;
    let depths_move_bg = row_depths.clone();
    let depths_up_bg = row_depths;
    let cbs_move = cbs.clone();
    let cbs_up = cbs.clone();
    let drop_root_label = cbs.drop_root_label;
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
        .on_mouse_move(move |ev: &MouseMoveEvent, _, cx| {
            let mut st = state_move_bg.borrow_mut();
            if (st.drag_start_pos.is_some() || st.dragging_ids.is_some())
                && ev.pressed_button != Some(MouseButton::Left)
            {
                st.drag_start_pos = None;
                st.drag_anchor_uid = None;
                st.dragging_ids = None;
                st.drop_target = None;
                notify_editor_views(EditorViewKind::Hierarchy, cx);
                notify_editor_views(EditorViewKind::ContentBrowser, cx);
                return;
            }
            if cbs_move.on_drop.is_some() {
                if let Some(start) = st.drag_start_pos {
                    let dx = f32::from(ev.position.x - start.x);
                    let dy = f32::from(ev.position.y - start.y);
                    if st.dragging_ids.is_none() && (dx * dx + dy * dy) > 25.0 {
                        if let Some(anchor) = st.drag_anchor_uid {
                            let list: Vec<u64> = if st.selected.contains(&anchor) {
                                ordered_move_bg
                                    .iter()
                                    .copied()
                                    .filter(|id| st.selected.contains(id))
                                    .collect()
                            } else {
                                vec![anchor]
                            };
                            st.dragging_ids =
                                Some(if list.is_empty() { vec![anchor] } else { list });
                        }
                    }
                }
            }
            if let Some(dragged) = st.dragging_ids.as_ref() {
                let dragging_set: HashSet<u64> = dragged.iter().copied().collect();
                let blocked =
                    collect_drag_and_descendants(&ordered_move_bg, &depths_move_bg, &dragging_set);
                let next_target =
                    resolve_drop_from_position(ev.position, &ordered_move_bg, &st.row_bounds)
                        .filter(|(uid, _)| !blocked.contains(uid));
                if st.drop_target != next_target {
                    st.drop_target = next_target;
                    notify_editor_views(EditorViewKind::Hierarchy, cx);
                    notify_editor_views(EditorViewKind::ContentBrowser, cx);
                }
            }
        })
        .on_mouse_up(MouseButton::Left, move |ev: &MouseUpEvent, window, cx| {
            let mut st = state_up_bg.borrow_mut();
            let start_pos = st.drag_start_pos.take();
            let anchor_uid = st.drag_anchor_uid.take();
            let dragged = st.dragging_ids.take();
            let cached_target = st.drop_target.take();
            let raw_hit = if dragged.is_some() {
                resolve_drop_from_position(ev.position, &ordered_up_bg, &st.row_bounds).or_else(
                    || {
                        let px = f32::from(ev.position.x);
                        let inside_tree_x = st.row_bounds.values().any(|bounds| {
                            let left = f32::from(bounds.origin.x);
                            let right = left + f32::from(bounds.size.width);
                            px >= left && px <= right
                        });
                        inside_tree_x.then_some(cached_target).flatten()
                    },
                )
            } else {
                None
            };
            drop(st);

            if let Some(src) = dragged {
                cx.stop_propagation();
                let dragging_set: HashSet<u64> = src.iter().copied().collect();
                let blocked =
                    collect_drag_and_descendants(&ordered_up_bg, &depths_up_bg, &dragging_set);
                if let Some((dst, pos)) = raw_hit {
                    if !blocked.contains(&dst) {
                        if let Some(drop_fn) = &cbs_up.on_drop {
                            drop_fn(src, dst, pos, window, cx);
                            return;
                        }
                    }
                    notify_editor_views(EditorViewKind::Hierarchy, cx);
                    notify_editor_views(EditorViewKind::ContentBrowser, cx);
                } else if let Some(cb_root) = &cbs_up.on_drop_root {
                    cb_root(src, window, cx);
                } else {
                    notify_editor_views(EditorViewKind::Hierarchy, cx);
                    notify_editor_views(EditorViewKind::ContentBrowser, cx);
                }
            } else if let (Some(p0), Some(uid)) = (start_pos, anchor_uid) {
                let dx = f32::from(ev.position.x - p0.x);
                let dy = f32::from(ev.position.y - p0.y);
                if (dx * dx + dy * dy) <= 25.0 && ev.click_count < 2 {
                    (cbs_up.on_select)(uid, ev.modifiers.control, ev.modifiers.shift, window, cx);
                }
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
                    .h(px(26.0))
                    .rounded(px(RADIUS_SM))
                    .border_2()
                    .border_color(c(DROP_LINE))
                    .bg(c_alpha(DROP_LINE, 0x2E))
                    .flex()
                    .items_center()
                    .justify_center()
                    .text_size(font_xs())
                    .font_weight(gpui::FontWeight::SEMIBOLD)
                    .text_color(c(TEXT))
                    .child(drop_root_label),
            )
        })
        .when_some(v_scrollbar, |d, sb| d.child(sb))
        .into_any_element()
}

fn resolve_drop_from_position(
    pos: Point<Pixels>,
    ordered_ids: &[u64],
    row_bounds: &HashMap<u64, Bounds<Pixels>>,
) -> Option<(u64, DropPosition)> {
    let py = f32::from(pos.y);
    let px = f32::from(pos.x);
    let mut min_top = f32::MAX;
    let mut max_bottom = f32::MIN;
    let mut min_left = f32::MAX;
    let mut max_right = f32::MIN;
    let mut closest: Option<(u64, f32, Bounds<Pixels>)> = None;

    for &uid in ordered_ids {
        let Some(b) = row_bounds.get(&uid) else {
            continue;
        };
        let h = f32::from(b.size.height);
        if h <= 0.5 {
            continue;
        }
        let top = f32::from(b.origin.y);
        let bottom = top + h;
        let left = f32::from(b.origin.x);
        let right = left + f32::from(b.size.width);
        min_top = min_top.min(top);
        max_bottom = max_bottom.max(bottom);
        min_left = min_left.min(left);
        max_right = max_right.max(right);
        if px >= left && px <= right && py >= top && py <= bottom {
            return Some((uid, compute_drop_position(py - top, h)));
        }
        let dist = if py < top { top - py } else { py - bottom };
        if closest.is_none_or(|(_, d, _)| dist < d) {
            closest = Some((uid, dist, *b));
        }
    }

    if px >= min_left && px <= max_right && py >= min_top && py <= max_bottom {
        if let Some((uid, _, b)) = closest {
            let h = f32::from(b.size.height).max(ROW_H);
            return Some((uid, compute_drop_position(py - f32::from(b.origin.y), h)));
        }
    }
    None
}

fn collect_drag_and_descendants(
    ordered_ids: &[u64],
    depths: &[usize],
    dragging: &HashSet<u64>,
) -> HashSet<u64> {
    let mut blocked = dragging.clone();
    let mut active_parent_depth: Option<usize> = None;
    for (&uid, &depth) in ordered_ids.iter().zip(depths.iter()) {
        if let Some(pdepth) = active_parent_depth {
            if depth > pdepth {
                blocked.insert(uid);
                continue;
            } else {
                active_parent_depth = None;
            }
        }
        if dragging.contains(&uid) {
            blocked.insert(uid);
            active_parent_depth = Some(depth);
        }
    }
    blocked
}

#[cfg(test)]
mod tests {
    use super::*;
    use gpui::size;

    #[test]
    fn tree_drop_position_three_zones() {
        assert_eq!(compute_drop_position(0.0, 22.0), DropPosition::Above);
        assert_eq!(compute_drop_position(5.0, 22.0), DropPosition::Above);
        assert_eq!(compute_drop_position(11.0, 22.0), DropPosition::Inside);
        assert_eq!(compute_drop_position(16.0, 22.0), DropPosition::Inside);
        assert_eq!(compute_drop_position(17.0, 22.0), DropPosition::Below);
        assert_eq!(compute_drop_position(22.0, 22.0), DropPosition::Below);
    }

    #[test]
    fn resolve_drop_and_descendant_blocking_work() {
        let mut bounds = HashMap::new();
        bounds.insert(
            1,
            Bounds::new(gpui::point(px(0.0), px(0.0)), size(px(200.0), px(22.0))),
        );
        bounds.insert(
            2,
            Bounds::new(gpui::point(px(0.0), px(22.0)), size(px(200.0), px(22.0))),
        );
        bounds.insert(
            3,
            Bounds::new(gpui::point(px(0.0), px(44.0)), size(px(200.0), px(22.0))),
        );

        assert_eq!(
            resolve_drop_from_position(gpui::point(px(50.0), px(33.0)), &[1, 2, 3], &bounds),
            Some((2, DropPosition::Inside))
        );
        assert_eq!(
            resolve_drop_from_position(gpui::point(px(50.0), px(90.0)), &[1, 2, 3], &bounds),
            None
        );
        assert_eq!(
            resolve_drop_from_position(gpui::point(px(240.0), px(33.0)), &[1, 2, 3], &bounds),
            None
        );

        let dragging: HashSet<u64> = [1].into_iter().collect();
        let blocked = collect_drag_and_descendants(&[1, 2, 3], &[0, 1, 0], &dragging);
        assert!(blocked.contains(&1));
        assert!(blocked.contains(&2));
        assert!(!blocked.contains(&3));
    }
}
