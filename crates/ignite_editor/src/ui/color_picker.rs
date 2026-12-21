#![allow(dead_code)]

//! Color picker state, popover UI, and RGB/HSV conversion helpers.

use std::rc::Rc;

use gpui::{
    AnyElement, App, Bounds, Context, IntoElement, MouseButton, MouseDownEvent, MouseMoveEvent,
    MouseUpEvent, ParentElement, Pixels, Point, Styled, Window, canvas, checkerboard, div, hsla,
    linear_color_stop, linear_gradient, prelude::*, px,
};

use crate::ui::theme::{
    BORDER, BORDER_STRONG, FONT_MONO, FONT_UI, HEADER_BG, INPUT_BG, POPOVER_BG, RADIUS_FULL,
    RADIUS_MD, RADIUS_SM, RADIUS_XS, TEXT, TEXT_MUTED, TEXT_SECONDARY, c, font_xs, shadow_popover,
};

/// Marker state for creating a color-picker entity in GPUI.
pub struct ColorPickerState;

/// Stateful RGBA picker popover that reports changes to its owner.
pub struct ColorPickerPopover {
    pub hue: f32,   // 0..360
    pub sat: f32,   // 0..1
    pub val: f32,   // 0..1
    pub alpha: f32, // 0..1
    pub with_alpha: bool,
    sv_bounds: Bounds<Pixels>,
    hue_bounds: Bounds<Pixels>,
    alpha_bounds: Bounds<Pixels>,
    dragging: Option<DragTarget>,
    on_change: Rc<dyn Fn([f32; 4], &mut App)>,
}

#[derive(Clone, Copy, PartialEq, Eq)]
enum DragTarget {
    Sv,
    Hue,
    Alpha,
}

impl ColorPickerPopover {
    /// Creates a picker initialized to `initial` and optionally exposes alpha.
    pub fn new(
        initial: [f32; 4],
        with_alpha: bool,
        on_change: Rc<dyn Fn([f32; 4], &mut App)>,
        _cx: &mut Context<Self>,
    ) -> Self {
        let (h, s, v) = rgb_to_hsv(initial[0], initial[1], initial[2]);
        Self {
            hue: h,
            sat: s,
            val: v,
            alpha: initial[3].clamp(0.0, 1.0),
            with_alpha,
            sv_bounds: Bounds::default(),
            hue_bounds: Bounds::default(),
            alpha_bounds: Bounds::default(),
            dragging: None,
            on_change,
        }
    }

    /// Returns the current color as normalized red, green, blue, and alpha channels.
    pub fn rgba(&self) -> [f32; 4] {
        let (r, g, b) = hsv_to_rgb(self.hue, self.sat, self.val);
        [r, g, b, self.alpha]
    }

    /// Reports whether the user is actively dragging one of the picker controls.
    pub fn is_dragging(&self) -> bool {
        self.dragging.is_some()
    }

    /// Continues an active drag from an outer backdrop mouse-move event.
    pub fn drag_to(&mut self, pos: Point<Pixels>, cx: &mut Context<Self>) {
        if let Some(target) = self.dragging {
            self.update_from_point(target, pos, cx);
        }
    }

    /// Ends any active drag (called on mouse-up inside or outside the popover).
    pub fn end_drag(&mut self) {
        self.dragging = None;
    }

    fn emit(&self, cx: &mut Context<Self>) {
        (self.on_change)(self.rgba(), cx);
        cx.notify();
        // `overlay.rs` embeds `render_popover` directly inside `OverlayLayerView`
        // rather than as a child entity view, so we must notify the overlay layer
        // explicitly or the knobs/gradients stay visually frozen while dragging.
        crate::ui::overlay::notify_overlay_views(cx);
    }

