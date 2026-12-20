#![allow(dead_code)]

//! Sprite-sheet frame selection and atlas editing UI.

use std::cell::RefCell;
use std::rc::Rc;

use gpui::{
    AnyElement, App, Bounds, ElementId, InteractiveElement, MouseButton, MouseDownEvent,
    MouseMoveEvent, MouseUpEvent, ParentElement, Pixels, Point, ScrollEvent, ScrollHandle, Styled,
    canvas, div, prelude::*, px,
};
use serde_json::{Value, json};

use crate::engine::EngineBridge;
use crate::panels::asset_editors::AssetEditorPart;
use crate::panels::asset_editors::helpers::{
    ae_card, ae_float_step_row, ae_int_step_row, ae_kv_row, ae_switch_row, apply_asset_patch,
    json_u64, json_vec2,
};
use crate::ui::controls::{ButtonSize, ButtonVariant, ui_badge, ui_button};
use crate::ui::icons::{Icon, lucide_icon};
use crate::ui::scrollbar::{AxisMode, scroll_area};
use crate::ui::theme::{
    ACCENT_ANIMATION, ACCENT_PREFAB, BG, BORDER_SUBTLE, PANEL_BG, RADIUS_SM, SURFACE, TEXT,
    TEXT_MUTED, TEXT_SECONDARY, c, c_alpha, font_xs,
};

#[derive(Clone, Copy, PartialEq, Eq)]
/// Pointer operation currently active in the sprite-sheet canvas.
pub enum SpriteDragMode {
    None,
    Pan,
    CreateMarquee,
    MoveSprite(usize),
    ResizeHandle(usize, u8),
}

/// Transient selection, zoom, and drag state for a sprite-sheet editor.
pub struct SpriteSheetUiState {
    pub zoom: f32,
    pub pan: [f32; 2],
    pub selected_idx: Option<usize>,
    pub slice_cols: i64,
    pub slice_rows: i64,
    pub grid_snap: bool,
    pub grid_cols: i64,
    pub grid_rows: i64,
    pub canvas_bounds: Bounds<Pixels>,
    pub drag_mode: SpriteDragMode,
    pub drag_start_uv: [f32; 2],
    pub drag_curr_uv: [f32; 2],
    pub drag_orig_uv0: [f32; 2],
    pub drag_orig_uv1: [f32; 2],
    pub last_pan_pos: Point<Pixels>,
}

impl Default for SpriteSheetUiState {
    fn default() -> Self {
        Self {
            zoom: 1.0,
            pan: [0.0, 0.0],
            selected_idx: None,
            slice_cols: 4,
            slice_rows: 4,
            grid_snap: true,
            grid_cols: 4,
            grid_rows: 4,
            canvas_bounds: Bounds::default(),
            drag_mode: SpriteDragMode::None,
            drag_start_uv: [0.0, 0.0],
            drag_curr_uv: [0.0, 0.0],
            drag_orig_uv0: [0.0, 0.0],
            drag_orig_uv1: [0.0, 0.0],
            last_pan_pos: Point::default(),
        }
    }
}

#[derive(Clone, Copy)]
struct SpriteRect {
    uv0: [f32; 2],
    uv1: [f32; 2],
}

fn parse_sprites(data: &Value) -> Vec<SpriteRect> {
    data.get("sprites")
        .and_then(|v| v.as_array())
        .map(|arr| {
            arr.iter()
                .map(|s| SpriteRect {
                    uv0: json_vec2(s, "uv0", [0.0, 0.0]),
                    uv1: json_vec2(s, "uv1", [1.0, 1.0]),
                })
                .collect()
        })
        .unwrap_or_default()
}

fn serialize_sprites(sprites: &[SpriteRect]) -> Value {
    Value::Array(
        sprites
            .iter()
            .map(|s| {
                json!({
                    "uv0": [s.uv0[0], s.uv0[1]],
                    "uv1": [s.uv1[0], s.uv1[1]],
                })
            })
            .collect(),
    )
}

