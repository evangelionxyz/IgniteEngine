#![allow(dead_code)]

//! Multi-file, type-sorted Asset Importer supporting all importable asset types defined in
//! `ignite/core/src/ignite/core/asset_types.hpp`.
//!
//! Flow:
//! 1. Clicking Import opens the OS multi-file picker directly (no empty modal first).
//! 2. Selected files are grouped & sorted by `ImportAssetKind` (Texture -> Audio -> Font ->
//!    UI Document -> Script/Shader -> Mesh -> Native Asset).
//! 3. Each asset type displays its own import options (matching `asset_importer_panel.cpp`).
//! 4. Toggling "Skip dialog for same asset type as this file" applies the chosen options to
//!    all remaining queued files of that same type, then re-opens the dialog when advancing
//!    to the next distinct asset type.

use std::sync::atomic::{AtomicU64, Ordering};
use std::cell::RefCell;
use std::collections::{BTreeMap, VecDeque};
use std::path::{Path, PathBuf};
use std::rc::Rc;

use gpui::{
    AnyElement, App, FileDialogFilter, MouseButton, ParentElement, PathPromptOptions,
    ScrollHandle, Styled, Window, div, prelude::*, px,
};

use crate::engine::EngineBridge;
use crate::ui::asset_slot::ui_asset_slot;
use crate::ui::controls::{
    ButtonSize, ButtonVariant, icon_button, segmented_pill, ui_badge, ui_button, ui_switch,
};
use crate::ui::icons::{Icon, lucide_icon};
use crate::ui::overlay::{EditorViewKind, OverlayState, notify_editor_views};
use crate::ui::scrollbar::{AxisMode, scroll_area};
use crate::ui::theme::{
    ACCENT_AUDIO, ACCENT_ENVIRONMENT, ACCENT_MATERIAL, ACCENT_SCRIPT_CS, ACCENT_SKELETAL_MESH,
    ACCENT_STATIC_MESH, ACCENT_WIDGET, BORDER, BORDER_SUBTLE, FONT_UI, HEADER_BG, PANEL_BG,
    RADIUS_LG, RADIUS_SM, STATUS_WARNING, SURFACE, TEXT, TEXT_MUTED,
    TEXT_SECONDARY, c, font_md, font_xs, shadow_modal,
};

/// Ordered categories used to sort multi-file import batches by asset type.
#[derive(Clone, Copy, Debug, PartialEq, Eq, PartialOrd, Ord, Hash)]
pub enum ImportAssetKind {
    Texture = 0,
    Audio = 1,
    Font = 2,
    UiDocument = 3,
    ScriptOrShader = 4,
    Mesh = 5,
    NativeAsset = 6,
}

impl ImportAssetKind {
    pub fn label(self) -> &'static str {
        match self {
            Self::Texture => "Texture",
            Self::Audio => "Audio",
            Self::Font => "Font",
            Self::UiDocument => "UI Document / Style",
            Self::ScriptOrShader => "Script / Shader",
            Self::Mesh => "3D Mesh / Animation",
            Self::NativeAsset => "Ignite Asset",
        }
    }

    pub fn plural_label(self) -> &'static str {
        match self {
            Self::Texture => "Textures",
            Self::Audio => "Audio Files",
            Self::Font => "Fonts",
            Self::UiDocument => "UI Files",
            Self::ScriptOrShader => "Scripts / Shaders",
            Self::Mesh => "Meshes",
            Self::NativeAsset => "Assets",
        }
    }

    pub fn icon(self) -> Icon {
        match self {
            Self::Texture => Icon::Image,
            Self::Audio => Icon::Volume2,
            Self::Font => Icon::File,
            Self::UiDocument => Icon::FileCode,
            Self::ScriptOrShader => Icon::Code,
            Self::Mesh => Icon::Box,
            Self::NativeAsset => Icon::File,
        }
    }

    pub fn accent(self) -> u32 {
        match self {
            Self::Texture => ACCENT_ENVIRONMENT,
            Self::Audio => ACCENT_AUDIO,
            Self::Font => ACCENT_WIDGET,
            Self::UiDocument => ACCENT_MATERIAL,
            Self::ScriptOrShader => ACCENT_SCRIPT_CS,
            Self::Mesh => ACCENT_STATIC_MESH,
            Self::NativeAsset => ACCENT_SKELETAL_MESH,
        }
    }
}

/// Maps every importable extension in `asset_types.hpp` (excluding `.meta`/`.ixproj`) to its
/// import queue category.
pub fn classify_import_path(path: &Path) -> Option<ImportAssetKind> {
    let ext = path.extension()?.to_str()?.to_ascii_lowercase();
    match ext.as_str() {
        // Textures
        "png" | "jpg" | "jpeg" | "exr" | "hdr" | "tga" | "dds" => Some(ImportAssetKind::Texture),
        // Audio
        "mp3" | "flac" | "wav" => Some(ImportAssetKind::Audio),
        // Fonts
        "otf" | "ttf" => Some(ImportAssetKind::Font),
        // RmlUI documents & stylesheets
        "rml" | "html" | "htm" | "rcss" | "css" => Some(ImportAssetKind::UiDocument),
        // Scripts & shaders
        "lua" | "cs" | "hlsl" => Some(ImportAssetKind::ScriptOrShader),
        // External 3D models / rigs / animations
        "fbx" | "gltf" | "glb" | "obj" => Some(ImportAssetKind::Mesh),
        // Native Ignite assets
        "mesh" | "skmesh" | "ixanim" | "ixloco" | "ixskel" | "bsp" | "mtg" | "ixmat"
        | "ixmat2d" | "ixenv" | "ixsp" | "anim2d" | "ac" | "ac2d" | "ter" | "wdgt"
        | "ixscene" | "ixworld" | "ixprefab" | "ixso" | "ixinput" => {
            Some(ImportAssetKind::NativeAsset)
        }
        _ => None,
    }
}

