#![allow(dead_code)]

pub mod anim2d_editors;
pub mod animator_editor;
pub mod blend_space_editor;
pub mod helpers;
pub mod material_editor;
pub mod mesh_editors;
pub mod preview_3d;
pub mod simple_editors;
pub mod skeletal_editors;
pub mod sprite_sheet_editor;
pub mod widget_editor;

use std::cell::RefCell;
use std::rc::Rc;

use gpui::{
    AnyElement, Context, InteractiveElement, ParentElement, Render, ScrollHandle, Styled, Window,
    div, prelude::*, px,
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
    render_material_2d_editor, render_scriptable_object_editor, render_terrain_data_editor,
    render_texture_editor,
};
use crate::panels::asset_editors::skeletal_editors::{
    SkeletalUiState, render_animation_montage_editor, render_skeletal_animation_editor,
    render_skeletal_mesh_editor, render_skeleton_editor,
};
use crate::panels::asset_editors::sprite_sheet_editor::{
    SpriteSheetUiState, render_sprite_sheet_editor,
};
use crate::panels::asset_editors::widget_editor::{WidgetUiState, render_widget_editor};
use crate::ui::controls::{ButtonSize, ButtonVariant, ui_badge, ui_button};
use crate::ui::icons::{Icon, lucide_icon};
use crate::ui::overlay::OverlayState;
use crate::ui::popover::{TriggerBoundsMap, new_trigger_bounds_map};
use crate::ui::theme::{
    ACCENT_ANIMATION, ACCENT_PREFAB, BG, BORDER_SUBTLE, PANEL_BG, RADIUS_SM, TEXT, TEXT_MUTED,
    TEXT_SECONDARY, c, c_alpha, font_sm, font_xs,
};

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
    pub trigger_bounds: TriggerBoundsMap,
    pub last_name: String,
    pub last_dirty: bool,
    pub active_subtab: usize,
}

