//! Shared label-and-control layout for inspector and asset editor properties.
//!
//! The caller owns the control and its callbacks. This module only arranges the
//! label and control, so editing and undo behavior stay with the owning panel.

use gpui::{AnyElement, IntoElement, ParentElement, Styled, div, prelude::*, px};

use crate::ui::theme::{TEXT_MUTED, TEXT_SECONDARY, c, font_xs};

/// Places a muted property label on the left and its control on the right.
pub fn property_row(label: impl Into<String>, control: impl IntoElement) -> AnyElement {
    property_row_with_style(label, control, None, TEXT_MUTED)
}

/// Uses the compact, fixed-height spacing used by component property lists.
pub fn compact_property_row(label: impl Into<String>, control: impl IntoElement) -> AnyElement {
    property_row_with_style(label, control, Some(22.0), TEXT_MUTED)
}

/// Uses the secondary label color and a fixed field height.
pub fn secondary_property_row(
    label: impl Into<String>,
    control: impl IntoElement,
    height: f32,
) -> AnyElement {
    property_row_with_style(label, control, Some(height), TEXT_SECONDARY)
}

/// Displays read-only metadata in the compact asset editor layout.
pub fn metadata_row(label: impl Into<String>, value: impl Into<String>) -> AnyElement {
    property_row_with_style(
        label,
        div()
            .text_size(font_xs())
            .text_color(c(TEXT_SECONDARY))
            .truncate()
            .child(value.into()),
        Some(20.0),
        TEXT_MUTED,
    )
}

fn property_row_with_style(
    label: impl Into<String>,
    control: impl IntoElement,
    height: Option<f32>,
    label_color: u32,
) -> AnyElement {
    // The row keeps the name and value aligned across different control types.
    let row = div()
        .flex()
        .items_center()
        .justify_between()
        .gap_2()
        .when_some(height, |row, height| row.h(px(height)));

    row.child(
        // Property name stays visually distinct from the editable value.
        div()
            .text_size(font_xs())
            .text_color(c(label_color))
            .child(label.into()),
    )
    // The caller supplies the actual widget, including its event handlers.
    .child(control)
    .into_any_element()
}
