#![allow(dead_code)]

//! Shared asset-slot widget with thumbnails, compatible-only popping dashed drag highlights,
//! and a quick asset picker popover on click.

use std::cell::RefCell;
use std::rc::Rc;

use gpui::{
    AnyElement, App, ElementId, InteractiveElement, MouseButton, ObjectFit, ParentElement,
    SharedString, Styled, div, img, prelude::*, px,
};

use crate::engine::EngineBridge;
use crate::ui::controls::{ButtonSize, ButtonVariant, ui_button};
use crate::ui::icons::{Icon, lucide_icon};
use crate::ui::overlay::{
    EditorViewKind, OverlayState, notify_editor_views, notify_overlay_views, notify_scene_views,
};
use crate::ui::popover::{
    AnchoredPopoverState, PopoverPlacement, get_trigger_bounds, new_trigger_bounds_map,
    track_trigger_bounds,
};
use crate::ui::theme::{
    ACCENT_ANIMATION, ACCENT_AUDIO, ACCENT_ENVIRONMENT, ACCENT_MATERIAL, ACCENT_PREFAB,
    ACCENT_SCRIPT_CS, ACCENT_SCRIPT_LUA, ACCENT_SKELETAL_MESH, ACCENT_SKELETON, ACCENT_STATIC_MESH,
    ACCENT_UNKNOWN_FILES, ACCENT_WIDGET, BORDER, BORDER_STRONG, BORDER_SUBTLE, BTN_HOVER, PANEL_BG,
    PRIMARY_BG, RADIUS_SM, SURFACE, TEXT, TEXT_MUTED, TEXT_SECONDARY, c, c_alpha, font_xs,
};
use crate::ui::tooltip::TooltipExt;

/// Maps an Ignite asset type name to its semantic icon, accent color, and friendly label.
pub fn asset_type_visual(asset_type: &str) -> (Icon, u32, &'static str) {
    match asset_type {
        "Material" | "Material2D" => (Icon::Palette, ACCENT_MATERIAL, "Material"),
        "StaticMesh" => (Icon::Box, ACCENT_STATIC_MESH, "Static Mesh"),
        "SkeletalMesh" => (Icon::Box, ACCENT_SKELETAL_MESH, "Skeletal Mesh"),
        "Skeleton" => (Icon::LayoutGrid, ACCENT_SKELETON, "Skeleton"),
        "Texture" | "Texture2D" | "TextureCube" => (Icon::Image, ACCENT_MATERIAL, "Texture"),
        "Audio" | "Sound" => (Icon::Volume2, ACCENT_AUDIO, "Audio"),
        "SoundCue" => (Icon::Volume2, ACCENT_AUDIO, "Sound Cue"),
        "AudioMixer" => (Icon::SlidersHorizontal, ACCENT_AUDIO, "Audio Mixer"),
        "SurfaceAudioTable" => (Icon::Volume2, ACCENT_AUDIO, "Surface Audio"),
        "InputAction" => (Icon::SlidersHorizontal, crate::ui::theme::ACCENT_CAMERA, "Input Action"),
        "InputMappingContext" => (Icon::SlidersHorizontal, crate::ui::theme::ACCENT_CAMERA, "Input Context"),
        "VfxEffect" => (Icon::Flame, crate::ui::theme::STATUS_WARNING, "VFX Effect"),
        "Prefab" => (Icon::Package, ACCENT_PREFAB, "Prefab"),
        "Scene" => (Icon::Globe, ACCENT_PREFAB, "Scene"),
        "LuaScript" => (Icon::Code, ACCENT_SCRIPT_LUA, "Lua Script"),
        "CSharpScript" | "Script" => (Icon::Code, ACCENT_SCRIPT_CS, "C# Script"),
        "SkeletalAnimation"
        | "AnimationMontage"
        | "AnimatorController"
        | "BlendSpace"
        | "Animation2D"
        | "AnimatorController2D"
        | "LocomotionController" => (Icon::Film, ACCENT_ANIMATION, "Animation"),
        "Font" => (Icon::File, ACCENT_UNKNOWN_FILES, "Font"),
        "Terrain" => (Icon::Map, ACCENT_ENVIRONMENT, "Terrain"),
        "Widget" => (Icon::LayoutGrid, ACCENT_WIDGET, "UI Widget"),
        "ParticleSystem" => (Icon::Flame, crate::ui::theme::STATUS_WARNING, "Particle System"),
        "BehaviorTree" => (Icon::Activity, ACCENT_ENVIRONMENT, "Behavior Tree"),
        "Project" => (Icon::Box, PRIMARY_BG, "Project"),
        _ => (Icon::File, ACCENT_UNKNOWN_FILES, "Asset"),
    }
}

