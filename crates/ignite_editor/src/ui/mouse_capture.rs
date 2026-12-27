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
        pub fn ClientToScreen(hWnd: isize, lpPoint: *mut POINT) -> i32;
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

    pub fn client_to_screen(hwnd: isize, x: i32, y: i32) -> Option<(i32, i32)> {
        if hwnd == 0 {
            return None;
        }
        let mut pt = POINT { x, y };
        if unsafe { ClientToScreen(hwnd, &mut pt) } != 0 {
            Some((pt.x, pt.y))
        } else {
            None
        }
    }

    pub fn clip_cursor_rect(left: i32, top: i32, right: i32, bottom: i32) {
        let r = RECT {
            left,
            top,
            right: right.max(left + 1),
            bottom: bottom.max(top + 1),
        };
        unsafe {
            let _ = ClipCursor(&r);
        }
    }

    pub fn clip_cursor_box(cx: i32, cy: i32, half_extent: i32) {
        clip_cursor_rect(
            cx - half_extent,
            cy - half_extent,
            cx + half_extent,
            cy + half_extent,
        );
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
    pub fn client_to_screen(_hwnd: isize, _x: i32, _y: i32) -> Option<(i32, i32)> {
        None
    }
    pub fn clip_cursor_rect(_left: i32, _top: i32, _right: i32, _bottom: i32) {}
    pub fn clip_cursor_box(_cx: i32, _cy: i32, _half_extent: i32) {}
    pub fn unclip_cursor() {}
    pub fn hide_cursor() {}
    pub fn show_cursor() {}
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct ScreenRect {
    pub left: i32,
    pub top: i32,
    pub right: i32,
    pub bottom: i32,
}

impl ScreenRect {
    pub fn center(&self) -> (i32, i32) {
        ((self.left + self.right) / 2, (self.top + self.bottom) / 2)
    }
}

/// Converts logical GPUI client bounds `(x, y, w, h)` to physical Win32 screen coordinates.
pub fn client_bounds_to_screen_rect(
    hwnd: isize,
    x: f32,
    y: f32,
    w: f32,
    h: f32,
    scale_factor: f32,
) -> Option<ScreenRect> {
    if hwnd == 0 || w <= 1.0 || h <= 1.0 {
        return None;
    }
    let sf = scale_factor.max(0.5);
    let (left, top) = sys::client_to_screen(hwnd, (x * sf).round() as i32, (y * sf).round() as i32)?;
    let (right, bottom) = sys::client_to_screen(
        hwnd,
        ((x + w) * sf).round() as i32,
        ((y + h) * sf).round() as i32,
    )?;
    if right <= left + 4 || bottom <= top + 4 {
        return None;
    }
    Some(ScreenRect {
        left,
        top,
        right,
        bottom,
    })
}

pub fn clip_cursor_rect(rect: &ScreenRect) {
    sys::clip_cursor_rect(rect.left, rect.top, rect.right, rect.bottom);
}

pub fn unclip_cursor() {
    sys::unclip_cursor();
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

/// Manages OS cursor visibility, clipping inside a screen rect, and center-warp delta polling.
/// Always restores cursor visibility and unclips on `end()` or `Drop`.
pub struct CursorCaptureState {
    active: bool,
    locked_hidden: bool,
    cursor_hidden: bool,
    anchor: (i32, i32),
    last_clip: Option<ScreenRect>,
}

impl Default for CursorCaptureState {
    fn default() -> Self {
        Self {
            active: false,
            locked_hidden: false,
            cursor_hidden: false,
            anchor: (0, 0),
            last_clip: None,
        }
    }
}

impl CursorCaptureState {
    pub fn is_active(&self) -> bool {
        self.active
    }

    pub fn is_locked_hidden(&self) -> bool {
        self.locked_hidden
    }

    pub fn anchor(&self) -> (i32, i32) {
        self.anchor
    }

    pub fn begin(&mut self, anchor_x: i32, anchor_y: i32) {
        self.lock_and_hide(
            ScreenRect {
                left: anchor_x - 64,
                top: anchor_y - 64,
                right: anchor_x + 64,
                bottom: anchor_y + 64,
            },
            Some((anchor_x, anchor_y)),
        );
    }

    /// Confines the OS cursor inside `rect` while keeping it VISIBLE (for Pause menus / UI clicks).
    pub fn confine_visible(&mut self, rect: ScreenRect) {
        if self.cursor_hidden {
            sys::show_cursor();
            self.cursor_hidden = false;
        }
        if !self.active || self.last_clip != Some(rect) {
            sys::clip_cursor_rect(rect.left, rect.top, rect.right, rect.bottom);
            self.last_clip = Some(rect);
        }
        self.anchor = rect.center();
        self.locked_hidden = false;
        self.active = true;
    }

    /// Hides the OS cursor, confines it inside `rect`, and enables center-warp delta polling.
    /// Returns `true` when the cursor was warped on entry/rect change so callers skip that frame's delta.
    pub fn lock_and_hide(&mut self, rect: ScreenRect, explicit_anchor: Option<(i32, i32)>) -> bool {
        let was_locked = self.locked_hidden;
        let rect_changed = !self.active || self.last_clip != Some(rect);
        let anchor = explicit_anchor.unwrap_or_else(|| rect.center());
        if !self.cursor_hidden {
            sys::hide_cursor();
            self.cursor_hidden = true;
        }
        if rect_changed {
            sys::clip_cursor_rect(rect.left, rect.top, rect.right, rect.bottom);
            self.last_clip = Some(rect);
        }
        let warped = !was_locked || rect_changed;
        if warped {
            self.anchor = anchor;
            sys::set_cursor_pos(anchor.0, anchor.1);
            if let Some(actual) = sys::get_cursor_pos() {
                self.anchor = actual;
            }
        }
        self.locked_hidden = true;
        self.active = true;
        warped
    }

    pub fn poll_delta(&mut self) -> Option<(f32, f32)> {
        if !self.active || !self.locked_hidden {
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
            self.locked_hidden = false;
            self.last_clip = None;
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
