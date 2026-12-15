#![allow(dead_code)]

//! Dock tree model and operations for arranging panels and tab groups.

use serde::{Deserialize, Serialize};

use crate::ui::icons::Icon;

#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash, Serialize, Deserialize)]
/// Stable identifier for a built-in or asset-specific editor panel.
pub enum PanelId {
    Viewport,
    Hierarchy,
    Inspector(u8),
    ContentBrowser(u8),
    Console,
    SceneRenderer,
    GameViewport,
    Network,
    AssetRegistry,
    AnimTimeline,
    AssetEditor(u64),
}

impl PanelId {
    /// Returns the title shown in the panel tab.
    pub fn title(&self) -> String {
        match self {
            PanelId::Viewport => "Viewport".to_string(),
            PanelId::Hierarchy => "Hierarchy".to_string(),
            PanelId::Inspector(0) => "Inspector".to_string(),
            PanelId::Inspector(n) => format!("Inspector {}", n + 1),
            PanelId::ContentBrowser(0) => "Content Browser".to_string(),
            PanelId::ContentBrowser(n) => format!("Content Browser {}", n + 1),
            PanelId::Console => "Console".to_string(),
            PanelId::SceneRenderer => "Scene Renderer".to_string(),
            PanelId::GameViewport => "Game".to_string(),
            PanelId::Network => "Network".to_string(),
            PanelId::AssetRegistry => "Asset Registry".to_string(),
            PanelId::AnimTimeline => "Animation Timeline".to_string(),
            PanelId::AssetEditor(h) => format!("Asset {h:x}"),
        }
    }

    /// Returns the icon associated with this panel.
    pub fn icon(&self) -> Icon {
        match self {
            PanelId::Viewport => Icon::Box,
            PanelId::Hierarchy => Icon::Layers,
            PanelId::Inspector(_) => Icon::SlidersHorizontal,
            PanelId::ContentBrowser(_) => Icon::FolderOpen,
            PanelId::Console => Icon::Terminal,
            PanelId::SceneRenderer => Icon::Sparkles,
            PanelId::GameViewport => Icon::Play,
            PanelId::Network => Icon::Radio,
            PanelId::AssetRegistry => Icon::Package,
            PanelId::AnimTimeline => Icon::Film,
            PanelId::AssetEditor(_) => Icon::SquarePen,
        }
    }

    /// Reports whether this panel is transient and should not persist in layouts.
    pub fn is_ephemeral(&self) -> bool {
        matches!(self, PanelId::AssetEditor(_))
    }

