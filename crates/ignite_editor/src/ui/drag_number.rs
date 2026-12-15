#![allow(dead_code)]

//! Numeric text fields with drag scrubbing and shared pointer-edit tracking.

use std::cell::RefCell;
use std::rc::Rc;

use gpui::{
    AnyElement, App, ElementId, Entity, InteractiveElement, MouseButton, MouseDownEvent,
    MouseMoveEvent, ParentElement, Render, SharedString, Styled, Subscription, Window, div,
    prelude::*, px,
};

use crate::ui::numeric_input::format_compact_float;
use crate::ui::overlay::notify_numeric_host_views;
use crate::ui::text_input::TextInput;
use crate::ui::theme::{
    ACCENT_CAMERA, BORDER, BORDER_STRONG, BTN_BG, BTN_HOVER, FONT_MONO, RADIUS_SM, SURFACE, TEXT,
    c, font_xs,
};

#[derive(Clone)]
struct GlobalScrub {
    key: String,
    start_x: f32,
    start_val: f32,
    last_val: f32,
    init_text: String,
    step: f32,
    min_v: f32,
    max_v: f32,
    integer_mode: bool,
    did_drag: bool,
    apply: Rc<dyn Fn(f32, &mut App)>,
}

/// Text-input wrapper that supports horizontal drag-to-adjust editing.
pub struct DragNumberInputView {
    pub input: Entity<TextInput>,
    _sub: Subscription,
}

impl DragNumberInputView {
    /// Wraps an existing text input with numeric scrubbing behavior.
    pub fn new(input: Entity<TextInput>, cx: &mut gpui::Context<Self>) -> Self {
        let _sub = cx.observe(&input, |_, _, cx| cx.notify());
        Self { input, _sub }
    }
}

impl Render for DragNumberInputView {
    fn render(&mut self, window: &mut Window, cx: &mut gpui::Context<Self>) -> impl IntoElement {
        self.input.update(cx, |ti, cx| ti.render_input(window, cx))
    }
}

#[derive(Clone)]
struct GlobalEditSession {
    key: String,
    view: Entity<DragNumberInputView>,
    input: Entity<TextInput>,
    min_v: f32,
    max_v: f32,
    integer_mode: bool,
    apply: Rc<dyn Fn(f32, &mut App)>,
}

#[derive(Default)]
struct GlobalNumericState {
    active_scrub: Option<GlobalScrub>,
    editing: Option<GlobalEditSession>,
}

thread_local! {
    static GLOBAL_NUMERIC: RefCell<GlobalNumericState> = RefCell::new(GlobalNumericState::default());
}

fn format_display_value(value: f32, integer_mode: bool, unit: &str) -> String {
    let base = if integer_mode {
        format!("{}", value.round() as i64)
    } else {
        format_compact_float(value)
    };
    if unit.is_empty() {
        base
    } else {
        format!("{base} {unit}")
    }
}

fn format_edit_seed(value: f32, integer_mode: bool) -> String {
    if integer_mode {
        format!("{}", value.round() as i64)
    } else {
        format_compact_float(value)
    }
}

fn parse_and_clamp(raw: &str, min_v: f32, max_v: f32, integer_mode: bool) -> Option<f32> {
    let trimmed = raw.trim();
    if trimmed.is_empty() {
        return None;
    }
    let v = trimmed.parse::<f32>().ok()?;
    if !v.is_finite() {
        return None;
    }
    let clamped = v.clamp(min_v, max_v);
    Some(if integer_mode {
        clamped.round()
    } else {
        clamped
    })
}

/// Cancels and clears the active global numeric edit.
pub fn dismiss_global_numeric_edit() {
    GLOBAL_NUMERIC.with(|g| {
        g.borrow_mut().editing = None;
    });
}

/// Commits the active numeric edit and returns whether an edit was present.
pub fn commit_global_numeric_edit(cx: &mut App) -> bool {
    let session = GLOBAL_NUMERIC.with(|g| g.borrow_mut().editing.take());
    if let Some(s) = session {
        let raw = s.input.read(cx).value.clone();
        if let Some(v) = parse_and_clamp(&raw, s.min_v, s.max_v, s.integer_mode) {
            (s.apply)(v, cx);
        }
        notify_numeric_host_views(cx);
        return true;
    }
    false
}

/// Reports whether the global numeric editor currently owns focus.
pub fn is_global_numeric_focused(window: &Window, cx: &App) -> bool {
    GLOBAL_NUMERIC.with(|g| {
        g.borrow()
            .editing
            .as_ref()
            .is_some_and(|s| s.input.read(cx).focus_handle.is_focused(window))
    })
}

