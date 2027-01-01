#![allow(dead_code)]

//! Asset-specific editing views and shared editor dispatch.

pub mod anim2d_editors;
pub mod animator_editor;
pub mod batch_asset_editor;
pub mod blend_space_editor;
pub mod helpers;
pub mod input_editors;
pub mod material_editor;
pub mod mesh_editors;
pub mod preview_3d;
pub mod simple_editors;
pub mod skeletal_editors;
pub mod sprite_sheet_editor;
pub mod widget_editor;

use std::cell::RefCell;
use std::rc::Rc;
use std::sync::Arc;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
/// Region of an asset editor that can receive focus or render independently.
pub enum AssetEditorPart {
    Canvas,
    Inspector,
}

use gpui::{
    AnyElement, Context, InteractiveElement, MouseButton, ParentElement, Render, RenderImage,
    ScrollHandle, Styled, Window, div, prelude::*, px,
};

use crate::engine::EngineBridge;
use crate::panels::asset_editors::anim2d_editors::{
    Anim2DUiState, render_animation_2d_editor, render_animator_controller_2d_editor,
};
use crate::panels::asset_editors::animator_editor::{
    AnimatorUiState, render_animator_controller_editor,
};
use crate::panels::asset_editors::blend_space_editor::{
    BlendSpaceUiState, render_blend_space_editor,
};
use crate::panels::asset_editors::helpers::{json_bool, json_str, json_u64};
use crate::panels::asset_editors::material_editor::render_material_editor;
use crate::panels::asset_editors::mesh_editors::render_static_mesh_editor;
use crate::panels::asset_editors::preview_3d::AssetPreviewState;
use crate::panels::asset_editors::simple_editors::{
    render_material_2d_editor, render_script_asset_editor, render_scriptable_object_editor,
    render_terrain_data_editor, render_texture_editor,
};
use crate::panels::asset_editors::skeletal_editors::{
    SkeletalUiState, render_animation_montage_editor, render_skeletal_animation_editor,
    render_skeletal_mesh_editor, render_skeletal_timeline_only, render_skeleton_editor,
};
use crate::panels::asset_editors::sprite_sheet_editor::{
    SpriteSheetUiState, render_sprite_sheet_editor,
};
use crate::panels::asset_editors::widget_editor::{WidgetUiState, render_widget_editor};
use crate::panels::inspector::InspectorTarget;
use crate::ui::controls::{ButtonSize, ButtonVariant, ui_badge, ui_button};
use crate::ui::icons::{Icon, lucide_icon};
use crate::ui::overlay::OverlayState;
use crate::ui::popover::{TriggerBoundsMap, new_trigger_bounds_map};
use crate::ui::theme::{
    ACCENT_PREFAB, BG, BORDER_SUBTLE, PANEL_BG, RADIUS_SM, TEXT, TEXT_MUTED,
    TEXT_SECONDARY, c, c_alpha, font_sm, font_xs,
};
use crate::ui::tooltip::TooltipExt;

/// Coordinates the canvas, preview, timeline, and Inspector for one asset.
pub struct AssetEditorPanel {
    pub handle: u64,
    pub engine: Rc<RefCell<EngineBridge>>,
    pub overlay: Rc<RefCell<OverlayState>>,
    pub preview_state: Rc<RefCell<AssetPreviewState>>,
    pub sprite_sheet_state: Rc<RefCell<SpriteSheetUiState>>,
    pub anim2d_state: Rc<RefCell<Anim2DUiState>>,
    pub skeletal_state: Rc<RefCell<SkeletalUiState>>,
    pub animator_state: Rc<RefCell<AnimatorUiState>>,
    pub blend_space_state: Rc<RefCell<BlendSpaceUiState>>,
    pub widget_state: Rc<RefCell<WidgetUiState>>,
    pub scroll_handle: ScrollHandle,
    pub inspector_scroll_handle: ScrollHandle,
    pub inspector_target: Option<Rc<RefCell<InspectorTarget>>>,
    pub on_open_script: Option<Rc<dyn Fn(std::path::PathBuf, &mut Window, &mut gpui::App)>>,
    pub on_open_ui_studio: Option<Rc<dyn Fn(std::path::PathBuf, &mut Window, &mut gpui::App)>>,
    pub trigger_bounds: TriggerBoundsMap,
    pub last_name: String,
    pub last_dirty: bool,
    pub active_subtab: usize,
    pub texture_preview: Option<(u64, Arc<RenderImage>)>,
    pub texture_preview_dirty: Rc<RefCell<bool>>,
    cached_state_json: serde_json::Value,
    cached_undo_info_json: serde_json::Value,
    cached_state_epoch: u64,
    state_json_dirty: bool,
    has_live_surface: bool,
}