    /// Reports whether the user may close this panel.
    pub fn can_close(&self) -> bool {
        !matches!(self, PanelId::Viewport)
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq, Serialize, Deserialize)]
/// Orientation used to divide a dock node into child regions.
pub enum SplitAxis {
    Horizontal,
    Vertical,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
/// Edge or center region targeted by a panel drop.
pub enum DockDropZone {
    Left,
    Right,
    Top,
    Bottom,
    Center,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
/// Destination group or root edge for a dock-and-drop operation.
pub enum DockDropTarget {
    Group(u64, DockDropZone),
    Root(DockDropZone),
}

#[derive(Clone, Debug, PartialEq)]
/// Saved location metadata used to restore a panel after it is floated.
pub struct DockOrigin {
    pub group_id: u64,
    pub tab_index: usize,
    pub sibling_in_group: Vec<PanelId>,
    pub split_anchor: Option<(Vec<PanelId>, SplitAxis, bool, f32)>,
}

#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
/// A dock-tree child and its proportional share of the parent region.
pub struct DockChild {
    pub weight: f32,
    pub node: DockNode,
}

#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
/// Recursive representation of split regions and tab groups in a workspace.
pub enum DockNode {
    Split {
        axis: SplitAxis,
        children: Vec<DockChild>,
    },
    Tabs {
        id: u64,
        tabs: Vec<PanelId>,
        active: usize,
    },
}

#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
/// Named dock tree representing one editor workspace.
pub struct WorkspaceLayout {
    pub name: String,
    pub root: DockNode,
}

#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
/// Persistable editor window geometry and collection of named workspaces.
pub struct EditorLayoutConfig {
    pub version: u32,
    pub window_x: Option<f32>,
    pub window_y: Option<f32>,
    pub window_width: f32,
    pub window_height: f32,
    pub maximized: bool,
    pub active_workspace: usize,
    pub workspaces: Vec<WorkspaceLayout>,
}

impl Default for EditorLayoutConfig {
    fn default() -> Self {
        Self {
            version: 1,
            window_x: None,
            window_y: None,
            window_width: 1600.0,
            window_height: 960.0,
            maximized: true,
            active_workspace: 0,
            workspaces: vec![WorkspaceLayout::default_workspace("Workspace 1")],
        }
    }
}

impl WorkspaceLayout {
    /// Creates the standard layout with hierarchy, viewport, Inspector, and browser panels.
    pub fn default_workspace(name: impl Into<String>) -> Self {
        Self {
            name: name.into(),
            root: DockNode::Split {
                axis: SplitAxis::Horizontal,
                children: vec![
                    DockChild {
                        weight: 0.18,
                        node: DockNode::Tabs {
                            id: 1,
                            tabs: vec![PanelId::Hierarchy],
                            active: 0,
                        },
                    },
                    DockChild {
                        weight: 0.58,
                        node: DockNode::Split {
                            axis: SplitAxis::Vertical,
                            children: vec![
                                DockChild {
                                    weight: 0.72,
                                    node: DockNode::Tabs {
                                        id: 2,
                                        tabs: vec![PanelId::Viewport],
                                        active: 0,
                                    },
                                },
                                DockChild {
                                    weight: 0.28,
                                    node: DockNode::Tabs {
                                        id: 3,
                                        tabs: vec![PanelId::ContentBrowser(0), PanelId::Console],
                                        active: 0,
                                    },
                                },
                            ],
                        },
                    },
                    DockChild {
                        weight: 0.24,
                        node: DockNode::Tabs {
                            id: 4,
                            tabs: vec![PanelId::Inspector(0)],
                            active: 0,
                        },
                    },
                ],
            },
        }
    }

    /// Creates a layout that gives the scene viewport more space.
    pub fn wide_viewport_workspace(name: impl Into<String>) -> Self {
        Self {
            name: name.into(),
            root: DockNode::Split {
                axis: SplitAxis::Horizontal,
                children: vec![
                    DockChild {
                        weight: 0.76,
                        node: DockNode::Split {
                            axis: SplitAxis::Vertical,
                            children: vec![
                                DockChild {
                                    weight: 0.78,
                                    node: DockNode::Tabs {
                                        id: 10,
                                        tabs: vec![PanelId::Viewport],
                                        active: 0,
                                    },
                                },
                                DockChild {
                                    weight: 0.22,
                                    node: DockNode::Tabs {
                                        id: 11,
                                        tabs: vec![PanelId::ContentBrowser(0), PanelId::Console],
                                        active: 0,
                                    },
                                },
                            ],
                        },
                    },
                    DockChild {
                        weight: 0.24,
                        node: DockNode::Split {
                            axis: SplitAxis::Vertical,
                            children: vec![
                                DockChild {
                                    weight: 0.42,
                                    node: DockNode::Tabs {
                                        id: 12,
                                        tabs: vec![PanelId::Hierarchy],
                                        active: 0,
                                    },
                                },
                                DockChild {
                                    weight: 0.58,
                                    node: DockNode::Tabs {
                                        id: 13,
                                        tabs: vec![PanelId::Inspector(0)],
                                        active: 0,
                                    },
                                },
                            ],
                        },
                    },
                ],
            },
        }
    }
}

impl DockNode {
    /// Returns the largest tab-group identifier present in the dock tree.
    pub fn max_group_id(&self) -> u64 {
        match self {
            DockNode::Tabs { id, .. } => *id,
            DockNode::Split { children, .. } => children
                .iter()
                .map(|c| c.node.max_group_id())
                .max()
                .unwrap_or(0),
        }
    }

    /// Tests whether a panel appears anywhere in this workspace.
    pub fn contains_panel(&self, panel: PanelId) -> bool {
        match self {
            DockNode::Tabs { tabs, .. } => tabs.contains(&panel),
            DockNode::Split { children, .. } => {
                children.iter().any(|c| c.node.contains_panel(panel))
            }
        }
    }

