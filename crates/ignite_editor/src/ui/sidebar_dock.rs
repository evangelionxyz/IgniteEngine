//! VSCode / Visual Studio-style collapsible docking sidebars for Left, Right, and Bottom edges.
//!
//! Each edge owns:
//! - A slim tool strip showing icons (and compact labels on the Bottom edge) with a spring-animated
//!   active indicator pill.
//! - A pinned dock pane whose width/height animates smoothly via `ui::motion::SPRING_PANEL` when
//!   collapsing/expanding, with a Visual Studio Pin/Unpin toggle (`Icon::Pin` / `Icon::PinOff`).
//! - An elevated auto-hide flyout drawer when unpinned (`!pinned && flyout_open`) that slides out
//!   over the center viewport without shifting layout.

use std::rc::Rc;

use gpui::{
    AnimationExt, AnyElement, App, ElementId, InteractiveElement, MouseButton, MouseDownEvent,
    ParentElement, Pixels, Point, Styled, Window, div, prelude::*, px,
};
use serde::{Deserialize, Serialize};

use crate::ui::controls::icon_button;
use crate::ui::dock::{DockNode, PanelId};
use crate::ui::icons::{Icon, lucide_icon};
use crate::ui::motion::{SPRING_PANEL, SPRING_SNAPPY, spring_snapped, spring_to};
use crate::ui::theme::{
    BORDER, BORDER_STRONG, BTN_ACTIVE, BTN_HOVER, DROP_HIGHLIGHT, DROP_LINE, FONT_UI, HEADER_BG,
    PANEL_BG, PRIMARY_BG, RADIUS_FULL, RADIUS_MD, RADIUS_SM, TEXT, TEXT_MUTED, TEXT_SECONDARY, c,
    c_alpha, ca, font_xs, shadow_modal,
};
use crate::ui::tooltip::TooltipExt;

/// Screen edge hosting a collapsible sidebar rail.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash, Serialize, Deserialize)]
pub enum SidebarEdge {
    Left,
    Right,
    Bottom,
}

impl SidebarEdge {
    /// Minimum pixel extent for this edge when pinned and expanded.
    pub fn min_size(self) -> f32 {
        match self {
            SidebarEdge::Left | SidebarEdge::Right => 180.0,
            SidebarEdge::Bottom => 120.0,
        }
    }

    /// Maximum pixel extent for this edge when pinned and expanded.
    pub fn max_size(self) -> f32 {
        match self {
            SidebarEdge::Left | SidebarEdge::Right => 560.0,
            SidebarEdge::Bottom => 520.0,
        }
    }

    /// Default pixel extent for this edge.
    pub fn default_size(self) -> f32 {
        match self {
            SidebarEdge::Left => 250.0,
            SidebarEdge::Right => 310.0,
            SidebarEdge::Bottom => 230.0,
        }
    }
}

/// Persistent + transient state for one edge's docking sidebar.
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
#[serde(default)]
pub struct SidebarEdgeState {
    pub panels: Vec<PanelId>,
    pub active: usize,
    pub pinned: bool,
    pub collapsed: bool,
    /// Optional recursive dock tree enabling splits inside this sidebar edge.
    #[serde(default)]
    pub dock: Option<DockNode>,
    #[serde(skip)]
    pub flyout_open: bool,
    /// True only immediately after an explicit entrance/exit visibility toggle
    /// (collapse/expand/pin/unpin). Cleared on `resize_by` so live resizing never animates.
    #[serde(skip)]
    pub animate_transition: bool,
    pub size_px: f32,
}

impl Default for SidebarEdgeState {
    fn default() -> Self {
        Self {
            panels: Vec::new(),
            active: 0,
            pinned: true,
            collapsed: false,
            dock: None,
            flyout_open: false,
            animate_transition: false,
            size_px: 260.0,
        }
    }
}

impl SidebarEdgeState {
    /// Creates a pinned, expanded sidebar with the given panels and initial size.
    pub fn new(panels: Vec<PanelId>, size_px: f32) -> Self {
        let dock = if panels.is_empty() {
            None
        } else {
            Some(DockNode::Tabs {
                id: 1,
                tabs: panels.clone(),
                active: 0,
            })
        };
        Self {
            panels,
            active: 0,
            pinned: true,
            collapsed: false,
            dock,
            flyout_open: false,
            animate_transition: false,
            size_px,
        }
    }

    /// Synchronizes flat `panels` and `active` metadata from `dock`.
    pub fn sync_from_dock(&mut self) {
        if let Some(dock) = &mut self.dock {
            dock.prune();
            if dock.is_empty() {
                self.dock = None;
            }
        }
        if let Some(dock) = &self.dock {
            self.panels.clear();
            dock.collect_panels(&mut self.panels);
            let mut active_list = Vec::new();
            dock.collect_active_panels(&mut active_list);
            if let Some(first_active) = active_list.first().copied() {
                self.active = self
                    .panels
                    .iter()
                    .position(|p| *p == first_active)
                    .unwrap_or(0);
            } else {
                self.active = 0;
            }
        } else {
            self.panels.clear();
            self.active = 0;
            self.flyout_open = false;
        }
    }