impl AssetEditorPanel {
    /// Creates an asset editor panel for a registered asset handle.
    pub fn new(
        handle: u64,
        engine: Rc<RefCell<EngineBridge>>,
        overlay: Rc<RefCell<OverlayState>>,
    ) -> Self {
        Self {
            handle,
            engine,
            overlay,
            preview_state: Rc::new(RefCell::new(AssetPreviewState::default())),
            sprite_sheet_state: Rc::new(RefCell::new(SpriteSheetUiState::default())),
            anim2d_state: Rc::new(RefCell::new(Anim2DUiState::default())),
            skeletal_state: Rc::new(RefCell::new(SkeletalUiState::default())),
            animator_state: Rc::new(RefCell::new(AnimatorUiState::default())),
            blend_space_state: Rc::new(RefCell::new(BlendSpaceUiState::default())),
            widget_state: Rc::new(RefCell::new(WidgetUiState::default())),
            scroll_handle: ScrollHandle::new(),
            inspector_scroll_handle: ScrollHandle::new(),
            inspector_target: None,
            on_open_script: None,
            on_open_ui_studio: None,
            trigger_bounds: new_trigger_bounds_map(),
            last_name: format!("Asset {handle}"),
            last_dirty: false,
            active_subtab: 0,
            texture_preview: None,
            texture_preview_dirty: Rc::new(RefCell::new(true)),
            cached_state_json: serde_json::Value::Null,
            cached_undo_info_json: serde_json::Value::Null,
            cached_state_epoch: u64::MAX,
            state_json_dirty: true,
            has_live_surface: false,
        }
    }

    /// Marks the cached asset-editor JSON state for refresh on the next render.
    pub fn mark_state_dirty(&mut self) {
        self.state_json_dirty = true;
    }

    /// Returns true if this editor displays a live 3D/Widget shared GPU surface that should
    /// repaint every frame without re-serializing full JSON metadata.
    pub fn has_live_surface(&self) -> bool {
        self.has_live_surface
    }

    fn refresh_state_cache_if_needed(&mut self) {
        let epoch = self.engine.borrow().asset_editor_state_epoch();
        if self.state_json_dirty
            || self.cached_state_json.is_null()
            || self.cached_state_epoch != epoch
        {
            let eng = self.engine.borrow();
            self.cached_state_json = eng.asset_editor_state_json(self.handle);
            self.cached_undo_info_json = eng.asset_editor_undo_info_json(self.handle);
            self.cached_state_epoch = epoch;
            self.state_json_dirty = false;
            let ty = json_str(&self.cached_state_json, "type", "Unknown");
            self.has_live_surface = matches!(
                ty.as_str(),
                "StaticMesh"
                    | "SkeletalMesh"
                    | "Material"
                    | "Skeleton"
                    | "SkeletalAnimation"
                    | "AnimationMontage"
                    | "AnimatorController"
                    | "BlendSpace"
                    | "Widget"
                    | "Prefab"
            );
        }
    }

    /// Sets the Inspector target associated with this asset tab.
    pub fn set_inspector_target(&mut self, target: Rc<RefCell<InspectorTarget>>) {
        self.inspector_target = Some(target);
    }

