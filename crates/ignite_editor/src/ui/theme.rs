#![allow(dead_code)]

//! Shared colors, typography, spacing, and styling primitives for editor UI.

use std::borrow::Cow;
use std::path::PathBuf;

use gpui::{App, BoxShadow, Pixels, Rgba, hsla, point, px, rgb, rgba};

// Shadcn Dark Monochrome (Zinc) palette matching ignite/engine/src/ignite/imgui/ui/ui_theme.hpp
pub const BG: u32 = 0x09090b;
pub const PANEL_BG: u32 = 0x0c0c0e;
pub const HEADER_BG: u32 = 0x111114;
pub const POPOVER_BG: u32 = 0x0f0f12;
pub const SURFACE: u32 = 0x141417;
pub const SURFACE_ELEVATED: u32 = 0x18181c;
pub const INPUT_BG: u32 = 0x121215;
pub const INPUT_HOVER: u32 = 0x18181b;

pub const BTN_BG: u32 = 0x18181b;
pub const BTN_HOVER: u32 = 0x27272a;
pub const BTN_ACTIVE: u32 = 0x3f3f46;

pub const PRIMARY_BG: u32 = 0xfafafa;
pub const PRIMARY_HOVER: u32 = 0xe4e4e7;
pub const PRIMARY_FG: u32 = 0x09090b;

pub const BORDER: u32 = 0x27272a;
pub const BORDER_SUBTLE: u32 = 0x1f1f23;
pub const BORDER_STRONG: u32 = 0x3f3f46;
pub const RING: u32 = 0xd4d4d8;

pub const TEXT: u32 = 0xfafafa;
pub const TEXT_SECONDARY: u32 = 0xd4d4d8;
pub const TEXT_MUTED: u32 = 0xa1a1aa;
pub const TEXT_DISABLED: u32 = 0x52525b;

pub const DANGER_BG: u32 = 0x7f1d1d;
pub const DANGER_HOVER: u32 = 0x991b1b;
pub const DANGER_BORDER: u32 = 0xdc2626;
pub const DANGER_TEXT: u32 = 0xfef2f2;

pub const HUD_GLASS: u32 = 0x09090bE0;
pub const BACKDROP_DIM: u32 = 0x00000088;
pub const DROP_HIGHLIGHT: u32 = 0x38bdf833;
pub const DROP_LINE: u32 = 0x38bdf8;

// 13 Semantic Accent Colors (matching UI::Accent in ui_theme.hpp)
pub const ACCENT_FOLDER: u32 = 0xf5bf42;
pub const ACCENT_SOURCE_MESH: u32 = 0x2FFF00;
pub const ACCENT_STATIC_MESH: u32 = 0x34d399;
pub const ACCENT_SKELETAL_MESH: u32 = 0xbc1140;
pub const ACCENT_SKELETON: u32 = 0x0057FF;
pub const ACCENT_CAMERA: u32 = 0x38bdf8;
pub const ACCENT_SCRIPT_CS: u32 = 0x60a5fa;
pub const ACCENT_SCRIPT_LUA: u32 = 0x818cf8;
pub const ACCENT_MATERIAL: u32 = 0xf472b6;
pub const ACCENT_ANIMATION: u32 = 0xc084fc;
pub const ACCENT_PHYSICS: u32 = 0x84e161;
pub const ACCENT_AUDIO: u32 = 0xfb923c;
pub const ACCENT_ENVIRONMENT: u32 = 0x22d3ee;
pub const ACCENT_PREFAB: u32 = 0x38ccfa;
pub const ACCENT_WIDGET: u32 = 0xe879f9;
pub const ACCENT_NETWORK: u32 = 0x2dd4bf;
pub const ACCENT_UNKNOWN_FILES: u32 = 0xf3f6f4;

// Status colors
pub const STATUS_SUCCESS: u32 = 0x22c55e;
pub const STATUS_WARNING: u32 = 0xf59e0b;
pub const STATUS_ERROR: u32 = 0xef4444;
pub const STATUS_INFO: u32 = 0x38bdf8;

// Axis Tag Colors
pub const AXIS_X: u32 = 0xef4444;
pub const AXIS_Y: u32 = 0x22c55e;
pub const AXIS_Z: u32 = 0x3b82f6;
pub const AXIS_W: u32 = 0xa855f7;

// Code Editor Syntax Highlighting Palette (C# & Lua)
pub const SYNTAX_KEYWORD: u32 = 0xc084fc;
pub const SYNTAX_TYPE: u32 = 0x38bdf8;
pub const SYNTAX_STRING: u32 = 0x86efac;
pub const SYNTAX_NUMBER: u32 = 0xfbbf24;
pub const SYNTAX_COMMENT: u32 = 0x6b7280;
pub const SYNTAX_ATTRIBUTE: u32 = 0xf472b6;
pub const SYNTAX_DIRECTIVE: u32 = 0xfb923c;
pub const CODE_LINE_ACTIVE: u32 = 0x1e293b;
pub const CODE_GUTTER_BG: u32 = 0x0b0b0e;
pub const CODE_SELECTION: u32 = 0x1d4ed8;
pub const CODE_WHITESPACE: u32 = 0x454550;
pub const CODE_INDENT_GUIDE: u32 = 0x27272e;

