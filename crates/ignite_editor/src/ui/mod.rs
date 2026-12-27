//! Reusable GPUI widgets and interaction primitives used by editor panels.

pub mod asset_slot;
pub mod canvases;
pub mod code_view;
pub mod color_picker;
pub mod context_menu;
pub mod controls;
pub mod dock;
pub mod drag_number;
pub mod icons;
pub mod modal;
pub mod motion;
pub mod mouse_capture;
pub mod numeric_input;
pub mod overlay;
pub mod panel_layout;
pub mod popover;
pub mod property_row;
pub mod scrollbar;
pub mod sidebar_dock;
pub mod stage;
pub mod text_input;
pub mod theme;
pub mod thumbnail_cache;
pub mod tooltip;
pub mod tree_view;
pub mod unsaved_assets;

pub(crate) fn surface_entrance_animation() -> gpui::Animation {
    motion::popup_entrance_animation()
}

/// Converts an RGBA8 pixel buffer into a GPUI `RenderImage` (which expects BGRA8).
///
/// Returns `None` when the dimensions do not match the supplied pixel buffer.
pub fn rgba_to_gpui_render_image(
    width: u32,
    height: u32,
    mut rgba: Vec<u8>,
) -> Option<std::sync::Arc<gpui::RenderImage>> {
    for px in rgba.chunks_exact_mut(4) {
        px.swap(0, 2);
    }
    let buf = image::RgbaImage::from_raw(width, height, rgba)?;
    Some(std::sync::Arc::new(gpui::RenderImage::new(
        smallvec::smallvec![image::Frame::new(buf)],
    )))
}

#[cfg(test)]
mod tests {
    use super::rgba_to_gpui_render_image;

    #[test]
    fn rgba_to_gpui_render_image_swaps_red_and_blue() {
        let img =
            rgba_to_gpui_render_image(1, 1, vec![180, 90, 40, 255]).expect("valid 1x1 RGBA buffer");
        let bytes = img.as_bytes(0).expect("frame 0 bytes");
        assert_eq!(bytes, &[40, 90, 180, 255]);
    }
}