    /// Ensures `dock` matches legacy flat `panels` after JSON deserialization.
    pub fn ensure_dock(&mut self, seed_id: u64) {
        if self.dock.is_none() && !self.panels.is_empty() {
            let act = self.active.min(self.panels.len().saturating_sub(1));
            self.dock = Some(DockNode::Tabs {
                id: seed_id.max(1),
                tabs: self.panels.clone(),
                active: act,
            });
        }
        self.sync_from_dock();
    }

    /// Returns a reference to this sidebar's dock tree, if non-empty.
    pub fn dock_node(&self) -> Option<&DockNode> {
        self.dock.as_ref()
    }

    /// Returns a mutable reference to this sidebar's dock tree, if non-empty.
    pub fn dock_node_mut(&mut self) -> Option<&mut DockNode> {
        self.dock.as_mut()
    }

    /// Reports whether this sidebar's dock tree owns `group_id`.
    pub fn has_group_id(&self, group_id: u64) -> bool {
        self.dock.as_ref().is_some_and(|d| d.has_group_id(group_id))
    }

    /// Reports whether this sidebar currently contains split panes.
    pub fn is_split(&self) -> bool {
        matches!(self.dock, Some(DockNode::Split { .. }))
    }

    /// Changes the active tab of `group_id` inside this sidebar.
    pub fn set_active_tab(&mut self, group_id: u64, index: usize) -> bool {
        let changed = self
            .dock
            .as_mut()
            .is_some_and(|d| d.set_active_tab(group_id, index));
        if changed {
            self.sync_from_dock();
        }
        changed
    }

    /// Adjusts an internal splitter inside this sidebar.
    pub fn adjust_split(&mut self, path: &[usize], splitter_idx: usize, delta_weight: f32) {
        if let Some(dock) = &mut self.dock {
            dock.adjust_split(path, splitter_idx, delta_weight);
        }
    }

    /// Returns all currently active leaf tab panels in this sidebar (multiple when split).
    pub fn active_visible_panels(&self) -> Vec<PanelId> {
        let mut out = Vec::new();
        if let Some(dock) = &self.dock {
            dock.collect_active_panels(&mut out);
        } else if let Some(p) = self.panels.get(self.active.min(self.panels.len().saturating_sub(1)))
        {
            out.push(*p);
        }
        out
    }

    /// Removes ephemeral panels from this sidebar's dock tree.
    pub fn strip_ephemeral(&mut self) {
        if let Some(dock) = &mut self.dock {
            dock.strip_ephemeral();
        }
        self.sync_from_dock();
    }

    /// Returns the currently selected panel, if any.
    pub fn active_panel(&self) -> Option<PanelId> {
        if self.panels.is_empty() {
            return None;
        }
        let idx = self.active.min(self.panels.len() - 1);
        self.panels.get(idx).copied()
    }

    /// Reports whether this sidebar currently owns `panel`.
    pub fn contains_panel(&self, panel: PanelId) -> bool {
        if let Some(dock) = &self.dock {
            dock.contains_panel(panel)
        } else {
            self.panels.contains(&panel)
        }
    }

    /// Reports whether the pinned body currently occupies layout space.
    pub fn is_pinned_visible(&self) -> bool {
        !self.panels.is_empty() && self.pinned && !self.collapsed
    }

    /// Reports whether the auto-hide flyout overlay should be shown.
    pub fn is_flyout_visible(&self) -> bool {
        !self.panels.is_empty() && !self.pinned && self.flyout_open
    }

    /// Collapses/expands when pinned, or toggles the auto-hide flyout when unpinned.
    pub fn toggle_collapse(&mut self) {
        if self.panels.is_empty() {
            return;
        }
        let was_visible = self.is_pinned_visible();
        if self.pinned {
            self.collapsed = !self.collapsed;
        } else {
            self.flyout_open = !self.flyout_open;
        }
        if self.is_pinned_visible() != was_visible {
            self.animate_transition = true;
        }
    }

    /// Switches between Visual Studio pinned layout mode and unpinned auto-hide flyout mode.
    pub fn toggle_pin(&mut self) {
        let was_visible = self.is_pinned_visible();
        if self.pinned {
            self.pinned = false;
            self.collapsed = true;
            self.flyout_open = false;
        } else {
            self.pinned = true;
            self.collapsed = false;
            self.flyout_open = false;
        }
        if self.is_pinned_visible() != was_visible {
            self.animate_transition = true;
        }
    }