// Softened Rounded-Corner Scale
pub const RADIUS_XS: f32 = 3.0;
pub const RADIUS_SM: f32 = 4.0;
pub const RADIUS_MD: f32 = 6.0;
pub const RADIUS_LG: f32 = 8.0;
pub const RADIUS_FULL: f32 = 9999.0;

// Typography
pub const FONT_UI: &str = "Geist";
pub const FONT_MONO: &str = "Geist Mono";
pub const FONT_ICONS: &str = "lucide";

pub const FONT_XS: f32 = 11.0;
pub const FONT_SM: f32 = 12.0;
pub const FONT_MD: f32 = 13.0;
pub const FONT_LG: f32 = 14.0;

// Compact Bar & Control Metrics
pub const MENU_BAR_H: f32 = 30.0;
pub const WORKSPACE_BAR_H: f32 = 26.0;
pub const PANEL_HEADER_H: f32 = 28.0;
pub const ROW_H: f32 = 22.0;
pub const CONTROL_H_SM: f32 = 22.0;
pub const CONTROL_H_MD: f32 = 26.0;

/// Converts a packed RGB color into a GPUI color.
pub fn c(hex: u32) -> Rgba {
    rgb(hex)
}

/// Converts a packed RGBA color into a GPUI color.
pub fn ca(hex_rgba: u32) -> Rgba {
    rgba(hex_rgba)
}

/// Converts a packed RGB color and separate alpha byte into a GPUI color.
pub fn c_alpha(hex: u32, alpha: u8) -> Rgba {
    rgba((hex << 8) | (alpha as u32))
}

/// Returns the extra-small theme font size in GPUI pixels.
pub fn font_xs() -> Pixels {
    px(FONT_XS)
}

/// Returns the small theme font size in GPUI pixels.
pub fn font_sm() -> Pixels {
    px(FONT_SM)
}

/// Returns the medium theme font size in GPUI pixels.
pub fn font_md() -> Pixels {
    px(FONT_MD)
}

/// Returns the large theme font size in GPUI pixels.
pub fn font_lg() -> Pixels {
    px(FONT_LG)
}

/// Returns the shared shadow style for popovers.
pub fn shadow_popover() -> Vec<BoxShadow> {
    vec![BoxShadow {
        color: hsla(0.0, 0.0, 0.0, 0.45),
        offset: point(px(0.0), px(6.0)),
        blur_radius: px(16.0),
        spread_radius: px(0.0),
        inset: false,
    }]
}

/// Returns the shared shadow style for modal dialogs.
pub fn shadow_modal() -> Vec<BoxShadow> {
    vec![BoxShadow {
        color: hsla(0.0, 0.0, 0.0, 0.65),
        offset: point(px(0.0), px(12.0)),
        blur_radius: px(28.0),
        spread_radius: px(2.0),
        inset: false,
    }]
}

/// Returns the shared shadow style for HUD overlays.
pub fn shadow_hud() -> Vec<BoxShadow> {
    vec![BoxShadow {
        color: hsla(0.0, 0.0, 0.0, 0.35),
        offset: point(px(0.0), px(2.0)),
        blur_radius: px(8.0),
        spread_radius: px(0.0),
        inset: false,
    }]
}

fn find_fonts_dir() -> Option<PathBuf> {
    let mut candidates = Vec::new();
    if let Ok(exe) = std::env::current_exe() {
        if let Some(dir) = exe.parent() {
            candidates.push(dir.join("resources/fonts"));
        }
    }
    if let Ok(cwd) = std::env::current_dir() {
        candidates.push(cwd.join("resources/fonts"));
        candidates.push(cwd.join("ignite/editor/resources/fonts"));
    }
    candidates.push(PathBuf::from("resources/fonts"));
    candidates.into_iter().find(|p| p.is_dir())
}

/// Loads the bundled UI and icon fonts into the GPUI text system when available.
pub fn load_editor_fonts(cx: &App) {
    let Some(fonts_dir) = find_fonts_dir() else {
        log::warn!("Could not locate resources/fonts directory for Geist/Lucide fonts.");
        return;
    };

    let files = [
        "Geist-Regular.ttf",
        "Geist-Medium.ttf",
        "Geist-SemiBold.ttf",
        "Geist-Bold.ttf",
        "GeistMono-Regular.ttf",
        "lucide.ttf",
    ];

    let mut buffers: Vec<Cow<'static, [u8]>> = Vec::new();
    for file in files {
        let path = fonts_dir.join(file);
        match std::fs::read(&path) {
            Ok(bytes) => buffers.push(Cow::Owned(bytes)),
            Err(err) => log::warn!("Failed to read font '{}': {err}", path.display()),
        }
    }

    if !buffers.is_empty() {
        if let Err(err) = cx.text_system().add_fonts(buffers) {
            log::warn!("Failed to register editor fonts: {err:?}");
        } else {
            log::info!("Loaded editor fonts from '{}'", fonts_dir.display());
        }
    }
}
