#![allow(dead_code)]

//! State-machine node graph canvas with border-clipped Bezier transitions,
//! self-loops, bidirectional offsets, midpoint condition pills, live active-state
//! progress bars, hover transition ports, MMB/RMB pan, Ctrl+hover preview hooks,
//! and asset drag-and-drop support.

use std::cell::RefCell;
use std::collections::{HashMap, HashSet};
use std::rc::Rc;

use gpui::{
    AnyElement, App, Bounds, ElementId, InteractiveElement, KeyDownEvent, MouseButton,
    MouseDownEvent, MouseMoveEvent, MouseUpEvent, ParentElement, PathBuilder, Pixels, Point,
    ScrollEvent, Styled, canvas, div, prelude::*, px,
};

use crate::ui::controls::{ButtonSize, ButtonVariant, ui_badge, ui_button};
use crate::ui::icons::{Icon, lucide_icon};
use crate::ui::mouse_capture::is_vk_down;
use crate::ui::theme::{
    ACCENT_ANIMATION, ACCENT_PREFAB, BG, BORDER_SUBTLE, PANEL_BG, RADIUS_MD, RADIUS_SM, SURFACE,
    TEXT, TEXT_MUTED, TEXT_SECONDARY, c, c_alpha, font_xs,
};

/// Base node width in canvas world units.
pub const NODE_W: f32 = 172.0;
/// Base node height in canvas world units.
pub const NODE_H: f32 = 60.0;
/// Extra hit-test padding around a hovered node for its transition port ring.
pub const HOVER_RING_PAD: f32 = 10.0;

#[derive(Clone, Debug)]
/// Node label, world position, and visual state used by the graph renderer.
pub struct GraphNode {
    pub id: String,
    pub subtitle: String,
    pub pos: [f32; 2],
    pub is_entry: bool,
    pub is_any_state: bool,
    pub accent: u32,
}

#[derive(Clone, Debug)]
/// Directed connection between two graph node identifiers.
pub struct GraphEdge {
    pub index: usize,
    pub from: String,
    pub to: String,
    pub label: String,
}

#[derive(Clone, Copy, PartialEq, Eq)]
/// Current pointer interaction mode on the node graph canvas.
pub enum GraphDragMode {
    None,
    Pan,
    DragNodes,
    ConnectFromEdge,
    Marquee,
}

/// Pan, zoom, selection, hover, and drag state for a node graph canvas.
pub struct NodeGraphState {
    pub pan: [f32; 2],
    pub zoom: f32,
    pub selected_nodes: HashSet<String>,
    pub selected_edge: Option<usize>,
    pub hovered_node: Option<String>,
    pub hovered_edge: Option<usize>,
    pub last_preview_sent: (Option<String>, Option<usize>, bool),
    pub drag_mode: GraphDragMode,
    pub last_mouse: Point<Pixels>,
    pub marquee_start: Point<Pixels>,
    pub marquee_curr: Point<Pixels>,
    pub connect_source: Option<String>,
    pub connect_curr: Point<Pixels>,
    pub drag_delta_world: [f32; 2],
    pub bounds: Bounds<Pixels>,
    pub focus_handle: Option<gpui::FocusHandle>,
}

impl Default for NodeGraphState {
    fn default() -> Self {
        Self {
            pan: [60.0, 60.0],
            zoom: 1.0,
            selected_nodes: HashSet::new(),
            selected_edge: None,
            hovered_node: None,
            hovered_edge: None,
            last_preview_sent: (None, None, false),
            drag_mode: GraphDragMode::None,
            last_mouse: Point::default(),
            marquee_start: Point::default(),
            marquee_curr: Point::default(),
            connect_source: None,
            connect_curr: Point::default(),
            drag_delta_world: [0.0, 0.0],
            bounds: Bounds::default(),
            focus_handle: None,
        }
    }
}

/// Owner callbacks for graph selection, movement, and edge creation.
pub struct GraphCallbacks {
    pub on_select_node: Rc<dyn Fn(&str, &mut App)>,
    pub on_select_edge: Rc<dyn Fn(usize, &mut App)>,
    pub on_move_nodes: Rc<dyn Fn(&[(String, [f32; 2])], &mut App)>,
    pub on_create_edge: Rc<dyn Fn(&str, &str, &mut App)>,
}

/// Optional rich features used by the 3D Animator Controller state machine editor.
#[derive(Default)]
pub struct NodeGraphExtras {
    /// Virtual runtime state highlight (`node_id -> normalized progress [0..1]`).
    pub active_node: Option<(String, f32)>,
    /// Edge index currently blending during live preview.
    pub active_edge: Option<usize>,
    /// Edge index highlighted by Ctrl+Hover preview.
    pub preview_edge: Option<usize>,
    /// Node ID highlighted by Ctrl+Hover preview.
    pub preview_node: Option<String>,
    /// True while user is dragging a compatible asset (e.g. `.ixanim`/`.bsp`) over the editor.
    pub drag_accepts_asset: bool,
    /// Optional hint text displayed on the drop overlay border when dragging compatible assets.
    pub drop_hint: Option<String>,
    /// Called on double-click of a node (e.g., focus rename input).
    pub on_double_click_node: Option<Rc<dyn Fn(&str, &mut App)>>,
    /// Called on `Delete` / `Backspace` with selected node IDs and selected edge index.
    pub on_delete: Option<Rc<dyn Fn(&[String], Option<usize>, &mut App)>>,
    /// Called on right-click of a node `(node_id, screen_pos, cx)`.
    pub on_context_menu_node: Option<Rc<dyn Fn(&str, Point<Pixels>, &mut App)>>,
    /// Called on right-click of an edge `(edge_idx, screen_pos, cx)`.
    pub on_context_menu_edge: Option<Rc<dyn Fn(usize, Point<Pixels>, &mut App)>>,
    /// Called when hovered node/edge or Ctrl modifier changes `(hovered_node, hovered_edge, ctrl_held)`.
    pub on_hover_preview: Option<Rc<dyn Fn(Option<String>, Option<usize>, bool, &mut App)>>,
    /// Called when dragged asset(s) are released on the graph `(world_pos, hovered_node_id)`.
    pub on_drop_assets: Option<Rc<dyn Fn([f32; 2], Option<String>, &mut App)>>,
    /// Optional floating overlay elements (e.g. collapsible PiP 3D preview viewport).
    pub overlays: Vec<AnyElement>,
}

/// Converts a world-space graph coordinate into viewport screen coordinates.
pub fn world_to_screen(
    world: [f32; 2],
    bounds: Bounds<Pixels>,
    pan: [f32; 2],
    zoom: f32,
) -> Point<Pixels> {
    Point::new(
        px(f32::from(bounds.origin.x) + pan[0] + world[0] * zoom),
        px(f32::from(bounds.origin.y) + pan[1] + world[1] * zoom),
    )
}