    /// Saves the current asset state and refreshes the panel.
    pub fn trigger_save(&self, cx: &mut Context<Self>) {
        self.engine.borrow().asset_editor_save(self.handle);
        cx.notify();
    }

    /// Applies one undo step to the asset editor's history.
    pub fn trigger_undo(&self, cx: &mut Context<Self>) {
        self.engine.borrow().asset_editor_undo(self.handle);
        cx.notify();
    }

    /// Applies one redo step to the asset editor's history.
    pub fn trigger_redo(&self, cx: &mut Context<Self>) {
        self.engine.borrow().asset_editor_redo(self.handle);
        cx.notify();
    }

    /// Renders the selected asset editor and its toolbars.
    // Asset editor toolbar, undo controls and active editor content.
    pub fn render_panel(&mut self, window: &mut Window, cx: &mut Context<Self>) -> AnyElement {
        self.refresh_state_cache_if_needed();
        let data = self.cached_state_json.clone();
        let undo_info = self.cached_undo_info_json.clone();

        let asset_type = json_str(&data, "type", "Unknown");
        let name = json_str(&data, "name", &format!("Asset {}", self.handle));
        let filepath = json_str(&data, "filepath", "");
        let dirty = json_bool(&data, "dirty", false);
        self.last_name = name.clone();
        self.last_dirty = dirty;

        let can_undo = json_bool(&undo_info, "canUndo", false);
        let can_redo = json_bool(&undo_info, "canRedo", false);
        let undo_count = json_u64(&undo_info, "undoCount", 0);
        let redo_count = json_u64(&undo_info, "redoCount", 0);
        let undo_mem = json_u64(&undo_info, "memoryBytes", 0);
        let undo_name = json_str(&undo_info, "undoName", "");
        let mem_kb = (undo_mem as f32) / 1024.0;

        let handle = self.handle;
        let eng_save = self.engine.clone();
        let eng_undo = self.engine.clone();
        let eng_redo = self.engine.clone();
        let is_inspected = self.inspector_target.as_ref().is_some_and(
            |t| matches!(&*t.borrow(), InspectorTarget::AssetEditor(h) if *h == handle),
        );
        let insp_tgt_btn = self.inspector_target.clone();
        let insp_tgt_focus = self.inspector_target.clone();

        // Asset actions, undo and redo controls above the editor.
        let toolbar = div()
            .h(px(34.0))
            .px_3()
            .bg(c(PANEL_BG))
            .border_b_1()
            .border_color(c(BORDER_SUBTLE))
            .flex()
            .items_center()
            .justify_between()
            .gap_2()
            .child(
                div()
                    .flex()
                    .items_center()
                    .gap_2()
                    .min_w_0()
                    .child(lucide_icon(Icon::Package, 13.0, ACCENT_PREFAB))
                    .child(ui_badge(asset_type.clone(), None))
                    .child(
                        div()
                            .text_size(font_sm())
                            .text_color(c(TEXT))
                            .truncate()
                            .child(if dirty { format!("{name} *") } else { name }),
                    )
                    .child(
                        div()
                            .text_size(font_xs())
                            .text_color(c(TEXT_MUTED))
                            .truncate()
                            .child(filepath),
                    ),
            )
            .child(
                div()
                    .flex()
                    .items_center()
                    .gap_1p5()
                    .child(
                        div()
                            .px_2()
                            .h(px(20.0))
                            .rounded(px(RADIUS_SM))
                            .bg(c_alpha(0xffffff, 0x0a))
                            .flex()
                            .items_center()
                            .text_size(font_xs())
                            .text_color(c(TEXT_SECONDARY))
                            .child(if undo_name.is_empty() {
                                format!("Undo {undo_count} / Redo {redo_count} ({mem_kb:.1} KB)")
                            } else {
                                format!("Undo({undo_count}): {undo_name} ({mem_kb:.1} KB)")
                            }),
                    )
                    .child(
                        ui_button(
                            "ae-undo",
                            "Undo",
                            if can_undo {
                                ButtonVariant::Secondary
                            } else {
                                ButtonVariant::Ghost
                            },
                            ButtonSize::Xs,
                            None,
                        )
                        .on_click(move |_, _, cx| {
                            if eng_undo.borrow().asset_editor_undo(handle) {
                                cx.refresh_windows();
                            }
                        })
                        .with_tooltip("ae-undo", "Undo Asset Edit (Ctrl+Z)"),
                    )
                    .child(
                        ui_button(
                            "ae-redo",
                            "Redo",
                            if can_redo {
                                ButtonVariant::Secondary
                            } else {
                                ButtonVariant::Ghost
                            },
                            ButtonSize::Xs,
                            None,
                        )
                        .on_click(move |_, _, cx| {
                            if eng_redo.borrow().asset_editor_redo(handle) {
                                cx.refresh_windows();
                            }
                        })
                        .with_tooltip("ae-redo", "Redo Asset Edit (Ctrl+Y)"),
                    )
                    .child({
                        let ov_tl = self.overlay.clone();
                        let show_tl =
                            asset_type == "SkeletalAnimation" || asset_type == "AnimationMontage";
                        div().when(show_tl, |d| {
                            d.child(
                                ui_button(
                                    "ae-timeline",
                                    "Timeline",
                                    ButtonVariant::Ghost,
                                    ButtonSize::Xs,
                                    Some(Icon::Film),
                                )
                                .on_click(move |_, _, cx| {
                                    ov_tl.borrow_mut().pending_open_timeline = true;
                                    cx.refresh_windows();
                                })
                                .with_tooltip(
                                    "ae-timeline",
                                    "Show / Focus Dedicated Animation Timeline Window",
                                ),
                            )
                        })
                    })
                    .child({
                        let ov_rev = self.overlay.clone();
                        ui_button(
                            "ae-reveal",
                            "Reveal",
                            ButtonVariant::Ghost,
                            ButtonSize::Xs,
                            Some(Icon::FolderOpen),
                        )
                        .on_click(move |_, _, cx| {
                            ov_rev.borrow_mut().pending_reveal_asset = Some(handle);
                            cx.refresh_windows();
                        })
                        .with_tooltip("ae-reveal", "Reveal Asset in Content Browser")
                    })
                    .when_some(insp_tgt_btn, |row, tgt| {
                        row.child(
                            ui_button(
                                "ae-inspect",
                                "Properties",
                                if is_inspected {
                                    ButtonVariant::Primary
                                } else {
                                    ButtonVariant::Ghost
                                },
                                ButtonSize::Xs,
                                Some(Icon::SlidersHorizontal),
                            )
                            .on_click(move |_, _, cx| {
                                *tgt.borrow_mut() = InspectorTarget::AssetEditor(handle);
                                cx.refresh_windows();
                            })
                            .with_tooltip("ae-inspect", "Show Controls in Contextual Inspector"),
                        )
                    })
                    .child(
                        ui_button(
                            "ae-save",
                            if dirty { "Save*" } else { "Save" },
                            if dirty {
                                ButtonVariant::Primary
                            } else {
                                ButtonVariant::Secondary
                            },
                            ButtonSize::Xs,
                            None,
                        )
                        .on_click(move |_, _, cx| {
                            eng_save.borrow().asset_editor_save(handle);
                            cx.refresh_windows();
                        })
                        .with_tooltip("ae-save", "Save Asset Changes (Ctrl+S)"),
                    ),
            );

        // Active asset editor canvas.
        let body = self.render_editor_part(AssetEditorPart::Canvas, &data, &asset_type, window, cx);

        div()
            .id(gpui::ElementId::Name(
                format!("asset-editor-{handle}").into(),
            ))
            .size_full()
            .bg(c(BG))
            .flex()
            .flex_col()
            .on_mouse_down(MouseButton::Left, move |_, _, cx| {
                if let Some(tgt) = &insp_tgt_focus {
                    let needs =
                        !matches!(&*tgt.borrow(), InspectorTarget::AssetEditor(h) if *h == handle);
                    if needs {
                        *tgt.borrow_mut() = InspectorTarget::AssetEditor(handle);
                        cx.refresh_windows();
                    }
                }
            })
            .child(toolbar)
            .child(div().flex_1().min_h_0().child(body))
            .into_any_element()
    }