    /// Handles clicking an icon/tab on the sidebar tool strip.
    pub fn click_strip_tab(&mut self, idx: usize) {
        if idx >= self.panels.len() {
            return;
        }
        let was_visible = self.is_pinned_visible();
        let panel = self.panels[idx];
        let is_visible_now = if self.pinned { !self.collapsed } else { self.flyout_open };
        let active_vis = self.active_visible_panels();
        let already_visible = is_visible_now && active_vis.contains(&panel);

        if self.pinned {
            if already_visible {
                self.collapsed = true;
            } else {
                self.active = idx;
                self.collapsed = false;
                if let Some(dock) = &mut self.dock {
                    dock.focus_panel(panel);
                }
            }
        } else if already_visible {
            self.flyout_open = false;
        } else {
            self.active = idx;
            self.flyout_open = true;
            if let Some(dock) = &mut self.dock {
                dock.focus_panel(panel);
            }
        }
        if self.is_pinned_visible() != was_visible {
            self.animate_transition = true;
        }
    }

    /// Ensures `panel` is in this sidebar, selects it, and reveals it.
    pub fn activate_panel(&mut self, panel: PanelId) {
        let was_visible = self.is_pinned_visible();
        if let Some(dock) = &mut self.dock {
            if !dock.focus_panel(panel) {
                dock.add_panel_fallback(panel);
            }
        } else {
            self.dock = Some(DockNode::Tabs {
                id: 1,
                tabs: vec![panel],
                active: 0,
            });
        }
        self.sync_from_dock();
        if let Some(pos) = self.panels.iter().position(|p| *p == panel) {
            self.active = pos;
        }
        if self.pinned {
            self.collapsed = false;
        } else {
            self.flyout_open = true;
        }
        if self.is_pinned_visible() != was_visible {
            self.animate_transition = true;
        }
    }

    /// Removes `panel` from this sidebar and clamps `active`.
    pub fn remove_panel(&mut self, panel: PanelId) -> bool {
        let was_visible = self.is_pinned_visible();
        let removed = if let Some(dock) = &mut self.dock {
            dock.remove_panel(panel)
        } else if let Some(pos) = self.panels.iter().position(|p| *p == panel) {
            self.panels.remove(pos);
            true
        } else {
            false
        };
        if removed {
            self.sync_from_dock();
            if self.is_pinned_visible() != was_visible {
                self.animate_transition = true;
            }
        }
        removed
    }

    /// Resizes this sidebar by `delta_px`, clamped to its edge bounds.
    pub fn resize_by(&mut self, edge: SidebarEdge, delta_px: f32) {
        self.animate_transition = false;
        self.size_px = (self.size_px + delta_px).clamp(edge.min_size(), edge.max_size());
    }
}

/// Complete Left, Right, and Bottom sidebar dock configuration for one stage/workspace.
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
#[serde(default)]
pub struct SidebarDockConfig {
    pub left: SidebarEdgeState,
    pub right: SidebarEdgeState,
    pub bottom: SidebarEdgeState,
}

impl Default for SidebarDockConfig {
    fn default() -> Self {
        Self {
            left: SidebarEdgeState::new(
                vec![PanelId::Hierarchy, PanelId::ProjectHub],
                SidebarEdge::Left.default_size(),
            ),
            right: SidebarEdgeState::new(
                vec![PanelId::Inspector(0)],
                SidebarEdge::Right.default_size(),
            ),
            bottom: SidebarEdgeState::new(
                vec![PanelId::ContentBrowser(0), PanelId::Console],
                SidebarEdge::Bottom.default_size(),
            ),
        }
    }
}

impl SidebarDockConfig {
    /// Returns a reference to the sidebar state for `edge`.
    pub fn edge(&self, edge: SidebarEdge) -> &SidebarEdgeState {
        match edge {
            SidebarEdge::Left => &self.left,
            SidebarEdge::Right => &self.right,
            SidebarEdge::Bottom => &self.bottom,
        }
    }

    /// Returns a mutable reference to the sidebar state for `edge`.
    pub fn edge_mut(&mut self, edge: SidebarEdge) -> &mut SidebarEdgeState {
        match edge {
            SidebarEdge::Left => &mut self.left,
            SidebarEdge::Right => &mut self.right,
            SidebarEdge::Bottom => &mut self.bottom,
        }
    }

    /// Returns `true` when any edge owns `panel`.
    pub fn contains_panel(&self, panel: PanelId) -> bool {
        self.edge_of_panel(panel).is_some()
    }

