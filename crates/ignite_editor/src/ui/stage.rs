//! Blender-style multi-stage workspace switcher rail.
//!
//! Each stage preserves its own center dock layout and Left/Right/Bottom sidebar
//! configuration so artists and programmers can switch cleanly between Editing,
//! Material, VFX, Scripting, Animation, Compositing, and Game Export.

use gpui::{
    AnimationExt, AnyElement, App, ElementId, InteractiveElement, ParentElement, Styled, Window,
    div, prelude::*, px,
};
use serde::{Deserialize, Serialize};

use crate::ui::controls::icon_button;
use crate::ui::icons::{Icon, lucide_icon};
use crate::ui::motion::{SPRING_SNAPPY, spring_to};
use crate::ui::theme::{
    ACCENT_CAMERA, ACCENT_ENVIRONMENT, ACCENT_MATERIAL, ACCENT_PREFAB, ACCENT_SCRIPT_LUA,
    ACCENT_SKELETAL_MESH, BORDER, BTN_ACTIVE, BTN_HOVER, FONT_UI, HEADER_BG, PANEL_BG,
    RADIUS_FULL, RADIUS_SM, STATUS_WARNING, TEXT, TEXT_MUTED, c, c_alpha,
};
use crate::ui::tooltip::TooltipExt;

/// Dedicated workspace stage, inspired by Blender's top workspace tabs.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq, Hash, Serialize, Deserialize)]
pub enum EditorStage {
    #[default]
    Editing,
    Material,
    Vfx,
    Scripting,
    Animation,
    Compositing,
    Export,
}

impl EditorStage {
    /// Ordered list of all editor stages displayed in the Stage Rail.
    pub const ALL: [EditorStage; 7] = [
        EditorStage::Editing,
        EditorStage::Material,
        EditorStage::Vfx,
        EditorStage::Scripting,
        EditorStage::Animation,
        EditorStage::Compositing,
        EditorStage::Export,
    ];

    /// Full stage name used in tooltips and layout headers.
    pub fn label(self) -> &'static str {
        match self {
            EditorStage::Editing => "Editing",
            EditorStage::Material => "Material",
            EditorStage::Vfx => "VFX",
            EditorStage::Scripting => "Scripting",
            EditorStage::Animation => "Animation",
            EditorStage::Compositing => "Compositing",
            EditorStage::Export => "Game Export",
        }
    }

    /// Compact micro-label rendered beneath the stage icon on the rail.
    pub fn short_label(self) -> &'static str {
        match self {
            EditorStage::Editing => "Edit",
            EditorStage::Material => "Mat",
            EditorStage::Vfx => "VFX",
            EditorStage::Scripting => "Code",
            EditorStage::Animation => "Anim",
            EditorStage::Compositing => "Comp",
            EditorStage::Export => "Export",
        }
    }

    /// Semantic icon representing the stage.
    pub fn icon(self) -> Icon {
        match self {
            EditorStage::Editing => Icon::Box,
            EditorStage::Material => Icon::Palette,
            EditorStage::Vfx => Icon::Flame,
            EditorStage::Scripting => Icon::Code,
            EditorStage::Animation => Icon::Film,
            EditorStage::Compositing => Icon::Sparkles,
            EditorStage::Export => Icon::Package,
        }
    }

    /// Accent color for the active stage pill and icon.
    pub fn accent_color(self) -> u32 {
        match self {
            EditorStage::Editing => ACCENT_CAMERA,
            EditorStage::Material => ACCENT_MATERIAL,
            EditorStage::Vfx => STATUS_WARNING,
            EditorStage::Scripting => ACCENT_SCRIPT_LUA,
            EditorStage::Animation => ACCENT_SKELETAL_MESH,
            EditorStage::Compositing => ACCENT_ENVIRONMENT,
            EditorStage::Export => ACCENT_PREFAB,
        }
    }

    /// Tooltip description explaining what the stage is configured for.
    pub fn description(self) -> &'static str {
        match self {
            EditorStage::Editing => "Scene Editing — Viewport, Hierarchy, Inspector & Assets",
            EditorStage::Material => "Material Stage — Dedicated Material Preview & Shader Graphs",
            EditorStage::Vfx => "VFX Stage — Particle Systems & Emitter Tuning",
            EditorStage::Scripting => "Scripting Stage — C# & Lua Code Workflow",
            EditorStage::Animation => "Animation Stage — Rig Preview & Bottom Animation Timeline",
            EditorStage::Compositing => "Compositing Stage — Camera Post-Processing & Render Settings",
            EditorStage::Export => "Game Export — Packaging, Platform Targets & Cook Settings",
        }
    }

    /// Automatic stage routing when double-clicking an asset in Content Browser or Asset Registry.
    pub fn stage_for_asset_type(asset_type: &str) -> Option<EditorStage> {
        match asset_type {
            "Material" | "Material2D" => Some(EditorStage::Material),
            "ParticleSystem" | "VfxEffect" => Some(EditorStage::Vfx),
            "CSharpScript" | "LuaScript" | "RmlDocument" | "RmlStyleSheet" => {
                Some(EditorStage::Scripting)
            }
            "SkeletalAnimation"
            | "AnimationMontage"
            | "AnimatorController"
            | "BlendSpace"
            | "Animation2D"
            | "AnimatorController2D"
            | "LocomotionController" => Some(EditorStage::Animation),
            "Scene" => Some(EditorStage::Editing),
            _ => None,
        }
    }
}

