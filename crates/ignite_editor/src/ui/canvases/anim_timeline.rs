#![allow(dead_code)]

//! Timeline canvas primitives for animation keyframes and playback position.

use std::cell::RefCell;
use std::rc::Rc;

use gpui::{
    AnyElement, App, Bounds, ElementId, InteractiveElement, MouseButton, MouseDownEvent,
    MouseMoveEvent, MouseUpEvent, ParentElement, PathBuilder, Pixels, Point, Styled, canvas, div,
    prelude::*, px,
};

use crate::ui::controls::{ButtonSize, ButtonVariant, ui_badge, ui_button};
use crate::ui::icons::{Icon, lucide_icon};
use crate::ui::theme::{
    ACCENT_ANIMATION, ACCENT_AUDIO, ACCENT_PREFAB, BG, BORDER_SUBTLE, PANEL_BG, RADIUS_SM, SURFACE,
    TEXT_MUTED, TEXT_SECONDARY, c, c_alpha, font_xs,
};

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
/// Kind of time marker drawn on the animation timeline.
pub enum TimelineMarkerKind {
    EventDiamond,
    NotifyCircle,
}

#[derive(Clone, Debug)]
/// Labeled marker positioned at a timeline time.
pub struct TimelineMarker {
    pub index: usize,
    pub time: f32,
    pub label: String,
    pub kind: TimelineMarkerKind,
    pub has_audio: bool,
}

#[derive(Clone, Copy, PartialEq, Eq)]
/// Pointer interaction currently active on the timeline.
pub enum TimelineDrag {
    None,
    ScrubPlayhead,
    DragMarker(usize),
}

#[derive(Default)]
/// Selection, playhead, and pointer state for an animation timeline.
pub struct AnimTimelineState {
    pub bounds: Bounds<Pixels>,
    pub drag: TimelineDrag,
    pub drag_time: f32,
    pub selected_marker: Option<usize>,
}

impl Default for TimelineDrag {
    fn default() -> Self {
        TimelineDrag::None
    }
}

/// Callbacks for timeline selection, scrubbing, and playback actions.
pub struct AnimTimelineCallbacks {
    pub on_scrub: Rc<dyn Fn(f32, &mut App)>,
    pub on_toggle_play: Rc<dyn Fn(&mut App)>,
    pub on_stop: Rc<dyn Fn(&mut App)>,
    pub on_toggle_loop: Rc<dyn Fn(&mut App)>,
    pub on_step_speed: Rc<dyn Fn(f32, &mut App)>,
    pub on_select_marker: Rc<dyn Fn(usize, &mut App)>,
    pub on_move_marker: Rc<dyn Fn(usize, f32, &mut App)>,
}