fn snap_uv(uv: [f32; 2], st: &SpriteSheetUiState) -> [f32; 2] {
    if !st.grid_snap {
        return [uv[0].clamp(0.0, 1.0), uv[1].clamp(0.0, 1.0)];
    }
    let gx = (st.grid_cols.max(1)) as f32;
    let gy = (st.grid_rows.max(1)) as f32;
    [
        ((uv[0] * gx).round() / gx).clamp(0.0, 1.0),
        ((uv[1] * gy).round() / gy).clamp(0.0, 1.0),
    ]
}

fn atlas_rect_in_bounds(bounds: Bounds<Pixels>, zoom: f32, pan: [f32; 2]) -> (f32, f32, f32) {
    let w = f32::from(bounds.size.width).max(1.0);
    let h = f32::from(bounds.size.height).max(1.0);
    let side = (w.min(h) - 48.0).max(120.0) * zoom;
    let ox = f32::from(bounds.origin.x) + (w - side) * 0.5 + pan[0];
    let oy = f32::from(bounds.origin.y) + (h - side) * 0.5 + pan[1];
    (ox, oy, side)
}

fn pos_to_uv(pos: Point<Pixels>, bounds: Bounds<Pixels>, zoom: f32, pan: [f32; 2]) -> [f32; 2] {
    let (ox, oy, side) = atlas_rect_in_bounds(bounds, zoom, pan);
    [
        ((f32::from(pos.x) - ox) / side).clamp(0.0, 1.0),
        ((f32::from(pos.y) - oy) / side).clamp(0.0, 1.0),
    ]
}

fn uv_to_screen(uv: [f32; 2], ox: f32, oy: f32, side: f32) -> Point<Pixels> {
    Point::new(px(ox + uv[0] * side), px(oy + uv[1] * side))
}

fn handle_uvs(uv0: [f32; 2], uv1: [f32; 2]) -> [[f32; 2]; 8] {
    let mx = (uv0[0] + uv1[0]) * 0.5;
    let my = (uv0[1] + uv1[1]) * 0.5;
    [
        [uv0[0], uv0[1]],
        [mx, uv0[1]],
        [uv1[0], uv0[1]],
        [uv1[0], my],
        [uv1[0], uv1[1]],
        [mx, uv1[1]],
        [uv0[0], uv1[1]],
        [uv0[0], my],
    ]
}

