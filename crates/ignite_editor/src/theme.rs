#![allow(dead_code)]

use gpui::{Pixels, Rgba, px, rgb, rgba};

// Shadcn Dark Monochrome (Zinc) palette matching ignite/engine/src/ignite/imgui/ui/ui_theme.hpp
pub const BG: u32 = 0x09090b;
pub const PANEL_BG: u32 = 0x0c0c0e;
pub const HEADER_BG: u32 = 0x111114;
pub const POPOVER_BG: u32 = 0x0f0f12;
pub const SURFACE: u32 = 0x141417;
pub const INPUT_BG: u32 = 0x121215;

pub const BTN_BG: u32 = 0x18181b;
pub const BTN_HOVER: u32 = 0x27272a;
pub const BTN_ACTIVE: u32 = 0x3f3f46;

pub const PRIMARY_BG: u32 = 0xfafafa;
pub const PRIMARY_FG: u32 = 0x09090b;

pub const BORDER: u32 = 0x27272a;
pub const BORDER_SUBTLE: u32 = 0x1f1f23;
pub const BORDER_STRONG: u32 = 0x3f3f46;

pub const TEXT: u32 = 0xfafafa;
pub const TEXT_SECONDARY: u32 = 0xd4d4d8;
pub const TEXT_MUTED: u32 = 0xa1a1aa;
pub const TEXT_DISABLED: u32 = 0x52525b;

pub const DANGER_BG: u32 = 0x3f1d1d;
pub const DANGER_HOVER: u32 = 0x5c2424;
pub const DANGER_TEXT: u32 = 0xfca5a5;

pub const HUD_GLASS: u32 = 0x09090bD8;

// Compact typography (11px - 15px)
pub const FONT_XS: f32 = 11.0;
pub const FONT_SM: f32 = 12.0;
pub const FONT_MD: f32 = 13.0;
pub const FONT_LG: f32 = 14.0;

// Compact bar & control metrics
pub const MENU_BAR_H: f32 = 26.0;
pub const PANEL_HEADER_H: f32 = 24.0;
pub const ROW_H: f32 = 20.0;

pub fn c(hex: u32) -> Rgba {
    rgb(hex)
}

pub fn ca(hex_rgba: u32) -> Rgba {
    rgba(hex_rgba)
}

pub fn font_xs() -> Pixels {
    px(FONT_XS)
}

pub fn font_sm() -> Pixels {
    px(FONT_SM)
}

pub fn font_md() -> Pixels {
    px(FONT_MD)
}

pub fn font_lg() -> Pixels {
    px(FONT_LG)
}