impl AssetEditorPanel {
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
            trigger_bounds: new_trigger_bounds_map(),
            last_name: format!("Asset {handle}"),
            last_dirty: false,
            active_subtab: 0,
        }
    }

    pub fn trigger_save(&self, cx: &mut Context<Self>) {
        self.engine.borrow().asset_editor_save(self.handle);
        cx.notify();
    }

    pub fn trigger_undo(&self, cx: &mut Context<Self>) {
        self.engine.borrow().asset_editor_undo(self.handle);
        cx.notify();
    }

    pub fn trigger_redo(&self, cx: &mut Context<Self>) {
        self.engine.borrow().asset_editor_redo(self.handle);
        cx.notify();
    }

    pub fn render_panel(
        &mut self,
        window: &mut Window,
        cx: &mut Context<Self>,
    ) -> AnyElement {
        let data = self.engine.borrow().asset_editor_state_json(self.handle);
        let undo_info = self.engine.borrow().asset_editor_undo_info_json(self.handle);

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
                    .child(ui_badge(asset_type.clone(), Some(ACCENT_ANIMATION)))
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
                            if can_undo { ButtonVariant::Secondary } else { ButtonVariant::Ghost },
                            ButtonSize::Xs,
                            None,
                        )
                            .on_click(move |_, _, cx| {
                                if eng_undo.borrow().asset_editor_undo(handle) {
                                    cx.refresh_windows();
                                }
                            }),
                    )
                    .child(
                        ui_button(
                            "ae-redo",
                            "Redo",
                            if can_redo { ButtonVariant::Secondary } else { ButtonVariant::Ghost },
                            ButtonSize::Xs,
                            None,
                        )
                            .on_click(move |_, _, cx| {
                                if eng_redo.borrow().asset_editor_redo(handle) {
                                    cx.refresh_windows();
                                }
                            }),
                    )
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
                    })
                    .child(
                        ui_button(
                            "ae-save",
                            if dirty { "Save*" } else { "Save" },
                            if dirty { ButtonVariant::Primary } else { ButtonVariant::Secondary },
                            ButtonSize::Xs,
                            None,
                        )
                            .on_click(move |_, _, cx| {
                                eng_save.borrow().asset_editor_save(handle);
                                cx.refresh_windows();
                            }),
                    ),
            );

        let body: AnyElement = match asset_type.as_str() {
            "Material" => render_material_editor(
                handle,
                &data,
                &self.engine,
                &self.overlay,
                &self.preview_state,
                &self.scroll_handle,
                &self.trigger_bounds,
                window,
            ),
            "Material2D" => render_material_2d_editor(
                handle,
                &data,
                &self.engine,
                &self.overlay,
                &self.scroll_handle,
            ),
            "Texture" => {
                render_texture_editor(handle, &data, &self.engine, &self.scroll_handle)
            }
            "StaticMesh" => render_static_mesh_editor(
                handle,
                &data,
                &self.engine,
                &self.overlay,
                &self.preview_state,
                &self.scroll_handle,
                &self.trigger_bounds,
                window,
            ),
            "TerrainData" | "Terrain" => {
                render_terrain_data_editor(handle, &data, &self.engine, &self.scroll_handle)
            }
            "ScriptableObject" => {
                render_scriptable_object_editor(handle, &data, &self.engine, &self.overlay, &self.scroll_handle)
            }
            "SpriteSheet" => render_sprite_sheet_editor(
                handle,
                &data,
                &self.engine,
                &self.overlay,
                &self.sprite_sheet_state,
                &self.scroll_handle,
                cx,
            ),
            "Animation2D" => render_animation_2d_editor(
                handle,
                &data,
                &self.engine,
                &self.overlay,
                &self.anim2d_state,
                &self.scroll_handle,
            ),
            "AnimatorController2D" => render_animator_controller_2d_editor(
                handle,
                &data,
                &self.engine,
                &self.overlay,
                &self.anim2d_state,
                &self.scroll_handle,
            ),
            "SkeletalMesh" => render_skeletal_mesh_editor(
                handle,
                &data,
                &self.engine,
                &self.overlay,
                &self.preview_state,
                &self.skeletal_state,
                &self.scroll_handle,
                window,
            ),
            "Skeleton" => render_skeleton_editor(
                handle,
                &data,
                &self.engine,
                &self.overlay,
                &self.preview_state,
                &self.skeletal_state,
                &self.scroll_handle,
                window,
            ),
            "SkeletalAnimation" => render_skeletal_animation_editor(
                handle,
                &data,
                &self.engine,
                &self.overlay,
                &self.preview_state,
                &self.skeletal_state,
                &self.scroll_handle,
                window,
            ),
            "AnimationMontage" => render_animation_montage_editor(
                handle,
                &data,
                &self.engine,
                &self.overlay,
                &self.preview_state,
                &self.skeletal_state,
                &self.scroll_handle,
                window,
            ),
            "AnimatorController" => render_animator_controller_editor(
                handle,
                &data,
                &self.engine,
                &self.overlay,
                &self.animator_state,
                &self.scroll_handle,
            ),
            "BlendSpace" => render_blend_space_editor(
                handle,
                &data,
                &self.engine,
                &self.overlay,
                &self.preview_state,
                &self.blend_space_state,
                &self.scroll_handle,
                window,
            ),
            "Widget" => render_widget_editor(
                handle,
                &data,
                &self.engine,
                &self.overlay,
                &self.preview_state,
                &self.widget_state,
                &self.scroll_handle,
                window,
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
        };

        div()
            .id(gpui::ElementId::Name(format!("asset-editor-{handle}").into()))
            .size_full()
            .bg(c(BG))
            .flex()
            .flex_col()
            .child(toolbar)
            .child(div().flex_1().min_h_0().child(body))
            .into_any_element()
    }
}

impl Render for AssetEditorPanel {
    fn render(&mut self, window: &mut Window, cx: &mut Context<Self>) -> impl IntoElement {
        self.render_panel(window, cx)
    }
}