    /// Returns the sidebar edge currently owning `panel`, if any.
    pub fn edge_of_panel(&self, panel: PanelId) -> Option<SidebarEdge> {
        if self.left.contains_panel(panel) {
            Some(SidebarEdge::Left)
        } else if self.right.contains_panel(panel) {
            Some(SidebarEdge::Right)
        } else if self.bottom.contains_panel(panel) {
            Some(SidebarEdge::Bottom)
        } else {
            None
        }
    }

    /// Appends all panels across Left, Right, and Bottom sidebars.
    pub fn collect_panels(&self, out: &mut Vec<PanelId>) {
        out.extend(self.left.panels.iter().copied());
        out.extend(self.right.panels.iter().copied());
        out.extend(self.bottom.panels.iter().copied());
    }

    /// Closes any open auto-hide flyout drawers. Returns `true` if any closed.
    pub fn close_all_flyouts(&mut self) -> bool {
        let mut changed = false;
        for st in [&mut self.left, &mut self.right, &mut self.bottom] {
            if st.flyout_open {
                st.flyout_open = false;
                changed = true;
            }
        }
        changed
    }

    /// Returns the edge currently showing an auto-hide flyout, if any.
    pub fn active_flyout_edge(&self) -> Option<SidebarEdge> {
        if self.left.is_flyout_visible() {
            Some(SidebarEdge::Left)
        } else if self.right.is_flyout_visible() {
            Some(SidebarEdge::Right)
        } else if self.bottom.is_flyout_visible() {
            Some(SidebarEdge::Bottom)
        } else {
            None
        }
    }

    /// Removes `panel` from whichever sidebar owns it.
    pub fn remove_panel(&mut self, panel: PanelId) -> bool {
        self.left.remove_panel(panel)
            || self.right.remove_panel(panel)
            || self.bottom.remove_panel(panel)
    }

    /// Reports whether `panel` is currently visible (either pinned & expanded or in open flyout).
    pub fn is_panel_visible(&self, panel: PanelId) -> bool {
        for st in [&self.left, &self.right, &self.bottom] {
            if (st.is_pinned_visible() || st.is_flyout_visible())
                && st.active_visible_panels().contains(&panel)
            {
                return true;
            }
        }
        false
    }

    /// Collects all live tab-group identifiers across Left, Right, and Bottom sidebars.
    pub fn collect_group_ids(&self, out: &mut Vec<u64>) {
        for st in [&self.left, &self.right, &self.bottom] {
            if let Some(dock) = &st.dock {
                dock.collect_group_ids(out);
            }
        }
    }

    /// Returns the sidebar edge whose dock tree owns `group_id`.
    pub fn edge_of_group(&self, group_id: u64) -> Option<SidebarEdge> {
        if self.left.has_group_id(group_id) {
            Some(SidebarEdge::Left)
        } else if self.right.has_group_id(group_id) {
            Some(SidebarEdge::Right)
        } else if self.bottom.has_group_id(group_id) {
            Some(SidebarEdge::Bottom)
        } else {
            None
        }
    }

    /// Ensures every non-empty sidebar has an initialized `DockNode`.
    pub fn ensure_docks(&mut self) {
        self.left.ensure_dock(101);
        self.right.ensure_dock(201);
        self.bottom.ensure_dock(301);
    }

    /// Reports whether all three sidebars have zero panels (used to detect legacy v1 layouts).
    pub fn is_all_empty(&self) -> bool {
        self.left.panels.is_empty() && self.right.panels.is_empty() && self.bottom.panels.is_empty()
    }
}

/// Callback bundle used when rendering a sidebar edge's strip, pane, or flyout.
pub struct SidebarCallbacks {
    pub on_click_strip_tab: Rc<dyn Fn(SidebarEdge, usize, &mut Window, &mut App)>,
    pub on_toggle_pin: Rc<dyn Fn(SidebarEdge, &mut Window, &mut App)>,
    pub on_toggle_collapse: Rc<dyn Fn(SidebarEdge, &mut Window, &mut App)>,
    pub on_close_flyout: Rc<dyn Fn(&mut Window, &mut App)>,
    pub on_start_resize: Rc<dyn Fn(SidebarEdge, f32, &mut Window, &mut App)>,
    pub on_float_panel: Option<Rc<dyn Fn(PanelId, &mut Window, &mut App)>>,
    pub on_start_drag_panel: Option<Rc<dyn Fn(PanelId, Point<Pixels>, &mut Window, &mut App)>>,
    pub on_tab_context_menu:
        Option<Rc<dyn Fn(PanelId, SidebarEdge, Point<Pixels>, &mut Window, &mut App)>>,
}

