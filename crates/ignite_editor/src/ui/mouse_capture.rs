#![allow(dead_code)]

//! Shared Windows cursor visibility, clipping, and relative-delta capture helper
//! used by both the Scene `ViewportPanel` and runtime `GameViewportPanel`.

#[cfg(target_os = "windows")]
mod sys {
    #[repr(C)]
    #[derive(Clone, Copy, Default)]
    pub struct POINT {
        pub x: i32,
        pub y: i32,
    }

    #[repr(C)]
    #[derive(Clone, Copy, Default)]
    pub struct RECT {
        pub left: i32,
        pub top: i32,
        pub right: i32,
        pub bottom: i32,
    }

    unsafe extern "system" {
        pub fn ShowCursor(bShow: i32) -> i32;
        pub fn GetCursorPos(lpPoint: *mut POINT) -> i32;
        pub fn SetCursorPos(X: i32, Y: i32) -> i32;
        pub fn ClipCursor(lpRect: *const RECT) -> i32;
        pub fn GetAsyncKeyState(vKey: i32) -> i16;
    }

    pub fn is_vk_down(vkey: i32) -> Option<bool> {
        Some(unsafe { (GetAsyncKeyState(vkey) as u16 & 0x8000) != 0 })
    }

    pub fn get_cursor_pos() -> Option<(i32, i32)> {
        let mut pt = POINT::default();
        if unsafe { GetCursorPos(&mut pt) } != 0 {
            Some((pt.x, pt.y))
        } else {
            None
        }
    }

    pub fn set_cursor_pos(x: i32, y: i32) {
        unsafe {
            let _ = SetCursorPos(x, y);
        }
    }

    pub fn clip_cursor_box(cx: i32, cy: i32, half_extent: i32) {
        let r = RECT {
            left: cx - half_extent,
            top: cy - half_extent,
            right: cx + half_extent,
            bottom: cy + half_extent,
        };
        unsafe {
            let _ = ClipCursor(&r);
        }
    }

    pub fn unclip_cursor() {
        unsafe {
            let _ = ClipCursor(std::ptr::null());
        }
    }

    pub fn hide_cursor() {
        unsafe {
            for _ in 0..8 {
                if ShowCursor(0) < 0 {
                    break;
                }
            }
        }
    }

    pub fn show_cursor() {
        unsafe {
            for _ in 0..8 {
                if ShowCursor(1) >= 0 {
                    break;
                }
            }
        }
    }
}

#[cfg(not(target_os = "windows"))]
mod sys {
    pub fn is_vk_down(_vkey: i32) -> Option<bool> {
        None
    }
    pub fn get_cursor_pos() -> Option<(i32, i32)> {
        None
    }
    pub fn set_cursor_pos(_x: i32, _y: i32) {}
    pub fn clip_cursor_box(_cx: i32, _cy: i32, _half_extent: i32) {}
    pub fn unclip_cursor() {}
    pub fn hide_cursor() {}
    pub fn show_cursor() {}
}

pub fn is_vk_down(vkey: i32) -> Option<bool> {
    sys::is_vk_down(vkey)
}

pub fn get_cursor_pos() -> Option<(i32, i32)> {
    sys::get_cursor_pos()
}

pub fn set_cursor_pos(x: i32, y: i32) {
    sys::set_cursor_pos(x, y);
}

pub fn hide_cursor() {
    sys::hide_cursor();
}

pub fn show_cursor() {
    sys::show_cursor();
}

/// Manages OS cursor hiding, confining, and center-warp delta polling.
/// Always restores cursor visibility and unclips on `end()` or `Drop`.
pub struct CursorCaptureState {
    active: bool,
    cursor_hidden: bool,
    anchor: (i32, i32),
}

impl Default for CursorCaptureState {
    fn default() -> Self {
        Self {
            active: false,
            cursor_hidden: false,
            anchor: (0, 0),
        }
    }
}

impl CursorCaptureState {
    pub fn is_active(&self) -> bool {
        self.active
    }

    pub fn anchor(&self) -> (i32, i32) {
        self.anchor
    }

    pub fn begin(&mut self, anchor_x: i32, anchor_y: i32) {
        self.anchor = (anchor_x, anchor_y);
        if !self.cursor_hidden {
            sys::hide_cursor();
            self.cursor_hidden = true;
        }
        sys::clip_cursor_box(anchor_x, anchor_y, 64);
        sys::set_cursor_pos(anchor_x, anchor_y);
        self.active = true;
    }

    pub fn poll_delta(&mut self) -> Option<(f32, f32)> {
        if !self.active {
            return None;
        }
        let (cx, cy) = sys::get_cursor_pos()?;
        let dx = (cx - self.anchor.0) as f32;
        let dy = (cy - self.anchor.1) as f32;
        if dx != 0.0 || dy != 0.0 {
            sys::set_cursor_pos(self.anchor.0, self.anchor.1);
            Some((dx, dy))
        } else {
            None
        }
    }

    pub fn end(&mut self) {
        if self.active {
            sys::unclip_cursor();
            self.active = false;
        }
        if self.cursor_hidden {
            sys::show_cursor();
            self.cursor_hidden = false;
        }
    }
}

impl Drop for CursorCaptureState {
    fn drop(&mut self) {
        self.end();
    }
}
