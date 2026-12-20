//! Shared frames for panel toolbars and asset editor canvas headers.
//!
//! Panels supply their own buttons, titles and interaction handlers.

use gpui::{Div, Styled, div, px};

use crate::ui::theme::{BORDER_SUBTLE, HEADER_BG, PANEL_BG, c};

/// The standard header at the top of an editor panel.
pub fn panel_header() -> Div {
    header_frame(HEADER_BG)
}

/// The header above an asset editor's canvas or preview.
pub fn canvas_header() -> Div {
    header_frame(PANEL_BG)
}

/// Padded vertical stack for the cards in an asset editor's properties pane.
pub fn asset_property_stack() -> Div {
    div().p_3().flex().flex_col().gap_2()
}

fn header_frame(background: u32) -> Div {
    div()
        .h(px(30.0))
        .px_2()
        .bg(c(background))
        .border_b_1()
        .border_color(c(BORDER_SUBTLE))
        .flex()
        .items_center()
        .justify_between()
}