    /// Appends all panels in tree traversal order.
    pub fn collect_panels(&self, out: &mut Vec<PanelId>) {
        match self {
            DockNode::Tabs { tabs, .. } => out.extend(tabs.iter().copied()),
            DockNode::Split { children, .. } => {
                for ch in children {
                    ch.node.collect_panels(out);
                }
            }
        }
    }

    /// Counts panel tabs, including repeated panel kinds with distinct identifiers.
    pub fn panel_count(&self) -> usize {
        match self {
            DockNode::Tabs { tabs, .. } => tabs.len(),
            DockNode::Split { children, .. } => children.iter().map(|c| c.node.panel_count()).sum(),
        }
    }

    /// Appends every tab-group identifier in tree traversal order.
    pub fn collect_group_ids(&self, out: &mut Vec<u64>) {
        match self {
            DockNode::Tabs { id, .. } => out.push(*id),
            DockNode::Split { children, .. } => {
                for ch in children {
                    ch.node.collect_group_ids(out);
                }
            }
        }
    }

    /// Reassigns duplicate tab-group identifiers so each group is uniquely addressable.
    pub fn ensure_unique_group_ids(&mut self) {
        fn reassign(
            node: &mut DockNode,
            seen: &mut std::collections::HashSet<u64>,
            next_id: &mut u64,
        ) {
            match node {
                DockNode::Tabs { id, .. } => {
                    if *id == 0 || !seen.insert(*id) {
                        while seen.contains(next_id) || *next_id == 0 {
                            *next_id += 1;
                        }
                        *id = *next_id;
                        seen.insert(*id);
                        *next_id += 1;
                    }
                }
                DockNode::Split { children, .. } => {
                    for ch in children {
                        reassign(&mut ch.node, seen, next_id);
                    }
                }
            }
        }
        let mut seen = std::collections::HashSet::new();
        let mut next_id = self.max_group_id().saturating_add(1).max(1);
        reassign(self, &mut seen, &mut next_id);
    }

    /// Selects the group containing `panel` and makes that panel its active tab.
    pub fn focus_panel(&mut self, panel: PanelId) -> bool {
        match self {
            DockNode::Tabs { tabs, active, .. } => {
                if let Some(pos) = tabs.iter().position(|t| *t == panel) {
                    *active = pos;
                    true
                } else {
                    false
                }
            }
            DockNode::Split { children, .. } => {
                children.iter_mut().any(|c| c.node.focus_panel(panel))
            }
        }
    }

    /// Changes the active tab index of the group with the supplied identifier.
    pub fn set_active_tab(&mut self, group_id: u64, index: usize) -> bool {
        match self {
            DockNode::Tabs { id, tabs, active } => {
                if *id == group_id && index < tabs.len() {
                    *active = index;
                    true
                } else {
                    false
                }
            }
            DockNode::Split { children, .. } => children
                .iter_mut()
                .any(|c| c.node.set_active_tab(group_id, index)),
        }
    }

    /// Removes a panel from the tree and repairs affected active-tab indices.
    pub fn remove_panel(&mut self, panel: PanelId) -> bool {
        let removed = self.remove_panel_raw(panel);
        if removed {
            self.prune();
        }
        removed
    }

    fn remove_panel_raw(&mut self, panel: PanelId) -> bool {
        match self {
            DockNode::Tabs { tabs, active, .. } => {
                if let Some(pos) = tabs.iter().position(|t| *t == panel) {
                    tabs.remove(pos);
                    if !tabs.is_empty() && *active >= tabs.len() {
                        *active = tabs.len() - 1;
                    }
                    true
                } else {
                    false
                }
            }
            DockNode::Split { children, .. } => {
                let mut any = false;
                for ch in children.iter_mut() {
                    if ch.node.remove_panel_raw(panel) {
                        any = true;
                    }
                }
                any
            }
        }
    }

    /// Reports whether pruning leaves no panels in the workspace.
    pub fn is_empty(&self) -> bool {
        match self {
            DockNode::Tabs { tabs, .. } => tabs.is_empty(),
            DockNode::Split { children, .. } => children.is_empty(),
        }
    }