/// Builds the full OS file-picker filter list covering every importable extension.
pub fn all_supported_filters() -> Vec<FileDialogFilter> {
    vec![
        FileDialogFilter {
            name: "All Supported Assets".into(),
            extensions: vec![
                "fbx", "gltf", "glb", "obj", "png", "jpg", "jpeg", "hdr", "exr", "tga", "dds", "wav",
                "mp3", "flac", "ttf", "otf", "rml", "rcss", "html", "htm", "css", "lua", "cs",
                "hlsl", "mesh", "skmesh", "ixanim", "ixloco", "ixskel", "bsp", "mtg", "ixmat",
                "ixmat2d", "ixenv", "ixsp", "anim2d", "ac", "ac2d", "ter", "wdgt", "ixscene",
                "ixworld", "ixprefab", "ixso", "ixinput",
            ]
            .into_iter()
            .map(Into::into)
            .collect(),
        },
        FileDialogFilter {
            name: "3D Models & Animations".into(),
            extensions: ["fbx", "gltf", "glb", "obj"]
                .into_iter()
                .map(Into::into)
                .collect(),
        },
        FileDialogFilter {
            name: "Textures".into(),
            extensions: ["png", "jpg", "jpeg", "hdr", "exr", "tga", "dds"]
                .into_iter()
                .map(Into::into)
                .collect(),
        },
        FileDialogFilter {
            name: "Audio".into(),
            extensions: ["wav", "mp3", "flac"].into_iter().map(Into::into).collect(),
        },
        FileDialogFilter {
            name: "Fonts".into(),
            extensions: ["ttf", "otf"].into_iter().map(Into::into).collect(),
        },
        FileDialogFilter {
            name: "UI Documents & Styles".into(),
            extensions: ["rml", "rcss", "html", "htm", "css"]
                .into_iter()
                .map(Into::into)
                .collect(),
        },
        FileDialogFilter {
            name: "Scripts & Shaders".into(),
            extensions: ["lua", "cs", "hlsl"].into_iter().map(Into::into).collect(),
        },
        FileDialogFilter {
            name: "Ignite Assets".into(),
            extensions: [
                "mesh", "skmesh", "ixanim", "ixloco", "ixskel", "bsp", "mtg", "ixmat", "ixmat2d",
                "ixenv", "ixsp", "anim2d", "ac", "ac2d", "ter", "wdgt", "ixscene", "ixworld",
                "ixprefab", "ixso", "ixinput",
            ]
            .into_iter()
            .map(Into::into)
            .collect(),
        },
    ]
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum ImportCollisionPolicy {
    ReuseExisting,
    CreateSeparate,
}

impl ImportCollisionPolicy {
    pub fn as_str(self) -> &'static str {
        match self {
            Self::ReuseExisting => "reuse",
            Self::CreateSeparate => "separate",
        }
    }
}

#[derive(Clone, Debug)]
/// Import options for static or skeletal mesh imports (aligned with `asset_importer_panel.cpp`).
pub struct MeshImportOptionsState {
    pub track_source_asset: bool,
    pub import_mesh: bool,
    pub import_skeleton: bool,
    pub import_animations: bool,
    pub use_existing_skeleton: bool,
    pub existing_skeleton_handle: u64,
    pub import_all_animations: bool,
    pub animation_sample_rate: f32,
    pub force_rebuild: bool,
    pub import_scale: f32,
    pub convert_scene_units: bool,
    pub bake_node_transforms: bool,
    pub flip_uvs: bool,
    pub import_vertex_colors: bool,
    pub compute_normals_if_missing: bool,
    pub compute_tangents: bool,
    pub combine_meshes: bool,
    pub generate_prefab: bool,
    pub import_materials: bool,
    pub import_textures: bool,
    pub batch_material_collision: ImportCollisionPolicy,
    pub existing_material_collision: ImportCollisionPolicy,
    pub optimize_mesh: bool,
    pub generate_lods: bool,
    pub lod_count: u32,
}

impl Default for MeshImportOptionsState {
    fn default() -> Self {
        Self {
            track_source_asset: false,
            import_mesh: true,
            import_skeleton: true,
            import_animations: true,
            use_existing_skeleton: false,
            existing_skeleton_handle: 0,
            import_all_animations: true,
            animation_sample_rate: 30.0,
            force_rebuild: false,
            import_scale: 1.0,
            convert_scene_units: true,
            bake_node_transforms: true,
            flip_uvs: false,
            import_vertex_colors: true,
            compute_normals_if_missing: true,
            compute_tangents: true,
            combine_meshes: false,
            generate_prefab: true,
            import_materials: true,
            import_textures: true,
            batch_material_collision: ImportCollisionPolicy::ReuseExisting,
            existing_material_collision: ImportCollisionPolicy::CreateSeparate,
            optimize_mesh: true,
            generate_lods: true,
            lod_count: 4,
        }
    }
}

impl MeshImportOptionsState {
    pub fn to_json(&self, as_skeletal: bool, batch_session_id: u64) -> serde_json::Value {
        serde_json::json!({
            "asSkeletal": as_skeletal,
            "trackSourceAsset": self.track_source_asset,
            "importMesh": self.import_mesh,
            "importSkeleton": self.import_skeleton,
            "importAnimations": self.import_animations,
            "useExistingSkeletonForAnimations": self.use_existing_skeleton,
            "existingSkeletonHandle": self.existing_skeleton_handle,
            "importAllAnimations": self.import_all_animations,
            "animationSampleRate": self.animation_sample_rate,
            "forceRebuild": self.force_rebuild,
            "importScale": self.import_scale,
            "convertSceneUnits": self.convert_scene_units,
            "bakeNodeTransforms": if as_skeletal { false } else { self.bake_node_transforms },
            "flipUVs": self.flip_uvs,
            "importVertexColors": self.import_vertex_colors,
            "computeNormalsIfMissing": self.compute_normals_if_missing,
            "computeTangents": self.compute_tangents,
            "combineMeshes": self.combine_meshes,
            "generatePrefab": if self.combine_meshes { false } else { self.generate_prefab },
            "importMaterials": self.import_materials,
            "importTextures": if self.import_materials { self.import_textures } else { false },
            "batchSessionId": batch_session_id,
            "batchMaterialCollision": self.batch_material_collision.as_str(),
            "existingMaterialCollision": self.existing_material_collision.as_str(),
            "optimizeMesh": self.optimize_mesh,
            "generateLODs": self.generate_lods,
            "lodCount": self.lod_count,
        })
    }
}

/// Queue & modal state for the multi-file, type-sorted Asset Importer.
pub struct AssetImporterState {
    pub is_open: bool,
    pub dest_dir: Option<PathBuf>,
    pub queue: BTreeMap<ImportAssetKind, VecDeque<PathBuf>>,
    pub current_kind: Option<ImportAssetKind>,
    pub current_path: Option<PathBuf>,
    pub batch_session_id: u64,
    pub skip_dialog_for_same_type: bool,
    pub total_items: usize,
    pub processed_items: usize,
    pub inspection: Option<serde_json::Value>,
    pub is_inspecting: bool,
    pub inspect_generation: u64,
    pub mesh_import_as_skeletal: bool,
    pub static_options: MeshImportOptionsState,
    pub skeletal_options: MeshImportOptionsState,
    pub status_message: Option<(bool, String)>,
    pub body_scroll: ScrollHandle,
}

impl Default for AssetImporterState {
    fn default() -> Self {
        Self {
            is_open: false,
            dest_dir: None,
            queue: BTreeMap::new(),
            current_kind: None,
            current_path: None,
            batch_session_id: 0,
            skip_dialog_for_same_type: false,
            total_items: 0,
            processed_items: 0,
            inspection: None,
            is_inspecting: false,
            inspect_generation: 0,
            mesh_import_as_skeletal: false,
            static_options: MeshImportOptionsState::default(),
            skeletal_options: MeshImportOptionsState::default(),
            status_message: None,
            body_scroll: ScrollHandle::new(),
        }
    }
}