    fn update_from_point(
        &mut self,
        target: DragTarget,
        pos: Point<Pixels>,
        cx: &mut Context<Self>,
    ) {
        match target {
            DragTarget::Sv => {
                let w = f32::from(self.sv_bounds.size.width).max(1.0);
                let h = f32::from(self.sv_bounds.size.height).max(1.0);
                self.sat = ((f32::from(pos.x - self.sv_bounds.origin.x)) / w).clamp(0.0, 1.0);
                self.val = (1.0 - (f32::from(pos.y - self.sv_bounds.origin.y)) / h).clamp(0.0, 1.0);
            }
            DragTarget::Hue => {
                let w = f32::from(self.hue_bounds.size.width).max(1.0);
                self.hue =
                    (((f32::from(pos.x - self.hue_bounds.origin.x)) / w).clamp(0.0, 1.0)) * 360.0;
            }
            DragTarget::Alpha => {
                let w = f32::from(self.alpha_bounds.size.width).max(1.0);
                self.alpha = ((f32::from(pos.x - self.alpha_bounds.origin.x)) / w).clamp(0.0, 1.0);
            }
        }
        self.emit(cx);
    }

    /// Renders the hue, saturation/value, and optional alpha controls.
    pub fn render_popover(&mut self, _window: &mut Window, cx: &mut Context<Self>) -> AnyElement {
        let [r, g, b, a] = self.rgba();
        let r8 = (r.clamp(0.0, 1.0) * 255.0).round() as u8;
        let g8 = (g.clamp(0.0, 1.0) * 255.0).round() as u8;
        let b8 = (b.clamp(0.0, 1.0) * 255.0).round() as u8;
        let hex_str = format!("#{r8:02X}{g8:02X}{b8:02X}");

        let (hr, hg, hb) = hsv_to_rgb(self.hue, 1.0, 1.0);
        let pure_hue_u32 =
            ((hr * 255.0) as u32) << 16 | ((hg * 255.0) as u32) << 8 | ((hb * 255.0) as u32);
        let current_rgba_u32 =
            ((r8 as u32) << 24) | ((g8 as u32) << 16) | ((b8 as u32) << 8) | ((a * 255.0) as u32);

        let sv_tracker = canvas(|_, _, _| {}, {
            let view = cx.entity().downgrade();
            move |bounds, _, _, cx| {
                let _ = view.update(cx, |this, _| this.sv_bounds = bounds);
            }
        })
        .absolute()
        .size_full();

        let hue_tracker = canvas(|_, _, _| {}, {
            let view = cx.entity().downgrade();
            move |bounds, _, _, cx| {
                let _ = view.update(cx, |this, _| this.hue_bounds = bounds);
            }
        })
        .absolute()
        .size_full();

        let alpha_tracker = canvas(|_, _, _| {}, {
            let view = cx.entity().downgrade();
            move |bounds, _, _, cx| {
                let _ = view.update(cx, |this, _| this.alpha_bounds = bounds);
            }
        })
        .absolute()
        .size_full();

        let sv_knob_x = (self.sat * 212.0 - 6.0).clamp(0.0, 200.0);
        let sv_knob_y = ((1.0 - self.val) * 130.0 - 6.0).clamp(0.0, 118.0);
        let hue_knob_x = ((self.hue / 360.0) * 212.0 - 5.0).clamp(0.0, 202.0);
        let alpha_knob_x = (self.alpha * 212.0 - 5.0).clamp(0.0, 202.0);

        let swatches: [u32; 8] = [
            0xffffff, 0xa1a1aa, 0xef4444, 0xf97316, 0xf59e0b, 0x22c55e, 0x38bdf8, 0xc084fc,
        ];

        div()
            .id("color-picker-card")
            .w(px(236.0))
            .p_3()
            .rounded(px(RADIUS_MD))
            .bg(c(POPOVER_BG))
            .border_1()
            .border_color(c(BORDER))
            .shadow(shadow_popover())
            .flex()
            .flex_col()
            .gap_2p5()
            .font_family(FONT_UI)
            .on_mouse_move(cx.listener(|this, ev: &MouseMoveEvent, _, cx| {
                if this.dragging.is_some() {
                    if ev.pressed_button != Some(MouseButton::Left) {
                        this.dragging = None;
                        return;
                    }
                    if let Some(t) = this.dragging {
                        this.update_from_point(t, ev.position, cx);
                    }
                }
            }))
            .on_mouse_up(
                MouseButton::Left,
                cx.listener(|this, _: &MouseUpEvent, _, _| {
                    this.dragging = None;
                }),
            )
            // Saturation/Value square using smooth GPU linear gradients
            .child(
                div()
                    .id("cp-sv-square")
                    .relative()
                    .w(px(212.0))
                    .h(px(130.0))
                    .rounded(px(RADIUS_SM))
                    .overflow_hidden()
                    .border_1()
                    .border_color(c(BORDER_STRONG))
                    .cursor_crosshair()
                    .bg(c(pure_hue_u32))
                    .on_mouse_down(
                        MouseButton::Left,
                        cx.listener(|this, ev: &MouseDownEvent, _, cx| {
                            cx.stop_propagation();
                            this.dragging = Some(DragTarget::Sv);
                            this.update_from_point(DragTarget::Sv, ev.position, cx);
                        }),
                    )
                    .child(sv_tracker)
                    // Smooth horizontal white -> transparent gradient
                    .child(
                        div().absolute().inset_0().bg(linear_gradient(
                            90.0,
                            linear_color_stop(hsla(0.0, 0.0, 1.0, 1.0), 0.0),
                            linear_color_stop(hsla(0.0, 0.0, 1.0, 0.0), 1.0),
                        )),
                    )
                    // Smooth vertical transparent -> black gradient
                    .child(
                        div().absolute().inset_0().bg(linear_gradient(
                            180.0,
                            linear_color_stop(hsla(0.0, 0.0, 0.0, 0.0), 0.0),
                            linear_color_stop(hsla(0.0, 0.0, 0.0, 1.0), 1.0),
                        )),
                    )
                    .child(
                        div()
                            .absolute()
                            .left(px(sv_knob_x))
                            .top(px(sv_knob_y))
                            .w(px(12.0))
                            .h(px(12.0))
                            .rounded(px(RADIUS_FULL))
                            .border_2()
                            .border_color(c(TEXT))
                            .bg(gpui::rgba(current_rgba_u32 | 0xff)),
                    ),
            )
            // Hue bar (6 seamless 60-degree linear-gradient spans)
            .child(
                div()
                    .id("cp-hue-bar")
                    .relative()
                    .w(px(212.0))
                    .h(px(12.0))
                    .rounded(px(RADIUS_FULL))
                    .overflow_hidden()
                    .border_1()
                    .border_color(c(BORDER))
                    .cursor_pointer()
                    .flex()
                    .flex_row()
                    .on_mouse_down(
                        MouseButton::Left,
                        cx.listener(|this, ev: &MouseDownEvent, _, cx| {
                            cx.stop_propagation();
                            this.dragging = Some(DragTarget::Hue);
                            this.update_from_point(DragTarget::Hue, ev.position, cx);
                        }),
                    )
                    .child(hue_tracker)
                    .children((0..6).map(|i| {
                        let h0 = i as f32 / 6.0;
                        let h1 = (i + 1) as f32 / 6.0;
                        div().flex_1().h_full().bg(linear_gradient(
                            90.0,
                            linear_color_stop(hsla(h0, 1.0, 0.5, 1.0), 0.0),
                            linear_color_stop(hsla(h1, 1.0, 0.5, 1.0), 1.0),
                        ))
                    }))
                    .child(
                        div()
                            .absolute()
                            .left(px(hue_knob_x))
                            .top(px(1.0))
                            .w(px(10.0))
                            .h(px(10.0))
                            .rounded(px(RADIUS_FULL))
                            .bg(c(TEXT))
                            .border_1()
                            .border_color(c(HEADER_BG)),
                    ),
            )
            // Alpha bar (smooth transparent -> solid color over checkerboard)
            .when(self.with_alpha, |d| {
                let rgb_zero = ((r8 as u32) << 24) | ((g8 as u32) << 16) | ((b8 as u32) << 8);
                let rgb_full = rgb_zero | 0xff;
                d.child(
                    div()
                        .id("cp-alpha-bar")
                        .relative()
                        .w(px(212.0))
                        .h(px(12.0))
                        .rounded(px(RADIUS_FULL))
                        .overflow_hidden()
                        .bg(c(INPUT_BG))
                        .border_1()
                        .border_color(c(BORDER))
                        .cursor_pointer()
                        .on_mouse_down(
                            MouseButton::Left,
                            cx.listener(|this, ev: &MouseDownEvent, _, cx| {
                                cx.stop_propagation();
                                this.dragging = Some(DragTarget::Alpha);
                                this.update_from_point(DragTarget::Alpha, ev.position, cx);
                            }),
                        )
                        .child(alpha_tracker)
                        .child(
                            div()
                                .absolute()
                                .inset_0()
                                .bg(checkerboard(hsla(0.0, 0.0, 0.28, 1.0), 4.0)),
                        )
                        .child(div().absolute().inset_0().bg(linear_gradient(
                            90.0,
                            linear_color_stop(gpui::rgba(rgb_zero), 0.0),
                            linear_color_stop(gpui::rgba(rgb_full), 1.0),
                        )))
                        .child(
                            div()
                                .absolute()
                                .left(px(alpha_knob_x))
                                .top(px(1.0))
                                .w(px(10.0))
                                .h(px(10.0))
                                .rounded(px(RADIUS_FULL))
                                .bg(c(TEXT))
                                .border_1()
                                .border_color(c(HEADER_BG)),
                        ),
                )
            })
            // Readout row
            .child(
                div()
                    .flex()
                    .items_center()
                    .justify_between()
                    .gap_2()
                    .child(
                        div()
                            .w(px(28.0))
                            .h(px(22.0))
                            .rounded(px(RADIUS_SM))
                            .border_1()
                            .border_color(c(BORDER_STRONG))
                            .bg(gpui::rgba(current_rgba_u32)),
                    )
                    .child(
                        div()
                            .flex_1()
                            .h(px(22.0))
                            .px_2()
                            .rounded(px(RADIUS_SM))
                            .bg(c(INPUT_BG))
                            .border_1()
                            .border_color(c(BORDER))
                            .flex()
                            .items_center()
                            .justify_between()
                            .font_family(FONT_MONO)
                            .text_size(font_xs())
                            .text_color(c(TEXT_SECONDARY))
                            .child(hex_str)
                            .child(
                                div()
                                    .text_color(c(TEXT_MUTED))
                                    .child(format!("{}%", (a * 100.0).round() as i32)),
                            ),
                    ),
            )
            // Quick swatches
            .child(
                div()
                    .flex()
                    .items_center()
                    .justify_between()
                    .gap_1()
                    .children(swatches.into_iter().enumerate().map(|(i, hex)| {
                        div()
                            .id(("cp-swatch", i))
                            .w(px(20.0))
                            .h(px(16.0))
                            .rounded(px(RADIUS_XS))
                            .bg(c(hex))
                            .border_1()
                            .border_color(c(BORDER_STRONG))
                            .cursor_pointer()
                            .on_click(cx.listener(move |this, _, _, cx| {
                                let sr = ((hex >> 16) & 0xff) as f32 / 255.0;
                                let sg = ((hex >> 8) & 0xff) as f32 / 255.0;
                                let sb = (hex & 0xff) as f32 / 255.0;
                                let (h, s, v) = rgb_to_hsv(sr, sg, sb);
                                this.hue = h;
                                this.sat = s;
                                this.val = v;
                                this.emit(cx);
                            }))
                    })),
            )
            .into_any_element()
    }
}