    /// Removes empty groups and collapses redundant splits after tree mutations.
    pub fn prune(&mut self) {
        if let DockNode::Split { children, .. } = self {
            for ch in children.iter_mut() {
                ch.node.prune();
            }
            children.retain(|c| !c.node.is_empty());

            // Normalize weights
            let sum: f32 = children.iter().map(|c| c.weight.max(0.05)).sum();
            if sum > 0.0 {
                for ch in children.iter_mut() {
                    ch.weight = ch.weight.max(0.05) / sum;
                }
            }

            if children.len() == 1 {
                let only = children.remove(0).node;
                *self = only;
            }
        }
    }

    /// Moves a panel to a selected group or edge drop target.
    pub fn move_panel_to(
        &mut self,
        panel: PanelId,
        target_group_id: u64,
        zone: DockDropZone,
        next_group_id: &mut u64,
    ) -> bool {
        let Some((only_id, only_len)) = self.find_group_info(target_group_id) else {
            return false;
        };
        // Avoid splitting a 1-tab group onto itself
        if only_id == target_group_id
            && only_len == 1
            && self.group_contains(target_group_id, panel)
        {
            return false;
        }
        let max_id = self.max_group_id();
        if *next_group_id < max_id {
            *next_group_id = max_id;
        }

        self.remove_panel_raw(panel);
        let inserted = self.insert_into_group(panel, target_group_id, zone, next_group_id);
        self.prune();
        inserted
    }

    /// Docks a panel against the root tree at the requested edge.
    pub fn dock_at_root(
        &mut self,
        panel: PanelId,
        zone: DockDropZone,
        next_group_id: &mut u64,
    ) -> bool {
        if zone == DockDropZone::Center {
            return false;
        }
        if self.panel_count() <= 1 && self.contains_panel(panel) {
            return false;
        }
        self.remove_panel_raw(panel);
        self.prune();

        let max_id = self.max_group_id();
        if *next_group_id <= max_id {
            *next_group_id = max_id + 1;
        }
        let new_id = *next_group_id;
        *next_group_id += 1;

        let new_leaf = DockNode::Tabs {
            id: new_id,
            tabs: vec![panel],
            active: 0,
        };
        let target_axis = match zone {
            DockDropZone::Left | DockDropZone::Right => SplitAxis::Horizontal,
            DockDropZone::Top | DockDropZone::Bottom => SplitAxis::Vertical,
            DockDropZone::Center => return false,
        };
        let insert_first = matches!(zone, DockDropZone::Left | DockDropZone::Top);
        let leaf_weight = 0.22_f32;

        if let DockNode::Split { axis, children } = self {
            if *axis == target_axis {
                let scale = 1.0 - leaf_weight;
                for ch in children.iter_mut() {
                    ch.weight *= scale;
                }
                let child = DockChild {
                    weight: leaf_weight,
                    node: new_leaf,
                };
                if insert_first {
                    children.insert(0, child);
                } else {
                    children.push(child);
                }
                return true;
            }
        }

        let old_root = self.clone();
        let children = if insert_first {
            vec![
                DockChild {
                    weight: leaf_weight,
                    node: new_leaf,
                },
                DockChild {
                    weight: 1.0 - leaf_weight,
                    node: old_root,
                },
            ]
        } else {
            vec![
                DockChild {
                    weight: 1.0 - leaf_weight,
                    node: old_root,
                },
                DockChild {
                    weight: leaf_weight,
                    node: new_leaf,
                },
            ]
        };
        *self = DockNode::Split {
            axis: target_axis,
            children,
        };
        true
    }

    /// Captures the panel's group, tab position, siblings, and split context.
    pub fn capture_dock_origin(&self, panel: PanelId) -> Option<DockOrigin> {
        fn visit(node: &DockNode, panel: PanelId) -> Option<DockOrigin> {
            match node {
                DockNode::Tabs { id, tabs, .. } => {
                    tabs.iter().position(|t| *t == panel).map(|pos| DockOrigin {
                        group_id: *id,
                        tab_index: pos,
                        sibling_in_group: tabs.iter().copied().filter(|t| *t != panel).collect(),
                        split_anchor: None,
                    })
                }
                DockNode::Split { axis, children } => {
                    for (i, ch) in children.iter().enumerate() {
                        if let Some(mut origin) = visit(&ch.node, panel) {
                            if origin.split_anchor.is_none() {
                                let (neighbor_idx, insert_before) = if i + 1 < children.len() {
                                    (i + 1, true)
                                } else if i > 0 {
                                    (i - 1, false)
                                } else {
                                    return Some(origin);
                                };
                                let mut anchor_panels = Vec::new();
                                children[neighbor_idx]
                                    .node
                                    .collect_panels(&mut anchor_panels);
                                if !anchor_panels.is_empty() {
                                    origin.split_anchor =
                                        Some((anchor_panels, *axis, insert_before, ch.weight));
                                }
                            }
                            return Some(origin);
                        }
                    }
                    None
                }
            }
        }
        visit(self, panel)
    }