impl AssetImporterState {
    /// Clears the pending batch queue and closes the dialog.
    pub fn reset(&mut self) {
        self.is_open = false;
        self.queue.clear();
        self.current_kind = None;
        self.current_path = None;
        self.batch_session_id = 0;
        self.skip_dialog_for_same_type = false;
        self.total_items = 0;
        self.processed_items = 0;
        self.inspection = None;
        self.is_inspecting = false;
        self.status_message = None;
    }

    /// Groups supported files by `ImportAssetKind` (deterministic type order) and opens the first item.
    /// Returns `Some(path)` when the newly selected item is a mesh that needs async inspection.
    pub fn enqueue_files(
        &mut self,
        paths: Vec<PathBuf>,
        dest_dir: Option<PathBuf>,
        engine: &EngineBridge,
    ) -> Option<(PathBuf, u64)> {
        static NEXT_BATCH_SESSION_ID: AtomicU64 = AtomicU64::new(1);

        self.reset();
        self.dest_dir = dest_dir
            .or_else(|| engine.project_asset_directory().map(PathBuf::from))
            .or_else(|| engine.project_directory().map(PathBuf::from));

        let mut total = 0usize;
        for p in paths {
            if let Some(kind) = classify_import_path(&p) {
                self.queue.entry(kind).or_default().push_back(p);
                total += 1;
            } else {
                log::warn!("Skipped unsupported import extension: {}", p.display());
            }
        }
        if total == 0 {
            return None;
        }
        self.batch_session_id = NEXT_BATCH_SESSION_ID.fetch_add(1, Ordering::Relaxed);
        self.total_items = total;
        self.processed_items = 0;
        self.is_open = true;
        self.advance_to_next()
    }

    /// Pops the next queued file in sorted `ImportAssetKind` order, resetting
    /// `skip_dialog_for_same_type` whenever transitioning to a new asset type.
    pub fn advance_to_next(&mut self) -> Option<(PathBuf, u64)> {
        let prev_kind = self.current_kind;
        self.inspection = None;
        self.is_inspecting = false;
        self.status_message = None;

        // Clean empty leading queues
        let next_kind = self
            .queue
            .iter()
            .find(|(_, q)| !q.is_empty())
            .map(|(k, _)| *k);

        let Some(kind) = next_kind else {
            self.reset();
            return None;
        };

        let path = self.queue.get_mut(&kind).and_then(|q| q.pop_front());
        if self.queue.get(&kind).is_some_and(|q| q.is_empty()) {
            self.queue.remove(&kind);
        }

        if prev_kind != Some(kind) {
            self.skip_dialog_for_same_type = false;
        }
        self.current_kind = Some(kind);
        self.current_path = path.clone();
        self.is_open = true;

        if kind == ImportAssetKind::Mesh {
            if let Some(p) = path {
                self.inspect_generation = self.inspect_generation.wrapping_add(1);
                self.is_inspecting = true;
                self.status_message = Some((true, "Inspecting 3D source file...".into()));
                return Some((p, self.inspect_generation));
            }
        }
        None
    }

    /// Returns how many additional queued files share `kind` after the currently displayed file.
    pub fn remaining_of_kind(&self, kind: ImportAssetKind) -> usize {
        self.queue.get(&kind).map(|q| q.len()).unwrap_or(0)
    }

    /// Dispatches async import for the current file (and all remaining files of the same type
    /// when `skip_dialog_for_same_type` is true), then advances to the next asset type (if any).
    /// Returns `(mesh_to_inspect, dispatched_count)`.
    pub fn import_current_and_advance(
        &mut self,
        engine: &EngineBridge,
    ) -> (Option<(PathBuf, u64)>, usize) {
        let (Some(kind), Some(cur_path)) = (self.current_kind, self.current_path.clone()) else {
            return (None, 0);
        };
        let dst = self
            .dest_dir
            .as_ref()
            .map(|p| p.to_string_lossy().into_owned())
            .unwrap_or_default();

        let mut batch = vec![cur_path];
        if self.skip_dialog_for_same_type {
            if let Some(mut rest) = self.queue.remove(&kind) {
                batch.extend(rest.drain(..));
            }
        }

        let as_skeletal = self.mesh_import_as_skeletal;
        let mesh_opts_json = if as_skeletal {
            self.skeletal_options.to_json(true, self.batch_session_id)
        } else {
            self.static_options.to_json(false, self.batch_session_id)
        };

        let mut dispatched = 0usize;
        for src in batch {
            let src_s = src.to_string_lossy();
            let ok = match kind {
                ImportAssetKind::Mesh => engine.import_mesh_file_async(&src_s, &dst, &mesh_opts_json),
                ImportAssetKind::Texture => engine.import_texture_file_async(&src_s, &dst),
                _ => engine.import_asset_file_async(&src_s, &dst),
            };
            if ok {
                dispatched += 1;
            }
            self.processed_items += 1;
        }

        let next_inspect = self.advance_to_next();
        (next_inspect, dispatched)
    }

    /// Skips the current file (or all remaining of its type if skip toggle is enabled).
    pub fn skip_current(&mut self) -> Option<(PathBuf, u64)> {
        if let Some(kind) = self.current_kind {
            if self.skip_dialog_for_same_type {
                let extra = self.queue.remove(&kind).map(|q| q.len()).unwrap_or(0);
                self.processed_items += extra;
            }
        }
        self.processed_items += 1;
        self.advance_to_next()
    }
}

pub fn spawn_mesh_inspection(
    state: Rc<RefCell<AssetImporterState>>,
    path: PathBuf,
    insp_gen: u64,
    cx: &mut App,
) {
    let p_str = path.to_string_lossy().into_owned();
    cx.spawn(async move |cx| {
        let info = cx
            .background_executor()
            .spawn(async move { EngineBridge::inspect_mesh_file_owned(&p_str) })
            .await;
        let _ = cx.update(|cx| {
            let mut st = state.borrow_mut();
            if st.inspect_generation == insp_gen {
                if let Some(skel) = info.get("isSkinned").and_then(|v| v.as_bool()) {
                    st.mesh_import_as_skeletal = skel;
                }
                st.inspection = Some(info);
                st.is_inspecting = false;
                st.status_message = None;
            }
            notify_editor_views(EditorViewKind::Workspace, cx);
        });
    })
    .detach();
}