/// Converts a screen coordinate back into graph world coordinates.
pub fn screen_to_world(
    screen: Point<Pixels>,
    bounds: Bounds<Pixels>,
    pan: [f32; 2],
    zoom: f32,
) -> [f32; 2] {
    let z = zoom.max(0.15);
    [
        (f32::from(screen.x) - f32::from(bounds.origin.x) - pan[0]) / z,
        (f32::from(screen.y) - f32::from(bounds.origin.y) - pan[1]) / z,
    ]
}

/// Changes zoom while keeping the world point beneath the cursor stationary.
pub fn zoom_around_cursor(
    bounds: Bounds<Pixels>,
    pan: &mut [f32; 2],
    zoom: &mut f32,
    cursor: Point<Pixels>,
    factor: f32,
    min_zoom: f32,
    max_zoom: f32,
) {
    let old_zoom = *zoom;
    let new_zoom = (old_zoom * factor).clamp(min_zoom, max_zoom);
    if (new_zoom - old_zoom).abs() < 1e-6 {
        return;
    }
    let anchor_world = screen_to_world(cursor, bounds, *pan, old_zoom);
    *zoom = new_zoom;
    pan[0] = (f32::from(cursor.x) - f32::from(bounds.origin.x)) - anchor_world[0] * new_zoom;
    pan[1] = (f32::from(cursor.y) - f32::from(bounds.origin.y)) - anchor_world[1] * new_zoom;
}

/// Computes the screen-space rectangle occupied by a graph node.
pub fn node_screen_rect(
    node_pos: [f32; 2],
    bounds: Bounds<Pixels>,
    pan: [f32; 2],
    zoom: f32,
) -> Bounds<Pixels> {
    let top_left = world_to_screen(node_pos, bounds, pan, zoom);
    Bounds::new(top_left, gpui::size(px(NODE_W * zoom), px(NODE_H * zoom)))
}

/// Finds the topmost node under the pointer and whether only its padded ring hit.
pub fn hit_test_node(
    nodes: &[GraphNode],
    screen: Point<Pixels>,
    bounds: Bounds<Pixels>,
    pan: [f32; 2],
    zoom: f32,
    pad: f32,
) -> Option<(usize, bool)> {
    for (idx, n) in nodes.iter().enumerate().rev() {
        let r = node_screen_rect(n.pos, bounds, pan, zoom);
        let in_inner = f32::from(screen.x) >= f32::from(r.origin.x)
            && f32::from(screen.x) <= f32::from(r.origin.x + r.size.width)
            && f32::from(screen.y) >= f32::from(r.origin.y)
            && f32::from(screen.y) <= f32::from(r.origin.y + r.size.height);
        if in_inner {
            return Some((idx, false));
        }
        let in_outer = f32::from(screen.x) >= f32::from(r.origin.x) - pad
            && f32::from(screen.x) <= f32::from(r.origin.x + r.size.width) + pad
            && f32::from(screen.y) >= f32::from(r.origin.y) - pad
            && f32::from(screen.y) <= f32::from(r.origin.y + r.size.height) + pad;
        if in_outer {
            return Some((idx, true));
        }
    }
    None
}

/// Clips a ray from the center of `rect` toward `target` onto the rectangle border.
fn clip_ray_to_rect(rect: Bounds<Pixels>, target: Point<Pixels>) -> Point<Pixels> {
    let cx = f32::from(rect.origin.x) + f32::from(rect.size.width) * 0.5;
    let cy = f32::from(rect.origin.y) + f32::from(rect.size.height) * 0.5;
    let hw = (f32::from(rect.size.width) * 0.5).max(1.0);
    let hh = (f32::from(rect.size.height) * 0.5).max(1.0);
    let dx = f32::from(target.x) - cx;
    let dy = f32::from(target.y) - cy;
    if dx.abs() < 1e-4 && dy.abs() < 1e-4 {
        return Point::new(px(cx + hw), px(cy));
    }
    let tx = if dx.abs() > 1e-4 { hw / dx.abs() } else { f32::INFINITY };
    let ty = if dy.abs() > 1e-4 { hh / dy.abs() } else { f32::INFINITY };
    let t = tx.min(ty);
    Point::new(px(cx + dx * t), px(cy + dy * t))
}

fn eval_cubic(p0: [f32; 2], c1: [f32; 2], c2: [f32; 2], p3: [f32; 2], t: f32) -> [f32; 2] {
    let mt = 1.0 - t;
    let mt2 = mt * mt;
    let t2 = t * t;
    [
        mt2 * mt * p0[0] + 3.0 * mt2 * t * c1[0] + 3.0 * mt * t2 * c2[0] + t2 * t * p3[0],
        mt2 * mt * p0[1] + 3.0 * mt2 * t * c1[1] + 3.0 * mt * t2 * c2[1] + t2 * t * p3[1],
    ]
}

fn edge_geometry(
    ra: Bounds<Pixels>,
    rb: Bounds<Pixels>,
    is_self: bool,
    has_reverse: bool,
    zoom: f32,
) -> ([f32; 2], [f32; 2], [f32; 2], [f32; 2], [f32; 2], [f32; 2]) {
    if is_self {
        let rx = f32::from(ra.origin.x) + f32::from(ra.size.width) * 0.5;
        let top = f32::from(ra.origin.y);
        let loop_w = 42.0 * zoom;
        let loop_h = 46.0 * zoom;
        let p0 = [rx - 14.0 * zoom, top];
        let p3 = [rx + 14.0 * zoom, top];
        let c1 = [rx - loop_w, top - loop_h];
        let c2 = [rx + loop_w, top - loop_h];
        let mid = eval_cubic(p0, c1, c2, p3, 0.5);
        return (p0, c1, c2, p3, mid, [1.0, 0.0]);
    }

    let ca = Point::new(
        px(f32::from(ra.origin.x) + f32::from(ra.size.width) * 0.5),
        px(f32::from(ra.origin.y) + f32::from(ra.size.height) * 0.5),
    );
    let cb = Point::new(
        px(f32::from(rb.origin.x) + f32::from(rb.size.width) * 0.5),
        px(f32::from(rb.origin.y) + f32::from(rb.size.height) * 0.5),
    );
    let dx = f32::from(cb.x - ca.x);
    let dy = f32::from(cb.y - ca.y);
    let dist = (dx * dx + dy * dy).sqrt().max(1.0);
    let nx = dx / dist;
    let ny = dy / dist;

    let offset = if has_reverse { 11.0 * zoom } else { 0.0 };
    let ox = -ny * offset;
    let oy = nx * offset;

    let p0_pt = clip_ray_to_rect(ra, Point::new(cb.x + px(ox), cb.y + px(oy)));
    let p3_pt = clip_ray_to_rect(rb, Point::new(ca.x + px(ox), ca.y + px(oy)));
    let p0 = [f32::from(p0_pt.x) + ox * 0.5, f32::from(p0_pt.y) + oy * 0.5];
    let p3 = [f32::from(p3_pt.x) + ox * 0.5, f32::from(p3_pt.y) + oy * 0.5];

    let ed = ((p3[0] - p0[0]).powi(2) + (p3[1] - p0[1]).powi(2))
        .sqrt()
        .max(1.0);
    let ctrl_len = (ed * 0.30).clamp(22.0 * zoom, 88.0 * zoom);
    let bend = if has_reverse { 16.0 * zoom } else { 0.0 };
    let c1 = [
        p0[0] + nx * ctrl_len - ny * bend,
        p0[1] + ny * ctrl_len + nx * bend,
    ];
    let c2 = [
        p3[0] - nx * ctrl_len - ny * bend,
        p3[1] - ny * ctrl_len + nx * bend,
    ];
    let mid = eval_cubic(p0, c1, c2, p3, 0.5);
    let m1 = eval_cubic(p0, c1, c2, p3, 0.48);
    let m2 = eval_cubic(p0, c1, c2, p3, 0.52);
    let tdx = m2[0] - m1[0];
    let tdy = m2[1] - m1[1];
    let tlen = (tdx * tdx + tdy * tdy).sqrt().max(1e-4);
    (p0, c1, c2, p3, mid, [tdx / tlen, tdy / tlen])
}