    /// Renders the asset-specific Inspector sidebar.
    // Property sidebar for the active asset editor.
    pub fn render_inspector_sidebar(
        &mut self,
        window: &mut Window,
        cx: &mut Context<Self>,
    ) -> AnyElement {
        self.refresh_state_cache_if_needed();
        let data = self.cached_state_json.clone();
        let asset_type = json_str(&data, "type", "Unknown");
        let name = json_str(&data, "name", &format!("Asset {}", self.handle));
        self.last_name = name;
        self.last_dirty = json_bool(&data, "dirty", false);
        self.render_editor_part(AssetEditorPart::Inspector, &data, &asset_type, window, cx)
    }

    /// Renders a dedicated animation timeline when the asset supports one.
    // Timeline pane for asset types with dedicated animation controls.
    pub fn render_dedicated_timeline(
        &mut self,
        _window: &mut Window,
        _cx: &mut Context<Self>,
    ) -> AnyElement {
        let data = self.engine.borrow().asset_editor_state_json(self.handle);
        let asset_type = json_str(&data, "type", "Unknown");
        self.last_name = json_str(&data, "name", &format!("Asset {}", self.handle));
        self.last_dirty = json_bool(&data, "dirty", false);
        render_skeletal_timeline_only(
            self.handle,
            &data,
            &asset_type,
            &self.engine,
            &self.skeletal_state,
        )
    }