/// Tests whether a dragged asset path is accepted by a slot's `allowed_types`.
pub fn drag_matches_types(
    path: &str,
    allowed_types: &[&str],
    engine: &Rc<RefCell<EngineBridge>>,
) -> Option<u64> {
    let (h, typ) = engine.borrow().asset_handle_by_path(path)?;
    if allowed_types.is_empty() || allowed_types.iter().any(|t| t.eq_ignore_ascii_case(&typ)) {
        Some(h)
    } else {
        None
    }
}

/// Reusable Asset Slot widget supporting:
/// - `30x30` GPU thumbnail preview (via shared `EngineBridge::thumbnails` cache) with semantic icon fallback
/// - Popping `.border_2().border_dashed()` drag highlight ONLY when the dragged asset is compatible
/// - Dimmed appearance when dragging an incompatible asset
/// - Quick click-to-open Asset Picker popover filtered to `allowed_types`
/// - Reveal (`FolderOpen`) and optional Clear (`X`) buttons
#[allow(clippy::too_many_arguments)]
pub fn ui_asset_slot(
    id: impl Into<SharedString>,
    label: impl Into<String>,
    current_handle: u64,
    allowed_types: &'static [&'static str],
    allow_clear: bool,
    engine: &Rc<RefCell<EngineBridge>>,
    overlay: &Rc<RefCell<OverlayState>>,
    on_assign: impl Fn(u64, &mut App) + 'static,
) -> AnyElement {
    let key: SharedString = id.into();
    let label_str: String = label.into();
    let assign_cb: Rc<dyn Fn(u64, &mut App)> = Rc::new(on_assign);

    let drag_path = overlay
        .borrow()
        .drag_ghost
        .as_ref()
        .and_then(|g| g.asset_path.clone());
    let is_dragging = drag_path.is_some();
    let can_accept = drag_path
        .as_deref()
        .and_then(|p| drag_matches_types(p, allowed_types, engine))
        .is_some();

    let primary_type = allowed_types.first().copied().unwrap_or("");
    let (fallback_icon, slot_accent, type_hint) = if primary_type.is_empty() {
        (Icon::Package, PRIMARY_BG, "Asset")
    } else {
        asset_type_visual(primary_type)
    };

    let (display_name, current_type_opt, thumb_opt) = if current_handle == 0 {
        let placeholder = if is_dragging && can_accept {
            format!("Drop {type_hint} Here")
        } else if !primary_type.is_empty() {
            format!("None ({type_hint})")
        } else {
            "None (Drop Asset)".to_string()
        };
        (placeholder, None, None)
    } else {
        let eng = engine.borrow();
        let name = eng.asset_display_name(current_handle);
        let typ = eng.asset_info_by_handle(current_handle).map(|(_, t)| t);
        let thumb = eng.get_or_poll_thumbnail(current_handle);
        (name, typ, thumb)
    };

    let (thumb_icon, thumb_accent) = match current_type_opt.as_deref() {
        Some(t) => {
            let (ico, acc, _) = asset_type_visual(t);
            (ico, acc)
        }
        None => (fallback_icon, slot_accent),
    };

    let border_col = if is_dragging && can_accept {
        slot_accent
    } else if is_dragging {
        BORDER_SUBTLE
    } else {
        BORDER
    };
    let bg_col = if is_dragging && can_accept {
        c_alpha(slot_accent, 0x26)
    } else {
        c(SURFACE)
    };

    let ov_drop = overlay.clone();
    let eng_drop = engine.clone();
    let assign_drop = assign_cb.clone();
    let ov_pick = overlay.clone();
    let eng_pick = engine.clone();
    let assign_pick = assign_cb.clone();
    let ov_rev = overlay.clone();
    let assign_clr = assign_cb;

    let trigger_bounds = new_trigger_bounds_map();
    let tb_key = format!("aslot-tb-{key}");
    let tb_click = trigger_bounds.clone();
    let tb_key_click = tb_key.clone();
    let pop_tag = format!("aslot-pick-{key}");

    let thumb_box = div()
        .w(px(30.0))
        .h(px(30.0))
        .flex_shrink_0()
        .rounded(px(RADIUS_SM))
        .bg(c_alpha(PANEL_BG, 0xCC))
        .border_1()
        .border_color(c(if is_dragging && can_accept {
            slot_accent
        } else {
            BORDER_SUBTLE
        }))
        .overflow_hidden()
        .flex()
        .items_center()
        .justify_center()
        .when_some(thumb_opt, |box_d, rimg| {
            box_d.child(img(rimg).size_full().object_fit(ObjectFit::Contain))
        })
        .when(
            current_handle == 0 || engine.borrow().thumbnails.borrow().get_cached(current_handle).is_none(),
            |box_d| {
                box_d.child(lucide_icon(
                    thumb_icon,
                    15.0,
                    if current_handle == 0 && !(is_dragging && can_accept) {
                        TEXT_MUTED
                    } else {
                        thumb_accent
                    },
                ))
            },
        );

    let drop_pill = div()
        .id(ElementId::Name(format!("aslot-drop-{key}").into()))
        .relative()
        .flex_1()
        .min_w_0()
        .h(px(38.0))
        .px_1()
        .rounded(px(RADIUS_SM))
        .bg(bg_col)
        .when(is_dragging && can_accept, |d| {
            d.border_2().border_dashed().border_color(c(border_col))
        })
        .when(!(is_dragging && can_accept), |d| {
            d.border_1().border_color(c(border_col))
        })
        .when(is_dragging && !can_accept, |d| d.opacity(0.45))
        .hover(move |s| {
            if is_dragging && !can_accept {
                s
            } else {
                s.border_color(c(if can_accept {
                    slot_accent
                } else {
                    BORDER_STRONG
                }))
            }
        })
        .cursor_pointer()
        .flex()
        .items_center()
        .gap_1p5()
        .overflow_hidden()
        .child(track_trigger_bounds(tb_key, trigger_bounds))
        .on_mouse_up(MouseButton::Left, move |_, _, cx| {
            let candidate = {
                let ov = ov_drop.borrow();
                ov.drag_ghost.as_ref().and_then(|g| g.asset_path.clone())
            };
            let Some(path) = candidate else {
                return;
            };
            if let Some(new_h) = drag_matches_types(&path, allowed_types, &eng_drop) {
                ov_drop.borrow_mut().drag_ghost = None;
                cx.stop_propagation();
                (assign_drop)(new_h, cx);
                crate::ui::overlay::notify_asset_drag_targets(cx);
                notify_scene_views(cx);
            }
        })
        .on_click(move |ev, _, cx| {
            if ov_pick.borrow().drag_ghost.is_some() {
                return;
            }
            let already_open = ov_pick
                .borrow()
                .anchored_popover
                .as_ref()
                .is_some_and(|p| p.tag == pop_tag);
            if already_open {
                ov_pick.borrow_mut().close_anchored_popover();
                notify_overlay_views(cx);
                return;
            }
            let bounds = get_trigger_bounds(&tb_click, &tb_key_click, ev.position());
            let eng_list = eng_pick.clone();
            let ov_list = ov_pick.clone();
            let assign_list = assign_pick.clone();
            ov_pick.borrow_mut().open_anchored_popover(AnchoredPopoverState {
                tag: pop_tag.clone(),
                trigger: bounds,
                placement: PopoverPlacement::BottomStart,
                width: 264.0,
                est_height: 240.0,
                gap: 4.0,
                renderer: Rc::new(move |_, _| {
                    render_quick_asset_picker(
                        allowed_types,
                        allow_clear && current_handle != 0,
                        current_handle,
                        &eng_list,
                        &ov_list,
                        assign_list.clone(),
                    )
                }),
            });
            notify_overlay_views(cx);
        })
        .with_tooltip(
            format!("tip-aslot-drop-{key}"),
            format!("Click to pick or drag a {type_hint} from Content Browser"),
        )
        .child(thumb_box)
        .child(
            div()
                .flex_1()
                .min_w_0()
                .flex()
                .flex_col()
                .child(
                    div()
                        .text_size(font_xs())
                        .when(is_dragging && can_accept, |d| {
                            d.font_weight(gpui::FontWeight::SEMIBOLD)
                        })
                        .text_color(c(if is_dragging && can_accept {
                            slot_accent
                        } else if current_handle == 0 {
                            TEXT_MUTED
                        } else {
                            TEXT
                        }))
                        .truncate()
                        .child(display_name),
                )
                .when(current_handle != 0 && !(is_dragging && can_accept), |col| {
                    let sub_lbl = current_type_opt
                        .as_deref()
                        .map(|t| asset_type_visual(t).2)
                        .unwrap_or(type_hint);
                    col.child(
                        div()
                            .text_size(px(9.5))
                            .text_color(c(TEXT_MUTED))
                            .truncate()
                            .child(sub_lbl),
                    )
                }),
        );

    div()
        .min_h(px(38.0))
        .flex()
        .items_center()
        .justify_between()
        .gap_1p5()
        .when(!label_str.is_empty(), |d| {
            d.child(
                div()
                    .max_w(px(110.0))
                    .flex_shrink_0()
                    .truncate()
                    .text_size(font_xs())
                    .text_color(c(TEXT_SECONDARY))
                    .child(label_str),
            )
        })
        .child(
            div()
                .flex_1()
                .min_w_0()
                .flex()
                .items_center()
                .gap_1()
                .child(drop_pill)
                .when(current_handle != 0, |d| {
                    d.child(
                        ui_button(
                            ElementId::Name(format!("aslot-rev-{key}").into()),
                            "",
                            ButtonVariant::Ghost,
                            ButtonSize::Xs,
                            Some(Icon::FolderOpen),
                        )
                        .on_mouse_down(MouseButton::Left, |_, _, cx| cx.stop_propagation())
                        .on_click(move |_, _, cx| {
                            ov_rev.borrow_mut().pending_reveal_asset = Some(current_handle);
                            notify_editor_views(EditorViewKind::Workspace, cx);
                        })
                        .with_tooltip(
                            format!("tip-aslot-rev-{key}"),
                            "Reveal asset in Content Browser",
                        ),
                    )
                })
                .when(allow_clear && current_handle != 0, |d| {
                    d.child(
                        ui_button(
                            ElementId::Name(format!("aslot-clr-{key}").into()),
                            "",
                            ButtonVariant::Ghost,
                            ButtonSize::Xs,
                            Some(Icon::X),
                        )
                        .on_mouse_down(MouseButton::Left, |_, _, cx| cx.stop_propagation())
                        .on_click(move |_, _, cx| {
                            (assign_clr)(0, cx);
                            notify_scene_views(cx);
                        })
                        .with_tooltip(format!("tip-aslot-clr-{key}"), "Clear assigned asset"),
                    )
                }),
        )
        .into_any_element()
}

