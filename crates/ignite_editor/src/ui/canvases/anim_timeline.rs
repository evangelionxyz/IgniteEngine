#![allow(dead_code)]

//! Animation timeline canvas with global scrub release, exponential zoom (`Alt + Scroll`),
//! horizontal/vertical scrolling, adaptive ruler ticks, collapsible skeleton transform tracks,
//! and simple Dopesheet / Curves views.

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
use crate::ui::mouse_capture::is_vk_down;
use crate::ui::theme::{
    ACCENT_ANIMATION, ACCENT_AUDIO, ACCENT_PREFAB, BG, BORDER_SUBTLE, PANEL_BG, RADIUS_SM, SURFACE,
    TEXT, TEXT_MUTED, TEXT_SECONDARY, c, c_alpha, font_xs,
};

/// Width of the fixed left track-header column.
pub const TRACK_HEADER_W: f32 = 210.0;
const RULER_H: f32 = 24.0;
const EVENTS_ROW_H: f32 = 26.0;
const AUDIO_ROW_H: f32 = 22.0;
const BONE_ROW_H: f32 = 22.0;
const SCROLLBAR_H: f32 = 12.0;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
/// Kind of time marker drawn on the animation timeline.
pub enum TimelineMarkerKind {
    EventDiamond,
    NotifyCircle,
}