fn hit_test_edge(
    edges: &[GraphEdge],
    nodes: &[GraphNode],
    screen: Point<Pixels>,
    bounds: Bounds<Pixels>,
    pan: [f32; 2],
    zoom: f32,
) -> Option<usize> {
    let px_pt = [f32::from(screen.x), f32::from(screen.y)];
    let mut best: Option<(usize, f32)> = None;
    let node_map: HashMap<&str, &GraphNode> = nodes.iter().map(|n| (n.id.as_str(), n)).collect();
    let edge_pairs: HashSet<(&str, &str)> = edges
        .iter()
        .map(|e| (e.from.as_str(), e.to.as_str()))
        .collect();

    for edge in edges {
        let Some(na) = node_map.get(edge.from.as_str()) else {
            continue;
        };
        let Some(nb) = node_map.get(edge.to.as_str()) else {
            continue;
        };
        let is_self = edge.from == edge.to;
        let has_rev = !is_self && edge_pairs.contains(&(edge.to.as_str(), edge.from.as_str()));
        let ra = node_screen_rect(na.pos, bounds, pan, zoom);
        let rb = node_screen_rect(nb.pos, bounds, pan, zoom);
        let (p0, c1, c2, p3, _, _) = edge_geometry(ra, rb, is_self, has_rev, zoom);

        for s in 0..=16 {
            let t = s as f32 / 16.0;
            let q = eval_cubic(p0, c1, c2, p3, t);
            let d2 = (px_pt[0] - q[0]).powi(2) + (px_pt[1] - q[1]).powi(2);
            if d2 <= 100.0 && best.is_none_or(|(_, bd)| d2 < bd) {
                best = Some((edge.index, d2));
            }
        }
    }
    best.map(|(i, _)| i)
}

fn paint_bezier_with_arrow(
    window: &mut gpui::Window,
    p0: [f32; 2],
    c1: [f32; 2],
    c2: [f32; 2],
    p3: [f32; 2],
    mid: [f32; 2],
    dir: [f32; 2],
    col: gpui::Rgba,
    width: f32,
) {
    let mut pb = PathBuilder::stroke(px(width));
    pb.move_to(Point::new(px(p0[0]), px(p0[1])));
    pb.cubic_bezier_to(
        Point::new(px(p3[0]), px(p3[1])),
        Point::new(px(c1[0]), px(c1[1])),
        Point::new(px(c2[0]), px(c2[1])),
    );
    if let Ok(path) = pb.build() {
        window.paint_path(path, col);
    }

    // Crisp directional chevron arrowhead at curve tip/midpoint
    let nx = dir[0];
    let ny = dir[1];
    let tip = Point::new(px(mid[0] + nx * 6.5), px(mid[1] + ny * 6.5));
    let left = Point::new(
        px(mid[0] - nx * 5.0 - ny * 5.0),
        px(mid[1] - ny * 5.0 + nx * 5.0),
    );
    let right = Point::new(
        px(mid[0] - nx * 5.0 + ny * 5.0),
        px(mid[1] - ny * 5.0 - nx * 5.0),
    );
    let mut ab = PathBuilder::fill();
    ab.move_to(tip);
    ab.line_to(left);
    ab.line_to(right);
    ab.close();
    if let Ok(arrow) = ab.build() {
        window.paint_path(arrow, col);
    }
}

/// Fits all nodes neatly inside `state.bounds`.
pub fn fit_graph_to_nodes(state: &mut NodeGraphState, nodes: &[GraphNode]) {
    if nodes.is_empty() {
        state.pan = [60.0, 60.0];
        state.zoom = 1.0;
        return;
    }
    let mut min_x = f32::MAX;
    let mut min_y = f32::MAX;
    let mut max_x = f32::MIN;
    let mut max_y = f32::MIN;
    for n in nodes {
        min_x = min_x.min(n.pos[0]);
        min_y = min_y.min(n.pos[1]);
        max_x = max_x.max(n.pos[0] + NODE_W);
        max_y = max_y.max(n.pos[1] + NODE_H);
    }
    let cw = f32::from(state.bounds.size.width).max(320.0);
    let ch = f32::from(state.bounds.size.height).max(220.0);
    let span_w = (max_x - min_x).max(120.0) + 120.0;
    let span_h = (max_y - min_y).max(80.0) + 120.0;
    let z = (cw / span_w).min(ch / span_h).clamp(0.45, 1.35);
    state.zoom = z;
    state.pan[0] = (cw - (max_x - min_x) * z) * 0.5 - min_x * z;
    state.pan[1] = (ch - (max_y - min_y) * z) * 0.5 - min_y * z;
}

/// Backward-compatible graph renderer wrapper.
pub fn render_node_graph(
    id_prefix: &'static str,
    nodes: Vec<GraphNode>,
    edges: Vec<GraphEdge>,
    state: &Rc<RefCell<NodeGraphState>>,
    callbacks: GraphCallbacks,
) -> AnyElement {
    render_node_graph_ex(
        id_prefix,
        nodes,
        edges,
        state,
        callbacks,
        NodeGraphExtras::default(),
    )
}