/// Immediately opens the OS multi-file picker for all supported asset types (no empty modal first),
/// then opens the type-sorted per-type importer dialog for the selected files.
pub fn prompt_and_open_importer(
    state: Rc<RefCell<AssetImporterState>>,
    engine: Rc<RefCell<EngineBridge>>,
    dest_dir: Option<PathBuf>,
    cx: &mut App,
) {
    let rx = cx.prompt_for_paths(PathPromptOptions {
        files: true,
        directories: false,
        multiple: true,
        prompt: Some("Select Asset File(s) to Import".into()),
        filters: all_supported_filters(),
        ..Default::default()
    });
    cx.spawn(async move |cx| {
        if let Ok(Ok(Some(paths))) = rx.await {
            if paths.is_empty() {
                return;
            }
            let _ = cx.update(|cx| {
                let maybe_inspect = state
                    .borrow_mut()
                    .enqueue_files(paths, dest_dir, &engine.borrow());
                if let Some((mesh_path, insp_gen)) = maybe_inspect {
                    spawn_mesh_inspection(state.clone(), mesh_path, insp_gen, cx);
                }
                notify_editor_views(EditorViewKind::Workspace, cx);
            });
        }
    })
    .detach();
}

/// Renders the per-type Asset Importer modal when a queued batch item is active.
pub fn render_asset_importer_modal(
    engine: &Rc<RefCell<EngineBridge>>,
    overlay: &Rc<RefCell<OverlayState>>,
    state: &Rc<RefCell<AssetImporterState>>,
    _on_imported: Rc<dyn Fn(&mut App)>,
    window: &mut Window,
    _cx: &mut App,
) -> Option<AnyElement> {
    let (
        is_open,
        kind,
        current_path,
        dest_dir,
        skip_same,
        same_remaining,
        total_items,
        processed_items,
        inspection,
        is_inspecting,
        as_skeletal,
        active_opts,
        status_message,
        body_scroll,
    ) = {
        let st = state.borrow();
        if !st.is_open {
            return None;
        }
        let kind = st.current_kind?;
        let active_opts = if st.mesh_import_as_skeletal {
            st.skeletal_options.clone()
        } else {
            st.static_options.clone()
        };
        (
            st.is_open,
            kind,
            st.current_path.clone(),
            st.dest_dir.clone(),
            st.skip_dialog_for_same_type,
            st.remaining_of_kind(kind),
            st.total_items,
            st.processed_items,
            st.inspection.clone(),
            st.is_inspecting,
            st.mesh_import_as_skeletal,
            active_opts,
            st.status_message.clone(),
            st.body_scroll.clone(),
        )
    };
    if !is_open {
        return None;
    }
    let current_path = current_path?;
    let file_name = current_path
        .file_name()
        .map(|s| s.to_string_lossy().into_owned())
        .unwrap_or_else(|| current_path.to_string_lossy().into_owned());
    let file_display = current_path.to_string_lossy().into_owned();
    let dst_label = dest_dir
        .as_ref()
        .map(|p| p.to_string_lossy().into_owned())
        .unwrap_or_else(|| "Assets".to_string());

    let item_num = (processed_items + 1).min(total_items.max(1));
    let batch_label = if total_items > 1 {
        format!("{item_num} / {total_items}")
    } else {
        "1 file".to_string()
    };

    let make_opt_switch = |id: &'static str,
                           lbl: &'static str,
                           checked: bool,
                           is_skel: bool,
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
                let mut s = st.borrow_mut();
                let opts = if is_skel {
                    &mut s.skeletal_options
                } else {
                    &mut s.static_options
                };
                apply(opts, !checked);
                notify_editor_views(EditorViewKind::Workspace, cx);
            }))
    };

    let type_body: AnyElement = match kind {
        ImportAssetKind::Mesh => {
            let st_tab_static = state.clone();
            let st_tab_skel = state.clone();
            let st_sk_slot = state.clone();
            let st_s0 = state.clone();
            let st_s1 = state.clone();
            let st_l0 = state.clone();
            let st_l1 = state.clone();

            let insp_card = inspection.as_ref().map(|insp| {
                let valid = insp.get("valid").and_then(|v| v.as_bool()).unwrap_or(false);
                let fmt = insp
                    .get("sourceFormat")
                    .and_then(|v| v.as_str())
                    .unwrap_or("Mesh");
                let meshes = insp.get("meshCount").and_then(|v| v.as_i64()).unwrap_or(0);
                let mats = insp
                    .get("materialCount")
                    .and_then(|v| v.as_i64())
                    .unwrap_or(0);
                let bones = insp.get("boneCount").and_then(|v| v.as_i64()).unwrap_or(0);
                let anims = insp
                    .get("animations")
                    .and_then(|v| v.as_array())
                    .map(|a| a.len())
                    .unwrap_or(0);
                div()
                    .p_2()
                    .rounded(px(RADIUS_SM))
                    .bg(c(SURFACE))
                    .border_1()
                    .border_color(c(BORDER_SUBTLE))
                    .flex()
                    .items_center()
                    .gap_1p5()
                    .child(ui_badge(
                        if valid {
                            fmt.to_string()
                        } else {
                            "Uninspected".to_string()
                        },
                        if valid { None } else { Some(STATUS_WARNING) },
                    ))
                    .child(ui_badge(format!("{meshes} Meshes"), None))
                    .child(ui_badge(format!("{mats} Materials"), None))
                    .child(ui_badge(format!("{bones} Bones"), None))
                    .child(ui_badge(format!("{anims} Anims"), None))
            });

            let mut mesh_opts = div()
                .p_2()
                .rounded(px(RADIUS_SM))
                .bg(c(SURFACE))
                .border_1()
                .border_color(c(BORDER_SUBTLE))
                .flex()
                .flex_col()
                .gap_1()
                // Static / Skeletal tab switcher matching asset_importer_panel.cpp
                .child(
                    div()
                        .pb_1p5()
                        .mb_1()
                        .border_b_1()
                        .border_color(c(BORDER_SUBTLE))
                        .flex()
                        .items_center()
                        .gap_1()
                        .child(
                            segmented_pill(
                                "imp-tab-static",
                                "Static Mesh",
                                Some(Icon::Box),
                                !as_skeletal,
                            )
                            .on_click(move |_, _, cx| {
                                st_tab_static.borrow_mut().mesh_import_as_skeletal = false;
                                notify_editor_views(EditorViewKind::Workspace, cx);
                            }),
                        )
                        .child(
                            segmented_pill(
                                "imp-tab-skel",
                                "Skeletal Mesh",
                                Some(Icon::Layers),
                                as_skeletal,
                            )
                            .on_click(move |_, _, cx| {
                                st_tab_skel.borrow_mut().mesh_import_as_skeletal = true;
                                notify_editor_views(EditorViewKind::Workspace, cx);
                            }),
                        ),
                );

            if as_skeletal {
                mesh_opts = mesh_opts
                    .child(make_opt_switch(
                        "imp-sk-mesh",
                        "Import Mesh",
                        active_opts.import_mesh,
                        true,
                        |o, v| o.import_mesh = v,
                    ))
                    .child(make_opt_switch(
                        "imp-sk-comb",
                        "Combine Meshes",
                        active_opts.combine_meshes,
                        true,
                        |o, v| {
                            o.combine_meshes = v;
                            if v {
                                o.generate_prefab = false;
                            }
                        },
                    ))
                    .when(!active_opts.combine_meshes, |d| {
                        d.child(make_opt_switch(
                            "imp-sk-prefab",
                            "Generate Prefab & Part Assets",
                            active_opts.generate_prefab,
                            true,
                            |o, v| o.generate_prefab = v,
                        ))
                    })
                    .child(make_opt_switch(
                        "imp-sk-mats",
                        "Import Materials",
                        active_opts.import_materials,
                        true,
                        |o, v| o.import_materials = v,
                    ))
                    .when(active_opts.import_materials, |d| {
                        d.child(make_opt_switch(
                            "imp-sk-tex",
                            "Import Textures",
                            active_opts.import_textures,
                            true,
                            |o, v| o.import_textures = v,
                        ))
                    })
                    .child(make_opt_switch(
                        "imp-sk-skel",
                        "Import Skeleton",
                        active_opts.import_skeleton,
                        true,
                        |o, v| o.import_skeleton = v,
                    ))
                    .child(make_opt_switch(
                        "imp-sk-anim",
                        "Import Animations",
                        active_opts.import_animations,
                        true,
                        |o, v| o.import_animations = v,
                    ))
                    .when(active_opts.import_animations, |ad| {
                        ad.child(make_opt_switch(
                            "imp-sk-all-anim",
                            "Import All Animations",
                            active_opts.import_all_animations,
                            true,
                            |o, v| o.import_all_animations = v,
                        ))
                        .child(make_opt_switch(
                            "imp-sk-use-ext",
                            "Use Existing Skeleton",
                            active_opts.use_existing_skeleton,
                            true,
                            |o, v| o.use_existing_skeleton = v,
                        ))
                        .when(active_opts.use_existing_skeleton, |sd| {
                            sd.child(ui_asset_slot(
                                "imp-ext-skel-slot",
                                "Target Skeleton",
                                active_opts.existing_skeleton_handle,
                                &["Skeleton"],
                                true,
                                engine,
                                overlay,
                                move |new_h, cx| {
                                    let mut st = st_sk_slot.borrow_mut();
                                    st.skeletal_options.existing_skeleton_handle = new_h;
                                    if new_h != 0 {
                                        st.skeletal_options.use_existing_skeleton = true;
                                    }
                                    notify_editor_views(EditorViewKind::Workspace, cx);
                                },
                            ))
                        })
                    })
                    .child(make_opt_switch(
                        "imp-sk-rebuild",
                        "Force Rebuild",
                        active_opts.force_rebuild,
                        true,
                        |o, v| o.force_rebuild = v,
                    ));
            } else {
                mesh_opts = mesh_opts
                    .child(make_opt_switch(
                        "imp-st-comb",
                        "Combine Meshes",
                        active_opts.combine_meshes,
                        false,
                        |o, v| {
                            o.combine_meshes = v;
                            if v {
                                o.generate_prefab = false;
                            }
                        },
                    ))
                    .when(!active_opts.combine_meshes, |d| {
                        d.child(make_opt_switch(
                            "imp-st-prefab",
                            "Generate Prefab & Node Parts",
                            active_opts.generate_prefab,
                            false,
                            |o, v| o.generate_prefab = v,
                        ))
                    })
                    .child(make_opt_switch(
                        "imp-st-mats",
                        "Import Materials",
                        active_opts.import_materials,
                        false,
                        |o, v| o.import_materials = v,
                    ))
                    .when(active_opts.import_materials, |d| {
                        d.child(make_opt_switch(
                            "imp-st-tex",
                            "Import Textures",
                            active_opts.import_textures,
                            false,
                            |o, v| o.import_textures = v,
                        ))
                    })
                    .child(make_opt_switch(
                        "imp-st-bake",
                        "Bake Node Transforms",
                        active_opts.bake_node_transforms,
                        false,
                        |o, v| o.bake_node_transforms = v,
                    ))
                    .child(make_opt_switch(
                        "imp-st-rebuild",
                        "Force Rebuild",
                        active_opts.force_rebuild,
                        false,
                        |o, v| o.force_rebuild = v,
                    ));
            }

            // Common Collision Policy options (shown when importing materials)
            let st_br = state.clone();
            let st_bs = state.clone();
            let st_es = state.clone();
            let st_er = state.clone();
            let batch_policy = active_opts.batch_material_collision;
            let exist_policy = active_opts.existing_material_collision;

            // Common Transform & Geometry options
            let scale_val = active_opts.import_scale;
            let lod_val = active_opts.lod_count;
            mesh_opts = mesh_opts
                .when(active_opts.import_materials, |d| {
                    d.child(div().h(px(1.0)).my_1().bg(c(BORDER_SUBTLE)))
                        .child(
                            div()
                                .h(px(24.0))
                                .flex()
                                .items_center()
                                .justify_between()
                                .gap_2()
                                .text_size(font_xs())
                                .text_color(c(TEXT_SECONDARY))
                                .child("Same Batch Materials/Textures")
                                .child(
                                    div()
                                        .flex()
                                        .items_center()
                                        .gap_1()
                                        .child(
                                            segmented_pill(
                                                "imp-batch-reuse",
                                                "Combine (Reuse)",
                                                None,
                                                batch_policy == ImportCollisionPolicy::ReuseExisting,
                                            )
                                            .on_click(move |_, _, cx| {
                                                let mut s = st_br.borrow_mut();
                                                let o = if as_skeletal { &mut s.skeletal_options } else { &mut s.static_options };
                                                o.batch_material_collision = ImportCollisionPolicy::ReuseExisting;
                                                notify_editor_views(EditorViewKind::Workspace, cx);
                                            }),
                                        )
                                        .child(
                                            segmented_pill(
                                                "imp-batch-sep",
                                                "Separate (_1, _2)",
                                                None,
                                                batch_policy == ImportCollisionPolicy::CreateSeparate,
                                            )
                                            .on_click(move |_, _, cx| {
                                                let mut s = st_bs.borrow_mut();
                                                let o = if as_skeletal { &mut s.skeletal_options } else { &mut s.static_options };
                                                o.batch_material_collision = ImportCollisionPolicy::CreateSeparate;
                                                notify_editor_views(EditorViewKind::Workspace, cx);
                                            }),
                                        ),
                                ),
                        )
                        .child(
                            div()
                                .h(px(24.0))
                                .flex()
                                .items_center()
                                .justify_between()
                                .gap_2()
                                .text_size(font_xs())
                                .text_color(c(TEXT_SECONDARY))
                                .child("Existing in Folder")
                                .child(
                                    div()
                                        .flex()
                                        .items_center()
                                        .gap_1()
                                        .child(
                                            segmented_pill(
                                                "imp-exist-sep",
                                                "Separate (_1, _2)",
                                                None,
                                                exist_policy == ImportCollisionPolicy::CreateSeparate,
                                            )
                                            .on_click(move |_, _, cx| {
                                                let mut s = st_es.borrow_mut();
                                                let o = if as_skeletal { &mut s.skeletal_options } else { &mut s.static_options };
                                                o.existing_material_collision = ImportCollisionPolicy::CreateSeparate;
                                                notify_editor_views(EditorViewKind::Workspace, cx);
                                            }),
                                        )
                                        .child(
                                            segmented_pill(
                                                "imp-exist-reuse",
                                                "Reuse Existing",
                                                None,
                                                exist_policy == ImportCollisionPolicy::ReuseExisting,
                                            )
                                            .on_click(move |_, _, cx| {
                                                let mut s = st_er.borrow_mut();
                                                let o = if as_skeletal { &mut s.skeletal_options } else { &mut s.static_options };
                                                o.existing_material_collision = ImportCollisionPolicy::ReuseExisting;
                                                notify_editor_views(EditorViewKind::Workspace, cx);
                                            }),
                                        ),
                                ),
                        )
                })
                .child(div().h(px(1.0)).my_1().bg(c(BORDER_SUBTLE)))
                .child(make_opt_switch(
                    "imp-track-src",
                    "Track External Source (Hot-Reload)",
                    active_opts.track_source_asset,
                    as_skeletal,
                    |o, v| o.track_source_asset = v,
                ))
                .child(
                    div()
                        .h(px(22.0))
                        .flex()
                        .items_center()
                        .justify_between()
                        .text_size(font_xs())
                        .text_color(c(TEXT_SECONDARY))
                        .child("Import Scale")
                        .child(
                            div()
                                .flex()
                                .items_center()
                                .gap_1()
                                .child(
                                    ui_button("imp-sc-dn", "-", ButtonVariant::Ghost, ButtonSize::Xs, None)
                                        .on_click(move |_, _, cx| {
                                            let mut s = st_s0.borrow_mut();
                                            let o = if as_skeletal { &mut s.skeletal_options } else { &mut s.static_options };
                                            o.import_scale = (o.import_scale * 0.5).max(0.01);
                                            notify_editor_views(EditorViewKind::Workspace, cx);
                                        }),
                                )
                                .child(div().w(px(40.0)).text_center().text_color(c(TEXT)).child(format!("{scale_val:.2}")))
                                .child(
                                    ui_button("imp-sc-up", "+", ButtonVariant::Ghost, ButtonSize::Xs, None)
                                        .on_click(move |_, _, cx| {
                                            let mut s = st_s1.borrow_mut();
                                            let o = if as_skeletal { &mut s.skeletal_options } else { &mut s.static_options };
                                            o.import_scale = (o.import_scale * 2.0).min(1000.0);
                                            notify_editor_views(EditorViewKind::Workspace, cx);
                                        }),
                                ),
                        ),
                )
                .child(make_opt_switch(
                    "imp-units",
                    "Convert Scene Units (to meters)",
                    active_opts.convert_scene_units,
                    as_skeletal,
                    |o, v| o.convert_scene_units = v,
                ))
                .child(make_opt_switch(
                    "imp-flipuv",
                    "Flip UVs",
                    active_opts.flip_uvs,
                    as_skeletal,
                    |o, v| o.flip_uvs = v,
                ))
                .child(make_opt_switch(
                    "imp-vcol",
                    "Import Vertex Colors",
                    active_opts.import_vertex_colors,
                    as_skeletal,
                    |o, v| o.import_vertex_colors = v,
                ))
                .child(make_opt_switch(
                    "imp-norm",
                    "Compute Normals if Missing",
                    active_opts.compute_normals_if_missing,
                    as_skeletal,
                    |o, v| o.compute_normals_if_missing = v,
                ))
                .child(make_opt_switch(
                    "imp-tang",
                    "Compute Tangents",
                    active_opts.compute_tangents,
                    as_skeletal,
                    |o, v| o.compute_tangents = v,
                ))
                .child(make_opt_switch(
                    "imp-opt",
                    "Optimize Mesh (meshoptimizer)",
                    active_opts.optimize_mesh,
                    as_skeletal,
                    |o, v| o.optimize_mesh = v,
                ))
                .child(make_opt_switch(
                    "imp-lod",
                    "Generate LODs",
                    active_opts.generate_lods,
                    as_skeletal,
                    |o, v| o.generate_lods = v,
                ))
                .when(active_opts.generate_lods, |d| {
                    d.child(
                        div()
                            .h(px(22.0))
                            .flex()
                            .items_center()
                            .justify_between()
                            .text_size(font_xs())
                            .text_color(c(TEXT_SECONDARY))
                            .child("LOD Count")
                            .child(
                                div()
                                    .flex()
                                    .items_center()
                                    .gap_1()
                                    .child(
                                        ui_button("imp-lod-dn", "-", ButtonVariant::Ghost, ButtonSize::Xs, None)
                                            .on_click(move |_, _, cx| {
                                                let mut s = st_l0.borrow_mut();
                                                let o = if as_skeletal { &mut s.skeletal_options } else { &mut s.static_options };
                                                o.lod_count = o.lod_count.saturating_sub(1).max(1);
                                                notify_editor_views(EditorViewKind::Workspace, cx);
                                            }),
                                    )
                                    .child(div().w(px(28.0)).text_center().text_color(c(TEXT)).child(format!("{lod_val}")))
                                    .child(
                                        ui_button("imp-lod-up", "+", ButtonVariant::Ghost, ButtonSize::Xs, None)
                                            .on_click(move |_, _, cx| {
                                                let mut s = st_l1.borrow_mut();
                                                let o = if as_skeletal { &mut s.skeletal_options } else { &mut s.static_options };
                                                o.lod_count = (o.lod_count + 1).min(8);
                                                notify_editor_views(EditorViewKind::Workspace, cx);
                                            }),
                                    ),
                            ),
                    )
                });

            div()
                .flex()
                .flex_col()
                .gap_2()
                .when_some(insp_card, |d, c_el| d.child(c_el))
                .child(mesh_opts)
                .into_any_element()
        }
        other => {
            let note = match other {
                ImportAssetKind::Texture => {
                    "Copies the texture (.png/.jpg/.jpeg/.exr/.hdr/.tga) into the target folder with collision-safe naming and registers it in the Asset Manager."
                }
                ImportAssetKind::Audio => {
                    "Copies the audio file (.wav/.mp3/.flac) into the target folder with collision-safe naming and registers it for AudioSource playback."
                }
                ImportAssetKind::Font => {
                    "Copies the font file (.ttf/.otf) into the target folder and registers it for UI and text rendering."
                }
                ImportAssetKind::UiDocument => {
                    "Copies the RmlUI document or stylesheet (.rml/.html/.htm/.rcss/.css) into the target folder and registers it in the Asset Manager."
                }
                ImportAssetKind::ScriptOrShader => {
                    "Copies the script or shader file (.lua/.cs/.hlsl) into the target folder and registers it in the Asset Manager."
                }
                ImportAssetKind::NativeAsset => {
                    "Copies the native Ignite asset into the target folder (or registers it in-place if already inside Assets/) without re-encoding."
                }
                ImportAssetKind::Mesh => unreachable!(),
            };
            div()
                .p_3()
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
                        .gap_1p5()
                        .child(lucide_icon(other.icon(), 14.0, TEXT_SECONDARY))
                        .child(
                            div()
                                .text_size(font_xs())
                                .font_weight(gpui::FontWeight::SEMIBOLD)
                                .text_color(c(TEXT))
                                .child(format!("{} Import", other.label())),
                        ),
                )
                .child(
                    div()
                        .text_size(font_xs())
                        .text_color(c(TEXT_SECONDARY))
                        .child(note),
                )
                .child(
                    div()
                        .text_size(font_xs())
                        .text_color(c(TEXT_MUTED))
                        .child("No additional import options for this asset type."),
                )
                .into_any_element()
        }
    };

    let st_bg = state.clone();
    let st_cls = state.clone();
    let st_skip_tog = state.clone();
    let st_imp = state.clone();
    let eng_imp = engine.clone();
    let st_skip_btn = state.clone();
    let st_cancel = state.clone();

    let import_btn_label = if skip_same && same_remaining > 0 {
        format!("Import {} {}", same_remaining + 1, kind.plural_label())
    } else {
        "Import".to_string()
    };

    let can_import = !is_inspecting;
    let max_body_h = (f32::from(window.viewport_size().height) - 230.0).clamp(220.0, 460.0);
    let body_content: AnyElement = if kind == ImportAssetKind::Mesh {
        div()
            .h(px(max_body_h))
            .w_full()
            .overflow_hidden()
            .child(scroll_area(
                "imp-body-scroll",
                &body_scroll,
                AxisMode::Vertical,
                div().p_3().child(type_body),
            ))
            .into_any_element()
    } else {
        div().p_3().child(type_body).into_any_element()
    };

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
                cx.stop_propagation();
                st_bg.borrow_mut().reset();
                notify_editor_views(EditorViewKind::Workspace, cx);
            })
            .on_mouse_down(MouseButton::Right, |_, _, cx| cx.stop_propagation())
            .on_mouse_down(MouseButton::Middle, |_, _, cx| cx.stop_propagation())
            .on_scroll(|_, _, cx| cx.stop_propagation())
            .child(
                div()
                    .id("asset-importer-modal")
                    .occlude()
                    .w(px(580.0))
                    .max_h(px(680.0))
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
                            .flex_shrink_0()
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
                                    .child(lucide_icon(kind.icon(), 14.0, TEXT_SECONDARY))
                                    .child(
                                        div()
                                            .text_size(font_md())
                                            .font_weight(gpui::FontWeight::SEMIBOLD)
                                            .text_color(c(TEXT))
                                            .child("Asset Importer"),
                                    )
                                    .child(ui_badge(kind.label(), None))
                                    .child(ui_badge(batch_label, None)),
                            )
                            .child(icon_button("imp-close", Icon::X, false, 22.0).on_click(
                                move |_, _, cx| {
                                    st_cls.borrow_mut().reset();
                                    notify_editor_views(EditorViewKind::Workspace, cx);
                                },
                            )),
                    )
                    // File & Target summary strip
                    .child(
                        div()
                            .px_3()
                            .py_2()
                            .flex_shrink_0()
                            .bg(c(SURFACE))
                            .border_b_1()
                            .border_color(c(BORDER_SUBTLE))
                            .flex()
                            .flex_col()
                            .gap_0p5()
                            .child(
                                div()
                                    .text_size(font_xs())
                                    .font_weight(gpui::FontWeight::SEMIBOLD)
                                    .text_color(c(TEXT))
                                    .truncate()
                                    .child(file_name),
                            )
                            .child(
                                div()
                                    .text_size(px(10.0))
                                    .text_color(c(TEXT_MUTED))
                                    .truncate()
                                    .child(file_display),
                            )
                            .child(
                                div()
                                    .text_size(px(10.0))
                                    .text_color(c(TEXT_SECONDARY))
                                    .truncate()
                                    .child(format!("Target Folder: {dst_label}")),
                            )
                            .when_some(status_message, |d, (ok, msg)| {
                                d.child(
                                    div()
                                        .pt_0p5()
                                        .text_size(px(10.0))
                                        .text_color(c(if ok { TEXT_SECONDARY } else { STATUS_WARNING }))
                                        .child(msg),
                                )
                            }),
                    )
                    // Scrollable per-type options body
                    .child(body_content)
                    // Footer with "Skip dialog for same asset type" toggle & actions
                    .child(
                        div()
                            .px_3()
                            .py_2p5()
                            .flex_shrink_0()
                            .bg(c(HEADER_BG))
                            .border_t_1()
                            .border_color(c(BORDER_SUBTLE))
                            .flex()
                            .flex_col()
                            .gap_2()
                            .child(
                                div()
                                    .flex()
                                    .items_center()
                                    .justify_between()
                                    .child(
                                        div()
                                            .flex()
                                            .items_center()
                                            .gap_2()
                                            .text_size(font_xs())
                                            .text_color(c(TEXT_SECONDARY))
                                            .child("Skip dialog for same asset type as this file")
                                            .when(same_remaining > 0, |d| {
                                                d.child(ui_badge(
                                                    format!("+{same_remaining} more"),
                                                    None,
                                                ))
                                            }),
                                    )
                                    .child(ui_switch("imp-skip-same", skip_same, move |_, cx| {
                                        let mut s = st_skip_tog.borrow_mut();
                                        s.skip_dialog_for_same_type = !s.skip_dialog_for_same_type;
                                        notify_editor_views(EditorViewKind::Workspace, cx);
                                    })),
                            )
                            .child(
                                div()
                                    .flex()
                                    .items_center()
                                    .justify_end()
                                    .gap_1p5()
                                    .child(
                                        ui_button(
                                            "imp-cancel-btn",
                                            "Cancel",
                                            ButtonVariant::Ghost,
                                            ButtonSize::Sm,
                                            None,
                                        )
                                        .on_click(move |_, _, cx| {
                                            st_cancel.borrow_mut().reset();
                                            notify_editor_views(EditorViewKind::Workspace, cx);
                                        }),
                                    )
                                    .child(
                                        ui_button(
                                            "imp-skip-btn",
                                            "Skip",
                                            ButtonVariant::Secondary,
                                            ButtonSize::Sm,
                                            None,
                                        )
                                        .on_click(move |_, _, cx| {
                                            let next = st_skip_btn.borrow_mut().skip_current();
                                            if let Some((mesh_path, insp_gen)) = next {
                                                spawn_mesh_inspection(
                                                    st_skip_btn.clone(),
                                                    mesh_path,
                                                    insp_gen,
                                                    cx,
                                                );
                                            }
                                            notify_editor_views(EditorViewKind::Workspace, cx);
                                        }),
                                    )
                                    .child(
                                        ui_button(
                                            "imp-confirm-btn",
                                            import_btn_label,
                                            ButtonVariant::Primary,
                                            ButtonSize::Sm,
                                            Some(Icon::Check),
                                        )
                                        .when(!can_import, |d| d.opacity(0.45))
                                        .on_click(move |_, _, cx| {
                                            if !can_import {
                                                return;
                                            }
                                            let (next, _) = st_imp
                                                .borrow_mut()
                                                .import_current_and_advance(&eng_imp.borrow());
                                            if let Some((mesh_path, insp_gen)) = next {
                                                spawn_mesh_inspection(
                                                    st_imp.clone(),
                                                    mesh_path,
                                                    insp_gen,
                                                    cx,
                                                );
                                            }
                                            notify_editor_views(EditorViewKind::Workspace, cx);
                                        }),
                                    ),
                            ),
                    ),
            )
            .into_any_element(),
    )
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn classify_import_path_covers_all_asset_types_and_sorts_by_type() {
        assert_eq!(classify_import_path(Path::new("a.png")), Some(ImportAssetKind::Texture));
        assert_eq!(classify_import_path(Path::new("b.TGA")), Some(ImportAssetKind::Texture));
        assert_eq!(classify_import_path(Path::new("c.exr")), Some(ImportAssetKind::Texture));
        assert_eq!(classify_import_path(Path::new("d.wav")), Some(ImportAssetKind::Audio));
        assert_eq!(classify_import_path(Path::new("e.mp3")), Some(ImportAssetKind::Audio));
        assert_eq!(classify_import_path(Path::new("f.flac")), Some(ImportAssetKind::Audio));
        assert_eq!(classify_import_path(Path::new("g.ttf")), Some(ImportAssetKind::Font));
        assert_eq!(classify_import_path(Path::new("h.otf")), Some(ImportAssetKind::Font));
        assert_eq!(classify_import_path(Path::new("i.rml")), Some(ImportAssetKind::UiDocument));
        assert_eq!(classify_import_path(Path::new("j.rcss")), Some(ImportAssetKind::UiDocument));
        assert_eq!(classify_import_path(Path::new("k.lua")), Some(ImportAssetKind::ScriptOrShader));
        assert_eq!(classify_import_path(Path::new("l.cs")), Some(ImportAssetKind::ScriptOrShader));
        assert_eq!(classify_import_path(Path::new("m.hlsl")), Some(ImportAssetKind::ScriptOrShader));
        assert_eq!(classify_import_path(Path::new("n.fbx")), Some(ImportAssetKind::Mesh));
        assert_eq!(classify_import_path(Path::new("o.glb")), Some(ImportAssetKind::Mesh));
        assert_eq!(classify_import_path(Path::new("p.ixanim")), Some(ImportAssetKind::NativeAsset));
        assert_eq!(classify_import_path(Path::new("q.meta")), None);
        assert_eq!(classify_import_path(Path::new("r.ixproj")), None);
        assert_eq!(classify_import_path(Path::new("s.unknown")), None);

        assert!(ImportAssetKind::Texture < ImportAssetKind::Audio);
        assert!(ImportAssetKind::Audio < ImportAssetKind::Font);
        assert!(ImportAssetKind::Font < ImportAssetKind::UiDocument);
        assert!(ImportAssetKind::UiDocument < ImportAssetKind::ScriptOrShader);
        assert!(ImportAssetKind::ScriptOrShader < ImportAssetKind::Mesh);
        assert!(ImportAssetKind::Mesh < ImportAssetKind::NativeAsset);
    }

    #[test]
    fn batch_queue_skip_same_type_reprompts_on_next_type() {
        let eng = EngineBridge::new_mock(crate::mock_engine::MockEngineState::default());
        let mut st = AssetImporterState::default();
        // Provide mixed order: mesh, audio, texture, texture, mesh
        st.enqueue_files(
            vec![
                PathBuf::from("hero.glb"),
                PathBuf::from("jump.wav"),
                PathBuf::from("albedo.png"),
                PathBuf::from("normal.png"),
                PathBuf::from("sword.fbx"),
            ],
            Some(PathBuf::from("Assets")),
            &eng,
        );
        // Sorted order: Texture first (albedo.png)
        assert_eq!(st.current_kind, Some(ImportAssetKind::Texture));
        assert_eq!(st.current_path, Some(PathBuf::from("albedo.png")));
        assert_eq!(st.remaining_of_kind(ImportAssetKind::Texture), 1);

        // Skip dialog for remaining Texture files -> drains both textures, then re-opens on Audio!
        st.skip_dialog_for_same_type = true;
        let (_, count) = st.import_current_and_advance(&eng);
        assert_eq!(count, 2);
        assert!(st.is_open);
        assert_eq!(st.current_kind, Some(ImportAssetKind::Audio));
        assert_eq!(st.current_path, Some(PathBuf::from("jump.wav")));
        assert!(!st.skip_dialog_for_same_type);

        // Import Audio -> advances to first Mesh (hero.glb)
        let (insp, count2) = st.import_current_and_advance(&eng);
        assert_eq!(count2, 1);
        assert!(insp.is_some());
        assert_eq!(st.current_kind, Some(ImportAssetKind::Mesh));
        assert_eq!(st.current_path, Some(PathBuf::from("hero.glb")));
        assert_eq!(st.remaining_of_kind(ImportAssetKind::Mesh), 1);

        // Skip dialog for remaining Meshes -> drains both meshes and closes modal
        st.skip_dialog_for_same_type = true;
        let (_, count3) = st.import_current_and_advance(&eng);
        assert_eq!(count3, 2);
        assert!(!st.is_open);
    }

    #[test]
    fn batch_session_id_increments_and_serializes_collision_policies() {
        let eng = EngineBridge::new_mock(crate::mock_engine::MockEngineState::default());
        let mut st = AssetImporterState::default();
        st.enqueue_files(vec![PathBuf::from("a.glb")], Some(PathBuf::from("Assets")), &eng);
        let id1 = st.batch_session_id;
        assert!(id1 > 0);

        st.enqueue_files(vec![PathBuf::from("b.glb")], Some(PathBuf::from("Assets")), &eng);
        let id2 = st.batch_session_id;
        assert!(id2 > id1);

        let mut opts = MeshImportOptionsState::default();
        let j_default = opts.to_json(false, id2);
        assert_eq!(j_default["batchSessionId"], id2);
        assert_eq!(j_default["batchMaterialCollision"], "reuse");
        assert_eq!(j_default["existingMaterialCollision"], "separate");

        opts.batch_material_collision = ImportCollisionPolicy::CreateSeparate;
        opts.existing_material_collision = ImportCollisionPolicy::ReuseExisting;
        let j_custom = opts.to_json(true, id2);
        assert_eq!(j_custom["batchMaterialCollision"], "separate");
        assert_eq!(j_custom["existingMaterialCollision"], "reuse");
    }
}