/// Renders the compact activity/tool strip along `edge`.
pub fn render_sidebar_strip(
    edge: SidebarEdge,
    state: &SidebarEdgeState,
    drop_hovered: bool,
    callbacks: &SidebarCallbacks,
) -> AnyElement {
    let is_horizontal = edge == SidebarEdge::Bottom;
    let active_panels = state.active_visible_panels();
    let show_active = state.is_pinned_visible() || state.is_flyout_visible();
    let edge_tag = match edge {
        SidebarEdge::Left => "left",
        SidebarEdge::Right => "right",
        SidebarEdge::Bottom => "bottom",
    };

    let collapse_icon = match edge {
        SidebarEdge::Left => {
            if state.is_pinned_visible() || state.is_flyout_visible() {
                Icon::ChevronLeft
            } else {
                Icon::ChevronRight
            }
        }
        SidebarEdge::Right => {
            if state.is_pinned_visible() || state.is_flyout_visible() {
                Icon::ChevronRight
            } else {
                Icon::ChevronLeft
            }
        }
        SidebarEdge::Bottom => {
            if state.is_pinned_visible() || state.is_flyout_visible() {
                Icon::ChevronDown
            } else {
                Icon::ChevronUp
            }
        }
    };

    let on_toggle_col = callbacks.on_toggle_collapse.clone();
    let tab_buttons: Vec<AnyElement> = state
        .panels
        .iter()
        .enumerate()
        .map(|(idx, &panel)| {
            let is_act = show_active && active_panels.contains(&panel);
            let on_click_cb = callbacks.on_click_strip_tab.clone();
            let on_drag_cb = callbacks.on_start_drag_panel.clone();
            let on_ctx_cb = callbacks.on_tab_context_menu.clone();
            let title = panel.title();
            let ico = panel.icon();

            let btn = div()
                .id(ElementId::Name(format!("sb-strip-{edge_tag}-{idx}").into()))
                .relative()
                .flex()
                .items_center()
                .justify_center()
                .gap_1()
                .rounded(px(RADIUS_SM))
                .cursor_pointer()
                .bg(if is_act {
                    c(BTN_ACTIVE)
                } else {
                    c_alpha(PANEL_BG, 0x00)
                })
                .hover(|s| s.bg(c(BTN_HOVER)))
                .when(is_horizontal, |d| d.h(px(20.0)).px_2())
                .when(!is_horizontal, |d| d.w(px(24.0)).h(px(28.0)))
                .on_mouse_down(MouseButton::Left, move |ev: &MouseDownEvent, win, cx| {
                    if let Some(cb) = &on_drag_cb {
                        cb(panel, ev.position, win, cx);
                    }
                    cx.stop_propagation();
                })
                .on_mouse_down(MouseButton::Right, move |ev: &MouseDownEvent, win, cx| {
                    if let Some(cb) = &on_ctx_cb {
                        cb(panel, edge, ev.position, win, cx);
                    }
                    cx.stop_propagation();
                })
                .on_click(move |_, win, cx| {
                    on_click_cb(edge, idx, win, cx);
                })
                .child(lucide_icon(
                    ico,
                    if is_horizontal { 11.5 } else { 13.5 },
                    if is_act { TEXT } else { TEXT_MUTED },
                ))
                .when(is_horizontal, |d| {
                    d.child(
                        div()
                            .font_family(FONT_UI)
                            .text_size(font_xs())
                            .text_color(c(if is_act { TEXT } else { TEXT_SECONDARY }))
                            .child(title.clone()),
                    )
                })
                .child(
                    div()
                        .absolute()
                        .rounded(px(RADIUS_FULL))
                        .bg(c(PRIMARY_BG))
                        .when(edge == SidebarEdge::Left, |b| {
                            b.left(px(-2.0)).top(px(5.0)).bottom(px(5.0)).w(px(2.5))
                        })
                        .when(edge == SidebarEdge::Right, |b| {
                            b.right(px(-2.0)).top(px(5.0)).bottom(px(5.0)).w(px(2.5))
                        })
                        .when(edge == SidebarEdge::Bottom, |b| {
                            b.left(px(5.0)).right(px(5.0)).bottom(px(-2.0)).h(px(2.5))
                        })
                        .with_spring(
                            ElementId::Name(format!("sb-pill-{edge_tag}-{idx}").into()),
                            spring_to(SPRING_SNAPPY, if is_act { 1.0_f32 } else { 0.0_f32 }),
                            |el, op| el.opacity(op.clamp(0.0, 1.0)),
                        ),
                )
                .with_tooltip(format!("sb-tip-{edge_tag}-{idx}"), title);

            btn.into_any_element()
        })
        .collect();

    div()
        .id(ElementId::Name(format!("sb-strip-rail-{edge_tag}").into()))
        .bg(if drop_hovered {
            ca(DROP_HIGHLIGHT)
        } else {
            c(HEADER_BG)
        })
        .flex()
        .items_center()
        .flex_shrink_0()
        .when(edge == SidebarEdge::Left, |d| {
            d.w(px(28.0))
                .h_full()
                .flex_col()
                .py_1()
                .gap_1()
                .border_r_1()
                .border_color(c(if drop_hovered { DROP_LINE } else { BORDER }))
        })
        .when(edge == SidebarEdge::Right, |d| {
            d.w(px(28.0))
                .h_full()
                .flex_col()
                .py_1()
                .gap_1()
                .border_l_1()
                .border_color(c(if drop_hovered { DROP_LINE } else { BORDER }))
        })
        .when(edge == SidebarEdge::Bottom, |d| {
            d.h(px(26.0))
                .w_full()
                .flex_row()
                .px_1p5()
                .gap_1()
                .border_t_1()
                .border_color(c(if drop_hovered { DROP_LINE } else { BORDER }))
        })
        .children(tab_buttons)
        .child(
            div()
                .when(!is_horizontal, |d| d.mt_auto())
                .when(is_horizontal, |d| d.ml_auto())
                .child(
                    icon_button(
                        ElementId::Name(format!("sb-col-strip-{edge_tag}").into()),
                        collapse_icon,
                        false,
                        20.0,
                    )
                    .on_click(move |_, win, cx| on_toggle_col(edge, win, cx))
                    .with_tooltip(
                        format!("sb-col-tip-{edge_tag}"),
                        "Collapse / Expand Sidebar",
                    ),
                ),
        )
        .into_any_element()
}