/// Which outer edge hosts the vertical Stage Switcher Rail (Left by default).
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq, Serialize, Deserialize)]
pub enum StageRailSide {
    #[default]
    Left,
    Right,
}

impl StageRailSide {
    /// Returns the opposite rail side.
    pub fn toggled(self) -> Self {
        match self {
            StageRailSide::Left => StageRailSide::Right,
            StageRailSide::Right => StageRailSide::Left,
        }
    }
}

/// Renders the vertical Stage Switcher Rail docked on Left (default) or Right.
pub fn render_stage_rail(
    active_stage: EditorStage,
    side: StageRailSide,
    on_select_stage: impl Fn(EditorStage, &mut Window, &mut App) + Clone + 'static,
    on_toggle_side: impl Fn(&mut Window, &mut App) + 'static,
) -> AnyElement {
    let buttons: Vec<AnyElement> = EditorStage::ALL
        .iter()
        .enumerate()
        .map(|(idx, &stage)| {
            let is_active = stage == active_stage;
            let accent = stage.accent_color();
            let on_sel = on_select_stage.clone();
            div()
                .id(ElementId::Name(format!("stage-rail-btn-{idx}").into()))
                .relative()
                .w(px(40.0))
                .py_1()
                .rounded(px(RADIUS_SM))
                .flex()
                .flex_col()
                .items_center()
                .justify_center()
                .gap_0p5()
                .cursor_pointer()
                .bg(if is_active {
                    c(BTN_ACTIVE)
                } else {
                    c_alpha(PANEL_BG, 0x00)
                })
                .hover(|s| s.bg(c(BTN_HOVER)))
                .on_click(move |_, win, cx| {
                    on_sel(stage, win, cx);
                })
                .child(lucide_icon(
                    stage.icon(),
                    15.0,
                    if is_active { accent } else { TEXT_MUTED },
                ))
                .child(
                    div()
                        .font_family(FONT_UI)
                        .text_size(px(9.0))
                        .line_height(px(11.0))
                        .text_color(c(if is_active { TEXT } else { TEXT_MUTED }))
                        .child(stage.short_label()),
                )
                .child(
                    div()
                        .absolute()
                        .top(px(6.0))
                        .bottom(px(6.0))
                        .w(px(2.5))
                        .rounded(px(RADIUS_FULL))
                        .bg(c(accent))
                        .when(side == StageRailSide::Left, |b| b.left(px(-3.0)))
                        .when(side == StageRailSide::Right, |b| b.right(px(-3.0)))
                        .with_spring(
                            ElementId::Name(format!("stage-pill-{idx}").into()),
                            spring_to(SPRING_SNAPPY, if is_active { 1.0_f32 } else { 0.0_f32 }),
                            |el, op| el.opacity(op.clamp(0.0, 1.0)),
                        ),
                )
                .with_tooltip(format!("stage-tip-{idx}"), stage.description())
                .into_any_element()
        })
        .collect();

    div()
        .id("editor-stage-rail")
        .w(px(48.0))
        .h_full()
        .flex_shrink_0()
        .bg(c(HEADER_BG))
        .flex()
        .flex_col()
        .items_center()
        .py_1p5()
        .gap_1()
        .when(side == StageRailSide::Left, |d| {
            d.border_r_1().border_color(c(BORDER))
        })
        .when(side == StageRailSide::Right, |d| {
            d.border_l_1().border_color(c(BORDER))
        })
        .children(buttons)
        .child(
            div()
                .mt_auto()
                .pt_1()
                .border_t_1()
                .border_color(c(BORDER))
                .w_full()
                .flex()
                .justify_center()
                .child(
                    icon_button(
                        "stage-rail-flip",
                        if side == StageRailSide::Left {
                            Icon::PanelRight
                        } else {
                            Icon::PanelLeft
                        },
                        false,
                        24.0,
                    )
                    .on_click(move |_, win, cx| on_toggle_side(win, cx))
                    .with_tooltip(
                        "stage-rail-flip-tip",
                        if side == StageRailSide::Left {
                            "Move Stage Rail to Right Side"
                        } else {
                            "Move Stage Rail to Left Side"
                        },
                    ),
                ),
        )
        .into_any_element()
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn stage_routing_maps_asset_types_to_dedicated_stages() {
        assert_eq!(
            EditorStage::stage_for_asset_type("Material"),
            Some(EditorStage::Material)
        );
        assert_eq!(
            EditorStage::stage_for_asset_type("Material2D"),
            Some(EditorStage::Material)
        );
        assert_eq!(
            EditorStage::stage_for_asset_type("ParticleSystem"),
            Some(EditorStage::Vfx)
        );
        assert_eq!(
            EditorStage::stage_for_asset_type("VfxEffect"),
            Some(EditorStage::Vfx)
        );
        assert_eq!(
            EditorStage::stage_for_asset_type("SkeletalAnimation"),
            Some(EditorStage::Animation)
        );
        assert_eq!(
            EditorStage::stage_for_asset_type("AnimationMontage"),
            Some(EditorStage::Animation)
        );
        assert_eq!(
            EditorStage::stage_for_asset_type("RmlDocument"),
            Some(EditorStage::Scripting)
        );
        assert_eq!(
            EditorStage::stage_for_asset_type("RmlStyleSheet"),
            Some(EditorStage::Scripting)
        );
        assert_eq!(
            EditorStage::stage_for_asset_type("Scene"),
            Some(EditorStage::Editing)
        );
        assert_eq!(EditorStage::stage_for_asset_type("Texture"), None);
    }
}