#[derive(Clone, Debug)]
/// Labeled marker positioned at a timeline time (in seconds).
pub struct TimelineMarker {
    pub index: usize,
    pub time: f32,
    pub label: String,
    pub kind: TimelineMarkerKind,
    pub has_audio: bool,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum BoneTrackChannel {
    Position,
    Rotation,
    Scale,
}

#[derive(Clone, Debug)]
pub struct TimelineBoneTrack {
    pub joint_id: i64,
    pub parent_id: i64,
    pub name: String,
    /// `[tSec, x, y, z]`
    pub pos_keys: Vec<[f32; 4]>,
    /// `[tSec, rxDeg, ryDeg, rzDeg]`
    pub rot_keys: Vec<[f32; 4]>,
    /// `[tSec, sx, sy, sz]`
    pub scale_keys: Vec<[f32; 4]>,
}

impl TimelineBoneTrack {
    pub fn keys_for(&self, ch: BoneTrackChannel) -> &[[f32; 4]] {
        match ch {
            BoneTrackChannel::Position => &self.pos_keys,
            BoneTrackChannel::Rotation => &self.rot_keys,
            BoneTrackChannel::Scale => &self.scale_keys,
        }
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum TimelineTimeUnit {
    Seconds,
    Frames,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum TimelineViewMode {
    Dopesheet,
    Curves,
}

#[derive(Clone, Copy, PartialEq, Eq)]
/// Pointer interaction currently active on the timeline.
pub enum TimelineDrag {
    None,
    ScrubPlayhead,
    DragMarker(usize),
    PanHorizontal,
    DragHScrollThumb,
}

impl Default for TimelineDrag {
    fn default() -> Self {
        TimelineDrag::None
    }
}

/// Selection, zoom, scroll, playhead, and pointer state for an animation timeline.
pub struct AnimTimelineState {
    pub bounds: Bounds<Pixels>,
    pub drag: TimelineDrag,
    pub drag_time: f32,
    pub drag_start_x: f32,
    pub drag_start_scroll_x: f32,
    pub selected_marker: Option<usize>,
    /// Zoom scale in pixels per second (None = auto-fit on first render).
    pub pixels_per_second: Option<f32>,
    /// Leftmost visible time in seconds.
    pub scroll_x_sec: f32,
    /// Vertical pixel scroll offset for the bone track list.
    pub scroll_y: f32,
    pub time_unit: TimelineTimeUnit,
    pub view_mode: TimelineViewMode,
    pub expanded_bones: HashSet<i64>,
    pub selected_bone_channel: Option<(i64, BoneTrackChannel)>,
    pub last_duration: f32,
    pub last_canvas_width: f32,
}

impl Default for AnimTimelineState {
    fn default() -> Self {
        Self {
            bounds: Bounds::default(),
            drag: TimelineDrag::None,
            drag_time: 0.0,
            drag_start_x: 0.0,
            drag_start_scroll_x: 0.0,
            selected_marker: None,
            pixels_per_second: None,
            scroll_x_sec: 0.0,
            scroll_y: 0.0,
            time_unit: TimelineTimeUnit::Seconds,
            view_mode: TimelineViewMode::Dopesheet,
            expanded_bones: HashSet::new(),
            selected_bone_channel: None,
            last_duration: 1.0,
            last_canvas_width: 400.0,
        }
    }
}

impl AnimTimelineState {
    /// Computes effective pixels-per-second, auto-fitting duration to viewport if unset.
    pub fn effective_pps(&self, duration: f32, canvas_w: f32) -> f32 {
        let dur = duration.max(0.05);
        let w = (canvas_w - 24.0).max(80.0);
        self.pixels_per_second.unwrap_or(w / dur).clamp(8.0, 2000.0)
    }

    /// Fits the entire animation duration into the current viewport width.
    pub fn fit_to_view(&mut self, duration: f32) {
        let dur = duration.max(0.05);
        let w = (self.last_canvas_width - 24.0).max(80.0);
        self.pixels_per_second = Some((w / dur).clamp(8.0, 2000.0));
        self.scroll_x_sec = 0.0;
    }

    /// Exponentially zooms around the given cursor time.
    pub fn zoom_at_time(&mut self, duration: f32, canvas_w: f32, cursor_x_rel: f32, factor: f32) {
        let dur = duration.max(0.05);
        let old_pps = self.effective_pps(dur, canvas_w);
        let min_pps = ((canvas_w - 24.0).max(80.0) / (dur * 2.0)).clamp(4.0, 200.0);
        let new_pps = (old_pps * factor).clamp(min_pps, 2400.0);
        let anchor_time = self.scroll_x_sec + (cursor_x_rel - 12.0).max(0.0) / old_pps;
        self.pixels_per_second = Some(new_pps);
        let new_scroll = anchor_time - (cursor_x_rel - 12.0).max(0.0) / new_pps;
        let max_scroll = (dur - (canvas_w - 24.0).max(40.0) / new_pps + 0.25).max(0.0);
        self.scroll_x_sec = new_scroll.clamp(0.0, max_scroll);
    }

    pub fn clamp_scroll_x(&mut self, duration: f32, canvas_w: f32) {
        let dur = duration.max(0.05);
        let pps = self.effective_pps(dur, canvas_w);
        let visible_sec = (canvas_w - 24.0).max(40.0) / pps;
        let max_scroll = (dur - visible_sec + 0.25).max(0.0);
        self.scroll_x_sec = self.scroll_x_sec.clamp(0.0, max_scroll);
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

struct ActiveGlobalTimelineDrag {
    state: Rc<RefCell<AnimTimelineState>>,
    duration: f32,
    on_scrub: Rc<dyn Fn(f32, &mut App)>,
    on_move_marker: Rc<dyn Fn(usize, f32, &mut App)>,
}

thread_local! {
    static ACTIVE_TIMELINE_DRAG: RefCell<Option<ActiveGlobalTimelineDrag>> = const { RefCell::new(None) };
}

fn time_from_screen_x(x: Pixels, state: &AnimTimelineState, duration: f32) -> f32 {
    let left = f32::from(state.bounds.origin.x) + 12.0;
    let pps = state.effective_pps(duration, f32::from(state.bounds.size.width));
    (state.scroll_x_sec + (f32::from(x) - left) / pps).clamp(0.0, duration.max(0.01))
}

fn screen_x_from_time(t: f32, bounds: Bounds<Pixels>, scroll_x_sec: f32, pps: f32) -> f32 {
    f32::from(bounds.origin.x) + 12.0 + (t - scroll_x_sec) * pps
}

/// Forwards window-level mouse movement to the active timeline drag so scrubbing
/// continues smoothly outside the timeline pane and releases cleanly if the button is up.
pub fn handle_global_timeline_mouse_move(ev: &MouseMoveEvent, cx: &mut App) -> bool {
    let active_opt = ACTIVE_TIMELINE_DRAG.with(|cell| {
        let g = cell.borrow();
        g.as_ref().map(|a| {
            (
                a.state.clone(),
                a.duration,
                a.on_scrub.clone(),
                a.on_move_marker.clone(),
            )
        })
    });
    let Some((state_rc, duration, on_scrub, on_move_marker)) = active_opt else {
        return false;
    };

    // Immediately release if LMB is no longer held (fixes stuck scrubber after leaving window).
    let btn_released = ev.pressed_button != Some(MouseButton::Left) || is_vk_down(0x01) == Some(false);
    if btn_released {
        let (drag, drag_time) = {
            let mut st = state_rc.borrow_mut();
            let res = (st.drag, st.drag_time);
            st.drag = TimelineDrag::None;
            res
        };
        ACTIVE_TIMELINE_DRAG.with(|cell| *cell.borrow_mut() = None);
        if let TimelineDrag::DragMarker(idx) = drag {
            on_move_marker(idx, drag_time, cx);
        }
        cx.refresh_windows();
        return true;
    }

    let (drag, new_time_opt) = {
        let mut st = state_rc.borrow_mut();
        match st.drag {
            TimelineDrag::ScrubPlayhead => {
                let t = time_from_screen_x(ev.position.x, &st, duration);
                st.drag_time = t;
                (TimelineDrag::ScrubPlayhead, Some(t))
            }
            TimelineDrag::DragMarker(idx) => {
                let t = time_from_screen_x(ev.position.x, &st, duration);
                st.drag_time = t;
                (TimelineDrag::DragMarker(idx), None)
            }
            TimelineDrag::DragHScrollThumb => {
                let canvas_w = f32::from(st.bounds.size.width).max(60.0);
                let pps = st.effective_pps(duration, canvas_w);
                let total_sec = (duration + 0.25).max(canvas_w / pps);
                let dx = f32::from(ev.position.x) - st.drag_start_x;
                let dt = (dx / canvas_w) * total_sec;
                st.scroll_x_sec = st.drag_start_scroll_x + dt;
                st.clamp_scroll_x(duration, canvas_w);
                (TimelineDrag::DragHScrollThumb, None)
            }
            TimelineDrag::PanHorizontal => {
                let canvas_w = f32::from(st.bounds.size.width).max(60.0);
                let pps = st.effective_pps(duration, canvas_w);
                let dx = f32::from(ev.position.x) - st.drag_start_x;
                st.scroll_x_sec = st.drag_start_scroll_x - dx / pps;
                st.clamp_scroll_x(duration, canvas_w);
                (TimelineDrag::PanHorizontal, None)
            }
            TimelineDrag::None => {
                ACTIVE_TIMELINE_DRAG.with(|cell| *cell.borrow_mut() = None);
                return false;
            }
        }
    };

    if matches!(drag, TimelineDrag::ScrubPlayhead) {
        if let Some(t) = new_time_opt {
            on_scrub(t, cx);
        }
    }
    cx.refresh_windows();
    true
}

/// Completes and releases any active timeline drag when LMB is released anywhere in the window.
pub fn handle_global_timeline_mouse_up(cx: &mut App) -> bool {
    let active_opt = ACTIVE_TIMELINE_DRAG.with(|cell| cell.borrow_mut().take());
    let Some(active) = active_opt else {
        return false;
    };
    let (drag, drag_time) = {
        let mut st = active.state.borrow_mut();
        let res = (st.drag, st.drag_time);
        st.drag = TimelineDrag::None;
        res
    };
    if let TimelineDrag::DragMarker(idx) = drag {
        (active.on_move_marker)(idx, drag_time, cx);
    }
    if drag != TimelineDrag::None {
        cx.refresh_windows();
        true
    } else {
        false
    }
}

/// Computes an exponential 1-2-5 major tick interval in seconds so ticks stay ~64-130px apart.
pub fn nice_tick_step(pps: f32, unit: TimelineTimeUnit, tps: f32) -> (f32, usize) {
    let target_px = 84.0_f32;
    match unit {
        TimelineTimeUnit::Seconds => {
            let raw = (target_px / pps.max(1e-3)).max(0.005);
            let exp = raw.log10().floor();
            let base = 10.0_f32.powf(exp);
            let norm = raw / base;
            let (step, sub) = if norm <= 1.2 {
                (1.0 * base, 5)
            } else if norm <= 2.5 {
                (2.0 * base, 4)
            } else if norm <= 5.5 {
                (5.0 * base, 5)
            } else {
                (10.0 * base, 5)
            };
            (step, sub)
        }
        TimelineTimeUnit::Frames => {
            let rate = tps.max(1.0);
            let raw_frames = (target_px / pps.max(1e-3)) * rate;
            let candidates = [1.0_f32, 2.0, 5.0, 10.0, 15.0, 24.0, 30.0, 60.0, 120.0, 300.0];
            let step_f = candidates
                .iter()
                .copied()
                .find(|&c| c >= raw_frames)
                .unwrap_or(raw_frames.ceil());
            let sub = if step_f >= 10.0 {
                5
            } else if step_f >= 4.0 {
                step_f as usize
            } else {
                1
            };
            (step_f / rate, sub)
        }
    }
}

fn format_ruler_label(t_sec: f32, unit: TimelineTimeUnit, tps: f32, step_sec: f32) -> String {
    match unit {
        TimelineTimeUnit::Seconds => {
            if step_sec < 0.05 {
                format!("{t_sec:.3}s")
            } else if step_sec < 0.5 {
                format!("{t_sec:.2}s")
            } else {
                format!("{t_sec:.1}s")
            }
        }
        TimelineTimeUnit::Frames => {
            let f = (t_sec * tps.max(1.0)).round() as i32;
            format!("{f}f")
        }
    }
}

fn sample_channel_vec3(keys: &[[f32; 4]], t: f32) -> Option<[f32; 3]> {
    if keys.is_empty() {
        return None;
    }
    if keys.len() == 1 || t <= keys[0][0] {
        return Some([keys[0][1], keys[0][2], keys[0][3]]);
    }
    if let Some(last) = keys.last() {
        if t >= last[0] {
            return Some([last[1], last[2], last[3]]);
        }
    }
    for w in keys.windows(2) {
        let a = w[0];
        let b = w[1];
        if t >= a[0] && t <= b[0] {
            let span = (b[0] - a[0]).max(1e-6);
            let u = ((t - a[0]) / span).clamp(0.0, 1.0);
            return Some([
                a[1] + (b[1] - a[1]) * u,
                a[2] + (b[2] - a[2]) * u,
                a[3] + (b[3] - a[3]) * u,
            ]);
        }
    }
    None
}

/// Renders a timeline with markers, selection, adaptive zoomable ruler, bone tracks, and curves.
#[allow(clippy::too_many_arguments)]
pub fn render_anim_timeline(
    id_prefix: &'static str,
    current_time: f32,
    duration: f32,
    ticks_per_second: f32,
    playing: bool,
    looping: bool,
    speed: f32,
    markers: Vec<TimelineMarker>,
    bone_tracks: &[TimelineBoneTrack],
    state: &Rc<RefCell<AnimTimelineState>>,
    callbacks: AnimTimelineCallbacks,
) -> AnyElement {
    let dur = duration.max(0.05);
    let tps = ticks_per_second.max(1.0);

    // Safety release if button was released outside OS window.
    if is_vk_down(0x01) == Some(false) {
        let had_drag = state.borrow().drag != TimelineDrag::None;
        if had_drag {
            state.borrow_mut().drag = TimelineDrag::None;
            ACTIVE_TIMELINE_DRAG.with(|cell| *cell.borrow_mut() = None);
        }
    }

    let (
        scroll_x_sec,
        scroll_y,
        pps,
        time_unit,
        view_mode,
        expanded_bones,
        sel_bone_ch,
        canvas_w,
        sel_marker,
    ) = {
        let mut st = state.borrow_mut();
        st.last_duration = dur;
        let cw = f32::from(st.bounds.size.width).max(240.0);
        st.last_canvas_width = cw;
        st.clamp_scroll_x(dur, cw);
        let p = st.effective_pps(dur, cw);
        (
            st.scroll_x_sec,
            st.scroll_y,
            p,
            st.time_unit,
            st.view_mode,
            st.expanded_bones.clone(),
            st.selected_bone_channel,
            cw,
            st.selected_marker,
        )
    };

    // Build flattened visible bone track rows.
    #[derive(Clone)]
    enum VisibleBoneRow {
        Bone { joint_id: i64, name: String, expanded: bool, key_count: usize },
        Prop { joint_id: i64, channel: BoneTrackChannel, label: &'static str, color: u32 },
    }
    let mut bone_rows: Vec<VisibleBoneRow> = Vec::new();
    for tr in bone_tracks {
        let exp = expanded_bones.contains(&tr.joint_id);
        let kc = tr.pos_keys.len() + tr.rot_keys.len() + tr.scale_keys.len();
        bone_rows.push(VisibleBoneRow::Bone {
            joint_id: tr.joint_id,
            name: tr.name.clone(),
            expanded: exp,
            key_count: kc,
        });
        if exp {
            bone_rows.push(VisibleBoneRow::Prop {
                joint_id: tr.joint_id,
                channel: BoneTrackChannel::Position,
                label: "Position",
                color: 0x38bdf8,
            });
            bone_rows.push(VisibleBoneRow::Prop {
                joint_id: tr.joint_id,
                channel: BoneTrackChannel::Rotation,
                label: "Rotation",
                color: 0x34d399,
            });
            bone_rows.push(VisibleBoneRow::Prop {
                joint_id: tr.joint_id,
                channel: BoneTrackChannel::Scale,
                label: "Scale",
                color: 0xfbbf24,
            });
        }
    }

    let (tick_step_sec, _tick_sub) = nice_tick_step(pps, time_unit, tps);
    let visible_sec = (canvas_w - 24.0).max(40.0) / pps;
    let total_span_sec = (dur + 0.25).max(visible_sec);

    // Build ruler label overlays positioned across the visible span.
    let mut ruler_labels: Vec<(f32, String)> = Vec::new();
    if tick_step_sec > 1e-5 {
        let first_idx = (scroll_x_sec / tick_step_sec).floor() as i32;
        let last_idx = ((scroll_x_sec + visible_sec + tick_step_sec) / tick_step_sec).ceil() as i32;
        for i in first_idx.max(0)..=last_idx.min(first_idx + 80) {
            let t = i as f32 * tick_step_sec;
            if t > dur + tick_step_sec * 0.5 {
                break;
            }
            let x = 12.0 + (t - scroll_x_sec) * pps;
            if x >= -24.0 && x <= canvas_w + 16.0 {
                ruler_labels.push((x, format_ruler_label(t, time_unit, tps, tick_step_sec)));
            }
        }
    }

    // Active curve track for Curves mode.
    let active_curve_track: Option<(&TimelineBoneTrack, BoneTrackChannel)> = if view_mode == TimelineViewMode::Curves {
        sel_bone_ch
            .and_then(|(jid, ch)| bone_tracks.iter().find(|t| t.joint_id == jid).map(|t| (t, ch)))
            .or_else(|| bone_tracks.first().map(|t| (t, BoneTrackChannel::Rotation)))
    } else {
        None
    };

    let st_canvas = state.clone();
    let st_paint = state.clone();
    let st_down = state.clone();
    let st_down_m = state.clone();
    let st_move = state.clone();
    let st_up = state.clone();
    let st_up_m = state.clone();
    let st_up_out = state.clone();
    let st_scroll = state.clone();
    let st_fit = state.clone();
    let st_unit = state.clone();
    let st_mode_d = state.clone();
    let st_mode_c = state.clone();
    let st_sb_down = state.clone();

    let cb_play = callbacks.on_toggle_play.clone();
    let cb_stop = callbacks.on_stop.clone();
    let cb_loop = callbacks.on_toggle_loop.clone();
    let cb_slower = callbacks.on_step_speed.clone();
    let cb_faster = callbacks.on_step_speed.clone();
    let cb_scrub_d = callbacks.on_scrub.clone();
    let cb_scrub_m = callbacks.on_scrub.clone();
    let cb_scrub_reg = callbacks.on_scrub.clone();
    let cb_sel_m = callbacks.on_select_marker.clone();
    let cb_move_m = callbacks.on_move_marker.clone();
    let cb_move_up = callbacks.on_move_marker.clone();
    let cb_move_up_out = callbacks.on_move_marker.clone();
    let cb_move_reg = callbacks.on_move_marker.clone();

    let markers_down = markers.clone();
    let markers_paint = markers.clone();
    let bone_tracks_paint = bone_tracks.to_vec();
    let bone_rows_paint: Vec<(i64, Option<BoneTrackChannel>)> = bone_rows
        .iter()
        .map(|r| match r {
            VisibleBoneRow::Bone { joint_id, .. } => (*joint_id, None),
            VisibleBoneRow::Prop { joint_id, channel, .. } => (*joint_id, Some(*channel)),
        })
        .collect();

    let curve_paint_data = active_curve_track.map(|(tr, ch)| {
        (tr.name.clone(), ch, tr.keys_for(ch).to_vec())
    });

    // Horizontal scrollbar geometry
    let thumb_frac = (visible_sec / total_span_sec).clamp(0.06, 1.0);
    let thumb_start_frac = (scroll_x_sec / total_span_sec).clamp(0.0, 1.0 - thumb_frac);

    let transport = div()
        .h(px(30.0))
        .px_2()
        .bg(c(PANEL_BG))
        .border_b_1()
        .border_color(c(BORDER_SUBTLE))
        .flex()
        .items_center()
        .justify_between()
        .gap_2()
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
                )
                .child(div().w(px(1.0)).h(px(14.0)).bg(c(BORDER_SUBTLE)).mx_1())
                .child(
                    ui_button(
                        ElementId::Name(format!("{id_prefix}-mode-ds").into()),
                        "Dopesheet",
                        if view_mode == TimelineViewMode::Dopesheet {
                            ButtonVariant::Secondary
                        } else {
                            ButtonVariant::Ghost
                        },
                        ButtonSize::Xs,
                        None,
                    )
                    .on_click(move |_, _, cx| {
                        st_mode_d.borrow_mut().view_mode = TimelineViewMode::Dopesheet;
                        cx.refresh_windows();
                    }),
                )
                .child(
                    ui_button(
                        ElementId::Name(format!("{id_prefix}-mode-cv").into()),
                        "Curves",
                        if view_mode == TimelineViewMode::Curves {
                            ButtonVariant::Secondary
                        } else {
                            ButtonVariant::Ghost
                        },
                        ButtonSize::Xs,
                        None,
                    )
                    .on_click(move |_, _, cx| {
                        st_mode_c.borrow_mut().view_mode = TimelineViewMode::Curves;
                        cx.refresh_windows();
                    }),
                ),
        )
        .child(
            div()
                .flex()
                .items_center()
                .gap_1()
                .child(
                    ui_button(
                        ElementId::Name(format!("{id_prefix}-unit").into()),
                        if time_unit == TimelineTimeUnit::Seconds { "Sec" } else { "Frm" },
                        ButtonVariant::Ghost,
                        ButtonSize::Xs,
                        None,
                    )
                    .on_click(move |_, _, cx| {
                        let mut st = st_unit.borrow_mut();
                        st.time_unit = if st.time_unit == TimelineTimeUnit::Seconds {
                            TimelineTimeUnit::Frames
                        } else {
                            TimelineTimeUnit::Seconds
                        };
                        cx.refresh_windows();
                    }),
                )
                .child(
                    ui_button(
                        ElementId::Name(format!("{id_prefix}-fit").into()),
                        "Fit",
                        ButtonVariant::Ghost,
                        ButtonSize::Xs,
                        None,
                    )
                    .on_click(move |_, _, cx| {
                        st_fit.borrow_mut().fit_to_view(dur);
                        cx.refresh_windows();
                    }),
                )
                .child(
                    ui_button(
                        ElementId::Name(format!("{id_prefix}-slow").into()),
                        "-Spd",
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
                        "+Spd",
                        ButtonVariant::Ghost,
                        ButtonSize::Xs,
                        None,
                    )
                    .on_click(move |_, _, cx| cb_faster((speed + 0.25).clamp(0.1, 4.0), cx)),
                )
                .child(ui_badge(
                    if time_unit == TimelineTimeUnit::Seconds {
                        format!("{current_time:.2}s / {dur:.2}s")
                    } else {
                        format!(
                            "{:.0}f / {:.0}f ({tps:.0}fps)",
                            current_time * tps,
                            dur * tps
                        )
                    },
                    Some(ACCENT_ANIMATION),
                )),
        );

    let total_bone_h = (bone_rows.len() as f32) * BONE_ROW_H;
    let visible_bone_h = (f32::from(state.borrow().bounds.size.height) - RULER_H - EVENTS_ROW_H - AUDIO_ROW_H - SCROLLBAR_H).max(60.0);
    let max_bone_scroll_y = (total_bone_h - visible_bone_h).max(0.0);
    let clamped_scroll_y = scroll_y.clamp(0.0, max_bone_scroll_y);
    if (clamped_scroll_y - scroll_y).abs() > 0.01 {
        state.borrow_mut().scroll_y = clamped_scroll_y;
    }
    let st_scroll_left = state.clone();
    let v_thumb_frac = if total_bone_h > 1.0 {
        (visible_bone_h / total_bone_h).clamp(0.10, 1.0)
    } else {
        1.0
    };
    let v_thumb_top_frac = if max_bone_scroll_y > 0.5 {
        (clamped_scroll_y / total_bone_h).clamp(0.0, 1.0 - v_thumb_frac)
    } else {
        0.0
    };

    // Left pinned track-header list.
    let mut header_bone_list = div()
        .id(ElementId::Name(format!("{id_prefix}-bone-hdr-scroll").into()))
        .flex_1()
        .min_h_0()
        .overflow_hidden()
        .relative()
        .on_scroll(move |ev: &ScrollEvent, _, cx| {
            let delta = ev.delta.pixel_delta(px(28.0));
            let dy = f32::from(delta.y);
            if dy.abs() > 0.01 {
                cx.stop_propagation();
                let mut st = st_scroll_left.borrow_mut();
                let vis_h = (f32::from(st.bounds.size.height) - RULER_H - EVENTS_ROW_H - AUDIO_ROW_H - SCROLLBAR_H).max(60.0);
                let max_sy = (total_bone_h - vis_h).max(0.0);
                st.scroll_y = (st.scroll_y - dy).clamp(0.0, max_sy);
                cx.refresh_windows();
            }
        })
        .child(
            div()
                .w_full()
                .flex()
                .flex_col()
                .pt(px(-clamped_scroll_y))
                .children(bone_rows.iter().enumerate().map(|(row_i, row)| match row {
                    VisibleBoneRow::Bone {
                        joint_id,
                        name,
                        expanded,
                        key_count,
                    } => {
                        let jid = *joint_id;
                        let st_exp = state.clone();
                        div()
                            .id(ElementId::Name(format!("{id_prefix}-br-{row_i}").into()))
                            .h(px(BONE_ROW_H))
                            .px_1p5()
                            .border_b_1()
                            .border_color(c_alpha(0xffffff, 0x0a))
                            .flex()
                            .items_center()
                            .justify_between()
                            .cursor_pointer()
                            .hover(|s| s.bg(c_alpha(0xffffff, 0x08)))
                            .on_click(move |_, _, cx| {
                                let mut st = st_exp.borrow_mut();
                                if !st.expanded_bones.remove(&jid) {
                                    st.expanded_bones.insert(jid);
                                }
                                cx.refresh_windows();
                            })
                            .child(
                                div()
                                    .flex()
                                    .items_center()
                                    .gap_1()
                                    .min_w_0()
                                    .child(lucide_icon(
                                        if *expanded {
                                            Icon::ChevronDown
                                        } else {
                                            Icon::ChevronRight
                                        },
                                        11.0,
                                        TEXT_MUTED,
                                    ))
                                    .child(
                                        div()
                                            .text_size(font_xs())
                                            .text_color(c(TEXT))
                                            .truncate()
                                            .child(name.clone()),
                                    ),
                            )
                            .child(
                                div()
                                    .text_size(px(9.5))
                                    .text_color(c(TEXT_MUTED))
                                    .child(format!("{key_count}")),
                            )
                            .into_any_element()
                    }
                    VisibleBoneRow::Prop {
                        joint_id,
                        channel,
                        label,
                        color,
                    } => {
                        let jid = *joint_id;
                        let ch = *channel;
                        let is_sel = sel_bone_ch == Some((jid, ch));
                        let st_sel = state.clone();
                        div()
                            .id(ElementId::Name(format!("{id_prefix}-bp-{row_i}").into()))
                            .h(px(BONE_ROW_H))
                            .pl(px(22.0))
                            .pr_1p5()
                            .bg(if is_sel {
                                c_alpha(*color, 0x20)
                            } else {
                                c_alpha(SURFACE, 0x55)
                            })
                            .border_b_1()
                            .border_color(c_alpha(0xffffff, 0x08))
                            .flex()
                            .items_center()
                            .gap_1p5()
                            .cursor_pointer()
                            .hover(|s| s.bg(c_alpha(*color, 0x16)))
                            .on_click(move |_, _, cx| {
                                st_sel.borrow_mut().selected_bone_channel = Some((jid, ch));
                                cx.refresh_windows();
                            })
                            .child(div().w(px(6.0)).h(px(6.0)).rounded(px(99.0)).bg(c(*color)))
                            .child(
                                div()
                                    .text_size(font_xs())
                                    .text_color(c(if is_sel { TEXT } else { TEXT_SECONDARY }))
                                    .child(*label),
                            )
                            .into_any_element()
                    }
                })),
        );

    if bone_tracks.is_empty() {
        header_bone_list = header_bone_list.child(
            div()
                .p_2()
                .text_size(font_xs())
                .text_color(c(TEXT_MUTED))
                .child("No bone tracks"),
        );
    } else if total_bone_h > visible_bone_h + 1.0 {
        let track_h = visible_bone_h.max(24.0);
        let thumb_h = (v_thumb_frac * track_h).max(16.0);
        let thumb_y = v_thumb_top_frac * track_h;
        header_bone_list = header_bone_list.child(
            div()
                .absolute()
                .right(px(1.0))
                .top(px(thumb_y))
                .w(px(3.5))
                .h(px(thumb_h))
                .rounded(px(99.0))
                .bg(c_alpha(0xffffff, 0x2c)),
        );
    }

    let left_col = div()
        .w(px(TRACK_HEADER_W))
        .flex_shrink_0()
        .h_full()
        .bg(c(PANEL_BG))
        .border_r_1()
        .border_color(c(BORDER_SUBTLE))
        .flex()
        .flex_col()
        .child(
            div()
                .h(px(RULER_H))
                .px_2()
                .border_b_1()
                .border_color(c(BORDER_SUBTLE))
                .flex()
                .items_center()
                .justify_between()
                .child(
                    div()
                        .text_size(font_xs())
                        .text_color(c(TEXT_MUTED))
                        .child("Alt+Scroll: Zoom"),
                ),
        )
        .child(
            div()
                .h(px(EVENTS_ROW_H))
                .px_2()
                .border_b_1()
                .border_color(c(BORDER_SUBTLE))
                .flex()
                .items_center()
                .text_size(font_xs())
                .text_color(c(TEXT_SECONDARY))
                .child("Events / Notifies"),
        )
        .child(
            div()
                .h(px(AUDIO_ROW_H))
                .px_2()
                .border_b_1()
                .border_color(c(BORDER_SUBTLE))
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
        )
        .child(header_bone_list)
        .child(div().h(px(SCROLLBAR_H)).border_t_1().border_color(c(BORDER_SUBTLE)));

    // Right clipped timeline canvas + horizontal scrollbar.
    let track_top_offset = RULER_H + EVENTS_ROW_H + AUDIO_ROW_H;
    let curve_header_chip = active_curve_track.map(|(tr, ch)| {
        let ch_name = match ch {
            BoneTrackChannel::Position => "Position",
            BoneTrackChannel::Rotation => "Rotation (deg)",
            BoneTrackChannel::Scale => "Scale",
        };
        let sample = sample_channel_vec3(tr.keys_for(ch), current_time);
        let val_str = sample
            .map(|v| format!("X:{:.2}  Y:{:.2}  Z:{:.2}", v[0], v[1], v[2]))
            .unwrap_or_else(|| "No keys".to_string());
        div()
            .absolute()
            .top(px(track_top_offset + 4.0))
            .left(px(12.0))
            .px_2()
            .py_0p5()
            .rounded(px(RADIUS_SM))
            .bg(c_alpha(PANEL_BG, 0xCC))
            .border_1()
            .border_color(c(BORDER_SUBTLE))
            .flex()
            .items_center()
            .gap_2()
            .text_size(px(10.0))
            .child(div().text_color(c(TEXT)).child(format!("{} • {ch_name}", tr.name)))
            .child(div().text_color(c(TEXT_SECONDARY)).child(val_str))
    });

    let right_col = div()
        .flex_1()
        .min_w_0()
        .h_full()
        .flex()
        .flex_col()
        .child(
            div()
                .id(ElementId::Name(format!("{id_prefix}-track").into()))
                .flex_1()
                .min_h_0()
                .relative()
                .overflow_hidden()
                .on_mouse_down(MouseButton::Left, move |ev: &MouseDownEvent, _, cx| {
                    let mut st = st_down.borrow_mut();
                    let bounds = st.bounds;
                    let cw = f32::from(bounds.size.width).max(1.0);
                    let eff_pps = st.effective_pps(dur, cw);
                    let my = f32::from(ev.position.y - bounds.origin.y);

                    // Hit test markers in Events row
                    if my >= RULER_H && my <= RULER_H + EVENTS_ROW_H {
                        for m in &markers_down {
                            let mx = screen_x_from_time(m.time, bounds, st.scroll_x_sec, eff_pps);
                            if (f32::from(ev.position.x) - mx).abs() <= 8.0 {
                                st.selected_marker = Some(m.index);
                                st.drag = TimelineDrag::DragMarker(m.index);
                                st.drag_time = m.time;
                                let idx = m.index;
                                ACTIVE_TIMELINE_DRAG.with(|cell| {
                                    *cell.borrow_mut() = Some(ActiveGlobalTimelineDrag {
                                        state: st_down.clone(),
                                        duration: dur,
                                        on_scrub: cb_scrub_reg.clone(),
                                        on_move_marker: cb_move_reg.clone(),
                                    });
                                });
                                drop(st);
                                cb_sel_m(idx, cx);
                                cx.refresh_windows();
                                return;
                            }
                        }
                    }

                    let t = time_from_screen_x(ev.position.x, &st, dur);
                    st.drag = TimelineDrag::ScrubPlayhead;
                    st.drag_time = t;
                    ACTIVE_TIMELINE_DRAG.with(|cell| {
                        *cell.borrow_mut() = Some(ActiveGlobalTimelineDrag {
                            state: st_down.clone(),
                            duration: dur,
                            on_scrub: cb_scrub_reg.clone(),
                            on_move_marker: cb_move_reg.clone(),
                        });
                    });
                    drop(st);
                    cb_scrub_d(t, cx);
                    cx.refresh_windows();
                })
                .on_mouse_down(MouseButton::Middle, move |ev: &MouseDownEvent, _, _| {
                    let mut st = st_down_m.borrow_mut();
                    st.drag = TimelineDrag::PanHorizontal;
                    st.drag_start_x = f32::from(ev.position.x);
                    st.drag_start_scroll_x = st.scroll_x_sec;
                })
                .on_mouse_move(move |ev: &MouseMoveEvent, _, cx| {
                    let mut st = st_move.borrow_mut();
                    if st.drag == TimelineDrag::None {
                        return;
                    }
                    let btn_ok = match st.drag {
                        TimelineDrag::PanHorizontal => ev.pressed_button == Some(MouseButton::Middle),
                        _ => ev.pressed_button == Some(MouseButton::Left) && is_vk_down(0x01) != Some(false),
                    };
                    if !btn_ok {
                        let (drag, drag_time) = (st.drag, st.drag_time);
                        st.drag = TimelineDrag::None;
                        ACTIVE_TIMELINE_DRAG.with(|cell| *cell.borrow_mut() = None);
                        drop(st);
                        if let TimelineDrag::DragMarker(idx) = drag {
                            cb_move_m(idx, drag_time, cx);
                        }
                        cx.refresh_windows();
                        return;
                    }

                    match st.drag {
                        TimelineDrag::ScrubPlayhead => {
                            let t = time_from_screen_x(ev.position.x, &st, dur);
                            st.drag_time = t;
                            drop(st);
                            cb_scrub_m(t, cx);
                            cx.refresh_windows();
                        }
                        TimelineDrag::DragMarker(_) => {
                            st.drag_time = time_from_screen_x(ev.position.x, &st, dur);
                            cx.refresh_windows();
                        }
                        TimelineDrag::PanHorizontal => {
                            let cw = f32::from(st.bounds.size.width).max(60.0);
                            let eff_pps = st.effective_pps(dur, cw);
                            let dx = f32::from(ev.position.x) - st.drag_start_x;
                            st.scroll_x_sec = st.drag_start_scroll_x - dx / eff_pps;
                            st.clamp_scroll_x(dur, cw);
                            cx.refresh_windows();
                        }
                        TimelineDrag::DragHScrollThumb | TimelineDrag::None => {}
                    }
                })
                .on_mouse_up(MouseButton::Left, move |_: &MouseUpEvent, _, cx| {
                    ACTIVE_TIMELINE_DRAG.with(|cell| *cell.borrow_mut() = None);
                    let (drag, drag_time) = {
                        let mut st = st_up.borrow_mut();
                        let res = (st.drag, st.drag_time);
                        st.drag = TimelineDrag::None;
                        res
                    };
                    if let TimelineDrag::DragMarker(idx) = drag {
                        cb_move_up(idx, drag_time, cx);
                    }
                    cx.refresh_windows();
                })
                .on_mouse_up_out(MouseButton::Left, move |_: &MouseUpEvent, _, cx| {
                    ACTIVE_TIMELINE_DRAG.with(|cell| *cell.borrow_mut() = None);
                    let (drag, drag_time) = {
                        let mut st = st_up_out.borrow_mut();
                        let res = (st.drag, st.drag_time);
                        st.drag = TimelineDrag::None;
                        res
                    };
                    if let TimelineDrag::DragMarker(idx) = drag {
                        cb_move_up_out(idx, drag_time, cx);
                    }
                    cx.refresh_windows();
                })
                .on_mouse_up(MouseButton::Middle, move |_: &MouseUpEvent, _, _| {
                    st_up_m.borrow_mut().drag = TimelineDrag::None;
                })
                .on_scroll(move |ev: &ScrollEvent, _, cx| {
                    let delta = ev.delta.pixel_delta(px(28.0));
                    let dx = f32::from(delta.x);
                    let dy = f32::from(delta.y);
                    let mut st = st_scroll.borrow_mut();
                    let cw = f32::from(st.bounds.size.width).max(60.0);
                    if ev.modifiers.alt || ev.modifiers.control {
                        if dy.abs() > 0.01 {
                            let steps = dy / 28.0;
                            let factor = 1.18_f32.powf(steps);
                            let rel_x = f32::from(ev.position.x - st.bounds.origin.x);
                            st.zoom_at_time(dur, cw, rel_x, factor);
                            cx.refresh_windows();
                        }
                    } else if ev.modifiers.shift || dx.abs() > dy.abs() {
                        let pan_delta = if dx.abs() > 0.01 { -dx } else { -dy };
                        let eff_pps = st.effective_pps(dur, cw);
                        st.scroll_x_sec += pan_delta / eff_pps;
                        st.clamp_scroll_x(dur, cw);
                        cx.refresh_windows();
                    } else if dy.abs() > 0.01 {
                        let vis_h = (f32::from(st.bounds.size.height) - RULER_H - EVENTS_ROW_H - AUDIO_ROW_H - SCROLLBAR_H).max(60.0);
                        let max_sy = (total_bone_h - vis_h).max(0.0);
                        st.scroll_y = (st.scroll_y - dy).clamp(0.0, max_sy);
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
                            let origin_x = f32::from(bounds.origin.x);
                            let origin_y = f32::from(bounds.origin.y);
                            let w = f32::from(bounds.size.width).max(1.0);
                            let h = f32::from(bounds.size.height).max(1.0);
                            let eff_pps = st.effective_pps(dur, w);
                            let sx = st.scroll_x_sec;
                            let sy = st.scroll_y.max(0.0);

                            let x_of = |t: f32| origin_x + 12.0 + (t - sx) * eff_pps;

                            // Pinned row backgrounds
                            window.paint_quad(gpui::fill(
                                Bounds::new(Point::new(px(origin_x), px(origin_y)), gpui::size(px(w), px(RULER_H))),
                                c(PANEL_BG),
                            ));
                            window.paint_quad(gpui::fill(
                                Bounds::new(Point::new(px(origin_x), px(origin_y + RULER_H)), gpui::size(px(w), px(EVENTS_ROW_H))),
                                c(SURFACE),
                            ));
                            window.paint_quad(gpui::fill(
                                Bounds::new(Point::new(px(origin_x), px(origin_y + RULER_H + EVENTS_ROW_H)), gpui::size(px(w), px(AUDIO_ROW_H))),
                                c_alpha(ACCENT_AUDIO, 0x10),
                            ));

                            // Adaptive exponential ruler ticks + vertical grid lines
                            let (step, sub) = nice_tick_step(eff_pps, st.time_unit, tps);
                            let vis_sec = (w - 24.0).max(40.0) / eff_pps;
                            let first_i = (sx / step).floor() as i32;
                            let last_i = ((sx + vis_sec + step) / step).ceil() as i32;
                            for i in first_i.max(0)..=last_i.min(first_i + 80) {
                                let t = i as f32 * step;
                                let tx = x_of(t);
                                if tx >= origin_x && tx <= origin_x + w {
                                    window.paint_quad(gpui::fill(
                                        Bounds::new(Point::new(px(tx), px(origin_y + RULER_H - 12.0)), gpui::size(px(1.0), px(12.0))),
                                        c_alpha(0xffffff, 0x45),
                                    ));
                                    window.paint_quad(gpui::fill(
                                        Bounds::new(Point::new(px(tx), px(origin_y + RULER_H)), gpui::size(px(1.0), px(h - RULER_H))),
                                        c_alpha(0xffffff, 0x0b),
                                    ));
                                }
                                if sub > 1 {
                                    for s in 1..sub {
                                        let st_t = t + step * (s as f32 / sub as f32);
                                        let stx = x_of(st_t);
                                        if stx >= origin_x && stx <= origin_x + w {
                                            window.paint_quad(gpui::fill(
                                                Bounds::new(Point::new(px(stx), px(origin_y + RULER_H - 6.0)), gpui::size(px(1.0), px(6.0))),
                                                c_alpha(0xffffff, 0x20),
                                            ));
                                        }
                                    }
                                }
                            }

                            // Duration end shading & marker line
                            let end_x = x_of(dur);
                            if end_x < origin_x + w {
                                let shade_x = end_x.max(origin_x);
                                window.paint_quad(gpui::fill(
                                    Bounds::new(
                                        Point::new(px(shade_x), px(origin_y + RULER_H)),
                                        gpui::size(px((origin_x + w - shade_x).max(0.0)), px(h - RULER_H)),
                                    ),
                                    c_alpha(0x000000, 0x38),
                                ));
                                if end_x >= origin_x {
                                    window.paint_quad(gpui::fill(
                                        Bounds::new(Point::new(px(end_x), px(origin_y)), gpui::size(px(1.5), px(h))),
                                        c_alpha(ACCENT_ANIMATION, 0x80),
                                    ));
                                }
                            }

                            // Markers in Events & Audio rows
                            for m in &markers_paint {
                                let t = if st.drag == TimelineDrag::DragMarker(m.index) {
                                    st.drag_time
                                } else {
                                    m.time
                                };
                                let mx = x_of(t);
                                if mx < origin_x - 10.0 || mx > origin_x + w + 10.0 {
                                    continue;
                                }
                                let my = origin_y + RULER_H + EVENTS_ROW_H * 0.5;
                                let is_sel = sel_marker == Some(m.index);
                                let col = if is_sel { c(ACCENT_PREFAB) } else { c(ACCENT_ANIMATION) };
                                match m.kind {
                                    TimelineMarkerKind::EventDiamond => {
                                        let mut db = PathBuilder::fill();
                                        db.move_to(Point::new(px(mx), px(my - 6.0)));
                                        db.line_to(Point::new(px(mx + 6.0), px(my)));
                                        db.line_to(Point::new(px(mx), px(my + 6.0)));
                                        db.line_to(Point::new(px(mx - 6.0), px(my)));
                                        db.close();
                                        if let Ok(p) = db.build() {
                                            window.paint_path(p, col);
                                        }
                                    }
                                    TimelineMarkerKind::NotifyCircle => {
                                        window.paint_quad(gpui::fill(
                                            Bounds::new(Point::new(px(mx - 5.0), px(my - 5.0)), gpui::size(px(10.0), px(10.0))),
                                            col,
                                        ));
                                    }
                                }
                                if m.has_audio {
                                    window.paint_quad(gpui::fill(
                                        Bounds::new(
                                            Point::new(px(mx), px(origin_y + RULER_H + EVENTS_ROW_H + 4.0)),
                                            gpui::size(px(14.0), px(14.0)),
                                        ),
                                        c(ACCENT_AUDIO),
                                    ));
                                }
                            }

                            // Body: Dopesheet or Curves
                            if st.view_mode == TimelineViewMode::Dopesheet {
                                for (row_i, (jid, ch_opt)) in bone_rows_paint.iter().enumerate() {
                                    let ry = origin_y + track_top_offset + (row_i as f32) * BONE_ROW_H - sy;
                                    if ry + BONE_ROW_H < origin_y + track_top_offset || ry > origin_y + h {
                                        continue;
                                    }
                                    // Subtle row separator
                                    window.paint_quad(gpui::fill(
                                        Bounds::new(Point::new(px(origin_x), px(ry + BONE_ROW_H - 1.0)), gpui::size(px(w), px(1.0))),
                                        c_alpha(0xffffff, 0x09),
                                    ));
                                    let Some(tr) = bone_tracks_paint.iter().find(|t| t.joint_id == *jid) else {
                                        continue;
                                    };
                                    let mid_y = ry + BONE_ROW_H * 0.5;
                                    let draw_diamonds = |keys: &[[f32; 4]], color: u32, sz: f32, win: &mut gpui::Window| {
                                        let col = c(color);
                                        for kf in keys {
                                            let kx = x_of(kf[0]);
                                            if kx < origin_x - 6.0 || kx > origin_x + w + 6.0 {
                                                continue;
                                            }
                                            let mut db = PathBuilder::fill();
                                            db.move_to(Point::new(px(kx), px(mid_y - sz)));
                                            db.line_to(Point::new(px(kx + sz), px(mid_y)));
                                            db.line_to(Point::new(px(kx), px(mid_y + sz)));
                                            db.line_to(Point::new(px(kx - sz), px(mid_y)));
                                            db.close();
                                            if let Ok(p) = db.build() {
                                                win.paint_path(p, col);
                                            }
                                        }
                                    };
                                    match ch_opt {
                                        None => {
                                            draw_diamonds(&tr.pos_keys, 0x64748b, 3.2, window);
                                            draw_diamonds(&tr.rot_keys, 0x94a3b8, 3.2, window);
                                            draw_diamonds(&tr.scale_keys, 0x64748b, 2.8, window);
                                        }
                                        Some(BoneTrackChannel::Position) => draw_diamonds(&tr.pos_keys, 0x38bdf8, 4.0, window),
                                        Some(BoneTrackChannel::Rotation) => draw_diamonds(&tr.rot_keys, 0x34d399, 4.0, window),
                                        Some(BoneTrackChannel::Scale) => draw_diamonds(&tr.scale_keys, 0xfbbf24, 4.0, window),
                                    }
                                }
                            } else if let Some((_, _, ref keys)) = curve_paint_data {
                                let c_top = origin_y + track_top_offset + 24.0;
                                let c_h = (h - track_top_offset - 34.0).max(24.0);
                                let mut min_v = f32::MAX;
                                let mut max_v = f32::MIN;
                                for kf in keys {
                                    for axis in 1..=3 {
                                        min_v = min_v.min(kf[axis]);
                                        max_v = max_v.max(kf[axis]);
                                    }
                                }
                                if !min_v.is_finite() || !max_v.is_finite() {
                                    min_v = -1.0;
                                    max_v = 1.0;
                                }
                                let span = (max_v - min_v).max(0.01);
                                let pad = span * 0.12;
                                let lo = min_v - pad;
                                let hi = max_v + pad;
                                let y_of = |v: f32| c_top + c_h * (1.0 - ((v - lo) / (hi - lo)).clamp(0.0, 1.0));

                                // Horizontal curve grid lines
                                for gi in 0..=4 {
                                    let gy = c_top + c_h * (gi as f32 / 4.0);
                                    window.paint_quad(gpui::fill(
                                        Bounds::new(Point::new(px(origin_x), px(gy)), gpui::size(px(w), px(1.0))),
                                        c_alpha(0xffffff, if gi == 2 { 0x1e } else { 0x0c }),
                                    ));
                                }

                                let axis_colors = [0xf87171u32, 0x4ade80u32, 0x60a5fau32];
                                for (axis_idx, &col_hex) in axis_colors.iter().enumerate() {
                                    if keys.len() >= 2 {
                                        let mut pb = PathBuilder::stroke(px(1.6));
                                        let mut started = false;
                                        for kf in keys {
                                            let pt = Point::new(px(x_of(kf[0])), px(y_of(kf[axis_idx + 1])));
                                            if !started {
                                                pb.move_to(pt);
                                                started = true;
                                            } else {
                                                pb.line_to(pt);
                                            }
                                        }
                                        if let Ok(path) = pb.build() {
                                            window.paint_path(path, c(col_hex));
                                        }
                                    }
                                    for kf in keys {
                                        let kx = x_of(kf[0]);
                                        if kx < origin_x - 4.0 || kx > origin_x + w + 4.0 {
                                            continue;
                                        }
                                        let ky = y_of(kf[axis_idx + 1]);
                                        window.paint_quad(gpui::fill(
                                            Bounds::new(Point::new(px(kx - 2.5), px(ky - 2.5)), gpui::size(px(5.0), px(5.0))),
                                            c(col_hex),
                                        ));
                                    }
                                }
                            }

                            // Playhead vertical line + head cap
                            let ph_t = if st.drag == TimelineDrag::ScrubPlayhead {
                                st.drag_time
                            } else {
                                current_time
                            };
                            let ph_x = x_of(ph_t);
                            if ph_x >= origin_x - 2.0 && ph_x <= origin_x + w + 2.0 {
                                window.paint_quad(gpui::fill(
                                    Bounds::new(Point::new(px(ph_x - 1.0), px(origin_y)), gpui::size(px(2.0), px(h))),
                                    c(ACCENT_PREFAB),
                                ));
                                window.paint_quad(gpui::fill(
                                    Bounds::new(Point::new(px(ph_x - 5.0), px(origin_y + 2.0)), gpui::size(px(10.0), px(RADIUS_SM + 4.0))),
                                    c(ACCENT_PREFAB),
                                ));
                            }
                        },
                    )
                    .size_full(),
                )
                .children(ruler_labels.into_iter().map(|(x, lbl)| {
                    div()
                        .absolute()
                        .left(px(x + 3.0))
                        .top(px(3.0))
                        .text_size(px(9.5))
                        .text_color(c(TEXT_MUTED))
                        .child(lbl)
                }))
                .children(curve_header_chip),
        )
        // Bottom horizontal scrollbar track + draggable thumb
        .child(
            div()
                .id(ElementId::Name(format!("{id_prefix}-hscroll").into()))
                .h(px(SCROLLBAR_H))
                .w_full()
                .bg(c(PANEL_BG))
                .border_t_1()
                .border_color(c(BORDER_SUBTLE))
                .relative()
                .cursor_pointer()
                .on_mouse_down(MouseButton::Left, move |ev: &MouseDownEvent, _, cx| {
                    let mut st = st_sb_down.borrow_mut();
                    let cw = f32::from(st.bounds.size.width).max(60.0);
                    let eff_pps = st.effective_pps(dur, cw);
                    let tot = (dur + 0.25).max(cw / eff_pps);
                    let rel_x = (f32::from(ev.position.x - st.bounds.origin.x)).clamp(0.0, cw);
                    let thumb_l = (st.scroll_x_sec / tot) * cw;
                    let thumb_w = ((cw / eff_pps) / tot * cw).clamp(16.0, cw);
                    if rel_x < thumb_l || rel_x > thumb_l + thumb_w {
                        st.scroll_x_sec = ((rel_x - thumb_w * 0.5) / cw) * tot;
                        st.clamp_scroll_x(dur, cw);
                    }
                    st.drag = TimelineDrag::DragHScrollThumb;
                    st.drag_start_x = f32::from(ev.position.x);
                    st.drag_start_scroll_x = st.scroll_x_sec;
                    ACTIVE_TIMELINE_DRAG.with(|cell| {
                        *cell.borrow_mut() = Some(ActiveGlobalTimelineDrag {
                            state: st_sb_down.clone(),
                            duration: dur,
                            on_scrub: Rc::new(|_, _| {}),
                            on_move_marker: Rc::new(|_, _, _| {}),
                        });
                    });
                    cx.refresh_windows();
                })
                .child(
                    div()
                        .absolute()
                        .top(px(2.0))
                        .bottom(px(2.0))
                        .left(px(thumb_start_frac * canvas_w))
                        .w(px((thumb_frac * canvas_w).max(20.0)))
                        .rounded(px(4.0))
                        .bg(c_alpha(0x94a3b8, 0x66))
                        .hover(|s| s.bg(c_alpha(0xcbd5e1, 0x99))),
                ),
        );

    div()
        .size_full()
        .min_h(px(140.0))
        .bg(c(BG))
        .border_t_1()
        .border_color(c(BORDER_SUBTLE))
        .flex()
        .flex_col()
        .child(transport)
        .child(
            div()
                .flex_1()
                .min_h_0()
                .flex()
                .flex_row()
                .child(left_col)
                .child(right_col),
        )
        .into_any_element()
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn nice_tick_step_scales_exponentially() {
        let (s_zoom_out, _) = nice_tick_step(15.0, TimelineTimeUnit::Seconds, 30.0);
        let (s_zoom_in, _) = nice_tick_step(600.0, TimelineTimeUnit::Seconds, 30.0);
        assert!(s_zoom_out > s_zoom_in * 10.0);

        let (f_step, _) = nice_tick_step(80.0, TimelineTimeUnit::Frames, 24.0);
        assert!(f_step > 0.0);
    }

    #[test]
    fn zoom_at_time_preserves_anchor() {
        let mut st = AnimTimelineState::default();
        st.pixels_per_second = Some(100.0);
        st.scroll_x_sec = 0.5;
        let cursor_rel = 112.0; // 100px past 12px margin => anchor = 1.5s
        st.zoom_at_time(10.0, 500.0, cursor_rel, 2.0);
        let new_pps = st.pixels_per_second.unwrap();
        let new_anchor = st.scroll_x_sec + (cursor_rel - 12.0) / new_pps;
        assert!((new_anchor - 1.5).abs() < 0.01);
    }
}