    /// Restores a previously captured panel location where the saved anchors remain.
    pub fn restore_dock_origin(
        &mut self,
        panel: PanelId,
        origin: &DockOrigin,
        next_group_id: &mut u64,
    ) -> bool {
        if self.contains_panel(panel) {
            self.focus_panel(panel);
            return true;
        }

        // 1. Re-insert into the original group at the remembered tab slot if the group still exists
        if self.insert_into_group_at(panel, origin.group_id, origin.tab_index) {
            return true;
        }

        // 2. If any tab that shared that group moved or merged, join that tab's group
        for sib in &origin.sibling_in_group {
            if self.insert_into_anchor_group(*sib, panel) {
                return true;
            }
        }

        // 3. Otherwise recreate the split on the remembered side/axis next to a neighbor panel
        if let Some((ref anchors, axis, insert_before, weight)) = origin.split_anchor {
            for anchor in anchors {
                if let Some(target_gid) = self.group_id_for_panel(*anchor) {
                    let zone = match (axis, insert_before) {
                        (SplitAxis::Horizontal, true) => DockDropZone::Left,
                        (SplitAxis::Horizontal, false) => DockDropZone::Right,
                        (SplitAxis::Vertical, true) => DockDropZone::Top,
                        (SplitAxis::Vertical, false) => DockDropZone::Bottom,
                    };
                    let max_id = self.max_group_id();
                    if *next_group_id < max_id {
                        *next_group_id = max_id;
                    }
                    if self.insert_into_group(panel, target_gid, zone, next_group_id) {
                        let _ = weight;
                        return true;
                    }
                }
            }
        }

        self.add_panel_fallback(panel)
    }

    fn insert_into_group_at(&mut self, panel: PanelId, target_group_id: u64, index: usize) -> bool {
        match self {
            DockNode::Tabs { id, tabs, active } => {
                if *id == target_group_id {
                    let pos = index.min(tabs.len());
                    tabs.insert(pos, panel);
                    *active = pos;
                    true
                } else {
                    false
                }
            }
            DockNode::Split { children, .. } => children
                .iter_mut()
                .any(|c| c.node.insert_into_group_at(panel, target_group_id, index)),
        }
    }

    /// Finds the tab-group identifier containing a panel.
    pub fn group_id_for_panel(&self, panel: PanelId) -> Option<u64> {
        match self {
            DockNode::Tabs { id, tabs, .. } => {
                if tabs.contains(&panel) {
                    Some(*id)
                } else {
                    None
                }
            }
            DockNode::Split { children, .. } => children
                .iter()
                .find_map(|c| c.node.group_id_for_panel(panel)),
        }
    }

    fn find_group_info(&self, target_id: u64) -> Option<(u64, usize)> {
        match self {
            DockNode::Tabs { id, tabs, .. } if *id == target_id => Some((*id, tabs.len())),
            DockNode::Split { children, .. } => {
                for c in children {
                    if let Some(info) = c.node.find_group_info(target_id) {
                        return Some(info);
                    }
                }
                None
            }
            _ => None,
        }
    }

    fn group_contains(&self, target_id: u64, panel: PanelId) -> bool {
        match self {
            DockNode::Tabs { id, tabs, .. } if *id == target_id => tabs.contains(&panel),
            DockNode::Split { children, .. } => children
                .iter()
                .any(|c| c.node.group_contains(target_id, panel)),
            _ => false,
        }
    }

