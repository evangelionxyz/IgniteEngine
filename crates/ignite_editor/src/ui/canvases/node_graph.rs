#![allow(dead_code)]

//! Node graph model and drawing helpers for visual editor canvases.

use std::cell::RefCell;
use std::collections::HashSet;
use std::rc::Rc;

use gpui::{
    AnyElement, App, Bounds, ElementId, InteractiveElement, MouseButton, MouseDownEvent,
    MouseMoveEvent, MouseUpEvent, ParentElement, PathBuilder, Pixels, Point, ScrollEvent, Styled,
    canvas, div, prelude::*, px,
};

use crate::ui::controls::{ButtonSize, ButtonVariant, ui_badge, ui_button};
use crate::ui::icons::{Icon, lucide_icon};
use crate::ui::theme::{
    ACCENT_ANIMATION, ACCENT_PREFAB, BG, BORDER_SUBTLE, PANEL_BG, RADIUS_MD, SURFACE, TEXT,
    TEXT_MUTED, TEXT_SECONDARY, c, c_alpha, font_xs,
};

/// Base node width in canvas world units.
pub const NODE_W: f32 = 156.0;
/// Base node height in canvas world units.
pub const NODE_H: f32 = 54.0;
/// Extra hit-test padding around a hovered node.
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

/// Pan, zoom, selection, and drag state for a node graph canvas.
pub struct NodeGraphState {
    pub pan: [f32; 2],
    pub zoom: f32,
    pub selected_nodes: HashSet<String>,
    pub selected_edge: Option<usize>,
    pub hovered_node: Option<String>,
    pub drag_mode: GraphDragMode,
    pub last_mouse: Point<Pixels>,
    pub marquee_start: Point<Pixels>,
    pub marquee_curr: Point<Pixels>,
    pub connect_source: Option<String>,
    pub connect_curr: Point<Pixels>,
    pub drag_delta_world: [f32; 2],
    pub bounds: Bounds<Pixels>,
}