/// Extended state-machine node graph renderer supporting active progress, Ctrl+hover preview,
/// asset drag-and-drop, context menus, delete key, and floating overlays (such as PiP 3D preview).
pub fn render_node_graph_ex(
    id_prefix: &'static str,
    nodes: Vec<GraphNode>,
    edges: Vec<GraphEdge>,
    state: &Rc<RefCell<NodeGraphState>>,
    callbacks: GraphCallbacks,
    extras: NodeGraphExtras,
) -> AnyElement {
    let st_canvas = state.clone();
    let st_paint = state.clone();
    let st_down_l = state.clone();
    let st_down_r = state.clone();
    let st_down_m = state.clone();
    let st_move = state.clone();
    let st_up_l = state.clone();
    let st_up_out = state.clone();
    let st_up_r = state.clone();
    let st_up_m = state.clone();
    let st_scroll = state.clone();
    let st_reset = state.clone();
    let st_fit = state.clone();
    let st_key = state.clone();
    let nodes_fit = nodes.clone();

    let nodes_paint = nodes.clone();
    let edges_paint = edges.clone();
    let nodes_down = nodes.clone();
    let edges_down = edges.clone();
    let nodes_down_r = nodes.clone();
    let edges_down_r = edges.clone();
    let nodes_move = nodes.clone();
    let edges_move = edges.clone();
    let nodes_up = nodes.clone();

    let (pan, zoom, drag_delta, sel_set, sel_edge, hov_id, hov_edge, drag_mode, bounds_snap) = {
        let st = state.borrow();
        (
            st.pan,
            st.zoom,
            st.drag_delta_world,
            st.selected_nodes.clone(),
            st.selected_edge,
            st.hovered_node.clone(),
            st.hovered_edge,
            st.drag_mode,
            st.bounds,
        )
    };

    let cb_sel_node = callbacks.on_select_node.clone();
    let cb_sel_edge = callbacks.on_select_edge.clone();
    let cb_move = callbacks.on_move_nodes.clone();
    let cb_connect = callbacks.on_create_edge.clone();
    let cb_dbl = extras.on_double_click_node.clone();
    let cb_del = extras.on_delete.clone();
    let cb_ctx_node = extras.on_context_menu_node.clone();
    let cb_ctx_edge = extras.on_context_menu_edge.clone();
    let cb_hov_prev = extras.on_hover_preview.clone();
    let cb_drop = extras.on_drop_assets.clone();

    let active_node_ref = extras.active_node.clone();
    let active_edge_ref = extras.active_edge;
    let preview_edge_ref = extras.preview_edge;
    let preview_node_ref = extras.preview_node.clone();
    let drag_accepts_asset = extras.drag_accepts_asset;

    let edge_pairs_labels: HashSet<(String, String)> = edges
        .iter()
        .map(|e| (e.from.clone(), e.to.clone()))
        .collect();

    // Midpoint label pills rendered cleanly on edges when zoomed in enough.
    let edge_pills: Vec<AnyElement> = if zoom >= 0.65 {
        edges
            .iter()
            .filter(|e| !e.label.is_empty())
            .filter_map(|edge| {
                let na = nodes.iter().find(|n| n.id == edge.from)?;
                let nb = nodes.iter().find(|n| n.id == edge.to)?;
                let mut pa = na.pos;
                let mut pb = nb.pos;
                if drag_mode == GraphDragMode::DragNodes {
                    if sel_set.contains(&na.id) {
                        pa[0] += drag_delta[0];
                        pa[1] += drag_delta[1];
                    }
                    if sel_set.contains(&nb.id) {
                        pb[0] += drag_delta[0];
                        pb[1] += drag_delta[1];
                    }
                }
                let is_self = edge.from == edge.to;
                let has_rev = !is_self
                    && edge_pairs_labels.contains(&(edge.to.clone(), edge.from.clone()));
                let ra = node_screen_rect(pa, bounds_snap, pan, zoom);
                let rb = node_screen_rect(pb, bounds_snap, pan, zoom);
                let (_, _, _, _, mid, _) = edge_geometry(ra, rb, is_self, has_rev, zoom);
                let lx = mid[0] - f32::from(bounds_snap.origin.x);
                let ly = mid[1] - f32::from(bounds_snap.origin.y);
                let is_sel = sel_edge == Some(edge.index);
                let is_prev = preview_edge_ref == Some(edge.index);
                let is_hov = hov_edge == Some(edge.index);
                let border_c = if is_prev {
                    0x22d3ee
                } else if is_sel {
                    ACCENT_PREFAB
                } else if is_hov {
                    0xcbd5e1
                } else {
                    BORDER_SUBTLE
                };
                Some(
                    div()
                        .absolute()
                        .left(px(lx - 26.0))
                        .top(px(ly - 9.0))
                        .px_1p5()
                        .h(px(17.0))
                        .rounded(px(99.0))
                        .bg(c_alpha(PANEL_BG, 0xE6))
                        .border_1()
                        .border_color(c(border_c))
                        .flex()
                        .items_center()
                        .justify_center()
                        .text_size(px(9.5))
                        .text_color(c(if is_prev || is_sel { TEXT } else { TEXT_SECONDARY }))
                        .child(edge.label.clone())
                        .into_any_element(),
                )
            })
            .collect()
    } else {
        Vec::new()
    };

    // Node card overlays aligned to canvas world->screen coordinates.
    let node_overlays = nodes.iter().enumerate().map(|(i, n)| {
        let is_sel = sel_set.contains(&n.id);
        let is_hov = hov_id.as_deref() == Some(n.id.as_str());
        let is_prev = preview_node_ref.as_deref() == Some(n.id.as_str());
        let active_prog = active_node_ref
            .as_ref()
            .filter(|(aid, _)| aid == &n.id)
            .map(|(_, p)| p.clamp(0.0, 1.0));
        let is_active = active_prog.is_some();

        let world_x = n.pos[0]
            + if drag_mode == GraphDragMode::DragNodes && is_sel {
                drag_delta[0]
            } else {
                0.0
            };
        let world_y = n.pos[1]
            + if drag_mode == GraphDragMode::DragNodes && is_sel {
                drag_delta[1]
            } else {
                0.0
            };
        let sx = pan[0] + world_x * zoom;
        let sy = pan[1] + world_y * zoom;

        let border_col = if is_prev {
            0x22d3ee
        } else if is_active {
            0x4ade80
        } else if is_sel {
            ACCENT_PREFAB
        } else if is_hov || n.is_entry {
            n.accent
        } else {
            BORDER_SUBTLE
        };
        let bg_col = if n.is_any_state {
            0x0f2726
        } else if is_sel {
            SURFACE
        } else {
            PANEL_BG
        };

        div()
            .id(ElementId::Name(format!("{id_prefix}-node-{i}").into()))
            .absolute()
            .left(px(sx))
            .top(px(sy))
            .w(px(NODE_W * zoom))
            .h(px(NODE_H * zoom))
            .rounded(px(RADIUS_MD))
            .bg(c(bg_col))
            .when(is_active || is_prev || is_sel, |d| d.border_2())
            .when(!(is_active || is_prev || is_sel), |d| d.border_1())
            .border_color(c(border_col))
            .overflow_hidden()
            .flex()
            .flex_col()
            .justify_between()
            // Top accent stripe
            .child(div().w_full().h(px(3.0)).bg(c(if is_prev {
                0x22d3ee
            } else if is_active {
                0x4ade80
            } else {
                n.accent
            })))
            // Node header + subtitle body
            .child(
                div()
                    .flex_1()
                    .min_h_0()
                    .px_2()
                    .py_1()
                    .flex()
                    .flex_col()
                    .justify_between()
                    .child(
                        div()
                            .flex()
                            .items_center()
                            .justify_between()
                            .gap_1()
                            .child(
                                div()
                                    .flex()
                                    .items_center()
                                    .gap_1p5()
                                    .min_w_0()
                                    .child(
                                        div()
                                            .w(px(7.0))
                                            .h(px(7.0))
                                            .rounded(px(99.0))
                                            .bg(c(if is_active { 0x4ade80 } else { n.accent }))
                                            .flex_shrink_0(),
                                    )
                                    .child(
                                        div()
                                            .text_size(font_xs())
                                            .font_weight(gpui::FontWeight::SEMIBOLD)
                                            .text_color(c(TEXT))
                                            .truncate()
                                            .child(n.id.clone()),
                                    ),
                            )
                            .children(if is_prev {
                                Some(ui_badge("Preview", Some(0x22d3ee)))
                            } else if n.is_entry {
                                Some(ui_badge("Entry", Some(ACCENT_ANIMATION)))
                            } else if n.is_any_state {
                                Some(ui_badge("Any", Some(0x2dd4bf)))
                            } else {
                                None
                            }),
                    )
                    .child(
                        div()
                            .flex()
                            .items_center()
                            .gap_1()
                            .min_w_0()
                            .child(lucide_icon(
                                if n.is_any_state {
                                    Icon::Sparkles
                                } else {
                                    Icon::Film
                                },
                                10.0,
                                TEXT_MUTED,
                            ))
                            .child(
                                div()
                                    .text_size(px(10.0))
                                    .text_color(c(TEXT_MUTED))
                                    .truncate()
                                    .child(n.subtitle.clone()),
                            ),
                    ),
            )
            // Live normalized playback progress bar
            .when_some(active_prog, |d, prog| {
                d.child(
                    div()
                        .w_full()
                        .h(px(3.0))
                        .bg(c_alpha(0xffffff, 0x10))
                        .child(
                            div()
                                .h_full()
                                .w(px((NODE_W * zoom * prog).clamp(2.0, NODE_W * zoom)))
                                .bg(c(0x4ade80)),
                        ),
                )
            })
            // Visible transition port handle on hover
            .when(is_hov && !drag_accepts_asset, |d| {
                d.child(
                    div()
                        .absolute()
                        .right(px(-5.0))
                        .top(px(NODE_H * zoom * 0.5 - 5.0))
                        .w(px(10.0))
                        .h(px(10.0))
                        .rounded(px(99.0))
                        .bg(c(ACCENT_PREFAB))
                        .border_1()
                        .border_color(c(TEXT)),
                )
            })
    });

    div()
        .size_full()
        .flex()
        .flex_col()
        .bg(c(BG))
        .child(
            div()
                .h(px(26.0))
                .px_2()
                .bg(c(PANEL_BG))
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
                        .child(lucide_icon(Icon::Activity, 12.0, ACCENT_ANIMATION))
                        .child(
                            div()
                                .text_size(font_xs())
                                .text_color(c(TEXT_SECONDARY))
                                .child("LMB: Select/Drag • Ring: Transition • Ctrl+Hover: Preview • RMB/MMB: Pan • Wheel: Zoom • Drop .ixanim"),
                        ),
                )
                .child(
                    div()
                        .flex()
                        .items_center()
                        .gap_1()
                        .child(ui_badge(format!("{:.0}%", zoom * 100.0), None))
                        .child(
                            ui_button(
                                ElementId::Name(format!("{id_prefix}-fit").into()),
                                "Fit",
                                ButtonVariant::Ghost,
                                ButtonSize::Xs,
                                None,
                            )
                            .on_click(move |_, _, cx| {
                                let mut st = st_fit.borrow_mut();
                                fit_graph_to_nodes(&mut st, &nodes_fit);
                                cx.refresh_windows();
                            }),
                        )
                        .child(
                            ui_button(
                                ElementId::Name(format!("{id_prefix}-reset").into()),
                                "Reset",
                                ButtonVariant::Ghost,
                                ButtonSize::Xs,
                                None,
                            )
                            .on_click(move |_, _, cx| {
                                let mut st = st_reset.borrow_mut();
                                st.pan = [60.0, 60.0];
                                st.zoom = 1.0;
                                cx.refresh_windows();
                            }),
                        ),
                ),
        )
        .child({
            let focus = {
                let st = state.borrow();
                st.focus_handle.clone()
            };
            let focus_down = focus.clone();
            let vp = div()
                .id(ElementId::Name(format!("{id_prefix}-viewport").into()))
                .when_some(focus, |d, fh| d.track_focus(&fh))
                .flex_1()
                .min_h_0()
                .relative()
                .overflow_hidden()
                .when(drag_accepts_asset, |d| {
                    d.border_2().border_dashed().border_color(c(ACCENT_ANIMATION))
                })
                .on_key_down(move |ev: &KeyDownEvent, _, cx| {
                    let key = ev.keystroke.key.as_str();
                    if key.eq_ignore_ascii_case("delete") || key.eq_ignore_ascii_case("backspace") {
                        if let Some(cb) = &cb_del {
                            let (sel_nodes, sel_edge): (Vec<String>, Option<usize>) = {
                                let st = st_key.borrow();
                                (
                                    st.selected_nodes.iter().cloned().collect(),
                                    st.selected_edge,
                                )
                            };
                            if !sel_nodes.is_empty() || sel_edge.is_some() {
                                cx.stop_propagation();
                                cb(&sel_nodes, sel_edge, cx);
                            }
                        }
                    }
                })
                .on_mouse_down(MouseButton::Left, move |ev: &MouseDownEvent, window, cx| {
                    if let Some(fh) = &focus_down {
                        window.focus(fh, cx);
                    }
                    let mut st = st_down_l.borrow_mut();
                    let bounds = st.bounds;
                    if let Some((idx, is_ring)) =
                        hit_test_node(&nodes_down, ev.position, bounds, st.pan, st.zoom, HOVER_RING_PAD)
                    {
                        let nid = nodes_down[idx].id.clone();
                        if is_ring {
                            st.drag_mode = GraphDragMode::ConnectFromEdge;
                            st.connect_source = Some(nid);
                            st.connect_curr = ev.position;
                        } else {
                            if !st.selected_nodes.contains(&nid) && !ev.modifiers.shift {
                                st.selected_nodes.clear();
                            }
                            st.selected_nodes.insert(nid.clone());
                            st.selected_edge = None;
                            st.drag_mode = GraphDragMode::DragNodes;
                            st.last_mouse = ev.position;
                            st.drag_delta_world = [0.0, 0.0];
                            drop(st);
                            cb_sel_node(&nid, cx);
                            if ev.click_count >= 2 {
                                if let Some(dbl) = &cb_dbl {
                                    dbl(&nid, cx);
                                }
                            }
                        }
                        cx.refresh_windows();
                        return;
                    }

                    if let Some(e_idx) =
                        hit_test_edge(&edges_down, &nodes_down, ev.position, bounds, st.pan, st.zoom)
                    {
                        st.selected_edge = Some(e_idx);
                        drop(st);
                        cb_sel_edge(e_idx, cx);
                        cx.refresh_windows();
                        return;
                    }

                    if !ev.modifiers.shift {
                        st.selected_nodes.clear();
                    }
                    st.selected_edge = None;
                    st.drag_mode = GraphDragMode::Marquee;
                    st.marquee_start = ev.position;
                    st.marquee_curr = ev.position;
                    cx.refresh_windows();
                })
                .on_mouse_down(MouseButton::Right, move |ev: &MouseDownEvent, _, cx| {
                    let (bounds, pan, zoom) = {
                        let st = st_down_r.borrow();
                        (st.bounds, st.pan, st.zoom)
                    };
                    if let Some((idx, false)) =
                        hit_test_node(&nodes_down_r, ev.position, bounds, pan, zoom, 4.0)
                    {
                        if let Some(cb) = &cb_ctx_node {
                            let nid = nodes_down_r[idx].id.clone();
                            cx.stop_propagation();
                            cb(&nid, ev.position, cx);
                            return;
                        }
                    }
                    if let Some(e_idx) =
                        hit_test_edge(&edges_down_r, &nodes_down_r, ev.position, bounds, pan, zoom)
                    {
                        if let Some(cb) = &cb_ctx_edge {
                            cx.stop_propagation();
                            cb(e_idx, ev.position, cx);
                            return;
                        }
                    }
                    let mut st = st_down_r.borrow_mut();
                    st.drag_mode = GraphDragMode::Pan;
                    st.last_mouse = ev.position;
                })
                .on_mouse_down(MouseButton::Middle, move |ev: &MouseDownEvent, _, _| {
                    let mut st = st_down_m.borrow_mut();
                    st.drag_mode = GraphDragMode::Pan;
                    st.last_mouse = ev.position;
                })
                .on_mouse_move(move |ev: &MouseMoveEvent, _, cx| {
                    let mut st = st_move.borrow_mut();
                    // Release stuck drags if button was released outside viewport.
                    if st.drag_mode != GraphDragMode::None {
                        let released = match st.drag_mode {
                            GraphDragMode::Pan => {
                                ev.pressed_button != Some(MouseButton::Right)
                                    && ev.pressed_button != Some(MouseButton::Middle)
                            }
                            _ => {
                                ev.pressed_button != Some(MouseButton::Left)
                                    || is_vk_down(0x01) == Some(false)
                            }
                        };
                        if released {
                            st.drag_mode = GraphDragMode::None;
                            st.drag_delta_world = [0.0, 0.0];
                            st.connect_source = None;
                        }
                    }

                    match st.drag_mode {
                        GraphDragMode::Pan => {
                            let dx = f32::from(ev.position.x - st.last_mouse.x);
                            let dy = f32::from(ev.position.y - st.last_mouse.y);
                            st.last_mouse = ev.position;
                            st.pan[0] += dx;
                            st.pan[1] += dy;
                            cx.refresh_windows();
                        }
                        GraphDragMode::DragNodes => {
                            let dx = f32::from(ev.position.x - st.last_mouse.x) / st.zoom.max(0.15);
                            let dy = f32::from(ev.position.y - st.last_mouse.y) / st.zoom.max(0.15);
                            st.drag_delta_world = [dx, dy];
                            cx.refresh_windows();
                        }
                        GraphDragMode::ConnectFromEdge => {
                            st.connect_curr = ev.position;
                            cx.refresh_windows();
                        }
                        GraphDragMode::Marquee => {
                            st.marquee_curr = ev.position;
                            cx.refresh_windows();
                        }
                        GraphDragMode::None => {
                            let new_hov_n = hit_test_node(
                                &nodes_move,
                                ev.position,
                                st.bounds,
                                st.pan,
                                st.zoom,
                                HOVER_RING_PAD,
                            )
                            .map(|(i, _)| nodes_move[i].id.clone());
                            let new_hov_e = if new_hov_n.is_none() {
                                hit_test_edge(
                                    &edges_move,
                                    &nodes_move,
                                    ev.position,
                                    st.bounds,
                                    st.pan,
                                    st.zoom,
                                )
                            } else {
                                None
                            };
                            let ctrl = ev.modifiers.control;
                            let prev_tuple = (new_hov_n.clone(), new_hov_e, ctrl);
                            let changed_vis =
                                new_hov_n != st.hovered_node || new_hov_e != st.hovered_edge;
                            let changed_prev = prev_tuple != st.last_preview_sent;
                            st.hovered_node = new_hov_n.clone();
                            st.hovered_edge = new_hov_e;
                            if changed_prev {
                                st.last_preview_sent = prev_tuple;
                            }
                            drop(st);
                            if changed_prev {
                                if let Some(cb) = &cb_hov_prev {
                                    cb(new_hov_n, new_hov_e, ctrl, cx);
                                }
                            }
                            if changed_vis {
                                cx.refresh_windows();
                            }
                        }
                    }
                })
                .on_mouse_up(MouseButton::Left, move |ev: &MouseUpEvent, _, cx| {
                    // Check asset drop first (from Content Browser drag_ghost).
                    let (mode, delta, src, bounds, pan, zoom, m0, m1) = {
                        let mut st = st_up_l.borrow_mut();
                        let res = (
                            st.drag_mode,
                            st.drag_delta_world,
                            st.connect_source.take(),
                            st.bounds,
                            st.pan,
                            st.zoom,
                            st.marquee_start,
                            st.marquee_curr,
                        );
                        st.drag_mode = GraphDragMode::None;
                        st.drag_delta_world = [0.0, 0.0];
                        res
                    };

                    if mode == GraphDragMode::None {
                        if let Some(drop_cb) = &cb_drop {
                            let world = screen_to_world(ev.position, bounds, pan, zoom);
                            let hov_node = hit_test_node(&nodes_up, ev.position, bounds, pan, zoom, 4.0)
                                .map(|(i, _)| nodes_up[i].id.clone());
                            drop_cb(world, hov_node, cx);
                        }
                    }

                    match mode {
                        GraphDragMode::DragNodes => {
                            if delta[0].abs() > 1.0 || delta[1].abs() > 1.0 {
                                let sel = st_up_l.borrow().selected_nodes.clone();
                                let moved: Vec<(String, [f32; 2])> = nodes_up
                                    .iter()
                                    .filter(|n| sel.contains(&n.id) && !n.is_any_state)
                                    .map(|n| (n.id.clone(), [n.pos[0] + delta[0], n.pos[1] + delta[1]]))
                                    .collect();
                                if !moved.is_empty() {
                                    cb_move(&moved, cx);
                                }
                            }
                        }
                        GraphDragMode::ConnectFromEdge => {
                            if let Some(from_id) = src {
                                if let Some((idx, _)) =
                                    hit_test_node(&nodes_up, ev.position, bounds, pan, zoom, HOVER_RING_PAD)
                                {
                                    let to_id = &nodes_up[idx].id;
                                    if !nodes_up[idx].is_any_state && (to_id != &from_id || !from_id.is_empty()) {
                                        cb_connect(&from_id, to_id, cx);
                                    }
                                }
                            }
                        }
                        GraphDragMode::Marquee => {
                            let x0 = f32::from(m0.x).min(f32::from(m1.x));
                            let x1 = f32::from(m0.x).max(f32::from(m1.x));
                            let y0 = f32::from(m0.y).min(f32::from(m1.y));
                            let y1 = f32::from(m0.y).max(f32::from(m1.y));
                            if (x1 - x0) > 4.0 && (y1 - y0) > 4.0 {
                                let mut st = st_up_l.borrow_mut();
                                for n in &nodes_up {
                                    if n.is_any_state {
                                        continue;
                                    }
                                    let r = node_screen_rect(n.pos, bounds, pan, zoom);
                                    let rx0 = f32::from(r.origin.x);
                                    let ry0 = f32::from(r.origin.y);
                                    let rx1 = rx0 + f32::from(r.size.width);
                                    let ry1 = ry0 + f32::from(r.size.height);
                                    if rx1 >= x0 && rx0 <= x1 && ry1 >= y0 && ry0 <= y1 {
                                        st.selected_nodes.insert(n.id.clone());
                                    }
                                }
                            }
                        }
                        _ => {}
                    }
                    cx.refresh_windows();
                })
                .on_mouse_up_out(MouseButton::Left, move |_: &MouseUpEvent, _, _| {
                    let mut st = st_up_out.borrow_mut();
                    st.drag_mode = GraphDragMode::None;
                    st.drag_delta_world = [0.0, 0.0];
                    st.connect_source = None;
                })
                .on_mouse_up(MouseButton::Right, move |_: &MouseUpEvent, _, _| {
                    st_up_r.borrow_mut().drag_mode = GraphDragMode::None;
                })
                .on_mouse_up(MouseButton::Middle, move |_: &MouseUpEvent, _, _| {
                    st_up_m.borrow_mut().drag_mode = GraphDragMode::None;
                })
                .on_scroll(move |ev: &ScrollEvent, _, cx| {
                    let dy = f32::from(ev.delta.pixel_delta(px(20.0)).y);
                    if dy.abs() < 1e-4 {
                        return;
                    }
                    let mut st = st_scroll.borrow_mut();
                    let factor = if dy > 0.0 { 1.1 } else { 0.91 };
                    let bounds = st.bounds;
                    let mut pan = st.pan;
                    let mut zoom = st.zoom;
                    zoom_around_cursor(bounds, &mut pan, &mut zoom, ev.position, factor, 0.35, 2.25);
                    st.pan = pan;
                    st.zoom = zoom;
                    cx.refresh_windows();
                })
                .child(
                    canvas(
                        move |bounds, _, _| {
                            st_canvas.borrow_mut().bounds = bounds;
                        },
                        move |bounds, _, window, _cx| {
                            let st = st_paint.borrow();
                            // Subtle dot grid (major + minor)
                            let step = (28.0 * st.zoom).max(14.0);
                            let ox = st.pan[0].rem_euclid(step);
                            let oy = st.pan[1].rem_euclid(step);
                            let w = f32::from(bounds.size.width);
                            let h = f32::from(bounds.size.height);
                            let mut gy = oy;
                            while gy < h {
                                let mut gx = ox;
                                while gx < w {
                                    window.paint_quad(gpui::fill(
                                        Bounds::new(
                                            Point::new(bounds.origin.x + px(gx), bounds.origin.y + px(gy)),
                                            gpui::size(px(1.5), px(1.5)),
                                        ),
                                        c_alpha(0xffffff, 0x16),
                                    ));
                                    gx += step;
                                }
                                gy += step;
                            }

                            // Hover outer connection ring highlight
                            if let Some(hov) = &st.hovered_node {
                                if let Some(n) = nodes_paint.iter().find(|n| &n.id == hov) {
                                    let mut pos = n.pos;
                                    if st.drag_mode == GraphDragMode::DragNodes && st.selected_nodes.contains(&n.id) {
                                        pos[0] += st.drag_delta_world[0];
                                        pos[1] += st.drag_delta_world[1];
                                    }
                                    let r = node_screen_rect(pos, bounds, st.pan, st.zoom);
                                    let ring = Bounds::new(
                                        Point::new(r.origin.x - px(HOVER_RING_PAD * 0.5), r.origin.y - px(HOVER_RING_PAD * 0.5)),
                                        gpui::size(r.size.width + px(HOVER_RING_PAD), r.size.height + px(HOVER_RING_PAD)),
                                    );
                                    window.paint_quad(gpui::outline(
                                        ring,
                                        c_alpha(ACCENT_PREFAB, 0x65),
                                        gpui::BorderStyle::Solid,
                                    ));
                                }
                            }

                            // Paint border-clipped cubic Bezier transitions & self-loops
                            let edge_pairs: HashSet<(&str, &str)> = edges_paint
                                .iter()
                                .map(|e| (e.from.as_str(), e.to.as_str()))
                                .collect();
                            for edge in &edges_paint {
                                let na = nodes_paint.iter().find(|n| n.id == edge.from);
                                let nb = nodes_paint.iter().find(|n| n.id == edge.to);
                                if let (Some(na), Some(nb)) = (na, nb) {
                                    let mut pa = na.pos;
                                    let mut pb = nb.pos;
                                    if st.drag_mode == GraphDragMode::DragNodes {
                                        if st.selected_nodes.contains(&na.id) && !na.is_any_state {
                                            pa[0] += st.drag_delta_world[0];
                                            pa[1] += st.drag_delta_world[1];
                                        }
                                        if st.selected_nodes.contains(&nb.id) && !nb.is_any_state {
                                            pb[0] += st.drag_delta_world[0];
                                            pb[1] += st.drag_delta_world[1];
                                        }
                                    }
                                    let is_self = edge.from == edge.to;
                                    let has_rev = !is_self
                                        && edge_pairs.contains(&(edge.to.as_str(), edge.from.as_str()));
                                    let ra = node_screen_rect(pa, bounds, st.pan, st.zoom);
                                    let rb = node_screen_rect(pb, bounds, st.pan, st.zoom);
                                    let (p0, c1, c2, p3, mid, dir) =
                                        edge_geometry(ra, rb, is_self, has_rev, st.zoom);

                                    let is_sel = st.selected_edge == Some(edge.index);
                                    let is_hov = st.hovered_edge == Some(edge.index);
                                    let is_prev = preview_edge_ref == Some(edge.index);
                                    let is_active = active_edge_ref == Some(edge.index);
                                    let (col, width) = if is_prev {
                                        (c(0x22d3ee), 3.0)
                                    } else if is_active {
                                        (c(0x4ade80), 3.0)
                                    } else if is_sel {
                                        (c(ACCENT_PREFAB), 2.6)
                                    } else if is_hov {
                                        (c(0xe2e8f0), 2.4)
                                    } else if na.is_any_state {
                                        (c(0x2dd4bf), 1.9)
                                    } else {
                                        (c(0x94a3b8), 1.8)
                                    };
                                    paint_bezier_with_arrow(window, p0, c1, c2, p3, mid, dir, col, width);
                                }
                            }

                            // Live drag-to-connect curve
                            if st.drag_mode == GraphDragMode::ConnectFromEdge {
                                if let Some(src_id) = &st.connect_source {
                                    if let Some(na) = nodes_paint.iter().find(|n| &n.id == src_id) {
                                        let ra = node_screen_rect(na.pos, bounds, st.pan, st.zoom);
                                        let p0_pt = clip_ray_to_rect(ra, st.connect_curr);
                                        let p0 = [f32::from(p0_pt.x), f32::from(p0_pt.y)];
                                        let p3 = [f32::from(st.connect_curr.x), f32::from(st.connect_curr.y)];
                                        let dx = p3[0] - p0[0];
                                        let dy = p3[1] - p0[1];
                                        let dist = (dx * dx + dy * dy).sqrt().max(1.0);
                                        let nx = dx / dist;
                                        let ny = dy / dist;
                                        let cl = (dist * 0.3).clamp(18.0, 80.0);
                                        let c1 = [p0[0] + nx * cl, p0[1] + ny * cl];
                                        let c2 = [p3[0] - nx * cl, p3[1] - ny * cl];
                                        let mid = eval_cubic(p0, c1, c2, p3, 0.5);
                                        paint_bezier_with_arrow(window, p0, c1, c2, p3, mid, [nx, ny], c(ACCENT_ANIMATION), 2.2);
                                    }
                                }
                            }

                            // Live marquee box
                            if st.drag_mode == GraphDragMode::Marquee {
                                let x0 = f32::from(st.marquee_start.x).min(f32::from(st.marquee_curr.x));
                                let y0 = f32::from(st.marquee_start.y).min(f32::from(st.marquee_curr.y));
                                let mw = (f32::from(st.marquee_curr.x) - f32::from(st.marquee_start.x)).abs();
                                let mh = (f32::from(st.marquee_curr.y) - f32::from(st.marquee_start.y)).abs();
                                let mb = Bounds::new(Point::new(px(x0), px(y0)), gpui::size(px(mw), px(mh)));
                                window.paint_quad(gpui::fill(mb, c_alpha(ACCENT_PREFAB, 0x24)));
                                window.paint_quad(gpui::outline(mb, c(ACCENT_PREFAB), gpui::BorderStyle::Solid));
                            }
                        },
                    )
                    .size_full(),
                )
                .children(node_overlays)
                .children(edge_pills)
                .when_some(
                    extras.drop_hint.filter(|_| drag_accepts_asset),
                    |d, hint| {
                        d.child(
                            div()
                                .absolute()
                                .top_2()
                                .left_2()
                                .px_2p5()
                                .py_1()
                                .rounded(px(RADIUS_SM))
                                .bg(c_alpha(ACCENT_ANIMATION, 0x22))
                                .border_1()
                                .border_color(c(ACCENT_ANIMATION))
                                .text_size(font_xs())
                                .font_weight(gpui::FontWeight::SEMIBOLD)
                                .text_color(c(TEXT))
                                .child(hint),
                        )
                    },
                )
                .children(extras.overlays);
            vp
        })
        .into_any_element()
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn node_graph_world_screen_roundtrip() {
        let bounds = Bounds::new(
            Point::new(px(100.0), px(50.0)),
            gpui::size(px(800.0), px(600.0)),
        );
        let pan = [40.0, 20.0];
        let zoom = 1.5;
        let world = [120.0, 80.0];
        let scr = world_to_screen(world, bounds, pan, zoom);
        assert!((f32::from(scr.x) - (100.0 + 40.0 + 180.0)).abs() < 0.01);
        assert!((f32::from(scr.y) - (50.0 + 20.0 + 120.0)).abs() < 0.01);
        let back = screen_to_world(scr, bounds, pan, zoom);
        assert!((back[0] - world[0]).abs() < 0.01);
        assert!((back[1] - world[1]).abs() < 0.01);
    }

    #[test]
    fn node_graph_hit_test_inner_and_ring() {
        let bounds = Bounds::new(
            Point::new(px(0.0), px(0.0)),
            gpui::size(px(800.0), px(600.0)),
        );
        let nodes = vec![GraphNode {
            id: "Idle".into(),
            subtitle: "Clip".into(),
            pos: [100.0, 100.0],
            is_entry: true,
            is_any_state: false,
            accent: ACCENT_ANIMATION,
        }];
        let inside = hit_test_node(
            &nodes,
            Point::new(px(140.0), px(120.0)),
            bounds,
            [0.0, 0.0],
            1.0,
            10.0,
        );
        assert_eq!(inside, Some((0, false)));
        let ring = hit_test_node(
            &nodes,
            Point::new(px(95.0), px(120.0)),
            bounds,
            [0.0, 0.0],
            1.0,
            10.0,
        );
        assert_eq!(ring, Some((0, true)));
        let miss = hit_test_node(
            &nodes,
            Point::new(px(20.0), px(20.0)),
            bounds,
            [0.0, 0.0],
            1.0,
            10.0,
        );
        assert_eq!(miss, None);
    }

    #[test]
    fn node_graph_zoom_preserves_cursor_world_point() {
        let bounds = Bounds::new(
            Point::new(px(80.0), px(40.0)),
            gpui::size(px(900.0), px(700.0)),
        );
        let cursor = Point::new(px(520.0), px(310.0));
        let mut pan = [40.0, 40.0];
        let mut zoom = 1.0;

        let before = screen_to_world(cursor, bounds, pan, zoom);
        zoom_around_cursor(bounds, &mut pan, &mut zoom, cursor, 1.1, 0.35, 2.25);
        let after = screen_to_world(cursor, bounds, pan, zoom);
        assert!((before[0] - after[0]).abs() < 1e-3);
        assert!((before[1] - after[1]).abs() < 1e-3);

        zoom_around_cursor(bounds, &mut pan, &mut zoom, cursor, 0.91, 0.35, 2.25);
        let after_out = screen_to_world(cursor, bounds, pan, zoom);
        assert!((before[0] - after_out[0]).abs() < 1e-3);
        assert!((before[1] - after_out[1]).abs() < 1e-3);
    }
}