    /// Inserts a panel into an existing tab group at the requested position.
    pub fn insert_into_group(
        &mut self,
        panel: PanelId,
        target_group_id: u64,
        zone: DockDropZone,
        next_group_id: &mut u64,
    ) -> bool {
        match self {
            DockNode::Tabs { id, tabs, active } => {
                if *id != target_group_id {
                    return false;
                }
                if zone == DockDropZone::Center {
                    if let Some(idx) = tabs.iter().position(|t| *t == panel) {
                        *active = idx;
                    } else {
                        tabs.push(panel);
                        *active = tabs.len() - 1;
                    }
                    return true;
                }

                let existing = DockNode::Tabs {
                    id: *id,
                    tabs: tabs.clone(),
                    active: *active,
                };
                *next_group_id += 1;
                let new_leaf = DockNode::Tabs {
                    id: *next_group_id,
                    tabs: vec![panel],
                    active: 0,
                };

                let (axis, first, second) = match zone {
                    DockDropZone::Left => (SplitAxis::Horizontal, new_leaf, existing),
                    DockDropZone::Right => (SplitAxis::Horizontal, existing, new_leaf),
                    DockDropZone::Top => (SplitAxis::Vertical, new_leaf, existing),
                    DockDropZone::Bottom => (SplitAxis::Vertical, existing, new_leaf),
                    DockDropZone::Center => unreachable!(),
                };
                *self = DockNode::Split {
                    axis,
                    children: vec![
                        DockChild {
                            weight: 0.5,
                            node: first,
                        },
                        DockChild {
                            weight: 0.5,
                            node: second,
                        },
                    ],
                };
                true
            }
            DockNode::Split { children, .. } => children.iter_mut().any(|c| {
                c.node
                    .insert_into_group(panel, target_group_id, zone, next_group_id)
            }),
        }
    }

    /// Adds a missing panel to a suitable fallback group.
    pub fn add_panel_fallback(&mut self, panel: PanelId) -> bool {
        if self.focus_panel(panel) {
            return true;
        }
        match self {
            DockNode::Tabs { tabs, active, .. } => {
                tabs.push(panel);
                *active = tabs.len() - 1;
                true
            }
            DockNode::Split { children, .. } => {
                // Prefer non-viewport leaf if available
                for c in children.iter_mut().rev() {
                    if !c.node.contains_panel(PanelId::Viewport) && c.node.add_panel_fallback(panel)
                    {
                        return true;
                    }
                }
                if let Some(first) = children.first_mut() {
                    first.node.add_panel_fallback(panel)
                } else {
                    false
                }
            }
        }
    }

    /// Adds `new_tab` into the tab group that contains `anchor` (falling back to `add_panel_fallback`),
    /// and focuses it. Used to dock Asset Editor tabs into the main center tab group alongside Viewport.
    /// Opens `new_tab` next to `anchor` in the same tab group.
    pub fn open_tab_with(&mut self, anchor: PanelId, new_tab: PanelId) -> bool {
        if self.focus_panel(new_tab) {
            return true;
        }
        if self.insert_into_anchor_group(anchor, new_tab) {
            return true;
        }
        self.add_panel_fallback(new_tab)
    }

    fn insert_into_anchor_group(&mut self, anchor: PanelId, new_tab: PanelId) -> bool {
        match self {
            DockNode::Tabs { tabs, active, .. } => {
                if tabs.contains(&anchor) {
                    tabs.push(new_tab);
                    *active = tabs.len() - 1;
                    true
                } else {
                    false
                }
            }
            DockNode::Split { children, .. } => children
                .iter_mut()
                .any(|c| c.node.insert_into_anchor_group(anchor, new_tab)),
        }
    }

    /// Removes ephemeral panels (like AssetEditor tabs) before saving `EditorLayout.ign`.
    /// Removes transient panels that should not be included in saved layouts.
    pub fn strip_ephemeral(&mut self) {
        self.strip_ephemeral_raw();
        self.prune();
    }

    fn strip_ephemeral_raw(&mut self) {
        match self {
            DockNode::Tabs { tabs, active, .. } => {
                tabs.retain(|t| !t.is_ephemeral());
                if !tabs.is_empty() && *active >= tabs.len() {
                    *active = tabs.len() - 1;
                }
            }
            DockNode::Split { children, .. } => {
                for ch in children.iter_mut() {
                    ch.node.strip_ephemeral_raw();
                }
            }
        }
    }

