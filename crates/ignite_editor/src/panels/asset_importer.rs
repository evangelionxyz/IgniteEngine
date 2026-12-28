#![allow(dead_code)]

//! Modal workflows for importing assets into the active project.

use std::cell::RefCell;
use std::path::PathBuf;
use std::rc::Rc;

use gpui::{
    AnyElement, App, MouseButton, ParentElement, PathPromptOptions, Styled, Window, div,
    prelude::*, px,
};

use crate::engine::EngineBridge;
use crate::ui::controls::{ButtonSize, ButtonVariant, icon_button, ui_badge, ui_button, ui_switch};
use crate::ui::icons::{Icon, lucide_icon};
use crate::ui::overlay::{EditorViewKind, notify_editor_views};
use crate::ui::theme::{
    ACCENT_STATIC_MESH, BORDER, BORDER_SUBTLE, FONT_UI, HEADER_BG, PANEL_BG, RADIUS_LG, RADIUS_SM,
    STATUS_INFO, STATUS_SUCCESS, STATUS_WARNING, SURFACE, TEXT, TEXT_MUTED, TEXT_SECONDARY, c,
    font_md, font_xs, shadow_modal,
};

#[derive(Clone, Debug)]
/// Import options currently selected for an external mesh source.
pub struct MeshImportOptionsState {
    pub as_skeletal: bool,
    pub track_source_asset: bool,
    pub import_mesh: bool,
    pub import_skeleton: bool,
    pub import_animations: bool,
    pub use_existing_skeleton: bool,
    pub existing_skeleton_handle: u64,
    pub import_scale: f32,
    pub convert_scene_units: bool,
    pub flip_uvs: bool,
    pub compute_normals_if_missing: bool,
    pub compute_tangents: bool,
    pub combine_meshes: bool,
    pub generate_prefab: bool,
    pub import_materials: bool,
    pub import_textures: bool,
    pub bake_node_transforms: bool,
    pub optimize_mesh: bool,
    pub generate_lods: bool,
    pub lod_count: u32,
}

impl Default for MeshImportOptionsState {
    fn default() -> Self {
        Self {
            as_skeletal: false,
            track_source_asset: false,
            import_mesh: true,
            import_skeleton: true,
            import_animations: true,
            use_existing_skeleton: false,
            existing_skeleton_handle: 0,
            import_scale: 1.0,
            convert_scene_units: true,
            flip_uvs: false,
            compute_normals_if_missing: true,
            compute_tangents: true,
            combine_meshes: false,
            generate_prefab: true,
            import_materials: true,
            import_textures: true,
            bake_node_transforms: true,
            optimize_mesh: true,
            generate_lods: true,
            lod_count: 4,
        }
    }
}

#[derive(Default)]
/// Modal state and source/destination paths for an asset import operation.
pub struct AssetImporterState {
    pub is_open: bool,
    pub source_path: Option<PathBuf>,
    pub dest_dir: Option<PathBuf>,
    pub inspection: Option<serde_json::Value>,
    pub is_inspecting: bool,
    pub inspect_generation: u64,
    pub options: MeshImportOptionsState,
    pub status_message: Option<(bool, String)>,
}

fn is_ui_asset_path(path: &std::path::Path) -> bool {
    path.extension()
        .and_then(|e| e.to_str())
        .is_some_and(|e| matches!(e.to_ascii_lowercase().as_str(), "rml" | "rcss" | "html" | "htm" | "css"))
}

fn is_texture_asset_path(path: &std::path::Path) -> bool {
    path.extension()
        .and_then(|e| e.to_str())
        .is_some_and(|e| matches!(e.to_ascii_lowercase().as_str(), "png" | "jpg" | "jpeg" | "hdr" | "exr" | "tga"))
}

impl AssetImporterState {
    /// Opens the importer and refreshes its destination from the active project.
    pub fn open(&mut self, dest_dir: Option<PathBuf>, engine: &EngineBridge) {
        self.is_open = true;
        if dest_dir.is_some() {
            self.dest_dir = dest_dir;
        } else if self.dest_dir.is_none() {
            self.dest_dir = engine.project_asset_directory().map(PathBuf::from);
        }
        self.status_message = None;
    }