/// Renders a sprite sheet with frame selection and atlas editing controls.
// Sprite sheet canvas, selection tools and sprite properties.
pub fn render_sprite_sheet_editor(
    handle: u64,
    data: &Value,
    engine: &Rc<RefCell<EngineBridge>>,
    overlay: &Rc<RefCell<crate::ui::overlay::OverlayState>>,
    ui_state: &Rc<RefCell<SpriteSheetUiState>>,
    scroll_handle: &ScrollHandle,
    cx: &App,
    part: AssetEditorPart,
) -> AnyElement {
    let tex_h = json_u64(data, "textureHandle", 0);
    let tex_w = json_u64(data, "textureWidth", 0);
    let tex_ht = json_u64(data, "textureHeight", 0);
    let sprites = parse_sprites(data);

    let (zoom, sel_idx, cols, rows, grid_snap) = {
        let mut st = ui_state.borrow_mut();
        if let Some(i) = st.selected_idx {
            if i >= sprites.len() {
                st.selected_idx = if sprites.is_empty() { None } else { Some(0) };
            }
        } else if !sprites.is_empty() {
            st.selected_idx = Some(0);
        }
        (
            st.zoom,
            st.selected_idx,
            st.slice_cols,
            st.slice_rows,
            st.grid_snap,
        )
    };

    // Sprite strip entries in the properties pane.
    let mut strip_list = div().flex().flex_col().gap_1();
    for (idx, sp) in sprites.iter().enumerate() {
        let active = sel_idx == Some(idx);
        let st_pick = ui_state.clone();
        let eng_del = engine.clone();
        let sprites_del = sprites.clone();
        strip_list = strip_list.child(
            div()
                .id(ElementId::Name(format!("ss-row-{idx}").into()))
                .h(px(24.0))
                .px_2()
                .rounded(px(RADIUS_SM))
                .bg(c(if active { SURFACE } else { PANEL_BG }))
                .border_1()
                .border_color(c(if active { ACCENT_PREFAB } else { BORDER_SUBTLE }))
                .flex()
                .items_center()
                .justify_between()
                .gap_2()
                .cursor_pointer()
                .on_click(move |_, _, cx| {
                    st_pick.borrow_mut().selected_idx = Some(idx);
                    cx.refresh_windows();
                })
                .child(
                    div()
                        .text_size(font_xs())
                        .text_color(c(if active { TEXT } else { TEXT_SECONDARY }))
                        .child(format!(
                            "#{idx} [{:.2},{:.2}] -> [{:.2},{:.2}]",
                            sp.uv0[0], sp.uv0[1], sp.uv1[0], sp.uv1[1]
                        )),
                )
                .child(
                    div()
                        .id(ElementId::Name(format!("ss-del-{idx}").into()))
                        .text_size(font_xs())
                        .text_color(c(TEXT_MUTED))
                        .cursor_pointer()
                        .on_mouse_down(MouseButton::Left, |_, _, cx| cx.stop_propagation())
                        .on_click(move |_, _, cx| {
                            let mut next = sprites_del.clone();
                            if idx < next.len() {
                                next.remove(idx);
                                apply_asset_patch(
                                    &eng_del,
                                    handle,
                                    json!({ "sprites": serialize_sprites(&next) }),
                                    cx,
                                );
                            }
                        })
                        .child(lucide_icon(Icon::Trash2, 11.0, TEXT_MUTED)),
                ),
        );
    }

    let selected_card = if let Some(idx) = sel_idx.filter(|&i| i < sprites.len()) {
        let sp = sprites[idx];
        let mut detail = div().flex().flex_col().gap_1p5();
        let fields: [(&'static str, f32, usize, usize); 4] = [
            ("UV0 X", sp.uv0[0], 0, 0),
            ("UV0 Y", sp.uv0[1], 0, 1),
            ("UV1 X", sp.uv1[0], 1, 0),
            ("UV1 Y", sp.uv1[1], 1, 1),
        ];
        for (lbl, val, end_i, comp_i) in fields {
            let eng = engine.clone();
            let sprites_c = sprites.clone();
            detail = detail.child(ae_float_step_row(
                match (end_i, comp_i) {
                    (0, 0) => "ss-u0x",
                    (0, 1) => "ss-u0y",
                    (1, 0) => "ss-u1x",
                    _ => "ss-u1y",
                },
                lbl,
                val,
                0.02,
                0.0,
                1.0,
                "",
                Rc::new(move |nv, cx| {
                    let mut next = sprites_c.clone();
                    if idx < next.len() {
                        if end_i == 0 {
                            next[idx].uv0[comp_i] = nv.clamp(0.0, 1.0);
                        } else {
                            next[idx].uv1[comp_i] = nv.clamp(0.0, 1.0);
                        }
                        apply_asset_patch(
                            &eng,
                            handle,
                            json!({ "sprites": serialize_sprites(&next) }),
                            cx,
                        );
                    }
                }),
            ));
        }
        // Bounds and metadata for the selected sprite.
        ae_card(
            "ss-selected",
            "Selected Sprite",
            Icon::SquarePen,
            ACCENT_PREFAB,
            detail.into_any_element(),
        )
    } else {
        // Bounds and metadata for the selected sprite.
        ae_card(
            "ss-selected",
            "Selected Sprite",
            Icon::SquarePen,
            ACCENT_PREFAB,
            div()
                .text_size(font_xs())
                .text_color(c(TEXT_MUTED))
                .child("Click or drag on the atlas canvas to select or create a sprite region.")
                .into_any_element(),
        )
    };

    // Shared canvas interaction state for sprite selection.
    let st_canvas = ui_state.clone();
    let st_paint = ui_state.clone();
    let st_down_l = ui_state.clone();
    let st_down_r = ui_state.clone();
    let st_move = ui_state.clone();
    let st_up_l = ui_state.clone();
    let st_up_r = ui_state.clone();
    let st_scroll = ui_state.clone();

    // Sprite bounds drawn on the sheet.
    let sprites_canvas = sprites.clone();
    let sprites_down = sprites.clone();
    let sprites_up = sprites.clone();
    let eng_up = engine.clone();
    let st_reset = ui_state.clone();
    let st_snap = ui_state.clone();
    let st_cols = ui_state.clone();
    let st_rows = ui_state.clone();
    let eng_slice = engine.clone();
    let st_slice = ui_state.clone();
    let eng_add = engine.clone();
    let sprites_add = sprites.clone();

    let right_col = div().size_full().bg(c(PANEL_BG)).child(scroll_area(
        "ss-inspector-scroll",
        scroll_handle,
        AxisMode::Both,
        crate::ui::panel_layout::asset_property_stack()
            // Source texture and sheet slicing settings.
            .child(ae_card(
                "ss-meta",
                "Sprite Sheet",
                Icon::Grid2x2,
                ACCENT_ANIMATION,
                div()
                    .flex()
                    .flex_col()
                    .gap_1p5()
                    .child(crate::ui::asset_slot::ui_asset_slot(
                        format!("ss-{handle}-tex"),
                        "Texture",
                        tex_h,
                        &["Texture"],
                        true,
                        engine,
                        overlay,
                        {
                            let eng = engine.clone();
                            move |new_h, cx| {
                                apply_asset_patch(
                                    &eng,
                                    handle,
                                    json!({ "textureHandle": new_h }),
                                    cx,
                                )
                            }
                        },
                    ))
                    .child(ae_kv_row("Atlas Size", format!("{tex_w} x {tex_ht}")))
                    .child(ae_kv_row("Sprite Count", format!("{}", sprites.len())))
                    .child(ae_switch_row(
                        "ss-snap",
                        "Grid Snap",
                        grid_snap,
                        move |_, cx| {
                            let mut st = st_snap.borrow_mut();
                            st.grid_snap = !st.grid_snap;
                            cx.refresh_windows();
                        },
                    ))
                    .child(ae_int_step_row(
                        "ss-cols",
                        "Grid Columns",
                        cols,
                        1,
                        1,
                        64,
                        Rc::new(move |v, cx| {
                            let mut st = st_cols.borrow_mut();
                            st.slice_cols = v;
                            st.grid_cols = v;
                            cx.refresh_windows();
                        }),
                    ))
                    .child(ae_int_step_row(
                        "ss-rows",
                        "Grid Rows",
                        rows,
                        1,
                        1,
                        64,
                        Rc::new(move |v, cx| {
                            let mut st = st_rows.borrow_mut();
                            st.slice_rows = v;
                            st.grid_rows = v;
                            cx.refresh_windows();
                        }),
                    ))
                    .child(
                        div()
                            .flex()
                            .items_center()
                            .gap_1()
                            .child(
                                ui_button(
                                    "ss-slice-btn",
                                    "Auto Slice Grid",
                                    ButtonVariant::Primary,
                                    ButtonSize::Sm,
                                    None,
                                )
                                .on_click(move |_, _, cx| {
                                    let (c_cnt, r_cnt) = {
                                        let st = st_slice.borrow();
                                        (st.slice_cols.max(1), st.slice_rows.max(1))
                                    };
                                    eng_slice.borrow().asset_editor_action(
                                        handle,
                                        "auto_slice_grid",
                                        &json!({ "cols": c_cnt, "rows": r_cnt }),
                                    );
                                    cx.refresh_windows();
                                }),
                            )
                            .child(
                                ui_button(
                                    "ss-add-btn",
                                    "+ Add Sprite",
                                    ButtonVariant::Secondary,
                                    ButtonSize::Sm,
                                    None,
                                )
                                .on_click(move |_, _, cx| {
                                    let mut next = sprites_add.clone();
                                    next.push(SpriteRect {
                                        uv0: [0.0, 0.0],
                                        uv1: [0.25, 0.25],
                                    });
                                    apply_asset_patch(
                                        &eng_add,
                                        handle,
                                        json!({ "sprites": serialize_sprites(&next) }),
                                        cx,
                                    );
                                }),
                            ),
                    )
                    .into_any_element(),
            ))
            .child(selected_card)
            // List of sprites defined by the sheet.
            .child(ae_card(
                "ss-list",
                "Sprites",
                Icon::Layers,
                ACCENT_ANIMATION,
                div()
                    .flex()
                    .flex_col()
                    .gap_1()
                    .children(if sprites.is_empty() {
                        vec![
                            div()
                                .text_size(font_xs())
                                .text_color(c(TEXT_MUTED))
                                .child("No sprites defined yet.")
                                .into_any_element(),
                        ]
                    } else {
                        vec![strip_list.into_any_element()]
                    })
                    .into_any_element(),
            )),
    ));

    let atlas_area = div()
        .flex_1()
        .min_w_0()
        .h_full()
        .flex()
        .flex_col()
        .bg(c(BG))
        .child(
            crate::ui::panel_layout::canvas_header()
                .child(
                    div()
                        .flex()
                        .items_center()
                        .gap_2()
                        .child(ui_badge(format!("{tex_w}x{tex_ht}"), None))
                        .child(ui_badge(format!("{:.0}%", zoom * 100.0), None)),
                )
                .child(
                    ui_button(
                        "ss-reset-view",
                        "Reset View",
                        ButtonVariant::Ghost,
                        ButtonSize::Xs,
                        None,
                    )
                    .on_click(move |_, _, cx| {
                        let mut st = st_reset.borrow_mut();
                        st.zoom = 1.0;
                        st.pan = [0.0, 0.0];
                        cx.refresh_windows();
                    }),
                ),
        )
        .child(
            div()
                .id("ss-uv-canvas")
                .flex_1()
                .min_h_0()
                .relative()
                .overflow_hidden()
                .on_mouse_down(MouseButton::Left, move |ev: &MouseDownEvent, _, cx| {
                    let mut st = st_down_l.borrow_mut();
                    let bounds = st.canvas_bounds;
                    let (ox, oy, side) = atlas_rect_in_bounds(bounds, st.zoom, st.pan);
                    let uv = pos_to_uv(ev.position, bounds, st.zoom, st.pan);

                    if let Some(sel) = st.selected_idx.filter(|&i| i < sprites_down.len()) {
                        let hs = handle_uvs(sprites_down[sel].uv0, sprites_down[sel].uv1);
                        for (h_idx, huv) in hs.iter().enumerate() {
                            let p = uv_to_screen(*huv, ox, oy, side);
                            if (f32::from(ev.position.x) - f32::from(p.x)).abs() <= 7.0
                                && (f32::from(ev.position.y) - f32::from(p.y)).abs() <= 7.0
                            {
                                st.drag_mode = SpriteDragMode::ResizeHandle(sel, h_idx as u8);
                                st.drag_start_uv = uv;
                                st.drag_curr_uv = uv;
                                st.drag_orig_uv0 = sprites_down[sel].uv0;
                                st.drag_orig_uv1 = sprites_down[sel].uv1;
                                cx.refresh_windows();
                                return;
                            }
                        }
                    }

                    if let Some((idx, sp)) =
                        sprites_down.iter().enumerate().rev().find(|(_, sp)| {
                            uv[0] >= sp.uv0[0].min(sp.uv1[0])
                                && uv[0] <= sp.uv0[0].max(sp.uv1[0])
                                && uv[1] >= sp.uv0[1].min(sp.uv1[1])
                                && uv[1] <= sp.uv0[1].max(sp.uv1[1])
                        })
                    {
                        st.selected_idx = Some(idx);
                        st.drag_mode = SpriteDragMode::MoveSprite(idx);
                        st.drag_start_uv = uv;
                        st.drag_curr_uv = uv;
                        st.drag_orig_uv0 = sp.uv0;
                        st.drag_orig_uv1 = sp.uv1;
                    } else {
                        let snapped = snap_uv(uv, &st);
                        st.drag_mode = SpriteDragMode::CreateMarquee;
                        st.drag_start_uv = snapped;
                        st.drag_curr_uv = snapped;
                    }
                    cx.refresh_windows();
                })
                .on_mouse_down(MouseButton::Right, move |ev: &MouseDownEvent, _, _| {
                    let mut st = st_down_r.borrow_mut();
                    st.drag_mode = SpriteDragMode::Pan;
                    st.last_pan_pos = ev.position;
                })
                .on_mouse_move(move |ev: &MouseMoveEvent, _, cx| {
                    let mut st = st_move.borrow_mut();
                    match st.drag_mode {
                        SpriteDragMode::None => return,
                        SpriteDragMode::Pan => {
                            let dx = f32::from(ev.position.x - st.last_pan_pos.x);
                            let dy = f32::from(ev.position.y - st.last_pan_pos.y);
                            st.last_pan_pos = ev.position;
                            st.pan[0] += dx;
                            st.pan[1] += dy;
                        }
                        _ => {
                            let uv = pos_to_uv(ev.position, st.canvas_bounds, st.zoom, st.pan);
                            st.drag_curr_uv = snap_uv(uv, &st);
                        }
                    }
                    cx.refresh_windows();
                })
                .on_mouse_up(MouseButton::Left, move |_: &MouseUpEvent, _, cx| {
                    let (mode, start, curr, orig0, orig1, snap, gcols, grows) = {
                        let mut st = st_up_l.borrow_mut();
                        let res = (
                            st.drag_mode,
                            st.drag_start_uv,
                            st.drag_curr_uv,
                            st.drag_orig_uv0,
                            st.drag_orig_uv1,
                            st.grid_snap,
                            st.grid_cols.max(1) as f32,
                            st.grid_rows.max(1) as f32,
                        );
                        st.drag_mode = SpriteDragMode::None;
                        res
                    };
                    let _ = (snap, gcols, grows);
                    match mode {
                        SpriteDragMode::CreateMarquee => {
                            let uv0 = [start[0].min(curr[0]), start[1].min(curr[1])];
                            let uv1 = [start[0].max(curr[0]), start[1].max(curr[1])];
                            if (uv1[0] - uv0[0]).abs() > 0.01 && (uv1[1] - uv0[1]).abs() > 0.01 {
                                let mut next = sprites_up.clone();
                                let new_idx = next.len();
                                next.push(SpriteRect { uv0, uv1 });
                                st_up_l.borrow_mut().selected_idx = Some(new_idx);
                                apply_asset_patch(
                                    &eng_up,
                                    handle,
                                    json!({ "sprites": serialize_sprites(&next) }),
                                    cx,
                                );
                            }
                        }
                        SpriteDragMode::MoveSprite(idx) if idx < sprites_up.len() => {
                            let dx = curr[0] - start[0];
                            let dy = curr[1] - start[1];
                            if dx.abs() > 0.002 || dy.abs() > 0.002 {
                                let mut next = sprites_up.clone();
                                next[idx].uv0 = [
                                    (orig0[0] + dx).clamp(0.0, 1.0),
                                    (orig0[1] + dy).clamp(0.0, 1.0),
                                ];
                                next[idx].uv1 = [
                                    (orig1[0] + dx).clamp(0.0, 1.0),
                                    (orig1[1] + dy).clamp(0.0, 1.0),
                                ];
                                apply_asset_patch(
                                    &eng_up,
                                    handle,
                                    json!({ "sprites": serialize_sprites(&next) }),
                                    cx,
                                );
                            }
                        }
                        SpriteDragMode::ResizeHandle(idx, h_idx) if idx < sprites_up.len() => {
                            let mut next = sprites_up.clone();
                            let (mut u0, mut u1) = (orig0, orig1);
                            match h_idx {
                                0 => {
                                    u0[0] = curr[0];
                                    u0[1] = curr[1];
                                }
                                1 => {
                                    u0[1] = curr[1];
                                }
                                2 => {
                                    u1[0] = curr[0];
                                    u0[1] = curr[1];
                                }
                                3 => {
                                    u1[0] = curr[0];
                                }
                                4 => {
                                    u1[0] = curr[0];
                                    u1[1] = curr[1];
                                }
                                5 => {
                                    u1[1] = curr[1];
                                }
                                6 => {
                                    u0[0] = curr[0];
                                    u1[1] = curr[1];
                                }
                                _ => {
                                    u0[0] = curr[0];
                                }
                            }
                            next[idx].uv0 = [u0[0].min(u1[0]), u0[1].min(u1[1])];
                            next[idx].uv1 = [u0[0].max(u1[0]), u0[1].max(u1[1])];
                            apply_asset_patch(
                                &eng_up,
                                handle,
                                json!({ "sprites": serialize_sprites(&next) }),
                                cx,
                            );
                        }
                        _ => {}
                    }
                })
                .on_mouse_up(MouseButton::Right, move |_: &MouseUpEvent, _, _| {
                    st_up_r.borrow_mut().drag_mode = SpriteDragMode::None;
                })
                .on_scroll(move |ev: &ScrollEvent, _, cx| {
                    let dy = f32::from(ev.delta.pixel_delta(px(20.0)).y);
                    if dy.abs() < 1e-4 {
                        return;
                    }
                    let mut st = st_scroll.borrow_mut();
                    let factor = if dy > 0.0 { 1.12 } else { 0.89 };
                    let new_zoom = (st.zoom * factor).clamp(0.25, 6.0);
                    if (new_zoom - st.zoom).abs() > 1e-6 {
                        let bounds = st.canvas_bounds;
                        let w = f32::from(bounds.size.width).max(1.0);
                        let h = f32::from(bounds.size.height).max(1.0);
                        let (ox_old, oy_old, side_old) =
                            atlas_rect_in_bounds(bounds, st.zoom, st.pan);
                        let rel_x = (f32::from(ev.position.x) - ox_old) / side_old.max(1.0);
                        let rel_y = (f32::from(ev.position.y) - oy_old) / side_old.max(1.0);
                        let side_new = (w.min(h) - 48.0).max(120.0) * new_zoom;
                        let ox_new = f32::from(ev.position.x) - rel_x * side_new;
                        let oy_new = f32::from(ev.position.y) - rel_y * side_new;
                        st.pan[0] = ox_new - f32::from(bounds.origin.x) - (w - side_new) * 0.5;
                        st.pan[1] = oy_new - f32::from(bounds.origin.y) - (h - side_new) * 0.5;
                        st.zoom = new_zoom;
                    }
                    cx.refresh_windows();
                })
                .child(
                    canvas(
                        move |bounds, _, _| {
                            st_canvas.borrow_mut().canvas_bounds = bounds;
                        },
                        move |bounds, _, window, _cx| {
                            let st = st_paint.borrow();
                            let (ox, oy, side) = atlas_rect_in_bounds(bounds, st.zoom, st.pan);
                            let atlas_bounds = Bounds::new(
                                Point::new(px(ox), px(oy)),
                                gpui::size(px(side), px(side)),
                            );
                            window.paint_quad(gpui::fill(atlas_bounds, c(PANEL_BG)));

                            // Checkerboard cells
                            let cells = 12usize;
                            let cell_sz = side / cells as f32;
                            for r in 0..cells {
                                for col_i in 0..cells {
                                    if (r + col_i) % 2 == 1 {
                                        let cb = Bounds::new(
                                            Point::new(
                                                px(ox + col_i as f32 * cell_sz),
                                                px(oy + r as f32 * cell_sz),
                                            ),
                                            gpui::size(px(cell_sz), px(cell_sz)),
                                        );
                                        window.paint_quad(gpui::fill(cb, c_alpha(0xffffff, 0x0a)));
                                    }
                                }
                            }

                            // Slice grid guide lines
                            let gc = st.grid_cols.max(1) as usize;
                            let gr = st.grid_rows.max(1) as usize;
                            for i in 1..gc {
                                let x = ox + side * (i as f32 / gc as f32);
                                window.paint_quad(gpui::fill(
                                    Bounds::new(
                                        Point::new(px(x), px(oy)),
                                        gpui::size(px(1.0), px(side)),
                                    ),
                                    c_alpha(0xffffff, 0x1a),
                                ));
                            }
                            for i in 1..gr {
                                let y = oy + side * (i as f32 / gr as f32);
                                window.paint_quad(gpui::fill(
                                    Bounds::new(
                                        Point::new(px(ox), px(y)),
                                        gpui::size(px(side), px(1.0)),
                                    ),
                                    c_alpha(0xffffff, 0x1a),
                                ));
                            }

                            // Atlas outer border
                            window.paint_quad(gpui::outline(
                                atlas_bounds,
                                c(BORDER_SUBTLE),
                                gpui::BorderStyle::Solid,
                            ));

                            // Draw existing sprites (plus live drag preview)
                            for (idx, sp) in sprites_canvas.iter().enumerate() {
                                let is_sel = st.selected_idx == Some(idx);
                                let mut uv0 = sp.uv0;
                                let mut uv1 = sp.uv1;
                                match st.drag_mode {
                                    SpriteDragMode::MoveSprite(m_i) if m_i == idx => {
                                        let dx = st.drag_curr_uv[0] - st.drag_start_uv[0];
                                        let dy = st.drag_curr_uv[1] - st.drag_start_uv[1];
                                        uv0 = [
                                            (uv0[0] + dx).clamp(0.0, 1.0),
                                            (uv0[1] + dy).clamp(0.0, 1.0),
                                        ];
                                        uv1 = [
                                            (uv1[0] + dx).clamp(0.0, 1.0),
                                            (uv1[1] + dy).clamp(0.0, 1.0),
                                        ];
                                    }
                                    SpriteDragMode::ResizeHandle(r_i, h_idx) if r_i == idx => {
                                        match h_idx {
                                            0 => {
                                                uv0 = st.drag_curr_uv;
                                            }
                                            1 => {
                                                uv0[1] = st.drag_curr_uv[1];
                                            }
                                            2 => {
                                                uv1[0] = st.drag_curr_uv[0];
                                                uv0[1] = st.drag_curr_uv[1];
                                            }
                                            3 => {
                                                uv1[0] = st.drag_curr_uv[0];
                                            }
                                            4 => {
                                                uv1 = st.drag_curr_uv;
                                            }
                                            5 => {
                                                uv1[1] = st.drag_curr_uv[1];
                                            }
                                            6 => {
                                                uv0[0] = st.drag_curr_uv[0];
                                                uv1[1] = st.drag_curr_uv[1];
                                            }
                                            _ => {
                                                uv0[0] = st.drag_curr_uv[0];
                                            }
                                        }
                                    }
                                    _ => {}
                                }
                                let x0 = ox + uv0[0].min(uv1[0]) * side;
                                let y0 = oy + uv0[1].min(uv1[1]) * side;
                                let w = (uv1[0] - uv0[0]).abs() * side;
                                let h = (uv1[1] - uv0[1]).abs() * side;
                                let sb = Bounds::new(
                                    Point::new(px(x0), px(y0)),
                                    gpui::size(px(w.max(2.0)), px(h.max(2.0))),
                                );
                                window.paint_quad(gpui::fill(
                                    sb,
                                    c_alpha(
                                        if is_sel {
                                            ACCENT_PREFAB
                                        } else {
                                            ACCENT_ANIMATION
                                        },
                                        if is_sel { 0x30 } else { 0x14 },
                                    ),
                                ));
                                window.paint_quad(gpui::outline(
                                    sb,
                                    c(if is_sel { ACCENT_PREFAB } else { 0x94a3b8 }),
                                    gpui::BorderStyle::Solid,
                                ));
                                if is_sel {
                                    for huv in handle_uvs(uv0, uv1) {
                                        let p = uv_to_screen(huv, ox, oy, side);
                                        let hb = Bounds::new(
                                            Point::new(p.x - px(4.0), p.y - px(4.0)),
                                            gpui::size(px(8.0), px(8.0)),
                                        );
                                        window.paint_quad(gpui::fill(hb, c(ACCENT_PREFAB)));
                                    }
                                }
                            }

                            if st.drag_mode == SpriteDragMode::CreateMarquee {
                                let x0 = ox + st.drag_start_uv[0].min(st.drag_curr_uv[0]) * side;
                                let y0 = oy + st.drag_start_uv[1].min(st.drag_curr_uv[1]) * side;
                                let w = (st.drag_curr_uv[0] - st.drag_start_uv[0]).abs() * side;
                                let h = (st.drag_curr_uv[1] - st.drag_start_uv[1]).abs() * side;
                                let mb = Bounds::new(
                                    Point::new(px(x0), px(y0)),
                                    gpui::size(px(w), px(h)),
                                );
                                window.paint_quad(gpui::fill(mb, c_alpha(ACCENT_PREFAB, 0x38)));
                                window.paint_quad(gpui::outline(
                                    mb,
                                    c(ACCENT_PREFAB),
                                    gpui::BorderStyle::Solid,
                                ));
                            }
                        },
                    )
                    .size_full(),
                ),
        );

    let _ = cx;
    match part {
        AssetEditorPart::Canvas => atlas_area.into_any_element(),
        AssetEditorPart::Inspector => right_col.into_any_element(),
    }
}