/// Updates the active numeric value while the pointer is being dragged.
pub fn handle_global_numeric_mouse_move(ev: &MouseMoveEvent, cx: &mut App) -> bool {
    if ev.pressed_button != Some(MouseButton::Left) {
        let taken = GLOBAL_NUMERIC.with(|g| g.borrow_mut().active_scrub.take());
        if let Some(s) = taken {
            if s.did_drag {
                (s.apply)(s.last_val, cx);
            }
            notify_numeric_host_views(cx);
        }
        return false;
    }

    let apply_call = GLOBAL_NUMERIC.with(|g| {
        let mut st = g.borrow_mut();
        let scrub = st.active_scrub.as_mut()?;
        let dx = f32::from(ev.position.x) - scrub.start_x;
        if dx.abs() > 3.0 {
            scrub.did_drag = true;
        }
        if !scrub.did_drag {
            return Some(None);
        }
        let delta_steps = dx / 5.0;
        let mut next = (scrub.start_val + delta_steps * scrub.step).clamp(scrub.min_v, scrub.max_v);
        if scrub.integer_mode {
            next = next.round();
        }
        scrub.last_val = next;
        Some(Some((next, scrub.apply.clone())))
    });

    match apply_call {
        Some(Some((next, apply))) => {
            (apply)(next, cx);
            notify_numeric_host_views(cx);
            true
        }
        Some(None) => true,
        None => false,
    }
}

/// Finishes a pointer-driven numeric edit when the mouse button is released.
pub fn handle_global_numeric_mouse_up(window: &mut Window, cx: &mut App) -> bool {
    let taken = GLOBAL_NUMERIC.with(|g| g.borrow_mut().active_scrub.take());
    let Some(s) = taken else {
        return false;
    };

    if s.did_drag {
        (s.apply)(s.last_val, cx);
        notify_numeric_host_views(cx);
        return true;
    }

    // Clicked without dragging -> open inline TextInput focused for keyboard editing.
    let key_submit = s.key.clone();
    let key_cancel = s.key.clone();
    let apply_submit = s.apply.clone();
    let min_v = s.min_v;
    let max_v = s.max_v;
    let integer_mode = s.integer_mode;

    let ti = cx.new(|cx| {
        let mut input = TextInput::new("", cx)
            .with_value(s.init_text.clone())
            .with_compact(true)
            .with_monospace(true)
            .with_numeric_filter(integer_mode)
            .on_submit(move |txt, _win, cx| {
                let is_same = GLOBAL_NUMERIC.with(|g| {
                    let mut st = g.borrow_mut();
                    if st.editing.as_ref().is_some_and(|e| e.key == key_submit) {
                        st.editing = None;
                        true
                    } else {
                        false
                    }
                });
                if is_same {
                    if let Some(v) = parse_and_clamp(txt, min_v, max_v, integer_mode) {
                        (apply_submit)(v, cx);
                    }
                    notify_numeric_host_views(cx);
                }
            })
            .on_cancel(move |_win, cx| {
                GLOBAL_NUMERIC.with(|g| {
                    let mut st = g.borrow_mut();
                    if st.editing.as_ref().is_some_and(|e| e.key == key_cancel) {
                        st.editing = None;
                    }
                });
                notify_numeric_host_views(cx);
            });
        input.select_all_on_focus = true;
        input.select_all();
        input
    });

    let fh = ti.read(cx).focus_handle.clone();
    window.focus(&fh, cx);
    let view = cx.new(|cx| DragNumberInputView::new(ti.clone(), cx));

    GLOBAL_NUMERIC.with(|g| {
        g.borrow_mut().editing = Some(GlobalEditSession {
            key: s.key,
            view,
            input: ti,
            min_v: s.min_v,
            max_v: s.max_v,
            integer_mode: s.integer_mode,
            apply: s.apply,
        });
    });
    notify_numeric_host_views(cx);
    true
}