    /// Selects a source file and refreshes format-specific import options.
    pub fn set_source(&mut self, path: PathBuf, _engine: &EngineBridge) {
        self.inspect_generation = self.inspect_generation.wrapping_add(1);
        if is_ui_asset_path(&path) || is_texture_asset_path(&path) {
            self.source_path = Some(path);
            self.inspection = None;
            self.is_inspecting = false;
            self.status_message = None;
            return;
        }
        self.source_path = Some(path);
        self.inspection = None;
        self.is_inspecting = true;
        self.status_message = Some((true, "Inspecting 3D source file...".into()));
    }
}

/// Renders the import dialog and applies its selected options on confirmation.
// Asset import dialog with file selection, inspection results, options and import actions.
pub fn render_asset_importer_modal(
    engine: &Rc<RefCell<EngineBridge>>,
    overlay: &Rc<RefCell<crate::ui::overlay::OverlayState>>,
    state: &Rc<RefCell<AssetImporterState>>,
    on_imported: Rc<dyn Fn(&mut App)>,
    _window: &mut Window,
    _cx: &mut App,
) -> Option<AnyElement> {
    let (is_open, source_path, dest_dir, inspection, is_inspecting, opts, status) = {
        let st = state.borrow();
        (
            st.is_open,
            st.source_path.clone(),
            st.dest_dir.clone(),
            st.inspection.clone(),
            st.is_inspecting,
            st.options.clone(),
            st.status_message.clone(),
        )
    };
    if !is_open {
        return None;
    }

    let st_bg = state.clone();
    let st_cls = state.clone();
    let st_pick = state.clone();
    let eng_pick = engine.clone();
    let st_imp = state.clone();
    let eng_imp = engine.clone();

    let src_label = source_path
        .as_ref()
        .map(|p| p.to_string_lossy().into_owned())
        .unwrap_or_else(|| "Select mesh (.fbx/.gltf/.glb/.obj), texture (.png/.jpg/.hdr/.exr/.tga), or UI (.rml/.rcss)...".to_string());
    let is_ui_source = source_path.as_deref().is_some_and(is_ui_asset_path);
    let is_texture_source = source_path.as_deref().is_some_and(is_texture_asset_path);
    let is_non_mesh = is_ui_source || is_texture_source;
    let dst_label = dest_dir
        .as_ref()
        .map(|p| p.to_string_lossy().into_owned())
        .unwrap_or_else(|| "Assets".to_string());

    let can_import = source_path.is_some() && !is_inspecting;

    let make_opt_switch = |id: &'static str,
                           lbl: &'static str,
                           checked: bool,
                           apply: fn(&mut MeshImportOptionsState, bool)| {
        let st = state.clone();
        div()
            .h(px(22.0))
            .flex()
            .items_center()
            .justify_between()
            .text_size(font_xs())
            .text_color(c(TEXT_SECONDARY))
            .child(lbl)
            .child(ui_switch(id, checked, move |_, cx| {
                apply(&mut st.borrow_mut().options, !checked);
                notify_editor_views(EditorViewKind::Workspace, cx);
            }))
    };

    let st_s0 = state.clone();
    let st_l0 = state.clone();

    Some(
        div()
            .id("asset-importer-backdrop")
            .occlude()
            .absolute()
            .inset_0()
            .bg(gpui::rgba(0x00000088))
            .flex()
            .items_center()
            .justify_center()
            .on_mouse_down(MouseButton::Left, move |_, _, cx| {
                let _ = crate::ui::drag_number::commit_global_numeric_edit(cx);
                cx.stop_propagation();
                st_bg.borrow_mut().is_open = false;
                notify_editor_views(EditorViewKind::Workspace, cx);
            })
            .on_mouse_down(MouseButton::Right, |_, _, cx| cx.stop_propagation())
            .on_mouse_down(MouseButton::Middle, |_, _, cx| cx.stop_propagation())
            .on_mouse_up(MouseButton::Left, |_, window, cx| {
                let _ = crate::ui::drag_number::handle_global_numeric_mouse_up(window, cx);
                let _ = crate::ui::scrollbar::handle_global_scrollbar_mouse_up(cx);
                cx.stop_propagation();
            })
            .on_mouse_up(MouseButton::Right, |_, _, cx| cx.stop_propagation())
            .on_mouse_up(MouseButton::Middle, |_, _, cx| cx.stop_propagation())
            .on_mouse_move(|ev, _, cx| {
                let _ = crate::ui::drag_number::handle_global_numeric_mouse_move(ev, cx);
                let _ = crate::ui::scrollbar::handle_global_scrollbar_mouse_move(ev.position, cx);
                cx.stop_propagation();
            })
            .on_scroll(|_, _, cx| cx.stop_propagation())
            .child(
                div()
                    .id("asset-importer-modal")
                    .occlude()
                    .w(px(580.0))
                    .rounded(px(RADIUS_LG))
                    .bg(c(PANEL_BG))
                    .border_1()
                    .border_color(c(BORDER))
                    .shadow(shadow_modal())
                    .font_family(FONT_UI)
                    .flex()
                    .flex_col()
                    .overflow_hidden()
                    .on_mouse_down(MouseButton::Left, |_, _, cx| cx.stop_propagation())
                    // Header
                    .child(
                        div()
                            .h(px(36.0))
                            .px_3()
                            .bg(c(HEADER_BG))
                            .border_b_1()
                            .border_color(c(BORDER_SUBTLE))
                            .flex()
                            .items_center()
                            .justify_between()
                            .child(
                                div()
                                    .flex()
                                    .items_center()
                                    .gap_2()
                                    .child(lucide_icon(Icon::Box, 14.0, ACCENT_STATIC_MESH))
                                    .child(
                                        div()
                                            .text_size(font_md())
                                            .font_weight(gpui::FontWeight::SEMIBOLD)
                                            .text_color(c(TEXT))
                                            .child("Asset Importer"),
                                    ),
                            )
                            .child(icon_button("imp-close", Icon::X, false, 22.0).on_click(
                                move |_, _, cx| {
                                    st_cls.borrow_mut().is_open = false;
                                    notify_editor_views(EditorViewKind::Workspace, cx);
                                },
                            )),
                    )
                    // Body
                    .child(
                        div()
                            .p_3()
                            .flex()
                            .flex_col()
                            .gap_2p5()
                            // File selector row
                            .child(
                                div()
                                    .p_2()
                                    .rounded(px(RADIUS_SM))
                                    .bg(c(SURFACE))
                                    .border_1()
                                    .border_color(c(BORDER_SUBTLE))
                                    .flex()
                                    .flex_col()
                                    .gap_1p5()
                                    .child(
                                        div()
                                            .flex()
                                            .items_center()
                                            .justify_between()
                                            .gap_2()
                                            .child(
                                                div()
                                                    .flex_1()
                                                    .min_w_0()
                                                    .text_size(font_xs())
                                                    .text_color(c(if source_path.is_some() {
                                                        TEXT
                                                    } else {
                                                        TEXT_MUTED
                                                    }))
                                                    .truncate()
                                                    .child(src_label),
                                            )
                                            .child(
                                                ui_button(
                                                    "imp-browse",
                                                    "Browse...",
                                                    ButtonVariant::Secondary,
                                                    ButtonSize::Xs,
                                                    Some(Icon::FolderOpen),
                                                )
                                                .on_click(move |_, _, cx| {
                                                    let rx = cx.prompt_for_paths(PathPromptOptions {
                                                        files: true,
                                                        directories: false,
                                                        multiple: false,
                                                        prompt: Some("Select Asset (3D Mesh, Texture, or RmlUI)".into()),
                                                        filters: vec![
                                                            gpui::FileDialogFilter {
                                                                name: "Supported Assets (3D, Texture & RmlUI)".into(),
                                                                extensions: vec![
                                                                    "fbx".into(),
                                                                    "gltf".into(),
                                                                    "glb".into(),
                                                                    "obj".into(),
                                                                    "png".into(),
                                                                    "jpg".into(),
                                                                    "jpeg".into(),
                                                                    "hdr".into(),
                                                                    "exr".into(),
                                                                    "tga".into(),
                                                                    "rml".into(),
                                                                    "rcss".into(),
                                                                    "html".into(),
                                                                    "htm".into(),
                                                                    "css".into(),
                                                                ],
                                                            },
                                                            gpui::FileDialogFilter {
                                                                name: "3D Models".into(),
                                                                extensions: vec!["fbx".into(), "gltf".into(), "glb".into(), "obj".into()],
                                                            },
                                                            gpui::FileDialogFilter {
                                                                name: "Textures".into(),
                                                                extensions: vec!["png".into(), "jpg".into(), "jpeg".into(), "hdr".into(), "exr".into(), "tga".into()],
                                                            },
                                                            gpui::FileDialogFilter {
                                                                name: "RmlUI Documents & Styles".into(),
                                                                extensions: vec![
                                                                    "rml".into(),
                                                                    "rcss".into(),
                                                                    "html".into(),
                                                                    "htm".into(),
                                                                    "css".into(),
                                                                ],
                                                            },
                                                        ],
                                                        ..Default::default()
                                                    });
                                                    let st_async = st_pick.clone();
                                                    let eng_async = eng_pick.clone();
                                                    cx.spawn(async move |cx| {
                                                        if let Ok(Ok(Some(paths))) = rx.await {
                                                            if let Some(p) = paths.into_iter().next() {
                                                                let ok_ext = p
                                                                    .extension()
                                                                    .and_then(|e| e.to_str())
                                                                    .is_some_and(|e| {
                                                                        matches!(
                                                                            e.to_ascii_lowercase().as_str(),
                                                                            "fbx" | "gltf" | "glb" | "obj" | "png" | "jpg" | "jpeg" | "hdr" | "exr" | "tga" | "rml" | "rcss" | "html" | "htm" | "css"
                                                                        )
                                                                    });
                                                                if ok_ext {
                                                                    let is_mesh = !is_ui_asset_path(&p) && !is_texture_asset_path(&p);
                                                                    let insp_gen = {
                                                                        let mut st = st_async.borrow_mut();
                                                                        st.set_source(p.clone(), &eng_async.borrow());
                                                                        st.inspect_generation
                                                                    };
                                                                    let _ = cx.update(|cx| {
                                                                        notify_editor_views(EditorViewKind::Workspace, cx);
                                                                    });
                                                                    if is_mesh {
                                                                        let p_str = p.to_string_lossy().into_owned();
                                                                        let info = cx
                                                                            .background_executor()
                                                                            .spawn(async move {
                                                                                EngineBridge::inspect_mesh_file_owned(&p_str)
                                                                            })
                                                                            .await;
                                                                        let _ = cx.update(|cx| {
                                                                            let mut st = st_async.borrow_mut();
                                                                            if st.inspect_generation == insp_gen {
                                                                                if let Some(skel) = info.get("isSkinned").and_then(|v| v.as_bool()) {
                                                                                    st.options.as_skeletal = skel;
                                                                                }
                                                                                st.inspection = Some(info);
                                                                                st.is_inspecting = false;
                                                                                st.status_message = None;
                                                                            }
                                                                            notify_editor_views(EditorViewKind::Workspace, cx);
                                                                        });
                                                                    }
                                                                } else {
                                                                    log::warn!("Refused unsupported import extension: {}", p.display());
                                                                }
                                                            }
                                                        }
                                                    })
                                                    .detach();
                                                }),
                                            ),
                                    )
                                    .child(
                                        div()
                                            .text_size(font_xs())
                                            .text_color(c(TEXT_MUTED))
                                            .truncate()
                                            .child(format!("Target Folder: {dst_label}")),
                                    )
                                    .child(
                                        div()
                                            .text_size(font_xs())
                                            .text_color(c(STATUS_INFO))
                                            .child(if is_ui_source {
                                                "Copies the RmlUI markup/stylesheet (.rml/.rcss/.html/.css) into the target folder and registers it for live editing and hot-reload."
                                            } else if is_texture_source {
                                                "Copies the texture (.png/.jpg/.jpeg/.hdr/.exr/.tga) asynchronously into the target folder and registers it in the Asset Registry."
                                            } else {
                                                "Emits self-contained native assets (.mesh/.skmesh/.ixskel/.ixanim/.ixmat/.ixprefab) in the background without blocking the UI."
                                            }),
                                    ),
                            )
                            // Texture import summary card
                            .when(is_texture_source, |this| {
                                let fname = source_path
                                    .as_ref()
                                    .and_then(|p| p.file_name())
                                    .map(|s| s.to_string_lossy().into_owned())
                                    .unwrap_or_default();
                                let ext = source_path
                                    .as_ref()
                                    .and_then(|p| p.extension())
                                    .map(|s| s.to_string_lossy().to_ascii_uppercase())
                                    .unwrap_or_else(|| "IMG".into());
                                let size_kb = source_path
                                    .as_ref()
                                    .and_then(|p| std::fs::metadata(p).ok())
                                    .map(|m| m.len() as f64 / 1024.0)
                                    .unwrap_or(0.0);
                                this.child(
                                    div()
                                        .p_2()
                                        .rounded(px(RADIUS_SM))
                                        .bg(c(SURFACE))
                                        .border_1()
                                        .border_color(c(BORDER_SUBTLE))
                                        .flex()
                                        .items_center()
                                        .justify_between()
                                        .child(
                                            div()
                                                .flex()
                                                .items_center()
                                                .gap_1p5()
                                                .child(lucide_icon(Icon::Image, 14.0, STATUS_INFO))
                                                .child(div().text_size(font_xs()).text_color(c(TEXT)).child(fname)),
                                        )
                                        .child(
                                            div()
                                                .flex()
                                                .items_center()
                                                .gap_1()
                                                .child(ui_badge(ext, Some(STATUS_INFO)))
                                                .child(ui_badge(format!("{size_kb:.1} KB"), None)),
                                        ),
                                )
                            })
                            // Inspection summary
                            .when_some(inspection.filter(|_| !is_non_mesh), |this, insp| {
                                let valid = insp.get("valid").and_then(|v| v.as_bool()).unwrap_or(false);
                                let fmt = insp.get("sourceFormat").and_then(|v| v.as_str()).unwrap_or("Unknown");
                                let meshes = insp.get("meshCount").and_then(|v| v.as_i64()).unwrap_or(0);
                                let mats = insp.get("materialCount").and_then(|v| v.as_i64()).unwrap_or(0);
                                let bones = insp.get("boneCount").and_then(|v| v.as_i64()).unwrap_or(0);
                                let anims = insp
                                    .get("animations")
                                    .and_then(|v| v.as_array())
                                    .map(|a| a.len())
                                    .unwrap_or(0);
                                this.child(
                                    div()
                                        .p_2()
                                        .rounded(px(RADIUS_SM))
                                        .bg(c(SURFACE))
                                        .border_1()
                                        .border_color(c(BORDER_SUBTLE))
                                        .flex()
                                        .items_center()
                                        .justify_between()
                                        .child(
                                            div()
                                                .flex()
                                                .items_center()
                                                .gap_1p5()
                                                .child(ui_badge(
                                                    if valid { fmt.to_string() } else { "Uninspected".to_string() },
                                                    Some(if valid { STATUS_SUCCESS } else { STATUS_WARNING }),
                                                ))
                                                .child(ui_badge(format!("{meshes} Meshes"), Some(STATUS_INFO)))
                                                .child(ui_badge(format!("{mats} Materials"), None))
                                                .child(ui_badge(format!("{bones} Bones"), None))
                                                .child(ui_badge(format!("{anims} Anims"), None)),
                                        ),
                                )
                            })
                            // Options (hidden for RmlUI / Texture imports)
                            .when(!is_non_mesh, |this| {
                                let st_sk_slot = state.clone();
                                this.child(
                                div()
                                    .p_2()
                                    .rounded(px(RADIUS_SM))
                                    .bg(c(SURFACE))
                                    .border_1()
                                    .border_color(c(BORDER_SUBTLE))
                                    .flex()
                                    .flex_col()
                                    .gap_1()
                                    .child(make_opt_switch("imp-skel", "Import as Skeletal Mesh", opts.as_skeletal, |o, v| o.as_skeletal = v))
                                    .when(opts.as_skeletal, |d| {
                                        d.child(make_opt_switch("imp-skel-mesh", "Import Mesh", opts.import_mesh, |o, v| o.import_mesh = v))
                                            .child(make_opt_switch("imp-skel-skel", "Import Skeleton", opts.import_skeleton, |o, v| o.import_skeleton = v))
                                            .child(make_opt_switch("imp-skel-anim", "Import Animations", opts.import_animations, |o, v| o.import_animations = v))
                                            .when(opts.import_animations, |ad| {
                                                ad.child(make_opt_switch("imp-use-ext-sk", "Use Existing Skeleton for Animations", opts.use_existing_skeleton, |o, v| o.use_existing_skeleton = v))
                                                    .when(opts.use_existing_skeleton, |sd| {
                                                        sd.child(crate::ui::asset_slot::ui_asset_slot(
                                                            "imp-ext-skel-slot",
                                                            "Target Skeleton",
                                                            opts.existing_skeleton_handle,
                                                            &["Skeleton"],
                                                            true,
                                                            engine,
                                                            overlay,
                                                            move |new_h, cx| {
                                                                let mut st = st_sk_slot.borrow_mut();
                                                                st.options.existing_skeleton_handle = new_h;
                                                                if new_h != 0 {
                                                                    st.options.use_existing_skeleton = true;
                                                                }
                                                                notify_editor_views(EditorViewKind::Workspace, cx);
                                                            },
                                                        ))
                                                    })
                                            })
                                    })
                                    .child(make_opt_switch("imp-track-src", "Track External Source (Hot-Reload)", opts.track_source_asset, |o, v| o.track_source_asset = v))
                                    .child(
                                        div()
                                            .h(px(22.0))
                                            .flex()
                                            .items_center()
                                            .justify_between()
                                            .text_size(font_xs())
                                            .child(div().text_color(c(TEXT_SECONDARY)).child("Import Scale"))
                                            .child(crate::ui::drag_number::ui_drag_number_with_steppers(
                                                "imp-import-scale",
                                                opts.import_scale,
                                                0.1,
                                                0.01,
                                                100.0,
                                                "",
                                                Some(52.0),
                                                false,
                                                move |next, cx| {
                                                    st_s0.borrow_mut().options.import_scale = next;
                                                    notify_editor_views(EditorViewKind::Workspace, cx);
                                                },
                                            )),
                                    )
                                    .child(make_opt_switch("imp-units", "Convert Scene Units", opts.convert_scene_units, |o, v| o.convert_scene_units = v))
                                    .child(make_opt_switch("imp-uv", "Flip UVs", opts.flip_uvs, |o, v| o.flip_uvs = v))
                                    .child(make_opt_switch("imp-norm", "Compute Normals if Missing", opts.compute_normals_if_missing, |o, v| o.compute_normals_if_missing = v))
                                    .child(make_opt_switch("imp-tan", "Compute Tangents", opts.compute_tangents, |o, v| o.compute_tangents = v))
                                    .child(make_opt_switch("imp-comb", "Combine Meshes", opts.combine_meshes, |o, v| o.combine_meshes = v))
                                    .child(make_opt_switch("imp-pref", "Generate Prefab", opts.generate_prefab, |o, v| o.generate_prefab = v))
                                    .child(make_opt_switch("imp-mat", "Import Materials", opts.import_materials, |o, v| o.import_materials = v))
                                    .child(make_opt_switch("imp-tex", "Import Textures", opts.import_textures, |o, v| o.import_textures = v))
                                    .child(make_opt_switch("imp-opt", "Optimize Mesh", opts.optimize_mesh, |o, v| o.optimize_mesh = v))
                                    .child(make_opt_switch("imp-lod", "Generate LODs", opts.generate_lods, |o, v| o.generate_lods = v))
                                    .when(opts.generate_lods, |d| {
                                        d.child(
                                            div()
                                                .h(px(22.0))
                                                .flex()
                                                .items_center()
                                                .justify_between()
                                                .text_size(font_xs())
                                                .child(div().text_color(c(TEXT_SECONDARY)).child("LOD Count"))
                                                .child(crate::ui::drag_number::ui_drag_number_with_steppers(
                                                    "imp-lod-cnt",
                                                    opts.lod_count as f32,
                                                    1.0,
                                                    1.0,
                                                    8.0,
                                                    "",
                                                    Some(40.0),
                                                    true,
                                                    move |next, cx| {
                                                        st_l0.borrow_mut().options.lod_count = (next.round() as u32).clamp(1, 8);
                                                        notify_editor_views(EditorViewKind::Workspace, cx);
                                                    },
                                                )),
                                        )
                                    }),
                                )
                            })
                            .when_some(status, |this, (ok, msg)| {
                                this.child(
                                    div()
                                        .text_size(font_xs())
                                        .text_color(c(if ok { STATUS_SUCCESS } else { STATUS_WARNING }))
                                        .child(msg),
                                )
                            }),
                    )
                    // Footer
                    .child(
                        div()
                            .h(px(40.0))
                            .px_3()
                            .bg(c(HEADER_BG))
                            .border_t_1()
                            .border_color(c(BORDER_SUBTLE))
                            .flex()
                            .items_center()
                            .justify_end()
                            .gap_2()
                            .child(
                                ui_button(
                                    "imp-run",
                                    "Import Asset",
                                    ButtonVariant::Primary,
                                    ButtonSize::Sm,
                                    Some(Icon::Check),
                                )
                                .when(!can_import, |b| b.opacity(0.45))
                                .on_click(move |_, _, cx| {
                                    let (src, dst, o) = {
                                        let st = st_imp.borrow();
                                        (st.source_path.clone(), st.dest_dir.clone(), st.options.clone())
                                    };
                                    if let Some(src_p) = src {
                                        if is_ui_asset_path(&src_p) {
                                            let dst_dir = dst.unwrap_or_else(|| {
                                                eng_imp
                                                    .borrow()
                                                    .project_asset_directory()
                                                    .map(PathBuf::from)
                                                    .unwrap_or_default()
                                            });
                                            let file_name = src_p.file_name().unwrap_or_default();
                                            let target = dst_dir.join(file_name);
                                            let _ = std::fs::create_dir_all(&dst_dir);
                                            match std::fs::copy(&src_p, &target) {
                                                Ok(_) => {
                                                    eng_imp.borrow().asset_manager_refresh();
                                                    st_imp.borrow_mut().is_open = false;
                                                    on_imported(cx);
                                                }
                                                Err(err) => {
                                                    st_imp.borrow_mut().status_message = Some((false, format!("Copy failed: {err}")));
                                                }
                                            }
                                            notify_editor_views(EditorViewKind::Workspace, cx);
                                            return;
                                        }
                                        if is_texture_asset_path(&src_p) {
                                            let dst_str = dst
                                                .map(|d| d.to_string_lossy().into_owned())
                                                .unwrap_or_default();
                                            let ok = eng_imp.borrow().import_texture_file_async(
                                                &src_p.to_string_lossy(),
                                                &dst_str,
                                            );
                                            if ok {
                                                st_imp.borrow_mut().is_open = false;
                                            } else {
                                                st_imp.borrow_mut().status_message = Some((false, "Texture import failed — check Console log.".into()));
                                            }
                                            notify_editor_views(EditorViewKind::Workspace, cx);
                                            return;
                                        }
                                        let dst_str = dst
                                            .map(|d| d.to_string_lossy().into_owned())
                                            .unwrap_or_default();
                                        let payload = serde_json::json!({
                                            "asSkeletal": o.as_skeletal,
                                            "trackSourceAsset": o.track_source_asset,
                                            "importMesh": o.import_mesh,
                                            "importSkeleton": o.import_skeleton,
                                            "importAnimations": o.import_animations,
                                            "useExistingSkeletonForAnimations": o.use_existing_skeleton && o.existing_skeleton_handle != 0,
                                            "existingSkeletonHandle": o.existing_skeleton_handle,
                                            "importScale": o.import_scale,
                                            "convertSceneUnits": o.convert_scene_units,
                                            "flipUVs": o.flip_uvs,
                                            "computeNormalsIfMissing": o.compute_normals_if_missing,
                                            "computeTangents": o.compute_tangents,
                                            "combineMeshes": o.combine_meshes,
                                            "generatePrefab": o.generate_prefab,
                                            "importMaterials": o.import_materials,
                                            "importTextures": o.import_textures,
                                            "bakeNodeTransforms": o.bake_node_transforms,
                                            "optimizeMesh": o.optimize_mesh,
                                            "generateLODs": o.generate_lods,
                                            "lodCount": o.lod_count,
                                        });
                                        let ok = eng_imp.borrow().import_mesh_file_async(
                                            &src_p.to_string_lossy(),
                                            &dst_str,
                                            &payload,
                                        );
                                        if ok {
                                            st_imp.borrow_mut().is_open = false;
                                        } else {
                                            st_imp.borrow_mut().status_message = Some((false, "Import failed — check Console log.".into()));
                                        }
                                        notify_editor_views(EditorViewKind::Workspace, cx);
                                    }
                                }),
                            ),
                    ),
            )
            .into_any_element(),
    )
}

fn imp_step(
    id: &'static str,
    lbl: &'static str,
    on_click: impl Fn(&mut Window, &mut App) + 'static,
) -> gpui::Stateful<gpui::Div> {
    crate::ui::controls::mini_button(id)
        .on_click(move |_, w, cx| on_click(w, cx))
        .child(lbl)
}