fn render_sidebar_drop_overlay(edge: SidebarEdge) -> AnyElement {
    let label = match edge {
        SidebarEdge::Left => "Dock to Left Sidebar",
        SidebarEdge::Right => "Dock to Right Sidebar",
        SidebarEdge::Bottom => "Dock to Bottom Sidebar",
    };
    div()
        .absolute()
        .inset_0()
        .bg(ca(DROP_HIGHLIGHT))
        .border_2()
        .border_color(c(DROP_LINE))
        .rounded(px(RADIUS_SM))
        .flex()
        .items_center()
        .justify_center()
        .child(
            div()
                .px_2p5()
                .py_1()
                .rounded(px(RADIUS_SM))
                .bg(c_alpha(PANEL_BG, 0xEE))
                .border_1()
                .border_color(c(DROP_LINE))
                .font_family(FONT_UI)
                .text_size(font_xs())
                .text_color(c(TEXT))
                .child(label),
        )
        .into_any_element()
}

/// Renders a temporary edge drop target when a sidebar has zero panels and a panel drag is active.
pub fn render_empty_sidebar_drop_zone(edge: SidebarEdge, hovered: bool) -> AnyElement {
    let edge_tag = match edge {
        SidebarEdge::Left => "left",
        SidebarEdge::Right => "right",
        SidebarEdge::Bottom => "bottom",
    };
    let icon = match edge {
        SidebarEdge::Left => Icon::PanelLeft,
        SidebarEdge::Right => Icon::PanelRight,
        SidebarEdge::Bottom => Icon::ChevronUp,
    };
    let hint = match edge {
        SidebarEdge::Left => "Dock Left",
        SidebarEdge::Right => "Dock Right",
        SidebarEdge::Bottom => "Dock Bottom",
    };
    div()
        .id(ElementId::Name(format!("sb-empty-drop-{edge_tag}").into()))
        .flex_shrink_0()
        .flex()
        .items_center()
        .justify_center()
        .gap_1()
        .bg(if hovered {
            ca(DROP_HIGHLIGHT)
        } else {
            c_alpha(HEADER_BG, 0xCC)
        })
        .border_1()
        .border_dashed()
        .border_color(c(if hovered { DROP_LINE } else { BORDER_STRONG }))
        .rounded(px(RADIUS_SM))
        .when(edge == SidebarEdge::Left || edge == SidebarEdge::Right, |d| {
            d.w(px(36.0)).h_full().flex_col().py_2()
        })
        .when(edge == SidebarEdge::Bottom, |d| {
            d.h(px(36.0)).w_full().flex_row().px_3()
        })
        .child(lucide_icon(icon, 14.0, if hovered { DROP_LINE } else { TEXT_MUTED }))
        .when(edge == SidebarEdge::Bottom, |d| {
            d.child(
                div()
                    .font_family(FONT_UI)
                    .text_size(font_xs())
                    .text_color(c(if hovered { TEXT } else { TEXT_MUTED }))
                    .child(hint),
            )
        })
        .into_any_element()
}