    /// Adjusts the relative weight of a split using its path and splitter index.
    pub fn adjust_split(&mut self, path: &[usize], splitter_idx: usize, delta_weight: f32) {
        if path.is_empty() {
            if let DockNode::Split { children, .. } = self {
                if splitter_idx + 1 < children.len() {
                    let total = children[splitter_idx].weight + children[splitter_idx + 1].weight;
                    let min_w = (total * 0.15).min(0.12);
                    let w0 =
                        (children[splitter_idx].weight + delta_weight).clamp(min_w, total - min_w);
                    children[splitter_idx].weight = w0;
                    children[splitter_idx + 1].weight = (total - w0).max(min_w);
                }
            }
            return;
        }
        if let DockNode::Split { children, .. } = self {
            if let Some(child) = children.get_mut(path[0]) {
                child
                    .node
                    .adjust_split(&path[1..], splitter_idx, delta_weight);
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn dock_move_split_and_prune_roundtrip() {
        let mut ws = WorkspaceLayout::default_workspace("Workspace 1");
        let mut next_id = ws.root.max_group_id();
        assert!(ws.root.contains_panel(PanelId::Console));
        assert!(ws.root.contains_panel(PanelId::Hierarchy));

        // Move Console from bottom group (3) to right of Inspector (4)
        assert!(
            ws.root
                .move_panel_to(PanelId::Console, 4, DockDropZone::Right, &mut next_id)
        );
        assert!(ws.root.contains_panel(PanelId::Console));

        // Remove Hierarchy -> left split collapses cleanly
        assert!(ws.root.remove_panel(PanelId::Hierarchy));
        assert!(!ws.root.contains_panel(PanelId::Hierarchy));
        assert!(ws.root.contains_panel(PanelId::Viewport));
    }

    #[test]
    fn dock_layout_config_json_roundtrip() {
        let cfg = EditorLayoutConfig::default();
        let json = serde_json::to_string_pretty(&cfg).unwrap();
        let decoded: EditorLayoutConfig = serde_json::from_str(&json).unwrap();
        assert_eq!(cfg, decoded);
    }

    #[test]
    fn dock_invalid_target_preserves_panel_and_dedupes_ids() {
        let mut ws = WorkspaceLayout::default_workspace("Main");
        let mut next_id = ws.root.max_group_id() + 1;
        assert!(
            !ws.root
                .move_panel_to(PanelId::Console, 99999, DockDropZone::Left, &mut next_id)
        );
        assert!(ws.root.contains_panel(PanelId::Console));

        let mut dup = DockNode::Split {
            axis: SplitAxis::Horizontal,
            children: vec![
                DockChild {
                    weight: 0.5,
                    node: DockNode::Tabs {
                        id: 7,
                        tabs: vec![PanelId::Hierarchy],
                        active: 0,
                    },
                },
                DockChild {
                    weight: 0.5,
                    node: DockNode::Tabs {
                        id: 7,
                        tabs: vec![PanelId::Console],
                        active: 0,
                    },
                },
            ],
        };
        dup.ensure_unique_group_ids();
        let mut ids = Vec::new();
        dup.collect_group_ids(&mut ids);
        assert_eq!(ids.len(), 2);
        assert_ne!(ids[0], ids[1]);
    }

    #[test]
    fn dock_root_edge_and_origin_restore_work() {
        let mut ws = WorkspaceLayout::default_workspace("Main");
        let origin = ws.root.capture_dock_origin(PanelId::Hierarchy).unwrap();
        assert!(ws.root.remove_panel(PanelId::Hierarchy));
        assert!(!ws.root.contains_panel(PanelId::Hierarchy));

        let mut next_id = ws.root.max_group_id() + 1;
        assert!(
            ws.root
                .restore_dock_origin(PanelId::Hierarchy, &origin, &mut next_id)
        );
        assert!(ws.root.contains_panel(PanelId::Hierarchy));

        assert!(
            ws.root
                .dock_at_root(PanelId::Console, DockDropZone::Top, &mut next_id)
        );
        match &ws.root {
            DockNode::Split { axis, children } => {
                assert_eq!(*axis, SplitAxis::Vertical);
                assert!(children[0].node.contains_panel(PanelId::Console));
            }
            _ => panic!("expected root split"),
        }
    }
}