/// Converts normalized RGB channels to hue, saturation, and value.
pub fn rgb_to_hsv(r: f32, g: f32, b: f32) -> (f32, f32, f32) {
    let max = r.max(g).max(b);
    let min = r.min(g).min(b);
    let d = max - min;
    let h = if d < 1e-6 {
        0.0
    } else if (max - r).abs() < 1e-6 {
        60.0 * (((g - b) / d) % 6.0)
    } else if (max - g).abs() < 1e-6 {
        60.0 * (((b - r) / d) + 2.0)
    } else {
        60.0 * (((r - g) / d) + 4.0)
    };
    let h = if h < 0.0 { h + 360.0 } else { h };
    let s = if max < 1e-6 { 0.0 } else { d / max };
    (h, s, max)
}

/// Converts hue, saturation, and value to normalized RGB channels.
pub fn hsv_to_rgb(h: f32, s: f32, v: f32) -> (f32, f32, f32) {
    let c = v * s;
    let x = c * (1.0 - (((h / 60.0) % 2.0) - 1.0).abs());
    let m = v - c;
    let (r, g, b) = if h < 60.0 {
        (c, x, 0.0)
    } else if h < 120.0 {
        (x, c, 0.0)
    } else if h < 180.0 {
        (0.0, c, x)
    } else if h < 240.0 {
        (0.0, x, c)
    } else if h < 300.0 {
        (x, 0.0, c)
    } else {
        (c, 0.0, x)
    };
    (r + m, g + m, b + m)
}