/// Renders the pinned flex-layout sidebar pane (animates smoothly only on entrance/exit toggles).
pub fn render_pinned_sidebar(
    edge: SidebarEdge,
    state: &SidebarEdgeState,
    body: AnyElement,
    is_resizing: bool,
    drop_hovered: bool,
    callbacks: &SidebarCallbacks,
) -> AnyElement {
    let clamped_size = state.size_px.clamp(edge.min_size(), edge.max_size());
    let is_visible = state.is_pinned_visible();
    let target_size = if is_visible { clamped_size } else { 0.0 };
    let edge_tag = match edge {
        SidebarEdge::Left => "left",
        SidebarEdge::Right => "right",
        SidebarEdge::Bottom => "bottom",
    };
    let on_resize = callbacks.on_start_resize.clone();

    let handle = div()
        .id(ElementId::Name(format!("sb-splitter-{edge_tag}").into()))
        .flex_shrink_0()
        .bg(c(BORDER))
        .hover(|s| s.bg(c(BORDER_STRONG)))
        .when(edge == SidebarEdge::Left || edge == SidebarEdge::Right, |h| {
            h.w(px(4.0)).h_full().cursor_col_resize()
        })
        .when(edge == SidebarEdge::Bottom, |h| {
            h.h(px(4.0)).w_full().cursor_row_resize()
        })
        .on_mouse_down(MouseButton::Left, move |ev: &MouseDownEvent, win, cx| {
            let pos = if edge == SidebarEdge::Bottom {
                f32::from(ev.position.y)
            } else {
                f32::from(ev.position.x)
            };
            on_resize(edge, pos, win, cx);
            cx.stop_propagation();
        });

    let inner = div()
        .relative()
        .min_w_0()
        .min_h_0()
        .flex_shrink_0()
        .flex()
        .flex_col()
        .bg(c(PANEL_BG))
        .overflow_hidden()
        .when(edge == SidebarEdge::Left || edge == SidebarEdge::Right, |d| {
            d.w(px(clamped_size)).h_full()
        })
        .when(edge == SidebarEdge::Bottom, |d| {
            d.h(px(clamped_size)).w_full()
        })
        .when(is_visible, |d| {
            d.child(div().flex_1().min_w_0().min_h_0().child(body))
        })
        .when(drop_hovered && is_visible, |d| {
            d.child(render_sidebar_drop_overlay(edge))
        });

    let spring = if state.animate_transition && !is_resizing {
        spring_to(SPRING_PANEL, px(target_size))
    } else {
        spring_snapped(SPRING_PANEL, px(target_size))
    };

    let pane: AnyElement = match edge {
        SidebarEdge::Left => div()
            .overflow_hidden()
            .flex_shrink_0()
            .flex()
            .h_full()
            .flex_row()
            .child(div().flex_1().min_w_0().h_full().overflow_hidden().child(inner))
            .when(is_visible, |x| x.child(handle))
            .with_spring("sb-spring-left", spring, |el, w| el.w(w))
            .into_any_element(),
        SidebarEdge::Right => div()
            .overflow_hidden()
            .flex_shrink_0()
            .flex()
            .h_full()
            .flex_row()
            .when(is_visible, |x| x.child(handle))
            .child(div().flex_1().min_w_0().h_full().overflow_hidden().child(inner))
            .with_spring("sb-spring-right", spring, |el, w| el.w(w))
            .into_any_element(),
        SidebarEdge::Bottom => div()
            .overflow_hidden()
            .flex_shrink_0()
            .flex()
            .w_full()
            .flex_col()
            .when(is_visible, |x| x.child(handle))
            .child(div().flex_1().min_h_0().w_full().overflow_hidden().child(inner))
            .with_spring("sb-spring-bottom", spring, |el, h| el.h(h))
            .into_any_element(),
    };

    pane
}