fn render_quick_asset_picker(
    allowed_types: &'static [&'static str],
    show_clear: bool,
    current_handle: u64,
    engine: &Rc<RefCell<EngineBridge>>,
    overlay: &Rc<RefCell<OverlayState>>,
    on_assign: Rc<dyn Fn(u64, &mut App)>,
) -> AnyElement {
    let entries: Vec<_> = engine
        .borrow()
        .asset_registry_entries()
        .into_iter()
        .filter(|e| {
            allowed_types.is_empty()
                || allowed_types
                    .iter()
                    .any(|t| t.eq_ignore_ascii_case(&e.asset_type))
        })
        .take(64)
        .collect();

    let ov_clr = overlay.clone();
    let cb_clr = on_assign.clone();

    div()
        .id("aslot-picker-scroll")
        .max_h(px(240.0))
        .overflow_y_scroll()
        .p_1()
        .flex()
        .flex_col()
        .gap_0p5()
        .when(show_clear, |col| {
            col.child(
                div()
                    .id("aslot-pick-clear")
                    .h(px(26.0))
                    .px_1p5()
                    .rounded(px(RADIUS_SM))
                    .cursor_pointer()
                    .hover(|s| s.bg(c(BTN_HOVER)))
                    .flex()
                    .items_center()
                    .gap_1p5()
                    .text_size(font_xs())
                    .text_color(c(TEXT_MUTED))
                    .on_click(move |_, _, cx| {
                        (cb_clr)(0, cx);
                        ov_clr.borrow_mut().close_anchored_popover();
                        notify_overlay_views(cx);
                        notify_scene_views(cx);
                    })
                    .child(lucide_icon(Icon::X, 12.0, TEXT_MUTED))
                    .child("None (Clear Assignment)"),
            )
        })
        .when(entries.is_empty(), |col| {
            col.child(
                div()
                    .p_2()
                    .text_size(font_xs())
                    .text_color(c(TEXT_MUTED))
                    .child("No matching assets found in project."),
            )
        })
        .children(entries.into_iter().enumerate().map(|(idx, entry)| {
            let (ico, accent, _) = asset_type_visual(&entry.asset_type);
            let thumb = engine.borrow().get_or_poll_thumbnail(entry.handle);
            let name = std::path::Path::new(&entry.path)
                .file_name()
                .map(|s| s.to_string_lossy().into_owned())
                .unwrap_or_else(|| entry.path.clone());
            let is_cur = entry.handle == current_handle;
            let ov_sel = overlay.clone();
            let cb_sel = on_assign.clone();
            let handle = entry.handle;
            div()
                .id(ElementId::Name(format!("aslot-pick-row-{idx}").into()))
                .px_1p5()
                .py_1()
                .rounded(px(RADIUS_SM))
                .cursor_pointer()
                .bg(if is_cur {
                    c_alpha(PRIMARY_BG, 0x33)
                } else {
                    c_alpha(PANEL_BG, 0x00)
                })
                .hover(|s| s.bg(c(BTN_HOVER)))
                .flex()
                .items_center()
                .gap_1p5()
                .on_click(move |_, _, cx| {
                    (cb_sel)(handle, cx);
                    ov_sel.borrow_mut().close_anchored_popover();
                    notify_overlay_views(cx);
                    notify_scene_views(cx);
                })
                .child(
                    div()
                        .w(px(22.0))
                        .h(px(22.0))
                        .flex_shrink_0()
                        .rounded(px(3.0))
                        .bg(c(PANEL_BG))
                        .overflow_hidden()
                        .flex()
                        .items_center()
                        .justify_center()
                        .when_some(thumb, |d, rimg| {
                            d.child(img(rimg).size_full().object_fit(ObjectFit::Contain))
                        })
                        .when(
                            engine.borrow().thumbnails.borrow().get_cached(entry.handle).is_none(),
                            |d| d.child(lucide_icon(ico, 12.0, accent)),
                        ),
                )
                .child(
                    div()
                        .flex_1()
                        .min_w_0()
                        .flex()
                        .flex_col()
                        .child(
                            div()
                                .text_size(font_xs())
                                .text_color(c(TEXT))
                                .truncate()
                                .child(name),
                        )
                        .child(
                            div()
                                .text_size(px(9.5))
                                .text_color(c(TEXT_MUTED))
                                .truncate()
                                .child(entry.path),
                        ),
                )
        }))
        .into_any_element()
}