/// Renders a timeline with markers, selection, and an interactive playhead.
pub fn render_anim_timeline(
    id_prefix: &'static str,
    current_time: f32,
    duration: f32,
    playing: bool,
    looping: bool,
    speed: f32,
    markers: Vec<TimelineMarker>,
    state: &Rc<RefCell<AnimTimelineState>>,
    callbacks: AnimTimelineCallbacks,
) -> AnyElement {
    let dur = duration.max(0.01);
    let st_canvas = state.clone();
    let st_paint = state.clone();
    let st_down = state.clone();
    let st_move = state.clone();
    let st_up = state.clone();

    let markers_down = markers.clone();
    let markers_paint = markers.clone();

    let cb_play = callbacks.on_toggle_play.clone();
    let cb_stop = callbacks.on_stop.clone();
    let cb_loop = callbacks.on_toggle_loop.clone();
    let cb_slower = callbacks.on_step_speed.clone();
    let cb_faster = callbacks.on_step_speed.clone();
    let cb_scrub_d = callbacks.on_scrub.clone();
    let cb_scrub_m = callbacks.on_scrub.clone();
    let cb_sel_m = callbacks.on_select_marker.clone();
    let cb_move_m = callbacks.on_move_marker.clone();

    let transport = div()
        .h(px(30.0))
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
                .gap_1()
                .child(
                    ui_button(
                        ElementId::Name(format!("{id_prefix}-play").into()),
                        if playing { "Pause" } else { "Play" },
                        if playing {
                            ButtonVariant::Primary
                        } else {
                            ButtonVariant::Secondary
                        },
                        ButtonSize::Xs,
                        None,
                    )
                    .on_click(move |_, _, cx| cb_play(cx)),
                )
                .child(
                    ui_button(
                        ElementId::Name(format!("{id_prefix}-stop").into()),
                        "Stop",
                        ButtonVariant::Ghost,
                        ButtonSize::Xs,
                        None,
                    )
                    .on_click(move |_, _, cx| cb_stop(cx)),
                )
                .child(
                    ui_button(
                        ElementId::Name(format!("{id_prefix}-loop").into()),
                        if looping { "Loop: On" } else { "Loop: Off" },
                        if looping {
                            ButtonVariant::Secondary
                        } else {
                            ButtonVariant::Ghost
                        },
                        ButtonSize::Xs,
                        None,
                    )
                    .on_click(move |_, _, cx| cb_loop(cx)),
                ),
        )
        .child(
            div()
                .flex()
                .items_center()
                .gap_1()
                .child(
                    ui_button(
                        ElementId::Name(format!("{id_prefix}-slow").into()),
                        "-Speed",
                        ButtonVariant::Ghost,
                        ButtonSize::Xs,
                        None,
                    )
                    .on_click(move |_, _, cx| cb_slower((speed - 0.25).clamp(0.1, 4.0), cx)),
                )
                .child(ui_badge(format!("{speed:.2}x"), None))
                .child(
                    ui_button(
                        ElementId::Name(format!("{id_prefix}-fast").into()),
                        "+Speed",
                        ButtonVariant::Ghost,
                        ButtonSize::Xs,
                        None,
                    )
                    .on_click(move |_, _, cx| cb_faster((speed + 0.25).clamp(0.1, 4.0), cx)),
                )
                .child(ui_badge(
                    format!("{current_time:.2}s / {dur:.2}s"),
                    Some(ACCENT_ANIMATION),
                )),
        );

    let x_to_time = move |x: Pixels, bounds: Bounds<Pixels>| -> f32 {
        let left = f32::from(bounds.origin.x) + 14.0;
        let w = (f32::from(bounds.size.width) - 28.0).max(1.0);
        let u = ((f32::from(x) - left) / w).clamp(0.0, 1.0);
        u * dur
    };

    div()
        .size_full()
        .min_h(px(120.0))
        .bg(c(BG))
        .border_t_1()
        .border_color(c(BORDER_SUBTLE))
        .flex()
        .flex_col()
        .child(transport)
        .child(
            div()
                .id(ElementId::Name(format!("{id_prefix}-track").into()))
                .flex_1()
                .min_h_0()
                .relative()
                .child(
                    div()
                        .absolute()
                        .left_2()
                        .top(px(6.0))
                        .flex()
                        .flex_col()
                        .gap_2()
                        .child(
                            div()
                                .text_size(font_xs())
                                .text_color(c(TEXT_MUTED))
                                .child("Ruler"),
                        )
                        .child(
                            div()
                                .text_size(font_xs())
                                .text_color(c(TEXT_SECONDARY))
                                .child("Events / Notifies"),
                        )
                        .child(
                            div()
                                .flex()
                                .items_center()
                                .gap_1()
                                .child(lucide_icon(Icon::Volume2, 10.0, ACCENT_AUDIO))
                                .child(
                                    div()
                                        .text_size(font_xs())
                                        .text_color(c(TEXT_MUTED))
                                        .child("Audio"),
                                ),
                        ),
                )
                .on_mouse_down(MouseButton::Left, move |ev: &MouseDownEvent, _, cx| {
                    let mut st = st_down.borrow_mut();
                    let bounds = st.bounds;
                    let left = f32::from(bounds.origin.x) + 14.0;
                    let w = (f32::from(bounds.size.width) - 28.0).max(1.0);
                    let my = f32::from(ev.position.y - bounds.origin.y);

                    // Hit test markers in events row (y between 26 and 66)
                    if (24.0..=68.0).contains(&my) {
                        for m in &markers_down {
                            let mx = left + (m.time / dur).clamp(0.0, 1.0) * w;
                            if (f32::from(ev.position.x) - mx).abs() <= 8.0 {
                                st.selected_marker = Some(m.index);
                                st.drag = TimelineDrag::DragMarker(m.index);
                                st.drag_time = m.time;
                                let idx = m.index;
                                drop(st);
                                cb_sel_m(idx, cx);
                                cx.refresh_windows();
                                return;
                            }
                        }
                    }

                    let t = x_to_time(ev.position.x, bounds);
                    st.drag = TimelineDrag::ScrubPlayhead;
                    st.drag_time = t;
                    drop(st);
                    cb_scrub_d(t, cx);
                    cx.refresh_windows();
                })
                .on_mouse_move(move |ev: &MouseMoveEvent, _, cx| {
                    let mut st = st_move.borrow_mut();
                    let bounds = st.bounds;
                    match st.drag {
                        TimelineDrag::ScrubPlayhead => {
                            let t = x_to_time(ev.position.x, bounds);
                            st.drag_time = t;
                            drop(st);
                            cb_scrub_m(t, cx);
                            cx.refresh_windows();
                        }
                        TimelineDrag::DragMarker(_) => {
                            st.drag_time = x_to_time(ev.position.x, bounds);
                            cx.refresh_windows();
                        }
                        TimelineDrag::None => {}
                    }
                })
                .on_mouse_up(MouseButton::Left, move |_: &MouseUpEvent, _, cx| {
                    let (drag, drag_time) = {
                        let mut st = st_up.borrow_mut();
                        let res = (st.drag, st.drag_time);
                        st.drag = TimelineDrag::None;
                        res
                    };
                    if let TimelineDrag::DragMarker(idx) = drag {
                        cb_move_m(idx, drag_time, cx);
                        cx.refresh_windows();
                    }
                })
                .child(
                    canvas(
                        move |bounds, _, _| {
                            st_canvas.borrow_mut().bounds = bounds;
                        },
                        move |bounds, _, window, _cx| {
                            let st = st_paint.borrow();
                            let left = f32::from(bounds.origin.x) + 14.0;
                            let top = f32::from(bounds.origin.y);
                            let w = (f32::from(bounds.size.width) - 28.0).max(1.0);
                            let h = f32::from(bounds.size.height);

                            // Lane strips
                            let event_lane = Bounds::new(
                                Point::new(px(left), px(top + 28.0)),
                                gpui::size(px(w), px(34.0)),
                            );
                            window.paint_quad(gpui::fill(event_lane, c(SURFACE)));
                            let audio_lane = Bounds::new(
                                Point::new(px(left), px(top + 66.0)),
                                gpui::size(px(w), px(26.0)),
                            );
                            window.paint_quad(gpui::fill(audio_lane, c_alpha(ACCENT_AUDIO, 0x10)));

                            // Ruler ticks (10 segments)
                            for i in 0..=10 {
                                let tx = left + w * (i as f32 / 10.0);
                                let tick_h = if i % 5 == 0 { 16.0 } else { 8.0 };
                                window.paint_quad(gpui::fill(
                                    Bounds::new(
                                        Point::new(px(tx), px(top + 24.0 - tick_h)),
                                        gpui::size(px(1.0), px(tick_h)),
                                    ),
                                    c_alpha(0xffffff, 0x35),
                                ));
                            }

                            // Markers
                            for m in &markers_paint {
                                let t = if st.drag == TimelineDrag::DragMarker(m.index) {
                                    st.drag_time
                                } else {
                                    m.time
                                };
                                let mx = left + (t / dur).clamp(0.0, 1.0) * w;
                                let my = top + 45.0;
                                let is_sel = st.selected_marker == Some(m.index);
                                let col = if is_sel {
                                    c(ACCENT_PREFAB)
                                } else {
                                    c(ACCENT_ANIMATION)
                                };

                                match m.kind {
                                    TimelineMarkerKind::EventDiamond => {
                                        let mut db = PathBuilder::fill();
                                        db.move_to(Point::new(px(mx), px(my - 7.0)));
                                        db.line_to(Point::new(px(mx + 7.0), px(my)));
                                        db.line_to(Point::new(px(mx), px(my + 7.0)));
                                        db.line_to(Point::new(px(mx - 7.0), px(my)));
                                        db.close();
                                        if let Ok(p) = db.build() {
                                            window.paint_path(p, col);
                                        }
                                    }
                                    TimelineMarkerKind::NotifyCircle => {
                                        let cb = Bounds::new(
                                            Point::new(px(mx - 5.5), px(my - 5.5)),
                                            gpui::size(px(11.0), px(11.0)),
                                        );
                                        window.paint_quad(gpui::fill(cb, col));
                                    }
                                }

                                if m.has_audio {
                                    window.paint_quad(gpui::fill(
                                        Bounds::new(
                                            Point::new(px(mx), px(top + 70.0)),
                                            gpui::size(px(18.0), px(18.0)),
                                        ),
                                        c(ACCENT_AUDIO),
                                    ));
                                }
                            }

                            // Playhead vertical line + head cap
                            let ph_t = if st.drag == TimelineDrag::ScrubPlayhead {
                                st.drag_time
                            } else {
                                current_time
                            };
                            let ph_x = left + (ph_t / dur).clamp(0.0, 1.0) * w;
                            window.paint_quad(gpui::fill(
                                Bounds::new(
                                    Point::new(px(ph_x - 1.0), px(top)),
                                    gpui::size(px(2.0), px(h)),
                                ),
                                c(ACCENT_PREFAB),
                            ));
                            window.paint_quad(gpui::fill(
                                Bounds::new(
                                    Point::new(px(ph_x - 5.0), px(top + 2.0)),
                                    gpui::size(px(10.0), px(RADIUS_SM + 4.0)),
                                ),
                                c(ACCENT_PREFAB),
                            ));
                        },
                    )
                    .size_full(),
                ),
        )
        .into_any_element()
}