/// Reusable numeric drag-to-scrub & click-to-type box matching Camera component controls.
#[allow(clippy::too_many_arguments)]
/// Renders a drag-adjustable numeric input with the supplied range and callbacks.
pub fn ui_drag_number(
    id: impl Into<SharedString>,
    value: f32,
    step: f32,
    min_v: f32,
    max_v: f32,
    unit: &'static str,
    width_px: Option<f32>,
    integer_mode: bool,
    on_change: impl Fn(f32, &mut App) + 'static,
) -> AnyElement {
    let key: SharedString = id.into();
    let key_str = key.to_string();

    let (is_scrubbing, active_editor) = GLOBAL_NUMERIC.with(|g| {
        let st = g.borrow();
        let scrub = st.active_scrub.as_ref().is_some_and(|s| s.key == key_str);
        let edit = st
            .editing
            .as_ref()
            .filter(|e| e.key == key_str)
            .map(|e| e.view.clone());
        (scrub, edit)
    });

    if let Some(view) = active_editor {
        let mut box_div = div()
            .id(ElementId::Name(format!("dn-edit-{key}").into()))
            .h(px(22.0));
        box_div = match width_px {
            Some(w) => box_div.w(px(w)),
            None => box_div.min_w(px(64.0)).flex_1(),
        };
        return box_div.child(view).into_any_element();
    }

    let apply: Rc<dyn Fn(f32, &mut App)> = Rc::new(on_change);
    let init_text = format_edit_seed(value, integer_mode);
    let display = format_display_value(value, integer_mode, unit);
    let step_safe = if step.abs() > 1e-6 { step.abs() } else { 0.05 };
    let key_down = key_str.clone();

    let mut pill = div()
        .id(ElementId::Name(format!("dn-box-{key}").into()))
        .h(px(20.0));
    pill = match width_px {
        Some(w) => pill.w(px(w)),
        None => pill.min_w(px(64.0)).flex_1(),
    };
    pill.px_1p5()
        .rounded(px(RADIUS_SM))
        .bg(c(SURFACE))
        .border_1()
        .border_color(c(if is_scrubbing { ACCENT_CAMERA } else { BORDER }))
        .hover(|s| s.border_color(c(BORDER_STRONG)))
        .flex()
        .items_center()
        .justify_center()
        .overflow_hidden()
        .cursor_ew_resize()
        .font_family(FONT_MONO)
        .text_size(font_xs())
        .text_color(c(TEXT))
        .on_mouse_down(MouseButton::Left, move |ev: &MouseDownEvent, _, cx| {
            cx.stop_propagation();
            // Commit any previously open inline numeric editor before starting this scrub.
            let _ = commit_global_numeric_edit(cx);
            GLOBAL_NUMERIC.with(|g| {
                g.borrow_mut().active_scrub = Some(GlobalScrub {
                    key: key_down.clone(),
                    start_x: f32::from(ev.position.x),
                    start_val: value,
                    last_val: value,
                    init_text: init_text.clone(),
                    step: step_safe,
                    min_v,
                    max_v,
                    integer_mode,
                    did_drag: false,
                    apply: apply.clone(),
                });
            });
            notify_numeric_host_views(cx);
        })
        .child(display)
        .into_any_element()
}

fn dn_mini_btn(
    id: ElementId,
    label: &'static str,
    on_click: impl Fn(&mut App) + 'static,
) -> AnyElement {
    div()
        .id(id)
        .w(px(18.0))
        .h(px(18.0))
        .rounded(px(RADIUS_SM))
        .bg(c(BTN_BG))
        .hover(|s| s.bg(c(BTN_HOVER)))
        .flex()
        .items_center()
        .justify_center()
        .text_size(font_xs())
        .text_color(c(TEXT))
        .cursor_pointer()
        .on_mouse_down(MouseButton::Left, |_, _, cx| cx.stop_propagation())
        .on_click(move |_, _, cx| {
            let _ = commit_global_numeric_edit(cx);
            on_click(cx);
            notify_numeric_host_views(cx);
        })
        .child(label)
        .into_any_element()
}

/// Decrement / Increment stepper whose center box ALSO supports dragging and direct keyboard editing.
#[allow(clippy::too_many_arguments)]
/// Renders a drag-adjustable numeric input with increment/decrement controls.
pub fn ui_drag_number_with_steppers(
    id: impl Into<SharedString>,
    value: f32,
    step: f32,
    min_v: f32,
    max_v: f32,
    unit: &'static str,
    width_px: Option<f32>,
    integer_mode: bool,
    on_change: impl Fn(f32, &mut App) + 'static,
) -> AnyElement {
    let key: SharedString = id.into();
    let apply: Rc<dyn Fn(f32, &mut App)> = Rc::new(on_change);
    let a_dec = apply.clone();
    let a_inc = apply.clone();
    let a_box = apply;
    let step_safe = if step.abs() > 1e-6 { step.abs() } else { 1.0 };

    div()
        .flex()
        .items_center()
        .gap_1()
        .child(dn_mini_btn(
            ElementId::Name(format!("{key}-dec").into()),
            "-",
            move |cx| {
                let mut next = (value - step_safe).clamp(min_v, max_v);
                if integer_mode {
                    next = next.round();
                }
                (a_dec)(next, cx);
            },
        ))
        .child(ui_drag_number(
            key.clone(),
            value,
            step_safe,
            min_v,
            max_v,
            unit,
            width_px,
            integer_mode,
            move |v, cx| (a_box)(v, cx),
        ))
        .child(dn_mini_btn(
            ElementId::Name(format!("{key}-inc").into()),
            "+",
            move |cx| {
                let mut next = (value + step_safe).clamp(min_v, max_v);
                if integer_mode {
                    next = next.round();
                }
                (a_inc)(next, cx);
            },
        ))
        .into_any_element()
}