    fn sync_texture_preview(&mut self) {
        let dirty = *self.texture_preview_dirty.borrow();
        let needs_fetch = dirty
            || self
                .texture_preview
                .as_ref()
                .is_none_or(|(h, _)| *h != self.handle);
        if !needs_fetch {
            return;
        }
        match self
            .engine
            .borrow()
            .asset_editor_get_texture_rgba(self.handle)
        {
            Ok(Some((w, h, rgba))) => {
                if let Some(ri) = crate::ui::rgba_to_gpui_render_image(w, h, rgba) {
                    self.texture_preview = Some((self.handle, ri));
                }
                *self.texture_preview_dirty.borrow_mut() = false;
            }
            Ok(None) => {}
            Err(()) => {
                *self.texture_preview_dirty.borrow_mut() = false;
            }
        }
    }

    // Routes each editor pane to the matching asset type.
    fn render_editor_part(
        &mut self,
        part: AssetEditorPart,
        data: &serde_json::Value,
        asset_type: &str,
        window: &mut Window,
        cx: &mut Context<Self>,
    ) -> AnyElement {
        let handle = self.handle;
        if asset_type == "Texture" {
            self.sync_texture_preview();
        }
        let scroll = if part == AssetEditorPart::Inspector {
            &self.inspector_scroll_handle
        } else {
            &self.scroll_handle
        };
        match asset_type {
            "Material" => render_material_editor(
                handle,
                data,
                &self.engine,
                &self.overlay,
                &self.preview_state,
                scroll,
                &self.trigger_bounds,
                window,
                part,
            ),
            "Material2D" => {
                if part == AssetEditorPart::Inspector {
                    render_material_2d_editor(handle, data, &self.engine, &self.overlay, scroll)
                } else {
                    render_material_2d_editor(handle, data, &self.engine, &self.overlay, scroll)
                }
            }
            "Texture" => {
                let prev_img = self.texture_preview.as_ref().map(|(_, ri)| ri.clone());
                let dirty_flag = self.texture_preview_dirty.clone();
                render_texture_editor(
                    handle,
                    data,
                    &self.engine,
                    scroll,
                    part,
                    prev_img,
                    Rc::new(move |_| {
                        *dirty_flag.borrow_mut() = true;
                    }),
                )
            }
            "StaticMesh" => render_static_mesh_editor(
                handle,
                data,
                &self.engine,
                &self.overlay,
                &self.preview_state,
                scroll,
                &self.trigger_bounds,
                window,
                part,
            ),
            "TerrainData" | "Terrain" => {
                render_terrain_data_editor(handle, data, &self.engine, scroll)
            }
            "ScriptableObject" => {
                render_scriptable_object_editor(handle, data, &self.engine, &self.overlay, scroll)
            }
            "CSharpScript" | "LuaScript" => {
                render_script_asset_editor(handle, data, asset_type, part, scroll)
            }
            "InputAction" => crate::panels::asset_editors::input_editors::render_input_action_editor(
                handle,
                data,
                &self.engine,
                scroll,
            ),
            "InputMappingContext" => {
                crate::panels::asset_editors::input_editors::render_input_mapping_context_editor(
                    handle,
                    data,
                    &self.engine,
                    &self.overlay,
                    scroll,
                )
            }
            "VfxEffect" => crate::panels::asset_editors::input_editors::render_vfx_effect_editor(
                handle,
                data,
                &self.engine,
                scroll,
            ),
            "SpriteSheet" => render_sprite_sheet_editor(
                handle,
                data,
                &self.engine,
                &self.overlay,
                &self.sprite_sheet_state,
                scroll,
                cx,
                part,
            ),
            "Animation2D" => render_animation_2d_editor(
                handle,
                data,
                &self.engine,
                &self.overlay,
                &self.anim2d_state,
                scroll,
                part,
            ),
            "AnimatorController2D" => render_animator_controller_2d_editor(
                handle,
                data,
                &self.engine,
                &self.overlay,
                &self.anim2d_state,
                scroll,
                part,
            ),
            "SkeletalMesh" => render_skeletal_mesh_editor(
                handle,
                data,
                &self.engine,
                &self.overlay,
                &self.preview_state,
                &self.skeletal_state,
                scroll,
                &self.trigger_bounds,
                window,
                part,
            ),
            "Skeleton" => render_skeleton_editor(
                handle,
                data,
                &self.engine,
                &self.overlay,
                &self.preview_state,
                &self.skeletal_state,
                scroll,
                window,
                part,
            ),
            "SkeletalAnimation" => render_skeletal_animation_editor(
                handle,
                data,
                &self.engine,
                &self.overlay,
                &self.preview_state,
                &self.skeletal_state,
                scroll,
                window,
                part,
            ),
            "AnimationMontage" => render_animation_montage_editor(
                handle,
                data,
                &self.engine,
                &self.overlay,
                &self.preview_state,
                &self.skeletal_state,
                scroll,
                window,
                part,
            ),
            "AnimatorController" => render_animator_controller_editor(
                handle,
                data,
                &self.engine,
                &self.overlay,
                &self.preview_state,
                &self.animator_state,
                scroll,
                window,
                cx,
                part,
            ),
            "BlendSpace" => render_blend_space_editor(
                handle,
                data,
                &self.engine,
                &self.overlay,
                &self.preview_state,
                &self.blend_space_state,
                scroll,
                window,
                part,
            ),
            "Widget" => render_widget_editor(
                handle,
                data,
                &self.engine,
                &self.overlay,
                &self.preview_state,
                &self.widget_state,
                self.on_open_script.as_ref(),
                self.on_open_ui_studio.as_ref(),
                scroll,
                window,
                part,
            ),
            other => div()
                .size_full()
                .flex()
                .items_center()
                .justify_center()
                .text_size(font_sm())
                .text_color(c(TEXT_MUTED))
                .child(format!("Editor for '{other}' (handle {handle}) loading..."))
                .into_any_element(),
        }
    }
}

impl Render for AssetEditorPanel {
    fn render(&mut self, window: &mut Window, cx: &mut Context<Self>) -> impl IntoElement {
        crate::ui::overlay::register_editor_view(
            crate::ui::overlay::EditorViewKind::AssetEditor,
            cx.entity_id(),
        );
        self.render_panel(window, cx)
    }
}