/// Renders an elevated auto-hide overlay drawer for an unpinned sidebar edge.
pub fn render_sidebar_flyout(
    edge: SidebarEdge,
    state: &SidebarEdgeState,
    body: AnyElement,
    callbacks: &SidebarCallbacks,
) -> AnyElement {
    let size = state.size_px.clamp(edge.min_size(), edge.max_size());
    let on_dismiss = callbacks.on_close_flyout.clone();
    let edge_tag = match edge {
        SidebarEdge::Left => "left",
        SidebarEdge::Right => "right",
        SidebarEdge::Bottom => "bottom",
    };

    let base_drawer = div()
        .id(ElementId::Name(format!("sb-flyout-{edge_tag}").into()))
        .occlude()
        .absolute()
        .bg(c(PANEL_BG))
        .border_1()
        .border_color(c(BORDER_STRONG))
        .rounded(px(RADIUS_MD))
        .shadow(shadow_modal())
        .overflow_hidden()
        .flex()
        .flex_col()
        .on_mouse_down(MouseButton::Left, |_, _, cx| cx.stop_propagation())
        .child(div().flex_1().min_w_0().min_h_0().child(body));

    let drawer: AnyElement = match edge {
        SidebarEdge::Left => base_drawer
            .top_1()
            .bottom_1()
            .left_1()
            .w(px(size))
            .with_animation(
                "sb-flyout-enter-left",
                crate::ui::motion::popup_entrance_animation(),
                |el, p| el.opacity(p.clamp(0.0, 1.0)).left(px(4.0 - 18.0 * (1.0 - p))),
            )
            .into_any_element(),
        SidebarEdge::Right => base_drawer
            .top_1()
            .bottom_1()
            .right_1()
            .w(px(size))
            .with_animation(
                "sb-flyout-enter-right",
                crate::ui::motion::popup_entrance_animation(),
                |el, p| el.opacity(p.clamp(0.0, 1.0)).right(px(4.0 - 18.0 * (1.0 - p))),
            )
            .into_any_element(),
        SidebarEdge::Bottom => base_drawer
            .left_1()
            .right_1()
            .bottom_1()
            .h(px(size))
            .with_animation(
                "sb-flyout-enter-bottom",
                crate::ui::motion::popup_entrance_animation(),
                |el, p| el.opacity(p.clamp(0.0, 1.0)).bottom(px(4.0 - 18.0 * (1.0 - p))),
            )
            .into_any_element(),
    };

    div()
        .id("sb-flyout-backdrop")
        .absolute()
        .inset_0()
        .on_mouse_down(MouseButton::Left, move |_, win, cx| {
            on_dismiss(win, cx);
            cx.stop_propagation();
        })
        .child(drawer)
        .into_any_element()
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn sidebar_animate_transition_only_on_visibility_toggle_not_resize() {
        let mut st = SidebarEdgeState::new(vec![PanelId::Hierarchy], 240.0);
        assert!(!st.animate_transition);

        st.toggle_collapse();
        assert!(st.animate_transition);
        assert!(!st.is_pinned_visible());

        st.resize_by(SidebarEdge::Left, 40.0);
        assert!(!st.animate_transition);

        st.toggle_collapse();
        assert!(st.animate_transition);
        assert!(st.is_pinned_visible());

        st.resize_by(SidebarEdge::Left, -20.0);
        assert!(!st.animate_transition);

        st.toggle_pin();
        assert!(st.animate_transition);
        assert!(!st.pinned);

        let cfg = SidebarDockConfig::default();
        assert_eq!(cfg.edge_of_panel(PanelId::Hierarchy), Some(SidebarEdge::Left));
        assert_eq!(
            cfg.edge_of_panel(PanelId::Inspector(0)),
            Some(SidebarEdge::Right)
        );
        assert_eq!(
            cfg.edge_of_panel(PanelId::ContentBrowser(0)),
            Some(SidebarEdge::Bottom)
        );
        assert_eq!(cfg.edge_of_panel(PanelId::Viewport), None);
    }

    #[test]
    fn sidebar_pin_unpin_collapse_and_flyout_transitions() {
        let mut st = SidebarEdgeState::new(vec![PanelId::Hierarchy, PanelId::AssetRegistry], 240.0);
        assert!(st.is_pinned_visible());
        assert!(!st.is_flyout_visible());

        // Clicking active pinned tab collapses it.
        st.click_strip_tab(0);
        assert!(!st.is_pinned_visible());
        assert!(st.collapsed);

        // Clicking another tab expands and switches to it.
        st.click_strip_tab(1);
        assert!(st.is_pinned_visible());
        assert_eq!(st.active_panel(), Some(PanelId::AssetRegistry));

        // Unpinning switches to auto-hide flyout mode.
        st.toggle_pin();
        assert!(!st.pinned);
        assert!(!st.is_pinned_visible());
        assert!(!st.is_flyout_visible());

        // Clicking strip tab opens the flyout drawer.
        st.click_strip_tab(0);
        assert!(st.is_flyout_visible());
        assert_eq!(st.active_panel(), Some(PanelId::Hierarchy));

        // Clicking the same active tab closes the flyout.
        st.click_strip_tab(0);
        assert!(!st.is_flyout_visible());

        // Re-pinning restores pinned expanded state.
        st.toggle_pin();
        assert!(st.pinned);
        assert!(st.is_pinned_visible());
    }

    #[test]
    fn sidebar_resize_clamps_to_edge_bounds() {
        let mut cfg = SidebarDockConfig::default();
        cfg.left.resize_by(SidebarEdge::Left, -1000.0);
        assert_eq!(cfg.left.size_px, SidebarEdge::Left.min_size());
        cfg.left.resize_by(SidebarEdge::Left, 1000.0);
        assert_eq!(cfg.left.size_px, SidebarEdge::Left.max_size());

        cfg.bottom.resize_by(SidebarEdge::Bottom, -1000.0);
        assert_eq!(cfg.bottom.size_px, SidebarEdge::Bottom.min_size());
        cfg.bottom.resize_by(SidebarEdge::Bottom, 1000.0);
        assert_eq!(cfg.bottom.size_px, SidebarEdge::Bottom.max_size());
    }
}