impl Default for NodeGraphState {
    fn default() -> Self {
        Self {
            pan: [40.0, 40.0],
            zoom: 1.0,
            selected_nodes: HashSet::new(),
            selected_edge: None,
            hovered_node: None,
            drag_mode: GraphDragMode::None,
            last_mouse: Point::default(),
            marquee_start: Point::default(),
            marquee_curr: Point::default(),
            connect_source: None,
            connect_curr: Point::default(),
            drag_delta_world: [0.0, 0.0],
            bounds: Bounds::default(),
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

fn dist_sq_to_segment(p: [f32; 2], a: [f32; 2], b: [f32; 2]) -> f32 {
    let vx = b[0] - a[0];
    let vy = b[1] - a[1];
    let len_sq = vx * vx + vy * vy;
    if len_sq < 1e-4 {
        let dx = p[0] - a[0];
        let dy = p[1] - a[1];
        return dx * dx + dy * dy;
    }
    let t = (((p[0] - a[0]) * vx + (p[1] - a[1]) * vy) / len_sq).clamp(0.0, 1.0);
    let px_ = a[0] + t * vx;
    let py_ = a[1] + t * vy;
    let dx = p[0] - px_;
    let dy = p[1] - py_;
    dx * dx + dy * dy
}

fn paint_arrow_bezier(
    window: &mut gpui::Window,
    p0: Point<Pixels>,
    p1: Point<Pixels>,
    col: gpui::Rgba,
    width: f32,
) {
    let dx = f32::from(p1.x - p0.x);
    let dy = f32::from(p1.y - p0.y);
    let dist = (dx * dx + dy * dy).sqrt().max(1.0);
    let nx = dx / dist;
    let ny = dy / dist;
    // Slight perpendicular offset so bidirectional edges don't overlap
    let ox = -ny * 7.0;
    let oy = nx * 7.0;
    let s = Point::new(p0.x + px(ox), p0.y + px(oy));
    let e = Point::new(p1.x + px(ox), p1.y + px(oy));
    let ctrl_offset = (dist * 0.25).clamp(24.0, 90.0);
    let c1 = Point::new(s.x + px(nx * ctrl_offset), s.y + px(ny * ctrl_offset));
    let c2 = Point::new(e.x - px(nx * ctrl_offset), e.y - px(ny * ctrl_offset));

    let mut pb = PathBuilder::stroke(px(width));
    pb.move_to(s);
    pb.cubic_bezier_to(e, c1, c2);
    if let Ok(path) = pb.build() {
        window.paint_path(path, col);
    }

    // Arrowhead at midpoint of cubic bezier
    let mx = 0.125 * f32::from(s.x)
        + 0.375 * f32::from(c1.x)
        + 0.375 * f32::from(c2.x)
        + 0.125 * f32::from(e.x);
    let my = 0.125 * f32::from(s.y)
        + 0.375 * f32::from(c1.y)
        + 0.375 * f32::from(c2.y)
        + 0.125 * f32::from(e.y);
    let tip = Point::new(px(mx + nx * 6.0), px(my + ny * 6.0));
    let left = Point::new(px(mx - nx * 5.0 - ny * 4.5), px(my - ny * 5.0 + nx * 4.5));
    let right = Point::new(px(mx - nx * 5.0 + ny * 4.5), px(my - ny * 5.0 - nx * 4.5));
    let mut ab = PathBuilder::fill();
    ab.move_to(tip);
    ab.line_to(left);
    ab.line_to(right);
    ab.close();
    if let Ok(arrow) = ab.build() {
        window.paint_path(arrow, col);
    }
}

/// Renders the graph background, nodes, connections, and interaction feedback.
pub fn render_node_graph(
    id_prefix: &'static str,
    nodes: Vec<GraphNode>,
    edges: Vec<GraphEdge>,
    state: &Rc<RefCell<NodeGraphState>>,
    callbacks: GraphCallbacks,
) -> AnyElement {
    let st_canvas = state.clone();
    let st_paint = state.clone();
    let st_down_l = state.clone();
    let st_down_r = state.clone();
    let st_move = state.clone();
    let st_up_l = state.clone();
    let st_up_r = state.clone();
    let st_scroll = state.clone();
    let st_reset = state.clone();

    let nodes_paint = nodes.clone();
    let edges_paint = edges.clone();
    let nodes_down = nodes.clone();
    let edges_down = edges.clone();
    let nodes_move = nodes.clone();
    let nodes_up = nodes.clone();

    let (pan, zoom, drag_delta, sel_set, hov_id, drag_mode) = {
        let st = state.borrow();
        (
            st.pan,
            st.zoom,
            st.drag_delta_world,
            st.selected_nodes.clone(),
            st.hovered_node.clone(),
            st.drag_mode,
        )
    };

    let cb_sel_node = callbacks.on_select_node.clone();
    let cb_sel_edge = callbacks.on_select_edge.clone();
    let cb_move = callbacks.on_move_nodes.clone();
    let cb_connect = callbacks.on_create_edge.clone();

    // Node label overlays aligned to canvas world->screen coordinates
    let node_overlays = nodes.iter().enumerate().map(|(i, n)| {
        let is_sel = sel_set.contains(&n.id);
        let is_hov = hov_id.as_deref() == Some(n.id.as_str());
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
        let border_col = if is_sel {
            ACCENT_PREFAB
        } else if is_hov || n.is_entry {
            n.accent
        } else {
            BORDER_SUBTLE
        };

        div()
            .id(ElementId::Name(format!("{id_prefix}-node-{i}").into()))
            .absolute()
            .left(px(sx))
            .top(px(sy))
            .w(px(NODE_W * zoom))
            .h(px(NODE_H * zoom))
            .rounded(px(RADIUS_MD))
            .bg(c(if is_sel { SURFACE } else { PANEL_BG }))
            .border_1()
            .border_color(c(border_col))
            .px_2()
            .py_1()
            .overflow_hidden()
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
                            .gap_1()
                            .min_w_0()
                            .child(
                                div()
                                    .w(px(7.0))
                                    .h(px(7.0))
                                    .rounded(px(99.0))
                                    .bg(c(n.accent))
                                    .flex_shrink_0(),
                            )
                            .child(
                                div()
                                    .text_size(font_xs())
                                    .text_color(c(TEXT))
                                    .truncate()
                                    .child(n.id.clone()),
                            ),
                    )
                    .children(if n.is_entry {
                        Some(ui_badge("Entry", Some(ACCENT_ANIMATION)))
                    } else if n.is_any_state {
                        Some(ui_badge("Any", Some(0x2dd4bf)))
                    } else {
                        None
                    }),
            )
            .child(
                div()
                    .text_size(font_xs())
                    .text_color(c(TEXT_MUTED))
                    .truncate()
                    .child(n.subtitle.clone()),
            )
    });

    div()
        .size_full()
        .flex()
        .flex_col()
        .bg(c(BG))
        .child(
            div()
                .h(px(28.0))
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
                                .child("LMB Node: Select/Drag • Outer Ring: Transition • RMB/MMB: Pan • Wheel: Zoom"),
                        ),
                )
                .child(
                    div()
                        .flex()
                        .items_center()
                        .gap_1p5()
                        .child(ui_badge(format!("{:.0}%", zoom * 100.0), None))
                        .child(
                            ui_button(
                                ElementId::Name(format!("{id_prefix}-reset").into()),
                                "Reset View",
                                ButtonVariant::Ghost,
                                ButtonSize::Xs,
                                None,
                            )
                            .on_click(move |_, _, cx| {
                                let mut st = st_reset.borrow_mut();
                                st.pan = [40.0, 40.0];
                                st.zoom = 1.0;
                                cx.refresh_windows();
                            }),
                        ),
                ),
        )
        .child(
            div()
                .id(ElementId::Name(format!("{id_prefix}-viewport").into()))
                .flex_1()
                .min_h_0()
                .relative()
                .overflow_hidden()
                .on_mouse_down(MouseButton::Left, move |ev: &MouseDownEvent, _, cx| {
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
                        }
                        cx.refresh_windows();
                        return;
                    }

                    // Edge hit test
                    let click_pt = [f32::from(ev.position.x), f32::from(ev.position.y)];
                    for edge in &edges_down {
                        let a = nodes_down.iter().find(|n| n.id == edge.from);
                        let b = nodes_down.iter().find(|n| n.id == edge.to);
                        if let (Some(na), Some(nb)) = (a, b) {
                            let ca = world_to_screen(
                                [na.pos[0] + NODE_W * 0.5, na.pos[1] + NODE_H * 0.5],
                                bounds,
                                st.pan,
                                st.zoom,
                            );
                            let cb = world_to_screen(
                                [nb.pos[0] + NODE_W * 0.5, nb.pos[1] + NODE_H * 0.5],
                                bounds,
                                st.pan,
                                st.zoom,
                            );
                            if dist_sq_to_segment(
                                click_pt,
                                [f32::from(ca.x), f32::from(ca.y)],
                                [f32::from(cb.x), f32::from(cb.y)],
                            ) <= 64.0
                            {
                                st.selected_edge = Some(edge.index);
                                let e_idx = edge.index;
                                drop(st);
                                cb_sel_edge(e_idx, cx);
                                cx.refresh_windows();
                                return;
                            }
                        }
                    }

                    // Empty background -> marquee selection
                    if !ev.modifiers.shift {
                        st.selected_nodes.clear();
                    }
                    st.selected_edge = None;
                    st.drag_mode = GraphDragMode::Marquee;
                    st.marquee_start = ev.position;
                    st.marquee_curr = ev.position;
                    cx.refresh_windows();
                })
                .on_mouse_down(MouseButton::Right, move |ev: &MouseDownEvent, _, _| {
                    let mut st = st_down_r.borrow_mut();
                    st.drag_mode = GraphDragMode::Pan;
                    st.last_mouse = ev.position;
                })
                .on_mouse_move(move |ev: &MouseMoveEvent, _, cx| {
                    let mut st = st_move.borrow_mut();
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
                            let new_hov = hit_test_node(
                                &nodes_move,
                                ev.position,
                                st.bounds,
                                st.pan,
                                st.zoom,
                                HOVER_RING_PAD,
                            )
                            .map(|(i, _)| nodes_move[i].id.clone());
                            if new_hov != st.hovered_node {
                                st.hovered_node = new_hov;
                                cx.refresh_windows();
                            }
                        }
                    }
                })
                .on_mouse_up(MouseButton::Left, move |ev: &MouseUpEvent, _, cx| {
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

                    match mode {
                        GraphDragMode::DragNodes => {
                            if delta[0].abs() > 1.0 || delta[1].abs() > 1.0 {
                                let sel = st_up_l.borrow().selected_nodes.clone();
                                let moved: Vec<(String, [f32; 2])> = nodes_up
                                    .iter()
                                    .filter(|n| sel.contains(&n.id))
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
                                    if to_id != &from_id {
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
                .on_mouse_up(MouseButton::Right, move |_: &MouseUpEvent, _, _| {
                    st_up_r.borrow_mut().drag_mode = GraphDragMode::None;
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
                            // Subtle dot grid
                            let step = (28.0 * st.zoom).max(12.0);
                            let ox = st.pan[0].rem_euclid(step);
                            let oy = st.pan[1].rem_euclid(step);
                            let w = f32::from(bounds.size.width);
                            let h = f32::from(bounds.size.height);
                            let mut gy = oy;
                            while gy < h {
                                let mut gx = ox;
                                while gx < w {
                                    let db = Bounds::new(
                                        Point::new(bounds.origin.x + px(gx), bounds.origin.y + px(gy)),
                                        gpui::size(px(2.0), px(2.0)),
                                    );
                                    window.paint_quad(gpui::fill(db, c_alpha(0xffffff, 0x18)));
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
                                        c_alpha(ACCENT_PREFAB, 0x70),
                                        gpui::BorderStyle::Solid,
                                    ));
                                }
                            }

                            // Paint cubic Bezier transitions
                            for edge in &edges_paint {
                                let na = nodes_paint.iter().find(|n| n.id == edge.from);
                                let nb = nodes_paint.iter().find(|n| n.id == edge.to);
                                if let (Some(na), Some(nb)) = (na, nb) {
                                    let mut pa = na.pos;
                                    let mut pb = nb.pos;
                                    if st.drag_mode == GraphDragMode::DragNodes {
                                        if st.selected_nodes.contains(&na.id) {
                                            pa[0] += st.drag_delta_world[0];
                                            pa[1] += st.drag_delta_world[1];
                                        }
                                        if st.selected_nodes.contains(&nb.id) {
                                            pb[0] += st.drag_delta_world[0];
                                            pb[1] += st.drag_delta_world[1];
                                        }
                                    }
                                    let p0 = world_to_screen(
                                        [pa[0] + NODE_W * 0.5, pa[1] + NODE_H * 0.5],
                                        bounds,
                                        st.pan,
                                        st.zoom,
                                    );
                                    let p1 = world_to_screen(
                                        [pb[0] + NODE_W * 0.5, pb[1] + NODE_H * 0.5],
                                        bounds,
                                        st.pan,
                                        st.zoom,
                                    );
                                    let is_sel = st.selected_edge == Some(edge.index);
                                    paint_arrow_bezier(
                                        window,
                                        p0,
                                        p1,
                                        if is_sel { c(ACCENT_PREFAB) } else { c(0x94a3b8) },
                                        if is_sel { 2.5 } else { 1.8 },
                                    );
                                }
                            }

                            // Live drag-to-connect curve
                            if st.drag_mode == GraphDragMode::ConnectFromEdge {
                                if let Some(src_id) = &st.connect_source {
                                    if let Some(na) = nodes_paint.iter().find(|n| &n.id == src_id) {
                                        let p0 = world_to_screen(
                                            [na.pos[0] + NODE_W * 0.5, na.pos[1] + NODE_H * 0.5],
                                            bounds,
                                            st.pan,
                                            st.zoom,
                                        );
                                        paint_arrow_bezier(
                                            window,
                                            p0,
                                            st.connect_curr,
                                            c(ACCENT_ANIMATION),
                                            2.2,
                                        );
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
                .children(node_overlays),
        )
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
